#pragma once

#include <Structs/CommanderWords.h>

#include <Messages/NotifyBattle.h>
#include <Messages/NotifyOutposts.h>
#include <Messages/NotifyShadows.h>
#include <Messages/NotifySquad.h>
#include <PlayerCharacter.h>
#include <Services/BattleBoard.h>
#include <Services/CompassService.h>
#include <Services/SquadWheel.h>
#include <Services/WarWords.h>
#include <Structs/BattleMuster.h>
#include <Structs/BattleSide.h>
#include <Structs/WarPowers.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct BattleGround;
struct TESWorldSpace;
struct BattleRoad;
struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;
struct DisconnectedEvent;
struct ActorRemovedEvent;
struct NotifyChatMessageBroadcast;

/**
 * @brief A battle for a city as this game sees it. The server says how many come and from where (see Battle there), the game
 * lets the ones it runs hunt: whoever has nobody to fight goes on to the next part of the city, and for whoever is close.
 * It also gives the people their way to safety and draws how the battle stands.
 *
 * Armies come on foot (see March on the server). Whoever is close to one has some of its soldiers in their game: those walk along the
 * road and only fight who gets in their way. And a city that belongs to somebody else has no guards of its own.
 */
struct CityGate;

struct BattleService
{
    BattleService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~BattleService() noexcept = default;

    TP_NOCOPYMOVE(BattleService);

    // The city is being raided: the ones the game protects can die too, and children where the server allows it
    [[nodiscard]] static bool IsHunted(uint32_t aFormId) noexcept;
    // What is left of a soldier's blow at somebody they want alive
    [[nodiscard]] static float HoldBack(uint32_t aHitter, uint32_t aFormId, float aDamage, float aHealth) noexcept;
    [[nodiscard]] static bool AreChildrenHunted() noexcept;
    // For tests: whether those in front of a shut gate turn to an enemy on their own side of it
    static inline std::atomic<bool> s_turnsToBeside{true};
    static inline std::atomic<int> s_gapWay{0}; // for tests: 1 sent to the gap once and not every 4 s, 2: and whoever waits stands clear of the way, 9: as if there were no towers
    static inline std::atomic<bool> s_tracesGap{false}; // every step of those in front of a gap, in the log
    static inline std::atomic<int> s_pushesOn{3}; /* push61 */ // 1: through a gap without a look at anybody, 2: also past those who have enough at them already, 3: and at a shut gate
    static inline std::atomic<bool> s_holdsGate{true}; // and whether the others stay inside
    static inline std::atomic<bool> s_linesUp{true};   // and whether those outside stand in rows
    // This game just brought them out of their house, so where the server had them before doesn't count
    [[nodiscard]] static bool IsLedOut(uint32_t aFormId) noexcept;
    // A soldier on either side while the battle goes on: they have no time for a word
    [[nodiscard]] static bool IsFighting(uint32_t aFormId) noexcept;
    // Under Sovngarde Waits: no blow takes their last health
    [[nodiscard]] static bool IsUndying(uint32_t aFormId) noexcept;
    // A leader, or a player who commands for an enemy of the soldier who strikes: they go down, and don't die of it (BattleHeads.inl)
    [[nodiscard]] static bool OnlyGoesDown(Actor* apWho, Actor* apHitter) noexcept;
    static void WentDown(Actor* apWho) noexcept;
    static void WasAttacked(const Actor* apBy) noexcept; // somebody hit this player, or goes for them
    static void HitByPlayer(const Actor* apBy, bool aKills) noexcept; // another player struck this one: the server decides about an arrest
    // A leader who lost their city (BattleHeads.inl): down to their last 15% they give up. What of a blow gets through to them
    [[nodiscard]] static float LeaderHolds(Actor* apWho, float aHealth, float aDamage) noexcept;
    [[nodiscard]] static bool HasGivenUp(uint32_t aFormId) noexcept;
    // How a soldier is, by his rank and for himself. Empty: nobody in particular
    [[nodiscard]] std::string NatureOf(const Actor* apSoldier) const noexcept;
    static void ClearFleeing() noexcept;
    static void SetFleeing(uint32_t aFormId, uint8_t aSide) noexcept;
    [[nodiscard]] bool IsFriendSoldier(const Actor* apSoldier) const noexcept;
    // One of the war's soldiers or of somebody's platoon: he is never set down anywhere, he walks (1/1/2027)
    [[nodiscard]] bool IsASoldier(uint32_t aFormId) const noexcept;
    // In a battle that is on: 2 a soldier who should be fighting, 1 one who keeps to what they were told (a row, hiding, given up), 0 neither
    [[nodiscard]] uint8_t FightDuty(uint32_t aFormId) const noexcept;
    [[nodiscard]] bool MayBeHeld(uint32_t aFormId) const noexcept;  // nobody of a player's and nobody on an errand of the battle
    [[nodiscard]] bool HoldsGround(uint32_t aFormId) const noexcept; // of the side whose city is fought over
    [[nodiscard]] bool IsManOf(uint32_t aFormId, const Actor* apPlayer) const noexcept; // one of that player's platoon
    [[nodiscard]] bool IsFoeSoldier(const Actor* apSoldier) const noexcept;
    [[nodiscard]] static bool IsHead(const Actor* apWho) noexcept;
    static void SetSought(bool aIsSought) noexcept; // this player commands for somebody
    // The same at any time. Whoever kills one of them is believed, and nobody of them gets up again
    // A blow of this player that wasn't meant for this one: in a fight with others, or a kick in passing. It has no consequences then
    [[nodiscard]] bool TakesAsStray(uint32_t aFormId, bool aIsBareHanded) noexcept;
    [[nodiscard]] bool IsSoldier(Actor* apActor) noexcept;
    // "the Legion", empty for a soldier of no side
    [[nodiscard]] std::string WhoseSoldier(Actor* apActor) noexcept;
    // Who around here belongs on the compass: players, soldiers who are after this player, and the men they lead
    [[nodiscard]] std::vector<CompassService::Mark> ListForCompass() noexcept;
    // Those too who gave up
    [[nodiscard]] bool IsFromWar(Actor* apActor) noexcept;
    // To a place of their own, on the way the game finds itself. The next place has to be another spot, or they don't set out again
    static constexpr size_t kSpots = 32;
    bool LeadTo(Actor* apActor, size_t aSpot, const NiPoint3& acPlace, int32_t aRank = -1) noexcept;
    [[nodiscard]] bool IsSeen(const NiPoint3& acPlace) const noexcept; // by any player
    bool PutUnseen(Actor* apActor, const NiPoint3& acPlace) noexcept; // there, if nobody sees either place
    // The men of patrols around somebody and their side, the closest first. Nobody while they've just seen an enemy (NpcSteel.inl)
    [[nodiscard]] std::vector<std::pair<Actor*, uint8_t>> PatrolNear(const Actor* apWho, float aReach) noexcept;
    struct Minds
    {
        Actor* pMan{};
        uint8_t Side{}, Whose{}, Cloth{}; // Cloth as in ColorList.inl
    };
    // Guards and soldiers around the own player who are at war with a side whose clothes they wear, the closest first (NpcColors.inl)
    [[nodiscard]] std::vector<Minds> WhoMinds(Actor* apMe, const std::map<uint8_t, int>& acWears, int aLeast, float aReach) noexcept;
    // While they're led they start no fight of the game's own. Afterwards they go on to where they were going
    void SetLed(Actor* apActor, bool aIsLed) noexcept;
    // For tests: everybody in it as this game sees them, by their number on the server to compare with the other game
    [[nodiscard]] std::string Report() noexcept;
    // One of those who want into the city. BattleGates.cpp
    [[nodiscard]] bool IsStorming(uint32_t aFormId) const noexcept;
    // One of those whose place it is, while all of its gates are shut: he doesn't walk out to the enemy
    [[nodiscard]] bool HoldsInside(uint32_t aFormId) const noexcept;
    // The command wheel without a mouse, see BattleSquads.inl
    void TestWheel(const std::string& acWhat) noexcept;
    // Whether that is an order for the men this player leads. The microphone asks, so that it isn't lost when nobody is near
    [[nodiscard]] bool IsOrder(const std::string& acText) noexcept;
    // Or to the commanders of the side they serve: the server knows who of them hears it, and nobody else answers
    [[nodiscard]] bool IsForCommanders(const std::string& acText) const noexcept { return m_battle.Commands != 0xFF && !CommanderWords::Read(acText).empty(); }

