#pragma once

#include "War.h"

#include <cstdint>
#include <list>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

/**
 * @brief Whoever watches the roads around the cities, in the armor of the side that has them: nothing else, no world, no players'
 * games, no clock of its own.
 *
 * Every city has a few groups, and so has every village that can be taken. Each of them walks half the way to some other city, turns around and comes home. They fight when they
 * meet a group of an enemy, and when they see an army one of them runs to the city it's on the way to. When the city changes hands the new owner's take their place. One of them
 * can also run home with a message, alone. And every morning a few of them bring a city's taxes to wherever their ruler sits.
 */
struct Patrols
{
    struct Rules
    {
        uint32_t PerCity{3}, Men{4};
        // With barracks every city and every village has so many, and the more places a side has the more men walk in each: one more for every so many
        uint32_t PerTown{3}, MostMen{12};
        double PlacesPerMan{2.};
        double Furthest{70000.}; // from their city
        double Around{30000.};   // from their village
        double Rests{120.};      // seconds at home, before they go out again
        double Back{24.};        // hours until others take the place of those who were killed
        double Courier{8.};      // how much faster somebody is who runs home with a message
        bool NewsTravels{true};  // a city only hears of an army when one of them gets there. Off: at once
        double Escapes{0.65};    // how often somebody on a horse gets away from enemies he runs into
        double Scout{2.}, ScoutLost{0.15}, ScoutWrong{0.2}; // how much faster than an army one is, how many never come home, and how far off they are
        double RaidStopped{0.25}; // how often the guards of a farm are faster than those who are out for gold
        uint32_t RaidDies{9};
        uint32_t WagonMen{4};    // who guard the taxes
        uint32_t Guards{4};      // and captives, and one more for every four of those
        double GoldPerMan{500.}; // and one more for so much of it
        March::Rules Road;
    };
    struct Patrol
    {
        uint32_t Id{}; // never one of War's armies
        uint8_t Side{};
        size_t City{}, To{}; // theirs, and the one at the other end of the road
        bool IsBack{};       // on the way home
        uint32_t Message{};  // the number of the one they bring home, 0 for a patrol
        double Gold{};       // taxes for the city they go to, 0 for a patrol
        uint32_t Army{};     // the number of the one they run to tell about, 0 for a patrol
        size_t Warns{};      // the city that has to know of it
        bool IsScout{}, IsRaid{}; // sent out by their ruler. City is where they come from then, which can be a camp
        bool IsForKey{};          // a raid after the guard with the key of the slaves who dig at To, not after gold
        double KeyFor{-1.};       // seconds they still go for him, less than 0: they aren't there yet
        std::optional<bool> KeyGuard; // whether he lives, nothing when nobody sees him
        std::vector<std::string> Captives; // whom they bring to City, soldiers who gave up. They count as some of the walkers, the others are the guards
        std::optional<double> Seen; // of a scout on the way home: how many were there
        BattleRoad::Place Last; // where they were
        double Turns{};      // how far they go
        double Waits{};
        March Walk;
        std::map<std::string, bool> SeenArmies; // whom they've told about
        uint32_t Order{};    // somebody told them to: the number of it in War, and how often they have been there
        uint32_t Seeks{};    // and the men who are out he's after with it, by their number in War
        uint32_t Brings{};   // one who rides with what their ruler told, to the commander it's for: the number of it in War
        uint32_t Laps{};
        bool IsAround{};     // he took the other road
        // A route of War: its stops as they were when these left, where they are on it, and their place
        uint32_t Route{}, Version{}, Step{};
        uint32_t Squad{};      // of War, and what they are then
        BattleSide::Mix Mix{};
        std::vector<War::Route::Stop> Path;
        size_t Home{};
        bool IsLoop{}, Reverse{}, Detours{}, MidRoad{}, GoesMid{};
        uint32_t Spur{};       // the footpath they are on, as in War::Route::Stop
        bool IsDown{};         // and on the way back to the road, where they left it
        double LeftAt{};
        double Looked{};       // so far along his road they have looked at him, at checkpoints
        bool Stands{}; // while Waits: at a stop where they were told to stay for hours, for everybody to see

