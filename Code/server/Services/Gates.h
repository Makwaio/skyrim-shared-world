#pragma once

#include <Structs/CityGate.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief The gates of every place: whether they're open, shut or broken, what they still hold, and the rams that go for them.
 *
 * Only the rules, nothing here knows a player's game. Whoever sees the world says who stands where (GateService), whoever knows the war
 * says who comes (War), and both ask here how it stands. A gate that isn't in the world, because its mod isn't there, doesn't count.
 */
struct Gates
{
    static constexpr double kNever = 1e9;

    struct Rules
    {
        bool IsOn{true};
        bool HasRams{true};                   // off: no battering rams and no siege camps, the gates and the bell stay
        double City{3600.}, Town{1800.};      // what a gate holds
        double PerMan{1.};                    // of that in a second, one soldier who hacks at it
        double ByHand{0.125};                 // what is left of any weapon's work on a gate that needs a ram, while there are rams
        uint32_t Most{12};                    // so many of them find room
        double PerPlayer{15.}, OneHit{45.};   // a player at most in a second, over a few of them, and with one blow
        double ShutsAt{90.};                  // seconds before somebody comes, the guards shut them
        double OpensAfter{60.};               // seconds of quiet, when it was the guards
        double Obeys{1200.};                  // and when somebody told them to. Nobody forgets a gate for good
        double Rebuilds{600.}, Quiet{120.};   // seconds until a broken one stands again, and how long it has to be quiet before that
        double Grudge{600.};                  // so long they don't let anybody in who hit it
        double Rings{60.};                    // the bell
        // At the bell the gates shut when this much of the garrison is in (1/1/2027), or after so many seconds whoever is left out
        double ShutsWhenIn{0.9}, ComeIn{75.};
        double AtOnce{20.}; // somebody closer than this many seconds: no waiting
        // A ram
        double Ram{1500.}, Blow{240.}, Every{4.};
        uint32_t Pushers{2}, Best{8};
        double Slow{30.}, Fast{110.};         // units in a second with the fewest and with enough of them. Four: 57
        double Leaves{90.};                   // seconds a wreck is still there
        double Walls{1.35};                   // where nobody watches: for how many attackers a defender counts behind a shut gate
    };

    enum class State : uint8_t
    {
        kOpen,
        kShut,
        kBroken,
    };
    enum class Whose : uint8_t // word it was to shut it
    {
        kNobody,
        kGuards,
        kLeader,
    };
    enum class Hit : uint8_t // with what
    {
        kBlade,
        kGreatsword,
        kAxe,
        kBlunt,
        kArrow,
        kSpell,
        kFire,
        kHand,
        kCount,
    };

    struct Gate
    {
        State Is{};
        Whose By{};
        double Health{1.};       // of what it holds, 0 to 1. While it's broken: how far they are with the new one
        double Since{};          // seconds it's in that state
        double Hurt{kNever};     // seconds since anybody hit it
        bool IsThere{};          // in the world
        std::map<std::string, double> Grudges; // who hit it, by account, and how many seconds ago
    };
    struct Place
    {
        double Rings{};        // seconds the bell still rings
        double Quiet{kNever};  // seconds since somebody came for it
        double Crew{kNever};   // seconds since somebody worked on a gate
        bool IsWarned{};       // the guards have done their part for this threat
        bool HasHouse{};       // a barracks of theirs still stands that a ram can go for, see SetHouse
        bool IsFight{};
        bool Waits{};    // rung, the soldiers are still coming in
        double Waited{}; // seconds of that
        bool IsManned{}; // shut behind them
    };

    struct Ram
    {
        enum class Doing : uint8_t
        {
            kRolls,
            kStrikes,
            kDone, // the gate is open, it stands aside
            kWreck,
        };
        uint32_t Id{};
        uint8_t Side{};
        size_t Gate{};    // in CityGate::All()
        Doing Is{};
        double Health{1.};
        double Way{};     // on CityGate::Way, and on On behind it
        bool IsIn{};      // through the gate, on its way to the barracks
        double Speed{};
        uint32_t Hands{}; // who push it
        uint32_t Blows{};
        double Next{};    // seconds until the next one
        double Since{};
    };

    explicit Gates(uint32_t aSeed = 0) noexcept;

    void SetRules(const Rules& acRules) noexcept { m_rules = acRules; }
    [[nodiscard]] const Rules& GetRules() const noexcept { return m_rules; }

