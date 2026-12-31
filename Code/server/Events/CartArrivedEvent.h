#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * @brief Dispatched when a cart that somebody called is home. The players in it are locked up by PrisonService, the people are still
 * bound and in it: whoever keeps captives takes them (Untie), after a while the cart is gone and they stand there.
 */
struct CartArrivedEvent
{
    uint32_t Id{};
    size_t Place{}; // of BattleRoad
    uint8_t Side{};
    std::vector<entt::entity> People; // no players
};
