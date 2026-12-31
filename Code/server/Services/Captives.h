#pragma once

#include <Structs/BattleSide.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

/**
 * @brief Whoever gave up in a battle or was taken on the road, and works in a city of those who took them. Nothing else: no world and
 * no bodies, War says who is taken and who has the city. All times are hours of the game.
 *
 * A captive is somebody with a name and a home, or a soldier. They earn gold from the second day on, some of them run away at night,
 * players can take them along, and whoever has a name is home again after a month. Children are never among them.
 */
struct Captives
{
    struct Rules
    {
        bool IsOn{};
        double PerHead{12.};     // gold a day
        double EarnsAfter{24.};
        double Flees{0.02};      // of them in a night, twice as many without enough guards
        double HomeAfter{720.};  // whoever has a name
        double MostAway{0.1};    // of the people of a city
        double PerGuard{5.};     // so many can be watched by one of the city's guards
        uint32_t InBattle{10};   // who give up at most
        double Bands{48.};       // from one time a side sends somebody out for people on the road to the next
        double AgainAfter{720.}; // until the same person can be taken again
        bool AreLed{};           // soldiers don't stay in a city that was only just taken, guards bring them to where their ruler sits
        double LedAfter{10.};
        uint32_t Together{10};   // in one column
        // What becomes of them. Without the market everything is as it was
        bool HasMarket{true};
        double DecideAfter{6.};  // hours until a commander says what they're for
        double SlaveEarns{2.};   // times as much as the others
        double WearsOut{120.};   // hours a slave surely stands the work
        double Dies{0.08};       // of them in a day after that
        double Price{60.}, MostPrice{300.}; // gold for one, on the market
        double Arms{0.5};        // part of a soldier's price, to arm one
        uint32_t InCart{5};      // who sit in one carriage
        double Trades{10.};      // hours from one time a leader looks at the market to the next
    };
    enum class State : uint8_t
    {
        kHeld,
        kFollows, // a player who takes them along
        kWalks,   // home, free
        kLed,     // on the road to City, between guards
    };
    enum class Fate : uint8_t
    {
        kNew, // nobody has decided
        kJail,
        kSlave,
        kVillager, // free, and lives there now
    };
    enum class Kind : uint8_t
    {
        kPerson,
        kTrade, // somebody who has learned one
        kSoldier,
        kElite,
    };
    struct Captive
    {
        std::string Key;  // "skyrim.esm_1a66e", or "captive7" for a soldier
        Kind Is{};
        uint8_t Side{};   // whose they are
        uint8_t Holder{};
        size_t City{};    // where they work, a place of BattleRoad
        size_t Home{};    // BattleRoad::kPlaces when it's not in Skyrim
        double Since{};   // hours they've been there
        State How{};
        std::string Player; // whom they follow
        double Left{};      // until they're home
        Fate As{};
        double Waits{};     // hours since they came into these hands, or since they're free to live there
        double Slaved{};    // hours of work as a slave
        uint32_t Offer{};   // on the market, the number in War
        std::string By;     // who decided it, empty: a commander
        uint8_t Before{255}; // who sold them, and for how much
        double Paid{};
        bool IsDying{};     // somebody with a name: the world has to agree
    };
    enum class Reason : uint8_t
    {
        kFled,
        kIsHome,
        kFreed,
        kDied,
    };
    struct Release // no captive any more
    {
        Captive Who;
        Reason Why{};
    };

    void SetRules(const Rules& acRules) noexcept { m_rules = acRules; }
    [[nodiscard]] const Rules& GetRules() const noexcept { return m_rules; }

    [[nodiscard]] const std::vector<Captive>& All() const noexcept { return m_all; }
    [[nodiscard]] Captive* Find(const std::string& acKey) noexcept;
    [[nodiscard]] static uint32_t RoomOf(size_t aPlace) noexcept;
    [[nodiscard]] uint32_t CountAt(size_t aPlace) const noexcept;
    [[nodiscard]] uint32_t CountSettled(size_t aPlace) const noexcept; // who came as captives and live there now
    [[nodiscard]] uint32_t CountSlaves(size_t aPlace) const noexcept; // who works there now
    [[nodiscard]] uint32_t CountOf(uint8_t aHolder) const noexcept;
    // People of that city who are captives somewhere
    [[nodiscard]] uint32_t CountAway(size_t aCity) const noexcept;
    // Gold in an hour
    [[nodiscard]] double EarnAt(size_t aPlace) const noexcept;