    // ---- What there is
    void SetThere(size_t aGate, bool aIsThere) noexcept { m_gates[aGate].IsThere = aIsThere; }
    // Whether there's a barracks behind the gate for a ram to bring down
    void SetHouse(size_t aPlace, bool aHasOne) noexcept
    {
        if (aHasOne || m_places.count(aPlace))
            m_places[aPlace].HasHouse = aHasOne;
    }
    struct HouseBlow // of a ram, against the barracks
    {
        size_t Place{};
        uint8_t Side{};
        double Damage{};
        CityGate::Point Head{}; // where the log lands
    };
    [[nodiscard]] std::vector<HouseBlow> TakeHouseBlows() noexcept { return std::exchange(m_houseBlows, {}); }
    [[nodiscard]] std::vector<HouseBlow> TakeRolled() noexcept { return std::exchange(m_rolled, {}); } // heads of rams that move
    // The Dragonborn has been there: walls that were built hidden stand from now on. Kept also for a place whose walls aren't
    // built yet. False when it was raised before
    bool Raise(size_t aPlace) noexcept { return aPlace < 256 && m_raised.insert(aPlace).second; }
    [[nodiscard]] bool IsRaised(size_t aPlace) const noexcept { return m_raised.count(aPlace) != 0; }
    [[nodiscard]] const std::set<size_t>& GetRaised() const noexcept { return m_raised; }
    [[nodiscard]] const Gate& Of(size_t aGate) const noexcept { return m_gates[aGate]; }
    [[nodiscard]] const Place& At(size_t aPlace) const noexcept;
    [[nodiscard]] const std::list<Ram>& GetRams() const noexcept { return m_rams; }
    [[nodiscard]] double HoldsOf(size_t aGate) const noexcept { return CityGate::All()[aGate].IsCity ? m_rules.City : m_rules.Town; }
    // Any that stands in the world
    [[nodiscard]] bool Has(size_t aPlace) const noexcept;
    // Nobody gets in without breaking something
    [[nodiscard]] bool IsShut(size_t aPlace) const noexcept;
    // For how many attackers a defender counts at the gate in a fight that nobody watches. The usual number when there's nothing to shut
    [[nodiscard]] double WallsOf(size_t aPlace, double aUsual) const noexcept;

    // ---- What somebody does
    // False when nothing there can be shut or opened. What's broken stays broken
    bool Shut(size_t aPlace, Whose aBy) noexcept;
    bool Open(size_t aPlace) noexcept;
    void Ring(size_t aPlace) noexcept;
    [[nodiscard]] std::vector<size_t> Waiting() const noexcept; // rung, and the gates still wait for the soldiers
    [[nodiscard]] std::vector<size_t> Manned() const noexcept;  // shut behind them
    void ShutNow(size_t aPlace) noexcept;                       // they are in
    void Keep(size_t aPlace) noexcept;                          // the bell is still in force: the gates don't open by themselves
    // Somebody hits a shut gate, with what the game says that weapon does. What it really took off
    double Strike(size_t aGate, const std::string& acAccount, Hit aWith, double aDamage) noexcept;
    // So many soldiers hack at it for so long
    void Hack(size_t aGate, uint32_t aMen, double aSeconds) noexcept;
    [[nodiscard]] double Bites(size_t aGate) const noexcept; // the share of a weapon's work that counts on it
    void Take(size_t aGate, double aAmount) noexcept;
    // Whoever rebuilds, a part of the whole
    void Mend(size_t aGate, double aPart) noexcept;
    // Broken or damaged, and nobody has come for the place for a while
    [[nodiscard]] bool MayMend(size_t aGate) const noexcept;
    // Whether they let him through the small door. From the inside everybody gets out
    [[nodiscard]] bool MayPass(size_t aGate, const std::string& acAccount, bool aIsInside, bool aIsEnemy) const noexcept;

    // A ram at the end of the road. 0 when nobody can bring one there
    // aTo: the number of the gate its army stands at, it goes there or to the closest one a ram can get to
    uint32_t Bring(size_t aPlace, uint8_t aSide, int aTo = -1) noexcept;
    [[nodiscard]] Ram* FindRam(uint32_t aId) noexcept;
    void SetHands(uint32_t aRam, uint32_t aHands) noexcept;
    void Roll(uint32_t aRam, double aWay) noexcept; // puts it so far along its way, for the server window
    double StrikeRam(uint32_t aRam, Hit aWith, double aDamage) noexcept;
    void TakeRam(uint32_t aRam, double aAmount) noexcept;

    // ---- Time
    // Whether somebody comes for a place and how soon, whether they fight there. Then the guards do what they have to
    void Watch(size_t aPlace, double aComesIn, bool aIsFight) noexcept;
    void Tick(double aSeconds) noexcept;

    enum class What : uint8_t
    {
        kShut,
        kOpened,
        kBroken,
        kRebuilt,
        kRang,
        kRamLost,
        kRamLeft, // whole, by those who brought it
    };
    struct News
    {
        What Is{};
        size_t Place{}, Gate{};
        uint8_t Side{};
        bool IsByGuards{};
    };
    [[nodiscard]] std::vector<News> TakeNews() noexcept;

    [[nodiscard]] std::string Write() const noexcept;
    void Read(const std::string& acText) noexcept;

  private:
    struct Arm // of a player: what he may still take off now
    {
        double Left{}, Ago{};
    };

    void Set(size_t aGate, State aState, Whose aBy) noexcept;
    void EndRams(size_t aGate) noexcept;
    [[nodiscard]] bool GoesIn(size_t aGate) const noexcept;

    Rules m_rules;
    std::vector<HouseBlow> m_rolled;
    std::vector<HouseBlow> m_houseBlows;
    std::vector<Gate> m_gates;
    std::map<size_t, Place> m_places;
    std::set<size_t> m_raised;
    std::list<Ram> m_rams;
    std::map<std::string, Arm> m_arms;
    std::vector<News> m_news;
    uint32_t m_lastRam{};
};
