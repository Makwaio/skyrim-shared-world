#pragma once

#include <Structs/Building.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

/**
 * @brief Which houses and walls are damaged, burning, ruined or being built again.
 *
 * Only the rules, nothing here knows a game or a player. Whoever sees the world says what was hit and who works where (RuinService), whoever
 * knows the war says whose place it is and what they can pay. A building that isn't in here is whole, and each one gets whole again in the end.
 */
struct Ruin
{
    using Look = Building::Look;

    struct Rules
    {
        bool IsOn{true};
        double House{3000.}, Mill{2500.}, Wall{4800.}, Prop{250.}; // what one holds
        double Barracks{1.6};       // times that, where soldiers come from
        double Burnt{.55};          // of its health, below that the roof is gone
        double Keeps{.35};          // a home of a player or a place a quest needs never gets below that: burnt outside, the door works
        // Fire
        double Catches{45.};        // fire damage it takes until it burns
        double Grows{75.};          // seconds until all of it burns
        double Eats{260.};          // seconds a big fire needs for a house
        double Jumps{800.};         // units a fire can jump
        double Jumping{.012};       // chance in a second right next to a big one
        double Bucket{.003};        // of a fire that somebody with a bucket puts out in a second
        double Smokes{600.};        // seconds it smokes when the fire is out
        // Building again
        double Quiet{90.};          // seconds without a fight and without a hit before they begin
        double Work{3600.};         // seconds one person needs for a ruin of a house. Less for less
        double WallWork{2400.};
        double HealthPerGold{40.}; // repairing costs one gold for this much health
        double NoGold{.3};          // how fast without
        double Alone{.35};          // hands there always are, somebody passes by
        uint32_t Sites{3};          // so many buildings at one time
    };

    struct State
    {
        Look Is{Building::kWhole};
        double Health{1.};
        double Fire{};          // 0 to 1
        double Heat{};          // fire damage that hasn't made it burn yet
        double Fuel{1.};        // what's left to burn, of its health
        double Smoke{};         // seconds
        double Since{1e9};      // seconds since something hurt it
        double Worked{1e9};     // seconds since somebody worked on it
        uint8_t By{255};        // the side that did it
        [[nodiscard]] uint8_t GetFire() const noexcept { return Fire <= 0. ? 0 : Fire < .45 ? 1 : 2; }
        [[nodiscard]] bool IsWorkedOn() const noexcept { return Worked < 45.; }
    };

    enum class What : uint8_t
    {
        kBurns,    // it caught fire
        kOut,      // the fire is out
        kDamaged,  // the roof is open, the wall is battered
        kFell,     // it's a ruin, there's a way through the wall
        kRises,    // the frame stands
        kWhole,    // built again
    };
    struct Event
    {
        size_t Building{};
        What Is{};
        uint8_t By{255};
    };

    struct Gap // in a wall
    {
        size_t Building{};
        Building::Point At;
        float Turn{}; // degrees: the way through
        float Width{};
    };

    struct Here // how it is at a place at the moment
    {
        bool IsFight{};
        double Hands{};   // people and soldiers there who can work, whether anybody sees them or not
        bool HasGold{};
        double Rain{};    // 0 to 1
    };

    explicit Ruin(uint32_t aSeed = 0) noexcept;

    void SetRules(const Rules& acRules) noexcept { m_rules = acRules; }
    [[nodiscard]] const Rules& GetRules() const noexcept { return m_rules; }
    // A home of a player, or a place a quest needs
    void SetKept(size_t aBuilding, bool aIsKept) noexcept;
    [[nodiscard]] bool IsKept(size_t aBuilding) const noexcept;
    void SetBarracks(size_t aBuilding) noexcept;

    // ---- What happens to them
    // Something hit there. The building it was, or Building::All().size(). aSide is who did it
    // Something heavy rolls over that spot: whatever small thing stands there lies. How many it was
    int Trample(size_t aPlace, float aX, float aY, float aZ, uint8_t aSide = 255) noexcept;
    size_t HitAt(size_t aPlace, float aX, float aY, float aZ, double aDamage, bool aIsFire, uint8_t aSide = 255) noexcept;
    void Hit(size_t aBuilding, double aDamage, bool aIsFire, uint8_t aSide = 255) noexcept;
    // Somebody struck it by hand: the games hear how it stands now, for the bar on the screen
    void Touch(size_t aBuilding) noexcept { Change(aBuilding); }
    void Kindle(size_t aBuilding, double aFire, uint8_t aSide = 255) noexcept;
    // Water or frost on it
    void Douse(size_t aBuilding, double aDamage) noexcept;
    // Just like that, for tests
    void Set(size_t aBuilding, Look aLook) noexcept;
    // A battle nobody saw: it leaves marks, aHow of the place (0 to 1)
    void Storm(size_t aPlace, double aHow, uint8_t aSide = 255) noexcept;
    // Somebody with a bucket at a fire, or with a hammer
    void Work(size_t aBuilding, double aSeconds, double aHands, bool aHasGold) noexcept;

    void Tick(double aSeconds, const std::function<Here(size_t aPlace)>& acHere) noexcept;
    // Since the last call
    [[nodiscard]] std::vector<Event> TakeEvents() noexcept;
    // Those a game has to hear about again
    [[nodiscard]] std::vector<size_t> TakeChanged() noexcept;
    // Gold they used at a place since the last call
    [[nodiscard]] double TakeBill(size_t aPlace) noexcept;

    // ---- How it stands
    [[nodiscard]] const State& Of(size_t aBuilding) const noexcept;
    [[nodiscard]] const std::map<size_t, State>& GetAll() const noexcept { return m_states; }
    // What people do next at a place, the most urgent first: fires, then barracks, walls, houses
    [[nodiscard]] std::vector<size_t> NextAt(size_t aPlace) const noexcept;
    [[nodiscard]] std::vector<Gap> GapsOf(size_t aPlace) const noexcept;
    // Soldiers can come out of it
    [[nodiscard]] bool IsUsable(size_t aBuilding) const noexcept;
    // The one whose door is there, for the barracks of BattleMuster. Building::All().size() when none is
    [[nodiscard]] static size_t DoorAt(size_t aPlace, float aX, float aY) noexcept;
    [[nodiscard]] double GetHold(size_t aBuilding) const noexcept;

    [[nodiscard]] std::string Write() const;
    void Read(std::string_view aText) noexcept;

  private:
    [[nodiscard]] double Random() noexcept;
    void Hurt(size_t aBuilding, State& aState, double aPart, uint8_t aSide) noexcept;
    void Change(size_t aBuilding) noexcept;

    Rules m_rules;
    std::map<size_t, State> m_states; // only those that aren't whole
    std::vector<bool> m_kept, m_barracks;
    std::vector<Event> m_events;
    std::vector<size_t> m_changed;
    std::map<size_t, double> m_bills;
    uint64_t m_random{};
};
