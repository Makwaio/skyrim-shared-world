#pragma once

#include <Messages/NotifyBattle.h>
#include <PlayerCharacter.h>

#include <chrono>
#include <map>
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
struct ActorRemovedEvent;

/**
 * @brief A battle for a city as this game sees it. The server says how many come and from where (see Battle there), the game
 * lets the ones it runs hunt: whoever has nobody to fight goes on to the next part of the city, and for whoever is close.
 * It also gives the people their way to safety and draws how the battle stands.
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
    // Somebody begins to say a line
    static void OnLine(uint32_t aLineId) noexcept;
    // For tests: everybody in it as this game sees them, by their number on the server to compare with the other game
    [[nodiscard]] std::string Report() noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnBattle(const NotifyBattle& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept;
    void OnDraw() noexcept;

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
    struct Fighter
    {
        size_t Goal{};
        float LastX{}, LastY{};
        Clock::time_point MovedAt{}, ArrivedAt{}, NextHunt{};
        uint32_t Stuck{};
        float FightX{}, FightY{}; // where they were when they last got anywhere in a fight
        Clock::time_point FightAt{}, CalmUntil{};
        float Temper{}; // how aggressive they were before they gave somebody up
        std::optional<Clock::time_point> DiedAt;
    };
    struct Dweller
    {
        bool HasRole{};  // in the quest, so they have the way to safety
        uint32_t TakenIn{}, TakenOut{};
        bool IsHome{}; // sent there after the battle
        Clock::time_point NextIn{}, NextOut{};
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
    void UpdatePeople(Clock::time_point aNow) noexcept;
    void SendHome(Clock::time_point aNow) noexcept;
    void FreePeople() noexcept;
    void ClearField(Clock::time_point aNow) noexcept;
    void UpdateSigns() noexcept;
    void TellFrames(Clock::time_point aNow) noexcept;
    // Whoever holds the city: its own guards or theirs, and where its Jarl is
    void UpdateTown(Clock::time_point aNow) noexcept;
    void UpdateJarl(bool aHasFled) noexcept;
    [[nodiscard]] bool IsRunElsewhere(uint32_t aFormId) const noexcept;

    World& m_world;
    TransportService& m_transport;

    NotifyBattle m_battle{};
    bool m_isOn{}, m_isMarked{};
    std::optional<Clock::time_point> m_endedAt;
    Clock::time_point m_heardAt{}, m_nextStep{}, m_nextTown{}, m_framesSince{};
    uint32_t m_frames{};
    bool m_hasHeard{};  // from this server
    bool m_isJarlSent{};
    std::map<uint32_t, Role> m_roles;
    std::map<uint32_t, Fighter> m_fighters; // those this game runs
    std::map<uint32_t, Clock::time_point> m_outOfReach; // whom nobody could get to, until they try again
    std::vector<Dweller> m_people;
    bool m_areFree{}; // nobody has an order from a battle that is long over

    std::mutex m_drawLock;
    struct Board
    {
        bool IsShown{}, IsOver{}, IsWon{}, AreWeAttacking{};
        std::string Title, Detail;
        std::string Enemies, Allies, Taking;
        uint32_t Attackers{}, AttackersLeft{}, Defenders{}, DefendersLeft{}, Saved{}, Running{}, Dead{}, Hold{};
        std::vector<Sign> Signs;
    } m_board;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_battleConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_removedConnection;
    entt::scoped_connection m_drawConnection;
};
