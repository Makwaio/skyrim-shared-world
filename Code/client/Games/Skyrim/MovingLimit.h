#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// Once a frame the game goes through the characters that are loaded, dead ones and horses too, and gives them to the threads that move
// them, but only the first 128. Everybody after that hangs where they were put: they're drawn, they have a target, they can be hit, and
// they never take a step. The list the threads work from grows by itself, so the number is all there is to it.
namespace MovingLimit
{
constexpr uint32_t kGame = 128;
constexpr uint32_t kMost = 512;
constexpr uint32_t kFunction = 41306;
constexpr size_t kSearched = 0x100;

// mov esi,80h / cmp eax,esi / cmovb esi,eax. Where the number is, or 0. No game needed, so the tests can try it
inline size_t FindNumber(const uint8_t* apCode, const size_t aSize) noexcept
{
    constexpr uint8_t cWanted[] = {0xBE, 0x80, 0x00, 0x00, 0x00, 0x3B, 0xC6, 0x0F, 0x42, 0xF0};
    for (size_t i = 0; i + sizeof(cWanted) <= aSize; ++i)
    {
        if (std::memcmp(apCode + i, cWanted, sizeof(cWanted)) == 0)
            return i + 1;
    }
    return 0;
}

constexpr uint32_t Clamp(const uint32_t aCount) noexcept
{
    return aCount < kGame ? kGame : aCount > kMost ? kMost : aCount;
}

// Only from the main thread, which is the one that reads it
void Set(uint32_t aCount) noexcept;
} // namespace MovingLimit
