#pragma once

#include <chrono>
#include <cstdint>
#include <map>

// Whoever this game has just taken over and who lies dead for everybody else. Until they have lain down here once, nobody is told that
// they live: that got them up for everybody (07:58, 28/12). Whoever is raised on purpose (Actor::GetUp) is out of it at once.
// Main thread only.
struct Actor;

namespace SharedDeath
{
void DropDeferredKill(Actor* apActor) noexcept; // a script's "don't let them die yet" no longer counts
void LayDown(Actor* apActor) noexcept;          // dead on the spot, for when Actor::Kill() does nothing

struct Order
{
    std::chrono::steady_clock::time_point Since{};
    std::chrono::steady_clock::time_point Next{};
    uint32_t Tries{};
};
inline std::map<uint32_t, Order> s_orders; // By form id

inline void Expect(uint32_t aFormId) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    s_orders[aFormId] = {cNow, cNow + std::chrono::milliseconds(200), 0};
}
} // namespace SharedDeath
