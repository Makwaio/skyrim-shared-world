#pragma once

#include <Services/GorePieces.h>

#include <mutex>
#include <map>
#include <set>

struct World;
struct TransportService;
struct NotifyCut;
struct CharacterSpawnRequest;
struct UpdateEvent;
struct DisconnectedEvent;
struct Actor;

/**
 * @brief Heads, arms, legs and halves that come off people who are killed with a blade or an axe.
 *
 * The game where the deadly blow counts tells the server about it, and the server says to everybody what comes off
 * (NotifyCut). GorePieces shows it. Never children, and nobody who only goes down.
 */
struct GoreService
{
    using Clock = std::chrono::steady_clock;

    GoreService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~GoreService() noexcept = default;

    TP_NOCOPYMOVE(GoreService);

    // Where a blow has arrived, a HitData, after it took their health. On any thread
    static void OnBlow(Actor* apVictim, const void* apHit) noexcept;
    // A last cut to the throat: if they die within a moment, it's the head that comes off
    static void Behead(uint32_t aFormId) noexcept;
    // The axe on the block: at once, whoever it is still kneels. The server's word for everybody else comes on top
    void CutHead(Actor* apActor, uint8_t aWay, uint8_t aForce) noexcept;
    // Before a picture is drawn
    void Draw() noexcept;

    // For tests: at once and in this game only
    [[nodiscard]] bool IsHeadOff(uint32_t aFormId) const noexcept { return m_pieces.IsHeadOff(aFormId); }
    void TestCut(uint32_t aFormId, uint16_t aParts, float aForce) noexcept;
    void TestReport() const noexcept;

private:
    struct Order
    {
        uint32_t ServerId;
        uint16_t Parts;
        bool IsOld;
        uint8_t Way, Force;
        uint32_t Seed;
        Clock::time_point Until;
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnCut(const NotifyCut& acMessage) noexcept;
    void OnSpawn(const CharacterSpawnRequest& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    static void WatchFinisher() noexcept;
    void TellDeaths() noexcept;
    void Follow() noexcept;
    void Remember(Actor* apActor) noexcept;
    [[nodiscard]] bool Show(Actor* apActor, uint16_t aParts, bool aIsOld, const glm::vec3& acPush, uint32_t aSeed) noexcept;

    World& m_world;
    TransportService& m_transport;
    GorePieces m_pieces;
    std::vector<Order> m_orders;
    struct Stain // blood that lands on the ground beside a wound
    {
        uint32_t ActorId;
        uint8_t Part;
        uint8_t Left;
        Clock::time_point Next;
    };
    void Gush(Actor* apActor, uint16_t aParts) noexcept; // the sound of it, and blood on the ground for a moment
    void Stains() noexcept;

    std::vector<Stain> m_stains;
    std::set<uint32_t> m_dead; // that lost something, by form id
    struct Loser // a player who did
    {
        Clock::time_point Since{};
        bool WasDown{};
    };
    std::map<uint32_t, Loser> m_players; // by form id
    Clock::time_point m_nextLook{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_cutConnection;
    entt::scoped_connection m_spawnConnection;
    entt::scoped_connection m_disconnectedConnection;
};
