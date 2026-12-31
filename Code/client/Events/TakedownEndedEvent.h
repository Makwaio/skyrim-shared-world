#pragma once

// A thief's takedown is over, however it went (TakedownService). Form ids
struct TakedownEndedEvent
{
    uint32_t ById{};
    uint32_t VictimId{};
    bool IsDead{}; // the victim
};
