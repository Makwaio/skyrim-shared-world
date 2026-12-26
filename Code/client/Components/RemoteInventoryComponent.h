#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/Inventory.h>

// What someone else's NPC carries in the game that owns it. Loading its body makes this game hand out an outfit and roll
// its loot once more, after the owner's belongings were put on it: CharacterService checks and puts that right.
// Also there for a moment when this player just took the NPC over and its body is still being made: until then nothing
// the game does to its belongings is passed on.
struct RemoteInventoryComponent
{
    Inventory Content{};
    std::chrono::steady_clock::time_point CheckAt{};
    std::chrono::steady_clock::time_point Since{};
    uint8_t Tries{};
    bool WornKnown{true}; // nothing put on or off since
};