        [[nodiscard]] bool IsOnErrand() const noexcept { return Order || Brings || Message || Army || IsScout || IsRaid || Gold > 0. || !Captives.empty(); }
        [[nodiscard]] uint32_t CountGuards() const noexcept { return Walk.GetAlive() - std::min(Walk.GetAlive(), static_cast<uint32_t>(Captives.size())); }
    };
    enum class Outcome : uint8_t
    {
        kRuns,
        kThere,
        kDead,
    };
    struct Message // somebody carries it to their city
    {
        size_t City{};
        uint8_t Side{};
        Outcome Is{};
        uint32_t PatrolId{};
        BattleRoad::Place Last; // where he fell
        uint8_t Killer{255};    // the side that caught him, as far as anybody knows
    };

    struct Wagon // has got somewhere, or not
    {
        uint32_t Id{};
        uint8_t Side{};
        size_t From{}, To{};
        double Gold{};
        BattleRoad::Place Last;
        bool IsRobbed{};
        double Over{}; // seconds since then
        bool IsLoot{};  // no taxes, somebody took that from the farms of From
    };

    struct Runner // one of a patrol who runs off by himself, in front of somebody
    {
        uint32_t From{}, Group{}, Id{}; // the patrol he was in, and his number from here on
    };

    struct Rescue // captives whose guards are dead
    {
        std::vector<std::string> Keys;
        BattleRoad::Place Last;
        std::optional<uint8_t> By; // nobody in particular: a player
    };

    static constexpr uint32_t kRiders = 0xE0000000, kLeaders = 0xF0000000; // the numbers of those who ride: for the War Table, and from the second on for the leaders
    static constexpr uint32_t kFirstId = 1u << 20, kMost = 1u << 19; // behind those are the numbers of Musters

    void SetRules(const Rules& acRules) noexcept { m_rules = acRules; }

    [[nodiscard]] std::list<Patrol>& All() noexcept { return m_patrols; }
    [[nodiscard]] const std::list<Patrol>& All() const noexcept { return m_patrols; }
    [[nodiscard]] Patrol* Find(uint32_t aId) noexcept;
    [[nodiscard]] const Patrol* Find(uint32_t aId) const noexcept { return const_cast<Patrols*>(this)->Find(aId); }

    // Hours of the game that went by
    void Pass(double aHours) noexcept;
    // Once a second, after all of them have walked: new ones set out, and they turn around where they should
    void Tick(War& aWar, double aSeconds) noexcept;
    // One of them runs home. The new group, it goes by itself from here on. None when there's nobody or no such number
    Patrol* Send(uint32_t aPatrol, uint32_t aGroup, uint32_t aNumber) noexcept;
    // Somebody on a horse with a message, its number from kRiders on, by the other road if he's told to. The seconds he needs, negative:
    // there is no road, or somebody has that number
    double Ride(uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aNumber, bool aIsAround = false) noexcept;
    // Somebody alone with a message, a word or an order: no soldier touches him, only thieves do
    [[nodiscard]] static bool IsCourier(const Patrol& acPatrol) noexcept { return (acPatrol.Brings || acPatrol.Message || acPatrol.Army) && acPatrol.Gold <= 0. && acPatrol.Captives.empty() && !acPatrol.IsRaid; }
    bool CourierKilled(War& aWar, uint32_t aId, std::optional<uint8_t> aBy) noexcept;
    // What that takes, without sending anybody
    [[nodiscard]] double TimeOf(size_t aFrom, size_t aTo) const noexcept;
    // Of somebody on a horse who is on the way
    [[nodiscard]] double RideOf(const Patrol& acPatrol) const noexcept;
    // Nobody asks for him any more. Whoever is still on the way goes home
    void Forget(uint32_t aNumber) noexcept;
    void CaughtBy(uint32_t aNumber, uint8_t aSide) noexcept;
    [[nodiscard]] const std::map<uint32_t, Message>& GetMessages() const noexcept { return m_messages; }
    // Seconds until it's there
    [[nodiscard]] double TimeOf(const Message& acMessage) const noexcept;
    [[nodiscard]] double TimeOf(const Patrol& acPatrol) const noexcept;
    // The taxes that aren't on the road any more, for a while
    [[nodiscard]] const std::list<Wagon>& GetWagons() const noexcept { return m_wagons; }
    // Where guards of taxes were killed with players around: they have the gold now
    [[nodiscard]] std::vector<Wagon> TakeSpoils() noexcept { return std::exchange(m_spoils, {}); }
    // Who has left a patrol with bodies: one of those belongs to him now
    [[nodiscard]] std::vector<Runner> TakeRunners() noexcept { return std::exchange(m_runners, {}); }
    // A scout, or so many men who are out for gold
    void SendOut(uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aMen, bool aIsForKey = false, double aPast = 0.) noexcept;
    // Those who are at a mine now, for whoever knows about bodies
    [[nodiscard]] std::vector<uint32_t> AtKeys() const noexcept;
    void SetKeyGuard(uint32_t aId, std::optional<bool> aIsAlive) noexcept;
    [[nodiscard]] std::vector<Rescue> TakeRescues() noexcept { return std::exchange(m_rescues, {}); }
    // Captives and guards, so far along the road already
    void LeadOff(uint8_t aSide, size_t aFrom, size_t aTo, std::vector<std::string> aKeys, uint32_t aGuards, double aWay) noexcept;
    // One of the captives is dead. Whose key it was, one is like the other
    std::string LoseCaptive(Patrol& aPatrol) noexcept;
    // Of the city, how many groups it has
    [[nodiscard]] size_t CountFor(size_t aCity) const noexcept;
    // And how many men of that side walk in one
    [[nodiscard]] uint32_t MenFor(const War& acWar, uint8_t aSide) const noexcept;

