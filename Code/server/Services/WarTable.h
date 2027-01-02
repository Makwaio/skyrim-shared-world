#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

#include <Services/War.h>
#include <Services/WarSeats.h>
#include <Services/Sight.h>

struct Player;

/**
 * @brief The players' door to the War Table: who is sworn to which side, what they may order, and what their screen is told.
 *
 * War does the fighting and knows nothing about this. A player asks with a "!war ..." chat command and is answered with the whole
 * state of the war as JSON, in a chat message from "WarTable" that their game hands to the screen. While the screen is open the
 * state is sent again every two seconds. A side's own leader gives the same orders through War itself.
 */
struct WarTable
{
    // One line after "!war ", from a player who is logged in as acAccount
    [[nodiscard]] std::vector<std::string> TakeSaid() noexcept { return std::exchange(m_said, {}); }
    void Hear(War& aWar, Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept;
    bool Enthrone(War& aWar, uint8_t aSide, const std::string& acAccount) noexcept; // from the server's window
    // Once a second
    void Tick(War& aWar, const std::vector<Player*>& acPlayers) noexcept;

    void Load(const std::filesystem::path& acFile) noexcept;

    // Swearing in person (oath59): what the NPC helper is told every time, and a question whether somebody may (aSwears: they've said the
    // words). Number 0: the line with E, it's answered at once
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> OathFacts(War& aWar) noexcept;
    void Oath(War& aWar, uint32_t aNumber, size_t aSide, const std::string& acBody, const std::string& acAccount, bool aSwears) noexcept;

    // Couriers on the roads of the world. Without them everything is there at once
    struct Riders
    {
        struct Where
        {
            int Is{2}; // 0 he rides, 1 he's there, 2 he's dead
            double X{}, Y{}, Seconds{};
            size_t Place{SIZE_MAX}; // that he's closest to
            uint8_t Killer{255};    // a side
        };
        std::function<double(uint8_t, size_t, size_t, uint32_t, bool)> Send;         // side, from, to, number, by another road. Seconds, negative: there is none
        std::function<double(uint8_t, size_t, uint32_t, uint32_t)> SendToArmy;       // side, from, army, number
        std::function<Where(uint32_t)> Look;
        std::function<double(uint8_t, size_t, size_t)> Time;                         // without sending anybody
        std::function<void(uint32_t)> Forget;
    };
    void SetRiders(Riders aRiders) noexcept { m_riders = std::move(aRiders); }

    // For whoever speaks for the leaders: the letters that wait for an answer, and the answer. As long as nobody asks, rules answer
    [[nodiscard]] std::vector<std::string> OpenLetters(War& aWar) noexcept;
    void HearReply(War& aWar, const std::vector<std::string>& acFields) noexcept;

    // A commander in the field and the men he has with him now. BattleService looks once a second and hands them over
    struct Captain
    {
        enum State : uint8_t
        {
            kMarches,
            kFights,
            kPatrols,
            kLeads, // a player who signed up, wherever they are
        };
        uint8_t Side{};
        std::string Account; // of a player. Empty: one of their own
        double X{}, Y{};
        uint32_t Men{};      // he counts among them, a player doesn't
        State Is{};
        uint32_t Army{};     // 0: none of War's
        size_t To{SIZE_MAX}; // where they go or fight
    };
    void SetCaptains(std::vector<Captain> aCaptains) noexcept { m_captains = std::move(aCaptains); }
    [[nodiscard]] std::vector<Captain> CaptainsOf(uint8_t aSide) const noexcept;
    // Patrols, couriers and wagons on the roads, who are none of War's armies
    struct Walker
    {
        enum What : uint8_t
        {
            kPatrol,
            kCourier,
            kWagon,
        };
        uint8_t Side{};
        What Is{};
        double X{}, Y{};
        uint32_t Men{};
        size_t From{SIZE_MAX}, To{SIZE_MAX};
    };
    void SetWalkers(std::vector<Walker> aWalkers) noexcept { m_walkers = std::move(aWalkers); }
    // Carriages with captives on the roads, whoever bought or sends them
    struct Carriage
    {
        uint32_t Id{};
        uint8_t Side{}, Of{}; // whose guards, and whose people sit in it
        size_t From{}, To{};
        uint32_t Men{};
        double Seconds{};
    };
    void SetCarriages(std::vector<Carriage> aCarriages) noexcept { m_carriages = std::move(aCarriages); }
    // The prison carriages of a side, to be picked on the map and sent: those that wait in a city ("c3") and those on the road
    struct Wagon
    {
        std::string Ref;
        uint8_t Side{};
        double X{}, Y{};
        size_t Place{BattleRoad::kPlaces}; // where it waits, kPlaces: on the road
        uint32_t Men{};
        bool IsBroken{};
    };
    void SetWagons(std::vector<Wagon> aWagons) noexcept { m_wagons = std::move(aWagons); }
    // The blocks of the cities, only where the server has them
    struct Blocks
    {
        struct Row
        {
            uint32_t Id{};
            uint8_t Side{};
            size_t City{};
            uint8_t Of{};
            uint32_t Count{};
            int Hour{};
            uint32_t Left{}, Crowd{};
            uint8_t Is{}; // 0 it's set, 1 they're being brought, 2 it's going on
        };
        std::function<std::string(uint8_t, size_t, uint8_t, uint32_t, int, const std::string&)> Plan; // side, city, whose, how many, hour, account. Why not
        std::function<bool(uint32_t, uint8_t, const std::string&)> Spare;
        std::function<std::vector<Row>()> List;
    };
    void SetBlocks(Blocks aBlocks) noexcept { m_blocks = std::move(aBlocks); }
    // Whether the numbers of other sides are only known through spies, birds and what one's own men see
    void SetHidden(bool aIsHidden) noexcept { m_isHidden = aIsHidden; }
    // What each side sees right now, the same as on the territory map, and all of it for one account as JSON
    void SetSight(Sight aSight) noexcept { m_sight = std::move(aSight); }
    void SetSightText(std::function<std::string(const std::string&, size_t)> aText) noexcept { m_sightText = std::move(aText); }

    // Where somebody who plays was seen last under the sky: whoever goes into a palace is still in that city
    void SetPlace(const std::string& acAccount, double aX, double aY) noexcept { m_seen[acAccount] = {aX, aY}; }

    // Leaders of allied sides who were called to the table in a player's city. For whoever gives them a body
    struct Guest
    {
        uint8_t Side{}, For{};
        size_t Place{};
        double Seconds{}; // until he's there, 0: he is
        double Stays{};   // that long, once he's there
        std::string Account; // who called him
    };
    [[nodiscard]] const std::vector<Guest>& GuestsOf() const noexcept { return m_guests; }

    // How many are in a player's platoon, as their game says
    [[nodiscard]] uint32_t PlatoonOf(const std::string& acAccount) const noexcept;

    // The side somebody is sworn to, or -1
    [[nodiscard]] int SideOf(const std::string& acAccount) const noexcept;

    // coup. Leader, second or commander at their side's table
    [[nodiscard]] WarSeats::Role RoleOf(const std::string& acAccount) const noexcept;
    // For whoever does the talking with a commander of the war council. The answer is the "swayed" line, fields split by tabs
    std::string Sway(War& aWar, uint32_t aNumber, const std::string& acKey, uint32_t aGold, const std::string& acPleas, int aBond, const std::string& acAccount) noexcept;
    std::string KeepTalk(War& aWar, uint32_t aNumber, const std::string& acKey, int aBond, const std::string& acAccount) noexcept;
    [[nodiscard]] std::vector<std::string> CouncilFacts(War& aWar) const noexcept;
    // Whether a player has that much gold, and with aTake pays it. Without one nobody can offer gold
    void SetPurse(std::function<bool(const std::string&, uint32_t, bool)> aPurse) noexcept { m_purse = std::move(aPurse); }
    // Of a player's own platoon, per kind: how many they have and how many are on the way
    using PlatoonCounts = std::pair<std::array<uint16_t, 9>, std::array<uint16_t, 9>>;
    void SetPlatoonCounts(std::function<PlatoonCounts(const std::string&)> aCounts) noexcept { m_counts = std::move(aCounts); }
    void SetRally(std::function<void(const std::string&, double, double)> aRally) noexcept { m_rally = std::move(aRally); }

  private:
    struct Viewer
    {
        std::string Account;
        uint32_t Wait{};
    };
    struct News
    {
        uint8_t Side{}; // who gets to read it
        std::string Tag, Text;
    };

    struct Letter // to another leader. Every one has a courier of its own
    {
        enum State : uint8_t
        {
            kRides,
            kReads, // it's there, the answer is thought about
            kAnswered,
            kKilled,
        };
        uint32_t Id{};
        std::string Account;
        uint8_t Side{}, To{};
        std::string Ask, Arg, Text; // what, with which place, kind or gold, and their own words
        State Is{};
        bool IsUrgent{}, IsOver{};
        std::vector<uint32_t> Riders;
        size_t From{}, At{};
        double Waits{};
        std::string Answer, Why;            // yes, no, if, or nothing: it was read
        std::string Thing, ThingArg, If, IfArg; // what the leader does, and what he wants for it
        uint32_t ThingNumber{}, IfNumber{};
    };
    struct Reply
    {
        std::string Answer, Thing, Arg;
        uint32_t Number{};
        std::string If, IfArg;
        uint32_t IfNumber{};
        std::string Words;
        bool IsSpoken{}; // by somebody who speaks for the leader, not by the rules here
    };
    struct Debt // lent gold
    {
        uint8_t Who{}, To{};
        double Gold{}, Since{};
    };
    struct Sent // the newest a player sent to an army, for "send again"
    {
        uint32_t Order{};
        std::optional<uint8_t> Target;
        War::BattlePlan Plan;
        bool IsHome{};
    };

    struct Held // told to a place where the player isn't: it counts when the courier is there
    {
        uint8_t Side{};
        size_t Place{};
        std::string Account, Stance;
        uint32_t Rider{};
        bool IsOwn{}; // one of the riders from here, not one of War's
    };

    // The battle plan of a player: everything they changed on their screen, told in one go
    void Board(War& aWar, Player* apPlayer, const std::string& acAccount) noexcept;
    void WatchHeld(War& aWar) noexcept;
    void WatchGuests(War& aWar) noexcept;
    // Of a player, kPlaces when he's on the road
    [[nodiscard]] size_t PlaceWhere(const std::string& acAccount) const noexcept;
    [[nodiscard]] std::set<uint8_t> AtTable(War& aWar, const std::string& acAccount) const noexcept;
    void Gates(War& aWar, const std::string& acAccount, size_t aPlace, const std::string& acWhat) noexcept;
    void Route(War& aWar, const std::string& acAccount, const std::string& acLine) noexcept;
    // What a side sees of a place: everything of its own and its friends', and where a spy of theirs watches
    [[nodiscard]] bool Sees(War& aWar, uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] bool Sees(War& aWar, uint8_t aSide, const War::Army& acArmy) const noexcept;
    [[nodiscard]] std::string SpiesOf(War& aWar, uint8_t aSide) const noexcept;
    void Spies(War& aWar, const std::string& acAccount, const std::string& acWhat, const std::string& acFirst, const std::string& acTo, uint32_t aCount) noexcept;
    [[nodiscard]] std::string TableOf(War& aWar, const std::string& acAccount) const noexcept;

    void Write(War& aWar, const std::string& acAccount, const std::string& acTo, const std::string& acAsk, const std::string& acArg, bool aIsUrgent, const std::string& acText) noexcept;
    void Ride(War& aWar, Letter& aLetter) noexcept;
    bool Do(War& aWar, const std::string& acAccount, uint8_t aBy, uint8_t aFor, const std::string& acThing, const std::string& acArg, uint32_t aNumber, bool aIsAgreed, std::string& aDone) noexcept;
    void Answer(War& aWar, Letter& aLetter, const Reply& acReply) noexcept;
    void Decide(War& aWar, Letter& aLetter) noexcept;
    void Settle(War& aWar, const std::string& acAccount, uint32_t aId, const std::string& acWhat) noexcept; // again, accept or decline
    void WatchLetters(War& aWar, const std::vector<Player*>& acPlayers) noexcept;
    [[nodiscard]] std::string LettersOf(War& aWar, const std::string& acAccount) const noexcept;
    void Plans(War& aWar, const std::string& acAccount, const std::string& acLine) noexcept;
    [[nodiscard]] std::string PlansOf(War& aWar, uint8_t aSide) const noexcept;
    // What the commanders in the field let their leader know by bird, and a commander's own bird
    [[nodiscard]] std::string ReportsOf(War& aWar, uint8_t aSide, const std::string& acAccount, bool aIsCommander) const noexcept;
    void WatchReports(War& aWar) noexcept;
    [[nodiscard]] std::string LeadersOf(War& aWar, uint8_t aSide) const noexcept;
    [[nodiscard]] uint32_t NextRider() noexcept;
    std::string SlaveWords(War& aWar, const std::string& acAccount, const std::string& acHow, const std::string& acName) noexcept;
    static void TellOfMap(Player* apPlayer, const std::string& acText) noexcept;

    void Join(War& aWar, const std::string& acAccount, uint8_t aSide) noexcept;
    bool Order(War& aWar, const std::string& acAccount, const std::string& acKind, size_t aFrom, size_t aTo, uint32_t aCount, const std::string& acLed = {}, const War::BattlePlan* apPlan = nullptr, const std::string& acEngines = {}, uint32_t aRally = 0, const std::vector<uint16_t>& acMen = {}) noexcept;
    void Squads(War& aWar, const std::string& acAccount, const std::vector<std::string>& acWords) noexcept;
    // screen56: gathering outside a place before the assault, and what the screen needs on top
    void Rallying(War& aWar, const std::string& acAccount, const std::vector<std::string>& acWords) noexcept;
    [[nodiscard]] std::string MoreOf(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept;
    void Courier(War& aWar, const std::string& acAccount, const std::string& acWhat, uint8_t aOther) noexcept;
    void Trade(War& aWar, uint8_t aSide, uint8_t aOther) noexcept;
    void Leaders(War& aWar) noexcept;
    void CallAllies(War& aWar, const std::string& acAccount, size_t aPlace, size_t aOnly) noexcept; // aOnly: that side, or anything past the sides for all
    // Why an ally stays at home. Empty: they come
    [[nodiscard]] std::string WhyNot(War& aWar, uint8_t aSide, uint8_t aAlly, size_t aPlace) const noexcept;
    // Of the last ones that were sent from here: "28 men leave Solitude for Morthal, there in 6:10."
    [[nodiscard]] std::string LastSent(War& aWar) const noexcept;
    // From the panel of the world map. Says in words what comes of it
    void Ask(War& aWar, Player* apPlayer, const std::string& acAccount, const std::string& acWhat, const std::string& acWho, const std::string& acPlace) noexcept;
    void Stance(War& aWar, const std::string& acAccount, size_t aPlace, const std::string& acStance) noexcept;
    // Players who signed up as commanders hear in their chat what they are told, with the table shut too
    void Tell(War& aWar, const std::vector<Player*>& acPlayers) noexcept;
    void Say(uint8_t aSide, const std::string& acTag, const std::string& acText) noexcept;
    std::vector<std::string> m_said; // since somebody asked last
    void Send(War& aWar, Player* apPlayer, const std::string& acAccount) const noexcept;
    [[nodiscard]] std::string State(War& aWar, const std::string& acAccount) const noexcept;
    void Save() const noexcept;

    // coup
    struct Sits
    {
        std::string Key; // of the commander
        size_t Place{};
        std::string Name;
    };
    [[nodiscard]] std::vector<Sits> CouncilOf(War& aWar, uint8_t aSide) const noexcept;
    [[nodiscard]] std::vector<std::string> CouncilKeys(War& aWar, uint8_t aSide) const noexcept;
    [[nodiscard]] std::string SeatsOf(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept;
    WarSeats::Talk AskCommander(War& aWar, uint8_t aSide, const Sits& acWho, const std::string& acAccount, uint32_t aGold, const std::string& acPleas, int aBond) noexcept;
    void Coup(War& aWar, const std::string& acAccount, const std::vector<std::string>& acWords) noexcept;
    // Commanders by name and how many of which kinds each takes, once the army thread's commanders are there
    [[nodiscard]] std::string OfficersJson(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept;
    void WatchSeats(War& aWar) noexcept;
    [[nodiscard]] double Dice() noexcept { return std::uniform_real_distribution<double>(0., 1.)(m_dice); }
    WarSeats m_seats;
    std::mt19937 m_dice{std::random_device{}()};
    uint32_t m_day{UINT32_MAX};
    std::map<uint8_t, uint32_t> m_lostOn;  // a side, the day it lost a place
    std::map<size_t, uint8_t> m_holders;   // by place, as last seen
    std::function<bool(const std::string&, uint32_t, bool)> m_purse;
    std::function<PlatoonCounts(const std::string&)> m_counts;
    std::function<void(const std::string&, double, double)> m_rally;
    std::string m_picks; // the commanders an order names: "12,13"
    std::map<std::string, std::pair<size_t, uint32_t>> m_raidLook; // by account: the place and men they ask about
    struct WaysLook
    {
        size_t From{}, To{};
        uint32_t Men{};
        uint32_t Army{}; // or from where that commander is
    };
    mutable std::map<std::string, WaysLook> m_waysLook; // by account: the ways they ask about
    [[nodiscard]] std::string WaysJson(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept;
    // Capturing slaves: what a raid would bring, once the captives thread's War::SlavePreview is there
    [[nodiscard]] std::string RaidJson(War& aWar, uint8_t aSide, const std::string& acAccount) const noexcept;
    std::filesystem::path m_file;
    std::map<std::string, uint8_t> m_members;   // by account
    // oath59: where one goes to swear to a side
    struct Court
    {
        const char* Is{"away"};          // "sits", "away", "standin" or "player"
        size_t Place{};                  // BattleRoad::kPlaces: nobody says where
        std::string Key, Name;            // as the game calls them: the helper knows them by it
    };
    [[nodiscard]] Court CourtOf(War& aWar, uint8_t aSide) const noexcept;
    [[nodiscard]] std::string CourtJson(War& aWar, uint8_t aSide) const noexcept;
    [[nodiscard]] std::string OathBar(War& aWar, const std::string& acAccount, uint8_t aSide) const noexcept; // why not, or nothing
    std::map<std::pair<std::string, uint8_t>, double> m_broke;  // the hour somebody broke their oath to a side
    std::map<uint32_t, std::string> m_oaths;                    // answers to the helper, by the number of its question
    std::deque<std::pair<int, std::string>> m_oathsE;           // answers after E: told so many more times, the line
    std::vector<std::pair<std::string, std::string>> m_kneels;  // who was just taken in, by which side: their game has them kneel
    std::map<size_t, std::string> m_stances;    // by place, "hold" is not kept
    std::map<size_t, std::vector<int>> m_wants; // the mix that was asked for, by place
    std::map<size_t, bool> m_paused;
    std::map<uint32_t, Viewer> m_viewers;       // by player, whose screen is open
    std::deque<News> m_news;
    uint32_t m_envoy{1000000};                  // numbers for what is proposed from here, away from everybody else's
    std::map<uint32_t, std::string> m_asked;     // orders given from here, by their number: whose
    std::set<std::string> m_online;              // accounts of everybody who plays
    std::map<uint32_t, int> m_told;              // orders to players, by their number: what they last heard of it
    Riders m_riders;
    uint32_t m_rider{}, m_letter{};
    std::deque<Letter> m_letters;                // the newest first
    std::vector<Debt> m_debts;
    std::map<uint32_t, Sent> m_sent;             // by army
    std::map<std::string, size_t> m_spotsFor;    // by account: the place somebody looks for a meeting spot outside of
    std::map<std::string, size_t> m_checksFor;   // and the place whose roads they look at for a checkpoint
    std::vector<std::pair<std::string, std::string>> m_heard; // for an account, to be said in its chat
    std::vector<Captain> m_captains;
    std::map<std::string, uint32_t> m_platoons;  // by account
    std::map<uint32_t, int> m_reported;          // birds, by their number: the state somebody last heard of
    std::map<std::string, std::pair<double, double>> m_seen; // by account
    std::vector<Guest> m_guests;
    std::vector<Walker> m_walkers;
    std::vector<Carriage> m_carriages;
    std::vector<Wagon> m_wagons;
    [[nodiscard]] std::string WagonsOf(uint8_t aSide) const noexcept;
    Blocks m_blocks;
    [[nodiscard]] std::string MarketOf(War& aWar, uint8_t aSide) const noexcept;
    void Captive(War& aWar, const std::string& acAccount, const std::string& acLine) noexcept;
    bool m_isHidden{};
    Sight m_sight;
    std::function<std::string(const std::string&, size_t)> m_sightText; // for whom, and how long it may get
    std::map<std::string, std::vector<std::string>> m_boards; // by account, what they are about to send
    std::vector<Held> m_held;
    bool m_isBoard{};                            // one of those is being told
    bool m_isSpokenFor{};                        // somebody speaks for the leaders
    uint32_t m_leaders{};                       // seconds since the leaders last dealt with each other
};
