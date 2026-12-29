#pragma once

#include <Events/PacketEvent.h>
#include <Messages/NotifyBattle.h>
#include <Services/Battle.h>
#include <Services/CaptiveGround.h>
#include <Services/Musters.h>
#include <Services/Patrols.h>
#include <Services/War.h>
#include <Services/WarTable.h>
#include <Structs/GameId.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct World;
struct Player;
struct UpdateEvent;
struct RequestBattle;
struct RequestDeathStateChange;

/**
 * @brief Brings the war for the cities into the world. War knows who owns what and sends the armies, March has them on the road and
 * Battle the rules of a fight; this tells them who stands where, has the games of the players bring in whom they ask for, and hands
 * out the reward.
 *
 * Nobody is told of an army, only whoever is close to it finds out, and everybody the people tell about it. The helper of the talking
 * NPCs hears all of it and says what they do then (see docs/CityBattles.md).
 */
struct BattleService
{
    using Facts = std::multimap<std::string, std::string>;

    BattleService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~BattleService() noexcept = default;

    TP_NOCOPYMOVE(BattleService);

    // Of one of the fighters the game that had them let go: a body, or the battle is over. Nobody else needs them
    [[nodiscard]] bool IsDone(entt::entity aEntity) const noexcept;

    // Of somebody who was just killed: the battle for their city took them, whoever did it. Its people and guards count
    // wherever they ran to, others only in the city, and only when they have a name of their own
    [[nodiscard]] bool IsVictim(entt::entity aEntity, bool aHasName) const noexcept;

    // Soldiers have no time for anything else, in a battle or on the way to one
    [[nodiscard]] bool IsBusy(entt::entity aEntity) const noexcept;

    // A battle around that place outdoors, or an army that is close to it. Every body that lies there takes the place of a soldier
    [[nodiscard]] bool IsBusyAround(float aX, float aY) const noexcept;

    // SpawnTag.BaseId of a soldier. The last bit is their side
    [[nodiscard]] static bool IsDefender(const GameId& acTag) noexcept { return acTag.BaseId & 1; }

    // What the helper is told every time, and what it answers. False when the line is about something else
    void Report(Facts& aFacts) noexcept;
    bool Hear(const std::vector<std::string>& acLine) noexcept;
    // 29/12: the Dragonborn puts his people first. Somebody has lost health
    void Hurt(entt::entity aEntity) noexcept;

    // The server window's /battle, without anything behind it it says what there is
    void Command(const std::string& acLine) noexcept;

