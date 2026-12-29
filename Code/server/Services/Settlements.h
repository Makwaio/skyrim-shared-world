#pragma once

#include <Structs/BattleGround.h>
#include <Structs/BattleRoad.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

/**
 * @brief Every place that armies care about, as a node of the road map: what it is, where its flags and posts are, where
 * people hide, and which places its roads lead to. Nothing in here changes: who owns it and who fights there is War's.
 *
 * A new place comes in by BattleMuster (and BattleGround when it's a city) and BattleRoad, everything else finds it here.
 */
struct Settlement
{
    enum class Kind : uint8_t
    {
        kCity, // with or without walls
        kVillage,
        kCamp,
    };
    struct Node // on a road
    {
        size_t Place{};
        double Way{}; // along the road, where it comes closest to the place
    };

    static constexpr float kByTheRoad = 7000.f; // so close to a place the road counts as going through it

    size_t Place{}; // its number, the same as on BattleRoad
    Kind Is{};
    const char* cpName{};
    BattleGround::Point Middle;
    std::span<const BattleGround::Point> Flags; // where its flags stand, the main one last. None known for cities and camps
    std::span<const BattleGround::Point> Posts; // where defenders stand
    const BattleGround::Point* pShelter{};      // where the people go, nullptr when there's no such spot
    uint32_t Folk{};                            // grown-ups who live there
    uint32_t Strategic{};                       // what it's worth to a commander

    // In the order of their numbers
    [[nodiscard]] static std::span<const Settlement> All() noexcept;
    [[nodiscard]] static const Settlement* At(size_t aPlace) noexcept;
    // The places a road comes by, in the order they come. An end can be missing when the road stops short of it. Kept for the
    // roads of BattleRoad::Of, which stay
    [[nodiscard]] static const std::vector<Node>& Along(const BattleRoad& acRoad) noexcept;
    // The places an army comes by from one place to the other, those two first and last. Empty when there's no road
    [[nodiscard]] static std::vector<size_t> Route(size_t aFrom, size_t aTo) noexcept;
    // The places that come right before or after this one on some road
    [[nodiscard]] static const std::vector<size_t>& NeighborsOf(size_t aPlace) noexcept;
};
