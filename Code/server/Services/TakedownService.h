#pragma once

#include <Events/PacketEvent.h>

struct NotifyTakedown;
struct PlayerLeaveEvent;
struct RequestTakedown;
struct UpdateEvent;
struct World;

/**
 * @brief Thieves who take somebody down from behind: one at a time for everybody, and every game around sees the same.
 */
struct TakedownService
{
    TakedownService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~TakedownService() noexcept = default;

    TP_NOCOPYMOVE(TakedownService);

    [[nodiscard]] bool IsBusy(entt::entity aWho) const noexcept;

private:
    using Clock = std::chrono::steady_clock;

    struct Takedown
    {
        entt::entity By, Victim;
        Clock::time_point Until;
        uint32_t PlayerId; // whose game began it
    };

    void OnRequest(const PacketEvent<RequestTakedown>& acMessage) noexcept;
    void OnLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void End(size_t aOne, uint8_t aKind, bool aIsDead, const Player* apNot) noexcept;

    World& m_world;
    std::vector<Takedown> m_takedowns;

    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_leaveConnection;
    entt::scoped_connection m_updateConnection;
};
