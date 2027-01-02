#pragma once

// The game's lists of whom a combat group fights, read the safe way (CombatGroup.cpp)
namespace CombatLists
{
// Once a frame, on the main thread: reads combat-lists.txt and says what there is to say
void Update() noexcept;
} // namespace CombatLists
