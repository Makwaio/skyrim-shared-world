#include <TiltedOnlinePCH.h>

#include <Renderer.h>


#include <d3d11.h>
#include <dxgi1_3.h>
#include <intrin.h>
#include <fstream>
#include <map>
#include <set>
#include <mutex>

// Only for tests ("@gpu"): which textures and buffers the game makes and never lets go of, by size and by who made them.
// Counts from the first call on.
namespace
{
struct Count
{
    int64_t Made{};
    int64_t Alive{};
    int64_t Bytes{};
    std::set<void*> Where;
};
std::mutex s_lock;
std::map<std::string, Count> s_counts;

struct Tag final : IUnknown
{
    std::atomic<ULONG> Refs{1};
    std::string Key;
    int64_t Size;
    void* At;
    Tag(std::string aKey, int64_t aSize, void* apAt)
        : Key(std::move(aKey))
        , Size(aSize)
        , At(apAt)
    {
        std::lock_guard _(s_lock);
        auto& count = s_counts[Key];
        ++count.Made;
        ++count.Alive;
        count.Bytes += Size;
        count.Where.insert(At);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++Refs; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG cLeft = --Refs;
        if (!cLeft)
        {
            {
                std::lock_guard _(s_lock);
                auto& count = s_counts[Key];
                --count.Alive;
                count.Bytes -= Size;
                count.Where.erase(At);
            }
            delete this;
        }
        return cLeft;
    }
};

constexpr GUID kTag{0x7a1f5c11, 0x40c2, 0x4b0e, {0x91, 0x17, 0x55, 0x2e, 0x6d, 0x0a, 0x31, 0x90}};

std::string Callers() noexcept
{
    void* frames[14]{};
    const auto cCount = RtlCaptureStackBackTrace(2, 14, frames, nullptr);
    const auto cBase = reinterpret_cast<uintptr_t>(GetModuleHandleA(nullptr));
    std::string text;
    int shown = 0;
    for (uint32_t i = 0; i < cCount && shown < 6; ++i)
    {
        const auto cAt = reinterpret_cast<uintptr_t>(frames[i]) - cBase;
        if (cAt < 0x4000000)
        {
            text += fmt::format(" {:X}", cAt);
            ++shown;
        }
    }
    return text;
}

bool Peek(const void* apFrom, void* apTo, size_t aSize) noexcept
{
    const auto cFrom = reinterpret_cast<uintptr_t>(apFrom);
    SIZE_T got = 0;
    return cFrom > 0x10000 && cFrom < 0x7FFFFFFF0000 && ReadProcessMemory(GetCurrentProcess(), apFrom, apTo, aSize, &got) && got == aSize;
}

// The file a texture comes from is somewhere on the stack of the function that loads it
bool IsTextureName(const void* apText, char* apOut) noexcept
{
    if (!Peek(apText, apOut, 160))
        return false;
    for (int i = 0; i < 160; ++i)
    {
        const char c = apOut[i];
        if (!c)
            return i > 6 && _stricmp(apOut + i - 4, ".dds") == 0;
        if (c < 32 || c > 126)
            return false;
    }
    return false;
}

bool FindName(void* apStack, char* apOut) noexcept
{
    void* stack[400]{};
    int count = 400;
    while (count >= 50 && !Peek(apStack, stack, count * sizeof(void*)))
        count /= 2;
    if (count < 50)
        return false;
    for (int i = 0; i < count; ++i)
    {
        void* inner[10]{};
        if (!Peek(stack[i], inner, sizeof(inner)))
            continue;
        if (IsTextureName(stack[i], apOut))
            return true;
        for (const int cAt : {0, 2, 3, 8, 9})
        {
            if (IsTextureName(inner[cAt], apOut))
                return true;
        }
    }
    return false;
}

void Put(ID3D11DeviceChild* apChild, std::string aKey, int64_t aSize) noexcept
{
    auto* pTag = new Tag(std::move(aKey), aSize, apChild);
    apChild->SetPrivateDataInterface(kTag, pTag);
    pTag->Release();
}

using TRef = ULONG(STDMETHODCALLTYPE*)(IUnknown*);
std::map<void*, std::vector<std::string>> s_textureCalls;
TRef s_texAddRef = nullptr;
TRef s_texRelease = nullptr;
ULONG STDMETHODCALLTYPE HookTexAddRef(IUnknown* apTexture);
ULONG STDMETHODCALLTYPE HookTexRelease(IUnknown* apTexture);

using TCreateBuffer = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_BUFFER_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Buffer**);
using TCreateTexture2D = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
TCreateBuffer s_createBuffer = nullptr;
TCreateTexture2D s_createTexture = nullptr;

