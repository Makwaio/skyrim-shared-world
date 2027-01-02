#pragma once

#include <Services/BattleBoard.h>
#include "Generic/TerritoryField.h"
#include <Messages/NotifySight.h>
#include <map>
#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyBattle;
struct NotifyChatMessageBroadcast;
struct ProjectileLaunchedEvent;
struct NiPoint3;
struct TerritoryPainter;
struct ImDrawList;
struct BattleMuster;
struct CourierBirds;

/**
 * @brief Who owns which part of Skyrim, painted on the world map: every side in the colors of its own banners, with a list of all sides next
 * to it, and who is whose friend and enemy. A city that an army is marching to glows, with the time that is left. T switches the colors on
 * and off while the map is open, the arrow keys choose a side. Whoever points at a city sees who attacks and who defends it, and a click on any
 * piece of land opens its panel (TerritoryPanel.inl): what it's worth, who fights for it, its flags, and buttons to ask allies for help.
 *
 * All of it comes from the server with NotifyBattle, this only shows it.
 */
struct TerritoryService
{
    TerritoryService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~TerritoryService() noexcept;

    TP_NOCOPYMOVE(TerritoryService);

    // From the map menu itself, when the land is drawn and its markers aren't yet
    void PaintLand() noexcept;
    // And before its markers are: while the colors are on, only those of the war's places stay. apMap is the map menu
    void HideMarks(void* apMap) noexcept;

    // For other screens: the pieces of land as the world map paints them, each with whoever has it
    struct Piece
    {
        uint8_t Id{};      // its number in Land::Ids
        uint8_t Place{};   // as BattleRoad counts them
        uint8_t Side{};    // 0xFF when nobody has said, see TerritorySides.h
        float X{}, Y{};    // in the world, where its flag stands
        std::string Title; // the hold for what a city keeps, else the place
    };
    struct Land
    {
        uint32_t Wide{}, High{};
        float Left{}, Bottom{}, Step{}; // in the world: the south west corner, and from one point to the next
        std::vector<uint8_t> Ids;       // row by row from the south, 9 is outside of Skyrim
        std::vector<Piece> Pieces;
    };
    // The first time it takes a moment. False when it can't be worked out
    [[nodiscard]] bool GetLand(Land& aLand) const noexcept;

    // For the display of a battle. aPlace as BattleRoad counts them: 0 to 8 the cities, the villages further up
    // Every army this player has heard of that is still on its way there, whoever arrives first in front
    [[nodiscard]] std::vector<BoardExtra::Army> ComingTo(size_t aPlace) const noexcept;
    [[nodiscard]] uint8_t HolderOf(size_t aPlace) const noexcept; // 0xFF when nobody has said
    [[nodiscard]] std::string CallSide(uint8_t aSide) const noexcept;
    // Where a man of somebody's platoon fell: a cross in the color of his side on the map
    void MarkFallen(uint8_t aSide, const NiPoint3& acAt) noexcept;
    // The side this player serves, 0xFF for nobody
    [[nodiscard]] uint8_t GetSworn() const noexcept { return m_sworn; }
    // Whether that side lends this player some of its men (server: BattleRep.inl)
    [[nodiscard]] bool TrustsMe(uint8_t aSide) const noexcept { return aSide < m_standings.size() && m_standings[aSide] && *m_standings[aSide] >= 50; }
    // What the player presses while the map is open, before the game's menus get it. Whether it was meant for the panel and not for them
    [[nodiscard]] bool OnButton(uint32_t aDevice, uint32_t aKey, bool aIsDown, bool aIsFirst) noexcept;
    // Test only, see TestCommands
    void Test(const std::string& acLine) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnBattle(const NotifyBattle& acMessage) noexcept;
    void OnSight(const NotifySight& acMessage) noexcept;
    void OnDraw() noexcept;


