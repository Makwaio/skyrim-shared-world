#pragma once

#include <entt/entt.hpp>

/**
 * @brief Somebody's hands are free again: untied, freed by the server, dead or gone. Who may not be valid any more.
 */
struct BondEndedEvent
{
    entt::entity Who{entt::null};
    entt::entity By{entt::null}; // whoever cut them loose, or null
};
