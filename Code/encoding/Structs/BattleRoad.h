#pragma once

#include <Structs/BattleGround.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

/**
 * @brief The road an army takes from one city to another, on the walkways the game's people use.
 *
 * A place on it is told by the way to it from the start, in the game's units: 0 is where they gather, GetLength() is the road
 * below the city's gate.
 */
struct BattleRoad
{
    struct Place
    {
        float X{}, Y{}, Z{};
    };

    // Behind the cities of BattleGround::All(): where those come from who have none
    enum Camp : uint8_t
    {
        kShore = 9,   // over the sea, to the coast in the north
        kReach,       // the hills around Markarth
        kEmbassy,     // of the Thalmor, in the mountains near Solitude
        kDunmethPass, // to Morrowind, near Windhelm
        kHammerfell,  // the pass in the south-west
        kLargashbur,  // the Orcs' stronghold in the south
        kIcewater,    // the jetty in the north-west, where the boats of Castle Volkihar land
        kDayspring,   // the canyon of Fort Dawnguard
        kVigilHall,   // the Hall of the Vigilant
        kTown,        // the Dragonborn's, near Whiterun
        kValtheim,    // the towers on the river, full of bandits
        kVillages,    // the first one, in the order of BattleMuster::All(). New ones only behind the last one, saved worlds know them by number
        kSeat = kVillages + 9, // the Dragonborn's farm and town, theirs from the start
        kFarms,                // the farms, mills, mines, inn and orc strongholds where people live
        kTowns = kFarms + 27, // the towns of the city mods
        kPlaces = kTowns + 8,
    };

    // Between any two of them, or another way around that has little in common with the usual one, if there is one. From kRounds + the
    // number of one of BattleMuster::All() it's the way out of there and around the place where they gather, wherever it's said to go
    [[nodiscard]] static const BattleRoad* Of(size_t aFrom, size_t aTo, bool aIsAround = false) noexcept;
    static constexpr size_t kRounds = 128, kMostRounds = 128;

    [[nodiscard]] double GetLength() const noexcept { return m_ways.back(); }
    // Around the gathering place once, 0 on every other road. Behind the way out of the door it goes around twice, so whoever is in the
    // second one can go on at the same spot of the first
    [[nodiscard]] double GetLap() const noexcept { return m_lap; }
    [[nodiscard]] double GetWayOut() const noexcept { return m_lap > 0. ? GetLength() - 2. * m_lap : 0.; }
    [[nodiscard]] Place At(double aWay) const noexcept;
    // The closest point of the road between two places on it, and how far away that is
    [[nodiscard]] double Find(float aX, float aY, double aFrom, double aTo, float* apOff = nullptr) const noexcept;

    // Whoever walks here heads for one of these after the other
    [[nodiscard]] size_t CountStops() const noexcept { return m_stops.size(); }
    [[nodiscard]] size_t StopAfter(double aWay) const noexcept; // the last one when there is none
    [[nodiscard]] const BattleGround::Point& GetStop(size_t aStop) const noexcept { return m_points[m_stops[aStop]]; }
    [[nodiscard]] double GetWayTo(size_t aStop) const noexcept { return m_ways[m_stops[aStop]]; }

  private:
    BattleRoad(std::span<const BattleGround::Point> aPoints, bool aIsBack, double aBetweenStops) noexcept;

    std::vector<BattleGround::Point> m_points;
    std::vector<double> m_ways;  // to each of them
    std::vector<size_t> m_stops; // which of them
    double m_lap{};
};
