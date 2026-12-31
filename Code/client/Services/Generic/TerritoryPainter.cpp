#include <TiltedOnlinePCH.h>

#include "TerritoryPainter.h"
#include "TerritoryMap.inl"
#include "TerritoryShader.inl"
#include "TerritoryWater.inl"

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#pragma comment(lib, "d3dcompiler.lib")

namespace
{
// Row by row, gauss with pivots. In double: the map is half a million units wide and the far end of the view needs every digit
bool Invert(const float (*acpFrom)[4], float (&aTo)[4][4]) noexcept
{
    double m[4][8]{};
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
            m[r][c] = acpFrom[r][c];
        m[r][4 + r] = 1.0;
    }
    for (int c = 0; c < 4; ++c)
    {
        int best = c;
        for (int r = c + 1; r < 4; ++r)
        {
            if (std::abs(m[r][c]) > std::abs(m[best][c]))
                best = r;
        }
        if (std::abs(m[best][c]) < 1e-300)
            return false;
        std::swap(m[c], m[best]);
        const double cBy = 1.0 / m[c][c];
        for (double& value : m[c])
            value *= cBy;
        for (int r = 0; r < 4; ++r)
        {
            if (r == c)
                continue;
            const double cOf = m[r][c];
            for (int i = 0; i < 8; ++i)
                m[r][i] -= cOf * m[c][i];
        }
    }
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            aTo[r][c] = static_cast<float>(m[r][4 + c]);
            if (!std::isfinite(aTo[r][c]))
                return false;
        }
    }
    return true;
}

// Everything this changes on the device, put back at the end: the game and its menus remember what they set and don't set it again
struct Restore
{
    static constexpr UINT kViews = 4, kPorts = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;

    explicit Restore(ID3D11DeviceContext* apContext) noexcept
        : pContext(apContext)
    {
        pContext->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, Targets, &pDepth);
        pContext->OMGetBlendState(&pBlend, Factor, &Mask);
        pContext->OMGetDepthStencilState(&pDepthState, &Stencil);
        pContext->RSGetState(&pRaster);
        pContext->RSGetViewports(&Ports, Viewports);
        pContext->IAGetInputLayout(&pLayout);
        pContext->IAGetPrimitiveTopology(&Topology);
        pContext->VSGetShader(&pVertex, nullptr, nullptr);
        pContext->PSGetShader(&pPixel, nullptr, nullptr);
        pContext->GSGetShader(&pGeometry, nullptr, nullptr);
        pContext->HSGetShader(&pHull, nullptr, nullptr);
        pContext->DSGetShader(&pDomain, nullptr, nullptr);
        pContext->PSGetConstantBuffers(0, 1, &pConstants);
        pContext->PSGetSamplers(0, 1, &pSampler);
        pContext->PSGetShaderResources(0, kViews, Views);
    }

    ~Restore() noexcept
    {
        pContext->PSSetShaderResources(0, kViews, Views);
        pContext->PSSetSamplers(0, 1, &pSampler);
        pContext->PSSetConstantBuffers(0, 1, &pConstants);
        pContext->DSSetShader(pDomain, nullptr, 0);
        pContext->HSSetShader(pHull, nullptr, 0);
        pContext->GSSetShader(pGeometry, nullptr, 0);
        pContext->PSSetShader(pPixel, nullptr, 0);
        pContext->VSSetShader(pVertex, nullptr, 0);
        pContext->IASetPrimitiveTopology(Topology);
        pContext->IASetInputLayout(pLayout);
        pContext->RSSetViewports(Ports, Viewports);
        pContext->RSSetState(pRaster);
        pContext->OMSetDepthStencilState(pDepthState, Stencil);
        pContext->OMSetBlendState(pBlend, Factor, Mask);
        pContext->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, Targets, pDepth);
        const auto cLetGo = [](auto* apThing) {
            if (apThing)
                apThing->Release();
        };
        for (auto* pView : Views)
            cLetGo(pView);
        for (auto* pTarget : Targets)
            cLetGo(pTarget);
        cLetGo(pDepth), cLetGo(pBlend), cLetGo(pDepthState), cLetGo(pRaster), cLetGo(pLayout), cLetGo(pVertex), cLetGo(pPixel), cLetGo(pGeometry), cLetGo(pHull), cLetGo(pDomain), cLetGo(pConstants), cLetGo(pSampler);
    }

    TP_NOCOPYMOVE(Restore);

    ID3D11DeviceContext* pContext;
    ID3D11RenderTargetView* Targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ID3D11DepthStencilView* pDepth{};
    ID3D11BlendState* pBlend{};
    float Factor[4]{};
    UINT Mask{}, Stencil{}, Ports{kPorts};
    ID3D11DepthStencilState* pDepthState{};
    ID3D11RasterizerState* pRaster{};
    D3D11_VIEWPORT Viewports[kPorts]{};
    ID3D11InputLayout* pLayout{};
    D3D11_PRIMITIVE_TOPOLOGY Topology{};
    ID3D11VertexShader* pVertex{};
    ID3D11PixelShader* pPixel{};
    ID3D11GeometryShader* pGeometry{};
    ID3D11HullShader* pHull{};
    ID3D11DomainShader* pDomain{};
    ID3D11Buffer* pConstants{};
    ID3D11SamplerState* pSampler{};
    ID3D11ShaderResourceView* Views[kViews]{};
};
} // namespace