  private:
    using Clock = std::chrono::steady_clock;
    enum class Bond : uint8_t { kEnemy, kNeutral, kAlly };
    struct Threat
    {
        uint8_t City{}, Side{};
        Clock::time_point Arrives{};
    };
    // What a city or a whole side is worth: its people earn gold, and gold makes soldiers. Everything per day of the game
    struct Worth
    {
        uint32_t People{}, Captives{}, Gold{}, NewSoldiers{};
        uint32_t Soldiers{}, MostSoldiers{};
        uint32_t Gear{}; // 1 to 4, 0 as long as the server doesn't say
        uint32_t Flags{}; // of a place: how many have to be taken
        uint32_t PeopleMost{}; // so many live there when nobody is dead
    };
    struct Carrier // somebody with a message of this player's side: on a horse, or a bird
    {
        uint8_t What{}, Side{}, From{}, To{}; // as in NotifyBattle::Carrier
        bool IsAround{};
        float All{};
        Clock::time_point Arrives{};
        std::array<float, 3> Start{}, End{}; // of a bird
    };
    struct Captain // of this player's side
    {
        uint8_t Is{}, To{}; // as in NotifyBattle::Captain
        float X{}, Y{};
        uint32_t Men{};
        std::string Name;
    };
    struct LeaderAt // of a side, where this player could know him to be
    {
        uint8_t Side{}, Is{}; // as in NotifyBattle::Leader
        float X{}, Y{};
        uint32_t Minutes{};
    };
    struct Change // of a number on the panel, shown for a few seconds
    {
        int By{};
        Clock::time_point At{};
    };
    // A name that a side has given itself, and what its people are called. Empty as long as the server doesn't say
    struct OwnName
    {
        std::string Name, People;
    };
    // The soldiers one side has in a fight, or on the way to it
    struct Troop
    {
        uint8_t Side{};
        bool IsAttacking{};
        uint32_t Soldiers{}, Sent{}; // alive now, and at the beginning
        Clock::time_point Arrives{};
    };
    // For a city, or between two armies on the road. The first one of those who attack and of those who defend is the one whose war it is, the
    // others have joined. A city without an attack that this player knows of has only its own soldiers
    struct Fight
    {
        uint8_t City{};
        float X{}, Y{}, Z{};
        std::vector<Troop> Troops;
    };
    // Where an army has been on its way
    struct Trail
    {
        uint8_t Side{};
        std::vector<std::array<float, 3>> Line;                    // along its roads, up to where it is
        std::vector<std::pair<std::array<float, 3>, bool>> Places; // those it has reached, and whether it took them
        std::vector<std::array<float, 3>> Ahead;                   // the roads it has yet to walk, the last point is its goal
    };
    struct Pole // a flag that somebody has to take
    {
        uint8_t Place{}, Index{}, Count{}, Side{}, Raises{}, Up{}; // as in NotifyBattle::Flag
    };
    struct Wish // of the leader of a side
    {
        uint8_t Side{}, What{}, Place{}; // as in NotifyBattle::Wish
    };
    struct Fallen
    {
        std::array<float, 3> At{};
        uint8_t Side{};
    };
    struct Button // on the panel
    {
        std::array<float, 4> Box{}; // left, top, right, bottom in pixels
        std::string Order;          // what the server is told. Empty: closes the panel
        bool IsOff{};               // it was clicked a moment ago
    };
    struct Shade
    {
        float R{}, G{}, B{}, A{};
    };

