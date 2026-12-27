#pragma once

#include <chrono>

struct World;
struct TransportService;
struct NotifyDodge;
struct DisconnectedEvent;
struct Actor;

/**
 * @brief A dodge on the sprint key, and favorites hotkeys that cast their spell at once.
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
    // On the main thread, a favorites hotkey (0 to 7). True: its spell was cast, or can't be cast right now
    bool OnHotkey(uint8_t aSlot) noexcept;
    // On any thread: this player, in the first moment of a dodge
    [[nodiscard]] static bool IsUntouchable(const Actor* apActor) noexcept;

private:
    void OnNotifyDodge(const NotifyDodge& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::chrono::steady_clock::time_point m_nextDodge{};
    std::chrono::steady_clock::time_point m_nextCast{};

    entt::scoped_connection m_dodgeConnection;
    entt::scoped_connection m_disconnectedConnection;
};
