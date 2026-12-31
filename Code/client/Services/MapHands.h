#pragma once

#include <cstdint>
#include <string>

struct Actor;

/**
 * @brief A map or a scroll in somebody's hands, before the map or the War Table comes up: the right hand takes it from the belt, both open it,
 * and over the scroll a quill writes. It is a picture only, nothing of it is ever in an inventory.
 *
 * The arms are bent and the paper is laid out anew for every picture (MapHandsPose.h), so whoever holds it can walk on. The others are told
 * with RequestDodge::kMapOut and its neighbours and see the same.
 *
 * map-hands.txt next to the program: "off", or how much faster than usual (1).
 */
namespace MapHands
{
// On any thread, the game wants to show its map. True: later, it is asked for again when the paper is open
bool HoldMapBack() noexcept;
// On the main thread, the War Table is wanted. True: wait until IsTableReady
bool TakeOutTable() noexcept;
bool IsTableReady() noexcept;
void OnTableOpen() noexcept;
// It is closed, or won't come: the scroll is rolled up. Nothing happens without one
void OnTableClosed() noexcept;

// Around the picture: first what was bent for the last one is put back, then everything is bent for this one
void Before() noexcept;
void Draw() noexcept;

// Another player, a RequestDodge::Way. False: none of ours
bool OnOther(Actor* apActor, uint8_t aWay) noexcept;
void Test(const std::string& acWhat) noexcept;
} // namespace MapHands
