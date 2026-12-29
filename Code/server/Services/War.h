#pragma once

#include "Captives.h"
#include "March.h"
#include "Struggle.h"
#include "Treasury.h"

#include <Structs/BattleMuster.h>
#include <Structs/BattleSide.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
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
        uint32_t TinyMuster{20}; // whoever has no city marches with so many
        double TinyGold{130.};  // and this is what comes from home in a day of the game, some 35 soldiers in a week
        uint32_t Raids{5};      // of one side at the same time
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
        bool OrdersRide{true};              // what is told from where the ruler sits gets to the men by courier, and they go when he's there
        bool Councils{true};                // before an attack the men of a leader who plans meet at one place, and their commanders agree who goes in where
        bool WakesUp{true};                 // a neutral side trains fighters after it was attacked
        double RulerAfter{24.};             // hours until the winner has put somebody in the Jarl's place
        // Whoever takes a city may get hold of who ruled it. His side names a new leader who tries to get him back
        double ArrestsRulers{2. / 3.};                             // how often
        std::function<std::string(uint8_t, uint8_t)> RulerKey;     // who that is in the world. Without it nobody is arrested
        double TriesEvery{12.}, Ransom{150.}, BreakOut{0.1};        // hours between two tries, gold, and how often men get him out at night
        double MurderCosts{100.};                                  // gold of a side, for each of their people that a player murders
        double FlagGold{20.};                                      // for a flag that is raised, twice that for each friend who helps
        double Truce{720.};                 // hours that one lasts
        uint32_t Riders{};                  // of the raiders who have horses
        std::vector<bool> IsOpen;           // which cities are attacked, none that is missing here
        March::Rules Road;
        bool HasWagons{};                   // taxes go to the ruler's city on the road, every morning. Off: they are there at once
        Treasury::Rules Money;              // when it's on, a side trains what it can pay
        Captives::Rules Prison;
    };

    struct Army
    {
        uint32_t Id{}; // for its whole life
        uint8_t Side{};
        uint8_t For{};   // who gets the city. Somebody else for those who were hired
        uint32_t Deal{}; // that sent them, 0 for none
        Purpose Why{};
        size_t From{}, To{};
        bool IsFriend{}; // of the players: helpers, whoever a player asked, and those who come to free their own city
        uint32_t Sent{};
        uint8_t Gear{};  // what they wear, a step of Treasury
        std::array<uint8_t, 6> Mix{}; // what their leader had them trained as, all 0: as it comes
        std::optional<uint32_t> Left; // who still fight at the city or in a field, everybody who got there without it
        uint32_t Field{};             // where they fight on the way
        size_t Half{};                // and on which side of it
        uint32_t Hunts{};             // the army they go to meet
        std::set<uint32_t> Passed;    // whom they saw and let go
        bool IsMet{};                 // whether anybody comes out to meet them is decided
        double Waits{}; // seconds until they set out
        March Walk;
        size_t Then{BattleRoad::kPlaces}; // they take what's on their way first, and go on to there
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
        bool Joins{};                 // an ally called them over: where they get to they stay, as his men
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
        double ThinksAt{}, LooksAt{}, RaidsAt{-1.}, SoreUntil{-1e9};
        std::map<size_t, Report> Known; // by place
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
        };
        Kind What{};
        uint8_t Side{};
        std::string Player; // empty: the side's leader
        uint8_t Target{}, From{};
        uint16_t Count{}; // 0: all who can go
        std::string To;   // the account of a player who is one of the side's commanders and leads them himself. Empty: whoever commands them there
        // Men of an ally are called over for good: Side is that ally, From one of its places, Target a place of whoever calls them.
        // Only those who stand around there with nothing to do, and never while somebody comes for that place. Nobody can have
        // an ally train men for him (29/12 23:15)
        bool IsRecruit{};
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
    // 0 when it's refused, and why
    uint32_t Issue(const Command& acCommand, std::string& aWhyNot) noexcept;
    // The hours in which those who hide from the day don't go out
    [[nodiscard]] bool IsDaylight() const noexcept;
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
    // Those of them who play right now, and where they are under the sky. Once a second
    void SetPresent(std::map<std::string, BattleRoad::Place> aWho) noexcept { m_present = std::move(aWho); }
    struct Callout // so many of those around a player fall in with him, now
    {
        std::string Who;
        uint32_t Men{};
    };
    [[nodiscard]] std::vector<Callout> TakeCallouts() noexcept { return std::exchange(m_callouts, {}); }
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
    };
    [[nodiscard]] std::vector<Round> TakeRounds() noexcept { return std::exchange(m_rounds, {}); }
    struct Dispatch // somebody rides with what was told, from where their ruler sits to where the commander is who gets it
    {
        uint32_t Order{};
        uint8_t Side{};
        size_t From{}, To{};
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
    // One group of them is back, with so many. 0: nobody is
    void EndRound(uint32_t aOrder, uint8_t aSide, size_t aFrom, uint32_t aMen) noexcept;
    [[nodiscard]] const std::map<uint32_t, Issued>& GetIssued() const noexcept { return m_issued; }
    bool Give(uint8_t aFrom, uint8_t aTo, double aGold) noexcept;
    // Of shield, sword, greatsword, bow, mage and elite that step out at a place. Elite at most 1 in 10, all 0: as it comes
    bool SetMix(uint8_t aSide, uint8_t aPlace, const std::array<uint8_t, 6>& acWeights) noexcept;
    [[nodiscard]] std::array<uint8_t, 6> MixAt(uint8_t aSide, size_t aPlace) const noexcept;
    [[nodiscard]] std::array<uint16_t, 6> MenByKind(uint8_t aSide, uint8_t aPlace) const noexcept;
    struct Next
    {
        double seconds{-1.}; // below 0: nobody is in the making
        uint8_t kind{};      // BattleSide::Kind, the most common one of the mix
    };
    [[nodiscard]] Next NextOf(uint8_t aSide, uint8_t aPlace) const noexcept;
    // How much more or less than the usual lot such a mix hits, holds and costs
    [[nodiscard]] double AttackFactor(uint8_t aSide, const std::array<uint8_t, 6>& acMix) const noexcept;
    [[nodiscard]] double DefendFactor(uint8_t aSide, const std::array<uint8_t, 6>& acMix) const noexcept;
    [[nodiscard]] double PriceFactor(uint8_t aSide, const std::array<uint8_t, 6>& acMix) const noexcept;
    [[nodiscard]] uint16_t CommandersAt(uint8_t aSide, uint8_t aPlace) const noexcept;
    bool Appoint(uint8_t aSide, uint8_t aPlace, std::string& aWhyNot) noexcept;
    // Commanders of those who wait at one of BattleMuster::All() were killed
    void LoseCommanders(size_t aPost, uint32_t aCount) noexcept;
    void SetPaused(uint8_t aSide, uint8_t aPlace, bool aIsPaused) noexcept;
    [[nodiscard]] bool IsPaused(size_t aPlace) const noexcept { return IsSet(m_paused, aPlace); }
    // Those who wait there stay, whatever their leader thinks of
    [[nodiscard]] bool IsHeld(size_t aPlace) const noexcept { return IsSet(m_held, aPlace); }
    // So many of the men there have to be commanders, they count among them
    [[nodiscard]] uint16_t CommandersNeeded(uint8_t aSide, uint8_t aPlace) const noexcept;

    War() noexcept;

    void SetRules(const Rules& acRules) noexcept;
    [[nodiscard]] const Rules& GetRules() const noexcept { return m_rules; }

    [[nodiscard]] const std::vector<City>& GetCities() const noexcept { return m_cities; }
    [[nodiscard]] City& At(size_t aCity) noexcept { return m_cities[aCity]; }
    [[nodiscard]] const City& At(size_t aCity) const noexcept { return m_cities[aCity]; }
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
    [[nodiscard]] double HomeGold(uint8_t aSide) const noexcept;
    // Cities a side fights for now, or is on the way to
    [[nodiscard]] uint32_t RaidsOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::vector<SetOff> TakeSetOffs() noexcept { return std::exchange(m_setOffs, {}); }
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
    // Who can pay there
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
    void GoHome(uint8_t aSide, double aFighters, size_t aPlace = BattleRoad::kPlaces) noexcept;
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
    std::optional<double> OnMurder(size_t aCity, const std::string& acPlayer) noexcept;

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
    // How a side stands to a player, by their login. Whoever speaks for it counts that, here it's only kept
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
    Army* Send(uint8_t aSide, Purpose aWhy, size_t aFrom, size_t aTo, uint32_t aSoldiers, bool aIsFriend, double aWay = 0., double aWaits = 0., uint32_t aId = 0) noexcept;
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
    [[nodiscard]] std::vector<std::string> TakeNews() noexcept { return std::exchange(m_news, {}); }

    [[nodiscard]] std::string Write() const noexcept;
    void Read(const std::string& acText) noexcept;

    [[nodiscard]] static const char* NameOf(size_t aPlace) noexcept;
    [[nodiscard]] static const char* NameOf(Relation aRelation) noexcept;
    // A city or a camp by the name it has in the saved world. BattleRoad::kPlaces when there's no such place
    [[nodiscard]] static size_t FindPlace(const std::string& acName) noexcept;

  private:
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
    };
    struct Built // a barracks that wasn't there from the start
    {
        size_t Post{};
        BattleMuster::Door Door;
    };

    // One second at the barracks: who comes out, and who goes
    void Recruit(double aSeconds) noexcept;
    void SendOut() noexcept;
    bool Raid(uint8_t aSide, const std::vector<size_t>& acReady) noexcept;
    // Whoever has nothing left comes back after a while
    void Return(uint8_t aSide) noexcept;
    // Who goes along against somebody, and from where
    [[nodiscard]] std::vector<std::pair<uint8_t, size_t>> PartnersFor(uint8_t aSide, uint8_t aAgainst, size_t aGoal) const noexcept;
    // The chance a ruler wants to see
    [[nodiscard]] double Dares(uint8_t aSide) const noexcept;
    // Those who can go from one place, all of the side without barracks
    [[nodiscard]] double WhoCanGo(uint8_t aSide, size_t aFrom) const noexcept;
    [[nodiscard]] Bond& BondOf(uint8_t aOne, uint8_t aOther) noexcept;
    void BringCloser(uint8_t aOne, uint8_t aOther, double aBy) noexcept;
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
    void MakePact(uint8_t aSide) noexcept;
    // Whoever lost and could run
    void Retreat(uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aSoldiers) noexcept;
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
    // Who is close enough hears of it and comes back
    void TellByCourier(double aSeconds) noexcept;
    // The captain of a town that more come against than stand there sends a guard off for help
    void CallForHelp() noexcept;
    void SendBands(double aSeconds) noexcept;
    void FightInFields(double aSeconds) noexcept;
    void EndField(Field& aField) noexcept;
    void Join(Army& aArmy, Field& aField, size_t aHalf) noexcept;
    [[nodiscard]] uint32_t CountIn(const Field& acField, size_t aHalf) const noexcept;
    [[nodiscard]] double StrengthIn(const Field& acField, size_t aHalf) const noexcept;
    void Regroup(Army& aArmy) noexcept;
    void ChooseRuler(size_t aCity) noexcept;
    [[nodiscard]] bool TakePrisoner(size_t aCity, uint8_t aSide, uint8_t aNumber, uint8_t aWinner) noexcept;
    void FreeRulers() noexcept;
    void AddStanding(uint8_t aSide, const std::string& acPlayer, int aBy) noexcept;
    void PayFlags(size_t aPlace, const std::vector<Flagpole>& acBefore, const std::vector<Flagpole>& acNow) noexcept;
    void KeepDeals() noexcept;
    void EndDeal(Deal& aDeal, Deal::Step aHow, const std::string& acWhyNot = {}) noexcept;
    void StormCamp(Army& aArmy) noexcept;
    // An hour at most: what comes in, and what it's spent on
    void Supply(uint8_t aSide, double aHours) noexcept;
    void SendWagons() noexcept;
    void KeepCaptives(double aHours) noexcept;
    // Somebody is sent out for people on the roads of an enemy
    void SendBand(uint8_t aSide) noexcept;
    // Whoever takes a place finds gold there
    void Plunder(size_t aPlace, uint8_t aFrom, uint8_t aTo, std::optional<uint8_t> aAlong = std::nullopt) noexcept;
    [[nodiscard]] March::Outcome Settle(uint32_t aAttackers, double aTheirs, uint32_t aDefenders, double aOurs) noexcept;
    [[nodiscard]] std::optional<Siege>& SiegeAt(size_t aPlace) noexcept;
    [[nodiscard]] double StrengthOfAttackers(size_t aPlace) const noexcept;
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
    std::vector<Column> m_columns;
    std::vector<Errand> m_errands;
    double m_wagonsAt{-24.}; // hours, when the last ones left
    Captives m_captives;
    std::vector<Captives::Release> m_released;
    std::map<size_t, std::vector<Captives::Captive>> m_outside; // by city
    std::map<uint8_t, double> m_bandAt; // by side, hours until the next one
    std::vector<City> m_cities;
    std::vector<City> m_villages; // from BattleRoad::kVillages on
    std::vector<Camp> m_camps; // one for each side
    std::list<Army> m_armies;
    struct Courier
    {
        uint32_t Army{};
        size_t Town{};
        double In{}; // seconds until he's there
    };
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
    std::vector<Callout> m_callouts;
    std::vector<Round> m_rounds;
    std::vector<Dispatch> m_dispatches;
    struct Riding
    {
        double Latest{}; // seconds until it's there without anybody having seen him
        size_t To{};
    };
    std::map<uint32_t, Riding> m_riding; // by order
    std::vector<Word> m_words;
    struct Operation // an attack of a leader who plans, before anybody marches
    {
        size_t Goal{}, Stage{};
        std::vector<uint32_t> Comes;                      // armies on the way to where they meet
        std::vector<std::pair<uint8_t, size_t>> Partners; // allies, they leave from their own places when the others do
        double Since{};                                   // seconds
        double Talks{-1.};                                // seconds of their council that are left. Below 0: they aren't all there yet
    };
    std::map<uint8_t, Operation> m_operations; // by side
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
    [[nodiscard]] double MostAt(size_t aPost) const noexcept;
    void AppointWhereShort() noexcept;
    // The leaders look at the map (Strategy.cpp)
    void Plan() noexcept;
    void PlanFor(uint8_t aSide) noexcept;
    void TakeBack(uint8_t aSide, const std::function<bool(size_t)>& acStill, std::map<size_t, uint8_t>& aByLeader, std::map<size_t, uint8_t>& aSet) noexcept;
    double m_planIn{20.};
    std::map<size_t, uint8_t> m_aiPaused, m_aiHeld; // of m_paused and m_held, what a leader did by himself
    std::map<size_t, std::pair<uint8_t, std::array<uint8_t, 6>>> m_mix; // place, whose word it was, the weights
    std::map<size_t, uint32_t> m_leaderless;                            // commanders a place is short of
    std::set<uint8_t> m_played;                                         // sides that a player gives orders
    double m_appointsIn{};
    std::map<uint32_t, Issued> m_issued;
    std::map<size_t, uint8_t> m_paused, m_held; // place, and whose word it was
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
    std::vector<Arrest> m_arrests;
    std::vector<Exile> m_exiles;
    std::vector<std::string> m_news;
    std::mt19937 m_random{std::random_device{}()};
    double m_hours{}; // that have gone by
    double m_clock{12.}, m_timeScale{20.};
    uint32_t m_lastId{};
};