    // Hands and feet of everybody on the ladder of an outpost, right before a picture is drawn (BattleOutposts.inl)
    void PoseOnLadders() noexcept;
    // Outposts can be brought down (31/12/2026 14:05). GateService has the blows and the bars
    [[nodiscard]] static bool HasTowers() noexcept;
    [[nodiscard]] uint32_t TowerOf(uint32_t aRefId) const noexcept;             // whose wood that is, 0 for nobody's
    [[nodiscard]] uint32_t TowerBefore(const TESObjectREFR* apWho) const noexcept; // the one somebody stands in front of
    struct TowerLabel
    {
        std::string Name, Detail;
        float Part{};
        bool IsMending{};
    };
    [[nodiscard]] std::vector<TowerLabel> TowerLabels() const noexcept;

    // For the watcher (NpcWatchService), all of it in BattleWatch.inl
    struct Duty
    {
        bool IsOurs{};   // a soldier of the war, or somebody's man
        bool IsParty{};  // a player leads him
        bool IsCalm{};   // told to start nothing: weapons away, lying in wait, a captive, given up
        bool IsPlaced{}; // stands or is moved just as it's meant to be: in a row, up a ladder, at work, on a horse
        bool IsInBattle{};
        bool HasGoal{};  // on the way To
        bool HasPost{};  // keeps watch at Post
        NiPoint3 To{}, Post{};
        std::string Where; // the name of where he's going, empty when it has none
    };
    [[nodiscard]] Duty DutyOf(Actor* apActor) noexcept;
    // What he is doing and who told him to, for whoever answers in his name. Empty: nothing of the war
    [[nodiscard]] std::string DoingOf(Actor* apActor) noexcept;
    // Of the same side or an ally of it, and nobody told one of them to go for the other
    [[nodiscard]] bool AreComrades(const Actor* apOne, const Actor* apOther) noexcept;
    bool GetsOn(Actor* apActor) noexcept;  // stuck: on by another way, see GoRound
    bool GoesOn(Actor* apActor) noexcept;  // what he was told last, said again
    bool GoesBack(Actor* apActor) noexcept; // lets whoever he's after go, and back to his post
    // The name of a commander who has something to say to this player, in large letters. acLine: under it, when he can't say it himself
    void ShowRival(const std::string& acName, const std::string& acLine) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnBattle(const NotifyBattle& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept;
    void OnDraw() noexcept;
    void OnOrder(const NotifyChatMessageBroadcast& acMessage) noexcept;
    void OnSquad(const NotifySquad& acMessage) noexcept;
    void UpdateOrders(std::chrono::steady_clock::time_point aNow) noexcept;

  private:
    using Clock = std::chrono::steady_clock;

    enum class Role : uint8_t
    {
        kNobody,
        kRaider,
        kDefender,
        kPerson,
        kPlayer,
    };
    struct Known
    {
        Role Is{};
        bool CanWalk{};     // comes along the roads. Those who hold a city stay there
        uint8_t Side{0xFF}; // in BattleSide::All
        uint8_t Rank{};     // 2 for a captain, 1 for the best soldiers, one of those takes over when he falls
    };
    struct Column // an army that walks past here
    {
        const BattleRoad* pRoad{};
        std::array<size_t, 16> Stops{}; // which stop of the road each of its markers is at, plus one
        double OnFoot{-1.};             // how far on the road the first of them without a horse is
        double Last{-1.}, LastTo{-1.};  // the last of those who run after them, and as far as he runs
        double Mark{-1.};               // where these run to
        Clock::time_point NextMark{};
        std::set<uint32_t> Members;     // of a patrol, by their number on the server
        bool Halts{};                   // their commander was told to wait where he is
        std::map<uint32_t, NiPoint3> Rows; // and how: everybody's place, by their number on the server
        float Turn{};                   // the way they look then
        uint32_t Lurks{};               // the one of them who crouches there, by his number on the server
        bool Runs{};                    // scouts and couriers
        uint8_t To{0xFF};               // the place at the end of the road
    };
    struct Volunteer // one of the people who fights, and how they were before that
    {
        float Temper{}, Courage{}, Helps{};
        bool IsReady{};
    };
    struct Fighter
    {
        size_t Goal{};
        float LastX{}, LastY{};
        Clock::time_point MovedAt{}, ArrivedAt{}, NextHunt{};
        uint32_t Stuck{};
        float HopX{}, HopY{}; // where the first of their jumps off a spot was, and how many since (GoRound)
        uint32_t Hops{};
        float FightX{}, FightY{}; // where they were when they last got anywhere in a fight
        Clock::time_point FightAt{}, CalmUntil{};
        float Temper{}; // how aggressive they were before they gave somebody up
        uint32_t Against{}, Shuns{}; // whom they fight, and whom they gave up
        Clock::time_point ShunsUntil{};
        float ActX{}, ActY{}, ActHealth{}, ActMagicka{};
        Clock::time_point ActedAt{}; // a step, a blow, a spell or a wound in this fight
        uint8_t Nudges{};            // next to each other and neither did anything: so often he was made to strike without an effect
        float FoeHealth{};
        Clock::time_point NextTurn{};
        bool IsInside{};               // his place, and it was shut when he was looked at last
        const CityGate* pLineGate{};   // he has a place behind this one
        int8_t LineSpot{-1};
        float LineX{}, LineY{};
        Clock::time_point NextLine{}, LineSince{}, LineSeen{}, NoLine{}, NextStep{};
        Clock::time_point NextNudge{};
        bool IsStorm{};              // goes straight for the top of the city
        std::optional<Clock::time_point> DiedAt;
        double Way{-1.}; // on the road, while they walk to the city
        double WayWas{-1.}, Behind{}; // so far behind his place in the column
        bool CatchesUp{};
        double RunsTo{-1.}; // the mark he was sent to
        float AroundX{}, AroundY{}; // stuck with somebody looking: he goes by here first
        Clock::time_point AroundUntil{};
        float RoundX{}, RoundY{}; // where that was last, and how often there (GoRound)
        uint32_t Rounds{};
        uint32_t Held{};          // tries in a row that didn't move them at all
        float StuckX{}, StuckY{}; // where they were counted as standing last
        float RowX{}, RowY{};       // the place in the formation he was sent to last
        Clock::time_point NextRow{};
        int32_t Watch{-1}; // keeps watch at an outpost: four times its number and which of the four he is. From kGuards on at a place itself
        std::optional<BattleMuster::Door> Post; // there
        bool HasTakenPost{};                    // he went there by himself, and gives it up when he can't get there
        Clock::time_point NextPost{};
        Clock::time_point NextIdle{};
        bool IsAtGate{};  // outside, and it's shut
        const CityGate* pGate{}; // the one he was sent to
        size_t GateSpot{};
        bool Pushes{};          // runs on, no fight takes him anywhere (PushOn)
        Clock::time_point PushedAt{}, NextGap{};
        float GapBest{};        // so close he has come to it
        Clock::time_point GapSince{}, GapRests{};
        const CityGate* pGap{}; // it has just come down: through there before anything else
        Clock::time_point GapUntil{};
        float GateX{}, GateY{};
        Clock::time_point NextGate{}, NextSwing{};
        Clock::time_point GateMovedAt{}; // the last step on the way there
        uint32_t NoWay{};                // the gates he got nowhere to, a bit for each
        float GateWasX{}, GateWasY{};
        int8_t Leg{-1};  // of the points in front of the gate, while a far goal is walked in short legs
        uint32_t Chases{}; // on the way to somebody too far away to begin with
        Clock::time_point ChaseUntil{}, NextLead{};
    };
    struct Dweller
    {
        bool HasRole{};  // in the quest, so they have the way to safety
        uint32_t TakenIn{}, TakenOut{};
        bool IsHome{}; // sent there after the battle
        float LastX{}, LastY{};
        Clock::time_point MovedAt{};
        uint32_t Stood{};
        Clock::time_point NextIn{}, NextOut{};
    };
    struct OutOfReach // several gave this one up at that place
    {
        uint32_t Times{};
        float X{}, Y{};
        Clock::time_point Until{};
    };
    struct Still // since when a soldier hasn't done anything, whoever runs them
    {
        float X{}, Y{};
        Clock::time_point Since{}, SeenAt{};
    };
    struct Kneeler // a soldier who gave up
    {
        bool Kneels{}, IsDown{}, IsDisarmed{};
        Clock::time_point Since{};
    };
    struct Sign // over somebody who runs
    {
        NiPoint3 At{};
        bool IsChild{};
    };

    [[nodiscard]] Role RoleOf(Actor* apActor) noexcept;
    [[nodiscard]] bool IsOwn(uint32_t aFormId) const noexcept;
    void Begin() noexcept;
    void End() noexcept;
    void PlaceMarkers() noexcept;
    void UpdateFighters(Clock::time_point aNow) noexcept;
    void March(Actor* apActor, Fighter& aFighter, Role aRole, Clock::time_point aNow) noexcept;
    [[nodiscard]] bool IsAtWinch(Actor* apActor) const noexcept; // one of the two who work a trebuchet
    [[nodiscard]] bool GoesWithRam(const Actor* apActor) const noexcept; // one of those who do, and it needs him now
    // Called off in front of a shut gate, though one of them stands beside him: that one it is then
    // The gate the enemy is at, while all of them are shut
    void PickFront(const std::vector<const Actor*>& acFoes, Clock::time_point aNow) noexcept;
    // True: he has a place behind it, and that's all he does for now
    bool HoldGate(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;
    // His own place in the rows on one side of a gate. False: there is none for him
    enum class Line : uint8_t { kNone, kWalks, kStands, kAtDoor };
    Line LineUp(Actor* apActor, Fighter& aFighter, const CityGate& acGate, bool aIsOutside, Clock::time_point aNow) noexcept;
    void TurnToBeside(Actor* apActor, Fighter& aFighter, Actor* apFoe, Clock::time_point aNow) noexcept;
    static bool Strike(Actor* apActor) noexcept;                                      // one blow with what is in the right hand
    void Nudge(Actor* apActor, Fighter& aFighter, Actor* apFoe, Clock::time_point aNow) const noexcept;
    bool RunsOn(const Actor* apActor, const Fighter& acFighter, const Actor* apFoe) const noexcept; // through the gap first
    bool GoThrough(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;
    [[nodiscard]] static bool IsWallBetween(const CityGate& acGap, const NiPoint3& acA, const NiPoint3& acB) noexcept;
    const CityGate* GapFor(const Actor* apActor) const noexcept;                                // one he should run through
    void PushOn(Actor* apActor, Fighter& aFighter, bool aDoes, Clock::time_point aNow) noexcept; // said again and again
    bool StormGate(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;
    // Up to the first goal of a city and to its gates they walk, from the moment on that a gate is open they run
    void SetApproach(bool aIsWalking) noexcept;
    void SendTo(Actor* apActor, Fighter& aFighter, size_t aGoal, Clock::time_point aNow) noexcept;
    [[nodiscard]] int NextLeg(const NiPoint3& acAt, const NiPoint3& acGoal) const noexcept;
    void SetColumns(const TiltedPhoques::Vector<NotifyBattle::Army>& acArmies) noexcept;
    [[nodiscard]] bool HasStoodStill(Clock::time_point aNow) noexcept;
    [[nodiscard]] bool AreMarching() const noexcept { return std::any_of(std::begin(m_columns), std::end(m_columns), [](const Column& acColumn) { return acColumn.pRoad; }); }
    // The one they walk with, none for whoever is at a city
    [[nodiscard]] Column* ColumnOf(const Actor* apActor) noexcept;
    bool CatchUp(Actor* apActor, Fighter& aFighter, Column& aColumn, Clock::time_point aNow) noexcept; // true: he runs after them
    void WalkRoad(Actor* apActor, Fighter& aFighter, Column& aColumn, Clock::time_point aNow) noexcept;
    bool GuardsMine(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;
    bool PlaceStop(Column& aColumn, size_t aStop) noexcept;
    // Somebody who waits at a place: whether he has somebody to go for
    // By side: an enemy one of those who wait has seen, and when
    std::map<uint8_t, std::pair<uint32_t, Clock::time_point>> m_alarms;
    bool GoOut(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;
    // Goes for that one: up to him first when he's far away. Only without a battle
    void GoFor(Actor* apActor, Fighter& aFighter, Actor* apEnemy, Clock::time_point aNow) noexcept;
    struct Chased
    {
        uint32_t Who{};
        NiPoint3 At{};
        Clock::time_point UsedAt{};
    };
    std::array<Chased, 5> m_chased{}; // whom the last marks are with
    void KeepWatch(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;
    bool TakePost(const Actor* apActor, Fighter& aFighter, const Column& acColumn) noexcept;
    Clock::time_point m_nextPost{}, m_nextPostWord{};
    void TellStanding(Clock::time_point aNow) noexcept;
    void UpdatePeople(Clock::time_point aNow) noexcept;
    void SendHome(Clock::time_point aNow) noexcept;
    void FreePeople() noexcept;
    // Who took up arms, and lays them down again
    void UpdateVolunteers() noexcept;
    void UpdateCaptives(Clock::time_point aNow) noexcept;
    // Those on the road between guards: they walk along and have their hands tied
    void UpdateLed(Clock::time_point aNow) noexcept;
    void Dismiss() noexcept;
    void ClearField(Clock::time_point aNow) noexcept;
    void UpdateSigns() noexcept;
    // The flags of the places close by, a pole with the cloth of whoever has it, and it comes down and goes up with what the server says
    void UpdateFlags() noexcept;
    void TakeOldLights(const PlayerCharacter* apPlayer, TESWorldSpace* apWorld) noexcept;
    void TakeFlagsAway() noexcept;
    // Of the battle's city: which goal a fighter goes to for the flags, nothing when it has none
    [[nodiscard]] std::optional<size_t> FlagGoalFor(bool aHolds, uint32_t aSoldier) const noexcept;
    struct FlagShown
    {
        uint32_t Pillar{}, Nobodys{}; // the light, and the grey ring that is always there
        uint32_t Ring{}, Before{};    // in the holder's colour, and the one it was a moment ago: it goes once the new one is there
        uint32_t RingForm{};
        NiPoint3 At{};
    };
    struct FlagLabel // over one that a player stands close to: drawn as a banner, see BattleBoard::DrawCapture
    {
        NiPoint3 At{};
        uint8_t Side{0xFF}, Raises{0xFF}, Up{}; // whose it is, who is taking it (0xFF nobody) and how far they are, in percent
        char Letter{};                          // "point A"
        uint8_t Takers{}, Holders{};            // who stands in its ring in a fight
    };
    TiltedPhoques::Vector<NotifyBattle::Flag> m_flags;
    std::map<uint16_t, FlagShown> m_shown;   // by place and flag
    std::vector<FlagLabel> m_flagLabels;     // drawn on the screen
    void TellFrames(Clock::time_point aNow) noexcept;
    // The server has no way to know which cities are open in this game, before a battle it has to
    void TellCities() noexcept;
    // Whoever has a city: its own guards are there or not
    void UpdateTowns(Clock::time_point aNow) noexcept;
    void UpdateTown(size_t aCity, bool aIsTaken) noexcept;
    // The same for a village, a farm or a town
    void UpdateWatch(size_t aPlace, bool aIsTaken) noexcept;
    [[nodiscard]] size_t WhoseGuards(size_t aCity) const noexcept; // of the two sides that Skyrim itself can give a city to: 0 for the first one
    void UpdateTurned() noexcept;
    void UpdateHalls() noexcept;
    void TellOwners() noexcept;
    // Their factions in the game stand to each other as the sides do on the server, and guards to whoever attacks their city
    void UpdateRelations() noexcept;
    // Those who guard the covenant's own town know who its enemies are
    void UpdateTownGuards() noexcept;
    [[nodiscard]] std::string NameOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::string PeopleOf(uint8_t aSide) const noexcept;
    // Whoever is close to their captain fights better, each side in its own way, and slowly heals. It ends when he falls
    void UpdateCaptains(std::chrono::steady_clock::time_point aNow) noexcept;
    // Whoever got up again, and the creatures somebody called, fight for that one, whatever they were before
    void UpdateConjured() noexcept;
    void NameCommanders() noexcept;
    // Every soldier by his name, and now and then a word from one of this player's own (SoldierNames)
    void NameSoldiers() noexcept;
    struct Soul
    {
        uint8_t Rank{};
        uint32_t No{};
        uint8_t Side{};
    };
    std::map<uint32_t, Soul> m_souls; // by form id
    // The game's own soldiers and guards, who the server has no number for
    void NamePlainSoldiers(std::map<uint32_t, Soul>& aSouls) noexcept;
    std::map<uint64_t, uint32_t> m_plainNumbers;
    // A way round what somebody is stuck against
    bool GoRound(Actor* apActor, Fighter& aFighter, const NiPoint3& acToward, Clock::time_point aNow) noexcept;
    std::map<uint32_t, Clock::time_point> m_greeted;
    Clock::time_point m_nextNames{}, m_nextGreet{};
    // Men at a checkpoint call to a player of their enemies, and go for him when they have found him out
    void UpdateChecks() noexcept;
    void UpdateHeads() noexcept;
    void RunsHome(Actor* apLeader, uint8_t aSide) noexcept; // tough, loud, and on their knees in the end
    static void Yields(uint32_t aFormId, uint8_t aSide) noexcept; // down they go, and the server hears of it
    void LeaderSays(Actor* apLeader, uint8_t aSide, size_t aLine) noexcept; // LeaderWords: 0 to 2 the lost city, 3 and 4 giving up
    [[nodiscard]] std::optional<uint32_t> ServerIdOf(uint32_t aFormId) const noexcept;
    Clock::time_point m_nextHeads{};
    [[nodiscard]] Actor* BodyOf(uint32_t aServerId) const noexcept;
    uint32_t m_lastCheck{};
    std::vector<std::pair<Actor*, uint8_t>> m_hunted; // for this half second
    // Whoever attacks a player has to do with the men around, see BattleHelp.inl
    struct Quarrel
    {
        uint32_t Whom{};       // the player, by form id
        uint8_t Side{0xFF};
        bool Began{}, IsKnown{};
        bool IsLaw{};          // a guard or somebody who lives here
        bool IsOurs{};         // nobody else's business
        std::chrono::steady_clock::time_point SeenAt{}, NextCry{};
    };
    struct Stray
    {
        int Blows{};
        std::chrono::steady_clock::time_point Since{}, Until{};
        int32_t Owed{};
        bool IsBump{}; // nobody was fighting, they only grumble
    };
    std::map<uint32_t, Quarrel> m_quarrels; // by form id of the other one
    std::map<uint32_t, Stray> m_strays;     // by form id of whoever was hit by mistake
    struct Before
    {
        bool IsFighting{}, IsAfterMe{}, IsEnemy{};
    };
    std::map<uint32_t, Before> m_before; // everybody close, as of the last half second
    bool m_wasFighting{};                // this player, then
    std::chrono::steady_clock::time_point m_nextOwed{};
    std::map<TESFaction*, int32_t> m_owed;  // to the law around here, before that
    std::vector<std::pair<Actor*, uint8_t>> m_helped; // for this half second: whom the men of a side go for
    std::set<std::pair<uint32_t, uint32_t>> m_called; // that one, and who goes
    void UpdateHelp(std::chrono::steady_clock::time_point aNow) noexcept;
    [[nodiscard]] uint8_t SideOfAny(Actor* apActor) noexcept;
    [[nodiscard]] bool IsOwnPeople(Actor* apActor) noexcept; // townsfolk and guards of the player's own side
    // Whom the soldiers go for among the players, see BattleNeutral.inl
    struct Blows
    {
        int Count{};
        std::chrono::steady_clock::time_point Since{}, NextWord{};
    };
    struct LetBe
    {
        int Times{};
        std::chrono::steady_clock::time_point Next{};
    };
    std::map<uint32_t, uint8_t> m_serves; // by form id of a player: the side they serve
    std::map<std::pair<uint32_t, uint8_t>, std::chrono::steady_clock::time_point> m_against; // a player and a side whose men they struck, until then
    std::map<uint32_t, uint8_t> m_guests; // by form id of a player: the side in whose platoon they march as a guest
    [[nodiscard]] bool IsGuestOf(uint8_t aSide, const Actor* apPlayer) const noexcept;
    std::map<uint8_t, Blows> m_blows; // of this player, by side
    std::map<uint32_t, LetBe> m_letBe;
    bool m_areFoes{}; // some of the raiders around here are after this player
    [[nodiscard]] bool IsFoe(uint8_t aSide, const Actor* apPlayer) const noexcept;
    [[nodiscard]] bool IsFoeOf(const Actor* apSoldier, const Actor* apPlayer) const noexcept;
    [[nodiscard]] bool ServesEnemyOf(uint8_t aSide, const Actor* apPlayer) const noexcept;
    void CountBlow(Actor* apHit) noexcept;
    // Enemy commanders who know this player, see BattleRivals.inl
    void UpdateRivals(std::chrono::steady_clock::time_point aNow) noexcept;
    void DrawRival(float aWidth, float aHeight) const noexcept; // under m_drawLock
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_rivalBlows; // whom this player struck last, by form id
    std::chrono::steady_clock::time_point m_nextRivals{};
    struct RivalBanner
    {
        std::string Name, Line;
        std::chrono::steady_clock::time_point From{}, Until{};
    } m_rivalBanner; // under m_drawLock
    void UpdateNeutral(std::chrono::steady_clock::time_point aNow) noexcept;
    struct Soldier
    {
        Actor* pActor{};
        Known Who;
        BattleSide::Who Exact{}; // in the plugin: their kind and their gear
        bool IsKnown{};
    };
    // What the balance of the war gives them: banners and songs, home ground, healers, the vampires' own ways, who hunts commanders
    void UpdatePowers(const std::vector<Soldier>& acSoldiers, const std::set<uint32_t>& acOwn, Clock::time_point aNow) noexcept;
    // What one side of the battle cares for, see NotifyBattle::AttackersMind
    [[nodiscard]] uint8_t MindOf(Role aRole) const noexcept;
    [[nodiscard]] uint8_t RelationOf(uint8_t aOne, uint8_t aOther) const noexcept;
    [[nodiscard]] bool IsRunElsewhere(uint32_t aFormId) const noexcept;

    World& m_world;
    TransportService& m_transport;

    NotifyBattle m_battle{};
    bool m_isOn{}, m_isMarked{}, m_areWalking{};
    Column m_columns[NotifyBattle::Army::kColumns];
    TiltedPhoques::Vector<uint8_t> m_relations{};        // of any two sides, the last ones that were sent
    std::map<uint8_t, std::pair<std::string, std::string>> m_names; // of the sides that chose their own: the name, and what its people are called
    std::vector<std::pair<uint32_t, uint32_t>> m_peace;  // factions that aren't enemies any more, their fights have to end
    std::map<uint32_t, std::pair<float, float>> m_townGuards; // guards of the covenant who look for its enemies, and how they were before
    std::map<std::pair<uint32_t, uint32_t>, uint8_t> m_related; // what this game knows of that, by faction
    TiltedPhoques::Vector<uint8_t> m_toldOwners{}; // whom this player knows to have each city
    std::optional<Clock::time_point> m_endedAt;
    Clock::time_point m_heardAt{}, m_nextStep{}, m_steppedAt{}, m_nextTown{}, m_framesSince{};
    uint32_t m_frames{};
    bool m_hasHeard{};  // from this server
    bool m_hasToldCities{};
    std::map<uint32_t, Known> m_roles;
    struct Fallen // the last captain of one side
    {
        std::chrono::steady_clock::time_point At;
        float X{}, Y{};
    };
    std::map<uint32_t, uint32_t> m_inspired; // by soldier, the spell they have from their captain
    std::map<uint32_t, std::set<uint32_t>> m_powers; // and those UpdatePowers gave them
    // The powers that the server has cast (WarPowers.h)
    void UpdateCasts(Clock::time_point aNow) noexcept;
    void EndCasts() noexcept;
    struct RunningPower
    {
        uint8_t Side{}, Flags{};
        std::set<uint32_t> On; // everybody it reaches, this game's and others'
        Clock::time_point Until{};
    };
    std::map<uint32_t, RunningPower> m_casting; // by the number of the cast
    std::map<std::pair<uint32_t, uint32_t>, Clock::time_point> m_castSpells; // soldier and spell, until when
    Clock::time_point m_nextWrath{};
    std::map<uint32_t, uint8_t> m_conjured;          // by form: NotifyBattle::Conjured::Kind
    std::set<uint32_t> m_changed;                    // of those, whom this game has made a fighter of the right side
    std::set<uint32_t> m_healers;                    // they start no fight
    struct Ways
    {
        Clock::time_point BatUntil{}, NextBat{}, NextShow{}, NextMark{};
    };
    std::map<uint32_t, Ways> m_ways;
    bool m_isPlayerFree{};                   // of one from an earlier day
    std::map<std::pair<uint8_t, Role>, Fallen> m_fallen;
    std::set<uint32_t> m_deadCaptains;
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_calls; // by captain, when he shouts next
    std::chrono::steady_clock::time_point m_nextCaptains;
    std::set<uint32_t> m_tied;             // captives on the road, by form
    std::map<uint32_t, size_t> m_onPatrol; // the column of each of them this game runs
    struct RowPlace
    {
        NiPoint3 At{};
        float Turn{};
        bool Crouches{};
    };
    std::map<uint32_t, RowPlace> m_inRows; // whose army waits in a formation, and his place there
    std::set<uint32_t> m_crouching;        // those who were told to, by form
    bool StandInRow(Actor* apActor, Fighter& aFighter, std::chrono::steady_clock::time_point aNow) noexcept;
    size_t m_bodies{}; // of soldiers around here, whichever game ran them
    std::map<uint32_t, Fighter> m_fighters; // those this game runs

    // What a player told soldiers around to do: "line up men. 8 of you stand forward. the rest hold here"
    struct Stop // a named place somebody was sent to
    {
        float X{}, Y{}, Z{};
        int32_t Place{-1}, Flag{-1}; // when it's a flag to take
        uint8_t Was{0xFF};           // whose that flag was then
        std::string Name;
    };
    struct Ordered
    {
        std::string Who;       // who said it
        bool IsFollowing{};    // otherwise they go to X, Y, Z and stay there
        uint32_t Slot{};       // which of the marks is theirs
        int32_t Rank{};        // in the goals faction before
        float X{}, Y{}, Z{};
        Clock::time_point Next{};
        float Right{}, Back{};       // where in the block of men this one stands at a named place
        std::deque<Stop> Way{};      // named places, the one they're going to first
        Clock::time_point Since{}, Arrived{};
        uint32_t Leader{}; // the commander who said it, 0 for a player
        bool IsRally{};    // runs to a commander further off, those around him are beaten
        bool HasFormed{};  // stands in his place in the ranks
    };
    std::map<uint32_t, Ordered> m_orders;
    struct Squad // whose a soldier is
    {
        uint32_t Leader{};
        uint32_t Number{}; // of his commander among those of their side here
        bool IsFlank{};    // goes for the next point while the rest go for the first
    };
    struct Commander
    {
        float X{}, Y{};
        float Z{}, Heading{}; // where his ranks are laid out, and which way
        bool IsStanding{};
        Clock::time_point MovedAt{}, NextMark{};
        std::string Said; // the last he told his people
        bool WasFighting{}, WasHalted{}, HasRested{};
        bool WasShut{}; // the gate he and his people are at, a moment ago
        uint32_t GateCalls{};
        Clock::time_point NextGate{};
        Clock::time_point NextRest{};
        uint8_t Mind{};   // of his leader, as he passed it on
        Clock::time_point NextCry{};
    };
    std::map<std::pair<uint32_t, uint32_t>, Clock::time_point> m_weighed; // neutrals a commander has made up his mind about
    std::map<uint32_t, Squad> m_squad;
    std::map<uint32_t, Clock::time_point> m_orphaned; // soldiers whose commander fell, and until when they look for another one
    std::map<uint32_t, Commander> m_commanders;
    // Why those who fight were called off, for the log
    struct Offs
    {
        uint32_t Behind{}, Past{}, Runs{}, Ram{}, Spare{}, Idle{}, Other{}, Turned{}, LookedRound{}, Began{};
    } m_offs;
    Clock::time_point m_nextOffs{};
    struct Pushed
    {
        uint32_t Gap{}, Blocked{}, On{}, Other{}, Beside{}, Through{}, Waits{}, Queue{};
    } m_pushed;
    const CityGate* m_pFront{};
    Clock::time_point m_nextFront{};
    bool m_isShutIn{};
    Clock::time_point m_nextCommand{}, m_nextWord{}, m_noDrill{}, m_nextSteps{};
    // Aloud, with a voice of their people, for whoever stands close enough. False: nothing to hear
    bool YellOrder(Actor* apWho, const std::string& acOrder, bool aIsLate, Clock::time_point aNow) noexcept;
    bool CallOut(Actor* apWho, uint8_t aSide, WarWords::Word aWord, const std::string& acMore = "") noexcept;
    // One of his people says yes to it a moment later
    void UpdateAnswers(Clock::time_point aNow) noexcept;
    struct Reply
    {
        uint32_t Leader{};
        uint8_t Side{};
        Clock::time_point At{};
    };
    std::vector<Reply> m_replies;
    struct Move // of a soldier, when he gets to it
    {
        uint32_t Who{};
        const char* cpWhat{};
        Clock::time_point At{};
        float X{}, Y{};
        bool HasLooked{}; // where he stood a moment before: only somebody who stands does it
    };
    std::vector<Move> m_moves;
    void UpdateMoves(Clock::time_point aNow) noexcept;
    void Celebrate() noexcept; // or not
    void Rest(uint32_t aLeader, bool aIsFirst, Clock::time_point aNow) noexcept;
    Clock::time_point m_nextCall{};
    uint32_t m_callsMade{};
    void UpdateCommanders(Clock::time_point aNow) noexcept;
    // What there is to call out at a gate. False: nothing, or he's not at one
    bool CallAtGate(Actor* apCommander, Commander& aCommander, uint8_t aSide, bool aHolds, Clock::time_point aNow) noexcept;
    void Command(Actor* apCommander, Commander& aCommander, const std::string& acText, Clock::time_point aNow, WarWords::Word aWord = WarWords::kWords, const std::string& acMore = "") noexcept;
    void EndDrill(uint32_t aLeader) noexcept;
    std::vector<int32_t> Targets(bool aHolds) const noexcept; // flags worth going for, -1 is the gate
    std::map<std::string, std::map<uint32_t, std::vector<uint32_t>>> m_groups; // "you 8": those who were told so
    // The place that is meant, where the speaker stands unless another town is named. Why not, when it's named and can't be done
    std::optional<Stop> PlaceSaid(const std::string& acWhat, const NiPoint3& acFrom, std::string& aWhyNot) const noexcept;
    static void HeadFor(Ordered& aOrder, Clock::time_point aNow) noexcept;
    std::map<std::string, std::vector<uint32_t>> m_picked; // those each player spoke to last
    void Obey(const std::string& acWho, Actor* apSpeaker, const std::string& acClause, bool aFollows) noexcept;
    void Release(uint32_t aFormId) noexcept;
    void Answer(const std::string& acText) noexcept;
    Ordered* OrderFor(Actor* apActor, const std::string& acWho) noexcept;
    enum class Do : uint8_t { kNothing, kFollow, kLine, kForward, kHold, kCharge, kFree, kJoin, kLeave, kAttack, kCalm, kDraw, kSneak, kStand, kJump, kGo, kDefend, kPatrol, kRetreat, kWheel };
    // Whom each player leads and what they do, see BattleSquads.inl
    struct Man
    {
        uint32_t Id{}, FormId{}; // on the server, and here while he is around
        uint8_t Group{};
        bool IsCalm{}, IsDown{};
        uint32_t Number{1}; // behind his name
        uint32_t Kills{};
        uint32_t Target{};  // whom he was fighting a step ago
        float Health{-1.f}; // below 0 while he isn't around
        std::string Name;
        Clock::time_point SeenAt{};
    };
    struct Job // of a group
    {
        uint32_t Serial{};
        std::vector<SquadStep> Steps;
        Clock::time_point Since{}, ThereAt{}, QuietSince{}, ToldAt{};
        NiPoint3 Last{}; // where the one they're after was seen
        bool HasLast{};
        std::vector<NiPoint3> Way; // of a patrol
        size_t Leg{};
        uint32_t Legs{}, Rounds{};
        Clock::time_point LegSince{};
    };
    struct Platoon
    {
        uint32_t Leader{}; // on the server
        std::vector<Man> Men;
        std::map<uint8_t, Job> Jobs;
        std::vector<uint32_t> Foes;
        Clock::time_point NextLook{};
    };
    struct Marching // one of them this game runs
    {
        uint32_t Slot{}, Serial{};
        NiPoint3 To{}, Stand{}, Fought{};
        Clock::time_point SentAt{}, NextFoe{}, FoughtAt{}, ShunsUntil{};
        uint32_t Shuns{}; // nobody could get to that one
        bool IsAway{};    // the weapon
        std::vector<NiPoint3> Back{}; // stuck: the way he walks instead, over the nearest road
        size_t BackAt{};
        uint32_t Blocked{};           // how often he got stuck since he was last where he belongs
        NiPoint3 TriedAt{};           // where he stood at the last try to get him going
        uint32_t Still{};             // and how often he hasn't taken a step since
        Clock::time_point BackSince{};
    };
    std::map<std::string, Platoon> m_platoons;
    std::map<uint32_t, std::string> m_party; // whose man somebody around here is
    std::map<uint32_t, Marching> m_marching;
    std::set<uint32_t> m_ranked;             // who has a mark of ours to go to
    std::map<uint32_t, uint32_t> m_watchMarks; // whoever keeps watch has one of them too, from the last one down
    bool SendToPost(Actor* apActor, const NiPoint3& acPlace) noexcept;
    std::vector<uint32_t> m_told;            // whom this player spoke to last
    SquadWheel m_wheel;                      // under m_drawLock
    int m_wheelKey{'N'};
    bool m_isManyMeant{};                    // what the player just said speaks to more than one
    bool m_isAsking{}, m_isAsked{};          // see IsOrder
    std::bitset<256> m_keysDown;
    bool m_isWheelDown{}, m_closesWheel{};
    Clock::time_point m_wheelDownAt{}, m_nextInfo{};
    [[nodiscard]] Platoon* MyPlatoon() noexcept;
    [[nodiscard]] const SquadStep* StepOf(uint32_t aFormId) const noexcept; // what his group was told, nullptr: to follow
    void ForgetSquads() noexcept;
    void UpdateRanks(const std::set<uint32_t>& acOwn) noexcept;
    Marching* MarchingOf(const Actor* apActor) noexcept;
    void MarchTo(Actor* apActor, Marching& aMarching, const NiPoint3& acTo, float aLeash, bool aIsCrowd, Clock::time_point aNow) noexcept;
    void Engage(Actor* apActor, Marching& aMarching, const std::vector<Actor*>& acFoes, std::map<uint32_t, size_t>& aAgainst, const NiPoint3& acAround, float aReach, Clock::time_point aNow) noexcept;
    std::vector<Actor*> FoesOf(const Actor* apOne, const NiPoint3& acAround, float aReach) noexcept;
    void UpdatePlatoon(const std::string& acWho, Platoon& aPlatoon, bool aIsMine, const std::map<uint32_t, uint32_t>& acForms, const std::set<uint32_t>& acOwn, std::set<uint32_t>& aLed, Clock::time_point aNow) noexcept;
    [[nodiscard]] bool IsOurs(int32_t aPlace, int32_t aFlag, uint32_t aSoldier) const noexcept;
    static NiPoint3 NextRound(Job& aJob, const SquadStep& acStep, const NiPoint3& acAt, Clock::time_point aNow) noexcept;
    void Send(uint8_t aWhat, std::vector<uint32_t> aMen, const SquadStep& acStep = {}) noexcept;
    std::vector<uint32_t> Recruits(const Actor* apSpeaker, bool aIsOne) noexcept;
    Actor* Marked(const Actor* apSpeaker, bool aIsCommander, bool aIsFoe) noexcept;
    [[nodiscard]] SquadStep StepAgainst(const Actor* apTarget, std::string aName) const noexcept;
    bool TellPlatoon(const std::string& acWho, Actor* apSpeaker, const std::vector<std::string>& acWords, const std::string& acWhat, Do aDo, const std::optional<Stop>& acStop, bool aIsTake, uint32_t aCount, bool aIsRest, bool aIsSame, bool aFollows) noexcept;
    void TellWheel(Clock::time_point aNow) noexcept;
    void LookForChoices(SquadWheel::Info& aInfo, const Platoon* apMine) noexcept;
    [[nodiscard]] std::string InOurWords(const std::string& acWho, const std::string& acText) const noexcept;
    void OnWheel(const SquadWheel::Order& acOrder) noexcept;
    void ReadWheelKey() noexcept;
    void AskForKey() noexcept;
    void UpdateWheel(Clock::time_point aNow) noexcept;
    std::set<uint32_t> m_counted; // the fallen that somebody's count already has
    void UpdateParty(Clock::time_point aNow) noexcept;
    struct Calm // told to put their weapons away
    {
        Clock::time_point Until{};
        float Temper{};
    };
    std::map<uint32_t, Calm> m_calm;
    void EndCalm(uint32_t aFormId) noexcept;
    entt::dispatcher* m_pDispatcher{};
    entt::scoped_connection m_chatConnection;
    entt::scoped_connection m_squadConnection;
    entt::scoped_connection m_outpostsConnection;
    entt::scoped_connection m_shadowsConnection;
    // Spies, couriers and thieves on the roads (BattleShadows.inl)
    struct ShadowDoes
    {
        NotifyShadows::One Is;
        uint8_t Was{0xFF};
        bool Runs{}, IsSteered{};
        Clock::time_point Next{};
    };
    std::map<uint32_t, ShadowDoes> m_shadows; // by server id
    Clock::time_point m_shadowsAt{}, m_nextShadow{};
    void OnShadows(const NotifyShadows& acMessage) noexcept;
    void LetShadowGo(Actor* apActor, const ShadowDoes& acDoes) noexcept;
    void UpdateShadows(Clock::time_point aNow) noexcept;
    // Scouts and couriers that this game runs never walk
    void UpdateRunners(Clock::time_point aNow) noexcept;
    Clock::time_point m_nextRunners{};
    // Outposts, and soldiers who repair (BattleOutposts.inl)
    struct Tower
    {
        struct Piece
        {
            uint32_t Ref{}, Base{};
        };
        NotifyOutposts::Post Is;
        std::array<Piece, 7> Wood{};
        bool IsSiege{}; // a ladder up the wall inside a locked gate (BattleSiege.inl), the server knows nothing of it
        const CityGate* pGate{};
        uint8_t Misses{};              // of a siege ladder: how many in a row didn't get to it
        Clock::time_point NoUseUntil{}; // and then nobody is sent there
    };
    struct Climber
    {
        enum Step : uint8_t
        {
            kGoes,
            kClimbs,
            kUp,
            kComes,
        };
        uint32_t Tower{}, Number{};
        Step Is{kGoes};
        bool IsSiege{};
        uint8_t Spot{}; // which of those up there
        Clock::time_point NextShot{};
        float Up{}, Off{}, Turn{};
        bool HasTurned{};
        NiPoint3 From{};
        Clock::time_point Next{}, Since{};
        int8_t Sees{-1}; // up a siege ladder: whether a besieger could be seen at the last look
    };
    struct Worker
    {
        Clock::time_point NextStep{};
        uint32_t Turns{};
    };
    struct Runner // somebody who comes to say something
    {
        uint32_t Who{}, To{};
        std::string Says;
        Clock::time_point At{}, Next{};
    };
    std::map<uint32_t, Tower> m_towers;
    // Behind a locked gate: who stands where in the rows, who shoots, and the ladders (BattleGates.cpp, BattleSiege.inl)
    std::map<uint32_t, int> m_rowPlaces;
    const CityGate* m_pRowsAt{};
    Clock::time_point m_nextRows{}, m_nextSiege{};
    std::set<uint32_t> m_bowmen;
    std::map<uint32_t, Clock::time_point> m_noClimb;
    void RankRows(const CityGate& acGate, uint16_t aFirst, uint8_t aCount, Clock::time_point aNow) noexcept;
    [[nodiscard]] float GroundBehind(const CityGate& acGate, float aX, float aY) const noexcept;
    [[nodiscard]] bool IsUnderLadder(const NiPoint3& acAt) const noexcept;
    Actor* BesiegerFor(Actor* apActor, const CityGate& acGate) noexcept;
    void UpdateSiege(Clock::time_point aNow) noexcept;
    bool RetreatsIn(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept; // BattleGarrison.inl
    std::map<uint32_t, Clock::time_point> m_retreating{}; // on the way in at the garrison bell: when they are sent again
    std::map<uint32_t, uint8_t> m_garrisoned{};           // in the rows behind a gate of that place
    std::map<uint32_t, Climber> m_climbers;           // by form id
    std::map<uint32_t, Worker> m_workers;
    std::map<uint32_t, NotifyOutposts::Job> m_jobs;   // by server id
    std::vector<Runner> m_runners;
    std::map<uint32_t, std::array<float, 3>> m_onLadder;
    Clock::time_point m_climbedAt{}, m_nextWood{};
    void OnOutposts(const NotifyOutposts& acMessage) noexcept;
    void TakeTower(Tower& aTower) noexcept;
    void TakeWood(Tower::Piece& aPiece) noexcept;
    void KeepWood(Tower::Piece& aPiece, uint32_t aBase, const NiPoint3& acAt, float aTurn) noexcept;
    void KeepTower(Tower& aTower) noexcept;
    void FreeFromTowers(Clock::time_point aNow) noexcept; // who got stuck in one
    void UpdateOutposts(Clock::time_point aNow) noexcept;
    void WorkAt(Actor* apActor, const NiPoint3& acStand, float aTurn, const char* acpDoes, Clock::time_point aNow) noexcept;
    void SmashAt(Actor* apActor, const NiPoint3& acStand, float aTurn, Clock::time_point aNow) noexcept;
    bool ServesOutpost(Actor* apActor, uint32_t aNumber, Clock::time_point aNow) noexcept;
    bool Climb(uint32_t aFormId, Climber& aClimber, float aDelta, Clock::time_point aNow) noexcept;
    void RunAndTell(Clock::time_point aNow) noexcept;
    std::map<uint32_t, OutOfReach> m_outOfReach; // whom nobody could get to, until they try again
    std::map<uint32_t, Still> m_still;
    Clock::time_point m_nextStanding{};
    std::vector<Dweller> m_people;
    std::map<uint32_t, Volunteer> m_volunteers;
    std::map<uint32_t, Kneeler> m_captives; // soldiers who gave up
    std::map<uint32_t, const void*> m_turned; // people who are vampires as long as those have their city, and the body that shows it
    bool m_isChecked{};
    bool m_areFree{}; // nobody has an order from a battle that is long over

    std::mutex m_drawLock;
    struct Board : BattleBoard
    {
        std::vector<Sign> Signs;
    } m_board;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_battleConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_removedConnection;
    entt::scoped_connection m_drawConnection;
};
