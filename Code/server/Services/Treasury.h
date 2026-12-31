#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <Structs/BattleSide.h>

/**
 * @brief What the war costs and who pays for it, nothing else: no armies, no battles, no world. War tells it what happens.
 *
 * Whoever lives in a city pays taxes to whoever has it. A side buys its fighters with that, and what its ruler lays aside goes into
 * better gear, one step after the other. A side that has any place at all gets enough from home for one fighter an hour, but not on
 * top of its taxes. All times are hours of the game.
 */
struct Treasury
{
    struct Step // of the gear
    {
        double Costs{}, Hours{};
        // What a fighter costs and is worth in it stands in WarBalance.h
    };
    struct Rules
    {
        bool IsOn{};
        double PerHead{12.};   // gold a day
        double Least{125.};    // an hour, taxes and what comes from home
        double Fighter{125.};  // for a usual one of all the sides in the first gear. What one of a side costs goes by WarBalance.h
        double Fastest{3.};    // of them in an hour
        double Start{2000.};
        double Landless{25.}; // usual soldiers a day of the game for whoever has no city, on top of taxes (War::HomeGold)
        double SmallTimes{4.}; // and its places bring so many times as much
        double Keeps{};        // above that everything goes to the smiths, however patient the ruler is. 0 when that depends on the ruler
        double Asleep{6250.};  // nobody who keeps out of the war saves more than that
        double LootDays{5.};   // of taxes for whoever takes a city, as long as that came together since it was last taken
        double SeatShare{0.5}; // of the war chest, when it's the city it stands in
        double New{0.5}, Taken{0.7}, NewFor{72.}; // who pays in a city that was taken, and for how many hours it's fewer
        std::array<Step, 4> Steps{{{0., 0.}, {4000., 24.}, {12000., 48.}, {30000., 72.}}};
    };
    struct Purse
    {
        double Chest{};
        double Forge{};   // laid aside for better gear
        double Thrift{0.3}; // how much of their money the ruler lays aside in eight hours
        uint8_t Gear{};   // the number of the step, 0 is the first
        double Work{};    // hours until the smiths are done with the next one, 0 when they haven't begun
    };
    struct Till
    {
        uint32_t People{};     // who can pay
        uint32_t Away{};       // captives somewhere else, they pay nothing
        double Refuse{};       // part of them who don't
        double Gold{};         // waits for the next wagon
        double Since{1000.};   // hours, when it was last taken
    };

    void Start(size_t aSides, std::vector<uint32_t> aPeople) noexcept;
    void SetRules(const Rules& acRules) noexcept { m_rules = acRules; }
    [[nodiscard]] const Rules& GetRules() const noexcept { return m_rules; }
    [[nodiscard]] bool IsOn() const noexcept { return m_rules.IsOn; }

    [[nodiscard]] Purse& Of(uint8_t aSide) noexcept { return m_purses[aSide]; }
    [[nodiscard]] const Purse& Of(uint8_t aSide) const noexcept { return m_purses[aSide]; }
    [[nodiscard]] Till& At(size_t aCity) noexcept { return m_tills[aCity]; }
    [[nodiscard]] const Till& At(size_t aCity) const noexcept { return m_tills[aCity]; }

    // Gold in an hour from that city
    [[nodiscard]] double TaxOf(size_t aCity, bool aIsTaken) const noexcept;
    // What a fighter costs that side now, one of the usual lot
    [[nodiscard]] double PriceOf(uint8_t aSide) const noexcept;
    [[nodiscard]] double PriceOf(uint8_t aSide, const BattleSide::Mix& acMix) const noexcept;
    [[nodiscard]] uint8_t GearOf(uint8_t aSide) const noexcept { return m_rules.IsOn ? Of(aSide).Gear : uint8_t{0}; }

    // Time goes by for the cities and the smiths. The step a side has reached with that, for the news
    [[nodiscard]] std::vector<uint8_t> Pass(double aHours) noexcept;
    // Taxes that go straight into the chest, and what's missing comes from home. aAll: with those that wait for a wagon
    // aLeast: so much comes together in an hour anyway
    void Earn(uint8_t aSide, double aHours, double aHere, double aAll, double aLeast, bool aIsAsleep) noexcept;
    // Lays a part aside, or gives the smiths the work once there's enough
    void Save(uint8_t aSide, double aHours) noexcept;
    // Fighters for the money there is, no more than that many. How many
    double Train(uint8_t aSide, double aHours, double aMost) noexcept;
    // One of them, if there's the money. They come out of a barracks then, one after the other
    [[nodiscard]] bool Buy(uint8_t aSide, double aTimes = 1.) noexcept; // times the usual price
    // In an hour, as things are now
    [[nodiscard]] double RateOf(uint8_t aSide, double aTaxes) const noexcept;
    // A city went to somebody else: what they find in it. aIsSeat: the war chest stands there too
    double Loot(size_t aCity, uint8_t aFrom, uint8_t aTo, bool aIsSeat) noexcept;
    // Whoever has no place any more begins at the first step again
    void Forget(uint8_t aSide) noexcept;

    [[nodiscard]] std::string Write(const std::vector<std::string>& acSides, const std::vector<std::string>& acCities) const noexcept;
    // One line of it. False: it's about something else
    bool Read(const std::vector<std::string>& acWords, size_t aSide, size_t aCity) noexcept;

  private:
    Rules m_rules;
    std::vector<Purse> m_purses; // one for each side
    std::vector<Till> m_tills;   // and for each city
};
