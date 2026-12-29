#pragma once

#include <cstdint>
#include <span>
#include <string_view>

/**
 * @brief The ground of a city battle: the way the attackers come, where the defenders stand, and who lives there.
 *
 * The same numbers count inside a closed city and outside it, the game lays both out on one map. All forms are of Skyrim.esm.
 */
struct BattleGround
{
    struct Point
    {
        int32_t X{}, Y{}, Z{};
    };
    struct Person
    {
        uint32_t Id{}; // the reference
        Point Door;    // outside their house
        bool IsChild{};
    };
    struct Box // pieces of the map, 4096 units each
    {
        int8_t MinX{}, MinY{}, MaxX{}, MaxY{};
    };
    struct Room
    {
        uint32_t CellId{};
        Point At;
    };

    const char* cpName{};
    uint32_t WorldId{}; // of the city while it's closed
    Point Middle;
    float Reach{};          // a player this near is part of it
    uint32_t LandmarkId{};  // always in the city, so its world tells whether that's open. None in a town without walls
    std::span<const Point> Fields; // far out, where they come from
    std::span<const Point> Walls;  // where they come from in a closed city nobody can look out of
    std::span<const Point> Yard; // in front of the gate
    std::span<const Point> Posts;
    std::span<const Point> Goals;
    Point Shelter; // people who get here are safe,
    Room Inside;   // and go in there
    std::span<const Person> People;
    const char* cpTop{}; // what the attackers have to get up to
    // Only for a city that can be lost
    std::span<const uint32_t> Jarls;  // whoever of them it is at the time
    std::span<const uint32_t> Garrisons; // things that make the city's own guards appear and disappear: two for the Jarl it had first, two for the other one
    std::span<const uint32_t> Guards;    // who appears with the first two
    std::span<const Box> FieldWays; // what the way from each of the Fields to the gate goes through. None where it never leaves the land between them
    uint32_t Folk{};                // grown-ups who live in it and in its villages
    uint8_t Side{};                 // of BattleSide::All, whose city it is. They come to take it back

    // The first one is Whiterun, everything that was saved before there were others means that one
    [[nodiscard]] static std::span<const BattleGround> All() noexcept;
    // By its name, any case. All().size() when there's no such city
    [[nodiscard]] static size_t Find(std::string_view aName) noexcept;
};
