#pragma once
#define TOGETHER_DIPLOMACY 1

#include "Captives.h"
#include "Flagpole.h"
#include "Gates.h"
#include "March.h"
#include "PlayedSides.h"
#include "Struggle.h"
#include "WarMix.h"
#include "Treasury.h"
#include "WarAsks.h"

#include <Structs/BattleMuster.h>
#include <Structs/BattleSide.h>
#include <Structs/Hideouts.h>

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

/**
 * @brief Who owns which city, who is whose enemy, and which armies are on their way: nothing else, no world, no players' games,
 * no clock of its own.
 *
 * Every side trains one fighter after the other, whether it has cities or not. When there are enough of them they set out for a
 * city of an enemy, all of them, and the side starts again with the next ones. What's taken stays taken until somebody takes it
 * back, and the more cities a side owns the faster its armies grow and the bigger they are: one of them can end up with the whole
 * map. Those who are neutral train nobody until they know that somebody comes for them, and attack nobody unless a player made a deal
 * with them: for themselves, or for whoever pays. Soldiers can also be asked for, to help a city or to attack it.
 *
 * BattleService brings all of it into the world: March has the soldiers on the road, Battle the fight for a city with players
 * around. Where nobody is it's fought in numbers, here.
 *
 * With barracks they don't come from nowhere: from every door of BattleMuster one steps out every few seconds, as long as there's money
 * for him. They wait outside the place they're from, and go when there are enough of them there, from every place by itself.
 */
struct War
{
    enum class Purpose : uint8_t
    {
        kAttack,
        kHelp,
        kHome, // they're done and go back
        kMeet, // for an army that is on the way, and back again
    };
    enum class State : uint8_t // of the city they go to
    {
        kMarch,
        kField, // they fight somebody on the way
        kSiege,
        kHeld, // it's over
        kLost,
    };
    // How two sides stand to each other. It's the same from both ends
    enum class Relation : uint8_t
    {
        kEnemy,   // they attack each other's cities
        kNeutral, // hardly ever, only when there's nobody else
        kAlly,    // never, and they come to help
    };

    // How sides become friends, and what they do for each other then
    struct Friends
    {
        bool IsOn{true};
        double Envoys{72.}, Listens{0.5}; // hours until the next ones are sent, and how often somebody listens to them
        double Envoy{20.}, SameEnemy{20.};
        double Week{168.};                // so long two attacks on the same side belong together. In that time only two deeds bring them closer, the second one half as much
        double HurtsFriend{-15.};         // whoever attacks somebody, with those who are friends of them
        uint32_t Ready{25};               // a side needs so many fighters at home to send any
        uint32_t Helps{15}, Along{25};    // and sends that many to help a friend, or to go along with one
        double AlongWay{2400.};           // seconds on foot, not further
        double StrikesFor{72.}, Strikes{4.}; // hours in which their next army goes for whoever attacked a friend, and how much likelier
        double StrikesEnemy{0.9}, StrikesOther{0.5}, StrikesAlong{0.5};
        double Share{1. / 3.};            // of the loot for whoever went along
    };

    // A ruler who looks before he leaps: scouts tell him how strong somebody is, and he waits for a better chance or sends a few men for
    // gold instead. Without it a side goes as soon as it has enough fighters
    struct Council
    {
        bool IsOn{};
        double Dares{0.18}, Careful{0.4};      // the chance he wants to see, and so much more for one who saves everything for better gear
        double Sore{0.1}, SoreFor{120.};       // more after a lost battle, for so many hours
        double Waits{48.}, More{1.5};          // hours until he goes for the best there is, and how many times as many come together meanwhile
        double Looks{24.}, Old{48.};           // hours between scouts, and until nobody believes a report any more
        uint32_t Scouts{3};                    // each time
        double Blind{0.2};                     // how likely he goes for a place nobody has looked at, compared with others
        uint32_t Raiders{12};
        double RaidEvery{36.}, Loot{0.75};     // hours, and how many days of taxes they find on the farms of a city
        double Stopped{0.25}; uint32_t Dies{9}; // how often the guards are faster, and how many it costs
        double Flees{0.3};                     // of a beaten army gets home
    };

    // Without it a side trains its fighters wherever it is, and all of them go together
    struct Barracks
    {
        bool IsOn{};
        double Every{20.};      // seconds somebody plays, for one from each barracks
        uint32_t City{3}, Town{1}; // how many a walled city has, and Falkreath, Morthal, Dawnstar and Winterhold. A village has one
        uint32_t Home{3};       // and whoever has a whole land behind it, at home
        uint32_t Enough{50};    // that can go from one place, or they stay
        uint32_t Most{250};     // sent from there at once, and nobody else comes out while so many wait
        bool BySize{true};      // a place keeps fewer than that when few people live there (War::MostMenAt)
        double Stays{0.2};      // of them at home
        uint32_t Garrison{15};  // and never fewer than so many: they guard the place
        uint32_t Reserve{10};   // gold for so many soldiers is held back for the walls, spent when the place is short or stormed
        uint32_t TinyMuster{45}; // whoever has no city marches with so many
        double TinyGold{600.};  // and this is what comes from home in a day of the game: a band in two days
        uint32_t TinyReserve{3}; // and they hold back gold for so many only
        uint32_t Raids{1000};   // of one side at the same time. Nobody is held back by a number (30/12 11:32), only by who can go
        double Bread{2.}, BreadEach{1.2}; // gold a minute from home, and more for each soldier in a minute
        double Poor{};          // of the pace is left when the chest is empty
        uint32_t Together{3};   // places of a side that go for the same goal, so that they get there at the same time
        double Meets{0.6}, MeetsHome{0.25}; // how often two armies on the same road fight, and when one of them goes home
        double GoesOut{0.85}, OutAt{0.8};   // how often a city goes to meet an army, if it's at least so strong
        double OutWay{900.};                // seconds before that one is there
        double BandsFrom{1200.}, BandsTo{2700.}, BandWay{3000.}; // seconds between two bands who look for each other, for each pair of enemies, and how far apart they can live
        uint32_t BandFewest{20}, BandMost{45};
        double Stay{600.};          // nobody leaves a place that will be attacked within so many seconds
        double TogetherWay{2700.}, PartnerWay{3600.}; // seconds on foot, not further: the second one of them, and a friend of theirs
        double Back{24.};       // hours until a side without any place has people together again
        double Hides{10.};      // of them in a new camp
        uint32_t Rises{100};    // or on the road to the city they had, when they never had a camp
        double Hearsay{0.2};    // how far off is what people say about a place nobody has scouted
        double Bolder{0.1};     // with a full place, because nobody new comes out there
        double Asks{300.};      // seconds in a battle until whoever is close is asked for help again
        double HelpWay{1920.};  // seconds on foot, not further
        double HelpSends{0.6};  // of those who wait there
        double HelpFewest{20.}, EnoughHelp{1.3}; // a place with fewer sends nobody, and nobody comes when they're so much stronger already
        double FlankAt{1.2};    // so much stronger than those who stayed there they go around somebody to his own places
        uint32_t Watch{6};      // guards of a village
        uint32_t Village{40};   // and so many soldiers of its own barracks wait there at most, they stay
        double SeenAt{300.};    // seconds before somebody is there a village sees them come
        double AlarmWay{1e9};   // seconds on foot from where they come when a barracks of theirs is lost, all who don't fight
        double AlarmStays{1. / 3.}; // of them who stay at home
        double House{1000.};                      // health of the barracks of a place, for rams and trebuchets
        double Rebuild{12.}, RebuildPrice{8.};    // hours of the game until they stand again, and what it costs, in soldiers
        uint32_t Burst{10};                       // so many come out of the rooms when somebody takes a barracks, as long as there's gold
        double BurstEvery{180.};                  // and again after so many seconds
        double GoesOn{0.4};     // of an army that has to be left after a fight on the way, or it turns around
    };

    struct Rules
    {
        double Trains{1.};                  // fighters of a side in an hour of the game
        uint32_t Muster{50};                // then they set out
        uint32_t PerCity{10};               // so many more for each city a side has won
        double Faster{0.25};                // and so much more in an hour
        uint32_t Guards{20};                // who defend a city besides the fighters who are still at home
        double GuardsBack{0.25};            // of them in an hour, those who fell
        uint32_t Warned{10};                // and how many more when it had the time to get ready
        double ReadyAfter{600.};            // seconds that takes
        double Walls{3.5};                  // for how many attackers one of the defenders counts
        double Covets{0.25};                // how likely a neutral city is attacked, compared with an enemy's
        double Camps{0.5};                  // and how likely a camp is, compared with a city
        double Patience{48.};               // hours until they go for a neutral one because no enemy has a city. Below 0 they don't
        double Together{0.5};               // how often an ally goes along against an enemy of its own
        double TogetherOther{0.1};          // and against somebody who has done it nothing
        double Lends{0.3};                  // of a side's fighters go to help when one of its cities is attacked
        Friends Allies;
        Council Rulers;
        Barracks Posts;
        Struggle::Rules Battles;
        bool LeadersPlan{true};             // a leader by himself defends, picks his troops and saves his gold (Strategy.cpp)
        bool LeadersTravel{true};           // he goes along with an army now and then, and moves to another city of his
        bool OrdersRide{true};              // what is told from where the ruler sits gets to the men by courier, and they go when he's there
        bool Birds{true};                   // a commander in the field sends his leader a bird when he needs more men or wants to fall back
        bool Councils{true};                // before an attack the men of a leader who plans meet at one place, and their commanders agree who goes in where
        bool WakesUp{true};                 // a neutral side trains fighters after it was attacked
        double RulerAfter{24.};             // hours until the winner has put somebody in the Jarl's place
        // Whoever takes a city may get hold of who ruled it. His side names a new leader who tries to get him back
        double ArrestsRulers{2. / 3.};                             // how often
        std::function<std::string(uint8_t, uint8_t)> RulerKey;     // who that is in the world. Without it nobody is arrested
        std::function<std::string(uint8_t)> LeaderKey;          // the same for the leader of a side
        double PlayerRansom{1000.}; // gold a leader pays for a player of theirs who sits in an enemy's jail or mine
        double TriesEvery{12.}, Ransom{150.}, BreakOut{0.1};        // hours between two tries, gold, and how often men get him out at night
        double MurderCosts{100.};                                  // gold of a side, for each of their people that a player murders
        double FlagGold{20.};                                      // for a flag that is raised, twice that for each friend who helps
        double Truce{720.};                 // hours that one lasts
        bool Diplomacy{true};               // tribute, taxes to others, and enemies who stand together against somebody far stronger (Diplomacy.cpp)
        double Quiet{48.}, WarLasts{30.}, WorldShare{2. / 3.};   // hours between two wars that leaders begin, and how long one goes on at most (Campaigns.cpp)
        uint32_t Riders{};                  // of the raiders who have horses
        std::vector<bool> IsOpen;           // which cities are attacked, none that is missing here
        March::Rules Road;
        bool HasWagons{};                   // taxes go to the ruler's city on the road, every morning. Off: they are there at once
        Treasury::Rules Money;              // when it's on, a side trains what it can pay
        Captives::Rules Prison;
    };

