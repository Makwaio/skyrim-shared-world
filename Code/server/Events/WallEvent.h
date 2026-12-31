#pragma once

#include <cstdint>

// A piece of a wall was broken through, or stands again. See RuinService
struct WallEvent
{
    uint8_t Place{};
    uint16_t Piece{}; // in Building::All()
    float X{}, Y{};
    bool IsOpen{}; // people get through
};
