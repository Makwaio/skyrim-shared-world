#pragma once

#include "TerritoryField.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <future>
#include <memory>
#include <vector>

/**
 * @brief Paints the territories onto the land of the open world map.
 *
 * The picture of the map is finished and its markers aren't drawn yet at that moment. How far away each point of the picture is says where in
 * the world it lies, and that says whose land it is. So the colors lie on the mountains and stop at the coast by themselves. The same picture
 * of how far things are says where in the world the player points.
 */
struct TerritoryPainter
{
    struct Color
    {
        float R{}, G{}, B{}, A{};
    };
    struct Glow
    {
        float X{}, Y{}, Reach{}, Strength{};
    };
    static constexpr size_t kGlows = 12;
    // What the shader gets, so sizes and order are the same as in there
    struct Look
    {
        float ToWorld[4][4]{};
        float Left{}, Bottom{}, PerWide{}, PerHigh{}; // of the map
        float Time{}, Strength{}, PixelAt1{}, Glows{}; // how large a pixel is one unit away
        float AtX{-1.f}, AtY{-1.f}, OffX{}, OffY{};    // where the player points (below 0: nowhere), and how far the camera is shifted this time
        float Pointed{}, Shows{}, Spare[2]{};          // the piece of land under the pointer, and how much that shows
        std::array<Color, TerritoryField::kIds> Fill{}; // of every piece of land. A: how much of it
        std::array<Color, TerritoryField::kIds> Edge{}; // A: which side, two with the same have no border between them. A half more: with stripes
        std::array<Glow, kGlows> Glowing{};
    };

    // What the land is cut up for, see TerritoryField. Takes effect with the next Prepare
    void SetPlaces(std::vector<TerritoryField::Spot> aCities, std::vector<TerritoryField::Place> aPlaces) noexcept;
    // True once there's something to paint with. acSides: who has each piece of land, by its number. After a change the old borders stay
    // until the new ones are measured, that takes a moment
    [[nodiscard]] bool Prepare(ID3D11Device* apDevice, const std::vector<uint8_t>& acSides) noexcept;
    // The ones the borders were measured with
    [[nodiscard]] const std::vector<uint8_t>& Shown() const noexcept { return m_shown; }
    // Where the flag of each piece of land stands, in points of the map. X below 0: it has no land
    [[nodiscard]] const std::array<TerritoryField::Spot, TerritoryField::kIds>& Middles() const noexcept { return m_middles; }
    // Which piece of land lies there, TerritoryField::kNobody for none
    [[nodiscard]] uint8_t LandAt(float aX, float aY) const noexcept;
    // Where in the world the player pointed a moment ago, see Look::AtX
    [[nodiscard]] bool GetPointed(float& aX, float& aY) const noexcept
    {
        aX = m_pointedX, aY = m_pointedY;
        return m_isPointed;
    }
    // Into whatever is being drawn into right now. acWorldToCam: the camera of the map
    void Paint(ID3D11DeviceContext* apContext, ID3D11ShaderResourceView* apDepth, const float (*acpWorldToCam)[4], Look& aLook) noexcept;
    // Test only: what the picture says about a place, and what it should say
    void Probe(ID3D11DeviceContext* apContext, ID3D11ShaderResourceView* apDepth, const float (*acpWorldToCam)[4]) noexcept;

  private:
    template <class T> using Com = Microsoft::WRL::ComPtr<T>;

    struct Work; // what takes a while and isn't done on the thread that draws
    // apBefore: the last one, so that the land is only cut up again when the places change
    [[nodiscard]] static std::shared_ptr<Work> DoWork(std::shared_ptr<Work> apBefore, std::vector<TerritoryField::Spot> aCities, std::vector<TerritoryField::Place> aPlaces, std::vector<uint8_t> aSides) noexcept;
    bool Create(ID3D11Device* apDevice, const Work& acWork) noexcept;
    bool CreateMap(ID3D11Device* apDevice, const TerritoryField& acField) noexcept;
    bool CreateWater(ID3D11Device* apDevice) noexcept;
    bool CopyPicture(ID3D11DeviceContext* apContext, ID3D11RenderTargetView* apTarget) noexcept;
    void Ask(ID3D11DeviceContext* apContext) noexcept; // the point under the pointer

    bool m_hasFailed{};
    std::future<std::shared_ptr<Work>> m_work;
    std::shared_ptr<Work> m_done; // kept for the next time the borders change
    std::vector<uint8_t> m_shown, m_wanted;
    std::vector<TerritoryField::Spot> m_cities;
    std::vector<TerritoryField::Place> m_places;
    bool m_isStale{}; // the places are others than the ones measured
    std::array<TerritoryField::Spot, TerritoryField::kIds> m_middles{};
    std::vector<uint8_t> m_ids;
    Com<ID3D11VertexShader> m_vertex;
    Com<ID3D11PixelShader> m_pixel, m_under;
    // The answer of the graphics card comes a few pictures later, so there are some to take turns
    static constexpr size_t kAnswers = 3;
    Com<ID3D11Texture2D> m_spot;
    Com<ID3D11RenderTargetView> m_spotView;
    std::array<Com<ID3D11Texture2D>, kAnswers> m_answers;
    std::array<bool, kAnswers> m_isAsked{};
    size_t m_turn{};
    float m_pointedX{}, m_pointedY{};
    bool m_isPointed{};
    Com<ID3D11Buffer> m_constants;
    Com<ID3D11BlendState> m_blend;
    Com<ID3D11DepthStencilState> m_noDepth;
    Com<ID3D11RasterizerState> m_raster;
    Com<ID3D11ShaderResourceView> m_map, m_water;
    Com<ID3D11SamplerState> m_smooth;
    Com<ID3D11Texture2D> m_picture;
    Com<ID3D11ShaderResourceView> m_pictureView;
};
