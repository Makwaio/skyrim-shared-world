#pragma once

#include <Structs/CommanderWords.h>

#include <Structs/WarBalance.h>
#include <Structs/WarPowers.h>
#include <Messages/RequestSquad.h>
#include <Events/PacketEvent.h>
#include <Messages/NotifyBattle.h>
#include <Messages/NotifyGates.h>
#include <Messages/NotifyOutposts.h>
#include <Messages/NotifySight.h>
#include "Sight.h"
#include <Services/Battle.h>
#include <Services/Census.h>
#include <Services/Leaders.h>
#include <Services/CaptiveGround.h>
#include <Services/Musters.h>
#include <Services/Patrols.h>
#include <Services/Rivals.h>
#include <Services/PlayerChecks.h>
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
struct RequestGate;
struct RequestSight;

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
    [[nodiscard]] bool IsRepairing(size_t aBuilding, size_t aHand) const noexcept; // a soldier has that place at that house already

    // A man of a platoon whose body is gone or left behind: he comes after his player. False when he's not one to do that
    bool Strand(uint32_t aMan) noexcept;
    // Whether that one may be asked into this player's platoon: no commander, and somebody of the side they serve
    [[nodiscard]] bool MayJoin(const Player& acPlayer, uint32_t aMan, size_t* apLent = nullptr) const noexcept; // apLent: men of another side who come along in the same breath
    // For the War Table: how many of each kind a player has with them, and how many are on their way
    [[nodiscard]] War::Kinds PlatoonHaveOf(const std::string& acAccount) const noexcept;
    [[nodiscard]] War::Kinds PlatoonComingOf(const std::string& acAccount) const noexcept;

    // A battle around that place outdoors, or an army that is close to it. Every body that lies there takes the place of a soldier
    [[nodiscard]] bool IsBusyAround(float aX, float aY) const noexcept;

    // ---- For ExecutionService. Whoever is held in that city
    struct Prisoner
    {
        std::string Key;
        uint8_t Side{}, Holder{};
        bool HasName{};
        uint32_t Body{}; // server id, 0 while they have none
    };
    [[nodiscard]] std::vector<Prisoner> PrisonersIn(size_t aCity) const noexcept;
    // They're to come outside, close to that place but where nobody sees it. From then on nobody else sends them anywhere
    void Condemn(const std::string& acKey, size_t aCity, float aX, float aY, float aZ) noexcept;
    void Reprieve(const std::string& acKey, bool aIsFree) noexcept; // back to work, or home
    [[nodiscard]] bool IsFoughtOver(size_t aCity) const noexcept;   // a battle in it, or the enemy at the walls
    void CarryOut(const std::string& acKey) noexcept;               // it's done, and nobody was there to see it
    [[nodiscard]] int CommandsFor(const std::string& acAccount) const noexcept { return m_table.SideOf(acAccount); }
    // Of anybody around, by the key the helper has for them. And back
    [[nodiscard]] std::optional<uint32_t> FindBody(const std::string& acKey) const noexcept;
    [[nodiscard]] std::string KeyOfBody(uint32_t aId) const noexcept;
    // A soldier's blow would have killed somebody who attacked a player: they're tied up instead, and jailed for a day (BattleCarriages.inl)
    void Subdue(uint32_t aWho, uint32_t aSoldier) noexcept;
    // An arrest somewhere: their commander, or else the men who have the prisoner, call a carriage. It's made in a city and drives
    // from there; where no city can, a cart comes as before. False: neither
    bool CallCarriage(uint8_t aSide, float aX, float aY) noexcept;
    [[nodiscard]] std::string CaptiveKeyOf(const std::string& acKey) const noexcept { return CaptiveOf(acKey); }
    [[nodiscard]] std::optional<uint8_t> SideOfBody(uint32_t aId) const noexcept; // of a soldier

    // SpawnTag.BaseId of a soldier. The last bit is their side
    [[nodiscard]] static bool IsDefender(const GameId& acTag) noexcept { return acTag.BaseId & 1; }

    // What the helper is told every time, and what it answers. False when the line is about something else
    void Report(Facts& aFacts) noexcept;
    bool Hear(const std::vector<std::string>& acLine) noexcept;
    [[nodiscard]] War& GetWar() noexcept { return m_war; }
    [[nodiscard]] int SwornTo(const std::string& acAccount) const noexcept { return m_table.SideOf(acAccount); } // a side, or -1
    // 29/12: the Dragonborn puts his people first. Somebody has lost health
    void Hurt(entt::entity aEntity) noexcept;

    // The server window's /battle, without anything behind it it says what there is
    void Command(const std::string& acLine) noexcept;

    // The server window's /gate (BattleGates.cpp)
    void GateCommand(const std::string& acLine) noexcept;
    // The hidden walls of a village stand from now on (the Dragonborn's snap, or the server window). Nothing while the gates are off
    void RaiseWalls(size_t aPlace) noexcept;
    void Chime(size_t aPlace) noexcept; // the Dragonborn's dusk bell: only the sound
    [[nodiscard]] static bool RaisesWalls() noexcept;
    // Where attackers have to go first, nothing when the way in is open
    [[nodiscard]] std::optional<CityGate::Point> GateInTheWay(size_t aPlace) const noexcept;

    // "!missing" and "!buyback <number> [how many]"
    void Notices(Player* apPlayer, const std::string& acLogin, const std::string& acRest, bool aIsBuying) noexcept;
    // "!war ..." from a player who is logged in: their War Table (WarTable.h)
    void Table(Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept;
    // Something a player says, typed or spoken. False: it was for no commander, see BattleVoice.inl
    bool HearVoice(Player* apPlayer, const std::string& acText) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnRequest(const PacketEvent<RequestBattle>& acMessage) noexcept;
    void OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept;
    void OnPower(const PacketEvent<RequestSquad>& acMessage) noexcept; // a player casts their side's power

  private:
    std::vector<std::pair<uint32_t, uint8_t>> m_keyGuards; // guards with the key of the slaves, by their body, and the side that goes for them
    struct Someone // everybody there is, looked at once a second
    {
        uint32_t Id{};
        Battle::Spot At;
        GameId Form, World, Cell, Tag;
        uint32_t OwnerId{};
        bool IsSoldier{}, IsDead{}, IsPlayer{};
        uint8_t Kind{}; // of a soldier
        uint8_t Side{0xFF}; // and whose he is
        bool Fought{};  // of a captive: gave up with this body
        bool IsLed{};   // a captive between guards on the road
        bool IsConjured{}; // got up again or was called: no soldier who counts
        uint32_t Base{};   // in the plugin, of a soldier
        bool IsOfPlatoon{}; // a player leads him, or did: Tag says nothing of an army or a place any more
        bool IsLetGo{};     // and is back in a barracks, his body goes when nobody looks
    };
    struct Post // a place, a patrol or an army that a man belongs to
    {
        enum : uint8_t { kNone, kPlace, kPatrol, kArmy };
        uint8_t Is{};
        uint32_t Id{};
        double Full{}; // so many it had before anybody was taken: so many again, his place is taken
    };
    struct PlatoonMan // see BattlePlatoon.inl
    {
        uint8_t Side{}, Kind{}; // of War::Kinds
        Battle::Spot At;
        bool IsBack{};
        uint32_t Base{};              // in the plugin, the same face when he comes after
        GameId In;                    // the land or the room he's in
        std::string Account;          // of the player he's with
        std::optional<SquadStep> Step; // what he was told, none: he follows
        uint8_t Apart{};              // seconds he has been left behind
        Post From; // where he was taken from
        bool Outdoors{};              // In is the land of Skyrim's map, not a room
        Battle::Spot Out{};           // where he last was under the sky
    };
    std::map<uint32_t, PlatoonMan> m_platoon; // by their bodies
    struct Trailer // has no body just now: his player went where he couldn't walk (BattlePlatoon.inl)
    {
        std::string Account;
        uint8_t Side{}, Kind{};
        uint32_t Base{};
        std::optional<SquadStep> Step;
        Battle::Spot Stood;
        GameId StoodIn;
        Post From;
        double Ready{}; // not before this
        bool ByDoor{};  // he stands at the door his player went through
        bool Outdoors{}; // StoodIn is the land, not a room
        Battle::Spot Out{}; // where he last stood under the sky
    };
    struct Hop // a player went from one place into another
    {
        GameId From, To;
        Battle::Spot Exit, Entry; // where they left the first, and came into the second
        bool FromOutdoors{}, ToOutdoors{}; // on Skyrim's map
        double Since{};
    };
    struct Walked // where a player went, for the men who walk after them
    {
        GameId In, Was;
        Battle::Spot Door, Exit, Last;   // came in here, left the place before there, and is here
        std::vector<Battle::Spot> Crumbs; // the way they walked, under the sky
        std::vector<Hop> Hops;            // their last doors, the oldest first
        bool IsOutdoors{};
        double At{}, Next{};
        bool IsTold{};
    };
    std::map<std::string, Walked> m_walked; // by account
    struct Trail // some of them, their player's game was asked to bring them
    {
        uint32_t PlayerId{};
        std::string Account;
        GameId In;
        std::vector<Trailer> Men;
        double At{};
        size_t Came{};
    };
    std::vector<Trailer> m_trailers;
    struct Leaving // was let go and is on his way
    {
        uint8_t Side{}, Kind{};
        uint32_t Man{}; // his body, while he has one
        Post From, To;
        uint8_t Rank{}; // of To: 3 his own place, 2 somebody short of men, 1 a barracks, 0 not picked yet
        Battle::Spot At;
        double Arrives{};
    };
    struct Aim
    {
        Post To;
        uint8_t Rank{};
        Battle::Spot At;
    };
    std::vector<Leaving> m_leaving;
    [[nodiscard]] std::optional<double> MenAt(const Post& acPost, uint8_t aSide) noexcept; // there now. Nothing: it's gone
    [[nodiscard]] double StrengthOf(const Post& acPost, uint8_t aSide) noexcept;           // and those who are out of there with a player
    [[nodiscard]] Post PostOf(const Someone& acWho) noexcept;
    [[nodiscard]] uint8_t RankOf(const Leaving& acMan, const Post& acPost) noexcept;
    [[nodiscard]] Aim AimFor(const Leaving& acMan) noexcept;
    void SendHome() noexcept;
    std::map<uint32_t, Trail> m_trails; // by their number, the same numbers as m_joiners
    std::map<std::string, std::pair<GameId, double>> m_wasIn; // by account: where, and since when
    std::map<std::string, GameId> m_fullIn;                   // where no more of them fit
    std::string m_platoonText;
    bool m_hasReadPlatoons{};
    void BringTrailers() noexcept;
    void KeepPlatoons() noexcept;
    void FollowPlatoons() noexcept;
    void CallPlatoon(const std::string& acAccount, double aX, double aY) noexcept;
    void LeavesUnit(const Someone& acWho, uint8_t aKind) noexcept;
    [[nodiscard]] std::optional<size_t> BarracksNear(uint8_t aSide, const Battle::Spot& acAt) const noexcept;
    struct Joiners // on their way to a player who has room for them
    {
        uint32_t Number{}, PlayerId{};
        std::string Account;
        uint8_t Side{};
        War::Kinds Men{};
        size_t From{};
        double At{}; // when they're there, and once brought in since when
        bool IsSent{};
        bool HasSpot{}; // they walked up to their player: they are brought in where they stood
        float SpotX{}, SpotY{};
    };
    std::map<uint32_t, Joiners> m_joiners; // by their number
    uint32_t m_lastJoin{1};
    double m_nextJoin{};
    void FillPlatoons() noexcept;
    void SendBack(const Joiners& acJoiners) noexcept;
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
        [[nodiscard]] bool Sees(uint32_t aId) const noexcept { return std::find(std::begin(Escort), std::end(Escort), aId) != std::end(Escort); }
    };
    struct Cry // somebody who is in a fight with a player, and the side that comes to help
    {
        uint32_t Foe{};
        uint8_t Side{};
        double Until{};
    };
    static constexpr double kCryLasts = 10.;
    std::vector<Cry> m_cries;
    void Aid(const Player* apAsks, const std::string& acLine) noexcept;
    // One player struck another: the soldiers of the side the struck one serves arrest whoever began it (BattleHelp.inl)
    struct Blows
    {
        double First{}, Last{};
        uint32_t Count{};
    };
    std::map<std::pair<std::string, std::string>, Blows> m_blows; // by the logins of who struck and who was struck
    void HitBy(const Player* apAsks, const std::string& acLine) noexcept;
    void TellCries(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept;
    struct Anger // a player who has struck the men of a side, see BattleNeutral.inl
    {
        uint32_t Player{};
        uint8_t Side{};
        double Until{};
    };
    static constexpr double kAngerLasts = 45.;
    std::vector<Anger> m_angers;
    void Struck(const Player* apAsks, const std::string& acLine) noexcept;
    void TellWhoServes(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept;
    void TellGoals(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept; // where a commander sends them, see BattleGoals.inl
    [[nodiscard]] uint32_t ChiefOf(const std::string& acAccount) const noexcept;
    [[nodiscard]] int GuestOf(const std::string& acAccount) const noexcept;
    void TellPlatoonOwner(const Watcher& acPlayer, const std::string& acText) const noexcept;
    struct Called // a commander a player has called: his army, or the barracks he stands at
    {
        uint32_t Army{};
        size_t Place{BattleRoad::kPlaces};
        uint32_t Body{};
        std::string Name;
    };
    struct Voiced // who follows a player, or hears an order as soon as he's out of the gate
    {
        uint32_t Army{};
        uint8_t Side{};
        std::string Account, Order;
        std::vector<std::string> More;
        double Since{};
        bool IsOn{}, IsAway{};
    };
    std::map<std::string, std::vector<Called>> m_called; // by account, commander 1 is the first
    std::vector<Voiced> m_voiced;
    [[nodiscard]] uint32_t CalledNumberOf(const std::string& acAccount, const Someone& acCaptain) const noexcept;
    void AnswerAs(const Watcher& acPlayer, uint32_t aNumber, const Called& acWho, const std::string& acText, const char* acpGesture) noexcept;
    std::vector<std::pair<size_t, float>> HearersOf(const Watcher& acPlayer, uint8_t aSide) noexcept;
    std::pair<std::string, const char*> Obeys(const Watcher& acPlayer, uint8_t aSide, size_t aSlot, const CommanderWords::Call& acCall, float aFar) noexcept;
    bool Direct(uint8_t aSide, uint32_t aArmy, const std::string& acOrder, const std::vector<std::string>& acMore, const std::string& acAccount, std::string& aWhyNot) noexcept;
    void WatchVoiced() noexcept;
    struct Guest // a player who has joined a commander's platoon, see BattleGuest.inl
    {
        std::string Account;
        uint32_t Body{}, Officer{}; // the commander's
        uint8_t Side{};
        std::string Name;
        Battle::Spot At; // where the commander was last
        double FarSince{-1.};
    };
    std::vector<Guest> m_guests;
    [[nodiscard]] const Guest* HostedOf(const std::string& acAccount) const noexcept;
    [[nodiscard]] bool IsSparing(uint8_t aSide, uint8_t aGuestOf) const noexcept;
    void Guesting(Player* apAsks, const std::string& acAccount, const std::string& acLine) noexcept;
    void Betrays(const Player* apWho, uint32_t aBody, uint8_t aStruck) noexcept;
    void TickGuests() noexcept;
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
        std::map<uint8_t, uint32_t> Mounts; // of each side, who can still come on a horse
        struct Leader // a captain or a lord
        {
            uint8_t Kind{};
            Battle::Side Which{};
            uint32_t Left{};
            double Next{}; // when another one can come
            int Of{-1};    // whose lord he is
        };
        std::vector<Leader> Leaders;
        std::set<uint32_t> DeadLeaders;
        uint32_t ArmyId{}; // the first of them
        std::set<uint32_t> HasThought; // of giving up
        uint32_t Yielded{};            // how many did
        bool IsAlarm{};                // a barracks of the city is being taken, and it has been heard
        // Those who raise the dead, call creatures and send them back
        struct Asked // a game brings that one in
        {
            uint32_t Caller{}, Base{};
            uint8_t Army{};
            Battle::Spot At;
            double Until{};
        };
        WarConjure::Battle Conjures;
        std::vector<Asked> Calls;
        std::map<uint32_t, double> DiedAt;
        struct Folk // one of those who live there, by their place in the ground's list
        {
            uint32_t Id{};
            uint32_t Near{}; // seconds that somebody has been beside them, to take them or to free them
            bool IsTaken{};
        };
        std::map<size_t, Folk> People;
        std::set<std::tuple<std::string, size_t, uint8_t>> Credited; // which player was thanked already for which flag, and by whom
    };
    struct TiedUp // one of the people of a place that has fallen, until a cart has them
    {
        uint32_t Id{};
        uint8_t Side{};
        double Since{};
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
    // Gates and rams, in BattleGates.cpp
    void WatchGates() noexcept;
    void TellGates() noexcept;
    void LoadGates() noexcept;
    void SaveGates() noexcept;
    void OnGate(const PacketEvent<RequestGate>& acMessage) noexcept;
    // Which soldiers a player finds on their world map, see BattleSight.inl
    void OnSight(const PacketEvent<RequestSight>& acMessage) noexcept;
    void LookAround(const Watcher& acPlayer, NotifySight& aTo) const noexcept;
    void LookOut() noexcept;
    [[nodiscard]] size_t TerritoryAt(double aX, double aY) const noexcept;
    [[nodiscard]] std::string SightFor(const std::string& acAccount, size_t aRoom) const noexcept;
    // Whether they may know what that army does: their own, a friend's, one that goes for them, or one that somebody of them sees
    [[nodiscard]] bool MayKnow(int aSide, const War::Army& acArmy) const noexcept;
    void HideWorth(NotifyBattle& aNotify, int aSide) const noexcept;
    Sight m_seeing;
    std::array<std::vector<std::pair<float, float>>, BattleLeader::kCount> m_leaderTrails{};
    std::map<uint32_t, double> m_sightAt; // by player: when they asked last
    std::map<uint32_t, uint8_t> m_sightPlace; // and about which place
    // What each side knows of the places of the others, see BattleIntel.inl
    enum class Who : uint8_t
    {
        kSoldiers,
        kCourier,
        kPlayer,
        kSpy,
        kThief,
        kReport, // what War has from scouts and spies, the War Table shows it too
        kOutpost,
    };
    struct Intel
    {
        uint8_t Holder{0xFF};                // whose place it was then
        double PassedAt{-1.}, SpiedAt{-1.};  // hours of the war, -1: never
        uint8_t PassedBy{}, SpiedBy{};       // Who
        uint32_t About{};                    // men, as whoever came by would say
        uint32_t Men{}, Around{}, Barracks{}, Slaves{}, Jailed{}; // the rest is what only spies and thieves find out
        War::Heads Kinds{};
        bool HasLeader{};
        std::string Held; // leaders and players in its jail
    };
    void KeepIntel() noexcept;
    [[nodiscard]] Intel WhatStandsAt(size_t aPlace) const noexcept;
    [[nodiscard]] bool IsFriendly(uint8_t aSide, uint8_t aOther) const noexcept;
    void TellIntel(const Watcher& acPlayer, uint8_t aPlace, NotifySight& aTo) const noexcept;
    std::map<std::pair<uint8_t, size_t>, Intel> m_intel; // side, place
    std::string m_intelText;
    bool m_hasReadIntel{};
    double m_nextIntel{}, m_keepIntelAt{};
    struct GatesTold
    {
        NotifyGates Last{};
        double At{-1e9};
    };
    std::map<uint32_t, GatesTold> m_gatesTold; // by player
    std::map<uint8_t, double> m_chimes;        // place, until when its bell sounds without any alarm
    struct Flying // a stone in the air
    {
        double Lands{};
        size_t Place{};
        uint8_t Side{};
        size_t House{SIZE_MAX}; // of Building::All()
        bool IsAtBarracks{};
        size_t Wall{SIZE_MAX}; // of CityGate::All()
    };
    std::vector<Flying> m_flying;
    std::map<uint32_t, CityGate::Point> m_stoneAims; // where each trebuchet's last one went, by army
    entt::scoped_connection m_gateConnection;
    entt::scoped_connection m_sightConnection;
    void LookAround() noexcept;
    void PassTime() noexcept;
    // Soldiers whose game says nothing about them any more
    void WatchSoldiers() noexcept;
    // False while it hangs, loads or stands in a menu: then nothing it runs has gone anywhere
    [[nodiscard]] bool Answers(uint32_t aPlayerId) const noexcept;
    void WatchArmies() noexcept;
    void ChooseEscorts() noexcept;
    void ChooseMore(Watcher& aPlayer, bool aIsBusy) noexcept;
    void WalkArmy(War::Army& aArmy) noexcept;
    void WalkPatrol(Patrols::Patrol& aPatrol) noexcept;
    // Who of the players that command plays right now and where, and whoever falls in with one of them
    void WatchCommanders() noexcept;
    void CallTheirMen() noexcept;
    // What a courier brings a player who commands, and what commanders say to each other before they march
    void TellCommanders() noexcept;
    // Commanders who ask players for help (WarAsks.h): their couriers, what players are told and what they answer
    void CallAsks() noexcept;
    void AnswerCall(Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept;
    static void TellAsk(Player* apPlayer, const std::string& acBy, const std::string& acText) noexcept;
    std::map<uint32_t, uint32_t> m_askRiders; // the ask and the number of its courier
    uint32_t m_askNumber{};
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
    [[nodiscard]] std::optional<std::pair<uint8_t, int>> NextLeader(Clash& aClash, Battle::Side aSide) const noexcept; // and whose
    // Of those who are there for that side: what its leader ordered and paid for
    [[nodiscard]] uint8_t KindOf(uint32_t aRoll, uint8_t aSide, uint8_t aCity, bool aAttacks) const noexcept;
    void Conjure(Clash& aClash) noexcept;
    // Men come out of the rooms of a barracks that is being taken
    void Burst() noexcept;
    // What others know of the houses
    void WatchHouses() noexcept;
    void ThrowStones() noexcept; // the trebuchets'
    void WatchOwners() noexcept;
    void KeepGarrison(uint8_t aCity) noexcept;
    // Soldiers of whoever has it stand there while there's no battle: a place that was taken, one that hired more, and those that have nobody of their own
    [[nodiscard]] bool HasWatch(uint8_t aPlace) const noexcept;
    [[nodiscard]] uint32_t WatchOf(uint8_t aPlace) const noexcept; // how many of them, while it belongs to whom it always belonged to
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
    // Missing people, their public notices and buying them back (BattleMissing.cpp)
    void KeepMissing() noexcept;
    void KeepRecruits() noexcept; // slaves who are on their way to a barracks
    void KeepEscorts() noexcept;  // two guards for whoever works or sits in jail
    std::map<uint32_t, double> m_escortsAsked; // the tag's number, and when a game was asked for him
    struct Recruit
    {
        double Since{}, Said{};
    };
    std::map<std::string, Recruit> m_recruits;
    void LoadMissing() noexcept;
    void SaveMissing() noexcept;
    void HearTold(const std::string& acKey, const std::string& acLogin) noexcept;
    void BroughtHome(const Captives::Captive& acOne, const std::string& acPlayer) noexcept;
    std::map<std::string, uint32_t> m_notices;               // who is missed (a captive's key, or soldiers by side and holder), the number
    std::set<std::pair<std::string, std::string>> m_foundOut; // login and who: that player knows who has them
    double m_missingAt{};
    bool m_hasMissing{};
    bool Surrenders(const Someone& acWho, uint8_t aCity, const std::string& acPlayer) noexcept;
    void WatchWhoYields(Clash& aClash, const Battle::View& acView) noexcept;
    void SeizePeople(Clash& aClash, const Battle::View& acView) noexcept;
    void JudgePeople(Clash& aClash, bool aHasFallen) noexcept;
    void LoadPeople() noexcept;
    void WatchHeads() noexcept; // leaders and players who command, BattleHeads.inl
    // Those subdued, until a soldier walks them off. And the prison carriages: enemies break them, friends cut people loose (BattleCarriages.inl)
    struct Subdued
    {
        uint8_t Side{};
        uint32_t Number{}; // as a captive's body, 0: nobody's soldier
        double Since{};
        bool Called{};     // a carriage comes for them
    };
    struct Escaped
    {
        uint8_t Side{}; // of the carriage
        double Since{};
    };
    std::map<uint32_t, Subdued> m_subdued;                // by body
    std::map<uint32_t, std::set<uint32_t>> m_aboard;      // by carriage
    std::map<uint32_t, Escaped> m_escaped;                // by body
    std::set<uint32_t> m_riding;                          // subdued ones who sit in a carriage, jailed where it ends
    void WatchSubdued() noexcept;
    void WatchCarriages() noexcept;
    [[nodiscard]] std::optional<uint8_t> SideOfPrisoner(uint32_t aWho) const noexcept;
    // Spies and thieves in front of a player (BattleShadows.inl)
    struct Shadow
    {
        double Asked{-1e9}, Watched{}, Chased{-1e9}, Fled{-1e9}; // Fled: since he has seen the thief, or below 0
        uint32_t By{}, ByThief{}, Prey{}, Tries{}; // By: a soldier has seen through him
        uint8_t BySide{0xFF};
        bool Stands{}, IsGivenUp{};
    };
    std::map<uint32_t, Shadow> m_shadows; // by their tag
    std::map<uint32_t, std::pair<uint8_t, double>> m_runningRiders; // couriers a thief is after: whose, and since when they know
    std::set<uint32_t> m_shadowsTold;
    void KeepShadows() noexcept;
    // How fast spies, thieves and couriers with a body really are, into the log every five seconds (the running test reads it)
    std::map<uint32_t, std::pair<Battle::Spot, double>> m_gaits; // by body: where it was, and when
    double m_nextGaits{};
    void LogGaits() noexcept;
    // How an army stands that waits (BattleRows.inl)
    struct Rows
    {
        uint8_t Form{};
        Battle::Spot At;
        float Turn{};
        std::vector<std::pair<float, float>> Places; // ahead and to the right of there, whoever is most exposed first
        std::map<uint32_t, size_t> Of;               // everybody's place, by his body on the server
    };
    std::map<uint32_t, Rows> m_rows;
    void KeepRows() noexcept;
    void TellRows(NotifyBattle::Army& aArmy, uint32_t aId) const noexcept;
    // Outposts (BattleOutposts.inl)
    struct OutpostCrew
    {
        uint32_t Watch{}; // who is up there, or on his way
        double Since{};
        std::vector<uint32_t> Hands;
        bool IsRazed{}; // they tear it down
    };
    struct ToldOutposts
    {
        TiltedPhoques::Vector<NotifyOutposts::Post> Posts;
        TiltedPhoques::Vector<NotifyOutposts::Job> Jobs;
        double At{};
    };
    std::map<uint32_t, OutpostCrew> m_crews;
    std::map<uint32_t, ToldOutposts> m_outpostsTold;
    std::map<std::string, std::pair<uint32_t, double>> m_razers; // players who strike an outpost, by account: which one, and how long their men help
    double m_outpostsAt{};
    void OnTowerHit(const Watcher& acPlayer, uint32_t aId, Gates::Hit aWith, double aDamage, float aReach) noexcept;
    std::vector<std::pair<uint32_t, NotifyOutposts::Shout>> m_shouts;
    [[nodiscard]] std::vector<const Someone*> MenOfOutpost(const War::Outpost& acPost, bool aIsWatch) const noexcept;
    void WatchOutposts() noexcept;
    void TellOutposts(const Watcher& acPlayer) noexcept;
    void TellBreaches() noexcept;
    void TellYells() noexcept;
    [[nodiscard]] bool IsVillager(const Someone& acWho, uint8_t aSide) const noexcept;
    void OnBuildOutpost(const Watcher& acPlayer) noexcept;
    // Soldiers who repair (BattleRepairs.inl)
    struct Repair
    {
        size_t Place{}, What{}, Spot{}; // What: a gate in CityGate::All() or a building in Building::All()
        bool IsGate{};
        Battle::Spot At;
        uint16_t Turn{};
        uint8_t Does{};
    };
    std::map<uint32_t, Repair> m_repairs;    // by whoever is at it
    std::map<std::string, double> m_menders; // players whose men do it, and until when
    double m_nextRepairs{};
    void WatchRepairs() noexcept;
    void OnRepair(const Watcher& acPlayer) noexcept;
    // Soldiers who smash (BattleSmash.inl)
    struct Smasher
    {
        size_t Building{};
        Battle::Spot At;
        uint16_t Turn{};
        bool IsThrough{}; // on his way through a gap, not hitting anything
    };
    struct Breach // a fallen stretch of the wall around a place
    {
        size_t Building{};
        Battle::Spot In; // where one comes out behind it
        uint16_t Turn{};
    };
    [[nodiscard]] std::vector<Breach> BreachesOf(size_t aPlace) const noexcept;
    std::map<uint32_t, Smasher> m_smashers; // by whoever is at it
    double m_nextSmash{}, m_smashAt{};
    void WatchSmash() noexcept;
    void TellHeads(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept;
    [[nodiscard]] std::optional<uint8_t> HeadOf(uint32_t aId) const noexcept;
    [[nodiscard]] std::optional<uint8_t> WhoHasHead(const Someone& acHead, uint8_t aSide, uint32_t& aBy) const noexcept;
    [[nodiscard]] bool HeadDelivered(uint32_t aId) noexcept;
  public:
    // A soldier whose player goes into a house doesn't vanish: he stays on the server until somebody comes out again
    [[nodiscard]] bool StaysHere(entt::entity aEntity) noexcept;
    // Whose law somebody stands for: a soldier's own side, everybody else's is that of whoever holds the city. For arrests (IsAskedAgain)
    [[nodiscard]] std::optional<uint8_t> ActsFor(entt::entity aWho) const noexcept;
    // Whether men of a side mind that this player wears an enemy's clothes, and from then on they're after them
    [[nodiscard]] bool MindsColors(Player* apPlayer, uint8_t aSide, uint8_t aWhose) const noexcept;
    void SawColors(Player* apPlayer, uint8_t aSide, uint8_t aWhose) noexcept;
    // Bound people whom a carriage or somebody's word brought to a place: a leader goes to jail, anybody with a name is a captive
    void Delivered(const std::vector<entt::entity>& acPeople, uint8_t aSide, size_t aPlace) noexcept;
    void HeadDown(uint32_t aId) noexcept; // a soldier's blow would have killed them
    // A leader who is down to their last strength gives up (1/1/2027), and whoever of their enemies binds them has them
    void HeadYields(uint32_t aId) noexcept;
    bool TakeSurrender(uint32_t aId, Player& aPlayer) noexcept; // true: that was one who gave up, and it's dealt with
    // War::Officer::Id of the commander who has that body. 0: he's nobody like that
    [[nodiscard]] uint32_t CommanderOf(entt::entity aBody) const noexcept;
    // Where this one's memory is filed, for a soldier or a commander of the war. Empty for everybody else
    [[nodiscard]] std::string TalkKeyOf(entt::entity aBody) const noexcept;
    void WasSpokenTo(entt::entity aBody) noexcept;
    // Enemy commanders a player gets to know, see BattleRivals.inl. Whether that one listens to an enemy now, what was between the two for
    // his answer ("rival:...,"), and what a player said to him or he did with them
    [[nodiscard]] bool HearsRival(entt::entity aBody) const noexcept;
    [[nodiscard]] std::string RivalTraitOf(entt::entity aBody, const Player* apPlayer) const noexcept;
    void RivalDoes(entt::entity aBody, const Player* apPlayer, const std::string& acWhat) noexcept;
    // The War::Officer number of the commander whose platoon this player joined, 0 for nobody (the compass marker asks)
    [[nodiscard]] uint32_t PlatoonChiefOf(const std::string& acAccount) const noexcept;

  private:
    // Thieves have bodies where somebody can see them, see BattleCaptives.cpp
    struct ThiefRun
    {
        std::map<uint32_t, uint32_t> Bodies; // thief, body
        std::map<uint32_t, double> Asked;    // thief, when a game was asked for him
        std::map<uint32_t, int> Near;        // thief, seconds he has stood at whom he came for
        std::map<uint32_t, std::pair<uint32_t, int>> Hunts; // thief, the guard they go for and for how many seconds
        std::set<uint32_t> Passed;           // guards they couldn't get at unseen
        Battle::Spot From;                   // where they came out, and go back to
        double Began{}, Watched{}, Done{};
        std::string Escort;                  // the player they got out, while they see them out of the town
        double EscortSince{};
        uint8_t EscortFrom{0xFF};            // who held that player
    };
    std::map<uint32_t, ThiefRun> m_thiefRuns; // by squad
    struct Duel // a commander and a player who fight each other now, BattleRivals.inl
    {
        uint32_t Body{};
        double Last{};           // when they were at each other
        float Part{1.f}, Low{1.f}; // of his health, now and at the least
        bool IsOpened{}, HasHalf{}; // what he has said
        Battle::Spot At;
    };
    Rivals m_rivals;
    std::map<Rivals::Key, Duel> m_duels;
    std::map<Rivals::Key, double> m_rivalMet, m_rivalDrank, m_rivalPeace;
    std::map<uint32_t, double> m_rivalSaid;
    [[nodiscard]] uint32_t RivalFor(const std::string& acAccount, const Someone& acWho) const noexcept;
    bool RivalMeets(uint32_t aOfficer, const std::string& acAccount) noexcept;
    void RivalSays(uint32_t aBody, uint32_t aOfficer, const Watcher& acPlayer, const char* acpKind, Rivals::Case aCase) noexcept;
    void RivalFights(const Player* apAsks, const std::string& acLine) noexcept;
    void EndDuel(uint32_t aOfficer, const std::string& acAccount, Rivals::Last aHow) noexcept;
    void WatchRivals() noexcept;
    void RivalFell(const Someone& acWho, uint32_t aKiller) noexcept;
    void KeepThieves() noexcept;
    [[nodiscard]] uint32_t CommanderOf(const Someone& acWho) const noexcept;
    void Judge(uint8_t aCity, bool aHasFallen) noexcept;
    void ReportCaptives(Facts& aFacts) noexcept;
    void HearOfCaptives(const std::vector<std::string>& acLine) noexcept;
    void KeepFates() noexcept;
    void SetTableBlocks() noexcept;
    void HearSentence(const std::vector<std::string>& acLine) noexcept;
    [[nodiscard]] std::vector<WarTable::Carriage> SeeCarriages() noexcept;
    [[nodiscard]] std::vector<WarTable::Wagon> SeeWagons() noexcept; // the prison carriages that can be picked
    // Where they should be at this time of the day
    // Four faces for soldiers and four for the elite, everybody keeps theirs
    [[nodiscard]] static uint8_t LooksOf(const Captives::Captive& acCaptive) noexcept;
    [[nodiscard]] const CaptiveGround::Spot* SpotOf(const Captives::Captive& acCaptive) noexcept;
    [[nodiscard]] const Someone* BodyOf(const Captives::Captive& acCaptive) const noexcept;
    // By the key that the helper has for somebody
    [[nodiscard]] std::string CaptiveOf(const std::string& acKey) const noexcept;
    [[nodiscard]] bool IsWatched(const Someone& acWho, float aFrom) const noexcept;
    [[nodiscard]] bool IsOut(size_t aCity, const Someone& acWho) const noexcept;

    // Who really lives in every place, and who is left where players fight: the same numbers for every screen
    void CountLiving() noexcept;
    [[nodiscard]] TiltedPhoques::Vector<NotifyBattle::Carrier> CarriersFor(const Watcher& acPlayer) const noexcept;
    // The couriers of the leaders are on the road too
    void WatchCouriers() noexcept;
    // How it is with one of the War Table's
    [[nodiscard]] WarTable::Riders::Where RiderAt(uint32_t aNumber) const noexcept;
    // Whoever is left over from something, as soon as nobody looks
    void Sweep() noexcept;
    struct Sleeper // a soldier whose player has gone into a house, no game runs him (BattleSleepers.inl)
    {
        double Since{}, SeenAt{}; // SeenAt: since when somebody is out there who could run him
        double NearAt{};          // when a player was last around there, in a house or outside
        double There{};           // when he's at the next flag
        double WokeAt{};
        uint8_t Tries{};
        bool IsDead{}, IsAwake{};
    };
    std::map<uint32_t, Sleeper> m_sleepers; // by their bodies
    double m_sleepersTold{};
    void WatchSleepers() noexcept;
    [[nodiscard]] bool IsAsleep(uint32_t aId) const noexcept;
    // Nobody is out there to see it: they fight on by numbers. True as long as there's anybody of both sides, or a gate or flag to take
    bool FightOn(const Clash& acClash) noexcept;
    void MoveTo(uint32_t aId, const Battle::Spot& acAt) noexcept;
    struct InRing // a player who stands at a flag of somebody else's place (BattleByHand.inl)
    {
        size_t Place{};
        double Since{}, Stood{}; // Stood: since when there are enough of them
    };
    std::map<uint32_t, InRing> m_inRing;                            // by player
    std::map<std::pair<uint32_t, size_t>, double> m_ringTold;       // by player and place: not again before then
    uint32_t m_toldTurned{};                                        // the last of War::GetTurned the players know of
    void WatchRings() noexcept;
    struct Service // a player who marches with the commander of another side (BattleServe.inl)
    {
        uint8_t Side{};
        uint32_t Army{};
        double Seen{}; // when he was last with them
    };
    std::map<std::string, Service> m_serves; // by account
    std::map<std::string, std::pair<uint32_t, double>> m_walksWith; // the army a player is beside, and since when
    void WatchServices() noexcept;
    [[nodiscard]] int ServedSide(const std::string& acAccount) const noexcept; // -1: nobody but his own side
    [[nodiscard]] std::optional<uint8_t> ServesUnder(const std::string& acAccount) const noexcept; // the same, for whoever asks from elsewhere
    [[nodiscard]] int SideHere(const Watcher& acPlayer, size_t aPlace) const noexcept;
    void WatchTurns() noexcept;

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
    // 29/12: where the leaders are, and who sees them
    void SeeLeaders() noexcept;
    [[nodiscard]] TiltedPhoques::Vector<NotifyBattle::Leader> LeadersFor(const Watcher& acPlayer) const noexcept;
    [[nodiscard]] std::string EyesOf(const Watcher& acPlayer) const noexcept;
    TiltedPhoques::Vector<NotifyBattle::Wish> m_wishes; // of the leaders, counted together with that
    [[nodiscard]] TiltedPhoques::Vector<NotifyBattle::Fight> FightsFor(const Watcher& acPlayer) const noexcept;
    void CallPowers() noexcept; // who casts one now (WarPowers.h)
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
    void TellWhoNeeds() noexcept; // players whose quest needs somebody who is held
    double m_needsAt{};
    std::map<std::pair<uint32_t, std::string>, std::string> m_toldNeeds; // by connection and key: what was said last
    [[nodiscard]] double Now() const noexcept;
    [[nodiscard]] GameId IdOf(const char* acpPlugin, uint32_t aId) const noexcept;
    [[nodiscard]] bool IsOnMap(const GameId& acWorld) const noexcept;
    [[nodiscard]] GameId IdOf(const BattleGround::Person& acPerson) const noexcept;
    [[nodiscard]] GameId IdOf(const BattleGround::Room& acRoom) const noexcept;

    World& m_world;
    War m_war;
    WarTable m_table;
    [[nodiscard]] std::vector<WarTable::Captain> SeeCaptains() const noexcept;
    [[nodiscard]] std::vector<WarTable::Walker> SeeWalkers() const noexcept;
    Patrols m_patrols;
    // Players of a side who come past the checkpoints of its enemies
    void CheckPlayers() noexcept;
    PlayerChecks m_checks;
    WarPowers::Caller m_casts;
    Musters m_musters;
    std::map<uint8_t, Clash> m_clashes;     // by city, also for a while after it's over
    std::map<uint8_t, Battle> m_garrisons;  // by city, they only know where they stand
    std::vector<uint8_t> m_owners;          // of the cities, a second ago
    std::map<uint32_t, Yielded> m_yielded;  // by the number they have as a captive
    std::map<std::string, TiedUp> m_tiedUp;    // people of the places that have fallen, by their key as captives
    struct HeadTied // a leader with bound hands, until he's where he is brought to (BattleHeads.inl)
    {
        uint32_t Id{};
        uint8_t Side{}, By{};
        uint32_t Near{}; // seconds that his own stand beside him
        double Since{};
        std::string Key; // as a captive
        bool IsLed{};    // a player took their surrender and brings them
    };
    std::map<uint32_t, double> m_surrendered;  // leaders on their knees who wait to be bound, and since when
    // Every soldier's number for his name (SoldierNames): by body, and of each side which are taken and where the count is
    struct Namesake // who a soldier is, whatever body he has. See BattleSouls.inl
    {
        uint32_t No{};   // his name and nature are made of it, and no other ever gets it
        uint8_t Side{};
        uint32_t Base{}; // in the plugin: the face
        Post From;       // where he belongs
        std::string Account; // of the player he is out with
        bool IsKnown{};      // a player has talked with him
    };
    std::map<uint32_t, Namesake> m_numbers; // by body
    std::vector<Namesake> m_away;           // no body just now, the longest gone first
    std::set<uint32_t> m_namesTaken;        // No % SoldierNames::kMost of all of both
    uint32_t m_nextNumber{};
    bool m_hasReadSouls{};
    double m_nextSouls{};
    std::string m_soulsText;
    void LoadSouls() noexcept;
    void KeepSouls() noexcept;
    void ForgetOneAway() noexcept;
    void ForgetNumbers() noexcept; // of those who are gone
    [[nodiscard]] std::optional<uint32_t> NumberOfSoldier(const Someone& acWho) noexcept;
    std::map<uint32_t, HeadTied> m_headsTied;  // by the number of his body as a captive, or its id and the highest bit when it's his own
    std::map<uint32_t, double> m_headsDown;    // whom a soldier's blow would have killed, and when
    std::map<std::string, uint8_t> m_knownCaptives; // and who has them
    std::map<std::string, std::pair<size_t, size_t>> m_slots; // the city and the place in it that each captive has
    std::map<std::string, CaptiveGround::Spot> m_condemned; // who are to die on the block, and where they come out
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
    void SeeThreats() noexcept;
    // What a player's deeds change, see BattleRep.inl
    struct Stood // a player who was in a battle to the end
    {
        std::string Account;
        uint8_t Side{}, Attacks{}, Owns{};
        bool IsAttacker{};
    };
    [[nodiscard]] const Watcher* PlayerWith(uint32_t aBody) const noexcept;
    [[nodiscard]] int StandingWith(uint8_t aSide, const std::string& acAccount) const noexcept;
    void Credit(const std::string& acAccount, uint8_t aSide, int aBy, const std::string& acWhy) noexcept;
    void CreditFlags(Clash& aClash, const std::vector<Flagpole>& acRaised) noexcept;
    [[nodiscard]] std::vector<Stood> WhoStood(const Clash& acClash) const noexcept;
    void CreditPlace(size_t aPlace, const std::vector<Stood>& acStood, bool aHasFallen) noexcept;
    void CreditKill(const Someone& acWho, uint32_t aKiller) noexcept;
    void CreditFree(const Watcher* apPlayer, uint8_t aSide, bool aIsLeader) noexcept;
    [[nodiscard]] size_t CountLent(const std::string& acAccount, int aOwn) const noexcept;
    [[nodiscard]] bool Lends(const std::string& acAccount, uint8_t aSide, uint8_t aOwn, size_t aMore) const noexcept;
    void WatchStandings() noexcept;
    std::map<std::pair<uint32_t, uint8_t>, double> m_threats; // a player's body and an enemy side: until when they see a threat in him
    std::map<uint32_t, Battle::Spot> m_outdoors; // where each player was last under the sky
    std::map<uint32_t, Heard> m_heard;
    std::map<uint32_t, Word> m_words;
    std::vector<Fact> m_facts;
    std::map<std::string, std::map<uint32_t, std::string>> m_answers; // to the numbered lines of the helper
    struct Fetched // men a soldier has gone for
    {
        uint32_t Order{};
        std::string State; // going, coming or failed
        uint32_t Men{};
    };
    std::map<uint32_t, Fetched> m_fetched; // by the helper's number
    bool HearOfLeaders(const std::vector<std::string>& acLine) noexcept; // mind, train and fetch
    void ReportLeaders(Facts& aFacts) noexcept;
    struct Told
    {
        NotifyBattle Last;
        double At{-1000.};
        uint32_t Relations{}, Worth{}; // which version of them
        int WorthFor{-2}; // the side they served then, others know other things
        uint64_t WorthOpen{}; // and the sides a spy laid open to them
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
    double m_worthTold{-1000.};
    Census m_census; // everybody who lives somewhere
    Leaders m_leaders; // who knows where they are
    struct LeaderAt
    {
        float X{}, Y{};
        bool IsDead{};
        uint32_t Body{0xFFFFFFFF}; // of whoever is close to a player
    };
    std::array<LeaderAt, BattleLeader::kCount> m_leadersAt{};
    double m_leadersSeen{-1000.};
    std::array<std::optional<bool>, BattleLeader::kCount> m_leadersDead{}; // the body in the game's own files, nothing when nobody has looked since the start
    std::array<War::Seat::State, BattleLeader::kCount> m_leadersWere{};
    uint16_t m_leadersAway{}; // a bit for each who is not in his hall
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
    entt::scoped_connection m_powerConnection;
};