HRESULT STDMETHODCALLTYPE HookCreateBuffer(ID3D11Device* apDevice, const D3D11_BUFFER_DESC* apDesc, const D3D11_SUBRESOURCE_DATA* apData, ID3D11Buffer** appOut)
{
    const auto cResult = s_createBuffer(apDevice, apDesc, apData, appOut);
    if (SUCCEEDED(cResult) && appOut && *appOut)
        Put(*appOut, fmt::format("buffer bind {:X} usage {}{}", apDesc->BindFlags, static_cast<int>(apDesc->Usage), Callers()), apDesc->ByteWidth);
    return cResult;
}

HRESULT STDMETHODCALLTYPE HookCreateTexture2D(ID3D11Device* apDevice, const D3D11_TEXTURE2D_DESC* apDesc, const D3D11_SUBRESOURCE_DATA* apData, ID3D11Texture2D** appOut)
{
    const auto cResult = s_createTexture(apDevice, apDesc, apData, appOut);
    if (SUCCEEDED(cResult) && appOut && *appOut)
    {
        if (!s_texAddRef)
        {
            void** pTable = *reinterpret_cast<void***>(*appOut);
            s_texAddRef = reinterpret_cast<TRef>(pTable[1]);
            s_texRelease = reinterpret_cast<TRef>(pTable[2]);
            DWORD old = 0;
            VirtualProtect(pTable, 3 * sizeof(void*), PAGE_READWRITE, &old);
            pTable[1] = reinterpret_cast<void*>(&HookTexAddRef);
            pTable[2] = reinterpret_cast<void*>(&HookTexRelease);
            VirtualProtect(pTable, 3 * sizeof(void*), old, &old);
        }
        {
            std::lock_guard _(s_lock);
            s_textureCalls[*appOut].clear();
        }
        const int cFormat = static_cast<int>(apDesc->Format);
        const bool cHalf = (cFormat >= 70 && cFormat <= 72) || (cFormat >= 79 && cFormat <= 81);
        const bool cBlock = (cFormat >= 70 && cFormat <= 84) || (cFormat >= 94 && cFormat <= 99);
        const int64_t cSize = static_cast<int64_t>(apDesc->Width) * apDesc->Height * apDesc->ArraySize * (cHalf ? 1 : cBlock ? 2 : 8) / 2 * (apDesc->MipLevels == 1 ? 3 : 4) / 3;
        char name[201]{};
        uint64_t hash = 14695981039346656037ull;
        if (apData && apData->pSysMem)
        {
            uint8_t bytes[4096]{};
            const size_t cTotal = std::min<size_t>(sizeof(bytes), size_t(apData->SysMemPitch) * (cBlock ? apDesc->Height / 4 : apDesc->Height));
            const auto* pMiddle = static_cast<const uint8_t*>(apData->pSysMem) + (size_t(apData->SysMemPitch) * (cBlock ? apDesc->Height / 4 : apDesc->Height) - cTotal) / 2;
            if (Peek(pMiddle, bytes, cTotal))
                for (const auto cByte : bytes)
                    hash = (hash ^ cByte) * 1099511628211ull;
        }
        const bool cNamed = apData && FindName(_AddressOfReturnAddress(), name);
        Put(*appOut, fmt::format("texture {}x{} format {} {}", apDesc->Width, apDesc->Height, cFormat, cNamed ? std::string(name) : fmt::format("hash {:X}", hash)), cSize);
    }
    return cResult;
}

