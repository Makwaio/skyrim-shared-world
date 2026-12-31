#pragma once

#include <cstddef>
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
        const char* cpMod{}; // nullptr: the game's own
    };
    struct Box // pieces of the map, 4096 units each
    {
        int8_t MinX{}, MinY{}, MaxX{}, MaxY{};
    };
    struct Watchman // a guard who has always stood at a village, a farm or a town
    {
        const char* cpMod{}; // nullptr: the game's own
        uint32_t Id{};       // the reference
        uint8_t Party{};     // 0 and 1: comes and goes with that one of the marks, 2: is always there
    };
    struct Watch
    {
        uint32_t Marks[2]{}; // what makes them appear and disappear: those of whose land it is in a new game, and those of the other side in the civil war
        uint32_t AtOnce{};   // how many of them stand there in a new game
        std::span<const Watchman> Men;
    };
    struct Room
    {
        uint32_t CellId{};
        Point At;
        const char* cpMod{};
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
    Point Haven;                    // the door people run to where that isn't at the Shelter, at the end of the attackers' way,
    const char* cpHaven{};          // and what is behind it

    [[nodiscard]] const Point& Refuge() const noexcept { return cpHaven ? Haven : Shelter; }
    [[nodiscard]] const char* RefugeName() const noexcept { return cpHaven ? cpHaven : cpTop; }

    // The first one is Whiterun, everything that was saved before there were others means that one
    [[nodiscard]] static std::span<const BattleGround> All() noexcept;
    // The ground of a city, a village, a farm or a town, by its number on the map of BattleRoad. The camps have none
    [[nodiscard]] static bool Has(size_t aPlace) noexcept;
    [[nodiscard]] static const BattleGround& Of(size_t aPlace) noexcept; // one that nobody is near to when there is none
    [[nodiscard]] static Watch WatchOf(size_t aPlace) noexcept; // nobody for a city, those have Garrisons
    // By its name, any case. All().size() when there's no such city
    [[nodiscard]] static size_t Find(std::string_view aName) noexcept;
};