struct TerritoryPainter::Work
{
    TerritoryField Field;
    std::vector<TerritoryField::Place> Places; // the land is cut up for these
    std::vector<TerritoryField::Spot> Cities;
    Com<ID3DBlob> Vertex, Pixel, Under;
};

std::shared_ptr<TerritoryPainter::Work> TerritoryPainter::DoWork(std::shared_ptr<Work> apBefore, std::vector<TerritoryField::Spot> aCities, std::vector<TerritoryField::Place> aPlaces, std::vector<uint8_t> aSides) noexcept
{
    auto work = std::move(apBefore);
    const bool cIsNew = !work;
    if (cIsNew)
    {
        const auto cCompile = [](const char* acpEntry, const char* acpKind, Com<ID3DBlob>& aCode) {
            Com<ID3DBlob> errors;
            const HRESULT cResult = D3DCompile(kTerritoryShader, std::strlen(kTerritoryShader), "territory", nullptr, nullptr, acpEntry, acpKind, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &aCode, &errors);
            if (FAILED(cResult))
                spdlog::error("Territories: {} doesn't compile: {}", acpEntry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no reason given");
            return SUCCEEDED(cResult);
        };
        work = std::make_shared<Work>();
        if (!work->Field.Unpack(kMapRuns, kMapWide, kMapHigh) || !cCompile("Corners", "vs_5_0", work->Vertex) || !cCompile("Paint", "ps_5_0", work->Pixel) || !cCompile("Under", "ps_5_0", work->Under))
            return nullptr;
    }
    if (cIsNew || work->Places != aPlaces || work->Cities != aCities)
    {
        work->Field.Divide(aCities, aPlaces);
        work->Places = std::move(aPlaces);
        work->Cities = std::move(aCities);
    }
    work->Field.Measure(aSides);
    return work;
}

bool TerritoryPainter::Create(ID3D11Device* apDevice, const Work& acWork) noexcept
{
    if (FAILED(apDevice->CreateVertexShader(acWork.Vertex->GetBufferPointer(), acWork.Vertex->GetBufferSize(), nullptr, &m_vertex)) || FAILED(apDevice->CreatePixelShader(acWork.Pixel->GetBufferPointer(), acWork.Pixel->GetBufferSize(), nullptr, &m_pixel)) ||
        FAILED(apDevice->CreatePixelShader(acWork.Under->GetBufferPointer(), acWork.Under->GetBufferSize(), nullptr, &m_under)))
        return false;

    static_assert(sizeof(Look) % 16 == 0);
    const CD3D11_BUFFER_DESC cBuffer(sizeof(Look), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
    CD3D11_BLEND_DESC blend{CD3D11_DEFAULT{}}; // no mixing, the shader does that
    blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
    CD3D11_DEPTH_STENCIL_DESC depth{CD3D11_DEFAULT{}};
    depth.DepthEnable = FALSE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    CD3D11_RASTERIZER_DESC raster{CD3D11_DEFAULT{}};
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = FALSE;
    if (FAILED(apDevice->CreateBuffer(&cBuffer, nullptr, &m_constants)) || FAILED(apDevice->CreateBlendState(&blend, &m_blend)) || FAILED(apDevice->CreateDepthStencilState(&depth, &m_noDepth)) || FAILED(apDevice->CreateRasterizerState(&raster, &m_raster)))
        return false;

    // A single point for where the player points, and copies of it that can be read
    const CD3D11_TEXTURE2D_DESC cSpot(DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 1, 1, 1, D3D11_BIND_RENDER_TARGET);
    const CD3D11_TEXTURE2D_DESC cAnswer(DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 1, 1, 1, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
    if (FAILED(apDevice->CreateTexture2D(&cSpot, nullptr, &m_spot)) || FAILED(apDevice->CreateRenderTargetView(m_spot.Get(), nullptr, &m_spotView)))
        return false;
    for (auto& answer : m_answers)
    {
        if (FAILED(apDevice->CreateTexture2D(&cAnswer, nullptr, &answer)))
            return false;
    }

    return CreateWater(apDevice) && CreateMap(apDevice, acWork.Field);
}

// Where water is, in every size down to a single point: from far away a river is thinner than a pixel, and must not flicker
bool TerritoryPainter::CreateWater(ID3D11Device* apDevice) noexcept
{
    static_assert(kWaterWide == kMapWide * 4 && kWaterHigh == kMapHigh * 4);
    std::vector<std::vector<uint8_t>> sizes(1);
    sizes[0].reserve(size_t(kWaterWide) * kWaterHigh);
    for (size_t i = 0; i < std::size(kWaterRuns); ++i)
        sizes[0].insert(sizes[0].end(), kWaterRuns[i], i % 2 ? 255 : 0);
    if (sizes[0].size() != size_t(kWaterWide) * kWaterHigh)
        return false;
    std::vector<D3D11_SUBRESOURCE_DATA> data{{sizes[0].data(), kWaterWide, 0}};
    for (uint32_t wide = kWaterWide, high = kWaterHigh; wide > 1 || high > 1;)
    {
        const uint32_t cWas = wide, cWasHigh = high;
        wide = std::max(1u, wide / 2), high = std::max(1u, high / 2);
        std::vector<uint8_t> next(size_t(wide) * high);
        const std::vector<uint8_t>& from = sizes.back();
        for (uint32_t y = 0; y < high; ++y)
        {
            const uint8_t *cpLow = from.data() + size_t(std::min(y * 2, cWasHigh - 1)) * cWas, *cpUp = from.data() + size_t(std::min(y * 2 + 1, cWasHigh - 1)) * cWas;
            for (uint32_t x = 0; x < wide; ++x)
            {
                const uint32_t cLeft = std::min(x * 2, cWas - 1), cRight = std::min(x * 2 + 1, cWas - 1);
                next[size_t(y) * wide + x] = static_cast<uint8_t>((cpLow[cLeft] + cpLow[cRight] + cpUp[cLeft] + cpUp[cRight] + 2) / 4);
            }
        }
        sizes.push_back(std::move(next));
        data.push_back({sizes.back().data(), wide, 0});
    }
    const CD3D11_TEXTURE2D_DESC cKind(DXGI_FORMAT_R8_UNORM, kWaterWide, kWaterHigh, 1, static_cast<UINT>(data.size()), D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
    CD3D11_SAMPLER_DESC smooth{CD3D11_DEFAULT{}}; // between the points and the sizes, and nothing beyond the edge
    Com<ID3D11Texture2D> texture;
    return SUCCEEDED(apDevice->CreateTexture2D(&cKind, data.data(), &texture)) && SUCCEEDED(apDevice->CreateShaderResourceView(texture.Get(), nullptr, &m_water)) && SUCCEEDED(apDevice->CreateSamplerState(&smooth, &m_smooth));
}

bool TerritoryPainter::CreateMap(ID3D11Device* apDevice, const TerritoryField& acField) noexcept
{
    const CD3D11_TEXTURE2D_DESC cKind(DXGI_FORMAT_R8G8B8A8_UINT, acField.Wide, acField.High, 1, 1, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
    const D3D11_SUBRESOURCE_DATA cData{acField.Picture.data(), acField.Wide * 4, 0};
    Com<ID3D11Texture2D> texture;
    Com<ID3D11ShaderResourceView> map;
    if (FAILED(apDevice->CreateTexture2D(&cKind, &cData, &texture)) || FAILED(apDevice->CreateShaderResourceView(texture.Get(), nullptr, &map)))
        return false; // the old one stays
    m_map = std::move(map);
    return true;
}

void TerritoryPainter::SetPlaces(std::vector<TerritoryField::Spot> aCities, std::vector<TerritoryField::Place> aPlaces) noexcept
{
    if (aPlaces == m_places && aCities == m_cities)
        return;
    m_cities = std::move(aCities);
    m_places = std::move(aPlaces);
    m_isStale = true;
}

uint8_t TerritoryPainter::LandAt(float aX, float aY) const noexcept
{
    const float cX = (aX - kMapLeft) / kMapPoint, cY = (aY - kMapBottom) / kMapPoint;
    if (cX < 0.f || cY < 0.f || cX >= static_cast<float>(kMapWide) || cY >= static_cast<float>(kMapHigh) || m_ids.empty())
        return TerritoryField::kNobody;
    return m_ids[static_cast<size_t>(cY) * kMapWide + static_cast<size_t>(cX)];
}

bool TerritoryPainter::Prepare(ID3D11Device* apDevice, const std::vector<uint8_t>& acSides) noexcept
{
    if (m_hasFailed || !apDevice)
        return false;
    const bool cHasMap = m_map != nullptr;
    if (!m_work.valid())
    {
        if (!cHasMap || m_isStale || acSides != m_shown)
        {
            m_wanted = acSides;
            m_isStale = false;
            m_work = std::async(std::launch::async, &TerritoryPainter::DoWork, std::exchange(m_done, nullptr), m_cities, m_places, acSides);
        }
        return cHasMap;
    }
    if (m_work.wait_for(0s) != std::future_status::ready)
        return cHasMap;
    m_done = m_work.get();
    if (!cHasMap)
        m_hasFailed = !m_done || !Create(apDevice, *m_done);
    else
        m_hasFailed = !m_done || !CreateMap(apDevice, m_done->Field);
    if (m_hasFailed)
    {
        m_map.Reset();
        spdlog::error("Territories: this graphics card can't paint them, the map stays as it is");
        return false;
    }
    m_shown = m_wanted;
    m_middles = m_done->Field.Middles;
    m_ids = m_done->Field.Ids;
    return true;
}

// What is on the screen so far: nothing can be read while it's being drawn into, so this is a copy
bool TerritoryPainter::CopyPicture(ID3D11DeviceContext* apContext, ID3D11RenderTargetView* apTarget) noexcept
{
    Com<ID3D11Resource> resource;
    apTarget->GetResource(&resource);
    Com<ID3D11Texture2D> texture;
    if (!resource || FAILED(resource.As(&texture)))
        return false;
    D3D11_TEXTURE2D_DESC kind{}, own{};
    texture->GetDesc(&kind);
    if (m_picture)
        m_picture->GetDesc(&own);
    if (!m_picture || own.Width != kind.Width || own.Height != kind.Height || own.Format != kind.Format)
    {
        D3D11_RENDER_TARGET_VIEW_DESC target{};
        apTarget->GetDesc(&target);
        Com<ID3D11Device> device;
        apContext->GetDevice(&device);
        const CD3D11_TEXTURE2D_DESC cKind(kind.Format, kind.Width, kind.Height, 1, 1, D3D11_BIND_SHADER_RESOURCE);
        const CD3D11_SHADER_RESOURCE_VIEW_DESC cView(D3D11_SRV_DIMENSION_TEXTURE2D, target.Format, 0, 1);
        m_pictureView.Reset();
        if (kind.SampleDesc.Count != 1 || FAILED(device->CreateTexture2D(&cKind, nullptr, m_picture.ReleaseAndGetAddressOf())) || FAILED(device->CreateShaderResourceView(m_picture.Get(), &cView, &m_pictureView)))
        {
            m_picture.Reset();
            return false;
        }
        spdlog::info("Territories: picture of {} x {}, format {} seen as {}", kind.Width, kind.Height, static_cast<int>(kind.Format), static_cast<int>(target.Format));
    }
    apContext->CopySubresourceRegion(m_picture.Get(), 0, 0, 0, 0, texture.Get(), 0, nullptr);
    return true;
}

void TerritoryPainter::Paint(ID3D11DeviceContext* apContext, ID3D11ShaderResourceView* apDepth, const float (*acpWorldToCam)[4], Look& aLook) noexcept
{
    if (!apContext || !apDepth || !acpWorldToCam || !m_map || !Invert(acpWorldToCam, aLook.ToWorld))
        return;
    Com<ID3D11RenderTargetView> target;
    apContext->OMGetRenderTargets(1, &target, nullptr);
    if (!target || !CopyPicture(apContext, target.Get()))
        return;
    D3D11_TEXTURE2D_DESC size{};
    m_picture->GetDesc(&size);

    aLook.Left = kMapLeft;
    aLook.Bottom = kMapBottom;
    aLook.PerWide = 1.f / (kMapPoint * static_cast<float>(kMapWide));
    aLook.PerHigh = 1.f / (kMapPoint * static_cast<float>(kMapHigh));
    // How wide the camera sees is in the length of its first line
    const float* cpX = acpWorldToCam[0];
    aLook.PixelAt1 = 2.f / (static_cast<float>(size.Width) * std::max(0.01f, std::sqrt(cpX[0] * cpX[0] + cpX[1] * cpX[1] + cpX[2] * cpX[2])));

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(apContext->Map(m_constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        return;
    std::memcpy(mapped.pData, &aLook, sizeof(aLook));
    apContext->Unmap(m_constants.Get(), 0);

    Restore restore(apContext);
    ID3D11RenderTargetView* const cpTarget = target.Get();
    apContext->OMSetRenderTargets(1, &cpTarget, nullptr);
    apContext->OMSetBlendState(m_blend.Get(), nullptr, 0xFFFFFFFF);
    apContext->OMSetDepthStencilState(m_noDepth.Get(), 0);
    apContext->RSSetState(m_raster.Get());
    const D3D11_VIEWPORT cPort{0.f, 0.f, static_cast<float>(size.Width), static_cast<float>(size.Height), 0.f, 1.f};
    apContext->RSSetViewports(1, &cPort);
    apContext->IASetInputLayout(nullptr);
    apContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    apContext->VSSetShader(m_vertex.Get(), nullptr, 0);
    apContext->GSSetShader(nullptr, nullptr, 0);
    apContext->HSSetShader(nullptr, nullptr, 0);
    apContext->DSSetShader(nullptr, nullptr, 0);
    apContext->PSSetShader(m_pixel.Get(), nullptr, 0);
    ID3D11ShaderResourceView* const cViews[Restore::kViews]{apDepth, m_pictureView.Get(), m_map.Get(), m_water.Get()};
    apContext->PSSetSamplers(0, 1, m_smooth.GetAddressOf());
    apContext->PSSetShaderResources(0, Restore::kViews, cViews);
    apContext->PSSetConstantBuffers(0, 1, m_constants.GetAddressOf());
    apContext->Draw(3, 0);
    if (aLook.AtX >= 0.f)
        Ask(apContext);
    else
        m_isPointed = false;
    // Nothing of the game may still be bound for reading when it draws into it again
    ID3D11ShaderResourceView* const cNone[Restore::kViews]{};
    apContext->PSSetShaderResources(0, Restore::kViews, cNone);
}

// The same picture and the same numbers as for the colors, into a single point, and read a few pictures later: nothing waits for the card
void TerritoryPainter::Ask(ID3D11DeviceContext* apContext) noexcept
{
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (m_isAsked[m_turn])
    {
        if (FAILED(apContext->Map(m_answers[m_turn].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped)))
            return; // still busy, the next time
        const float* const cpSpot = static_cast<const float*>(mapped.pData);
        m_isPointed = cpSpot[2] > 0.5f;
        m_pointedX = cpSpot[0], m_pointedY = cpSpot[1];
        apContext->Unmap(m_answers[m_turn].Get(), 0);
    }
    ID3D11RenderTargetView* const cpTarget = m_spotView.Get();
    apContext->OMSetRenderTargets(1, &cpTarget, nullptr);
    const D3D11_VIEWPORT cPort{0.f, 0.f, 1.f, 1.f, 0.f, 1.f};
    apContext->RSSetViewports(1, &cPort);
    apContext->PSSetShader(m_under.Get(), nullptr, 0);
    apContext->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    apContext->Draw(3, 0);
    apContext->CopyResource(m_answers[m_turn].Get(), m_spot.Get());
    m_isAsked[m_turn] = true;
    m_turn = (m_turn + 1) % kAnswers;
}

void TerritoryPainter::Probe(ID3D11DeviceContext* apContext, ID3D11ShaderResourceView* apDepth, const float (*acpWorldToCam)[4]) noexcept
{
    Com<ID3D11RenderTargetView> target;
    Com<ID3D11DepthStencilView> bound;
    apContext->OMGetRenderTargets(1, &target, &bound);
    Com<ID3D11Resource> resource, boundResource;
    apDepth->GetResource(&resource);
    if (bound)
        bound->GetResource(&boundResource);
    Com<ID3D11Texture2D> texture;
    resource.As(&texture);
    D3D11_TEXTURE2D_DESC kind{};
    texture->GetDesc(&kind);
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    apDepth->GetDesc(&view);
    spdlog::info("Territories probe: depth {} x {} format {} seen as {}, the same bound now: {}, a target: {}", kind.Width, kind.Height, static_cast<int>(kind.Format), static_cast<int>(view.Format), resource == boundResource, target != nullptr);
    for (int r = 0; r < 4; ++r)
        spdlog::info("Territories probe: camera {:.6g} {:.6g} {:.6g} {:.6g}", acpWorldToCam[r][0], acpWorldToCam[r][1], acpWorldToCam[r][2], acpWorldToCam[r][3]);

    Com<ID3D11Device> device;
    apContext->GetDevice(&device);
    kind.Usage = D3D11_USAGE_STAGING;
    kind.BindFlags = 0;
    kind.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    kind.MiscFlags = 0;
    Com<ID3D11Texture2D> copy;
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(device->CreateTexture2D(&kind, nullptr, &copy)))
        return;
    apContext->CopyResource(copy.Get(), texture.Get());
    if (FAILED(apContext->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        return;
    const auto cRead = [&](uint32_t aX, uint32_t aY) {
        const uint8_t* cpRow = static_cast<const uint8_t*>(mapped.pData) + size_t(mapped.RowPitch) * aY;
        if (kind.Format == DXGI_FORMAT_R24G8_TYPELESS || kind.Format == DXGI_FORMAT_D24_UNORM_S8_UINT)
            return static_cast<float>(reinterpret_cast<const uint32_t*>(cpRow)[aX] & 0xFFFFFF) / 16777215.f;
        if (kind.Format == DXGI_FORMAT_R32G8X24_TYPELESS || kind.Format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT)
            return reinterpret_cast<const float*>(cpRow)[aX * 2];
        return reinterpret_cast<const float*>(cpRow)[aX];
    };
    float toWorld[4][4]{};
    const bool cCan = Invert(acpWorldToCam, toWorld);
    for (uint32_t i = 0; i < 9; ++i)
    {
        const uint32_t cX = kind.Width * (1 + 2 * (i % 3)) / 6, cY = kind.Height * (1 + 2 * (i / 3)) / 6;
        const float cDepth = cRead(cX, cY);
        const float cClip[4]{(float(cX) + 0.5f) / float(kind.Width) * 2.f - 1.f, 1.f - (float(cY) + 0.5f) / float(kind.Height) * 2.f, cDepth, 1.f};
        float at[4]{};
        for (int r = 0; r < 4 && cCan; ++r)
            at[r] = toWorld[r][0] * cClip[0] + toWorld[r][1] * cClip[1] + toWorld[r][2] * cClip[2] + toWorld[r][3];
        spdlog::info("Territories probe: at {} {} depth {:.7f} is {:.0f} {:.0f} {:.0f}", cX, cY, cDepth, at[0] / at[3], at[1] / at[3], at[2] / at[3]);
    }
    for (const auto& middle : kHoldMiddles)
    {
        float clip[4]{};
        for (int r = 0; r < 4; ++r)
            clip[r] = acpWorldToCam[r][0] * middle.X + acpWorldToCam[r][1] * middle.Y + acpWorldToCam[r][2] * middle.Z + acpWorldToCam[r][3];
        const float cX = clip[0] / clip[3], cY = clip[1] / clip[3];
        if (clip[3] <= 0.f || std::abs(cX) >= 1.f || std::abs(cY) >= 1.f)
            continue;
        const uint32_t cPx = uint32_t((cX + 1.f) * 0.5f * float(kind.Width)), cPy = uint32_t((1.f - cY) * 0.5f * float(kind.Height));
        spdlog::info("Territories probe: hold {:.0f} {:.0f} {:.0f} at {} {}, depth should be {:.7f} and is {:.7f}", middle.X, middle.Y, middle.Z, cPx, cPy, clip[2] / clip[3], cRead(cPx, cPy));
    }
    apContext->Unmap(copy.Get(), 0);
}
