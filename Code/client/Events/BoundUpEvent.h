#pragma once
#include <cstdint>

// The rope is tight around the hands of somebody who stood or knelt, see BrawlService::BindUp
struct BoundUpEvent
{
    uint32_t By;   // form ids
    uint32_t Whom;
};
