#pragma once

#include <cstdint>
#include <istream>
#include <optional>
#include <unordered_map>

/**
 * @brief Where the open cities have a built floor high above the ground (streets on walls, stairs, terraces). When the game
 * loads close to a city, people at the edge of what is loaded can be there before their floor is, and drop to the ground
 * below it. Nobody can walk down there, so whoever stands there has fallen.
 *
 * The squares come from Data/TogetherOpenCities.txt, which is made from the walkways of the mod (mapwork/opencities/tools/floors.py)
 * and comes with it. Without that file nothing here does anything.
 */
struct CityFloors
{
    struct Spot
    {
        float X{}, Y{}, Z{};
    };

    // False when it isn't such a file or something in it is broken. Then there are no floors at all
    bool Read(std::istream& aFile) noexcept;
    // Where somebody at this place in Tamriel belongs, nothing if they're fine where they are
    [[nodiscard]] std::optional<Spot> WhereFrom(float aX, float aY, float aZ) const noexcept;
    [[nodiscard]] size_t Count() const noexcept { return m_squares.size(); }

  private:
    struct Square
    {
        int16_t Ground{}, Lowest{}; // the ground, and the lowest walkway around here
        int8_t ToX{}, ToY{};        // squares to the closest one with a walkway
        int16_t Floor{};            // how high that is
    };

    [[nodiscard]] static uint32_t KeyOf(int32_t aX, int32_t aY) noexcept { return static_cast<uint32_t>(aX & 0xFFFF) << 16 | static_cast<uint32_t>(aY & 0xFFFF); }

    float m_size{};
    float m_gap{};
    std::unordered_map<uint32_t, Square> m_squares;
};