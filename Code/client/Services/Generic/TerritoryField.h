#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

/**
 * @brief Which land of the world map belongs to which place, and how far every spot of it is from the border (see TerritoryService).
 *
 * The map comes as runs of (length, hold): one byte each, a length of 255 goes on in the next run. Hold 0 to 8 as in BattleGround::All, 9 is
 * nobody's. Every village, and whatever else can be taken, gets the land around it out of the hold it lies in. What is left of a hold is its
 * city's. Every piece of land has a number: 0 to 8 what the cities keep, 9 nobody's, from 10 the places in the order they are given.
 */
struct TerritoryField
{
    static constexpr size_t kHolds = 9;
    static constexpr uint8_t kNobody = 9;
    static constexpr uint8_t kFirstPlace = 10;
    static constexpr size_t kIds = 128; // the shader has a color for each
    static constexpr float kFar = 31.f; // in points of the map: farther from a border than that is all the same

    // In points of the map from its south west corner
    struct Spot
    {
        float X{-1.f}, Y{-1.f};

        bool operator==(const Spot&) const noexcept = default;
    };
    struct Place
    {
        Spot At;
        float Reach{}; // how far its land goes at most
        std::vector<Spot> Own; // a border somebody has drawn: then exactly what lies inside is its land, whatever Reach says

        bool operator==(const Place&) const noexcept = default;
    };

    uint32_t Wide{}, High{};
    std::vector<uint8_t> Holds; // the hold of every point, row by row from the south
    std::vector<uint8_t> Ids;   // and its piece of land
    // For the shader, four bytes a point: its piece, how far it is to other land and to another side's, both in eighths of a point
    std::vector<uint8_t> Picture;
    // Where the flag of each piece of land stands: deep inside of it and as near to its middle as that allows. X below 0: it has no land
    std::array<Spot, kIds> Middles{};

    [[nodiscard]] bool Unpack(std::span<const uint8_t> acRuns, uint32_t aWide, uint32_t aHigh) noexcept;
    // acCities: where the nine are, what lies closer to them than to a place stays theirs
    void Divide(std::span<const Spot> acCities, std::span<const Place> acPlaces) noexcept;
    // acSides: who has each piece of land, by its number
    void Measure(std::span<const uint8_t> acSides) noexcept;
};
