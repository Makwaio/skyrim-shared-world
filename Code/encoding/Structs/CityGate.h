#pragma once

#include <Structs/BattleGround.h>

#include <cstddef>
#include <cstdint>
#include <span>

/**
 * @brief Every gate that can be shut and broken: the door itself, and where people stand on both sides of it.
 *
 * The number of a gate in All() is what the messages use, so server and clients need the same table.
 */
struct CityGate
{
    using Point = BattleGround::Point;

    uint8_t Place{};  // on the map of BattleRoad
    uint8_t Number{}; // of the place
    const char* cpName{};
    const char* cpPlugin{};
    uint32_t FormId{}; // the reference of the door in that plugin
    Point At, Inside, Outside;
    bool IsCity{};
    // Just outside of a city, where its rams are made. Every city has one
    struct Camp
    {
        Point At;
        Point Ram;    // where a finished one stands
        float Turn{}; // degrees, the way it looks: at the road
        uint8_t Place{}; // War's number of the city
        bool IsShop{};   // only the siege workshop of a town or a home base: rams, no trebuchets
    };

    std::span<const Point> Way; // from the end of an army's road up to Outside. None: nobody brings heavy things there
    uint32_t Hides{};           // in the same plugin: the switched-off thing all of a place's walls hang on until the Dragonborn raises them. 0: they're there
    std::span<const Point> On;  // from there through the gate and the streets up to the barracks, for a ram when the gate is open
    bool IsWall{};              // no gate but a weak stretch of the wall: always shut, nobody opens it, and it stands again after the fight

    [[nodiscard]] double Length() const noexcept;                                          // of the way
    [[nodiscard]] double Whole() const noexcept;                                           // with what follows behind the gate
    [[nodiscard]] Point Along(double aWay, float* apTurn = nullptr) const noexcept;         // and which way it goes there
    // On the side the road comes from
    [[nodiscard]] bool IsOutside(double aX, double aY) const noexcept { return (aX - At.X) * (Outside.X - Inside.X) + (aY - At.Y) * (Outside.Y - Inside.Y) > 0.; }

    // What the walls, gates and bell of one place hang on until the Dragonborn raises them. A city with gates of its own only
    // has its bell there
    struct Switch
    {
        uint8_t Place{};
        const char* cpPlugin{};
        uint32_t FormId{};
    };
    [[nodiscard]] static std::span<const Switch> Switches() noexcept;

    // The alarm bell of a place, for whoever pulls it by hand
    struct Bell
    {
        uint8_t Place{};
        const char* cpPlugin{};
        uint32_t FormId{};
        Point At;
    };
    static constexpr size_t kMostBells = 128;
    // Where a trebuchet stands outside a place that needs one, and where one waits in a city's siege camp
    struct StoneSpot
    {
        uint8_t Place{};
        Point At;
        float Turn{};
        Point Yard; // all 0: no camp there
        float YardTurn{};
        [[nodiscard]] bool HasYard() const noexcept { return Yard.X || Yard.Y; }
    };
    [[nodiscard]] static const StoneSpot* StoneSpotOf(size_t aPlace) noexcept; // none: nobody throws stones at it

    [[nodiscard]] static std::span<const Bell> Bells() noexcept;
    [[nodiscard]] static const Bell* BellOf(size_t aPlace) noexcept; // none: no bell there

    // On the ground one gets to from inside while all gates of that place are shut. Not known for a place without gates: false
    [[nodiscard]] static bool IsWalledIn(size_t aPlace, double aX, double aY) noexcept;
    [[nodiscard]] static bool IsWalledIn(double aX, double aY) noexcept; // of any place

    [[nodiscard]] static std::span<const CityGate> All() noexcept;
    [[nodiscard]] static std::span<const CityGate> Of(size_t aPlace) noexcept; // without its weak stretches of wall
    [[nodiscard]] static std::span<const CityGate> WallsOf(size_t aPlace) noexcept; // only those
    [[nodiscard]] static const CityGate* Find(size_t aPlace, size_t aNumber) noexcept; // both kinds
    [[nodiscard]] static std::span<const Camp> Camps() noexcept;
    [[nodiscard]] static const Camp* CampOf(size_t aPlace) noexcept; // none: not a city
    [[nodiscard]] static bool NeedsRam(size_t aPlace) noexcept;      // a city or a large town: swords hardly bite on its gates
    [[nodiscard]] size_t GetIndex() const noexcept { return static_cast<size_t>(this - All().data()); }
};