    // The key of somebody without a name. They keep it for good
    [[nodiscard]] std::string NewKey() noexcept { return "captive" + std::to_string(++m_last); }
    [[nodiscard]] bool MayBeTaken(const Captive& acWho) const noexcept;
    // Whether there was room and they hold such people
    bool Take(Captive aWho, bool aIsRuler = false) noexcept;
    // A leader in irons: no room or rest is asked about, and while he's kept he neither gets away nor goes home
    void LockLeader(Captive aWho) noexcept
    {
        aWho.Since = 0.;
        aWho.How = State::kHeld;
        m_all.push_back(std::move(aWho));
    }
    void Keep(const std::string& acKey, bool aIsKept) noexcept { aIsKept ? void(m_kept.insert(acKey)) : void(m_kept.erase(acKey)); }
    // Guards of each city who can watch somebody
    void Pass(double aHours, double aClock, const std::vector<double>& acGuards, std::mt19937& aRandom) noexcept;
    bool Follow(const std::string& acKey, const std::string& acPlayer) noexcept;
    // Back to work, the player has left them
    bool Return(const std::string& acKey) noexcept;
    // To another city of whoever holds them, on foot. Whether there's room. From then on it's up to the guards
    bool Lead(const std::string& acKey, size_t aCity) noexcept;
    bool Arrive(const std::string& acKey) noexcept;
    // They're free and need so long to get home
    bool Free(const std::string& acKey, double aHours) noexcept;
    // To somebody else, who locks them up there
    bool Hand(const std::string& acKey, uint8_t aHolder, size_t aCity) noexcept;
    bool Forget(const std::string& acKey, Reason aWhy) noexcept;
    // They wear the armor of whoever held them from now on: gone, and nobody hears of it
    void Drop(const std::string& acKey) noexcept { std::erase_if(m_all, [&](const Captive& acOne) { return acOne.Key == acKey; }); }
    // Who has to stay where they are because somebody else does something with them
    void SetBusy(std::set<std::string> aKeys) noexcept { m_busy = std::move(aKeys); }
    [[nodiscard]] bool IsBusy(const std::string& acKey) const noexcept { return m_busy.count(acKey) != 0; }
    [[nodiscard]] static const char* NameOf(Fate aFate) noexcept;
    bool ReadFate(const std::vector<std::string>& acWord) noexcept;
    // The city has a new owner. Those who go free go home, aHours tells how long that takes from there
    template <class Friend, class Hours> void Fall(size_t aCity, uint8_t aOwner, const Friend& acIsFriend, const Hours& acHours) noexcept
    {
        for (Captive& captive : m_all)
        {
            if (captive.City != aCity || captive.How == State::kWalks || captive.How == State::kLed)
                continue;
            if (acIsFriend(captive.Side) || (!Holds(aOwner, captive.Is) && captive.As != Fate::kVillager))
                Free(captive.Key, acHours(captive));
            else
            {
                captive.Holder = aOwner;
                captive.Offer = 0;
                if (captive.As != Fate::kVillager)
                {
                    captive.As = Fate::kNew;
                    captive.Waits = 0.;
                }
            }
        }
    }

    [[nodiscard]] static bool Holds(uint8_t aSide, Kind aKind) noexcept;
    [[nodiscard]] std::vector<Release> TakeReleased() noexcept { return std::exchange(m_released, {}); }

    [[nodiscard]] std::string Write(const std::vector<std::string>& acSides, const std::vector<std::string>& acPlaces) const noexcept;
    // Of a saved world, one after the other
    void Add(Captive aWho, const std::string& acKind, const std::string& acState) noexcept;
    void Remember(const std::string& acKey, std::optional<double> aHour) noexcept;
    void SetHours(double aHours) noexcept { m_hours = aHours; }

  private:
    Rules m_rules;
    std::vector<Captive> m_all;
    std::vector<Release> m_released;
    std::map<std::string, double> m_takenAt; // hours, whoever has a name
    std::set<std::string> m_busy;
    std::set<std::string> m_kept;
    double m_hours{}, m_night{-24.};
    uint32_t m_last{};
};
