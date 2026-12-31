#pragma once

#include <entt/entt.hpp>

#include <cstddef>

/**
 * @brief Somebody a guard walked to jail is in it, see ShackleService::MarchToJail. City in the order of BattleGround::All.
 */
struct JailedEvent
{
    entt::entity Who{entt::null};
    size_t City{};
};
