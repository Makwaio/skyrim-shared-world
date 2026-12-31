#pragma once

#include <cstdint>

/**
 * @brief This player sat on somebody and has just tied their hands, see BrawlService::Tie.
 */
struct BoundUnderEvent
{
    uint32_t Victim; // form id
};
