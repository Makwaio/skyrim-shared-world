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
        kSettlements = kTowns + 8, // and those that are new on the map
        kTents = kSettlements + 40, // the camps of those without a city, one each
        kNewCities = kTents + 9, // Bromjunaar, Valdnhold, Stonecrest and Granite Hill
        kPlaces = kNewCities + 4,
    };

    // Between any two of them, or another way around that has little in common with the usual one, if there is one. From kRounds + the
    // number of one of BattleMuster::All() it's the way out of there and around the place where they gather, wherever it's said to go
    [[nodiscard]] static const BattleRoad* Of(size_t aFrom, size_t aTo, bool aIsAround = false) noexcept;
    // One road over several places, one after the other: From, those in between, To. None when a piece of it is missing. With nothing in
    // between it's the usual one, and from a place to itself the one around it
    [[nodiscard]] static const BattleRoad* Along(size_t aFrom, std::span<const uint8_t> aVia, size_t aTo) noexcept;
    // The last of the places in between can be a gate of the last place: kInto + its number. The road ends in front of that gate then, and
    // not where it usually does. Without one there it's the usual one
    static constexpr uint8_t kInto = 240;
    [[nodiscard]] static bool HasInto(size_t aPlace, uint8_t aGate) noexcept;
    // Once around the land of a place, on roads and paths, and back to where it begins: for its patrols. None where nobody has laid one
    [[nodiscard]] static const BattleRoad* Around(size_t aPlace) noexcept;
    // On foot from the road up to a lookout place (LookoutPlaces.h), or down again. None where nobody has laid one. Along knows it as
    // {kSpur, twice its number, and one more: down} between a place and itself
    static constexpr uint8_t kSpur = 239;
    [[nodiscard]] static const BattleRoad* Spur(uint32_t aLookout, bool aIsDown) noexcept;
    // On foot from the road to the mouth of a cave (Structs/Hideouts.h), or back out. Along knows it as
    // {kCave, the cave, 1: out, and where on the road they left it: x, y and z in four bytes each} between a place and itself
    static constexpr uint8_t kCave = 238;
    [[nodiscard]] static const BattleRoad* Cave(uint32_t aCave, const Place& acFoot, bool aIsOut) noexcept;
    [[nodiscard]] static std::vector<uint8_t> CaveVia(uint32_t aCave, const Place& acFoot, bool aIsOut) noexcept;
    struct Watch // where men stand who watch the road from a place towards another
    {
        uint8_t Place{}, Past{};
        BattleGround::Point At;
    };
    [[nodiscard]] static std::span<const Watch> Watches(size_t aPlace) noexcept;
    static constexpr size_t kRounds = 128, kMostRounds = 128;
    static_assert(kPlaces <= kRounds && kRounds + kMostRounds <= 256, "NotifyBattle::Army sends them as one byte");

    // For one person on foot, from any spot of the map to any other, over the same roads: where to walk by, from aFrom to aTo. Empty
    // when one of the two is nowhere near a road. Only for the worlds that lie on Skyrim's map (Tamriel and its cities)
    [[nodiscard]] static std::vector<Place> Way(const Place& acFrom, const Place& acTo) noexcept;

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
    [[nodiscard]] static const BattleRoad* Into(size_t aFrom, size_t aTo, uint8_t aGate) noexcept;
    BattleRoad(std::span<const BattleGround::Point> aPoints, bool aIsBack, double aBetweenStops) noexcept;

    std::vector<BattleGround::Point> m_points;
    std::vector<double> m_ways;  // to each of them
    std::vector<size_t> m_stops; // which of them
    double m_lap{};
};