    void SortThreats() noexcept;
    void AddTrail(uint8_t aSide, uint32_t aDone, const std::vector<uint8_t>& acPlaces, const std::vector<uint8_t>& acAhead) noexcept;
    // What gets land of its own besides the cities, and who has it
    void FindPlaces() noexcept;
    [[nodiscard]] std::vector<float> WeighPlaces(const std::vector<const BattleMuster*>& acPlaces) const noexcept;
    [[nodiscard]] uint8_t OwnerOfPlace(size_t aIndex) const noexcept;
    // The side of every piece of land, by its number
    [[nodiscard]] std::vector<uint8_t> ListOwners() const noexcept;
    void Aim() noexcept; // which piece of land the player points at
    void DrawTrails(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    // The commanders of the player's side with their men, and whoever carries a message of theirs, with the time until it's there
    void DrawLeaders(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    void DrawCaptains(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    void DrawCarriers(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    // What has changed in every place since the last message: aBefore and m_cities
    void MarkChanges(const std::vector<Worth>& acBefore) noexcept;
    [[nodiscard]] bool CanShow() const noexcept;
    [[nodiscard]] Bond GetBond(uint8_t aSide, uint8_t aOther) const noexcept;
    // What they think of each other, -100 to 100
    [[nodiscard]] std::optional<int> GetFeeling(uint8_t aSide, uint8_t aOther) const noexcept;
    [[nodiscard]] std::string NameOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::string PeopleOf(uint8_t aSide) const noexcept;
    [[nodiscard]] std::vector<uint8_t> ListSides() const noexcept;
    [[nodiscard]] bool IsContested(size_t aCity) const noexcept;
    void Choose(int aStep) noexcept;
    void DrawNames(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    void DrawThreats(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    [[nodiscard]] float GetRoom(float aX, float aWide) const noexcept;
    [[nodiscard]] float GetLegendTop(float aWidth, float aHeight) const noexcept;
    void DrawLegend(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    void DrawWorth(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    // Where a fight is on the screen, in pixels. None when that is outside of it
    [[nodiscard]] std::optional<std::array<float, 2>> FindFight(const Fight& acFight, float aWidth, float aHeight) const noexcept;
    void Point(float aWidth, float aHeight) noexcept;
    void DrawRoadFights(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    void DrawFight(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    // Everybody in it, group by group, from aTop on the stage. Returns where that ends. With an alpha of 0 it only measures
    [[nodiscard]] float DrawParties(ImDrawList& aList, float aHeight, const Fight& acFight, float aLeft, float aRight, float aTop, float aAlpha) const noexcept;
    // Those who attack, those of them who are after the place for themselves against the first ones, and those who defend
    [[nodiscard]] std::array<std::vector<const Troop*>, 3> SortTroops(const Fight& acFight) const noexcept;

    // The panel, in TerritoryPanel.inl
    void HookInput() noexcept;
    void OnChat(const NotifyChatMessageBroadcast& acMessage) noexcept;
    void OnShot(const ProjectileLaunchedEvent& acEvent) noexcept; // an arrow or a spell, for the birds
    void MarkPlaces() noexcept;                                    // the finished towns get their marker on the map
    [[nodiscard]] size_t PlaceOf(uint8_t aLand) const noexcept; // as BattleRoad counts them, BattleRoad::kPlaces for none
    void Select(uint8_t aLand) noexcept;                        // once more closes it
    void Press(const Button& acButton) noexcept;
    [[nodiscard]] bool IsOnPanel() const noexcept; // the mouse
    void DrawLand(ImDrawList& aList, float aWidth, float aHeight) noexcept;
    // Returns where it ends. With an alpha of 0 it only measures
    [[nodiscard]] float FillPanel(ImDrawList& aList, float aHeight, float aLeft, float aRight, float aTop, float aAlpha) noexcept;
    void DrawArrow(ImDrawList& aList) const noexcept;
    void DrawFallen(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    // TerritorySight.inl
    [[nodiscard]] std::vector<bool> FindOtherMarks(const void* apMap) const noexcept;
    void AskForSight() noexcept;
    void DrawSight(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    void DrawPosts(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    void DrawHideouts(ImDrawList& aList, float aWidth, float aHeight) const noexcept; // the caves men can hide in
    void DrawLeaderWays(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    void DrawPlans(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    void DrawGoals(ImDrawList& aList, float aWidth, float aHeight) const noexcept; // TerritoryGoals.inl
    // More enemies than anybody overlooks stand on land of theirs or of a friend, as far as somebody sees them
    struct Breach
    {
        float X{}, Y{}; // the middle of them
        uint32_t Men{};
        uint8_t Side{}; // most of them
    };
    void FindBreaches(const std::vector<uint8_t>& acOwners) noexcept;
    void DrawBreaches(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    bool TestPanel(const std::string& acWhat, std::istream& aWords) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::unique_ptr<TerritoryPainter> m_pPainter;
    std::unique_ptr<CourierBirds> m_pBirds;

    mutable std::mutex m_lock; // the map is painted by whoever draws
    std::vector<uint8_t> m_owners;    // of each city, in the order of BattleGround::All
    std::vector<uint8_t> m_relations; // of every two sides: 0-1, 0-2 and so on, then 1-2
    std::vector<int8_t> m_feelings;   // in the same order
    std::array<OwnName, 16> m_names{};
    std::array<std::optional<int8_t>, 16> m_standings{}; // what a side thinks of this player, -100 to 100
    std::vector<Threat> m_threats;
    std::vector<Trail> m_trails;
    std::vector<Carrier> m_carriers;
    std::vector<Captain> m_captains;
    std::vector<LeaderAt> m_leaders;
    std::vector<std::array<Change, 2>> m_changes; // villagers and soldiers of each place, in the order of m_cities
    std::vector<Worth> m_cities, m_sides; // in the same orders. Empty when the server doesn't say
    std::vector<uint32_t> m_treasuries;
    std::vector<Fight> m_fights;
    std::array<float, 2> m_cursor{-1.f, -1.f}; // where the player points, 0 to 1 from the upper left corner
    int m_marked{-1}; // the city whose mark the map itself shows as chosen, with the mouse or the stick
    Fight m_pointed; // the one they point at, or did until a moment ago
    float m_pointing{}; // how much of it is shown
    int m_testPoint{-1};
    uint32_t m_contested{}; // a bit for every city somebody fights for
    size_t m_friends{}; // others in the party
    bool m_isOn{}, m_isOpen{}, m_isBlind{}, m_probe{};
    bool m_isCovered{}; // by the local map or a question, so nothing gets written on top of it
    int m_chosen{-1}; // a side, or all of them
    float m_strength{}, m_glow{};
    std::array<Shade, TerritoryField::kIds> m_fill{}, m_edge{}; // as shown right now: they fade when a place changes hands
    std::array<float, TerritoryField::kIds> m_lit{};            // and light up under the pointer
    std::vector<const BattleMuster*> m_places;                  // in the order of their numbers on the map, from TerritoryField::kFirstPlace
    std::vector<float> m_weights;                               // how much land they get, behind the nine cities
    std::vector<std::pair<uint8_t, uint8_t>> m_seats;           // camps that can be taken: the place and who has it
    uint8_t m_aimed{TerritoryField::kNobody};                   // the piece of land under the pointer
    bool m_isPad{};                                             // the pointer is the middle of the screen, moved with a controller
    std::array<float, 2> m_testAim{-1.f, -1.f};
    float m_shiftBy{1.f}; // see TerritoryPainter::Look::OffX
    uint32_t m_padPacket{};
    Clock::time_point m_lastPaint{};
    uint8_t m_sworn{0xFF}; // the side this player serves
    std::vector<Pole> m_poles;
    std::vector<Wish> m_wishes;
    std::vector<Fallen> m_fallen;
    std::vector<NotifySight::Unit> m_sight; // the soldiers this player knows of, as long as the map is open
    std::vector<NotifySight::Post> m_posts;
    std::vector<NotifySight::Leader> m_ways; // the leaders who are seen right now
    std::vector<NotifySight::Plan> m_plans;  // of those a spy is with
    uint64_t m_open{};                       // a bit for each of them
    std::map<uint8_t, Breach> m_breaches; // by the piece of land
    Clock::time_point m_nextSight{};
    uint8_t m_knownPlace{255}; // whose lines these are, see NotifySight
    std::string m_knownSoldiers;
    std::vector<NotifySight::Line> m_known;
    // On the main thread: the game's marks that have no part in the war, in its order, and those of the settlement mods
    std::vector<bool> m_otherMarks;
    std::set<uint32_t> m_ownMarks;
    bool m_areMarksHidden{};
    Clock::time_point m_nextMarks{};
    int m_pinned{-1};     // the piece of land whose panel is open
    uint8_t m_panelOf{TerritoryField::kNobody}; // the one it shows, also while it fades
    float m_pinning{};    // how much of it is shown
    std::array<float, 4> m_panel{};             // where it is, in pixels
    std::array<float, 2> m_size{1.f, 1.f};      // of the screen
    std::vector<Button> m_buttons;
    int m_row{};          // the button a controller is on
    std::vector<std::pair<std::string, Clock::time_point>> m_ordered; // what was clicked, and when
    std::vector<std::string> m_answer;
    std::vector<std::pair<uint32_t, uint32_t>> m_held; // what is pressed and was ours: device and key
    bool m_isPressed{};   // the mouse on a piece of land, until it's let go or moved
    uint8_t m_pressedLand{TerritoryField::kNobody};
    std::array<float, 2> m_pressedAt{};
    bool m_isOnMark{};    // one of the game's own is under the pointer
    std::array<bool, 3> m_wasDown{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectConnection;
    entt::scoped_connection m_battleConnection;
    entt::scoped_connection m_drawConnection;
    entt::scoped_connection m_chatConnection;
    entt::scoped_connection m_shotConnection;
    entt::scoped_connection m_sightConnection;
    bool m_hasMarked{};
};
