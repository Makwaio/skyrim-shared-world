#pragma once

#include <Services/BattleBoard.h>
#include "Generic/TerritoryField.h"
#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyBattle;
struct NotifyChatMessageBroadcast;
struct NiPoint3;
struct TerritoryPainter;
struct ImDrawList;
struct BattleMuster;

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
    // What the player presses while the map is open, before the game's menus get it. Whether it was meant for the panel and not for them
    [[nodiscard]] bool OnButton(uint32_t aDevice, uint32_t aKey, bool aIsDown, bool aIsFirst) noexcept;
    // Test only, see TestCommands
    void Test(const std::string& acLine) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnBattle(const NotifyBattle& acMessage) noexcept;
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
    [[nodiscard]] uint8_t OwnerOfPlace(size_t aIndex) const noexcept;
    // The side of every piece of land, by its number
    [[nodiscard]] std::vector<uint8_t> ListOwners() const noexcept;
    void Aim() noexcept; // which piece of land the player points at
    void DrawTrails(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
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
    [[nodiscard]] size_t PlaceOf(uint8_t aLand) const noexcept; // as BattleRoad counts them, BattleRoad::kPlaces for none
    void Select(uint8_t aLand) noexcept;                        // once more closes it
    void Press(const Button& acButton) noexcept;
    [[nodiscard]] bool IsOnPanel() const noexcept; // the mouse
    void DrawLand(ImDrawList& aList, float aWidth, float aHeight) noexcept;
    // Returns where it ends. With an alpha of 0 it only measures
    [[nodiscard]] float FillPanel(ImDrawList& aList, float aHeight, float aLeft, float aRight, float aTop, float aAlpha) noexcept;
    void DrawArrow(ImDrawList& aList) const noexcept;
    void DrawFallen(ImDrawList& aList, float aWidth, float aHeight) const noexcept;
    bool TestPanel(const std::string& acWhat, std::istream& aWords) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::unique_ptr<TerritoryPainter> m_pPainter;

    mutable std::mutex m_lock; // the map is painted by whoever draws
    std::vector<uint8_t> m_owners;    // of each city, in the order of BattleGround::All
    std::vector<uint8_t> m_relations; // of every two sides: 0-1, 0-2 and so on, then 1-2
    std::vector<int8_t> m_feelings;   // in the same order
    std::array<OwnName, 16> m_names{};
    std::array<std::optional<int8_t>, 16> m_standings{}; // what a side thinks of this player, -100 to 100
    std::vector<Threat> m_threats;
    std::vector<Trail> m_trails;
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
};
