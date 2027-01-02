#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// The game's own small-block pools hand a freed block straight to the next one asking, and keep their list of free blocks in
// the blocks themselves. Something that is freed twice, or written to after it was freed, then breaks a stranger's data or the
// list, and the game crashes somewhere else, minutes later (0xCEA87C, 26/12). Here freed small blocks rest for a while before
// they are given out again: a second free is ignored, a late write hurts nobody, and both are written down. What was caught
// once is never given out again, because whoever did it usually isn't done with it.
//
// Actors and other references are the special case. Their count of references stands 0x20 into the block. Whoever holds on to a
// deleted one counts itself in, and out again, the count is 0 once more, and the game "deletes" the address of that count.
// Giving that back put a free block across a used one: a crash in a message's list of values, half a minute after a soldier
// was deleted (a battle in Windhelm, 18:56, 27/12).
namespace MemoryGuard
{
// Once, before the game asks for memory. Off next to Engine Fixes (it brings an allocator of its own) and when there is a file
// no_memory_guard.txt in the mod's folder.
void Init() noexcept;

// nullptr: not for us, the game's own way
[[nodiscard]] void* Allocate(size_t aSize, size_t aAlignment, bool aAligned) noexcept;
// False when it isn't from here
[[nodiscard]] bool Free(void* apData, const void* apCaller) noexcept;

// Somebody still points to this, but it was already given back. Never true for something in use.
[[nodiscard]] bool WasFreed(const void* apData) noexcept;
// Writes down who wanted to use such a thing. For the report, apWhat has to stay (a text in the code).
void NoteUse(void* apData, const char* apWhat) noexcept;

// The game is on its way out: from now on nothing is given back any more
void Close() noexcept;

// Every list of the game that gets too long moves to a bigger place. The old one is given back a moment before its owner knows of the
// new one, and some of the game reads lists without asking anybody (CombatGroup.cpp). So old lists that are too big to rest like
// the small blocks do rest here, 256 of them. For the main thread. aIsWaiting is for trying it out: that moment lasts 100 microseconds
// longer then, for lists the size of a combat group's. False when nothing can be watched.
bool WatchLists(bool aIsResting, bool aIsWaiting) noexcept;
struct ListCounts
{
    uint32_t Moved;  // lists the size of a combat group's with 8 targets or more
    uint32_t Waited;
    uint32_t Rested; // any big list
};
[[nodiscard]] ListCounts CountLists() noexcept;

// What was caught since the last time, one line each. For the main thread.
[[nodiscard]] std::string TakeFindings() noexcept;
} // namespace MemoryGuard