    // How an attack is to be done. Whoever sends it says so, and a courier brings a new one to men who are out already (29/12 23:47)
    // What soldiers care for in a fight, their commander sees to it. kOwn: the way their side does it when nobody says anything
    struct Mind
    {
        enum class First : uint8_t
        {
            kOwn,
            kPoints, // the points of the place, whoever is in the way is only in the way
            kKill,   // whoever fights them
            kTake,   // as many alive as they can. They hold back for it
        };
        enum class Yield : uint8_t
        {
            kOwn,
            kSpare, // whoever gives up lives
            kNone,  // nobody does. Everybody knows it, so nobody gives up, and they fight to the last
        };
        enum class Folk : uint8_t // the people who live there
        {
            kOwn,
            kSpare,
            kTake,
            kNone,
        };
        enum class Head : uint8_t // an enemy's leader, and players who command for one
        {
            kOwn,
            kArrest, // they look for him, and bring him to their prison alive
            kLeave,
        };
        First Goes{};
        Yield Mercy{};
        Folk People{};
        Head Heads{};
        bool operator==(const Mind&) const = default;
        // For the games, two bits each
        [[nodiscard]] uint8_t Pack() const noexcept { return static_cast<uint8_t>(static_cast<uint8_t>(Goes) | static_cast<uint8_t>(Mercy) << 2 | static_cast<uint8_t>(People) << 4 | static_cast<uint8_t>(Heads) << 6); }
        [[nodiscard]] static Mind Unpack(uint8_t aBits) noexcept
        {
            return {static_cast<First>(aBits & 3), static_cast<Yield>((aBits >> 2 & 3) % 3), static_cast<Folk>(aBits >> 4 & 3), static_cast<Head>((aBits >> 6 & 3) % 3)};
        }
    };
    static constexpr double kMostRest = 12.; // hours in a day that somebody waits because he was told to
    static constexpr size_t kMostVia = 12;   // places that a road somebody picks goes over
    struct BattlePlan
    {
        enum class How : uint8_t
        {
            kStraight,
            kTwoSides,
            kWaitForOthers, // of their own and their allies who are on the way to the same place
            kDrawOut,
        };
        enum class First : uint8_t
        {
            kGate,
            kFlags,
            kArchers,
            kCommander,
        };
        enum class FallBack : uint8_t
        {
            kNever,
            kThird, // of those who set out are left
            kHalf,
        };
        How Way{};
        First Aim{First::kFlags};
        FallBack Back{};
        std::string Text; // what the commander is told in words
        Mind Minds{};
        uint8_t Hours{};  // they wait in front of the place, up to kMostRest
        std::vector<uint8_t> Via; // the places they go over, one after the other. Empty: the usual road
        // What they do about the places their road comes by
        enum class On : uint8_t
        {
            kUsual,  // as their commanders think: what is weak and in the way
            kMarch,  // straight past everything. Whoever stands in their way is fought as ever
            kInvade, // each one of Via is taken, one after the other, and nothing else
        };
        On Takes{};
        bool operator==(const BattlePlan&) const = default;
    };
    // What the soldiers can do already. Nobody is offered the rest
    [[nodiscard]] static bool Knows(BattlePlan::How aWay) noexcept;
    [[nodiscard]] static bool Knows(BattlePlan::First aAim) noexcept;
    [[nodiscard]] static bool Knows(BattlePlan::FallBack aBack) noexcept;
    // Of a whole side: its places at once, and everybody who sets out from now on and is told nothing else
    void SetMind(uint8_t aSide, const Mind& acMind, const std::string& acPlayer = {}) noexcept;
    [[nodiscard]] Mind ToldMind(uint8_t aSide) const noexcept;
    // What a side cares for there in the end, nothing of it is kOwn any more: those who attack the place, or whoever has it
    [[nodiscard]] Mind MindAt(size_t aPlace, uint8_t aSide) const noexcept;
    // How many give up to somebody like that: from which part of them that is left, how many enemies it takes, how likely it is, for
    // the best of them too, and how many of them at most in a fight, compared with the most there are
    struct Yields
    {
        double From{0.25};
        uint32_t Around{3};
        double Chance{0.33}, Best{0.1}, Most{1.};
    };
    [[nodiscard]] static Yields YieldsTo(const Mind& acMind) noexcept;
    // Men who march stay where they are for so many hours of the game, up to kMostRest in a day. Then their commander goes on by
    // himself, or with the next thing he's told, whatever comes first. A courier brings it. 0 when it's refused, and why
    uint32_t WaitHere(uint32_t aArmy, double aHours, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Seconds that so many hours of the game take
    [[nodiscard]] double SecondsFor(double aHours) const noexcept { return aHours * 3600. / m_timeScale; }
    // What a player has told a commander who is out, one of the orders of an Age of Empires (WarCommands.cpp)
    struct Drill
    {
        enum class Mood : uint8_t { kUsual, kAggressive, kDefensive, kHold, kPeaceful };
        enum class Does : uint8_t { kNothing, kGoes, kStrikes, kRounds, kGuards, kFollows, kStops, kHunts };
        Mood Is{};
        Does Now{};
        uint8_t Form{}; // how they stand: as it comes, line, box, staggered, flank
        uint8_t Place{0xFF}, Tower{0xFF}; // what they guard
        uint32_t With{}, Prey{};          // the army they follow, or whose body on the server they go for
        double X{}, Y{}, OtherX{}, OtherY{};
        bool IsBack{};   // from X, Y, on a round
        bool IsForced{}; // he has no choice, for so many more seconds. Below 0: they begin when he meets somebody or is there
        double Free{-1.};
        uint32_t Chases{}, Meet{}; // an army he goes for by himself, and the meeting point he left for it
        double Since{};            // the hour he was told
        bool IsOwnIdea{};          // nobody told him
        bool Returns{};            // he helps Place while somebody attacks it, and goes back on duty once it's quiet (WarAid.cpp)
        double Quiet{};            // seconds he has stood outside of it since then
        bool Runs{};               // twice as fast, until that is over
        bool Springs{};            // he has jumped out of his cave at them, and goes back in there after that
        double Out{};              // seconds he still stands in front of it for everybody to see: an enemy is there who isn't an army
        std::vector<std::string> Next; // what he does after that, one after the other. "=12": a place
        // A patrol along more than two points (01/01/2027): there and back, or round and round. At: the point he walks to
        std::vector<std::pair<int32_t, int32_t>> Round;
        uint32_t At{};
        bool Loops{};
        bool operator==(const Drill&) const = default;
        [[nodiscard]] const char* MoodName() const noexcept;
        [[nodiscard]] const char* FormName() const noexcept;
        [[nodiscard]] const char* DoesName() const noexcept;
        [[nodiscard]] std::string RoundOrder() const noexcept; // "patrol x y x y .. loop|back", to say it once more
    };
    static constexpr size_t kMostRound = 24; // points of one patrol
    struct Prey // somebody in the world
    {
        double X{}, Y{};
        uint32_t Group{};   // the army they belong to
        uint8_t Side{0xFF}; // 0xFF: nobody's
    };
    std::function<std::optional<Prey>(uint32_t)> FindPrey; // by the number of the body
    std::function<void(size_t, double, uint8_t)> Smashes; // place, damage, whose: what those who storm it do to its houses and walls
    // "point <place> <x> <y>": whoever is trained in there from now on goes there. See WarPoints.cpp
    bool SetPoint(uint8_t aSide, size_t aPlace, double aX, double aY, const std::string& acPlayer, std::string& aWhyNot, size_t aAim = BattleRoad::kPlaces) noexcept;
    // "point <place> then <x> <y> [place]": one more stop after it, up to ten
    bool AddToPoint(uint8_t aSide, size_t aPlace, double aX, double aY, std::string& aWhyNot, size_t aAim) noexcept;
    // Soldiers who were sent to a place help it while somebody attacks it. When that's over they stay outside, and after that many seconds
    // without anybody they go back on duty somewhere in their land. WarAid.cpp
    static constexpr double kQuietFor = 300.;
    static constexpr double kSoon = 600.;
    [[nodiscard]] bool IsAttacked(size_t aPlace) const noexcept; // somebody storms it, or is there that soon
    void DropPoint(uint8_t aSide, size_t aPlace) noexcept;
    // Paid for on top and not trained yet: taken back, with the gold. How many
    uint32_t CancelTraining(uint8_t aSide, size_t aPlace, uint32_t aCount, std::string& aWhyNot) noexcept;
    // Heard at once, without a courier. False: they can't, and why. "queue" and an order: after those he has
    bool Direct(uint8_t aSide, uint32_t aArmy, const std::string& acWhat, const std::vector<std::string>& acMore, const std::function<size_t(const std::string&)>& acPlaceOf, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // The same from the War Table: a courier rides to the commander, who does it the moment he has it (1/1/2027 13:34). WarPoints.cpp
    bool SendOrder(uint8_t aSide, uint32_t aArmy, const std::string& acWhat, const std::vector<std::string>& acMore, const std::function<size_t(const std::string&)>& acPlaceOf, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] bool DoOrdersRide() const noexcept { return m_rules.OrdersRide; }
    [[nodiscard]] double OrderRides(uint32_t aArmy) const noexcept; // seconds until he has it, below 0: none is on the way
    struct Yell // what the commanders of these men call out to them now. Word: see WarWords.h in the client, More: where to
    {
        uint32_t Army{}, Was{}; // Was: before they were ordered out of a fight
        std::string Word, More;
    };
    [[nodiscard]] std::vector<Yell> TakeYells() noexcept { return std::exchange(m_yells, {}); }
    struct WorkSpot // something of theirs that a commander repairs: a place, or the tower at a LookoutPlace
    {
        uint8_t Place{0xFF}, Tower{0xFF};
        uint32_t Meet{}; // or no work at all: a meeting point, where they wait (WarMeet.cpp)
        [[nodiscard]] bool IsTower() const noexcept { return Tower != 0xFF; }
    };
    struct Army
    {
        uint32_t Id{}; // for its whole life
        uint32_t Was{}; // who they were in the fight for a place they were ordered out of
        uint8_t Side{};
        uint8_t For{};   // who gets the city. Somebody else for those who were hired
        uint32_t Deal{}; // that sent them, 0 for none
        Purpose Why{};
        size_t From{}, To{};
        std::vector<uint8_t> Via; // in between, when they were told to go over there: their road is BattleRoad::Along of the three
        bool IsFriend{}; // of the players: helpers, whoever a player asked, and those who come to free their own city
        uint32_t Sent{};
        uint8_t Gear{};  // what they wear, a step of Treasury
        BattleSide::Mix Mix{}; // what they are, in parts of a hundred
        std::optional<uint32_t> Left; // who still fight at the city or in a field, everybody who got there without it
        uint32_t Field{};             // where they fight on the way
        size_t Half{};                // and on which side of it
        uint32_t Hunts{};             // the army they go to meet
        std::set<uint32_t> Passed;    // whom they saw and let go
        std::set<size_t> LeftAlone;   // places on their way their commander walks past, he has said so
        uint32_t Wants{};             // men he lacks while he stands outside a place
        bool IsUrged{};               // he stood outside, and his leader told him again
        bool IsMet{};                 // whether anybody comes out to meet them is decided
        double Waits{}; // seconds until they set out
        March Walk;
        size_t Then{BattleRoad::kPlaces}; // they take what's on their way first, and go on to there
        std::vector<uint8_t> ThenVia;     // over what's left of the places they were told to go over
        Purpose ThenWhy{};
        double Stands{}; // seconds they're at a village in front of players
        std::vector<size_t> Trail; // the towns they turned on or took since they set out, in order, for the map
        std::vector<size_t> Took;  // and those they captured
        size_t Start{BattleRoad::kPlaces}; // where they set out from first
        State Is{};
        double Over{};                // seconds since then
        std::set<std::string> Told;   // players who know of it, by their login
        std::set<uint32_t> Near;      // players close to it
        std::set<std::string> SeenBy; // everybody who was reported to have seen it
        std::array<uint8_t, 2> Engines{}; // rams and trebuchets they have with them
        bool Joins{};                 // an ally called them over: where they get to they stay, as his men
        War::BattlePlan Plan{};             // how they do it
        std::string Says;             // what their commander has to say about it
        double BirdIn{};              // seconds until their commander's bird is back. 0: he has it
        uint8_t Asked{};              // what he has asked his leader for already, a bit for each Missive::Ask
        double Lingers{};             // seconds they have waited for the others in front of the place
        War::Mind Usual{};            // of their side, when they set out
        double Rests{};               // hours they still stay where they are
        double Rested{}, RestDay{};   // in the day that began then
        bool HasCamped{};             // in front of the place, as their plan says
        size_t Spotted{BattleRoad::kPlaces}; // the place that saw them come and rang its bell
        uint32_t Rally{};             // they meet others before they storm the place, and so far on their road that is
        double MeetsAt{};
        uint32_t Follows{};           // they run after those men, to be some of them
        bool Lags{};                  // they are ahead of them, and wait
        double Awaits{};              // seconds they stay for a prison carriage
        bool Musters{};               // while it Waits: the road guards of From are still coming in
        std::vector<WorkSpot> Works;  // what they still repair, the next one first (WarWorks.cpp)
        bool IsWorking{};             // they are there
        bool IsAtMeeting{};           // or on the way to one
        double WorkWay{-1.};          // so far on their road, when it's a tower. Below 0: that road doesn't come by there
        double WorksFor{}, WorksWhole{};
        uint32_t WorkLegs{};
        uint32_t Spur{};              // on the footpath up to that lookout place (and one more), or down again
        bool IsDown{};
        const BattleRoad* pFoot{};    // the road they left for it, and how far on it
        double FootWay{};
        uint8_t Cave{0xFF};           // Spur == kInCave: on the path up to that cave (Structs/Hideouts.h), in it or on the way out
        BattleRoad::Place CaveFoot{}; // where on their road that path begins
        Drill Own{};
        bool IsByHand{};              // a player storms it with the men he leads. Nobody of them is in the books, nobody of them stays there
    };
    struct Guest // soldiers from somewhere else who help a city
    {
        uint8_t Side{};
        size_t From{};
        uint32_t Count{};
    };
    struct Fighter // one of the people who takes up arms, or whoever a player found on the road
    {
        std::string Role; // fight, recruit, hide or flee
        std::string Weapon;
    };
    struct Siege // nobody is there to see it
    {
        uint8_t Side{};
        double Since{}; // seconds it lasts already
        uint32_t Attackers{}, Defenders{}; // everybody who was in it so far
        March::Outcome Ends;
        // When it isn't decided at the beginning: it goes on step by step, and whoever falls is missing in his army and at home right away
        bool IsLong{}, IsOver{};
        Struggle How;
        uint32_t Down{}; // defenders who fell so far, and those of them who aren't counted anywhere else
        uint32_t Nameless{};
        uint32_t Fallen{};
        std::map<uint8_t, uint32_t> Came; // of everybody who attacks, by the side they do it for
        std::map<uint8_t, double> Flanked; // who has sent somebody around, and how long ago
        bool IsAlarm{};                   // a barracks is being taken, and everybody has heard of it
        double HelpIn{};                  // seconds until others are asked again
    };
    struct Field // armies who met on the road, or a city that went to meet one
    {
        uint32_t Id{};
        BattleGround::Point At; // the middle
        std::array<uint8_t, 2> Sides{}; // who began it. The first one attacks, if anybody does
        double Since{};
        std::array<uint32_t, 2> Came{}, Left{};
        Struggle How;
        uint32_t Fallen{};
        std::optional<size_t> Winner; // when it's over
    };
    struct Party // everybody of one side in a fight, on one side of it
    {
        uint8_t Side{};
        bool IsAttacking{};
        uint32_t Soldiers{}, Sent{};
        double Seconds{}; // until they're there
    };
    struct City
    {
        uint8_t Owner{};
        double Guards{};
        double Again{};   // as many more of its own guards, called out while somebody comes for it
        bool IsCalled{};  // they have been, for this threat
        double Warned{-1.}; // seconds since they know that somebody comes. Below 0 they don't
        std::vector<Guest> Guests;
        std::map<std::string, Fighter> People; // by their key, "skyrim.esm_1a66e"
        std::optional<Siege> Fight;
        double Quiet{}; // seconds until the next army may storm it
        double Holds{}; // seconds the winners stay where they are
        std::optional<uint8_t> Ruler; // in the Jarl's place, the number is that of BattleSide::Rulers
        double RulerIn{};             // hours until there's one
    };
    struct Report // of a scout
    {
        double Men{}, At{}; // who stood there, and the hour
    };
    struct Errand // of a scout, or of some men who are out for gold
    {
        uint8_t Side{};
        size_t From{}, To{};
        uint32_t Men{}; // 0 for a scout
        bool IsForKey{}; // after the guard who has the key of the slaves there
        double Past{};   // of their road, 0 to 1: a test sets them down further on
    };
    struct Camp // what a side has besides its cities
    {
        double Fighters{};
        bool IsAwake{};
        bool IsStanding{};          // the camp itself. Without it and without a city they're beaten
        double Idle{};              // hours they're ready and have nobody to attack
        std::optional<size_t> Goal; // a player talked them into it, they go there as soon as there are enough of them
        // What they can afford, anybody can change that while the server runs
        double Speed{1.};    // times as many fighters in an hour
        int32_t Extra{};     // in every army of theirs, or fewer
        double Better{0.5};  // of them in the better armor
        uint32_t Own{};      // guards who live there and never march, so many are said to be there. They count when it's attacked
        std::optional<uint8_t> Target; // attacked a friend of theirs, or a friend of theirs attacks it
        double TargetUntil{-1e9};      // hours
        // Of the council, all in hours
        std::optional<double> WaitsSince; // for a better chance
        size_t Front{BattleRoad::kPlaces}; // where the soldiers for the next great attack come together (FrontOf)
        double FrontUntil{-1e9};
        double ThinksAt{}, LooksAt{}, RaidsAt{-1.}, KeysAt{}, SoreUntil{-1e9};
        std::map<size_t, Report> Known; // by place
        std::map<size_t, std::pair<uint32_t, double>> Beaten; // where they lost lately: how often, and when it was the last time
        std::optional<Siege> Fight; // somebody is there to burn it down
        double Rests{};             // seconds they lay low after a battle they started
        std::optional<double> BurntAt;  // hours, when they lost the last place
    };
    struct Exile // had a city and lost it
    {
        uint8_t Side{}, Number{};
        size_t City{};
    };
    // One who speaks for his side has a guest who wants something for theirs. Nobody decides that but him
    struct Envoy
    {
        uint8_t From{}, To{};
        Relation Wants{};               // kAlly, or kNeutral for peace
        std::optional<uint8_t> Against; // whom they fight together then
        double Until{};                 // hours, then they go home
    };
    struct Reply // to something that he asked for
    {
        bool IsYes{};
        std::string Why;
    };
    struct Called // by those who chose it
    {
        std::string Name, People;

        bool operator==(const Called&) const noexcept = default;
    };
    struct Order // what became of a request for soldiers
    {
        uint32_t Id{}; // of the army, 0 for none
        std::string WhyNot;
    };

    struct Deal // with one of the sides, whatever a player had to give for it
    {
        enum class Step : uint8_t
        {
            kTrains, // until there are enough of them, and for help until somebody attacks
            kMarches,
            kWon,
            kLost,
            kOff,
        };
        uint8_t Side{}, For{}; // who fights, and who has the city then
        Purpose Why{};
        size_t City{};
        uint32_t Soldiers{};
        std::string Player; // who made it
        Step Is{};
        double Until{};     // hours, then it's off
        uint32_t ArmyId{};
        bool WereAsleep{};             // they go back to that when it's over
        bool WasThere{}, HasFought{}; // the player, in the battle
        std::string WhyNot;
    };

    struct SetOff // from a barracks, now
    {
        size_t From{}, To{};
        uint8_t Side{};
        uint32_t Army{}, Soldiers{};
    };

    struct Load // of a wagon that leaves now
    {
        size_t From{}, To{};
        uint8_t Side{};
        double Gold{};
    };

    struct Column // of captives who leave now, with guards around them
    {
        size_t From{}, To{};
        uint8_t Side{}; // of the guards
        std::vector<std::string> Keys;
    };

    // ---- Men without a commander, men who gather before they storm, and everybody of a place to war (WarOrders.cpp) --------
    using Kinds = std::array<uint16_t, WarMix::kKinds>; // how many of each, in the order of SetMix
    enum class Duty : uint8_t
    {
        kPatrol,     // the roads around Place, and the land there in between
        kWait,       // at a spot, for Hours
        kCheckpoint, // on the road from Place towards Past
        kJoin,       // after the men of a commander, as his from then on
        kRaid,       // to the walls of an enemy's place, Place, to take slaves. See WarRaid.cpp
    };
    struct SquadOrder
    {
        Duty Does{};
        uint8_t Place{}, Past{};
        double X{}, Y{};
        uint32_t With{}; // Commander::Army
        double Hours{};  // of a wait. 0: until they're told something else
        bool Builds{};   // an outpost, where they stand (WarOutposts.cpp)
        bool IsPaid{};   // the wood and the nails for it, they have it with them
        bool Mends{};    // the houses and gates of the place at X, Y
        bool Razes{};    // an enemy's outpost at X, Y: they tear it down
        bool IsAuto{};   // nobody picked them, their side has its posts filled by itself (WarAuto.cpp)
        uint8_t Aids{0xFF}; // once they are on the road they go and help that place (WarAid.cpp)
    };
    struct Squad
    {
        uint32_t Id{};
        uint8_t Side{}, Home{};
        SquadOrder Order{};
        Kinds Men{};
        uint32_t Count{}, Sent{}; // now, and when they left
        bool IsThere{};
        double X{}, Y{};
        std::string By; // the account of who sent them. Empty: the leader
    };
    static constexpr uint32_t kMostInSquad = 100, kMostSquads = 64; // of a side, at once
    // "Auto patrol": whoever has nothing to do goes out and fills every post on the side's land, without a commander
    struct AutoPost
    {
        SquadOrder Order{};
        double Worth{};
        uint32_t Tower{}; // an outpost's id
        bool IsFilled{};
    };
    struct AutoState
    {
        bool IsOn{};
        uint32_t Men{}, Groups{}, Posts{}, Filled{};
    };
    // Those with the shortest way who are at a post by themselves do this now, until there are aWants of them. How many
    uint32_t TakeOffPosts(uint8_t aSide, uint8_t aFrom, uint32_t aWants, const SquadOrder& acOrder, const std::string& acPlayer) noexcept;
    struct ByHand // while a player's line is carried out: he can send all but a few of a place
    {
        War& Of;
        bool Was;
        explicit ByHand(War& aWar, bool aIs = true) noexcept : Of(aWar), Was(std::exchange(aWar.m_byHand, aIs || aWar.m_byHand)) {}
        ~ByHand() noexcept { Of.m_byHand = Was; }
    };
    static constexpr uint32_t kMostAuto = 64; // groups, besides those that are sent by hand
    static constexpr double kStayWithAuto = 5.; // men at least who don't leave a place
    void SetAuto(uint8_t aSide, bool aIsOn, const std::string& acPlayer) noexcept; // off: they come home
    [[nodiscard]] bool IsAutoOn(uint8_t aSide) const noexcept { return !m_autoOff.count(aSide); }
    // What their soldiers do without being told, each of it can be switched off (01/01/2027, WarAid.cpp)
    enum Habit : uint8_t
    {
        kDefends = 1, // patrols and guards close by leave their posts for a place where a flag is being taken
        kReturns = 2, // whoever helped goes back on duty when it has been quiet for a while
        kJoins = 4,   // new men who gather for a place go into the fight for it
        kAmbush = 8,  // whoever hides in a cave jumps out at enemies who walk by
    };
    [[nodiscard]] bool Does(uint8_t aSide, Habit aHabit) const noexcept { const auto it = m_habitsOff.find(aSide); return it == m_habitsOff.end() || !(it->second & aHabit); }
    void SetHabit(uint8_t aSide, uint8_t aHabits, bool aIsOn, const std::string& acPlayer) noexcept;
    // "Rescue parties" (31/12/2026): where players lead, thieves set out by themselves for whoever of theirs is held
    void SetRescue(uint8_t aSide, bool aIsOn, const std::string& acPlayer) noexcept;
    [[nodiscard]] bool IsRescueOn(uint8_t aSide) const noexcept { return !m_rescueOff.count(aSide); }
    [[nodiscard]] std::vector<std::pair<uint8_t, size_t>> TakeRescuesSent() noexcept { return std::exchange(m_rescuesSent, {}); }
    // What buying a held player back costs: twice as much for somebody who commands. Thieves are cheaper
    [[nodiscard]] uint32_t PlayerPrice(const std::string& acAccount) const noexcept;
    bool RansomPlayer(uint8_t aSide, const std::string& acWho, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] AutoState AutoOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::vector<AutoPost> AutoPostsOf(uint8_t aSide) const noexcept; // what is worth most comes first
    // So many of each kind leave a place without a commander, by courier like every other order. 0 when it's refused, and why
    // Men without a commander walk over to one of theirs, or to a player, and are theirs (31/12/2026). aArmy 0: the platoon of acPlayer
    static constexpr uint32_t kToPlayer = 0xFFFFFFFFu;
    struct Joined // who has reached a player
    {
        std::string Account;
        uint8_t Side{};
        Kinds Men{};
        size_t From{};
        float X{}, Y{};
    };
    bool JoinUp(uint32_t aId, uint32_t aArmy, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    uint32_t GroupJoins(uint32_t aSquad, float aX, float aY, uint32_t aMen) noexcept; // how many of a walking group are with whom they go to
    void ForgetChiefs() noexcept { m_chiefs.clear(); }
    void SetChief(const std::string& acAccount, float aX, float aY, uint32_t aRoom) noexcept { m_chiefs[acAccount] = {aX, aY, aRoom}; }
    [[nodiscard]] std::vector<Joined> TakeJoined() noexcept { return std::exchange(m_joined, {}); }
    // "Go for prisoners" on an attack (31/12/2026): once that side's men storm the place and have the upper hand, its cells open
    void GoForPrisoners(uint8_t aSide, size_t aPlace, bool aIsOn, const std::string& acPlayer) noexcept;
    [[nodiscard]] std::vector<size_t> JailbreaksOf(uint8_t aSide) const noexcept
    {
        std::vector<size_t> all;
        for (const auto& [key, _] : m_jailbreaks)
        {
            if (key.first == aSide)
                all.push_back(key.second);
        }
        return all;
    }
    uint32_t SendSquad(uint8_t aSide, uint8_t aFrom, const Kinds& acMen, const SquadOrder& acOrder, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Something else for them: they come back to the place they are at home first, unless their next stop is at the same one
    bool ChangeSquad(uint32_t aId, const SquadOrder& acOrder, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool EndSquad(uint32_t aId, const std::string& acPlayer, std::string& aWhyNot) noexcept; // home to the barracks
    [[nodiscard]] std::vector<Squad> SquadsOf(uint8_t aSide) const noexcept;
    // More men for a commander who is out. They leave the barracks at aFrom (kPlaces: those closest to him that have anybody), run
    // after him and are his men once they are with him
    struct Feed
    {
        uint32_t Id{};  // of their own army while they run. 0: the courier is still on his way to their barracks
        uint32_t Men{};
        size_t From{BattleRoad::kPlaces};
        double X{}, Y{};
        double Seconds{}; // until they are with him, as far as anybody can tell
    };
    static constexpr uint32_t kMostUnderOne = 50, kFeedsFrom = 3;
    uint32_t FeedMen(uint8_t aSide, uint32_t aArmy, uint32_t aCount, size_t aFrom, const std::string& acPlayer, std::vector<uint32_t>& aOrders, std::string& aWhyNot) noexcept; // how many go. 0: nobody, and why
    [[nodiscard]] std::vector<Feed> FeedsOf(uint32_t aArmy) const noexcept;
    [[nodiscard]] uint32_t FeedRoom(uint32_t aArmy) const noexcept; // so many more can be led by the commanders who are with him
    [[nodiscard]] uint32_t WantsOf(uint32_t aArmy) const noexcept; // men he lacks, while he waits outside a place for them

    // ---- Taking slaves, see WarRaid.cpp -------------------------------------------------------------------------------------
    static constexpr uint32_t kLeastRaiders = 4, kMostRaiders = 40;
    struct SlaveOdds // what comes of sending so many
    {
        std::string WhyNot; // empty: they can be sent
        size_t From{};
        uint32_t Men{}, Slaves{}, Chance{}, Guards{}; // Chance in a hundred
        double GoldADay{}, GoldAMinute{};             // what those slaves bring, the minute is a real one
    };
    [[nodiscard]] SlaveOdds SlavePreview(uint8_t aSide, size_t aPlace, uint32_t aMen) const noexcept;
    bool SendRaid(uint8_t aSide, size_t aPlace, uint32_t aMen, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] double SlaveGoldADay(uint8_t aSide) const noexcept; // what that side's slaves bring now
    struct CheckSpot // on a road into a place, outside of its walls
    {
        uint8_t Place{}, Past{};
        double X{}, Y{}, Z{};
        bool IsHeld{}; // men stand there
    };
    [[nodiscard]] std::vector<CheckSpot> CheckSpotsOf(size_t aPlace) const noexcept;
    // ---- Outposts: a tower beside a road that soldiers put up. Whoever is up there sees far for his side (WarOutposts.cpp) ---
    struct Outpost
    {
        uint32_t Id{};
        uint8_t Side{}, Built{}; // who has it, and who put it up
        uint32_t Place{};        // where: the number of the LookoutPlace
        float X{}, Y{}, Z{};     // the ground under it
        int16_t Turn{};          // in degrees. The ladder is behind it
        double Work{};           // 0 to 1
        uint32_t Squad{}, Men{}; // who belong to it, and how many of them are there
        bool IsUp{};             // it stands, and somebody of theirs is up there
        uint8_t Eyes{Flagpole::kNobody}; // for which side one sees from up there: whoever climbs up looks for his own
        Flagpole Point;                  // who takes it
        std::vector<Flagpole::Crowd> Around; // who stands around it, as long as a game says so
        bool IsWreck{};          // it burnt. Men can put it up again for less
        double Fell{};           // the hour of that
        uint8_t Near{};          // the closest place
        double Health{1.}, Hurt{1e9}; // how much of it still stands, and the seconds since somebody last struck it
        double Burns{}, Watched{}; // seconds until it falls, and how long it counts what a game said of
        std::optional<uint8_t> Inside; // whoever is up there
        uint32_t Hands{};              // and who builds
        std::string By;                // the account of who had it put up. Empty: the leader
        [[nodiscard]] bool IsBuilt() const noexcept { return Work >= 1.; }
    };
    struct Breach // more than fifteen of an enemy on somebody's land, or in sight of an outpost
    {
        uint8_t Side{}, By{};
        uint32_t Army{}, Men{};
        size_t Place{BattleRoad::kPlaces}; // whose land it is
        float X{}, Y{};
        double Hour{};
        uint32_t Outpost{}; // from where they were seen. 0: by those who live there
        std::string Says;
    };
    static constexpr uint32_t kMostOutposts = 8, kLeastBuilders = 5; // a leader puts up so many. A player's side can hold them all
    // What is broken at a place: houses, walls and gates (whoever sees the world says it). Where hardly anybody is left to repair it, the
    // closest place of theirs sends some (31/12/2026 12:30)
    void SetDamage(size_t aPlace, uint32_t aCount) noexcept { if (aCount) m_damage[aPlace] = aCount; else m_damage.erase(aPlace); }
    [[nodiscard]] uint32_t DamageAt(size_t aPlace) const noexcept { const auto it = m_damage.find(aPlace); return it == m_damage.end() ? 0 : it->second; }
    [[nodiscard]] bool IsBroken(uint8_t aSide, const WorkSpot& acSpot) const noexcept; // and it's theirs
    struct Meeting // everybody of these barracks comes there, and whoever is trained in them later
    {
        uint32_t Id{};
        uint8_t Side{};
        double X{}, Y{}, Z{};
        std::string By;
        std::vector<uint8_t> From;        // sorted. Empty: all of theirs
        std::map<uint8_t, double> Next;   // the hour from which on that place is looked at again
        uint32_t Here{}, Coming{};        // men. Only in what MeetingsOf gives
        std::vector<uint32_t> Armies;
        bool Alone{}; // only for the one commander who was sent there
        uint8_t Of{0xFF};      // the gather point of that barracks: only who is trained there from then on
        uint8_t Aim{0xFF};     // the place they gather for, they fight for it (WarAid.cpp)
        uint8_t Cave{Hideout::kNone}; // they hide in there
        std::vector<std::string> Then; // what they do after that, as in Drill::Next. Only of a gather point
        WarMix::Men New{};     // of a gather point: trained, and still in there
        double NewAt{};        // the hour the last one of them came
        [[nodiscard]] bool Takes(size_t aPlace) const noexcept { return !Alone && Of == 0xFF && (From.empty() || std::binary_search(From.begin(), From.end(), static_cast<uint8_t>(aPlace))); }
    };
    // A commander who is out walks to that spot, or to the closest one on a road, and waits there for what he's told next
    uint32_t MoveToSpot(uint32_t aArmy, double aX, double aY, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Called by a player who stands there, see BattleVoice.inl. BringOut: whoever may leave that barracks, to a spot on the road close to
    // there. StormAt: straight at a place, in at one of its gates (-1: the usual way), and no courier
    uint32_t BringOut(uint8_t aSide, uint8_t aFrom, double aX, double aY, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool StormAt(uint8_t aSide, uint32_t aArmy, size_t aPlace, int aGate, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] double CanLeave(uint8_t aSide, size_t aFrom) const noexcept;
    [[nodiscard]] bool MayBeAttacked(size_t aPlace) const noexcept;
    [[nodiscard]] std::optional<std::pair<double, double>> SpotOf(const WorkSpot& acSpot) const noexcept; // of a meeting point
    uint32_t CallMeeting(uint8_t aSide, double aX, double aY, const std::vector<uint8_t>& acFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool EndMeeting(uint8_t aSide, uint32_t aId, std::string& aWhyNot) noexcept;
    [[nodiscard]] std::vector<Meeting> MeetingsOf(uint8_t aSide) const noexcept;
    [[nodiscard]] const Meeting* PointOf(uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] bool MayAid(uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] const Hideout* HidesIn(const Army& acArmy) const noexcept; // the cave they wait in, none while they walk there
    static constexpr uint32_t kInCave = 0x100;                               // Army::Spur: on a cave's path, not one up to a lookout place
    // Close to where such a path leaves the road: whoever walks by there walks by their ambush
    [[nodiscard]] static bool IsByCaveFoot(const Army& acArmy, double aX, double aY, double aReach) noexcept;
    [[nodiscard]] const Hideout* CaveOf(const Army& acArmy) const noexcept;  // the same, also while they stand in front of it
    [[nodiscard]] bool Ambushes(const Army& acArmy) const noexcept;          // in there, and allowed to jump out
    [[nodiscard]] bool MayAmbush(uint8_t aSide, uint8_t aWhom) const noexcept; // an enemy, and no peace is sworn. As in a fight on the road
    void Spring(Army& aArmy) noexcept;                                       // out of it for a while, at somebody who is no army
    // What a commander keeps to, for the map: where it is, and of a patrol where its other end is
    struct Stand
    {
        enum class Kind : uint8_t { kCheckpoint, kGuard, kPatrol, kAmbush };
        Kind Is{};
        double X{}, Y{}, OtherX{}, OtherY{};
        bool IsThere{};
    };
    [[nodiscard]] static const char* NameOfStand(Stand::Kind aKind) noexcept;
    [[nodiscard]] std::optional<Stand> StandOf(const Army& acArmy) const noexcept;
    // An icon put on the map with nobody picked: so many ready men of the closest of these barracks go there with a commander and do that
    bool LeadSquad(uint32_t aSquad, const Stand& acStand, const std::string& acRound = {}) noexcept; // men without a commander: one of them takes the lead, and they do that. acRound: a route
    uint32_t PlaceStand(uint8_t aSide, const Stand& acStand, uint32_t aMen, const std::vector<uint8_t>& acFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] std::vector<std::pair<double, double>> ThenSpots(const Meeting& acPoint) const noexcept;
    [[nodiscard]] const Meeting* MeetingAt(const WorkSpot& acSpot) const noexcept;
    [[nodiscard]] std::vector<std::pair<double, double>> NextSpots(const Army& acArmy) const noexcept; // of what he does later
    // On a road close to there, and outside of every town
    [[nodiscard]] static std::optional<BattleRoad::Place> MeetingSpot(double aX, double aY) noexcept;
    [[nodiscard]] static std::string PlaceNearTo(double aX, double aY) noexcept;
    // Its closest place that has roads, for the ways from there
    [[nodiscard]] size_t PlaceNearArmy(uint32_t aArmy, size_t aNot) const noexcept;
    // A commander who is out goes from one to the other, the closest first. No spot: he stops. 0 when it's refused, and why
    uint32_t RepairWith(uint32_t aArmy, const std::vector<WorkSpot>& acSpots, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    uint32_t SendWorkers(uint8_t aSide, uint8_t aFrom, const Kinds& acMen, const std::vector<WorkSpot>& acSpots, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] uint32_t MendersAt(size_t aPlace) const noexcept; // soldiers of a group that is there for it
    [[nodiscard]] bool IsMender(uint32_t aSquad, size_t aPlace) const noexcept; // that group was sent there for it
    void TakeOutpost(uint32_t aId, const std::string& acPlayer) noexcept; // his men build on it from now on
    [[nodiscard]] bool AreAtOneOutpost(uint32_t aSquad, uint32_t aOther) const noexcept;
    [[nodiscard]] static uint32_t OutpostGold() noexcept { return 150; }
    [[nodiscard]] const std::vector<Outpost>& GetOutposts() const noexcept { return m_outposts; }
    [[nodiscard]] const Outpost* OutpostOf(uint32_t aId) const noexcept;
    [[nodiscard]] std::string OutpostName(const Outpost& acPost) const;
    [[nodiscard]] bool MayBuildAt(uint8_t aSide, float aX, float aY, std::string& aWhyNot, bool aIsPaid = false) const noexcept;
    // Its number, or 0 and why not. It stands at the lookout place that is closest to there
    uint32_t BeginOutpost(uint8_t aSide, float aX, float aY, uint32_t aSquad, const std::string& acPlayer, std::string& aWhyNot, bool aIsPaid = false) noexcept;
    void SeeOutpost(uint32_t aId, std::optional<uint8_t> aInside, uint32_t aBuilders, std::vector<Flagpole::Crowd> aAround = {}) noexcept; // what a game sees there
    void BurnOutpost(uint32_t aId, uint8_t aBy) noexcept;
    // Anybody can attack one and bring it down, whoever has it can repair it (31/12/2026 14:05). What a player's blow does, in what Gates
    // counts a gate with: 0 when it is theirs or a friend's. And soldiers who tear it down, somebody has to see that nobody holds it any more
    double StrikeOutpost(uint32_t aId, const std::string& acAccount, int aSide, Gates::Hit aWith, double aDamage) noexcept;
    void HackOutpost(uint32_t aId, uint8_t aBy, uint32_t aMen, double aSeconds) noexcept;
    [[nodiscard]] bool IsRazing(uint32_t aSquad, uint32_t aOutpost) const noexcept; // that group was sent there for it
    [[nodiscard]] static double OutpostHolds() noexcept;
    [[nodiscard]] bool IsSeenFromOutpost(uint8_t aSide, const Army& acArmy) const noexcept;
    [[nodiscard]] std::vector<Breach> BreachesOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::vector<Breach> TakeBreaches() noexcept { return std::exchange(m_toldBreaches, {}); }
    // ---- Commanders with a name, whom each of them takes, and who leads a side (Officers.cpp) --------------------------------
    struct JoinRule
    {
        uint8_t Most{20};        // 5 to 50 in steps of 5, himself included
        uint16_t Accepts{0x1FF}; // one bit for each of Kinds
        Kinds Want{};            // so many of each at the most. All 0: as they come
        bool Join{true};         // new men come to him by themselves
        bool operator==(const JoinRule&) const noexcept = default;
    };
    struct Officer
    {
        enum class State : uint8_t
        {
            kHome,
            kOut,
            kFights,
        };
        uint32_t Id{}; // his alone, for good
        uint8_t Side{};
        std::string Name, Title; // Hrodmar Ice-Vein, Bear Captain
        size_t Home{BattleRoad::kPlaces};
        uint32_t Army{};  // Commander::Army of the men he's out with. 0: at home
        uint32_t Men{};   // who are with him now, himself included
        Kinds Has{};
        bool IsCouncil{}; // he speaks for his place, whoever wants to lead the side has to win those over. He stays at home
        State Is{};
        JoinRule Rule{};
    };
    [[nodiscard]] std::vector<Officer> OfficersOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::optional<Officer> FindOfficer(uint32_t aId) const noexcept;
    // Whoever leads that platoon of an army, or of those at a place
    [[nodiscard]] std::optional<Officer> OfficerIn(uint32_t aArmy, uint32_t aPlatoon) const noexcept;
    [[nodiscard]] std::optional<Officer> OfficerAt(size_t aPlace, uint32_t aPlatoon) const noexcept;
    // The same, only his Id: of that army, or with 0 of those at the place. And his rank and name. Empty: there's no such one
    [[nodiscard]] uint32_t OfficerNumber(uint32_t aArmy, size_t aPlace, uint32_t aPlatoon) const noexcept;
    [[nodiscard]] std::string OfficerName(uint32_t aId) const noexcept;
    // Of a player by his account, or of a commander as "c12". Nobody comes to a player before he says so: Join is false, and 50
    [[nodiscard]] JoinRule RuleOf(const std::string& acWho) const noexcept;
    bool SetRule(const std::string& acWho, const JoinRule& acRule) noexcept; // false: there's nobody like that
    struct Allotted
    {
        Kinds Men{};
        size_t From{BattleRoad::kPlaces};
        uint32_t Count{}; // 0: nobody could leave
    };
    // Men who have nothing to do leave the closest place of a side that has some of those, for a player who takes them
    Allotted Allot(uint8_t aSide, const Kinds& acWanted, uint32_t aMost, float aX, float aY) noexcept;
    // One who stands there goes with a player, one of the guards when there's nobody else. And men come in from somewhere
    bool TakeOut(uint8_t aSide, size_t aPlace, size_t aKind) noexcept;
    void TakeIn(uint8_t aSide, size_t aPlace, const BattleSide::Mix& acMix, double aMen) noexcept;
    // Who is out with players. A platoon doesn't outlive the server: after that they're at home again
    void Lend(uint8_t aSide, size_t aKind) noexcept;
    void Unlend(uint8_t aSide, size_t aKind) noexcept;
    bool Rejoin(uint32_t aArmy) noexcept; // one who was out with a player is back with that army
    // The account of the player who leads a side. Empty: its own leader. He's one of its commanders too
    void GiveLead(uint8_t aSide, const std::string& acAccount) noexcept;
    [[nodiscard]] std::string WhoLeads(uint8_t aSide) const noexcept;
    [[nodiscard]] bool IsPlayed(uint8_t aSide) const noexcept; // a player gave it orders not long ago
    void KeepOfficers() noexcept;
    // Of those who fight for a place, without a number it's any of them
    void LoseCommanderAt(size_t aPlace, std::optional<uint32_t> aPlatoon = std::nullopt) noexcept;

    struct MenHere
    {
        uint32_t InBarracks{}, OnPatrol{}, AtCheckpoints{}; // of those who are at home there
        Kinds Free{};                                       // who could leave now
    };
    [[nodiscard]] MenHere MenAt(uint8_t aSide, uint8_t aPlace) const noexcept;
    // More of them than the commanders there can lead
    [[nodiscard]] uint32_t LooseMenAt(uint8_t aSide, uint8_t aPlace) const noexcept;
    [[nodiscard]] uint32_t AppointPrice(uint8_t aSide) const noexcept;

    struct RallySpot // where armies meet before they storm a place: on a road there that comes over Past
    {
        uint8_t Past{};
        double X{}, Y{}, Z{};
    };
    [[nodiscard]] static const std::vector<RallySpot>& RallySpotsOf(size_t aTarget) noexcept;
    struct Part
    {
        uint32_t Army{};
        uint8_t Side{};
        size_t From{};
        uint32_t Men{};
        bool IsHere{};
        double Seconds{}; // until they are
    };
    struct Rally
    {
        enum class State : uint8_t
        {
            kGathers,
            kStorms,
            kOff,
        };
        uint32_t Id{};
        uint8_t Side{};
        size_t Target{BattleRoad::kPlaces};
        RallySpot Spot{};
        std::string By;
        State Is{};
        uint32_t Here{}, Coming{};
        std::vector<Part> Parts;
        bool ByThemselves{}; // their commanders agreed on it, whatever they were told
        std::string Why;
    };
    // They meet there. Whoever comes is sent with Command::Rally. 0 when it's refused, and why
    uint32_t GatherAt(uint8_t aSide, size_t aTarget, const RallySpot& acSpot, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // An ally is asked for some of his who have nothing to do. Whether he sends them, and what he says
    bool CallAlly(uint32_t aRally, uint8_t aAlly, uint32_t aMen, std::string& aAnswer) noexcept;
    [[nodiscard]] std::vector<Rally> RalliesOf(uint8_t aSide) const noexcept;
    // A courier rides to them: the number of that order. Those who are still on the way come after them
    uint32_t StartAssault(uint32_t aRally, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool EndRally(uint32_t aRally, const std::string& acPlayer, std::string& aWhyNot) noexcept; // everybody goes home
    // Everybody who can fight at a place leaves it, over those places to the last one of them, and only its own guards stay. With the
    // road guards: whoever is on patrol or at a checkpoint from there comes back first and goes along. 0 when it's refused, and why
    uint32_t Muster(uint8_t aSide, uint8_t aPlace, bool aRoadGuardsToo, const std::vector<uint8_t>& acPath, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    struct Helped // one side stood by another in a fight for a place, and it's over
    {
        uint8_t Helper{}, Side{};
        size_t Place{};
        uint32_t Fought{}, Fell{};
        bool HasHeld{}; // it went the way they wanted
    };
    [[nodiscard]] std::vector<Helped> TakeHelped() noexcept { return std::exchange(m_helped, {}); }

    // ---- What the board of the command screen, and every leader, tells the places of a side ------------------------------
    struct Command
    {
        enum class Kind : uint8_t
        {
            kAttack,
            kDefend,
            kReinforce,
            kPatrol,
            kHold,
            kPlan, // a new plan, or another place to go for, for men who are out: Issued::Army says who
            kHome, // and those are called back
            kShutGates, // the three only have a Target, their own place
            kOpenGates,
            kRetreat, // the bell: everybody around there comes back and defends it
            kWait, // or stay where they are, for Hours
        };
        Kind What{};
        uint8_t Side{};
        std::string Player; // empty: the side's leader
        uint8_t Target{}, From{};
        uint16_t Count{}; // 0: all who can go
        std::array<uint8_t, 2> Engines{}; // of an attack: rams and trebuchets that go along
        std::string To;   // the account of a player who is one of the side's commanders and leads them himself. Empty: whoever commands them there
        // Men of an ally are called over for good: Side is that ally, From one of its places, Target a place of whoever calls them.
        // Only those who stand around there with nothing to do, and never while somebody comes for that place. Nobody can have
        // an ally train men for him (29/12 23:15)
        bool IsRecruit{};
        War::BattlePlan Plan{}; // of an attack
        uint32_t Route{};       // of a patrol: the route they walk, see SendRoute. 0: the road to Target and back
        uint8_t Spies{};        // of an attack: so many of those who wait at From go ahead of it
        bool WithLeader{};      // of an attack: their leader goes along, when he sits at From
        uint8_t Hours{};        // of somebody who holds a place: only so long, 0 for as long as nobody says anything else
        Kinds Men{};            // just these, when any are said. Count is their sum
        uint32_t Rally{};       // of an attack: they meet the others there first, see GatherAt
        uint32_t Joins{};       // they go after those men who are out and become some of them
        bool IsMuster{}, RoadGuards{}; // everybody goes, see Muster
        double Out{};           // of a kPlan to men who wait at a meeting place: above 0, they storm now
        std::vector<uint32_t> Officers{}; // Officer::Id of those at From who go, each with the men he has. Then Men and Count come from them
    };
    enum class Status : uint8_t // of what somebody told
    {
        kAccepted,
        kChanged, // not the way it was said
        kDone,
        kLost,
    };
    struct Issued
    {
        Command Cmd;
        War::Status Status{};
        std::string Why;
        uint32_t Army{}; // 0 when nobody walks
    };
    // ---- Gates, the bell and the siege camps (WarGates.cpp) ------------------------------------------------------------
    struct Gate // all of a place together
    {
        enum class State : uint8_t
        {
            kOpen,
            kShut,
            kBroken, // as soon as one of them is
        };
        State Is{};
        float Health{1.f}; // 0 to 1, of the weakest that still stands. When none does: how far they are with a new one
        uint32_t Count{};
        bool Rings{}; // the bell
        uint32_t Rams{}, Trebuchets{}; // of those who attack it
    };
    struct GatePiece // one of them
    {
        uint8_t Number{};
        Gate::State Is{};
        float Health{};
        CityGate::Point At;
    };
    enum class Engine : uint8_t
    {
        kRam,
        kTrebuchet,
    };
    static constexpr size_t kEngines = 2; // that can be built
    struct SiegeCamp // just outside of every city, it goes with that
    {
        std::array<uint32_t, 2> Ready{};
        std::optional<Engine> Builds;
        double Seconds{}; // until that's done
        CityGate::Point At;
    };
    struct RungBell
    {
        size_t Place{};
        uint8_t Side{};
    };
    struct Trebuchet // one that's set up outside a place and throws stones into it
    {
        uint32_t Army{};
        size_t Place{};
        uint8_t Side{};
        double Health{1.};
        uint32_t Stones{}; // thrown
        double Next{};     // seconds until the next one
    };
    struct Stone // one that has just been thrown
    {
        uint32_t Army{};
        size_t Place{};
        uint8_t Side{};
    };
    // Nothing where no gate stands in the world
    [[nodiscard]] std::optional<Gate> GateOf(size_t aPlace) const noexcept;
    [[nodiscard]] std::vector<GatePiece> GatesAt(size_t aPlace) const noexcept;
    // Whoever rebuilds: a part of the whole, 0 to 1. False: there's nothing more to do
    bool MendGate(size_t aPlace, size_t aNumber, double aPart) noexcept;
    // At once. False when it can't be done, and why
    bool SetGates(size_t aPlace, bool aIsShut, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool RingRetreat(size_t aPlace, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] std::vector<RungBell> TakeBells() noexcept { return std::exchange(m_rungBells, {}); }
    [[nodiscard]] const std::map<uint32_t, Trebuchet>& GetTrebuchets() const noexcept { return m_trebuchets; } // by army
    [[nodiscard]] std::vector<Stone> TakeStones() noexcept { return std::exchange(m_stones, {}); }
    [[nodiscard]] std::vector<Gates::HouseBlow> TakeRammed() noexcept { return std::exchange(m_rammed, {}); } // for the houses there
    [[nodiscard]] std::vector<Gates::HouseBlow> TakeRolled() noexcept { return m_gates.TakeRolled(); }
    void StrikeTrebuchet(uint32_t aArmy, double aDamage) noexcept; // somebody hacks at it
    [[nodiscard]] std::optional<SiegeCamp> SiegeCampAt(size_t aPlace) const noexcept;
    // Whether a siege workshop there builds that: rams in cities, large towns and at a side's home base, trebuchets in cities
    [[nodiscard]] bool MakesEngine(size_t aPlace, Engine aEngine) const noexcept;
    // Where a side without a city may have a ram built: its home base first, then its large towns
    [[nodiscard]] std::vector<size_t> WorkshopsOf(uint8_t aSide) const noexcept;
    [[nodiscard]] static uint32_t EngineGold(Engine aEngine) noexcept;
    // Its holder pays now
    bool BuildEngine(size_t aPlace, Engine aEngine, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Whether so many can go along from there, and why not
    [[nodiscard]] bool MayTake(uint8_t aSide, size_t aFrom, size_t aTo, const std::array<uint8_t, 2>& acEngines, std::string& aWhyNot) const noexcept;
    void TakeAlong(Army& aArmy, const std::array<uint8_t, 2>& acEngines) noexcept;
    // Places where players see the fight. There GateService counts who hits what
    void SetWatched(std::set<size_t> aPlaces) noexcept { m_battled = std::move(aPlaces); }
    void BringRams(size_t aPlace) noexcept;
    void GiveEngine(size_t aPlace) noexcept { BringBack(aPlace, 0, 1); } // for tests
    [[nodiscard]] Gates& GetGates() noexcept { return m_gates; }
    [[nodiscard]] const Gates& GetGates() const noexcept { return m_gates; }
    [[nodiscard]] std::string WriteGates() const noexcept;
    void ReadGates(const std::string& acText) noexcept;
    // The villagers of a place stay at home, or go to another place of the side, until they're told to work again, the fight there is over or
    // the place has another holder. Guards and soldiers have nothing to do with it (31/12/2026 15:02)
    static constexpr uint8_t kFolkIn = 0xFF, kFolkBack = 0xFE; // like NotifyGates
    struct FolkOrder
    {
        uint8_t Where{}, Side{};
        double Hours{};   // when it was given
        bool HasFought{}; // while they were in there
    };
    bool TellFolk(uint8_t aSide, size_t aPlace, uint8_t aWhere, std::string& aWhy) noexcept;
    [[nodiscard]] const std::map<uint8_t, FolkOrder>& GetFolkOrders() const noexcept { return m_folkOrders; }
    // Single ones, by their number in FolkList.inl: to a spot, into a house, behind somebody (the bird's-eye view)
    struct FolkMan
    {
        uint8_t Does{}, Side{}; // NotifyGates::Man
        float X{}, Y{}, Z{};
        uint32_t After{};
        std::string Door;
        double Seconds{};
    };
    size_t TellMen(uint8_t aSide, const std::vector<uint32_t>& acNumbers, const std::optional<FolkMan>& acOrder, std::string& aWhy) noexcept; // how many. Nothing: back to their day
    [[nodiscard]] const std::map<uint32_t, FolkMan>& GetFolkMen() const noexcept { return m_folkMen; }

    // 0 when it's refused, and why
    uint32_t Issue(const Command& acCommand, std::string& aWhyNot) noexcept;
    struct Attack // one of a side's, for whoever commands it
    {
        uint32_t Army{}; // 0 while they still gather
        uint8_t Side{};
        size_t From{}, Target{};
        uint32_t Men{};
        std::string Leader; // the account of the player who leads them. Empty: one of their own
        uint8_t State{};    // 0 getting ready, 1 marching, 2 fighting, 3 going home
        double Seconds{};   // until they're there
        War::BattlePlan Plan{};
        std::string Word;   // of their commander, when he does something else or has something to say
        double Rests{};     // hours they still wait where they are
        uint32_t Courier{}; // what is on the way to them, by its number. 0: nothing
    };
    [[nodiscard]] std::vector<Attack> PlansOf(uint8_t aSide) const noexcept;
    // Everybody of a side who is out with men, whatever for: where he is this moment and whom he has with him. The numbers are
    // the ones the fights count with, so they drop with every man who falls, seen or not
    struct Commander
    {
        uint32_t Army{};
        uint8_t Side{}, For{}; // whose they are, and for whom they're out
        std::string Leader;    // the account of the player who leads them. Empty: one of their own
        double X{}, Y{};
        size_t Near{BattleRoad::kPlaces}, From{BattleRoad::kPlaces}, To{BattleRoad::kPlaces};
        std::vector<uint8_t> Via; // what is left of the places they were told to go over
        uint32_t Men{}, Sent{}; // now, and when they left
        uint32_t Captains{};    // the commanders among them who are alive
        bool HasLord{};
        Purpose Why{};
        uint8_t State{};  // 0 getting ready, 1 marching, 2 fighting, 3 going home
        double Seconds{}; // until they're there
        double Rests{};   // hours he still waits where he is
    };
    [[nodiscard]] std::vector<Commander> CommandersOf(uint8_t aSide) const noexcept;
    // Somebody leaves the barracks closest to them and rides to where they are. What they were told before holds until he's
    // there, and for good when he's killed. 0 when it's refused, and why. A target is another place to attack
    uint32_t ChangePlan(uint32_t aArmy, std::optional<size_t> aTarget, const BattlePlan& acPlan, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    uint32_t CallHome(uint32_t aArmy, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // The same with a road somebody draws on the map: acPath are the places they go over, up to kMostVia, and at the end where they go
    uint32_t MoveTo(uint32_t aArmy, const std::vector<uint8_t>& acPath, const std::string& acPlayer, std::string& aWhyNot, std::optional<BattlePlan::On> aTakes = std::nullopt) noexcept;
    // Whether men of a side can walk like that from a place, and how many seconds it takes them. Below 0: there's no road
    [[nodiscard]] bool CheckPath(uint8_t aSide, size_t aFrom, const std::vector<uint8_t>& acPath, std::string& aWhyNot) const noexcept;
    [[nodiscard]] double PathSeconds(size_t aFrom, const std::vector<uint8_t>& acPath) const noexcept;
    // Of the places an army goes over, those it hasn't come by yet
    [[nodiscard]] static std::vector<uint8_t> ViaLeft(const Army& acArmy) noexcept;
    // What a commander in the field lets his own leader know, by the one bird he has: where he is, what he faces, and one
    // thing he asks for. Whoever sits at the side's table answers, or its leader does. The answer rides with a courier
    struct Missive
    {
        enum class Ask : uint8_t
        {
            kNothing, // only where he is
            kReinforcements,
            kRetreat, // only who has lost half his men and holds nothing may ask for it
            kNewPlan,
            kWords,
            kCarriage, // he has captives and wants a prisoner carriage to where he stands
            kRescue,   // he is held himself and wants to be freed
        };
        enum class State : uint8_t
        {
            kFlying,
            kWaits, // for an answer
            kGranted,
            kRefused,
            kKilled, // the bird, on its way
        };
        uint32_t Id{}, Army{};
        uint8_t Side{};
        std::string From; // the account of a player who commands. Empty: one of their own
        double X{}, Y{}, Z{}, ToX{}, ToY{}, ToZ{}; // where he let it go, and where his leader sits
        size_t Near{BattleRoad::kPlaces}, Target{BattleRoad::kPlaces};
        uint32_t Men{}, Lost{}, Taken{}; // flags of the place that are theirs
        uint8_t Foe{Flagpole::kNobody};
        uint32_t Foes{};
        Ask What{};
        int Kind{-1}; // of the soldiers he wants, -1: any
        uint32_t Count{};
        std::string Text;
        State Is{};
        double Seconds{}; // flying: until it's there. Then: since it is
        std::string Answer;
        bool Dies{};
        double All{};   // seconds of the whole way
        std::string By; // the player who shot it
    };
    [[nodiscard]] std::vector<Missive> ReportsOf(uint8_t aSide) const noexcept;
    [[nodiscard]] const std::vector<Missive>& GetReports() const noexcept { return m_reports; }
    // This player has hit it with an arrow: what it carried never arrives, and he has to wait for a new one. False when it isn't in the air
    bool ShootBird(uint32_t aReport, const std::string& acPlayer) noexcept;
    // Test only: a bird from this place to whoever rules the side, that asks for nothing. 0 when they have no seat
    uint32_t TryBird(uint8_t aSide, size_t aFrom) noexcept;
    // So many men from that place, or from where the leader would take them. For one who wants to fall back: he's called home
    bool Grant(uint32_t aReport, uint32_t aCount, std::optional<size_t> aFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool Refuse(uint32_t aReport, const std::string& acPlayer) noexcept;
    // A player who commands sends his own. 0 when he can't, and why
    uint32_t SendBird(uint8_t aSide, const std::string& acAccount, Missive::Ask aAsk, int aKind, uint32_t aCount, const std::string& acText, std::string& aWhyNot) noexcept;
    struct Bird
    {
        uint8_t State{};  // 0 he has it, 1 it's away, 2 it's dead and a new one is on its way to him
        double Seconds{}; // until he has one again
    };
    [[nodiscard]] Bird BirdOf(uint8_t aSide, const std::string& acAccount) const noexcept;
    // Held players (GetHeld) who are free since somebody asked last: their jail or mine has fallen to their own side or a friend of
    // it, or their leader has paid for them. Whoever keeps them locked up lets them go
    struct Freed
    {
        std::string Account;
        bool IsRansomed{};
    };
    [[nodiscard]] std::vector<Freed> TakeFreed() noexcept { return std::exchange(m_freed, {}); }
    // A prisoner carriage that a leader has granted
    struct CarriageCall
    {
        uint8_t Side{};
        double X{}, Y{};
        size_t Near{BattleRoad::kPlaces};
        uint32_t Count{}; // captives it should take
        std::string For;  // the player who asked. Empty: a commander of their own
        uint32_t Army{};
        size_t City{BattleRoad::kPlaces}; // the city it was made in and drives from
        uint32_t Trip{};                  // one that is on the road already, 0: none
        size_t To{BattleRoad::kPlaces};   // the city whose jail house it's sent to, kPlaces: to X and Y
    };
    // A prison carriage is made in a city and drives from there to where it's wanted (1/1/2027). WarCarriage.cpp
    struct Wagons
    {
        uint8_t Side{};
        uint32_t Ready{};
        double Seconds{};
        bool IsMaking{};
        std::vector<CarriageCall> Waiting; // sent as soon as one is done
    };
    bool MakeCarriage(size_t aCity, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // The closest of the side's cities sends one, and makes one first when it has none
    bool OrderCarriage(CarriageCall aCall, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] const std::map<size_t, Wagons>& GetWagons() const noexcept { return m_wagons; }
    // "you can select it, choose it to go to the jail house of each city": one that waits in aFrom, or with aTrip one on the road
    bool SendCarriageTo(uint8_t aSide, size_t aFrom, uint32_t aTrip, size_t aTo, std::string& aWhyNot) noexcept;
    // A carriage that drove somewhere stays there, ready to be sent again
    void CarriageHome(uint8_t aSide, size_t aCity) noexcept;
    // One that was sent and couldn't set out: it stays in its city, nobody waits for it, and everybody hears
    void CarriageStays(const CarriageCall& acCall) noexcept;
    // Their commander waits where he is until it's there
    void AwaitCarriage(uint32_t aArmy, double aSeconds) noexcept;
    [[nodiscard]] std::vector<CarriageCall> TakeCarriageCalls() noexcept { return std::exchange(m_carriageCalls, {}); }
    struct Rider // somebody on the way with what was told
    {
        uint32_t Order{};
        uint8_t Side{};
        size_t From{}, To{};
        uint32_t Army{};  // the men he's after, 0: he rides to a place
        double X{}, Y{};  // where he was seen last. Where he set out when nobody has
        double Seconds{}; // until he's there at the latest
    };
    [[nodiscard]] std::vector<Rider> RidersOf(uint8_t aSide) const noexcept;
    // Commanders and players who ask each other (WarAsks.cpp)
    friend struct WarAsks;
    [[nodiscard]] WarAsks& Asks() noexcept { return m_asks; }
    void SetRiderAt(uint32_t aOrder, double aX, double aY) noexcept;
    // A whole plan at once. Between the two, what goes to the same receiver rides with one courier: the commander at a place, the
    // commander of men who are out, or the leader of an allied side (for all his men, wherever they come from). If he's killed,
    // all he carried is lost. Both in the same second: an open one is closed at the next tick
    struct Sent
    {
        uint32_t Rider{};                  // his number: the Order of his Rider in RidersOf, and the first of the orders he carries
        std::string To;                    // who gets it
        uint8_t Side{};                    // the receiver's
        size_t Place{BattleRoad::kPlaces}; // where he rides to
        double Seconds{};                  // until he's there at the latest
        uint32_t Orders{};                 // how many he carries
    };
    void BeginBatch(uint8_t aSide, const std::string& acPlayer) noexcept;
    std::vector<Sent> EndBatch() noexcept;
    // The allied sides that have somebody at that side's table right now: what is asked of them needs no courier. Once a second
    void SetAtTable(uint8_t aSide, std::vector<uint8_t> aAllies) noexcept;
    // What a courier carries besides the order he is known by
    [[nodiscard]] std::vector<uint32_t> CarriedBy(uint32_t aRider) const noexcept;
    // Where men are who are out, for whoever looks for them. Nothing when they are no more
    [[nodiscard]] std::optional<BattleRoad::Place> WhereIs(uint32_t aArmy) const noexcept;
    [[nodiscard]] static const BattleRoad* ClimbOf(const Army& acArmy) noexcept; // the footpath to a watchtower they are on just now, or nothing
    struct Detour // where no road goes from here to there, over a second one
    {
        const BattleRoad* pRoad{};
        size_t From{BattleRoad::kPlaces}, Via{BattleRoad::kPlaces}, To{BattleRoad::kPlaces};
        double Way{-1.}; // so far on it, that spot
    };
    // From a road close to aX and aY to a spot beside another road, or to a place
    [[nodiscard]] std::optional<Detour> Over(uint8_t aSide, double aX, double aY, double aToX, double aToY, double aReach, size_t aGoal = BattleRoad::kPlaces) const noexcept;
    // The hours in which those who hide from the day don't go out
    [[nodiscard]] bool IsDaylight() const noexcept;
    [[nodiscard]] double GetClock() const noexcept { return m_clock; }
    // Somebody comes for one of its places, or fights there
    [[nodiscard]] bool IsUnderAttack(uint8_t aSide) const noexcept;
    // What an ally can call over from a place: the men who may leave there, those of it who are on patrol (they can be had
    // when they're back), and why nobody can be taken. Empty: they can
    struct Reserve
    {
        uint32_t Idle{}, Patrol{};
        std::string WhyNot;
    };
    [[nodiscard]] Reserve ReserveAt(uint8_t aPlace) const noexcept;
    // The most soldiers that ever wait at a place, by how big it is. Its own guards don't count
    [[nodiscard]] uint32_t MostMenAt(uint8_t aPlace) const noexcept;
    // Players who have signed up to take orders for a side, by account. One side each
    void SetCommander(uint8_t aSide, const std::string& acAccount, bool aIsOne) noexcept;
    [[nodiscard]] std::vector<std::string> PlayerCommanders(uint8_t aSide) const noexcept;
    [[nodiscard]] const std::map<std::string, uint8_t>& GetCommanders() const noexcept { return m_commands; }
    // Players in an enemy's jail or mine, and how many captives a player has on the rope. PrisonService says so once a second
    struct HeldPlayer
    {
        std::string Account; // small letters
        size_t Place{};      // the city whose jail or mine it is
        bool IsMine{};
        uint8_t Holder{}, Side{0xFF}; // their own side, 0xFF when they command nobody
        double Left{};                // seconds until they go free anyway
    };
    void SetHeld(std::vector<HeldPlayer> aHeld) noexcept { m_heldPlayers = std::move(aHeld); }
    [[nodiscard]] const std::vector<HeldPlayer>& GetHeld() const noexcept { return m_heldPlayers; }
    [[nodiscard]] std::optional<HeldPlayer> HeldAt(const std::string& acAccount) const noexcept
    {
        const auto it = std::find_if(m_heldPlayers.begin(), m_heldPlayers.end(), [&](const HeldPlayer& acOne) { return acOne.Account == acAccount; });
        return it == m_heldPlayers.end() ? std::nullopt : std::optional(*it);
    }
    void SetBound(std::map<std::string, uint32_t> aBound) noexcept { m_boundBy = std::move(aBound); }
    [[nodiscard]] uint32_t BoundBy(const std::string& acAccount) const noexcept
    {
        const auto it = m_boundBy.find(acAccount);
        return it == m_boundBy.end() ? 0 : it->second;
    }
    // Those of them who play right now, and where they are under the sky. Once a second
    void SetPresent(std::map<std::string, BattleRoad::Place> aWho) noexcept { m_present = std::move(aWho); }
    struct Callout // so many of those around a player fall in with him, now
    {
        std::string Who;
        uint32_t Men{};
    };
    [[nodiscard]] std::vector<Callout> TakeCallouts() noexcept { return std::exchange(m_callouts, {}); }
    struct Courier // tells an army that it's needed at home
    {
        uint32_t Army{};
        size_t Town{};
        double In{}; // seconds until he's there
    };
    [[nodiscard]] const std::vector<Courier>& GetCouriers() const noexcept { return m_couriers; }
    // He was killed on the way
    void LoseCourier(uint32_t aArmy, size_t aTown) noexcept
    {
        if (std::erase_if(m_couriers, [&](const Courier& acCourier) { return acCourier.Army == aArmy && acCourier.Town == aTown; }))
            m_news.push_back(std::string("the courier from ") + NameOf(aTown) + " was killed, their army doesn't hear of it");
    }
    struct Wish // what a leader has on his mind
    {
        enum class Kind : uint8_t
        {
            kHold, // somebody comes for it
            kTake,
            kGold, // Place is kPlaces
        };
        Kind What{};
        size_t Place{BattleRoad::kPlaces};
    };
    // The most pressing first (Strategy.cpp)
    [[nodiscard]] std::vector<Wish> WishesOf(uint8_t aSide) const noexcept;
    struct Round // men who were told to walk the road from one place to another and back, or around where they are
    {
        uint32_t Order{};
        uint8_t Side{};
        size_t From{}, To{};
        uint32_t Men{};
        bool StaysHome{}; // turns around where the land of the others begins
        uint32_t Route{}; // they walk that one
        BattleSide::Mix Mix{}; // what they are, all 0: as it comes
        uint32_t Squad{};
    };
    [[nodiscard]] std::vector<Round> TakeRounds() noexcept { return std::exchange(m_rounds, {}); }
    // Men who walk a route of several stops, lap after lap, until they're told to stop, are wiped out, or From is lost. Laid by a
    // player at the table or by their leader. The order rides with a courier like every other
    struct Route
    {
        struct Stop
        {
            size_t Place{}, To{}; // a place when both are the same. Otherwise a point on the road between the two,
            double Part{};        // so far along it from Place, 0 to 1. Of a place, 1: once around it, see BattleRoad::Around
            double Hours{};       // they stay there so long each time, in hours of the game. All stops together up to kMostRest
            uint32_t Spur{};      // the lookout place they go up to from there (BattleRoad::Spur), and one more
        };
        enum class State : uint8_t
        {
            kWalks,
            kFights,
            kRests, // at a stop, or still at home
            kHome,  // told to stop: on the way home
        };
        uint32_t Id{};
        uint8_t Side{};
        std::string By;        // the account of who laid it. Empty: the leader
        std::string Commander; // the account of a player who walks with them. Empty: one of theirs
        std::string Leader;    // his name
        size_t From{};
        std::vector<Stop> Stops; // 1 to 12, From isn't one of them
        bool IsRound{};          // from the last stop straight home and again. Otherwise back the same way
        uint32_t Men{}, Most{}, Laps{}; // now, sent, and how often they were round
        float X{}, Y{};
        size_t Next{};    // the stop they walk to, in Stops. Stops.size(): home
        double Seconds{}; // until they're there
        State Is{};
        std::string Why;      // the leader's reason
        uint32_t Version{};   // counts up with every change of the stops
        uint32_t Squad{};     // it belongs to that one, and nobody sees it as a route
    };
    [[nodiscard]] std::vector<Route> RoutesOf(uint8_t aSide) const noexcept;
    // Reads Side, From, Commander, Stops, IsRound, Most and Why. The men leave when the courier is at From
    bool SendRoute(const Route& acRoute, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Other stops: they come home the way they went and set out again. More men than now: the others follow from From
    bool ChangeRoute(uint32_t aId, std::vector<Route::Stop> aStops, bool aIsRound, uint32_t aMen, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // They walk home and have nothing to do again
    bool EndRoute(uint32_t aId, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // For those who walk it
    [[nodiscard]] const Route* RouteOf(uint32_t aId) const noexcept;
    // What a group was told, from another place: for men who are out already. False: no way from there
    bool Redirect(uint32_t aSquad, size_t aFrom, Route& aPlan) const noexcept;
    void SetStops(uint32_t aRoute, const std::vector<Route::Stop>& acStops, bool aIsRound) noexcept; // they have turned to those
    void SetRouteAt(uint32_t aId, uint32_t aMen, float aX, float aY, size_t aNext, double aSeconds, uint32_t aLaps, Route::State aIs, bool aIsFirst) noexcept;
    [[nodiscard]] bool CheckRoute(uint8_t aSide, size_t aFrom, const std::vector<Route::Stop>& acStops, bool aIsRound, std::string& aWhyNot) const noexcept;
    struct Dispatch // somebody rides with what was told, from where their ruler sits to where the commander is who gets it
    {
        uint32_t Order{};
        uint8_t Side{};
        size_t From{}, To{};
        uint32_t Army{}; // he's after men who are out, on the road to where they go. 0: to the place
        double Way{};    // so far on that road he is already
    };
    [[nodiscard]] std::vector<Dispatch> TakeDispatches() noexcept { return std::exchange(m_dispatches, {}); }
    // He's there, and the commander does it now. Or he's dead, and nobody ever hears of it
    void Deliver(uint32_t aOrder, bool aIsThere) noexcept;
    // Whether somebody is on the way with it
    [[nodiscard]] bool IsRiding(uint32_t aOrder) const noexcept { return m_riding.count(aOrder) != 0; }
    struct Word // what a player who commands is told, in his own game
    {
        std::string To, Text;
    };
    [[nodiscard]] std::vector<Word> TakeWords() noexcept { return std::exchange(m_words, {}); }
    struct Briefing // commanders who meet before they march: what they say, for whoever stands close enough to hear it
    {
        uint8_t Side{};
        size_t Place{}, Goal{};
        std::vector<std::string> Lines;
    };
    [[nodiscard]] std::vector<Briefing> TakeBriefings() noexcept { return std::exchange(m_briefings, {}); }
    struct Aimed // an attack a leader has decided on and that isn't on its way yet
    {
        uint8_t Side{};
        size_t Goal{}, From{};
        uint32_t Men{};
        double Seconds{-1.}; // until they set out. Below 0: when the others are there
    };
    [[nodiscard]] std::vector<Aimed> GetAims() const noexcept;
    // Where a place lies, as far as anybody stands there
    [[nodiscard]] static std::optional<BattleGround::Point> MiddleOf(size_t aPlace) noexcept;

    // One of several ways to a place. Each comes in somewhere else (WarWays.cpp)
    struct Approach
    {
        std::vector<uint8_t> Via; // none: the usual road
        double Length{}, Seconds{};
        uint8_t Gate{};           // the number of the gate it comes to, or kOpenSide and one of eight sides
        double Danger{};          // 0 to 1: enemies beside the road
        double Seen{};            // 0 to 1: how surely they know of it beforehand
        double Held{};            // so many wait where it comes in
        double Score{};           // the higher the better
        bool IsUsual{}, IsShut{}, IsBroken{};
    };
    static constexpr uint8_t kOpenSide = 200, kNoSide = 255;
    static constexpr size_t kMostWays = 5;
    [[nodiscard]] static uint8_t EntranceOf(const BattleRoad& acRoad, size_t aGoal) noexcept;
    [[nodiscard]] static std::string EntranceName(size_t aPlace, uint8_t aEntrance);
    [[nodiscard]] static std::string OverText(const std::vector<uint8_t>& acVia, size_t aTo); // " over A and B to the north gate", nothing for the usual road
    [[nodiscard]] std::vector<Approach> WaysTo(uint8_t aSide, size_t aFrom, size_t aGoal, uint32_t aMen) const noexcept; // the best one first
    [[nodiscard]] std::optional<Approach> PickWay(uint8_t aSide, size_t aFrom, size_t aGoal, uint32_t aMen) noexcept;
    // One group of them is back, with so many. 0: nobody is
    void EndRound(uint32_t aOrder, uint8_t aSide, size_t aFrom, uint32_t aMen, uint32_t aSquad = 0) noexcept;
    [[nodiscard]] const std::map<uint32_t, Issued>& GetIssued() const noexcept { return m_issued; }
    bool Give(uint8_t aFrom, uint8_t aTo, double aGold) noexcept;
    // Of shield, sword, greatsword, bow, mage, elite, healer and the two special ones of the side, who steps out at a place from now on.
    // Only whom they can train and no more of each than WarBalance::kMost, all 0: as it comes. Whoever stands there stays what he is
    bool SetMix(uint8_t aSide, uint8_t aPlace, std::span<const uint8_t> aWeights) noexcept;
    [[nodiscard]] BattleSide::Mix MixAt(uint8_t aSide, size_t aPlace) const noexcept;
    // Who stands there really, in parts of a hundred, and as heads
    [[nodiscard]] BattleSide::Mix StockAt(size_t aPlace) const noexcept;
    // "the Jarl of Whiterun", for the news
    [[nodiscard]] static std::string TitleOf(uint8_t aSide) noexcept;
    using Heads = std::array<uint16_t, std::tuple_size_v<BattleSide::Mix>>;
    [[nodiscard]] Heads MenByKind(uint8_t aSide, uint8_t aPlace) const noexcept;
    // Gold for one of that kind (0 to 8 as above) in the gear that side has now. 0: they have none
    [[nodiscard]] double PriceOfKind(uint8_t aSide, uint8_t aKind) const noexcept;
    // Those who storm a place for one side or stand by it, or the men of the place itself. For who gets a body in a fight that is seen
    [[nodiscard]] BattleSide::Mix MixOf(uint8_t aSide, size_t aPlace, bool aAttacks) const noexcept;
    // Archers and those on horses only come out of an archery range: in every city, large town and home base, as long as somebody can come out there
    [[nodiscard]] bool HasRange(size_t aPlace) const noexcept;
    [[nodiscard]] bool HasAnyRange(uint8_t aSide) const noexcept;
    [[nodiscard]] BattleSide::Mix TrainsAt(uint8_t aSide, size_t aPlace) const noexcept; // who comes out there next, all 0: the usual ones
    // Their own leader has more men trained than come out by themselves, with his own gold and where there's room, his seat first.
    // aKind 0 to 8 as in SetMix: all of that kind, -1: what the place trains anyway. They are paid at once
    // and come out one after the other, on top of the usual ones. False with the reason when not one can be had; true with a
    // reason when it's fewer than asked
    // aAt: only there
    bool TrainMore(uint8_t aSide, int aKind, uint32_t aCount, std::string& aWhyNot, size_t aAt = BattleRoad::kPlaces) noexcept;
    [[nodiscard]] uint32_t MoreDue(uint8_t aSide) const noexcept; // paid, not out yet
    // A leader has agreed to have mostly that kind trained there. It holds for three days, unless somebody comes for the place
    bool WishMix(uint8_t aSide, size_t aPlace, int aKind, std::string& aWhyNot) noexcept;

    // What a leader feels, because all who are loyal to him do. The Dragonborn has his own head
    struct Heart
    {
        double Fear{}, Revenge{}, Trust{}; // 0 to 100
        uint32_t Losses{};                 // of their own in ten days
        std::optional<size_t> Wants;       // the place they most want back
        std::optional<size_t> Weak;        // of their own, where the people are against them
        double At{};                       // m_hours when it was told
    };
    void SetHeart(uint8_t aSide, Heart aHeart) noexcept;
    [[nodiscard]] const Heart* HeartOf(uint8_t aSide) const noexcept; // nullptr when nobody has said anything for two days
    [[nodiscard]] const char* MoodOf(uint8_t aSide) const noexcept;   // bold, careful, desperate or vengeful
    struct Decision // the weightiest thing a leader is about
    {
        uint8_t Side{};
        const char* cpWhat{}; // attack, gather, council, reinforce, recruit or defend
        size_t Target{BattleRoad::kPlaces}, From{BattleRoad::kPlaces};
        uint32_t Men{};
        double Seconds{-1.}; // until it starts, or until they're there. Below 0: nobody knows
    };
    [[nodiscard]] std::vector<Decision> GetDecisions() const noexcept;
    // Somebody at aTo has been told to bring men from aFrom: a courier rides there from where he stands, and whoever can be spared
    // comes over. 0 when it can't be done, otherwise the number of the order
    uint32_t Fetch(size_t aTo, size_t aFrom, std::string& aWhyNot) noexcept;
    // One side asks an ally's leader for it. He says yes when nobody comes for him and his chest stays full enough, for at most
    // kAskMost at a time, and pays himself. aAnswer is what he says. A side that a player leads isn't asked this way
    static constexpr uint32_t kAskMost = 30;
    bool AskTraining(uint8_t aAsker, uint8_t aAlly, int aKind, uint32_t aCount, std::string& aAnswer) noexcept;
    struct Next
    {
        double seconds{-1.}; // below 0: nobody is in the making
        double done{};       // how far along the next one is, 0 to 1
        bool broke{};        // the chest can't pay for him
        uint8_t kind{};      // BattleSide::Kind, the most common one of the mix
    };
    [[nodiscard]] Next NextOf(uint8_t aSide, uint8_t aPlace) const noexcept;
    // 1/1/2027: a side that a player runs trains by itself only while it is in a raid, and then only what was put on repeat
    // at a barracks, or anything at all without end when its "endless" button is on. What is paid for by hand always comes out
    [[nodiscard]] bool IsRaiding(uint8_t aSide) const noexcept;
    [[nodiscard]] bool IsEndless(uint8_t aSide) const noexcept { return m_endless.count(aSide) != 0; }
    void SetEndless(uint8_t aSide, bool aIsOn, const std::string& acPlayer) noexcept;
    [[nodiscard]] bool TrainsByItself(uint8_t aSide, size_t aPlace) const noexcept;
    struct Coming
    {
        uint32_t Men{};   // paid for and not out yet
        uint8_t Kind{};   // of WarMix
        double Seconds{}; // until the next of them
        double Done{};    // how far along he is, 0 to 1
    };
    [[nodiscard]] Coming ComingAt(uint8_t aSide, uint8_t aPlace) const noexcept;
    [[nodiscard]] uint32_t MadeAt(size_t aPlace) const noexcept; // see Post::Made
    // How much more or less than the usual lot such a mix costs
    [[nodiscard]] double PriceFactor(uint8_t aSide, const BattleSide::Mix& acMix) const noexcept;
    // Who fights at a place or on one side of a field, by whose they are and what they are
    struct Troop
    {
        uint8_t For{}, Side{}, Gear{};
        WarMix::Men Men{};
        double Led{1.}; // so much better they fight with their leader there
        bool IsHome{};
    };
    [[nodiscard]] std::vector<Troop> TroopsAt(size_t aPlace) const noexcept;
    // One of them against all the others, as Struggle takes it, and what he's worth beside how many there are (WarMix.h)
    [[nodiscard]] static double StrengthOf(const std::vector<Troop>& acTroops, uint8_t aFor) noexcept;
    [[nodiscard]] static double WorthOf(const std::vector<Troop>& acTroops, uint8_t aFor) noexcept;
    // The men of a place, against those or against anybody
    [[nodiscard]] double WorthAt(size_t aPlace, bool aAttacks = false, const WarMix::Men& acFoes = {}) const noexcept;
    [[nodiscard]] double WorthOf(const Army& acArmy, bool aAttacks, const WarMix::Men& acFoes = {}) const noexcept;
    // Those two are for one man. All of them together, against each other: with whoever comes to help when the bell rings
    [[nodiscard]] double ForceOf(const Army& acArmy) const noexcept;
    [[nodiscard]] double ForceAt(size_t aPlace) const noexcept;
    [[nodiscard]] uint16_t CommandersAt(uint8_t aSide, uint8_t aPlace) const noexcept;
    bool Appoint(uint8_t aSide, uint8_t aPlace, std::string& aWhyNot) noexcept;
    // Commanders of those who wait at one of BattleMuster::All() were killed
    void LoseCommanders(size_t aPost, const std::vector<uint32_t>& acPlatoons) noexcept;
    void SetPaused(uint8_t aSide, uint8_t aPlace, bool aIsPaused) noexcept;
    // What a barracks trains over and over, because somebody said so (WarQueue.cpp)
    struct AutoQueue
    {
        uint8_t Side{};
        Kinds Men{};  // in one round
        Kinds Done{}; // of this one
    };
    [[nodiscard]] const AutoQueue* QueueOf(uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] bool MayQueue(uint8_t aSide, size_t aPlace, size_t aKind) const noexcept;
    [[nodiscard]] int NextInQueue(uint8_t aSide, size_t aPlace) const noexcept;
    // Without anybody in acMen they stop, aIsUsual = the mix of their side again. At how many places it is so now
    uint32_t SetQueue(uint8_t aSide, const std::vector<size_t>& acPlaces, const Kinds& acMen, bool aIsUsual, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Gold the barracks leave in the chest
    struct Saving
    {
        double Gold{};
        double Until{}; // the hour it ends, 0 = when somebody says so
        bool IsThere{}; // and they were told
    };
    void SaveUp(uint8_t aSide, double aGold) noexcept; // 0 = no more of it
    [[nodiscard]] const Saving* SavingOf(uint8_t aSide) const noexcept;
    [[nodiscard]] double SavesOf(uint8_t aSide) const noexcept { return SavingOf(aSide) ? SavingOf(aSide)->Gold : 0.; }
    // For something a player asked for. If the chest doesn't hold it, they save up for it
    [[nodiscard]] bool CanPay(uint8_t aSide, double aGold) const noexcept;
    [[nodiscard]] std::string WhoStays(uint8_t aSide, size_t aPlace) const noexcept; // why nobody can leave there
    [[nodiscard]] bool IsPaused(size_t aPlace) const noexcept { return IsSet(m_paused, aPlace); }
    // Those who wait there stay, whatever their leader thinks of
    [[nodiscard]] bool IsHeld(size_t aPlace) const noexcept { return IsSet(m_held, aPlace); }
    // So many of the men there have to be commanders, they count among them
    [[nodiscard]] uint16_t CommandersNeeded(uint8_t aSide, uint8_t aPlace) const noexcept;

    War() noexcept;

    void SetRules(const Rules& acRules) noexcept;
    [[nodiscard]] const Rules& GetRules() const noexcept { return m_rules; }

    [[nodiscard]] const std::vector<City>& GetCities() const noexcept { return m_cities; }
    // A city, or any other place where people live. The camps have none
    [[nodiscard]] City& At(size_t aCity) noexcept { return *TownAt(aCity); }
    [[nodiscard]] const City& At(size_t aCity) const noexcept { return *TownAt(aCity); }
    // Those that are fought for in front of players right now. What happens there is told by SetLeft, SetFlags and Conclude
    void SetSeen(std::set<size_t> aPlaces) noexcept { m_seen = std::move(aPlaces); }
    [[nodiscard]] const std::vector<Camp>& GetCamps() const noexcept { return m_camps; }
    // Somebody else has it than those who live there
    [[nodiscard]] bool IsTaken(size_t aCity) const noexcept;
    void SetOwner(size_t aCity, uint8_t aSide) noexcept;
    [[nodiscard]] size_t CountCities(uint8_t aSide) const noexcept;
    // With barracks a village belongs to whoever took it, whoever has the city. Without them it goes with that
    [[nodiscard]] bool HasVillages() const noexcept { return m_rules.Posts.IsOn; }
    [[nodiscard]] size_t CountVillages(uint8_t aSide) const noexcept;
    // Every city, and every village that can be taken, by its place on the map of BattleRoad
    [[nodiscard]] std::vector<size_t> Towns() const noexcept;
    [[nodiscard]] City* TownAt(size_t aPlace) noexcept;
    [[nodiscard]] const City* TownAt(size_t aPlace) const noexcept { return const_cast<War*>(this)->TownAt(aPlace); }
    // Whose it is on the first day
    [[nodiscard]] static uint8_t FirstOwnerOf(size_t aTown) noexcept;
    // The city whose land it's on
    [[nodiscard]] static size_t CityOf(size_t aTown) noexcept;
    // Neither a city nor a village nor a camp: nobody trains any more until they get one back
    [[nodiscard]] bool IsBeaten(uint8_t aSide) const noexcept { return !m_camps[aSide].IsStanding && !CountCities(aSide) && !CountVillages(aSide); }
    // Beyond those it had at the start
    [[nodiscard]] size_t CountWon(uint8_t aSide) const noexcept;
    // For the server window
    void SetFighters(uint8_t aSide, double aFighters) noexcept;
    // Fighters who are at home: all of a side, those of one place with the villages around it, and those who wait at one of BattleMuster::All()
    [[nodiscard]] double ReadyOf(uint8_t aSide) const noexcept;
    [[nodiscard]] double ReadyAt(size_t aPlace) const noexcept;
    [[nodiscard]] double ReadyIn(size_t aPost) const noexcept { return m_posts[aPost].Ready; }
    // So many of them are gone. From that place first, then from wherever there are any
    void Spend(uint8_t aSide, double aCount, size_t aPlace = BattleRoad::kPlaces) noexcept;
    // Killed in front of somebody while they waited there
    void Lose(size_t aPost, uint32_t aCount) noexcept { m_posts[aPost].Ready = std::max(0., m_posts[aPost].Ready - aCount); }
    // Besides those from the barracks, whoever else counts as a defender of the town of that post stands there too
    [[nodiscard]] uint32_t ExtrasAt(size_t aPost) const noexcept;
    [[nodiscard]] uint32_t GuardsIn(size_t aPost) const noexcept; // of those the place's own
    // Somebody of those who wait there was killed
    void LoseAt(size_t aPost, uint32_t aCount) noexcept;
    // For the server window
    void SetWaiting(size_t aPost, double aCount) noexcept { m_posts[aPost].Ready = std::clamp(aCount, 0., static_cast<double>(m_rules.Posts.Most)); }
    // Whose place that is now, if anybody's
    [[nodiscard]] std::optional<uint8_t> HolderOf(size_t aPlace) const noexcept;
    // How many come out there each time, and the doors they use one after the other
    [[nodiscard]] uint32_t BarracksOf(size_t aPost) const noexcept;
    [[nodiscard]] std::vector<BattleMuster::Door> DoorsOf(size_t aPost) const noexcept;
    // Somebody has put up a barracks. The number keeps the same one from counting twice
    void Build(uint32_t aNumber, const BattleMuster::Door& acDoor) noexcept;
    // Who comes out at one place in a minute, as long as there's gold
    [[nodiscard]] double PerMinute(size_t aPlace) const noexcept;
    // Gold in an hour that a side has at least, from home. With barracks only those without a city get any, as much as their soldiers need
    [[nodiscard]] bool HasLost(uint8_t aSide, size_t aPlace) const noexcept { return m_lost.count({aSide, aPlace}) != 0; } // it was theirs, and they want it back
    [[nodiscard]] double NeedsHelp(uint8_t aSide) const noexcept; // 1 with a few places, less with every one more: how much of the help from home they get
    [[nodiscard]] double HomeGold(uint8_t aSide) const noexcept;
    [[nodiscard]] double LandlessGold() const noexcept; // an hour of the game, what whoever has no city gets on top
    // Cities a side fights for now, or is on the way to
    [[nodiscard]] uint32_t RaidsOf(uint8_t aSide) const noexcept;
    // What there is to take, from what a band can overrun to what decides a war. A side without a city works its way up: farms, mines
    // and villages for the gold, then towns, then a city (30/12 12:06)
    enum class Size : uint8_t
    {
        kSmall,
        kTown,
        kCity,
    };
    [[nodiscard]] static Size SizeOf(size_t aPlace) noexcept;
    [[nodiscard]] bool HasCity(uint8_t aSide) const noexcept;
    [[nodiscard]] Size ReachesFor(uint8_t aSide) const noexcept;
    [[nodiscard]] bool IsCalm(uint8_t aSide) const noexcept; // keeps the peace by itself: as long as they have a city
    [[nodiscard]] bool IsBarred(uint8_t aSide, uint8_t aOwner, size_t aPlace) const noexcept; // peace keeps them from it
    [[nodiscard]] std::vector<SetOff> TakeSetOffs() noexcept { return std::exchange(m_setOffs, {}); }
    // Villages that were stormed where nobody saw it, and whether they fell
    [[nodiscard]] std::vector<std::pair<size_t, bool>> TakeStormed() noexcept { return std::exchange(m_stormed, {}); }
    void SetMeans(uint8_t aSide, double aSpeed, int32_t aExtra, double aBetter) noexcept;
    // What time of the day it is and how much faster it goes by than a real one. Some only walk at night
    void SetClock(double aHour, double aTimeScale) noexcept;
    // They're under cover and wait for the night
    [[nodiscard]] bool IsHiding(const Army& acArmy) const noexcept;
    // All of them go back to where they came from, and nobody has fought
    void CallOff() noexcept;
    [[nodiscard]] Treasury& GetTreasury() noexcept { return m_treasury; }
    [[nodiscard]] const Treasury& GetTreasury() const noexcept { return m_treasury; }
    // Where the ruler of a side sits and its war chest stands: the city it had first, or else its largest. Its camp when it has none, and kPlaces without that
    [[nodiscard]] size_t SeatOf(uint8_t aSide) const noexcept;
    // Gold in an hour, from one city or from all of a side
    [[nodiscard]] double TaxOf(size_t aTown) const noexcept { return m_treasury.TaxOf(TillOf(aTown), IsTaken(aTown)); }
    // What a place brings its owner in a real minute, counted as the treasury is paid (the War Table shows it)
    [[nodiscard]] double GoldPerMinute(size_t aPlace) const noexcept
    {
        const auto cHolder = HolderOf(aPlace);
        if (!cHolder || !TownAt(aPlace) || IsStormed(aPlace))
            return 0.;
        return (TaxOf(aPlace) + m_captives.EarnAt(aPlace)) * (HomeGold(*cHolder) > 0. ? m_rules.Money.SmallTimes : 1.) * m_rules.Trains * m_camps[*cHolder].Speed * m_timeScale / 60.;
    }
    // Who can pay there
    // Who lives in every place right now, and who would when nobody was dead. Whoever pays taxes and what every screen says comes from here
    void SetPeople(std::vector<uint32_t> aLiving, std::vector<uint32_t> aAll) noexcept;
    [[nodiscard]] uint32_t PeopleMost(size_t aPlace) const noexcept;
    // The soldiers who stand there for whoever has it, as every screen says it. In a battle with players those who are left in it
    [[nodiscard]] uint32_t MenAt(size_t aPlace) const noexcept;
    void SetWatched(std::map<size_t, uint32_t> aLeft) noexcept { m_watched = std::move(aLeft); }
    [[nodiscard]] uint32_t PeopleOf(size_t aTown) const noexcept { return m_treasury.At(TillOf(aTown)).People; }
    [[nodiscard]] double TaxesOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::vector<Load> TakeLoads() noexcept { return std::exchange(m_loads, {}); }
    [[nodiscard]] std::vector<Column> TakeColumns() noexcept { return std::exchange(m_columns, {}); }
    // Captive soldiers of a city to another place of the same side, as many as go together. How many
    size_t LeadAway(size_t aFrom, size_t aTo, double aSince = 0.) noexcept;
    // Whoever is sent out by a ruler now. They tell him what they've seen, and bring what they've found
    [[nodiscard]] std::vector<Errand> TakeErrands() noexcept { return std::exchange(m_errands, {}); }
    void Learn(uint8_t aSide, size_t aPlace, double aMen) noexcept;
    [[nodiscard]] uint32_t DefendersAt(size_t aPlace) const noexcept;
    // Gold from the farms of a city
    [[nodiscard]] double Loot(size_t aCity) noexcept;
    // How likely that side takes a place with the fighters it has now, by all it knows
    [[nodiscard]] double Believes(uint8_t aSide, size_t aPlace, std::optional<double> aMen = std::nullopt) const noexcept;
    [[nodiscard]] double Wants(uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] bool IsKnown(uint8_t aSide, size_t aPlace) const noexcept;
    // Whose camp that is, if it's a camp
    [[nodiscard]] std::optional<uint8_t> LordOf(size_t aPlace) const noexcept;
    // ---- What becomes of captives, see WarMarket.cpp. The reasons why not are for whoever asked
    enum class CaptiveUse : uint8_t
    {
        kJail,
        kSlave,
        kSoldier, // only who was one
        kFree,    // to live there as a villager
        kMarket,
    };
    struct CaptiveGroup // who are held at one place, come from one side and have the same fate. On the market they're in an offer
    {
        uint32_t Id{};
        size_t Place{};
        uint8_t Of{};
        uint32_t Soldiers{}, People{};
        Captives::Fate Is{};
        double Left{}; // hours until a commander decides
    };
    struct Offer
    {
        uint32_t Id{};
        uint8_t Side{}; // who sells
        size_t Place{};
        uint8_t Of{};
        uint32_t Soldiers{}, People{};
        double Each{};
    };
    struct Tiding // for the War Table of one side
    {
        uint8_t Side{};
        std::string Tag, Text;
    };
    [[nodiscard]] static uint32_t GroupOf(const Captives::Captive& acOne) noexcept;
    [[nodiscard]] bool IsForUse(const Captives::Captive& acOne) const noexcept;
    [[nodiscard]] std::vector<CaptiveGroup> GetCaptiveGroups(uint8_t aSide) const noexcept;
    // Their own offers and those of whom they can buy from
    [[nodiscard]] std::vector<Offer> GetOffers(uint8_t aFor) const noexcept;
    [[nodiscard]] bool MayTrade(uint8_t aBuyer, const Offer& acOffer) const noexcept;
    // Where a side can keep people it buys
    [[nodiscard]] std::vector<size_t> HomesFor(uint8_t aSide) const noexcept;
    [[nodiscard]] double ArmsFor(uint8_t aSide) const noexcept; // gold to make a soldier of one
    [[nodiscard]] uint32_t CountDied(uint8_t aSide) const noexcept; // slaves in the last seven days
    // How many it was. acBy: the player who said so
    uint32_t Judge(uint8_t aSide, uint32_t aGroup, uint32_t aCount, CaptiveUse aUse, const std::string& acBy, double aEach, std::string& aWhyNot) noexcept;
    uint32_t JudgeOne(uint8_t aSide, const std::string& acKey, size_t aPlace, CaptiveUse aUse, const std::string& acBy, std::string& aWhyNot) noexcept; // or "all" at that place
    uint32_t Withdraw(uint8_t aSide, uint32_t aOffer, std::string& aWhyNot) noexcept;
    // They set out at once, in carriages of the buyer
    uint32_t BuyCaptives(uint8_t aSide, uint32_t aOffer, uint32_t aCount, size_t aHome, const std::string& acBy, std::string& aWhyNot) noexcept;
    // Sides with a player at their War Table: he trades for them, their commanders still decide what he leaves open
    void SetAtMarket(std::set<uint8_t> aSides) noexcept { m_atMarket = std::move(aSides); }
    [[nodiscard]] double SecondsOf(double aHours) const noexcept { return aHours * 3600. / std::max<double>(m_timeScale, 1.); }
    [[nodiscard]] std::vector<Tiding> TakeTidings() noexcept
    {
        for (Tiding& one : m_tidings)
            WellSaid(one.Text);
        return std::exchange(m_tidings, {});
    }

    [[nodiscard]] Captives& GetCaptives() noexcept { return m_captives; }
    [[nodiscard]] const Captives& GetCaptives() const noexcept { return m_captives; }
    // Who isn't one any more, since the last time somebody asked
    [[nodiscard]] std::vector<Captives::Release> TakeReleased() noexcept { return std::exchange(m_released, {}); }
    // They lost at that place, that many of them. Some of the last ones give up, and whoever won keeps them in the nearest city with room
    void GiveUp(size_t aPlace, uint8_t aWinner, uint8_t aSide, uint32_t aSoldiers) noexcept;
    // One of them, on the spot. Where they are held then, kPlaces when nobody keeps them
    size_t LockUp(Captives::Captive aWho, size_t aFrom, bool aIsRuler = false) noexcept;
    // People of that city who are outside of its walls now
    void SetOutside(size_t aCity, std::vector<Captives::Captive> aPeople) noexcept { m_outside[aCity] = std::move(aPeople); }
    // Hours of the game to walk from one place to the other
    [[nodiscard]] double HoursTo(size_t aFrom, size_t aTo) const noexcept;
    // One of the cities their side had on the first day, or kPlaces
    [[nodiscard]] size_t HomeOf(uint8_t aSide) noexcept;
    // Fighters who are at home again, at that place if it's theirs
    void GoHome(uint8_t aSide, double aFighters, size_t aPlace = BattleRoad::kPlaces, const BattleSide::Mix& acMix = {}) noexcept;
    // These two have agreed on peace: whoever is on the way to the other's city, or fights there, goes home
    void CallBack(uint8_t aOne, uint8_t aOther) noexcept;
    // Whoever speaks for that side fell in a fight: its armies may break and run home, each by itself
    void Rout(uint8_t aSide) noexcept;
    // How much of the better armor a side has by now, and which step of its gear that is
    [[nodiscard]] double BetterOf(uint8_t aSide) const noexcept;
    [[nodiscard]] uint8_t GearOf(uint8_t aSide) const noexcept { return m_treasury.IsOn() ? m_treasury.Of(aSide).Gear : 0; }
    // Nobody is there to see how it ends for that city. Better gear counts for more men
    [[nodiscard]] March::Outcome Decide(size_t aCity, uint32_t aAttackers, uint32_t aDefenders) noexcept;
    // How many fighters make an army of that side
    [[nodiscard]] uint32_t MusterOf(uint8_t aSide) const noexcept;
    // How many it trains in an hour, as long as it isn't asleep or beaten
    [[nodiscard]] double RateOf(uint8_t aSide) const noexcept;
    // Who defends it: its guards, the fighters who are at home, whoever a player found on the road, and more when they were warned
    [[nodiscard]] uint32_t GuardsOf(size_t aCity) const noexcept;
    [[nodiscard]] uint32_t GuestsOf(size_t aCity) const noexcept;
    // People with a body of their own who took up arms, they aren't among the guards
    [[nodiscard]] uint32_t VolunteersOf(size_t aCity) const noexcept;
    [[nodiscard]] static bool IsVolunteer(const std::string& acKey, const Fighter& acFighter) noexcept;
    // One of the guards of a city in which nobody fights was killed. True: that was the last one, it belongs to its own people again
    bool OnGuardDead(size_t aCity) noexcept;
    // Whoever sat in a Jarl's place and lost it
    [[nodiscard]] const std::vector<Exile>& GetExiles() const noexcept { return m_exiles; }
    void OnRulerDead(size_t aCity) noexcept;
    struct Arrest // a ruler who is held somewhere
    {
        uint8_t Side{}, Number{}, Heir{}; // Heir leads them until he's back
        size_t City{};                    // which was his
        std::string Key;
        double NextTry{}; // hours
    };
    [[nodiscard]] const std::vector<Arrest>& GetArrests() const noexcept { return m_arrests; }
    // He is no captive any more: dead, or free to come back
    void OnArrestEnded(const std::string& acKey, bool aIsDead) noexcept;
    // A player killed somebody of that city while no war was fought there. What the side lost, nothing when it doesn't count
    std::optional<double> OnMurder(size_t aCity, const std::string& acPlayer, int aMinds = -25) noexcept;

    // ---- Tribute, gold and respect (Diplomacy.cpp) ------------------------------------------------------------------------
    struct Deed // something that changed what two sides think of each other
    {
        std::string Why;
        double By{}, Hours{}; // points, and when. In a Tie: how long ago
    };
    struct Tie // how a side stands to another one, for whoever leads it
    {
        uint8_t Other{};
        double Points{};
        Relation Is{Relation::kNeutral};
        std::vector<Deed> Why;         // the newest first
        double Earns{-1.};             // gold a day, -1 when nobody knows
        double Might{};                // theirs, as a part of ours
        uint8_t TheyPay{}, WePay{};    // of a hundred gold
        bool TheyMust{}, WeMust{};     // it's tribute, and there is peace as long as it's paid
        double Truce{};                // hours
        int Against{-1};               // whom the two stand together against for now
        bool CanDemand{};
        std::string WhyNot;
    };
    struct Demand // what an envoy brings
    {
        enum State : uint8_t
        {
            kRides,
            kWaits, // for the answer of a player. Nobody else needs long for it
            kYes,
            kNo,
            kLost,
        };
        uint32_t Id{};
        uint8_t From{}, To{}, Percent{};
        bool IsCall{}, ToDefend{};     // it's a courier who asks them to join a war of his leader, to help him defend or to attack
        uint8_t Against{};             // whom that war is against
        double Gold{};                 // and what they get for it
        bool IsOffer{};   // From offers to pay, so that it ends
        bool HasLeader{}; // he comes himself
        State Is{};
        double Seconds{}; // until he's there, or until it's too late for an answer
        size_t Place{BattleRoad::kPlaces}; // where he goes
        std::string Answer;
        double OverAt{};
    };
    enum class Voice : uint8_t // who speaks for a side
    {
        kLeader,
        kSecond, // in command, while the leader is away, a prisoner or dead
        kNobody,
    };
    [[nodiscard]] std::vector<Tie> TiesOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::vector<Demand> DemandsOf(uint8_t aSide) const noexcept;
    [[nodiscard]] const std::vector<Demand>& GetDemands() const noexcept { return m_demands; }
    // 10 to 30 of a hundred. The answer comes later. 0: nobody goes, and why
    uint32_t DemandTribute(uint8_t aSide, uint8_t aOther, uint8_t aPercent, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] bool MayDemand(uint8_t aSide, uint8_t aOther, std::string& aWhyNot) const noexcept;
    // The player stands before their leader or his second in command: nobody has to ride, and the answer comes at once
    uint32_t DemandInPerson(uint8_t aSide, uint8_t aOther, uint8_t aPercent, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool AnswerDemand(uint32_t aId, bool aIsYes, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool SendGold(uint8_t aSide, uint8_t aOther, double aGold, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Of what they earn, by themselves. 0 stops it, also a tribute, and that has a price
    bool PayTax(uint8_t aSide, uint8_t aOther, uint8_t aPercent, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // An alliance, peace or war
    bool AskFor(uint8_t aSide, uint8_t aOther, Relation aWants, const std::string& acPlayer, std::string& aAnswer) noexcept;
    // ChangeFeelings, and everybody can read why
    void Regard(uint8_t aOne, uint8_t aOther, double aBy, const std::string& acWhy) noexcept;
    [[nodiscard]] double PowerOf(uint8_t aSide) const noexcept;
    [[nodiscard]] double EarnsOf(uint8_t aSide) const noexcept; // gold a day
    [[nodiscard]] double DespairOf(uint8_t aSide) const noexcept;
    // ---- Wars that begin and end (Campaigns.cpp) --------------------------------------------------------------------------
    struct Campaign
    {
        uint32_t Id{};
        uint32_t World{};                            // not 0: a part of the Skyrim world war, the same number for each pair of its sides
        std::array<uint8_t, 2> Lead{};               // who began it, and whom it's against
        std::array<std::set<uint8_t>, 2> With, Asked; // who came along, and who got a courier
        double Since{}, OnSince{}, FoughtAt{};       // hours: when it began, when they set out, when somebody was last on the way to attack
        bool IsOn{}, IsOver{};                       // until it is they wait for the answers of the others
        uint32_t Wants{1};                           // places more than they lose, then they have enough
        std::array<uint32_t, 2> Taken{}, HeldOff{};  // places they took, and attacks of theirs that were beaten back
        std::string Why;
        size_t LastHeld{BattleRoad::kPlaces};
        size_t Town{BattleRoad::kPlaces}; // those without a city go for it together (Bands.cpp)
        double LastHeldAt{-1e9}, OverSince{};
    };
    [[nodiscard]] const std::vector<Campaign>& GetCampaigns() const noexcept { return m_campaigns; }
    [[nodiscard]] static std::optional<size_t> CampIn(const Campaign& acCampaign, uint8_t aSide) noexcept;
    [[nodiscard]] const Campaign* Shares(uint8_t aOne, uint8_t aOther, bool aIsTogether) const noexcept;
    [[nodiscard]] bool IsInCampaign(uint8_t aSide) const noexcept;
    // A truce they agreed on, or tribute. HasTruce is also true for enemies as long as there is no war between them
    [[nodiscard]] bool HasSworn(uint8_t aOne, uint8_t aOther) const noexcept;
    // The Dragonborn's covenant and the vampires. And how far one of the two listens to the other: 1 for everybody else, next to nothing for them,
    // half when both see no hope or when they stand together in a world war
    [[nodiscard]] static bool AreArchFoes(uint8_t aOne, uint8_t aOther) noexcept;
    [[nodiscard]] double Relents(uint8_t aSide, uint8_t aOther) const noexcept;
    [[nodiscard]] bool IsAtArchWar(uint8_t aSide) const noexcept; // with the other one of the two
    [[nodiscard]] double QuietFor() const noexcept { return std::max(0., m_quietUntil - m_hours); }
    // Whoever leads a side in its own war sends one more courier. 0: aWhyNot says why he doesn't ride
    uint32_t AskToJoin(uint8_t aSide, uint8_t aOther, double aGold, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    uint32_t AskInPerson(uint8_t aSide, uint8_t aOther, double aGold, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    void StaysHome(uint32_t aDemand) noexcept;

    // ---- Votes at the war table (Votes.cpp) ---------------------------------------------------------------------------------
    struct Poll
    {
        uint32_t Id{};
        bool IsWorld{};                    // a Skyrim world war, otherwise a treaty
        uint8_t By{};
        std::vector<uint8_t> With;         // who votes, By included
        uint32_t Days{};                   // a treaty: how many days of the game it's for
        uint8_t Camps{};                   // a world war: 2 or 3 sides
        std::map<uint8_t, uint8_t> Cast;   // who voted what: a treaty 1 yes, 0 no. A world war 1 to Camps
        double Seconds{};                  // left to vote
        bool IsOver{}, Passed{};
        std::string How;                   // how it ended
        double OverAt{};
        std::map<uint8_t, double> Thinks;  // seconds until the others have made up their mind
    };
    // Those a side votes in, and for a day how they ended
    [[nodiscard]] std::vector<Poll> PollsOf(uint8_t aSide) const noexcept;
    // A treaty holds between all who voted for it, when more than half of those who were asked did. 1 to 14 days
    uint32_t ProposeTreaty(uint8_t aSide, const std::vector<uint8_t>& acOthers, uint32_t aDays, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Everybody picks one of two or three sides. Only when everybody has men and gold for a hundred troops
    uint32_t CallWorldWar(uint8_t aSide, uint8_t aCamps, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] bool MayCallWorldWar(uint8_t aSide, std::string& aWhyNot) const noexcept;
    [[nodiscard]] double WorldWarGold() const noexcept;          // for a hundred of the cheapest troops
    [[nodiscard]] double TroopsOf(uint8_t aSide) const noexcept; // that a side has men and gold for
    [[nodiscard]] bool IsWorldWar() const noexcept;
    // Anybody may change his vote until it's over
    bool CastVote(uint32_t aId, uint8_t aSide, uint8_t aChoice, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] double TreatyWith(uint8_t aOne, uint8_t aOther) const noexcept; // hours it still holds
    std::vector<std::string> Talk(const std::string& acWish, const std::vector<std::string>& acWords) noexcept; // from the server window
    const Campaign* BeginCampaign(uint8_t aSide, uint8_t aAgainst, const std::string& acWhy, bool aIsNow, size_t aTown = BattleRoad::kPlaces) noexcept;
    // ---- Those without a city (Bands.cpp) --------------------------------------------------------------------------------------
    [[nodiscard]] double PactFor(uint8_t aOne, uint8_t aOther) const noexcept; // hours they still leave each other alone
    [[nodiscard]] uint32_t PointsOf(size_t aPlace, uint8_t aSide) const noexcept; // that a side captured in the battle there
    // Who of the attackers stands at a flag that players see. Before SetFlags
    void SetRaiser(size_t aPlace, size_t aFlag, uint8_t aSide) noexcept { m_raisers[{aPlace, aFlag}] = aSide; }
    void CountLastPoints(size_t aPlace, const std::vector<Flagpole>& acNow) noexcept; // those that went up as the battle ended, SetFlags isn't called for them
    [[nodiscard]] uint8_t PartOf(uint8_t aPayer, uint8_t aTo) const noexcept;
    [[nodiscard]] Voice SpeakerOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::string SpeakerName(uint8_t aSide) const noexcept;
    // What the helpers of a battle did for whoever they helped
    void Thank(uint8_t aHelper, uint8_t aSide, size_t aPlace, uint32_t aFought, uint32_t aFell, bool aHasHeld) noexcept;
    // For a leader in somebody's jail: the price, and whether the holder takes it
    [[nodiscard]] double RansomFor(uint8_t aLeaderOf, uint8_t aHolder, double aUsual) const noexcept;
    bool TakesRansom(uint8_t aLeaderOf, uint8_t aHolder) noexcept;
    // Whom these two stand together against, whatever else is between them. They count as allies then
    [[nodiscard]] std::optional<uint8_t> CauseOf(uint8_t aOne, uint8_t aOther) const noexcept;

    [[nodiscard]] Relation GetRelation(uint8_t aOne, uint8_t aOther) const noexcept;
    // -100 to 100. From -40 down they're enemies and from 40 up allies, and it takes 10 more to get out of that again
    [[nodiscard]] double GetFeelings(uint8_t aOne, uint8_t aOther) const noexcept;
    void ChangeFeelings(uint8_t aOne, uint8_t aOther, double aBy) noexcept { Move(aOne, aOther, aBy, false); }
    void SetRelation(uint8_t aOne, uint8_t aOther, Relation aRelation) noexcept;
    // Whatever they think of each other, neither attacks the other one for a while
    void MakeTruce(uint8_t aOne, uint8_t aOther) noexcept;
    [[nodiscard]] bool HasTruce(uint8_t aOne, uint8_t aOther) const noexcept;
    // Whether somebody still storms it. Not when they've made peace in the middle of it
    [[nodiscard]] bool IsStormed(size_t aCity) const noexcept;
    // What a side is called now, its own name if somebody chose one
    [[nodiscard]] Called CalledOf(uint8_t aSide) const noexcept;
    [[nodiscard]] const std::map<uint8_t, Called>& GetNames() const noexcept { return m_names; }
    // Only plain letters, blanks, ' and -, the games can't draw more. Without any the side has its first name again
    void SetName(uint8_t aSide, const std::string& acName, const std::string& acPeople) noexcept;
    [[nodiscard]] const std::map<uint32_t, Envoy>& GetEnvoys() const noexcept { return m_envoys; }
    void AnswerEnvoy(uint32_t aNumber, bool aIsYes) noexcept;
    // He asks them. War is war at once, the others think about it. The number keeps the same question from counting twice
    const Reply& Propose(uint32_t aNumber, uint8_t aSide, uint8_t aOther, Relation aWants) noexcept;
    [[nodiscard]] const std::map<uint32_t, Reply>& GetReplies() const noexcept { return m_replies; }
    // How a side stands to a player, by their login, -100 to 100. Bad points wear off by one a day (BattleRep.inl has what earns them)
    void AddStanding(uint8_t aSide, const std::string& acPlayer, int aBy) noexcept;
    // What that gold is worth to them: a point for 250, at most four a day
    [[nodiscard]] int GiftPoints(uint8_t aSide, const std::string& acPlayer, double aGold) noexcept;
    void SetStanding(uint8_t aSide, const std::string& acPlayer, int8_t aValue) noexcept;
    [[nodiscard]] const std::map<std::pair<uint8_t, std::string>, int8_t>& GetStandings() const noexcept { return m_standings; }
    void SetOwn(uint8_t aSide, uint32_t aGuards) noexcept { m_camps[aSide].Own = std::min(aGuards, 1000u); }
    // Hours since they stand to each other as they do
    [[nodiscard]] double GetSince(uint8_t aOne, uint8_t aOther) const noexcept;
    [[nodiscard]] double GetHours() const noexcept { return m_hours; }
    // Somebody convinced them that they'll be attacked, by whom if that's known
    void Wake(uint8_t aSide, std::optional<uint8_t> aAgainst = std::nullopt) noexcept;
    // It wasn't true. Only for those who keep out of it by themselves
    void Rest(uint8_t aSide) noexcept;

    [[nodiscard]] std::list<Army>& GetArmies() noexcept { return m_armies; }
    [[nodiscard]] const std::list<Army>& GetArmies() const noexcept { return m_armies; }
    [[nodiscard]] const std::list<Field>& GetFields() const noexcept { return m_fields; }
    void SeeFields(double aX, double aY) noexcept; // somebody comes by: those who fight there go on with their own hands
    [[nodiscard]] Army* Find(uint32_t aId) noexcept;
    [[nodiscard]] const Army* Find(uint32_t aId) const noexcept { return const_cast<War*>(this)->Find(aId); }
    // Somebody is on the way to attack it, or does already
    [[nodiscard]] bool Borders(uint8_t aSide, size_t aPlace) const noexcept;
    void CallOutGuards() noexcept;
    [[nodiscard]] bool IsThreatened(size_t aCity) const noexcept;
    // Seconds until they're there, 0 when they are
    [[nodiscard]] double TimeOf(const Army& acArmy) const noexcept;

    // Time of the game goes by: fighters are trained, and when there are enough of them they go
    void Pass(double aHours) noexcept;
    // Those who are ready now attack somebody, or that place. With barracks only those who wait at aFrom. Whether they did
    bool Launch(uint8_t aSide, std::optional<size_t> aPlace = std::nullopt, std::optional<size_t> aFrom = std::nullopt) noexcept;
    Army* Send(uint8_t aSide, Purpose aWhy, size_t aFrom, size_t aTo, uint32_t aSoldiers, bool aIsFriend, double aWay = 0., double aWaits = 0., uint32_t aId = 0, const std::vector<uint8_t>& acVia = {}) noexcept;
    // A player talked somebody into it. The part is of the soldiers they have, the number keeps the same request from counting twice
    Order Ask(size_t aFrom, size_t aTo, Purpose aWhy, double aPart, const std::string& acPlayer, uint32_t aNumber = 0) noexcept;
    [[nodiscard]] const std::map<uint32_t, Order>& GetOrders() const noexcept { return m_orders; }

    // Somebody has made a deal with them. For themselves when aFor is the same side
    const Deal& Agree(uint32_t aNumber, uint8_t aSide, uint8_t aFor, Purpose aWhy, size_t aCity, uint32_t aSoldiers, const std::string& acPlayer) noexcept;
    // One of the two didn't keep it. Whoever is on the way already turns around
    void CallOff(uint32_t aDeal) noexcept;
    [[nodiscard]] std::map<uint32_t, Deal>& GetDeals() noexcept { return m_deals; }
    [[nodiscard]] const std::map<uint32_t, Deal>& GetDeals() const noexcept { return m_deals; }

    // They've heard that somebody comes for them. Their own side and its allies send soldiers, if they can still be there in time
    void Warn(size_t aCity) noexcept;
    // Time goes by, only while somebody plays
    void Tick(double aSeconds) noexcept;
    // Whether they can begin now, and for whom they do it
    [[nodiscard]] bool MayStorm(Army& aArmy) noexcept;
    // A player alone or with the men he leads begins the fight for a place of an enemy. False, and why it can't be
    bool StormByHand(uint8_t aSide, size_t aPlace, uint32_t aMen, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Men without a commander who are told to take an enemy's town: an army that sets out from where they stand
    // aIsHelp: they go to help it instead, see WarAid.cpp
    bool StormWithSquad(uint32_t aSquad, size_t aPlace, const std::string& acPlayer, std::string& aWhyNot, bool aIsHelp = false) noexcept;
    // Nobody of them is there any more
    void LeaveByHand(size_t aPlace) noexcept;
    // Only players storm it, with nobody of an army
    [[nodiscard]] bool IsByHand(size_t aPlace) const noexcept;
    // Places a player means to take himself, without an army of the side: its flags move for him and whoever comes along
    struct Path
    {
        uint8_t Side{};
        std::vector<uint8_t> Places;
        double Until{}; // the hour nobody means it any more
    };
    bool SetPath(uint8_t aSide, const std::string& acPlayer, const std::vector<uint8_t>& acPlaces, std::string& aWhyNot) noexcept; // no places: he takes it back
    void AddToPath(uint8_t aSide, const std::string& acPlayer, uint8_t aPlace) noexcept;
    [[nodiscard]] const std::map<std::string, Path>& GetPaths() const noexcept { return m_paths; } // by account
    // On the way of one of its armies, where some of them gather, or on the path of a player
    [[nodiscard]] bool IsOnPath(uint8_t aSide, size_t aPlace) const noexcept;
    struct Seen // the last that somebody of a side saw of a place
    {
        uint32_t Men{};
        double Seconds{}; // ago
    };
    [[nodiscard]] std::optional<Seen> LastSeen(uint8_t aSide, size_t aPlace) const noexcept;
    // Spies who go from place to place, over everything the holder of that one has around there, and home again
    bool SendTour(uint8_t aSide, size_t aFrom, size_t aPlace, uint32_t aCount, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // An army that goes somewhere else than it did: whoever waits for it hears of it, and the War Table shows it
    struct Turned
    {
        uint32_t Number{}, Id{}; // one more with each of them; which army
        uint8_t Side{};
        size_t Was{}, Now{}; // places. Now is BattleRoad::kPlaces when there's no army any more, they're home
        Purpose Is{};        // what they're up to now
        uint32_t Men{};
        double Seconds{}; // how long ago
        std::string Why;  // "new orders", "back to defend it", ...
    };
    [[nodiscard]] const std::deque<Turned>& GetTurned() const noexcept { return m_turned; } // the newest last
    // An army is at the end of its road. True: they're there to fight for the city
    [[nodiscard]] bool Arrive(Army& aArmy) noexcept;
    // All who fight for it now, together
    [[nodiscard]] uint32_t CountAttackers(size_t aCity) const noexcept;
    // Whoever attacks it, who joined them, whose city it is, who joined those. Only armies that somebody knows. When nobody sees it
    // aLasts seconds are how long such a fight takes
    [[nodiscard]] std::vector<Party> PartiesAt(size_t aCity, const std::function<bool(const Army&)>& acIsKnown, double aLasts) const noexcept;
    // It goes on without anybody there. How both sides stand by now, and the end after aLasts seconds
    void Fight(size_t aCity, double aSeconds, double aLasts) noexcept;
    // How many flags a place has: one at each of its barracks and one at the castle. The last one is the castle's
    [[nodiscard]] uint32_t CountFlags(size_t aPlace) const noexcept;
    // Whistling Mine lies in the middle of Amol and goes with it. Every other place is only itself
    [[nodiscard]] static size_t PartOf(size_t aPlace) noexcept { return aPlace == BattleRoad::kTowns - 1 ? size_t{BattleRoad::kTowns} : aPlace; }
    [[nodiscard]] std::span<const Flagpole> FlagsAt(size_t aPlace) const noexcept { return const_cast<War*>(this)->PolesAt(aPlace); }
    // Players saw how they went up
    void SetFlags(size_t aPlace, std::vector<Flagpole> aFlags) noexcept
    {
        std::vector<Flagpole>& poles = PolesAt(aPlace);
        PayFlags(aPlace, poles, aFlags);
        poles = std::move(aFlags);
    }
    // Somebody is pulling a barracks flag down there, in a battle that players see
    void RaiseAlarm(size_t aPlace) noexcept { Alarm(aPlace); }
    // The bell of a place rings: everybody of its holder who is out on its land comes back and defends it. Armies of theirs there
    // turn round, routes and patrols from it come home, and nobody leaves it while it rings: so many hours of the game, and for as
    // long as somebody comes for it
    void ComeBack(size_t aPlace, double aHours = 2.) noexcept;
    // The barracks of a place as a house that can be broken down. In ruins they train nobody until they're built up again, by whoever
    // holds the place then, with his gold and when nobody storms it
    struct BarracksHouse
    {
        size_t Place{};
        double Health{}, Most{};
        double Share{1.}; // of its doors that can be used, 0 in ruins
        bool IsRuined{}, IsPaid{};
        double Hours{};   // of work left once it's paid
        BattleGround::Point At; // the middle of the house
        double Wide{};
    };
    // Nothing for a place without a house: a camp, or men who come down the road
    [[nodiscard]] std::optional<BarracksHouse> BarracksAt(size_t aPlace) const noexcept;
    // False when there's nothing to hit
    bool HitBarracks(size_t aPlace, float aDamage, uint8_t aBySide) noexcept;
    // From somebody who knows how the houses really stand: 0 to 1, how much of it can be used. He repairs them too, then nothing is
    // taken off here
    void SetBarracks(size_t aPlace, double aShare) noexcept;
    // While somebody takes one of them its men come out of the rooms at him, bought with their side's gold
    struct Burst
    {
        size_t Place{}, Flag{}; // of FlagsAt
        uint8_t Side{}, Foe{};
        uint32_t Men{};
    };
    [[nodiscard]] std::vector<Burst> TakeBursts() noexcept { return std::exchange(m_bursts, {}); }
    // The flag of the barracks that one squad of the defenders goes back for: lost, or about to be. The first one of them
    [[nodiscard]] std::optional<size_t> BarracksToRetake(size_t aPlace) const noexcept;
    // Spies: bought one by one, sent ahead alone or with a raid, at most kSpiesAtOnce of a side at one target. While one watches
    // a place, his side knows what stands there and who is on the roads to it. He is found sooner where many guard, and when the
    // bell rings: then he's caught, or runs home
    // The way of somebody who goes round whole territories, one after the other and again from the start, until he's called back (WarSpies.cpp)
    static constexpr uint8_t kOfEnemies = 1, kOfAllies = 2, kOfNeutrals = 4; // land they keep out of
    struct Roam
    {
        enum class Step : uint8_t { kGoes, kLooks, kHome };
        std::vector<uint8_t> Holds; // by their city
        uint8_t Avoids{};
        uint8_t Part{}, Parts{1};   // several who were sent together share the places
        bool IsAnywhere{};          // also where his own side is
        bool IsFree{};              // always on to an enemy's place where no other spy of his side is (WarSpyAuto.cpp)
        uint32_t Owner{};           // the spy, then
        bool IsBack{};
        std::vector<size_t> Places; // his way now
        std::vector<uint8_t> Stays; // at which of them he looks around
        size_t Next{}, Start{}, Place{};
        double Way{}, Looks{};      // along the road from Start to Place, and seconds he still looks around
    };
    // Off: whoever was bought waits until somebody sends him. aAvoids: whose land they keep out of
    void SetSpyAuto(uint8_t aSide, bool aIsOn, uint8_t aAvoids) noexcept;
    [[nodiscard]] bool IsSpyAuto(uint8_t aSide) const noexcept { return !m_spyByHand.count(aSide); }
    [[nodiscard]] uint8_t SpyAvoids(uint8_t aSide) const noexcept;
    [[nodiscard]] size_t FreeGoal(uint8_t aSide, uint32_t aSpy, size_t aFrom, uint8_t aAvoids) const noexcept;
    [[nodiscard]] double BusyIn(uint8_t aSide, size_t aLand, size_t* apMost = nullptr) const noexcept; // who came out of its barracks lately
    [[nodiscard]] double AnswersAt(uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] static size_t TerritoryOf(size_t aPlace) noexcept; // the city whose land that is
    [[nodiscard]] bool KeepsOutOf(uint8_t aSide, size_t aPlace, uint8_t aAvoids) const noexcept;
    [[nodiscard]] std::vector<size_t> WayFor(uint8_t aSide, size_t aFrom, size_t aTo, uint8_t aAvoids) const noexcept;
    [[nodiscard]] static std::string WordsFor(const Roam& acRoam) noexcept;
    struct Spy
    {
        enum class State : uint8_t
        {
            kWaits, // at home, bought
            kTravels,
            kWatches,
            kFound, // seen: he runs for home
            kDead,
        };
        uint32_t Id{};
        uint8_t Side{};
        std::string By;  // the account that bought him. Empty: their leader
        size_t From{}, Place{};
        uint32_t Army{}; // the raid he goes with, 0: alone
        float X{}, Y{};
        State Is{};
        double Seconds{}; // until he's there, or home. Of a dead one: until nobody lists him any more
        bool IsBack{};    // on the way home
        double Way{};     // along the road from Start to Place
        size_t Start{};   // From, or the place he looked at before
        // One who looks for a leader, from place to place
        uint8_t Seeks{0xFF};        // whose
        std::vector<size_t> Places; // where he looks
        size_t Next{};              // the one he rides to or looks at, in Places
        double Looks{};             // seconds he still looks around there
        double Looked{-1.};         // so far along the road the checkpoints have looked at him, and which of them
        std::set<uint32_t> Passed;
        bool IsScout{};             // goes round whole territories
        Roam Goes;
        double Hunted{};            // seconds until it's clear whether they have him, after somebody noticed him
        uint8_t HuntedBy{0xFF};
    };
    // "acPlaces": any place of each territory. Every one of them is scouted before he goes on to the next
    bool SendScouts(uint8_t aSide, size_t aFrom, const std::vector<size_t>& acPlaces, uint32_t aCount, uint8_t aAvoids, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // For whoever gives them bodies: while shown the game says what happens to them
    void ShowSpy(uint32_t aId, bool aIsShown) noexcept;
    bool SpyKilled(uint32_t aId, std::optional<uint8_t> aBy) noexcept;
    [[nodiscard]] const std::vector<Spy>& GetSpies() const noexcept { return m_spies; }
    void CourierFell(uint8_t aSide, uint8_t aBy) noexcept; // what the two think of each other then
    void SpySeen(uint32_t aId, uint8_t aBy) noexcept;
    void ShowHunter(uint32_t aId, bool aIsShown) noexcept;
    void HideHunter(uint32_t aId) noexcept;
    void HunterKilled(uint32_t aId) noexcept;
    void HoldShadow(uint32_t aId, bool aIsThief, bool aIsHeld) noexcept;
    // A body that runs ahead of where the map has him: the map goes with him, so that he never has to wait for it
    void FollowShadow(uint32_t aId, bool aIsThief, float aX, float aY) noexcept;
    // Units a second: spies, scouts and thieves run (2/1/2027), couriers are faster still
    static constexpr double kRunsAt = 340.;
    // Where on the road between two places somebody is, or a bit before that
    [[nodiscard]] std::optional<BattleRoad::Place> ShadowAt(size_t aStart, size_t aPlace, double aWay, double aBefore) const noexcept;
    struct Traveller // somebody on the roads, by the number of his patrol
    {
        uint32_t Id{}, Men{};
        uint8_t Side{};
        double X{}, Y{};
        bool IsSeen{}; // a player is there, his game does it
    };
    std::vector<std::pair<uint32_t, uint8_t>> HuntOnRoads(const std::vector<Traveller>& acCouriers, const std::vector<Traveller>& acSoldiers) noexcept;
    static constexpr uint32_t kSpiesAtOnce = 3, kSpiesMost = 24; // of a side at one target, and in all
    // Men who stand at a checkpoint now, by the number of their patrol
    struct Check
    {
        uint32_t Id{};
        uint8_t Side{};
        double X{}, Y{};
        double Catches{}; // how likely they find out who comes by
        bool IsSeen{};    // a player is there, his game does it
    };
    [[nodiscard]] static double CatchesAt(uint32_t aMen, bool aIsDark) noexcept;
    // Which of them somebody comes past on that part of a road
    [[nodiscard]] static std::vector<Check> ComesBy(const BattleRoad& acRoad, double aFrom, double aTo, const std::vector<Check>& acChecks, double aReach) noexcept;
    void CheckSpies(const std::vector<Check>& acChecks, double aReach) noexcept;
    void Intercept(uint32_t aOrder, uint8_t aBy) noexcept; // they read what he had with him
    [[nodiscard]] static uint32_t SpyGold() noexcept { return 15; }
    [[nodiscard]] std::vector<Spy> SpiesOf(uint8_t aSide) const noexcept;
    // At a place of the side that pays, he waits there
    bool BuySpy(size_t aPlace, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Alone, before any raid. True with a reason when fewer go than asked
    bool SendSpies(uint8_t aSide, size_t aFrom, size_t aTarget, uint32_t aCount, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool CallSpy(uint32_t aId, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] bool Watches(uint8_t aSide, size_t aPlace) const noexcept;
    // Where the leader of a side really is: the truth, for his own people
    // ---- Thieves and leaders in irons, see Thieves.cpp ---------------------------------------------------------------------
    struct Jailed // somebody who is held by another side
    {
        std::string Key, Name; // a captive's key, or @account. Name: a leader's title, otherwise the same
        uint8_t Side{}, Holder{};
        size_t Place{};
        bool IsLeader{}, IsPlayer{}, IsNamed{}, IsMine{}; // IsMine: at work in the mine, else in the jail
        bool IsGuest{};                                   // at a friend's place: easier to get out
    };
    struct Thief
    {
        enum class State : uint8_t
        {
            kWaits, // at home, bought
            kTravels,
            kSneaks, // there, creeping up
            kLeaves,
            kDead,
        };
        uint32_t Id{};
        uint8_t Side{};
        std::string By; // the account that bought them. Empty: their leader
        size_t From{}, Place{};
        uint32_t Squad{}; // those who were sent together
        float X{}, Y{};
        State Is{};
        double Seconds{}, Way{};      // until there, until they strike, until home
        std::vector<std::string> Got; // whom they've got out
        bool Hunts{};                 // spies and couriers, round whole territories
        Roam Goes;
        double Hides{};                   // seconds off the road, from many soldiers
        std::map<uint32_t, double> Knows; // whom he has tried it with, and seconds until he does again
        uint32_t Kills{};
    };
    bool SendHunters(uint8_t aSide, size_t aFrom, const std::vector<size_t>& acPlaces, uint32_t aCount, uint8_t aAvoids, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] const std::vector<Thief>& GetThieves() const noexcept { return m_thieves; }
    static constexpr uint32_t kThievesAtOnce = 3, kThievesMost = 6; // of a side at one target, and in all
    [[nodiscard]] static uint32_t ThiefGold() noexcept { return 300; } // the balance thread's: three soldiers
    [[nodiscard]] static double LeaderRansom() noexcept { return 600.; }
    [[nodiscard]] uint32_t RansomGold(uint8_t aSide) const noexcept; // what that side pays for its leader now
    [[nodiscard]] std::vector<Thief> ThievesOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::vector<Thief> ThievesAt(size_t aPlace) const noexcept; // who creeps there now
    bool BuyThief(size_t aPlace, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool SendThieves(uint8_t aSide, size_t aFrom, size_t aTarget, uint32_t aCount, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool CallThief(uint32_t aId, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // For whoever gives them bodies: while shown, nothing happens to them but what these say
    void ShowThieves(uint32_t aSquad, bool aIsShown) noexcept;
    bool ThiefFrees(uint32_t aId, const std::string& acKey = {}) noexcept; // one person, or that one. False: nobody of theirs is left there
    void ThiefFell(uint32_t aId) noexcept;
    void ThievesLeave(uint32_t aSquad) noexcept;
    [[nodiscard]] std::vector<Jailed> HeldOf(uint8_t aSide) const noexcept;    // that side's people, wherever they're held
    [[nodiscard]] std::vector<Jailed> JailedByUs(uint8_t aSide) const noexcept; // whom this side holds
    [[nodiscard]] std::optional<Jailed> LeaderHeld(uint8_t aSide) const noexcept;
    [[nodiscard]] bool IsLeaderKey(const std::string& acKey) const noexcept;
    bool CaptureLeader(uint8_t aSide, uint8_t aHolder, size_t aPlace, const std::string& acKey, std::string& aWhyNot) noexcept;
    bool ReleaseLeader(uint8_t aSide, const std::string& acPlayer, std::string& aWhyNot) noexcept; // by those who hold him
    bool RansomLeader(uint8_t aSide, const std::string& acPlayer, std::string& aWhyNot) noexcept;  // by his own

    // ---- A coup, see Depose.cpp -------------------------------------------------------------------------------------------
    struct Loose // a deposed one who isn't locked up any more
    {
        uint8_t Side{};
        std::string Account; // empty: the lord
        bool IsDead{};
    };
    struct LockUpCall // a player whom their own men arrest: PrisonService takes them
    {
        std::string Account;
        uint8_t Side{};
        size_t Place{};
    };
    // acAccount empty: the lord. Only jails them, who has the seat is for whoever calls this
    bool Depose(uint8_t aSide, const std::string& acAccount, std::string& aWhyNot) noexcept;
    [[nodiscard]] bool IsDeposed(uint8_t aSide, const std::string& acAccount = {}) const noexcept { return m_deposed.count({aSide, acAccount}) != 0; }
    [[nodiscard]] std::vector<Loose> TakeLoose() noexcept; // once a tick
    [[nodiscard]] std::vector<LockUpCall> TakeLockUps() noexcept { return std::exchange(m_lockUps, {}); }

    // ---- Chain gangs, see WarChains.cpp ------------------------------------------------------------------------------------
    struct Gang // slaves and captured players of the others who dig for a side
    {
        size_t Place{};
        uint8_t Holder{};
        uint32_t Count{};
    };
    [[nodiscard]] std::vector<Gang> Gangs() const;
    // aBy has the guard's key at that place: friends and players go free, the others too or (aTakes) become aBy's. How many
    uint32_t KeyTaken(size_t aPlace, uint8_t aBy, bool aTakes) noexcept;
    // Whether that side keeps the slaves it gets this way
    [[nodiscard]] bool KeepsSlaves(uint8_t aSide) const noexcept;
    // Ten men on the last part of their way to the guard with the key, for tests
    bool SendForKey(uint8_t aSide, size_t aPlace, double aPast) noexcept;
    // Where that side would go for the key now, so that they're there while the slaves dig
    [[nodiscard]] std::optional<size_t> KeyGoalOf(uint8_t aSide) const noexcept;

    struct Seat
    {
        enum class State : uint8_t
        {
            kSits,
            kTravels,
            kWithArmy,
            kDead, // Seconds until there's one again
            kHeld, // he sits in somebody's jail
        };
        size_t Place{BattleRoad::kPlaces}, To{BattleRoad::kPlaces};
        float X{}, Y{};
        State Is{};
        uint32_t Army{};
        double Seconds{};
    };
    [[nodiscard]] Seat LeaderAt(uint8_t aSide) const noexcept;
    // The head of an army on the road, or the place it fights for. Nothing: it isn't out yet
    [[nodiscard]] std::optional<Battle::Spot> SpotOf(const Army& acArmy) const noexcept
    {
        if (acArmy.Is != State::kSiege)
            return acArmy.Walk.IsOn() ? acArmy.Walk.Head() : std::nullopt;
        const auto cAt = WhereIs(acArmy.Id);
        return cAt ? std::optional<Battle::Spot>({static_cast<float>(cAt->X), static_cast<float>(cAt->Y), static_cast<float>(cAt->Z)}) : std::nullopt;
    }
    // The road he is on, alone or with his army, and how far. No road: he goes nowhere
    [[nodiscard]] std::pair<const BattleRoad*, double> LeaderWay(uint8_t aSide) const noexcept
    {
        const auto it = m_leads.find(aSide);
        if (it == m_leads.end())
            return {nullptr, 0.};
        if (it->second.Is == Seat::State::kTravels)
            return {BattleRoad::Of(it->second.Start, it->second.To), it->second.Way};
        const Army* const pArmy = it->second.Is == Seat::State::kWithArmy ? Find(it->second.Army) : nullptr;
        if (pArmy && pArmy->Is == State::kMarch && pArmy->Walk.IsOn())
            return {&pArmy->Walk.GetRoad(), pArmy->Walk.GetWay()};
        return {nullptr, 0.};
    }
    // He rides to another place of his and stays there. The letters go out from there then. At once: he sits where they're written
    bool MoveLeader(uint8_t aSide, size_t aPlace, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // He goes along with men who are just leaving. They fight better, but when they're beaten he may fall: then there's no leader
    // for three days
    bool LeaderJoins(uint8_t aSide, uint32_t aArmy, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    // Somebody killed him, wherever he was
    void OnLeaderDead(uint8_t aSide) noexcept;
    [[nodiscard]] bool IsLed(const Army& acArmy) const noexcept; // by the leader of their side in person
    // Spies who wait at aFrom look for the leader of aTarget at these places, one after the other. None given: they pick them, all
    // cities of his, the closest first
    bool SeekLeader(uint8_t aSide, size_t aFrom, uint8_t aTarget, std::vector<size_t> aPlaces, uint32_t aCount, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    struct Hunt
    {
        enum class State : uint8_t
        {
            kRides,
            kLooks,
            kBack,
            kCaught, // dead, or seen and running
        };
        uint32_t Id{}; // of the Spy
        uint8_t Target{};
        std::vector<size_t> Places;
        size_t Next{};
        float X{}, Y{};
        double Seconds{};
        State Is{};
    };
    [[nodiscard]] std::vector<Hunt> HuntsOf(uint8_t aSide) const noexcept;
    // Where somebody of theirs last saw the leaders of the others, and how long ago
    struct Sighting
    {
        uint8_t Target{};
        size_t Place{BattleRoad::kPlaces}; // kPlaces: on the road, with an army
        float X{}, Y{};
        double Hours{};
        uint32_t Army{};
    };
    [[nodiscard]] std::vector<Sighting> LeadersSeen(uint8_t aSide) const noexcept;
    // The city where a side keeps the leaders it takes: the one somebody chose, while it's theirs, else their seat (1/1/2027)
    [[nodiscard]] size_t HomeCityOf(uint8_t aSide) const noexcept;
    bool SetHomeCity(uint8_t aSide, size_t aPlace, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    bool MoveHeld(uint8_t aLeaderOf, size_t aPlace) noexcept; // a leader who is held is kept there from now on
    // A leader whose city a player's side has taken, on the way home with the few who are left: whose side drove them out
    [[nodiscard]] std::optional<uint8_t> FleeingFrom(uint8_t aSide) const noexcept;
    // ---- Leaders are tied up, not killed (WarLeaders.cpp)
    [[nodiscard]] bool ArrestsHeads(uint8_t aBy, size_t aPlace) const noexcept; // their men take him when they get him. kPlaces: anywhere
    [[nodiscard]] bool SeeksHead(uint8_t aBy, size_t aPlace) const noexcept;    // and look for him: they were told to, or know that he's there
    [[nodiscard]] bool KnowsHeadAt(uint8_t aBy, size_t aPlace) const noexcept;
    // To the prison at the headquarters of whoever has him. aPlace: where that was
    bool SeizeHead(uint8_t aSide, uint8_t aBy, size_t aPlace, std::string& aWhyNot) noexcept;
    // Players who gave orders at the War Table in the last days or have a commander's rank: the side they do it for
    void Ordered(const std::string& acAccount, uint8_t aSide) noexcept;
    [[nodiscard]] std::optional<uint8_t> SoughtAs(const std::string& acAccount) const noexcept;
    void SeeHead(uint8_t aBy, const std::string& acAccount, size_t aPlace) noexcept; // somebody of aBy has seen them there
    void ForgetHeads() noexcept;
    // acWhom: the key of a side, or "@" and a login. Where men would have to go for him
    [[nodiscard]] std::optional<size_t> WhereToSeek(uint8_t aBy, const std::string& acWhom, std::string& aWhyNot) const noexcept;
    void StopBell(size_t aPlace) noexcept;
    [[nodiscard]] bool IsRung(size_t aPlace) const noexcept;
    // The bell is in force and the villagers stay in (the town hall, or the house furthest from the gates)
    [[nodiscard]] bool IsCalledIn(size_t aPlace) const noexcept;
    // Everybody who still stands there, with walls or without
    [[nodiscard]] uint32_t CountDefenders(size_t aPlace) const noexcept;
    [[nodiscard]] std::pair<uint32_t, uint32_t> CountLeft(size_t aCity, double aLasts) const noexcept;
    // Players saw a part of it. That many are left, and it goes on without them from there
    void Resume(size_t aCity, uint32_t aAttackers, uint32_t aDefenders) noexcept;
    // So that an army is no bigger after the server was started again
    void SetLeft(size_t aCity, uint32_t aAttackers) noexcept;
    // How it ended, here or in front of the players. aSide has the city when it has fallen
    void Conclude(size_t aCity, uint8_t aSide, bool aHasFallen, uint32_t aAttackersLeft, uint32_t aDefendersLeft) noexcept;

    // What happened since it was asked last, for the log
    static void WellSaid(std::string& aText) noexcept; // "5 of Whiterun's men": their name is no word that a number can stand in front of
    [[nodiscard]] std::vector<std::string> TakeNews() noexcept
    {
        for (std::string& text : m_news)
            WellSaid(text);
        return std::exchange(m_news, {});
    }

    [[nodiscard]] std::string Write() const noexcept;
    void Read(const std::string& acText) noexcept;

    [[nodiscard]] static const char* NameOf(size_t aPlace) noexcept;
    [[nodiscard]] static const char* NameOf(Relation aRelation) noexcept;
    // A city or a camp by the name it has in the saved world. BattleRoad::kPlaces when there's no such place
    [[nodiscard]] static size_t FindPlace(const std::string& acName) noexcept;

  private:
    std::vector<HeldPlayer> m_heldPlayers;
    std::map<std::string, uint32_t> m_boundBy;
    using Pair = std::pair<uint8_t, uint8_t>; // of sides, the smaller number first
    struct Bond
    {
        double Feelings{};
        Relation Is{Relation::kNeutral};
        double FoughtAt{-1e9}; // hours, when the last deed of each kind counted
        double HelpedAt{-1e9};
        double Since{};       // hours, when they became what they are
        double TruceUntil{-1e9};
        double CloserAt{-1e9}; // hours, when they did the first thing in this week that brought them closer
        uint32_t Closer{};     // how many there were
    };

    struct Post // one of BattleMuster::All()
    {
        double Ready{}, Due{}; // who wait there, and the seconds since the last ones came out
        uint32_t More{};       // paid for on top by their leader (TrainMore), not out yet
        BattleSide::Mix MoreAre{}; // and what they are
        uint8_t MoreFor{};     // whose they are
        double MoreDue{};
        uint32_t Made{}; // how many have come out of it since the server started, the screen plays a sound as one does
        double Pace{};   // seconds of making in one second of play, as it went last
    };
    struct Built // a barracks that wasn't there from the start
    {
        size_t Post{};
        BattleMuster::Door Door;
    };

    // One second at the barracks: who comes out, and who goes
    void Recruit(double aSeconds) noexcept;
    // Where a leader has his soldiers gather: a big place of his from which cities of others are in reach. He stays with it for half a day. kPlaces: nowhere
    [[nodiscard]] size_t FrontOf(uint8_t aSide) noexcept;
    void SendOut() noexcept;
    bool Regain(uint8_t aSide) noexcept; // men of the places nearby go and take back what was lost a short time ago
    [[nodiscard]] bool WantsBack(uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] size_t RegainsFrom(uint8_t aSide) noexcept; // where they gather for that
    [[nodiscard]] bool CanBeSaved(size_t aPlace, uint32_t aAttackers) const noexcept; // with everybody who could come and help
    bool Raid(uint8_t aSide, const std::vector<size_t>& acReady) noexcept;
    // Whoever has nothing left comes back after a while
    void Return(uint8_t aSide) noexcept;
    void SetUpTents() noexcept; // again, some days after somebody took them
    // Who goes along against somebody, and from where
    [[nodiscard]] std::vector<std::pair<uint8_t, size_t>> PartnersFor(uint8_t aSide, uint8_t aAgainst, size_t aGoal) const noexcept;
    // The chance a ruler wants to see
    [[nodiscard]] double Dares(uint8_t aSide) const noexcept;
    // Those who can go from one place, all of the side without barracks
    [[nodiscard]] double WhoCanGo(uint8_t aSide, size_t aFrom) const noexcept;
    [[nodiscard]] Bond& BondOf(uint8_t aOne, uint8_t aOther) noexcept;
    [[nodiscard]] const Bond& BondBetween(uint8_t aOne, uint8_t aOther) const noexcept; // an empty one for a side that isn't there
    void BringCloser(uint8_t aOne, uint8_t aOther, double aBy, const std::string& acWhy = {}) noexcept;
    void SendEnvoys() noexcept;
    // To somebody who speaks for his side
    void Visit(uint8_t aFrom, uint8_t aTo) noexcept;
    // As ChangeFeelings, and whoever speaks for one of them has agreed or not
    void Move(uint8_t aOne, uint8_t aOther, double aBy, bool aIsAgreed) noexcept;
    // Both are at war with them
    [[nodiscard]] std::optional<uint8_t> CommonEnemy(uint8_t aOne, uint8_t aOther) const noexcept;
    // Seconds on foot from the closest place that side has, nothing when there's no way
    [[nodiscard]] std::optional<double> WayTo(uint8_t aSide, size_t aPlace) const noexcept;
    // Somebody attacks that side: what everybody else thinks of it, and what they'll do
    void Answer(uint8_t aAttacker, uint8_t aOwner) noexcept;
    void Aim(uint8_t aSide, uint8_t aTarget) noexcept;
    void HoldCouncil(uint8_t aSide) noexcept;
    void GoForKey(uint8_t aSide) noexcept;
    void MakePact(uint8_t aSide) noexcept;
    // Whoever lost and could run
    void Retreat(uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aSoldiers, const BattleSide::Mix& acMix = {}) noexcept;
    // More of them stand there now, before they're counted in
    void AddTo(size_t aPlace, uint8_t aSide, const BattleSide::Mix& acMix, double aMen) noexcept;
    // Whoever goes home is who he was
    Army* Dress(Army* apArmy, const BattleSide::Mix& acMix) noexcept;
    // Those at home who held it. The best of them take the place of commanders who fell
    void FillCommand(size_t aPlace) noexcept;
    // Where that side can send an army from, and how far that is
    [[nodiscard]] std::vector<std::pair<size_t, double>> HomesOf(uint8_t aSide, size_t aGoal) const noexcept;
    [[nodiscard]] size_t Pick(const std::vector<std::pair<size_t, double>>& acChoices) noexcept;
    [[nodiscard]] uint32_t NewId() noexcept;
    void SendGuestsHome(size_t aCity, std::optional<uint8_t> aSide = std::nullopt) noexcept;
    void Meet() noexcept;
    // Everybody who marches out for a fight on the road, and how that goes on
    void GoToMeet() noexcept;
    // Whoever passes a town of an enemy takes it, when they're enough
    void TakeOnTheWay() noexcept;
    void TakeInOrder(Army& aArmy) noexcept; // "+invade": one place of their way after the other
    // Who is close enough hears of it and comes back
    void TellByCourier(double aSeconds) noexcept;
    // The captain of a town that more come against than stand there sends a guard off for help
    void CallForHelp() noexcept;
    void SendBands(double aSeconds) noexcept;
    void FightInFields(double aSeconds) noexcept;
    void EndField(Field& aField) noexcept;
    void Join(Army& aArmy, Field& aField, size_t aHalf) noexcept;
    [[nodiscard]] uint32_t CountIn(const Field& acField, size_t aHalf) const noexcept;
    [[nodiscard]] std::vector<Troop> TroopsIn(const Field& acField) const noexcept; // For is the half
    void Regroup(Army& aArmy) noexcept;
    void ChooseRuler(size_t aCity) noexcept;
    [[nodiscard]] bool TakePrisoner(size_t aCity, uint8_t aSide, uint8_t aNumber, uint8_t aWinner) noexcept;
    void FreeRulers() noexcept;
    void FreePlayers() noexcept;
    [[nodiscard]] std::optional<uint8_t> SideOf(const HeldPlayer& acHeld) const noexcept;
    void FadeStandings(double aFrom) noexcept;
    void PayFlags(size_t aPlace, const std::vector<Flagpole>& acBefore, const std::vector<Flagpole>& acNow) noexcept;
    void KeepDeals() noexcept;
    void EndDeal(Deal& aDeal, Deal::Step aHow, const std::string& acWhyNot = {}) noexcept;
    void StormCamp(Army& aArmy) noexcept;
    // An hour at most: what comes in, and what it's spent on
    void Supply(uint8_t aSide, double aHours) noexcept;
    void SendWagons() noexcept;
    void KeepCaptives(double aHours) noexcept;
    void KeepMarket(double aHours) noexcept;
    // Of a leader without a player at his table: what he buys, sells, arms and lets go
    void TradeCaptives(uint8_t aSide) noexcept;
    uint32_t JudgeThem(uint8_t aSide, std::vector<std::string> aKeys, CaptiveUse aUse, const std::string& acBy, double aEach, std::string& aWhyNot) noexcept;
    [[nodiscard]] std::string WriteMarket(const std::vector<std::string>& acSides, const std::vector<std::string>& acPlaces) const noexcept;
    bool ReadMarket(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlace) noexcept;
    // Somebody is sent out for people on the roads of an enemy
    void SendBand(uint8_t aSide) noexcept;
    // Whoever takes a place finds gold there
    void Plunder(size_t aPlace, uint8_t aFrom, uint8_t aTo, std::optional<uint8_t> aAlong = std::nullopt) noexcept;
    [[nodiscard]] March::Outcome Settle(uint32_t aAttackers, double aTheirs, uint32_t aDefenders, double aOurs) noexcept;
    [[nodiscard]] std::optional<Siege>& SiegeAt(size_t aPlace) noexcept;
    [[nodiscard]] double WorthOfAttackers(size_t aPlace) const noexcept;
    // Those at home first, then everybody who attacks, together with those who do it for the same side
    [[nodiscard]] std::vector<Struggle::Force> ForcesAt(size_t aPlace) const noexcept;
    [[nodiscard]] std::vector<Flagpole>& PolesAt(size_t aPlace) noexcept;
    // One of several who wanted it has had enough
    void PullOut(size_t aPlace, uint8_t aSide) noexcept;
    // Whoever is close enough sends more, on both sides
    void Reinforce(size_t aPlace) noexcept;
    // Two who want the same city: each looks for a place of the other one that nobody watches
    void Flank(size_t aPlace) noexcept;
    // Somebody has the flag of a barracks: everybody of that side who doesn't fight comes, from wherever they are
    void Alarm(size_t aPlace) noexcept;
    // Of Treasury, the villages are behind the cities
    [[nodiscard]] static size_t TillOf(size_t aTown) noexcept { return aTown < BattleRoad::kShore ? aTown : BattleRoad::kShore + aTown - BattleRoad::kVillages; }
    void CountPeople() noexcept;
    [[nodiscard]] uint32_t MostGuards(size_t aTown) const noexcept { return aTown < m_cities.size() ? m_rules.Guards : std::min(m_rules.Posts.Watch, m_rules.Guards); }
    // Whose place that is or was: a camp nobody has any more too
    [[nodiscard]] std::optional<uint8_t> WhoseIs(size_t aPlace) const noexcept;
    [[nodiscard]] bool IsAttackable(size_t aPlace) const noexcept;
    void KeepParts() noexcept;
    [[nodiscard]] uint32_t NamelessAt(size_t aPlace) const noexcept;
    void FightOn(size_t aPlace, double aSeconds) noexcept;
    void Fell(size_t aPlace, uint32_t aCount, std::optional<uint8_t> aSide) noexcept; // of the attackers who do it for that side, or at home
    void EndAtCamp(size_t aPlace) noexcept;
    void Burn(size_t aPlace, uint8_t aBy) noexcept;

    Rules m_rules;
    Treasury m_treasury;
    std::vector<Post> m_posts{BattleMuster::All().size()};
    std::map<uint32_t, Built> m_built;
    std::vector<std::vector<Flagpole>> m_flags; // by place
    std::vector<SetOff> m_setOffs;
    std::vector<Load> m_loads;
    std::map<uint8_t, double> m_gathersSince; // by side: when somebody of theirs marched on a place last
    std::vector<Column> m_columns;
    std::vector<Errand> m_errands;
    double m_wagonsAt{-24.}; // hours, when the last ones left
    Captives m_captives;
    std::vector<Offer> m_offers;
    uint32_t m_lastOffer{};
    std::set<uint8_t> m_atMarket;
    std::map<uint8_t, double> m_tradesIn; // hours until a leader looks at the market
    std::vector<std::pair<uint8_t, double>> m_diedAt; // slaves, whose they were and in which hour
    std::vector<Tiding> m_tidings;
    std::vector<Captives::Release> m_released;
    std::map<size_t, std::vector<Captives::Captive>> m_outside; // by city
    std::map<uint8_t, double> m_bandAt; // by side, hours until the next one
    std::vector<City> m_cities;
    std::vector<City> m_villages; // from BattleRoad::kVillages on
    std::map<size_t, double> m_tentsLost; // the camps (BattleRoad::kTents) somebody else has, and since when, in hours
    std::map<std::pair<uint8_t, size_t>, double> m_lost; // which side has lost which place, and since when, in hours
    std::map<uint8_t, double> m_regainsAt;                // the hour a leader thinks of those again
    std::map<uint8_t, std::pair<size_t, double>> m_regainsFrom; // where his men gather for it, and until when he doesn't think about that again
    std::set<size_t> m_seen;
    std::vector<std::pair<size_t, bool>> m_stormed;
    std::vector<Camp> m_camps; // one for each side
    std::list<Army> m_armies;
    std::vector<Courier> m_couriers;
    std::set<std::pair<uint32_t, size_t>> m_hasCourier; // army and town, nobody is told twice
    std::set<size_t> m_hasCalled;                       // towns that have sent for help, until nobody comes any more
    std::list<Field> m_fields;
    uint32_t m_lastField{};
    std::map<std::pair<uint8_t, uint8_t>, double> m_bandIn; // seconds until two enemies send some to look for each other
    std::map<uint32_t, Order> m_orders;
    // Still in force as long as the side that said so has the place
    [[nodiscard]] bool IsSet(const std::map<size_t, uint8_t>& acSet, size_t aPlace) const noexcept
    {
        const auto it = acSet.find(aPlace);
        return it != acSet.end() && HolderOf(aPlace) == it->second;
    }
    void WatchIssued() noexcept;
    struct Task // what a player who commands was told last
    {
        uint32_t Order{};
        uint32_t Men{};      // who fall in with him
        double Since{};      // seconds since he was told, and since he has them
        double Leads{-1.};   // below 0 they still wait for him
        double Away{};       // and since he plays no more
        bool IsCalled{};
    };
    void WatchTasks(double aSeconds) noexcept;
    void EndTask(const Task& acTask, Status aStatus, const std::string& acWhy) noexcept; // whoever still waits goes without him
    std::map<std::string, uint8_t> m_commands;             // account, side
    std::map<std::string, Task> m_tasks;                   // by account
    std::map<std::string, BattleRoad::Place> m_present;
    std::vector<uint32_t> m_living, m_lived; // by place
    std::map<size_t, uint32_t> m_watched;    // defenders left where players fight
    std::vector<Callout> m_callouts;
    std::vector<Round> m_rounds;
    std::vector<Dispatch> m_dispatches;
    struct Riding
    {
        double Latest{}; // seconds until it's there without anybody having seen him
        size_t To{};
        uint32_t Army{};
        uint8_t Side{};
        size_t From{BattleRoad::kPlaces};
        std::optional<BattleRoad::Place> At;
    };
    std::map<uint32_t, Riding> m_riding; // by order
    struct Batch
    {
        struct Courier
        {
            uint32_t Order{};
            std::string To;
            uint8_t Side{};
        };
        uint8_t Side{};
        std::string Player;
        std::map<std::string, Courier> Riders; // by receiver: p and a place, a and men who are out, s and an allied side, c and a player who commands
    };
    std::optional<Batch> m_batch;
    std::map<uint32_t, std::vector<uint32_t>> m_carried; // a courier's order, and the others he has with him
    std::map<uint8_t, std::set<uint8_t>> m_atTable;
    // The one of the open batch who rides to that receiver already. 0: nobody
    [[nodiscard]] uint32_t RiderTo(const std::string& acReceiver) const noexcept;
    void Hand(uint32_t aOrder, size_t aTo, bool aIsThere) noexcept;
    [[nodiscard]] bool IsBeside(const std::string& acPlayer, size_t aPlace, const std::string& acCommander) const noexcept;
    struct Change // what a courier brings men who are out
    {
        uint32_t Army{};
        std::optional<size_t> Target;
        War::BattlePlan Plan{};
        bool IsHome{};
        double Hours{}; // only that they stay where they are
        bool Storms{};  // or that they have waited for the others long enough
        bool IsWorks{}; // or what they repair, and with nothing in it that they stop
        std::vector<WorkSpot> Works{};
        std::vector<std::vector<std::string>> Orders{}; // or a click on the War Table, and what was clicked after it with Shift. See SendOrder
    };
    std::map<uint32_t, Change> m_changes; // by order
    std::vector<Missive> m_reports;
    WarAsks m_asks;
    uint32_t m_lastReport{};
    double m_birdsIn{};
    std::vector<Freed> m_freed;
    std::map<uint8_t, Mind> m_minds;         // by side, what somebody has said
    std::map<size_t, double> m_heldUntil;    // the hour until which a place is held, when it isn't for good
    [[nodiscard]] Mind Settled(uint8_t aSide, const Mind& acTold, const Mind& acUsual) const noexcept;
    void Rest(double aSeconds) noexcept;
  public:
    // A place has fallen: its new side's leader takes slaves from it, as their character has it, or as they were told
    void TakeSlaves(size_t aPlace, uint8_t aWinner, uint8_t aLoser) noexcept;
    // The name of somebody who is or was held, "Somebody" when nobody knows them
    void PayRansom(uint8_t aSide, double aGold) noexcept;                // what a player paid for their people
    [[nodiscard]] double DrawReward(uint8_t aSide, double aGold) noexcept; // as much of it as that side's chest holds
    // Who a spy of a side saw held in a place (BattleMissing.cpp). For the War Table's panel of that place
    struct HeldOne
    {
        std::string Name, From; // the town they were taken from, empty for soldiers without a name
        bool IsSoldier{};
        uint8_t Side{};         // whose they are
    };
    struct HeldSight
    {
        double Seconds{}; // ago
        std::vector<HeldOne> Who;
    };
    [[nodiscard]] double PriceOnMarket(const Captives::Captive& acOne) const noexcept; // 0: not for sale
    void LookAtHeld() noexcept;
    // Slaves on their way to a barracks
    [[nodiscard]] const std::set<std::string>& Joining() const noexcept { return m_joining; }
    void Join(const std::string& acKey) noexcept { m_joining.insert(acKey); }
    void StopJoining(const std::string& acKey) noexcept { m_joining.erase(acKey); }
    void Enlist(const std::string& acKey) noexcept;
    // Real people among them: soldiers of the holder now, and still missed at home
    [[nodiscard]] bool IsRecruited(const std::string& acKey) const noexcept { return m_recruited.count(acKey) != 0; }
    [[nodiscard]] const std::set<std::string>& Recruited() const noexcept { return m_recruited; }
    void SetRecruited(const std::string& acKey, bool aIs) noexcept { aIs ? void(m_recruited.insert(acKey)) : void(m_recruited.erase(acKey)); }
    [[nodiscard]] std::optional<HeldSight> HeldSeen(uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] std::string CalledByKey(const std::string& acKey) const noexcept;
    // One of them who was caught in the fight. Where to, or kPlaces when nobody has room for them
    size_t TakeOne(Captives::Captive aWho, size_t aPlace, uint8_t aWinner, uint8_t aLoser) noexcept;
    void Tell(std::string aNews) noexcept { m_news.push_back(std::move(aNews)); }

  private:
    std::map<std::string, double> m_freedAt;  // whom they let go already, and until which hour that isn't said again
    std::map<std::string, double> m_freeTries; // a held player, and the hour his leader thinks about him next
    std::vector<CarriageCall> m_carriageCalls;
    std::map<size_t, Wagons> m_wagons; // by city
    void RunCarriages(double aSeconds) noexcept;
    std::map<std::string, std::pair<double, bool>> m_birds; // of players who command: seconds until they have one again, and whether theirs died
    void Birds(double aSeconds) noexcept;
    uint32_t Fly(Missive aReport, double& aBirdIn) noexcept;
    void Answer(Missive& aReport) noexcept;
    [[nodiscard]] bool SendMore(const Missive& acReport, uint32_t aCount, std::optional<size_t> aFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] Missive Sight(const Army& acArmy) const noexcept;
    uint32_t RideAfter(uint32_t aArmy, Change aChange, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    void Tell(uint32_t aOrder, const Change& acChange, bool aIsThere) noexcept;
    void TellOrders(uint32_t aOrder, const Change& acChange, bool aIsThere) noexcept;
    [[nodiscard]] const Army* NowOf(uint32_t aArmy) const noexcept; // those who got out of a fight for a place have another number
    void RideTo(uint32_t aOrder, const Army& acArmy) noexcept; // a courier with it, from the barracks closest to them
    [[nodiscard]] bool CanObey(const Army& acArmy, const std::vector<std::string>& acOrder, std::string& aWhyNot) const noexcept;
    void YellOrder(const Army& acArmy, const std::vector<std::string>& acOrder) noexcept;
    std::vector<Yell> m_yells;
    // One army leaves a fight that goes on
    void LeaveFight(Army& aArmy, const std::string& acWhy) noexcept;
    void FallBack(size_t aPlace) noexcept;
    [[nodiscard]] bool WaitsForOthers(Army& aArmy) noexcept;
    [[nodiscard]] bool HoldsBack(Army& aArmy) noexcept;   // too strong for them: their commander waits outside, or goes home
    [[nodiscard]] bool IsSent(const Army& acArmy) const noexcept; // by a player, and one of their own commanders leads them
    std::map<uint32_t, uint32_t> m_hungry; // armies whose commander wants so many men more, until the leader has heard of it
    void FeedHungry() noexcept;
    // 2/1: "The infinite symbol works at spawning units the commander requests. Which also works on its on while you're not
    // using the war table". With it on, those waiting for more men are sent them, and barracks make what is still lacking
    void Supply() noexcept;
    std::map<uint8_t, uint32_t> m_owed;     // men a side still has to make for its waiting commanders
    std::map<uint32_t, double> m_supplied;  // army, and the second until which nobody new is sent after it
    enum class Passing : uint8_t
    {
        kTake,
        kTooStrong, // for them
        kTooDear,   // they'd miss those men at the place they were sent to
    };
    [[nodiscard]] Passing Weighs(const Army& acArmy, size_t aPlace, bool aIsSent) const noexcept; // a place on the way. aIsSent: a player sent them, his men aren't risked for a farm
    [[nodiscard]] bool Strikes(const Army& acArmy) const noexcept; // they were told to wait, and this is the moment
    std::vector<Word> m_words;
    struct Operation // an attack of a leader who plans, before anybody marches
    {
        size_t Goal{}, Stage{};
        std::vector<uint32_t> Comes;                      // armies on the way to where they meet
        std::vector<std::pair<uint8_t, size_t>> Partners; // allies, they leave from their own places when the others do
        double Since{};                                   // seconds
        double Talks{-1.};                                // seconds of their council that are left. Below 0: they aren't all there yet
        uint32_t Men{};                                   // so many are enough, the others have something else to do. 0: all who can go
    };
    std::multimap<uint8_t, Operation> m_operations; // by side, each against another place and from another one
    [[nodiscard]] Operation* OperationAt(uint8_t aSide, size_t aGoal) noexcept;
    [[nodiscard]] bool OperationFrom(uint8_t aSide, size_t aStage) const noexcept; // they gather there
    bool FromBothSides(uint8_t aSide, size_t aGoal, uint32_t aMen, const std::vector<size_t>& acReady) noexcept;
    void ComeIn(const Army& acArmy) noexcept;
    [[nodiscard]] const CityGate* GateBefore(const Army& acArmy) const noexcept; // the one it stands at. None: it came where there is none
    [[nodiscard]] double GuardedAt(size_t aPlace) const noexcept; // how well the defenders stand where these come in, 1: they're all there
    std::map<uint8_t, std::pair<uint8_t, double>> m_cameIn;       // by place: which way in somebody took the last time, and the hour
    [[nodiscard]] std::vector<uint8_t> OnTheWay(uint8_t aSide, size_t aFrom, size_t aGoal, uint32_t aMen) const noexcept; // enemies' places an army takes along
    std::vector<Briefing> m_briefings;
    void Gather(double aSeconds) noexcept;
    void Convene(uint8_t aSide, const Operation& acOperation) noexcept;
    // What was told is done, now. With a number: the one that somebody rode with. Dry: only whether it can be done
    uint32_t Carry(const Command& acCommand, std::string& aWhyNot, uint32_t aOrder, bool aIsDry) noexcept;
    void WatchRiders(double aSeconds) noexcept;
    [[nodiscard]] std::string Say(const Command& acCommand) const noexcept;
    [[nodiscard]] size_t PlaceNear(const BattleRoad::Place& acAt) const noexcept;
    struct Walk // of an order to patrol: the groups that are out, the men who came back, and from where they are
    {
        uint32_t Groups{}, Back{};
        size_t From{};
        uint32_t Men{}; // who went out
    };
    std::map<uint32_t, Walk> m_walks;
    std::map<uint32_t, Route> m_routes;
    struct SquadOut : Squad
    {
        uint32_t Route{}, Order{}, Follower{}; // what they walk, what sent them, and the men they are while they run after others
        std::optional<SquadOrder> Then;        // when they're home
        std::string ThenBy;
        uint32_t Musters{};                    // or into that army
        uint32_t Back{};
    };
    std::map<uint32_t, SquadOut> m_squads;
    bool TurnsBack(const SquadOut& acSquad, Route& aRoute, const std::string& acPlayer) const noexcept;
    struct SquadAgain // from before the last start of the server, or told on the road to do something else
    {
        uint8_t Side{}, Home{};
        Kinds Men{};
        SquadOrder Order{};
        std::string By;
        double Until{}; // the hour. 0: right now or never
    };
    std::vector<SquadAgain> m_again;
    struct LeftPost // a group of a player's that has gone to help: it's sent there again after that
    {
        size_t For{BattleRoad::kPlaces};
        SquadAgain Again;
    };
    std::vector<LeftPost> m_leftPosts;
    uint32_t m_lastSquad{};
    std::vector<Outpost> m_outposts;
    uint32_t m_lastOutpost{};
    std::set<uint32_t> m_noOutpost; // groups who can't build where they stand
    std::vector<Breach> m_breaches, m_toldBreaches;
    void WatchOutposts(double aSeconds) noexcept;
    void WatchBorders() noexcept;
    void WantOutposts(uint8_t aSide) noexcept;
    void ConquerOutpost(Outpost& aPost, uint8_t aBy, uint32_t aSquad) noexcept;
    void HurtOutpost(Outpost& aPost, int aBy, double aPart, bool aIsFire) noexcept;
    void TellOfOutpost(const Outpost& acPost, uint8_t aSide, uint8_t aBy, std::string aSays) noexcept;
    std::map<std::string, double> m_towerArms; // what a player has left to strike with, by account
    std::map<uint8_t, double> m_nextTower; // the hour from which on a leader sends men to another one
    std::map<size_t, uint32_t> m_damage;
    double m_nextWorks{};
    [[nodiscard]] const Outpost* TowerAt(const WorkSpot& acSpot) const noexcept;
    [[nodiscard]] std::string NameOfSpot(const WorkSpot& acSpot) const noexcept;
    [[nodiscard]] std::vector<WorkSpot> PickWorks(uint8_t aSide, const std::vector<WorkSpot>& acSpots, std::string& aWhyNot) const noexcept;
    void NextWork(Army& aArmy) noexcept;
    void WatchWorks(double aSeconds) noexcept;
    std::map<uint32_t, Meeting> m_meetings;
    uint32_t m_lastMeeting{};
    double m_nextMeeting{};
    [[nodiscard]] bool IsCalledTo(uint8_t aSide, size_t aPlace) const noexcept;
    void WatchMeetings(double aSeconds) noexcept;
    void WatchCommands(double aSeconds) noexcept;
    void RaidByThemselves() noexcept;
    [[nodiscard]] std::vector<uint8_t> RaidRoute(uint8_t aSide, size_t aFrom, double aMen) noexcept;
    bool DirectNow(uint8_t aSide, uint32_t aArmy, const std::string& acWhat, const std::vector<std::string>& acMore, const std::function<size_t(const std::string&)>& acPlaceOf, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    [[nodiscard]] bool IsThrough(const Army& acArmy) const noexcept;
    void TakeNext(uint32_t aArmy) noexcept;
    void GoOnAfter(Army& aArmy, size_t aPlace) noexcept;
    [[nodiscard]] std::string WriteNext() const noexcept;
    bool ReadNext(const std::vector<std::string>& acWord) noexcept;
    void CountNew(size_t aPlace, uint8_t aSide, const BattleSide::Mix& acAre, double aCount) noexcept;
    void TakeNew(size_t aPlace, double aLeft) noexcept;
    [[nodiscard]] double NewAt(size_t aPlace) const noexcept; // trained for a gather point, and still in there
    void WatchPoints() noexcept;
    uint32_t FeedAtSpot(uint8_t aSide, uint32_t aArmy, uint32_t aCount, size_t aFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept;
    void ForgetRiders(uint32_t aArmy) noexcept;
    void HearNow(uint32_t aOrder) noexcept;
    void LeaveField(Army& aArmy) noexcept;
    [[nodiscard]] bool MayOrder(uint32_t aArmy, uint8_t aSide, std::string& aWhyNot) noexcept;
    bool SendToSpot(Army& aArmy, double aX, double aY, bool aIsExact = false) noexcept;
    void EnterCave(Army& aArmy, uint8_t aCave) noexcept; // they walk up to it from the road
    void LeaveCave(Army& aArmy) noexcept;                // and out of it again, back down
    [[nodiscard]] uint32_t SpurTo(const WorkSpot& acSpot) const noexcept; // the lookout place (and one more) one walks up to for that. 0: none
    static void Force(Army& aArmy) noexcept;
    void NeverHide(const Army& acArmy) noexcept; // a point of a patrol route near a cave is no order to hide in it
    void StopChase(Army& aArmy) noexcept;
    void GoIn(Army& aArmy, size_t aPlace) noexcept;
    void WatchAid(double aSeconds) noexcept;
    void CallPosts(size_t aPlace) noexcept; // somebody raises his flag there
    bool HelpFrom(Army& aArmy, size_t aPlace) noexcept;
    static void Run(Army& aArmy, bool aIsOn) noexcept;
    static void StartAid(Army& aArmy, size_t aPlace) noexcept;
    bool StayOutside(Army& aArmy) noexcept;
    // Where the road into a place reaches its borders, for somebody who comes from there
    [[nodiscard]] static std::optional<BattleRoad::Place> BorderOf(size_t aPlace, const BattleRoad& acRoad) noexcept;
    [[nodiscard]] static std::optional<BattleRoad::Place> BorderFor(const Army& acArmy, size_t aPlace) noexcept;
    void BackToDuty(Army& aArmy) noexcept;
    [[nodiscard]] size_t DutyFor(uint8_t aSide, double aX, double aY, uint32_t aMen) const noexcept;
    bool JoinStorm(Army& aArmy, size_t aPlace) noexcept;
    bool GoStorm(Army& aArmy, size_t aPlace) noexcept;
    [[nodiscard]] std::vector<std::pair<double, double>> SpotsOf(const std::vector<std::string>& acLines) const noexcept; // of orders for later
    [[nodiscard]] bool IsWantedAway(size_t aPlace) const noexcept; // whoever is trained there goes to a place that is attacked
    [[nodiscard]] static bool IsKeen(const Army& acArmy) noexcept;
    [[nodiscard]] std::string WriteCommands() const noexcept;
    bool ReadCommands(const std::vector<std::string>& acWord) noexcept;
    double m_commandsIn{}, m_raidsIn{};
    std::map<uint8_t, double> m_raidedAt; // hours, by side
    [[nodiscard]] bool IsSameSpot(const WorkSpot& acOne, const WorkSpot& acOther) const noexcept;
    uint32_t SendOut(uint8_t aSide, uint8_t aFrom, const Kinds& acMen, const std::vector<WorkSpot>& acWorks, const std::string& acPlayer, std::string& aWhyNot, uint32_t aLeast = 4) noexcept;
    [[nodiscard]] std::string WriteMeetings(const std::function<std::string(size_t)>& acWordOf) const noexcept;
    bool ReadMeetings(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlaceOf) noexcept;
    void MendTower(Outpost& aPost, double aPart) noexcept;
    [[nodiscard]] std::string WriteWorks(const std::function<std::string(size_t)>& acWordOf) const noexcept;
    bool ReadWorks(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlaceOf) noexcept;
    struct Auto
    {
        double In{};
        uint32_t Posts{}, Filled{};
        std::map<size_t, uint32_t> Holes; // empty posts, by the barracks closest to them
        std::map<std::tuple<int, int, int>, double> Sent; // when somebody may be sent to that post again
    };
    std::map<uint8_t, Auto> m_autos;
    std::map<uint8_t, uint8_t> m_habitsOff; // bits of Habit, by side
    std::set<uint8_t> m_autoOff; // sides whose player wants to send everybody himself
    std::set<uint8_t> m_rescueOff; // sides that switched their rescue parties off
    std::map<std::pair<uint8_t, size_t>, double> m_rescueAsked; // hour until which nobody new sets out for that place
    std::vector<std::pair<uint8_t, size_t>> m_rescuesSent;      // who set out for where, for the War Table to say
    bool m_fillsPosts{}; // while it does
    bool m_byHand{};
    void FillPosts(double aSeconds) noexcept;
    [[nodiscard]] std::string WriteAuto() const noexcept;
    void KeepWorks() noexcept;
    void SendLookout(uint8_t aSide, uint8_t aFrom, const SquadOrder& acOrder, const std::string& acPlayer) noexcept;
    void PayOutpost(SquadOut& aSquad) noexcept;
    [[nodiscard]] std::string WriteOutposts(const std::function<std::string(size_t)>& acWordOf) const noexcept;
    bool ReadOutposts(const std::vector<std::string>& acWord) noexcept;
    struct RallyOf : Rally
    {
        double Since{}, Together{}; // seconds: since somebody called for it, and since all are there
        double Until{};             // the hour until which anybody waits
        bool IsFromBothSides{};     // everybody on his own road, and they storm at the same time
    };
    std::map<uint32_t, RallyOf> m_rallies;
    uint32_t m_lastRally{};
    std::vector<Helped> m_helped;
    uint32_t SendMen(uint8_t aSide, uint8_t aFrom, const Kinds& acMen, const SquadOrder& acOrder, const std::string& acPlayer, const std::string& acOwnIdea, std::string& aWhyNot) noexcept;
    [[nodiscard]] bool PlanSquad(uint8_t aSide, size_t aFrom, const SquadOrder& acOrder, Route& aRoute, std::string& aWhyNot, bool aIsOut = false) const noexcept;
    [[nodiscard]] Kinds PickMen(uint8_t aSide, size_t aFrom, const Kinds& acWanted, double aMost) const noexcept;
    void TakeMen(uint8_t aSide, size_t aFrom, uint32_t aCount, const Kinds& acMen) noexcept;
    [[nodiscard]] uint32_t FollowMen(const Command& acCommand, Issued& aIssued, std::string& aWhyNot, bool aIsDry) noexcept;
    bool MeetsOthers(Army& aArmy) noexcept; // sets where on its road, false when that doesn't come by there
    void TurnHome(Army& aArmy, const std::string& acSays) noexcept;
    void AddMen(Army& aArmy, uint32_t aMen, const BattleSide::Mix& acMix) noexcept;
    void WatchFollowers() noexcept;
    void WatchRallies(double aSeconds) noexcept;
    void WatchSquads() noexcept;
    void WatchJailbreaks() noexcept;
    uint32_t OpenCells(uint8_t aSide, size_t aPlace) noexcept;
    struct Jailbreak
    {
        double Until{}, Since{-1.}; // forgotten after that hour; since when they storm it
        uint32_t Defenders{};       // as they began
    };
    std::map<std::pair<uint8_t, size_t>, Jailbreak> m_jailbreaks; // side and place
    void FollowJoins() noexcept;
    struct Chief
    {
        float X{}, Y{};
        uint32_t Room{};
    };
    std::map<uint32_t, std::string> m_toPlayer; // group, and to whose platoon it walks
    std::set<uint32_t> m_takenOver;             // groups whose men are in an army now, their walkers are still to go
    std::map<std::string, Chief> m_chiefs;      // where the players are, told every time (BattlePlatoon.inl)
    std::vector<Joined> m_joined;
    void WatchRaids() noexcept;
    void RaidForSlaves(uint8_t aSide) noexcept; // a leader who plays by himself, see Strategy.cpp
    std::map<uint8_t, double> m_nextRaid;       // the hour from which on he thinks of it again
    [[nodiscard]] uint32_t FolkToTake(size_t aPlace) const noexcept;
    std::map<uint32_t, std::vector<uint32_t>> m_routeOrders; // the orders their men went out with
    uint32_t m_lastRoute{};
    void WatchRoutes() noexcept;
    [[nodiscard]] double MostAt(size_t aPost) const noexcept;
    void AppointWhereShort() noexcept;
    void WatchGates(double aSeconds) noexcept;
    void RunCamps(double aSeconds) noexcept;
    void RunTrebuchets(double aSeconds) noexcept;
    void BringBack(size_t aPlace, size_t aEngine, uint32_t aCount) noexcept;
    [[nodiscard]] std::vector<size_t> CampsFor(uint8_t aSide, size_t aFrom) const noexcept;
    // The gates there want a ram, and none waits in a camp they could take one from
    [[nodiscard]] bool LacksRam(uint8_t aSide, size_t aFrom, size_t aTo) const noexcept;
    [[nodiscard]] bool LacksRam(uint8_t aSide, size_t aTo) const noexcept; // from none of their places
    // One is being made, or they have it begun now
    [[nodiscard]] bool AwaitsRam(uint8_t aSide) const noexcept;
    bool OrderRam(uint8_t aSide) noexcept;
    Gates m_gates;
    void KeepFolk(double aSeconds) noexcept;
    std::map<uint32_t, FolkMan> m_folkMen; // by number in FolkList.inl
    std::map<uint8_t, FolkOrder> m_folkOrders; // by place
    std::map<size_t, SiegeCamp> m_siegeCamps; // by city, those where something was made
    std::set<size_t> m_battled;
    std::set<uint32_t> m_equipped; // armies for whom it's decided what goes along
    std::map<uint32_t, Trebuchet> m_trebuchets;
    std::vector<Stone> m_stones;
    std::vector<Gates::HouseBlow> m_rammed;
    std::vector<RungBell> m_rungBells;
    double m_campsIn{30.};
    // The leaders look at the map (Strategy.cpp)
    void Plan() noexcept;
    void PlanFor(uint8_t aSide) noexcept;
    void TakeBack(uint8_t aSide, const std::function<bool(size_t)>& acStill, std::map<size_t, uint8_t>& aByLeader, std::map<size_t, uint8_t>& aSet) noexcept;
    double m_planIn{20.};
    std::map<size_t, uint8_t> m_aiPaused, m_aiHeld; // of m_paused and m_held, what a leader did by himself
    std::map<size_t, std::pair<uint8_t, BattleSide::Mix>> m_mix; // place, whose word it was, the weights
    std::map<size_t, std::pair<uint8_t, WarMix::Men>> m_stock;   // place, whose men they are, and how they're shared out between the kinds
    std::map<std::pair<uint8_t, uint8_t>, BattleSide::Mix> m_met; // who had whom against them last, and what those were
    std::map<size_t, uint32_t> m_leaderless;                            // commanders a place is short of
    PlayedSides m_played;                                               // sides that a player gives orders
    double m_appointsIn{};
    struct Named // an Officer, the way he's kept
    {
        uint32_t Id{};
        uint8_t Side{};
        std::string Name;
        size_t Home{BattleRoad::kPlaces}, At{BattleRoad::kPlaces}; // where the army goes, or went last
        uint32_t Army{}, Slot{0xFFFF}, Men{};                      // his platoon in there, or at the place
        JoinRule Rule{};
        bool IsCouncil{}, WasTold{}, HasFought{}; // a player set his rule. He was in a fight since he left
    };
    static std::vector<Kinds> Share(Kinds& aMen, const std::vector<std::pair<uint32_t, JoinRule>>& acWho, bool aIsForced) noexcept;
    [[nodiscard]] std::vector<Named*> AtHome(uint8_t aSide, size_t aPlace) noexcept;
    [[nodiscard]] std::vector<Kinds> SharesAt(uint8_t aSide, size_t aPlace, const std::vector<Named*>& acWho, Kinds& aLoose) const noexcept;
    [[nodiscard]] Officer Describe(const Named& acOne, const Kinds& acHas) const noexcept;
    [[nodiscard]] static std::string RankOf(uint8_t aSide) noexcept;
    Named& Raise(uint8_t aSide, size_t aHome) noexcept;
    void Falls(uint32_t aId, size_t aWhere) noexcept;
    [[nodiscard]] bool Survives(const Named& acWho, const Army* apArmy) noexcept;
    [[nodiscard]] std::vector<March::Platoon> Line(uint8_t aSide, size_t aFrom, uint32_t aMen, const BattleSide::Mix& acMix, uint32_t aArmy) noexcept;
    void LineUp(Army& aArmy) noexcept;
    void NameThem(Army& aArmy) noexcept;
    void StayBehind(const Army& acArmy, size_t aPlace) noexcept;
    void SeatCouncils() noexcept;
    void ArrangeOfficers() noexcept;
    [[nodiscard]] bool IsUnderSiege(size_t aPlace) const noexcept;
    [[nodiscard]] Command WithOfficers(const Command& acCommand) const noexcept;
    [[nodiscard]] std::string OfficersAsText(const std::function<std::string(size_t)>& acWord) const noexcept;
    bool ReadOfficers(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlace, const std::function<std::optional<uint8_t>(const std::string&)>& acSide) noexcept;
    void AfterReading() noexcept;
    std::vector<Named> m_officers;
    std::vector<std::pair<uint32_t, uint32_t>> m_picked; // of the next army that leaves: Named::Id and how many he takes along
    std::map<std::string, JoinRule> m_joins;   // account
    std::map<uint8_t, std::string> m_ledBy;    // side, account
    std::map<uint8_t, Kinds> m_lent;
    std::vector<std::pair<uint8_t, Kinds>> m_back;
    uint32_t m_lastOfficer{};
    double m_officersIn{}, m_ridesAt{}, m_arrangesAt{};
    std::map<uint32_t, Issued> m_issued;
    std::map<size_t, uint8_t> m_paused, m_held; // place, and whose word it was
    mutable std::map<uint8_t, Saving> m_saves;
    std::map<size_t, AutoQueue> m_queues; // by place
    std::set<uint8_t> m_endless;          // sides that train without end while they are in a raid
    std::set<uint8_t> m_spyByHand;
    std::map<uint8_t, uint8_t> m_spyAvoids;
    std::map<uint8_t, double> m_nextSpy; // the hour a leader pays for another one
    std::map<size_t, double> m_busy;     // new soldiers by place, fading
    struct Retort // to somebody who trains and trains
    {
        uint8_t Whose{};
        size_t Place{}, Gathers{};
        double Until{};
    };
    std::map<uint8_t, Retort> m_retorts;
    double m_spiesLookIn{};
    void AutoSpies(double aSeconds) noexcept;
    void PassBusy(double aHours) noexcept;
    void HaveSpies(uint8_t aSide, size_t aFrom, uint32_t aCount, const std::string& acPlayer) noexcept;
    [[nodiscard]] std::string WriteSpyAuto() const noexcept;
    bool ReadSpyAuto(const std::vector<std::string>& acWord) noexcept;
    void CountQueued(size_t aPlace, int aKind) noexcept;
    [[nodiscard]] std::string WriteQueues(const std::function<std::string(size_t)>& acWord) const noexcept;
    bool ReadQueues(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlace) noexcept;
    bool TakeBack(Army& aArmy) noexcept; // too late to help: those who came for it gather close by and go for it together
    [[nodiscard]] double HelpFor(size_t aPlace) const noexcept; // men of its lord who come from around it once the bell rings
    [[nodiscard]] uint32_t BeatenAt(uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] double Longs(uint8_t aSide, size_t aGoal) const noexcept; // how much more than others they want that one
    [[nodiscard]] double Draws(uint8_t aSide, size_t aGoal, uint32_t* apOwn = nullptr) const noexcept; // for who is held there: 1, or some more
    std::map<uint8_t, Heart> m_hearts;
    struct Wished
    {
        uint8_t Side{};
        BattleSide::Mix Mix{};
        double Until{};
    };
    std::map<size_t, Wished> m_wishedMix; // by place
    std::optional<size_t> m_leavesFrom;   // where the courier of an order sets out, when that isn't the leader's seat
    std::map<std::pair<uint8_t, uint8_t>, double> m_trainAsked; // who asked whom to train, and at which hour
    struct Bell
    {
        uint8_t Side{};
        double Until{}; // hours
        bool Holds{};   // it was the bell that keeps them in
        bool FolkOut{}; // the War Table sent the villagers back to work since it rang
    };
    std::map<size_t, Bell> m_bells;
    struct House
    {
        double Lost{}, Share{1.}, Hours{-1.}; // health that is gone, and the work left: below 0 nobody has paid for it
        bool IsKnown{};                       // SetBarracks tells how it stands
    };
    std::map<size_t, House> m_houses; // only those that aren't whole
    std::vector<Burst> m_bursts;
    std::map<std::pair<size_t, size_t>, double> m_burstIn; // place and flag, seconds until the next
    [[nodiscard]] double ShareOf(size_t aPlace) const noexcept;
    [[nodiscard]] uint32_t OpenAt(size_t aPost) const noexcept; // barracks of it that can be used
    void WatchBarracks(double aSeconds) noexcept;
    void Rebuild(double aHours) noexcept;
    std::vector<Spy> m_spies;
    std::map<std::pair<uint8_t, size_t>, std::pair<double, std::vector<HeldOne>>> m_heldSeen; // side and place: the hour, and who
    std::set<std::string> m_joining, m_recruited;
    struct Lead
    {
        std::optional<size_t> Chosen; // the place he moved to
        uint8_t FledFrom{};           // 1 + the side that drove them out, while they're on the way home
        Seat::State Is{};
        size_t Start{}, To{};         // of his way
        double Way{};
        uint32_t Army{}, Men{}, Asked{}; // he's with, how many they were a second ago, and the last army he thought about
        bool IsHomeward{};            // they were done and on the way back
        double DeadUntil{-1.}, JoinedAt{-1e9}, MovedAt{};
    };
    std::map<uint8_t, Lead> m_leads;
    std::map<std::pair<uint8_t, uint8_t>, Sighting> m_sightings; // who saw whose. Hours is when
    void SetHome(Spy& aSpy) const noexcept;
    void WatchLeaders(double aSeconds) noexcept;
    void MoveLeaders(double aHours) noexcept;
    void See(uint8_t aSide, uint8_t aTarget) noexcept;
    uint32_t m_lastSpy{};
    std::vector<Thief> m_thieves;
    uint32_t m_lastThief{};
    std::set<uint32_t> m_shown;                  // squads that somebody can see
    std::set<uint32_t> m_shownSpies, m_shownHunters, m_heldShadows; // the last with 0x80000000 for a thief
    std::map<uint8_t, double> m_shadowsAsked;    // hour until which a leader doesn't think about scouts and hunters again
    [[nodiscard]] bool PlanRoam(uint8_t aSide, size_t aFrom, Roam& aRoam) const noexcept;
    void HomeByRoam(uint8_t aSide, size_t aHome, Roam& aRoam) const noexcept;
    Roam::Step GoRoam(uint8_t aSide, size_t aHome, Roam& aRoam, double aSpeed, double aSeconds) const noexcept;
    void WalkScout(Spy& aSpy, double aSeconds) noexcept;
    bool WalkHunter(Thief& aThief, double aSeconds) noexcept;
    bool RunsForIt(Spy& aSpy, double aSeconds) noexcept;
    void SpyFell(Spy& aSpy, uint8_t aBy, const std::string& acHow) noexcept;
    void PlanShadows() noexcept;
    [[nodiscard]] std::string WriteRoams(const std::function<std::string(size_t)>& acWordOf) const noexcept;
    bool ReadRoam(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlaceOf) noexcept;
    std::map<uint8_t, std::string> m_leadersHeld; // side, the captive's key
    struct Deposed
    {
        size_t Place{};
        bool IsSeen{}; // of a player: they were seen behind bars
    };
    std::map<std::pair<uint8_t, std::string>, Deposed> m_deposed; // side, account (empty: the lord)
    std::vector<Loose> m_loose;
    std::vector<LockUpCall> m_lockUps;
    [[nodiscard]] bool IsDeposedKey(const std::string& acKey) const noexcept; // that captive is a lord their own locked up
    std::map<uint8_t, double> m_thiefAsked;      // hour until which a leader doesn't think about them again
    std::map<uint8_t, double> m_boughtBack;      // hour until which a leader doesn't offer gold for himself again
    [[nodiscard]] Jailed JailedOf(const Captives::Captive& acOne) const noexcept;
    [[nodiscard]] Jailed JailedOf(const HeldPlayer& acOne) const noexcept;
    [[nodiscard]] double ThiefSeenChance(const Thief& acThief, bool aIsGuest) const noexcept;
    bool LeaderEnded(const std::string& acKey, bool aIsDead) noexcept;
    bool HeadFalls(uint8_t aSide, uint8_t aWinner, size_t aPlace) noexcept;
    // Their city is a player's now: they shout, and leave for home with up to kFleeMost of those who are left. False: nowhere to go
    bool LeaderFlees(uint8_t aSide, uint8_t aBy, size_t aCity, uint32_t aLeft) noexcept;
    std::optional<uint32_t> m_flightMen;      // set while a city falls in a battle: so many of its defenders are left
    std::map<uint8_t, size_t> m_prisonHomes;  // what SetHomeCity chose
    [[nodiscard]] double HeadDraws(uint8_t aSide, size_t aGoal) const noexcept;
    [[nodiscard]] std::string WriteHeads(const std::function<std::string(size_t)>& acWordOf) const noexcept;
    std::map<std::string, std::pair<uint8_t, double>> m_ordered;                      // login: for whom, and when last
    std::map<std::pair<uint8_t, std::string>, std::pair<size_t, double>> m_headsSeen; // who saw which login: where, and when
    void Strike(uint32_t aSquad) noexcept;
    void MoveThieves(double aSeconds) noexcept;
    void PlanRescues() noexcept;
    void RescueOurs(uint8_t aSide) noexcept;
    [[nodiscard]] std::string WriteThieves() const noexcept;
    bool ReadThieves(const std::vector<std::string>& acWord) noexcept;
    uint32_t TakeSpies(const Army& acArmy, uint32_t aCount) noexcept;
    void WatchSpies(double aSeconds) noexcept;
    void CaughtOnRoad(Spy& aSpy, uint8_t aBy) noexcept;
    void TrySpies(double aHours) noexcept;
    void WatchBells() noexcept;
    // Attackers on the road who are seen: the bell rings
    void WatchRoads() noexcept;
    uint32_t m_lastIssued{};
    std::map<uint32_t, Deal> m_deals;
    std::map<Pair, Bond> m_bonds; // every pair is in here
    std::map<Pair, double> m_struck; // hours, when the first one attacked the second one
    double m_envoysAt{};             // hours, when the last ones were sent
    std::map<uint32_t, Envoy> m_envoys;
    std::map<Pair, double> m_askedAt; // hours, when one of the two was asked last
    std::map<uint32_t, Reply> m_replies;
    std::map<uint8_t, Called> m_names;
    std::map<std::pair<uint8_t, std::string>, int8_t> m_standings;
    std::map<std::pair<uint8_t, std::string>, std::pair<double, int>> m_goldGiven; // the day, and the points they got for gold on it
    std::vector<Arrest> m_arrests;
    // Diplomacy.cpp
    struct Levy
    {
        uint8_t Percent{};
        bool IsForced{};
        double Since{}, Paid{}, Today{};
    };
    struct Hurt // what one side has done to the other one lately
    {
        double Deep{}, At{-1e9};
        uint32_t Places{};
        double TookAt{-1e9};
    };
    struct Gifts
    {
        double Since{-1e9}, Points{};
    };
    std::map<std::pair<uint8_t, uint8_t>, Levy> m_levies;       // who pays, to whom
    std::map<std::pair<uint8_t, uint8_t>, Hurt> m_wounds;       // whose, by whom
    std::map<std::pair<uint8_t, uint8_t>, double> m_demandedAt; // hours: of the last answer
    std::map<std::pair<uint8_t, uint8_t>, Gifts> m_gifts;
    std::vector<Campaign> m_campaigns;
    struct Treaty
    {
        double Until{};
        std::set<uint8_t> Sides;
    };
    std::vector<Poll> m_polls;
    std::vector<Treaty> m_treaties;
    std::map<uint8_t, double> m_proposedAt;
    uint32_t m_lastPoll{};
    double m_worldAt{-1e6};                                     // when the last world war began or ended
    uint32_t m_lastCampaign{};
    double m_quietUntil{-1.};
    bool m_isReading{}; // the armies of a saved war set out again while it's read, that begins no war
    std::optional<std::pair<uint8_t, uint8_t>> m_lastWar;
    std::map<std::pair<uint8_t, uint8_t>, double> m_grudges;    // who, against whom, since when
    std::map<std::pair<uint8_t, uint8_t>, double> m_pacts;      // of two without a city, until when
    std::map<std::pair<size_t, size_t>, uint8_t> m_points, m_raisers; // place and flag: which of the attackers captured it, and who stands there
    std::map<uint8_t, double> m_gloom;                          // since when they see no hope
    std::map<Pair, std::vector<Deed>> m_deeds;
    bool m_hasArchFoes{}; // a world saved before update 58 doesn't know of them yet
    std::vector<Demand> m_demands;
    double m_talksAt{-1.};
    void Remember(uint8_t aOne, uint8_t aOther, const std::string& acWhy, double aBy) noexcept;
    [[nodiscard]] size_t CountHeld(uint8_t aSide) const noexcept;
    [[nodiscard]] double WoundsOf(uint8_t aSide, std::optional<uint8_t> aBy = std::nullopt) const noexcept;
    void Wound(uint8_t aSide, uint8_t aBy, double aHow, bool aIsPlace) noexcept;
    [[nodiscard]] std::optional<BattleRoad::Place> PlayerWhoLeads(uint8_t aSide) const noexcept;
    [[nodiscard]] bool IsLedByPlayer(uint8_t aSide) const noexcept;
    [[nodiscard]] bool IsSubdued(uint8_t aOne, uint8_t aOther) const noexcept; // one of them pays the other one tribute
    void PayLevies(uint8_t aSide, double aEarned) noexcept;
    void BeginTribute(uint8_t aPayer, uint8_t aTo, uint8_t aPercent) noexcept;
    void EndTribute(uint8_t aPayer, uint8_t aTo, bool aIsBroken) noexcept;
    [[nodiscard]] size_t MeetingPlace(uint8_t aSide) const noexcept;
    uint32_t SendEnvoy(Demand aDemand) noexcept;
    [[nodiscard]] bool IsEnvoy(uint32_t aOrder) const noexcept;
    void EnvoyIsThere(uint32_t aOrder, bool aIsThere) noexcept;
    void CloseDemand(Demand& aDemand, Demand::State aHow, const std::string& acAnswer) noexcept;
    void Settled(Demand& aDemand, bool aIsYes, const std::string& acWho) noexcept;
    [[nodiscard]] bool IsCalm(uint8_t aOne, uint8_t aOther) const noexcept;
    [[nodiscard]] bool MaySetOut(uint8_t aSide) noexcept;
    [[nodiscard]] bool IsSpared(uint8_t aSide, uint8_t aOther) const noexcept;
    [[nodiscard]] double ChanceAgainst(uint8_t aSide, uint8_t aAgainst) const noexcept;
    [[nodiscard]] double SpareAt(size_t aPlace) const noexcept;
    [[nodiscard]] bool CanMuster(uint8_t aSide) noexcept;
    void CallToArms(uint8_t aSide) noexcept;
    void MakeWar(uint8_t aSide, size_t aPlace) noexcept;
    [[nodiscard]] bool MayAsk(const Campaign& acCampaign, size_t aCamp, uint8_t aOther, std::string& aWhyNot) const noexcept;
    uint32_t SendCall(Campaign& aCampaign, size_t aCamp, uint8_t aOther, double aGold) noexcept;
    void SendCalls(uint32_t aCampaign, size_t aCamp) noexcept;
    [[nodiscard]] double JoinChance(const Demand& acCall) const noexcept;
    void SettleCall(Demand& aCall, bool aIsYes, const std::string& acWho) noexcept;
    void SendAhead(uint8_t aSide, uint8_t aTo, uint8_t aAgainst) noexcept;
    void CountPlace(uint8_t aBy, uint8_t aFrom) noexcept;
    void CountHeldOff(uint8_t aAttacker, uint8_t aBy, size_t aPlace) noexcept;
    void GuestsLeave(size_t aPlace) noexcept;
    void EndCampaign(size_t aIndex, int aWinner, const std::string& acHow) noexcept;
    void WatchCampaigns() noexcept;
    uint32_t OpenPoll(Poll aPoll) noexcept;
    [[nodiscard]] double WantsTreaty(uint8_t aSide, const Poll& acPoll) const noexcept;
    [[nodiscard]] uint8_t PicksCamp(uint8_t aSide, const Poll& acPoll) noexcept;
    void WatchPolls(double aSeconds) noexcept;
    void ClosePoll(size_t aIndex) noexcept;
    void BeginWorldWar(size_t aIndex) noexcept;
    bool WatchWorldWar() noexcept;
    void ThinkOfVotes() noexcept;
    [[nodiscard]] bool IsLandless(uint8_t aSide) const noexcept;
    [[nodiscard]] size_t BandGoal(uint8_t aSide) const noexcept;
    [[nodiscard]] std::pair<double, double> BandFrom(uint8_t aSide, size_t aTown) const noexcept;
    [[nodiscard]] std::vector<uint8_t> BandOf(uint8_t aLead, uint8_t aAgainst, size_t aTown) const noexcept;
    void MakePact(const std::set<uint8_t>& acWho) noexcept;
    void WatchPacts() noexcept;
    void ThinkOfBands() noexcept;
    [[nodiscard]] std::map<uint8_t, uint32_t> WhoCame(size_t aPlace) const noexcept;
    void CountPoints(size_t aPlace, const std::vector<Flagpole>& acBefore, const std::vector<Flagpole>& acNow) noexcept;
    void ForgetPoints(size_t aPlace) noexcept;
    [[nodiscard]] uint8_t WhoGetsIt(size_t aPlace, uint8_t aLead, const std::map<uint8_t, uint32_t>& acCame, const std::map<uint8_t, double>& acLeft) const noexcept;
    void PayHelpers(size_t aPlace, uint8_t aTo, const std::map<uint8_t, uint32_t>& acCame, const std::map<uint8_t, double>& acLeft) noexcept;
    [[nodiscard]] std::string WriteBands() const noexcept;
    bool ReadBands(const std::vector<std::string>& acWords) noexcept;
    [[nodiscard]] std::string WriteVotes() const noexcept;
    bool ReadVotes(const std::vector<std::string>& acWords) noexcept;
    void ThinkOfWar() noexcept;
    [[nodiscard]] std::string WriteCampaigns() const noexcept;
    bool ReadCampaigns(const std::vector<std::string>& acWords) noexcept;
    // Whether they fight somebody together: who joined the same half of a war
    [[nodiscard]] bool GoesAlong(uint8_t aWho, uint8_t aWith, uint8_t aAgainst) const noexcept;
    [[nodiscard]] double BowsTo(uint8_t aSide, uint8_t aTo, uint8_t aPercent) const noexcept;
    void ThinkOfTribute(uint8_t aSide) noexcept;
    void DayOfTalks() noexcept;
    void Negotiate(double aHours) noexcept;
    void WatchEnvoys(double aSeconds) noexcept;
    [[nodiscard]] std::string WriteTalks() const noexcept;
    bool ReadTalks(const std::vector<std::string>& acWords) noexcept;
    std::vector<Exile> m_exiles;
    std::vector<std::string> m_news;
    struct Goal
    {
        size_t To{};
        Purpose Why{};
        bool Marches{};
    };
    std::map<uint32_t, Goal> m_goals; // by army, a second ago
    std::deque<Turned> m_turned;
    uint32_t m_lastTurned{};
    void WatchGoals(double aSeconds) noexcept;
    std::map<std::string, Path> m_paths;
    double m_looksIn{};
    void WatchPaths(double aSeconds) noexcept;
    std::mt19937 m_random{std::random_device{}()};
    double m_hours{}; // that have gone by
    double m_clock{12.}, m_timeScale{20.};
    uint32_t m_lastId{};
};