// What happened to each view: who added a use and who took one away
struct Life
{
    void* pResource{};
    bool Alive{true};
    std::vector<std::string> Calls;
};
std::map<void*, Life> s_lives;
TRef s_addRef = nullptr;
TRef s_release = nullptr;

void Note(void* apView, const char* acpWhat, ULONG aLeft) noexcept
{
    std::lock_guard _(s_lock);
    const auto it = s_lives.find(apView);
    if (it == s_lives.end() || !it->second.Alive)
        return;
    if (it->second.Calls.size() < 12)
        it->second.Calls.push_back(fmt::format("{}={} at{}", acpWhat, aLeft, Callers()));
    if (!aLeft)
        it->second.Alive = false;
}
ULONG STDMETHODCALLTYPE HookAddRef(IUnknown* apView)
{
    const auto cLeft = s_addRef(apView);
    Note(apView, "add", cLeft);
    return cLeft;
}
ULONG STDMETHODCALLTYPE HookRelease(IUnknown* apView)
{
    const auto cLeft = s_release(apView);
    Note(apView, "release", cLeft);
    return cLeft;
}

void NoteTexture(void* apTexture, const char* acpWhat, ULONG aLeft) noexcept
{
    std::lock_guard _(s_lock);
    const auto it = s_textureCalls.find(apTexture);
    if (it != s_textureCalls.end() && it->second.size() < 10)
        it->second.push_back(fmt::format("tex {}={} at{}", acpWhat, static_cast<int>(aLeft), Callers()));
}
ULONG STDMETHODCALLTYPE HookTexAddRef(IUnknown* apTexture)
{
    const auto cLeft = s_texAddRef(apTexture);
    NoteTexture(apTexture, "add", cLeft);
    return cLeft;
}
ULONG STDMETHODCALLTYPE HookTexRelease(IUnknown* apTexture)
{
    const auto cLeft = s_texRelease(apTexture);
    NoteTexture(apTexture, "release", cLeft);
    return cLeft;
}

using TCreateView = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, ID3D11Resource*, const D3D11_SHADER_RESOURCE_VIEW_DESC*, ID3D11ShaderResourceView**);
TCreateView s_createView = nullptr;

// The game keeps the view, not the texture itself
HRESULT STDMETHODCALLTYPE HookCreateView(ID3D11Device* apDevice, ID3D11Resource* apResource, const D3D11_SHADER_RESOURCE_VIEW_DESC* apDesc, ID3D11ShaderResourceView** appOut)
{
    const auto cResult = s_createView(apDevice, apResource, apDesc, appOut);
    if (SUCCEEDED(cResult) && appOut && *appOut && apResource)
    {
        if (!s_addRef)
        {
            void** pTable = *reinterpret_cast<void***>(*appOut);
            s_addRef = reinterpret_cast<TRef>(pTable[1]);
            s_release = reinterpret_cast<TRef>(pTable[2]);
            DWORD old = 0;
            VirtualProtect(pTable, 3 * sizeof(void*), PAGE_READWRITE, &old);
            pTable[1] = reinterpret_cast<void*>(&HookAddRef);
            pTable[2] = reinterpret_cast<void*>(&HookRelease);
            VirtualProtect(pTable, 3 * sizeof(void*), old, &old);
        }
        IUnknown* pTag = nullptr;
        UINT size = sizeof(pTag);
        if (SUCCEEDED(apResource->GetPrivateData(kTag, &size, &pTag)) && pTag)
        {
            auto* pOurs = static_cast<Tag*>(pTag);
            {
                std::lock_guard _(s_lock);
                auto& where = s_counts[pOurs->Key].Where;
                where.erase(pOurs->At);
                pOurs->At = *appOut;
                where.insert(pOurs->At);
                auto& life = s_lives[*appOut];
                life = Life{};
                life.pResource = apResource;
                life.Calls.push_back("made at" + Callers());
            }
            pTag->Release();
        }
    }
    return cResult;
}
} // namespace

