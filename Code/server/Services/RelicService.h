#pragma once

#include <Events/PacketEvent.h>
#include <Structs/GameId.h>

#include <map>
#include <random>

struct RequestDeathStateChange;
struct World;

/**
 * @brief The old weapons of the gods lie with the bosses: now and then one is on the body of whoever ruled a place, of a dragon
 * priest or a dragon.
 *
 * The server puts it there, so it's the same one for everybody and there is only one of it. What was found least comes first.
 */
struct RelicService
{
    RelicService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~RelicService() noexcept = default;

    TP_NOCOPYMOVE(RelicService);

private:
    void OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept;
    [[nodiscard]] bool IsBoss(entt::entity aEntity) const noexcept;
    void Load() noexcept;
    void Save() const noexcept;

    World& m_world;
    std::mt19937 m_random{std::random_device{}()};
    std::map<uint32_t, uint32_t> m_found; // how often each of them was there, by its id
    uint32_t m_without{};                 // bosses in a row that had nothing
    bool m_isLoaded{};
    std::unordered_map<entt::entity, std::chrono::steady_clock::time_point> m_seen; // a death is told more than once

    entt::scoped_connection m_deathConnection;
};