    [[nodiscard]] std::vector<std::string> TakeNews() noexcept { return std::exchange(m_news, {}); }

    // Only the messages and the taxes: everybody else walks somewhere anyway
    [[nodiscard]] std::string Write() const noexcept;
    void Read(const std::string& acText) noexcept;

  private:
    [[nodiscard]] uint32_t NewId() noexcept;
    void SetOut(Patrol& aPatrol, bool aIsNew, uint32_t aMen) noexcept;
    void GoBack(Patrol& aPatrol) noexcept;
    void Meet(War& aWar) noexcept;
    void CheckPassers(War& aWar) noexcept; // at checkpoints
    void HuntRiders(War& aWar) noexcept;   // thieves
    // One of them runs to the city that an army is on its way to. Whether there was anybody
    bool Tell(Patrol& aPatrol, const War::Army& acArmy) noexcept;
    void Warn(War& aWar, uint32_t aArmy, size_t aCity) noexcept;
    void Load(size_t aFrom, size_t aTo, uint8_t aSide, double aGold, double aWay) noexcept;
    // Of captives: whether they're still on the way
    bool Guard(War& aWar, Patrol& aPatrol) noexcept;
    // Whoever killed them has their gold, and their captives are free. Nobody in particular: a player
    void Rob(War& aWar, Patrol& aPatrol, std::optional<uint8_t> aSide) noexcept;
    [[nodiscard]] March::Rules RulesOf(uint8_t aSide, bool aIsCourier, bool aRides = false) const noexcept;
    [[nodiscard]] March::Rules RulesOf(const Patrol& acPatrol) const noexcept;
    void Errand(War& aWar, Patrol& aPatrol, double aWay, double aLength, double aSeconds) noexcept;
    // The guard with the key. Whether they go home now
    [[nodiscard]] bool GoForKey(War& aWar, Patrol& aPatrol, double aWay, double aLength, double aSeconds) noexcept;
    // Men who were told to patrol: there, back, and out again a few times. False when there's no road
    bool SetOut(Patrol& aPatrol, size_t aTo, uint32_t aMen, double aWay, bool aIsBack) noexcept;
    void Round(War& aWar, Patrol& aPatrol, double aWay, double aLength, double aSeconds) noexcept;
    // Those on a route of several stops: on to the next one. False when there's no way to go on
    bool Head(War& aWar, Patrol& aPatrol, uint32_t aMen) noexcept;
    void Routed(War& aWar, Patrol& aPatrol, double aWay, double aSeconds) noexcept;
    bool Obey(War& aWar, Patrol& aPatrol, uint32_t aMen, double aWay, bool aIsHome) noexcept; // told something else on the way: they turn to it right where they are
    std::set<uint32_t> m_routesSeen;
    // Somebody rides with what was told
    void Ride(War& aWar, const War::Dispatch& acDispatch) noexcept;

    Rules m_rules;
    std::list<Patrol> m_patrols;
    std::map<uint32_t, Message> m_messages;
    std::map<size_t, std::vector<double>> m_missing; // by city, the hours until somebody comes for those who fell
    std::list<Wagon> m_wagons;
    std::vector<Wagon> m_spoils;
    std::vector<Runner> m_runners;
    std::vector<Rescue> m_rescues;
    std::vector<std::string> m_news;
    std::mt19937 m_random{std::random_device{}()};
    uint32_t m_lastId{};
    bool m_hasBegun{};
    bool m_hasVillages{};
};