void WriteGpuWatch(const std::string& acPath) noexcept
{
    if (!s_createBuffer)
    {
        auto* pDevice = BGSRenderer::GetDevice();
        if (!pDevice)
            return;
        void** pTable = *reinterpret_cast<void***>(pDevice);
        s_createBuffer = reinterpret_cast<TCreateBuffer>(pTable[3]);
        s_createTexture = reinterpret_cast<TCreateTexture2D>(pTable[5]);
        s_createView = reinterpret_cast<TCreateView>(pTable[7]);
        DWORD old = 0;
        VirtualProtect(pTable, 8 * sizeof(void*), PAGE_READWRITE, &old);
        pTable[3] = reinterpret_cast<void*>(&HookCreateBuffer);
        pTable[5] = reinterpret_cast<void*>(&HookCreateTexture2D);
        pTable[7] = reinterpret_cast<void*>(&HookCreateView);
        VirtualProtect(pTable, 8 * sizeof(void*), old, &old);
    }
    std::vector<std::pair<std::string, Count>> all;
    std::map<void*, Life> lives;
    std::map<void*, std::vector<std::string>> textureCalls;
    {
        
        std::lock_guard _(s_lock);
        lives = s_lives;
        textureCalls = s_textureCalls;
        all.assign(s_counts.begin(), s_counts.end());
    }
    std::sort(all.begin(), all.end(), [](const auto& acA, const auto& acB) { return acA.second.Bytes > acB.second.Bytes; });
    std::ofstream out(acPath, std::ios::trunc);
    int64_t bytes = 0, alive = 0;
    for (const auto& [key, count] : all)
    {
        bytes += count.Bytes;
        alive += count.Alive;
    }
    out << fmt::format("alive {} MB {}\n", alive, bytes >> 20);
    int64_t extra = 0, extraBytes = 0, reloaded = 0;
    for (const auto& [key, count] : all)
    {
        if (count.Alive > 1 && key.starts_with("texture"))
        {
            extra += count.Alive - 1;
            extraBytes += count.Bytes / count.Alive * (count.Alive - 1);
        }
        if (count.Made > 1)
            ++reloaded;
    }
    out << fmt::format("double textures {} MB {}, made more than once {} of {}\n", extra, extraBytes >> 20, reloaded, all.size());
    for (size_t i = 0; i < all.size() && i < 400; ++i)
        out << fmt::format("{} MB alive {} of {}: {}\n", all[i].second.Bytes >> 20, all[i].second.Alive, all[i].second.Made, all[i].first);
    out << "WHERE\n";
    for (const auto& [key, count] : all)
        if (count.Alive >= 4 && key.starts_with("texture"))
        {
            out << key << "|";
            for (auto* pAt : count.Where)
                out << fmt::format("{:X} ", reinterpret_cast<uintptr_t>(pAt));
            out << "\n";
            for (auto* pAt : count.Where)
            {
                const auto it = lives.find(pAt);
                if (it == lives.end())
                    continue;
                auto* pResource = static_cast<IUnknown*>(it->second.pResource);
                const int cUses = static_cast<int>(s_texAddRef(pResource)) - 1;
                s_texRelease(pResource);
                out << fmt::format("  view {:X} alive {} resource uses {}", reinterpret_cast<uintptr_t>(pAt), it->second.Alive, cUses);
                for (const auto& call : textureCalls[pResource])
                    out << " ; " << call;
                for (const auto& call : it->second.Calls)
                    out << " ; " << call;
                out << "\n";
            }
        }
}

void TryGpuFree(int aStep) noexcept
{
    auto* pDevice = BGSRenderer::GetDevice();
    ID3D11DeviceContext* pContext = nullptr;
    pDevice->GetImmediateContext(&pContext);
    if (aStep == 2)
        pContext->ClearState();
    pContext->Flush();
    if (aStep == 3)
    {
        IDXGIDevice3* pDxgi = nullptr;
        if (SUCCEEDED(pDevice->QueryInterface(__uuidof(IDXGIDevice3), reinterpret_cast<void**>(&pDxgi))))
        {
            pDxgi->Trim();
            pDxgi->Release();
        }
    }
    pContext->Release();
}