    // "!war ..." from a player who is logged in: their War Table (WarTable.h)
    void Table(Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnRequest(const PacketEvent<RequestBattle>& acMessage) noexcept;
    void OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept;

  private:
    struct Someone // everybody there is, looked at once a second
    {
        uint32_t Id{};
        Battle::Spot At;
        GameId Form, World, Cell, Tag;
        uint32_t OwnerId{};
        bool IsSoldier{}, IsDead{}, IsPlayer{};
        uint8_t Kind{}; // of a soldier
        bool Fought{};  // of a captive: gave up with this body
        bool IsLed{};   // a captive between guards on the road
    };
    struct Watcher // a player
    {
        Player* pPlayer{};
        uint32_t Id{};
        std::string Name;
        std::string Account; // the name they log in with, the War Table goes by that
        Battle::Spot At;                  // where they are, or were last under the sky
        Battle::Spot Here;                // where they are, in a room too
        GameId World, Cell;
        std::optional<uint32_t> Escort[NotifyBattle::Army::kColumns]; // who walks past them
    };
    struct Share // of everybody on one side of a battle
    {
        uint8_t Side{};
        BattleSide::Role Is{};
        uint32_t Count{};
    };
    struct Clash // a battle with players around
    {
        Battle Fight;
        uint8_t City{}, Side{};
        std::vector<Share> Attackers, Defenders;
        std::set<uint32_t> Before; // soldiers who were left over from another battle when this one began
        std::set<uint32_t> Told;   // players who know of it
        std::map<uint32_t, uint32_t> Present; // seconds every player was part of it
        std::map<uint32_t, uint32_t> Armed;   // and with a weapon in their hand
        std::map<uint32_t, uint32_t> Gold;
        double Began{}, Ended{};
        uint32_t Riders{}; // who can still come on a horse
        struct Leader // a captain or a lord
        {
            uint8_t Kind{};
            Battle::Side Which{};
            uint32_t Left{};
            double Next{}; // when another one can come
        };
        std::vector<Leader> Leaders;
        std::set<uint32_t> DeadLeaders;
        uint32_t ArmyId{}; // the first of them
        std::set<uint32_t> HasThought; // of giving up
        uint32_t Yielded{};            // how many did
        bool IsAlarm{};                // a barracks of the city is being taken, and it has been heard
    };
    struct Yielded // a soldier who gave up in a battle that isn't over
    {
        uint8_t City{}, Side{};
        bool IsAttacker{}, IsElite{};
        std::string Player; // to whom, when somebody talked them into it
    };
    struct Heard // the last word from the game that runs a soldier
    {
        uint64_t Tick{};
        uint32_t OwnerId{}, Moves{};
        double At{}, MovedAt{};
    };
    struct Word // the last one of a player's game about anybody
    {
        uint64_t Tick{};
        double At{}, Since{}; // when it came, and since when they come without a break
    };
    struct Fact // is told for a while, in case an answer gets lost
    {
        double Until{};
        std::string What, More;
    };

    void ReadRules() noexcept;
    void LookAround() noexcept;
    void PassTime() noexcept;
    // Soldiers whose game says nothing about them any more
    void WatchSoldiers() noexcept;
    // False while it hangs, loads or stands in a menu: then nothing it runs has gone anywhere
    [[nodiscard]] bool Answers(uint32_t aPlayerId) const noexcept;
    void WatchArmies() noexcept;
    void ChooseEscorts() noexcept;
    void WalkArmy(War::Army& aArmy) noexcept;
    void WalkPatrol(Patrols::Patrol& aPatrol) noexcept;
    // Who of the players that command plays right now and where, and whoever falls in with one of them
    void WatchCommanders() noexcept;
    void CallTheirMen() noexcept;
    // What a courier brings a player who commands, and what commanders say to each other before they march
    void TellCommanders() noexcept;
    void WalkCrowds() noexcept;
    // Who sees them, and what else is around there
    [[nodiscard]] March::View LookAt(uint32_t aId, uint8_t aColumn, uint8_t aOther) const noexcept;
    void Bring(const March::Step& acStep, uint32_t aId, uint8_t aSide, uint8_t aGear, BattleSide::Role aRole, bool aIsDefender, const Patrols::Patrol* apLeads = nullptr) noexcept;
    void Arrive(War::Army& aArmy) noexcept;
    void WatchCity(uint8_t aCity) noexcept;
    void Begin(uint8_t aCity) noexcept;
    void Continue(Clash& aClash) noexcept;
    void Finish(Clash& aClash) noexcept;
    // Nobody saw how it ended
    void Settle(uint8_t aCity) noexcept;
    // The next one of that side should be a captain or a lord
    [[nodiscard]] std::optional<uint8_t> NextLeader(Clash& aClash, Battle::Side aSide) const noexcept;
    [[nodiscard]] uint8_t KindOf(uint32_t aRoll, uint8_t aSide) const noexcept;
    void WatchOwners() noexcept;
    void KeepGarrison(uint8_t aCity) noexcept;
    // One who fought doesn't any more, dead or not
    void FallsOut(const Someone& acWho) noexcept;

    // Captives, in BattleCaptives.cpp
    void KeepCaptives() noexcept;
    void PutToWork() noexcept;
    void WatchFollowers() noexcept;
    void BringAlong() noexcept;
    [[nodiscard]] static bool AreTogether(const Someone& acWho, const Watcher& acPlayer) noexcept;
    void ShowCaptives() noexcept;
    void LetGo(const std::string& acKey) noexcept;
    bool Surrenders(const Someone& acWho, uint8_t aCity, const std::string& acPlayer) noexcept;
    void WatchWhoYields(Clash& aClash, const Battle::View& acView) noexcept;
    void Judge(uint8_t aCity, bool aHasFallen) noexcept;
    void ReportCaptives(Facts& aFacts) noexcept;
    void HearOfCaptives(const std::vector<std::string>& acLine) noexcept;
    // Where they should be at this time of the day
    // Four faces for soldiers and four for the elite, everybody keeps theirs
    [[nodiscard]] static uint8_t LooksOf(const Captives::Captive& acCaptive) noexcept;
    [[nodiscard]] const CaptiveGround::Spot* SpotOf(const Captives::Captive& acCaptive) noexcept;
    [[nodiscard]] const Someone* BodyOf(const Captives::Captive& acCaptive) const noexcept;
    // By the key that the helper has for somebody
    [[nodiscard]] std::string CaptiveOf(const std::string& acKey) const noexcept;
    [[nodiscard]] bool IsWatched(const Someone& acWho, float aFrom) const noexcept;
    [[nodiscard]] bool IsOut(size_t aCity, const Someone& acWho) const noexcept;

    // Whoever is left over from something, as soon as nobody looks
    void Sweep() noexcept;

    [[nodiscard]] Battle::View Look(uint8_t aCity) const noexcept;
    [[nodiscard]] GameId WorldOf(uint8_t aCity) const noexcept;
    [[nodiscard]] const Clash* FindClash(uint8_t aCity) const noexcept;
    [[nodiscard]] const War::Army* ArmyOf(const GameId& acTag) const noexcept;
    // The city a soldier belongs to who isn't on the road
    [[nodiscard]] std::optional<uint8_t> CityOf(const Someone& acSoldier) const noexcept;
    [[nodiscard]] bool IsDone(const Someone& acSoldier) const noexcept;
    [[nodiscard]] Someone See(entt::entity aEntity) const noexcept;
    // At a city, also in one of its houses
    [[nodiscard]] bool IsAround(const Watcher& acPlayer, uint8_t aCity) const noexcept;
    [[nodiscard]] bool IsAnyoneAround(uint8_t aCity) const noexcept;
    // Nobody could be fetched from there, so somebody else has to come
    [[nodiscard]] std::pair<uint8_t, BattleSide::Role> PickSide(const std::vector<Share>& acShares) noexcept;

    void BringIn(uint32_t aPlayerId, const Battle::Spot& acAt, const GameId& acWorld, const GameId& acTag, const std::vector<std::pair<uint32_t, bool>>& acSoldiers) noexcept;
    // Together with the horse they came on
    void TakeAway(uint32_t aId) noexcept;
    void CountWorth() noexcept;
    TiltedPhoques::Vector<NotifyBattle::Wish> m_wishes; // of the leaders, counted together with that
    [[nodiscard]] TiltedPhoques::Vector<NotifyBattle::Fight> FightsFor(const Watcher& acPlayer) const noexcept;
    void Tell() noexcept;
    // The flags of the places around somebody: whose fly there, and how far the next ones are
    void TellFlags(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept;
    bool m_showsFlags{}; // one of each side in a row beside everybody, to look at
    void TellBattle(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept;
    void AddFact(const std::string& acWhat, const std::string& acMore) noexcept;
    [[nodiscard]] std::string KeyOf(const GameId& acId) const noexcept;
    [[nodiscard]] std::optional<GameId> FormOf(const std::string& acKey) const noexcept;
    void Load() noexcept;
    void Save() noexcept;
    void SaveIn(double aSeconds) noexcept { m_saveAt = std::min(m_saveAt, Now() + aSeconds); }
    [[nodiscard]] double Now() const noexcept;
    [[nodiscard]] GameId IdOf(const char* acpPlugin, uint32_t aId) const noexcept;

    World& m_world;
    War m_war;
    WarTable m_table;
    Patrols m_patrols;
    Musters m_musters;
    std::map<uint8_t, Clash> m_clashes;     // by city, also for a while after it's over
    std::map<uint8_t, Battle> m_garrisons;  // by city, they only know where they stand
    std::vector<uint8_t> m_owners;          // of the cities, a second ago
    std::map<uint32_t, Yielded> m_yielded;  // by the number they have as a captive
    std::map<std::string, uint8_t> m_knownCaptives; // and who has them
    std::map<std::string, std::pair<size_t, size_t>> m_slots; // the city and the place in it that each captive has
    std::map<std::string, std::pair<size_t, const CaptiveGround::Spot*>> m_placed; // where those with a name were sent
    std::map<std::string, double> m_alone;  // since when nobody is with somebody who follows a player
    std::set<std::string> m_bound;          // who follow but stay captives
    std::map<std::string, std::pair<uint32_t, double>> m_works; // the bodies of those at work, and when they were last told what to do
    std::map<uint32_t, double> m_asked;     // a game brings that one in
    std::map<uint32_t, GameId> m_askedIn;   // and in which room or world, for those who follow a player
    std::map<uint8_t, std::pair<double, double>> m_bought; // since when and for how much a side has paid for captives today
    std::map<size_t, std::vector<Captives::Captive>> m_mayTake; // who can be met outside of each city
    std::map<uint8_t, bool> m_areOpen;      // cities that are on everybody's map in the players' games
    std::vector<Someone> m_everybody;
    std::vector<Watcher> m_players;
    std::map<uint32_t, Battle::Spot> m_outdoors; // where each player was last under the sky
    std::map<uint32_t, Heard> m_heard;
    std::map<uint32_t, Word> m_words;
    std::vector<Fact> m_facts;
    std::map<std::string, std::map<uint32_t, std::string>> m_answers; // to the numbered lines of the helper
    struct Told
    {
        NotifyBattle Last;
        double At{-1000.};
        uint32_t Relations{}, Worth{}; // which version of them
        TiltedPhoques::Vector<NotifyBattle::Fight> Fights; // without the seconds
        double FightsAt{-1000.};
    };
    std::map<uint32_t, Told> m_told; // by player
    TiltedPhoques::Vector<uint8_t> m_relations;
    TiltedPhoques::Vector<int8_t> m_feelings;
    TiltedPhoques::Vector<NotifyBattle::Called> m_names;
    std::map<std::pair<uint8_t, std::string>, int8_t> m_standings;
    std::set<uint32_t> m_murdered; // since the server runs, so that one death counts once
    std::map<std::string, uint32_t> m_lastLine; // by the first word: the number of the last line of whoever speaks for a side
    uint32_t m_relationsVersion{};
    TiltedPhoques::Vector<NotifyBattle::Worth> m_cityWorth, m_sideWorth;
    TiltedPhoques::Vector<uint32_t> m_treasury; // gold of each side
    TiltedPhoques::Vector<uint8_t> m_worthOwners;
    double m_worthAt{}; // when they were counted
    uint32_t m_worthVersion{};
    std::mt19937 m_random{std::random_device{}()};
    std::set<uint32_t> m_hurt; // players and soldiers of his who lost health since he was last told
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_hurtTold;
    [[nodiscard]] std::optional<uint8_t> SideOfSoldier(entt::entity aEntity) const noexcept;
    void TellHarm(Facts& aFacts) noexcept;
    void Mend(const std::string& acName) noexcept;
    double m_lastDay{-1.};
    double m_saveAt{1e300};
    bool m_isLoaded{};
    std::chrono::steady_clock::time_point m_began{std::chrono::steady_clock::now()}, m_next{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_deathConnection;
};
