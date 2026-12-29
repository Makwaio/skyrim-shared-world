#pragma once

#include <chrono>
#include <unordered_map>

struct World;
struct TransportService;
struct NotifyDodge;
struct DisconnectedEvent;
struct UpdateEvent;
struct Actor;
struct PlayerCharacter;
struct TESActionData;

/**
 * @brief A dodge on the sprint key, a second jump in the air with a front flip, and favorites hotkeys that cast their spell at once.
 *
 * Skyrim has the moves for a dodge, it just never uses them. Every game decides what hits its own player, so the others only
 * have to see it: the server passes the way on.
 */
struct CombatMovesService
{
    CombatMovesService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~CombatMovesService() noexcept = default;

    TP_NOCOPYMOVE(CombatMovesService);

    // On the main thread. How the player moves: -1 left to 1 right, -1 back to 1 forward. True: the key has done its work
    bool OnSprintKey(float aSide, float aAhead) noexcept;
    // Let go of at once while walking forward: a dash instead of a sprint
    void OnSprintTap(float aSide, float aAhead) noexcept;
    // On the main thread, before the game sees the key. In the air it's the second jump, one for each time off the ground
    void OnJumpKey(float aSide, float aAhead) noexcept;
    // On the main thread, a favorites hotkey (0 to 7). True: its spell was cast, or can't be cast right now
    bool OnHotkey(uint8_t aSlot) noexcept;
    // Somebody this game runs, a RequestDodge::Way. Which move it was, null: their body has none for it
    const char* DodgeAs(Actor* apActor, uint32_t aServerId, uint8_t aWay) noexcept;
    // Somebody this game runs who is in the air already: the second jump. False: they aren't, or their body can't
    bool FlipAs(Actor* apActor, uint32_t aServerId) noexcept;
    enum class Blow : uint8_t
    {
        kUsual,
        kOutOfDash, // the action says already which movement it is
        kNone       // not now: the button is still held from the blow that runs, or a blow in the air waits for it
    };
    // On the main thread, this player is about to begin an action
    Blow OnAction(TESActionData& arAction) noexcept;
    // The body doesn't know that movement, so it goes the usual way
    void OnRefused(TESActionData& arAction) noexcept;
    // On the main thread, before the game sees the jump key. A swing that has only just begun gives way to the jump and is made in the air
    // True: it needs the key again until they are off the ground
    bool OnJumpInSwing() noexcept;
    // On any thread: an enemy's blow out of a front flip has hurt this player
    void OnThrown(uint32_t aByFormId) noexcept;
    // On any thread: this player strikes out of a dodge
    [[nodiscard]] static bool IsInDashAttack() noexcept;
    // On any thread: this player or an NPC, in the first moment of a dodge
    [[nodiscard]] static bool IsUntouchable(const Actor* apActor) noexcept;

private:
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnNotifyDodge(const NotifyDodge& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void Quicken(PlayerCharacter* apPlayer) noexcept;
    void Slow(PlayerCharacter* apPlayer) noexcept;
    void StrikeInAir(PlayerCharacter* apPlayer) noexcept;
    void StrikeHeldBack(PlayerCharacter* apPlayer) noexcept;
    void Strike(PlayerCharacter* apPlayer, uint32_t aAction) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::chrono::steady_clock::time_point m_nextDodge{};
    std::chrono::steady_clock::time_point m_nextCast{};
    bool m_hasFlipped{}; // since they were on the ground
    struct Flip
    {
        std::chrono::steady_clock::time_point At;
        float From; // how high they were
    };
    std::unordered_map<uint32_t, Flip> m_flips; // until they're down
    std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> m_turnsBack; // backflips, and when to end each

    std::chrono::steady_clock::time_point m_dashedAt{};
    bool m_hasStruck{true}; // since the last dodge
    std::chrono::steady_clock::time_point m_strikesSince{};
    struct Speed
    {
        float Was{}, Is{}; // Is 0: as the game left it
    };
    Speed m_speeds[2]; // of the arms, right and left

    uint32_t m_lastSwing{}; // the action, on the ground
    std::chrono::steady_clock::time_point m_lastSwingAt{};
    uint32_t m_strikeInAir{}; // the action that waits for the feet to be off the ground
    std::chrono::steady_clock::time_point m_strikeBy{}, m_offGroundAt{};
    uint32_t m_heldBack{}; // the blow in the air that waits while the button is down
    std::chrono::steady_clock::time_point m_heldBackAt{};
    bool m_isStriking{}; // the blow is ours

    entt::scoped_connection m_updateConnection;

    entt::scoped_connection m_dodgeConnection;
    entt::scoped_connection m_disconnectedConnection;
};
