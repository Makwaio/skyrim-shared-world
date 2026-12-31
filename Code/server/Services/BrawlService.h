#pragma once

#include <Events/PacketEvent.h>
#include <Structs/BrawlMoves.h>

struct NotifyBrawl;
struct PlayerLeaveEvent;
struct RequestBrawl;
struct UpdateEvent;
struct World;

/**
 * @brief Bare-hand martial arts: shows everybody near what somebody does, and knows who holds whom.
 */
struct BrawlService
{
    BrawlService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~BrawlService() noexcept = default;

    TP_NOCOPYMOVE(BrawlService);

private:
    using Clock = std::chrono::steady_clock;

    struct Grip
    {
        entt::entity By, Target;
        Clock::time_point Until;
        uint32_t PlayerId; // of whoever holds
    };

    struct Rate
    {
        Clock::time_point Since;
        uint32_t Count;
    };

    void OnRequest(const PacketEvent<RequestBrawl>& acMessage) noexcept;
    void OnLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;

    void Free(size_t aGrip, bool aBrokeFree, const Player* apNot) noexcept;
    [[nodiscard]] std::optional<float> Between(entt::entity aOne, entt::entity aOther) const noexcept;

    World& m_world;
    std::vector<Grip> m_grips;
    std::vector<Grip> m_pins; // who sits on which player
    std::unordered_map<uint32_t, Rate> m_rates; // by player

    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_leaveConnection;
    entt::scoped_connection m_updateConnection;
};
