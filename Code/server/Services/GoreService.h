#pragma once

#include <Events/PacketEvent.h>

#include <chrono>
#include <functional>
#include <map>
#include <random>
#include <unordered_map>

struct World;
struct CharacterSpawnedEvent;
struct PlayerRespawnRequest;
struct RequestCut;
struct UpdateEvent;

/**
 * @brief What is cut off whom.
 *
 * The game where a deadly blow counts tells of it, dice are thrown here, and every game around shows the same. It stays on
 * the body: whoever comes later gets to know it with the body, and it's over once they live again.
 */
struct GoreService
{
    using Clock = std::chrono::steady_clock;

    GoreService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~GoreService() noexcept = default;

    TP_NOCOPYMOVE(GoreService);

    // Which parts come off, none most of the time. aDice: one number from 0 to 1 after the other
    [[nodiscard]] static uint16_t Pick(const RequestCut& acBlow, uint32_t aPercent, std::function<float()> aDice) noexcept;
    // Without dice, as an axe on the block does it
    void Cut(entt::entity aWho, uint16_t aParts, uint8_t aWay, uint8_t aForce) noexcept;
    // Dead or alive again, by whoever runs them
    void OnDeath(entt::entity aWho, bool aIsDead) noexcept;

private:
    void OnRequest(const PacketEvent<RequestCut>& acMessage) noexcept;
    void OnRespawn(const PacketEvent<PlayerRespawnRequest>& acMessage) noexcept;
    void OnSpawned(const CharacterSpawnedEvent& acEvent) noexcept;
    void Tell(entt::entity aWho, uint16_t aParts, bool aIsOld, uint8_t aWay, uint8_t aForce) noexcept;

    World& m_world;
    std::mt19937 m_random{std::random_device{}()};
    std::unordered_map<uint32_t, Clock::time_point> m_thrown; // server ids the dice are thrown for already
    std::map<std::pair<uint32_t, uint32_t>, uint16_t> m_known; // bodies by their form, for when all games had left them

    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_respawnConnection;
    entt::scoped_connection m_spawnedConnection;
};
