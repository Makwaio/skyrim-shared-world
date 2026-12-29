#pragma once

#include <Structs/BattleGround.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

/**
 * @brief Where the soldiers of a city, a village or a camp come from: the doors they step out of, and the flat place outside of it
 * where they gather and walk around until there are enough of them.
 *
 * A village can be taken as a city can, without the city that it belongs to on the first day. BattleRoad::Of() behind kRounds is the way
 * from the last of the doors to the gathering place and around it, the others get to it by themselves.
 */
struct BattleMuster
{
    struct Door
    {
        BattleGround::Point At; // in front of it
        int16_t Turn{};         // degrees, with the house behind them
    };

    enum class Kind : uint8_t
    {
        kCity,    // with walls
        kTown,    // without
        kVillage,
        kHome,    // of somebody from outside with a whole land behind it
        kCamp,
        kBuilt,   // nobody comes out before somebody has put up a barracks
    };

    const char* cpName{}; // one word, small letters
    Kind Is{};
    size_t Hold{};        // the place on the map of BattleRoad they march from
    std::span<const Door> Doors; // none: they come down the road
    BattleGround::Point Middle;
    std::span<const BattleGround::Point> Way;
    std::span<const BattleGround::Point> Ring;
    // Only of a village
    const char* cpTitle{};
    size_t City{};     // it belongs to
    uint32_t Folk{};   // grown-ups who live there
    std::span<const BattleGround::Point> Poles; // for flags, the main one last

    // The cities first, in the order of BattleGround::All(), nine villages, the camps, and whatever was built later. New ones only at the end
    [[nodiscard]] static std::span<const BattleMuster> All() noexcept;
    // The one whose soldiers march from there. nullptr when there's none
    [[nodiscard]] static const BattleMuster* At(size_t aPlace) noexcept;
    // Where the flags of a city or a village stand, so many of them, the main one last. None for a place that has no spots for them yet
    [[nodiscard]] static std::vector<BattleGround::Point> FlagsAt(size_t aPlace, size_t aCount) noexcept;
    // In a city a flag stands at one of the goals of its ground: which
    [[nodiscard]] static size_t FlagGoal(size_t aCity, size_t aFlag, size_t aCount) noexcept;
};
