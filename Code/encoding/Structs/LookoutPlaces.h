#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Where an outpost can stand (31/12/2026: places picked beforehand that see most of a territory, at most two in each). Whoever holds one with
// somebody in it sees two provinces far all around: the one it stands in, those that touch it, and those that touch these.
// A territory is one of the nine big ones, 0 to 8 as in BattleGround::All. A province is the land of one place in it.
struct LookoutPlace
{
    static constexpr uint8_t kNobody = 9;

    uint32_t Id{};
    int32_t X{}, Y{}, Z{}; // the ground under it
    int32_t Turn{};        // the way it looks, in degrees
    uint8_t Territory{};
    size_t Province{}; // the place of BattleRoad on whose land it stands
    float Sees{};      // how much of its territory lies open before it, 1 is all. Only for picking the place

    [[nodiscard]] static std::span<const LookoutPlace> All() noexcept;
    [[nodiscard]] static const LookoutPlace* Get(uint32_t aId) noexcept;
    [[nodiscard]] static const char* NameOf(uint8_t aTerritory) noexcept;
    [[nodiscard]] static uint8_t TerritoryAt(double aX, double aY) noexcept;
    // A bit for each outpost that sees that spot, by its Id
    [[nodiscard]] static uint32_t SeenFrom(double aX, double aY) noexcept;
    [[nodiscard]] static bool Covers(uint32_t aId, double aX, double aY) noexcept
    {
        return aId < 28 && (SeenFrom(aX, aY) >> aId & 1);
    }
    // Around everything one sees from there, in units of the world
    [[nodiscard]] static std::span<const int32_t[2]> EdgeOf(uint32_t aId) noexcept;
};
