#pragma once

#include <entt/entt.hpp>

/**
 * @brief A prisoner cart can't go on, because its driver was killed. It stays where it is until whoever sent it takes it away.
 */
struct CartStoppedEvent
{
    uint32_t Id{};
    entt::entity By{entt::null}; // the player who was closest to it
};
