#pragma once

#include <Messages/NotifyBattle.h>
#include <PlayerCharacter.h>
#include <Services/BattleBoard.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct BattleGround;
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
struct BattleService
{
    BattleService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~BattleService() noexcept = default;

    TP_NOCOPYMOVE(BattleService);

    // The city is being raided: the ones the game protects can die too, and children where the server allows it
    [[nodiscard]] static bool IsHunted(uint32_t aFormId) noexcept;
    [[nodiscard]] static bool AreChildrenHunted() noexcept;
    // This game just brought them out of their house, so where the server had them before doesn't count
    [[nodiscard]] static bool IsLedOut(uint32_t aFormId) noexcept;
    // A soldier on either side while the battle goes on: they have no time for a word
    [[nodiscard]] static bool IsFighting(uint32_t aFormId) noexcept;
    // The same at any time. Whoever kills one of them is believed, and nobody of them gets up again
    [[nodiscard]] bool IsSoldier(Actor* apActor) noexcept;
    // Those too who gave up
    [[nodiscard]] bool IsFromWar(Actor* apActor) noexcept;
    // To a place of their own, on the way the game finds itself. The next place has to be another spot, or they don't set out again
    static constexpr size_t kSpots = 32;
    bool LeadTo(Actor* apActor, size_t aSpot, const NiPoint3& acPlace, int32_t aRank = -1) noexcept;
    // While they're led they start no fight of the game's own. Afterwards they go on to where they were going
    void SetLed(Actor* apActor, bool aIsLed) noexcept;
    // For tests: everybody in it as this game sees them, by their number on the server to compare with the other game
    [[nodiscard]] std::string Report() noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnBattle(const NotifyBattle& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept;
    void OnDraw() noexcept;
    void OnOrder(const NotifyChatMessageBroadcast& acMessage) noexcept;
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
        std::set<uint32_t> Members;     // of a patrol, by their number on the server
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
        float FightX{}, FightY{}; // where they were when they last got anywhere in a fight
        Clock::time_point FightAt{}, CalmUntil{};
        float Temper{}; // how aggressive they were before they gave somebody up
        uint32_t Against{}, Shuns{}; // whom they fight, and whom they gave up
        Clock::time_point ShunsUntil{};
        float ActX{}, ActY{}, ActHealth{}, ActMagicka{};
        Clock::time_point ActedAt{}; // a step, a blow, a spell or a wound in this fight
        bool IsStorm{};              // goes straight for the top of the city
        std::optional<Clock::time_point> DiedAt;
        double Way{-1.}; // on the road, while they walk to the city
        int8_t Leg{-1};  // of the points in front of the gate, while a far goal is walked in short legs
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
    void SendTo(Actor* apActor, Fighter& aFighter, size_t aGoal, Clock::time_point aNow) noexcept;
    [[nodiscard]] int NextLeg(const NiPoint3& acAt, const NiPoint3& acGoal) const noexcept;
    void SetColumns(const TiltedPhoques::Vector<NotifyBattle::Army>& acArmies) noexcept;
    [[nodiscard]] bool HasStoodStill(Clock::time_point aNow) noexcept;
    [[nodiscard]] bool AreMarching() const noexcept { return std::any_of(std::begin(m_columns), std::end(m_columns), [](const Column& acColumn) { return acColumn.pRoad; }); }
    // The one they walk with, none for whoever is at a city
    [[nodiscard]] Column* ColumnOf(const Actor* apActor) noexcept;
    void WalkRoad(Actor* apActor, Fighter& aFighter, Column& aColumn, Clock::time_point aNow) noexcept;
    bool PlaceStop(Column& aColumn, size_t aStop) noexcept;
    // Somebody who waits at a place: whether he has somebody to go for
    // By side: an enemy one of those who wait has seen, and when
    std::map<uint8_t, std::pair<uint32_t, Clock::time_point>> m_alarms;
    bool GoOut(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;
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
    void TakeFlagsAway() noexcept;
    // Of the battle's city: which goal a fighter goes to for the flags, nothing when it has none
    [[nodiscard]] std::optional<size_t> FlagGoalFor(bool aHolds, uint32_t aSoldier) const noexcept;
    struct FlagShown
    {
        uint32_t Post{}, Cloth{};
        uint8_t Side{255};
        float Height{};
        NiPoint3 At{};
    };
    struct FlagLabel // over one that a player stands close to: drawn as a banner, see BattleBoard::DrawCapture
    {
        NiPoint3 At{};
        uint8_t Side{0xFF}, Raises{0xFF}, Up{}; // whose it is, who is taking it (0xFF nobody) and how far they are, in percent
        char Letter{};                          // "point A"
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
    void UpdateTurned() noexcept;
    void TellOwners() noexcept;
    // Their factions in the game stand to each other as the sides do on the server, and guards to whoever attacks their city
    void UpdateRelations() noexcept;
    // Those who guard the covenant's own town know who its enemies are
    void UpdateTownGuards() noexcept;
    [[nodiscard]] std::string NameOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::string PeopleOf(uint8_t aSide) const noexcept;
    // Whoever is close to their captain fights better, each side in its own way, and slowly heals. It ends when he falls
    void UpdateCaptains(std::chrono::steady_clock::time_point aNow) noexcept;
    [[nodiscard]] uint8_t RelationOf(uint8_t aOne, uint8_t aOther) const noexcept;
    [[nodiscard]] bool IsRunElsewhere(uint32_t aFormId) const noexcept;

    World& m_world;
    TransportService& m_transport;

    NotifyBattle m_battle{};
    bool m_isOn{}, m_isMarked{};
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
    bool m_isPlayerFree{};                   // of one from an earlier day
    std::map<std::pair<uint8_t, Role>, Fallen> m_fallen;
    std::set<uint32_t> m_deadCaptains;
    std::map<uint32_t, std::chrono::steady_clock::time_point> m_calls; // by captain, when he shouts next
    std::chrono::steady_clock::time_point m_nextCaptains;
    std::set<uint32_t> m_tied;             // captives on the road, by form
    std::map<uint32_t, size_t> m_onPatrol; // the column of each of them this game runs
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
    };
    std::map<std::pair<uint32_t, uint32_t>, Clock::time_point> m_weighed; // neutrals a commander has made up his mind about
    std::map<uint32_t, Squad> m_squad;
    std::map<uint32_t, Clock::time_point> m_orphaned; // soldiers whose commander fell, and until when they look for another one
    std::map<uint32_t, Commander> m_commanders;
    Clock::time_point m_nextCommand{}, m_nextWord{}, m_noDrill{};
    void UpdateCommanders(Clock::time_point aNow) noexcept;
    void Command(Actor* apCommander, Commander& aCommander, const std::string& acText, Clock::time_point aNow) noexcept;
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
    struct Member // of a player's platoon
    {
        std::string Who;
        uint32_t Kills{};
        uint32_t Target{}; // whom they were fighting a step ago
        Clock::time_point SeenAt{}, FreeUntil{};
    };
    std::map<uint32_t, Member> m_party;
    std::set<uint32_t> m_counted; // the fallen that somebody's count already has
    void Join(const std::string& acWho, Actor* apSpeaker, uint32_t aCount, bool aIsAll, bool aIsLeaving) noexcept;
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
