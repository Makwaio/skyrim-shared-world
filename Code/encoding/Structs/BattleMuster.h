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
    const char* cpOwner{}; // whose it is on the first day, when that isn't who has its city

    // The cities first, in the order of BattleGround::All(), nine villages, the camps, and whatever was built later. New ones only at the end
    [[nodiscard]] static std::span<const BattleMuster> All() noexcept;
    // The one whose soldiers march from there. nullptr when there's none
    [[nodiscard]] static const BattleMuster* At(size_t aPlace) noexcept;
    // Where the flags of a city or a village stand, so many of them, the main one last. None for a place that has no spots for them yet
    [[nodiscard]] static std::vector<BattleGround::Point> FlagsAt(size_t aPlace, size_t aCount) noexcept;
    struct FlagLie // how the ring of a flag lies on the ground: degrees for SetAngle, units above its spot
    {
        float TiltX{}, TiltY{}, Lift{};
    };
    [[nodiscard]] static FlagLie LieOf(size_t aPlace, size_t aFlag, size_t aCount) noexcept;
    [[nodiscard]] static std::vector<BattleGround::Point> SpotsOf(size_t aPlace) noexcept; // where the flags stand, the main one last
    struct Outpost // beside a road that leads there, where a few of those who wait keep watch
    {
        size_t Hold{}; // the place
        BattleGround::Point At;
        int16_t Turn{}; // degrees, down the road and away from the place
        uint8_t Count{};
        BattleGround::Point Men[4]; // two who watch the road, then two at the fire
    };
    [[nodiscard]] static std::span<const Outpost> OutpostsOf(size_t aPlace) noexcept;
    [[nodiscard]] static std::span<const Outpost> Outposts() noexcept; // by place
    // Where some of them stand guard in the place itself and which way they look, the most important ones first. Not more than kMostGuards
    static constexpr size_t kMostGuards = 12;
    [[nodiscard]] static std::vector<Door> GuardsOf(size_t aPlace) noexcept;
    // How far around one of them a man counts. Where two of them are close to each other it's half the way, so nobody counts at both
    [[nodiscard]] static float ReachOf(std::span<const BattleGround::Point> aFlags, size_t aFlag) noexcept;
    // A flag stands at one of the goals of the ground: which
    [[nodiscard]] static size_t FlagGoal(size_t aCity, size_t aFlag, size_t aCount) noexcept;
};
