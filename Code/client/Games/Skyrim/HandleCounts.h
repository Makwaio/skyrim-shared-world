#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// Everything placed in the world has one number at 0x28: how many still need it in the lower ten bits, and above them its place in the
// list of handles. Every thread counts with "lock", so nothing gets lost. But where a handle is taken back (a soldier is deleted) or
// given, the game clears or sets the upper bits without it: read, change, write. Whoever counts in just between is lost, and the soldier
// is thrown away while somebody still has them. From then on every look at them counts to 1 and back to 0, and each time the game throws
// them away once more. With a hundred fighters and one deleted every two seconds that's a crash after 5 to 20 minutes (27/12).
//
// These find such a place in the game's code and give the same work with "lock". The length stays, nothing jumps into the middle.
// No game needed, so it can be tried outside (mapwork\sync24\handletest).
namespace HandleCounts
{
struct Change
{
    size_t At;
    size_t Size; // 0: not found
    uint8_t Bytes[29];
};

// mov rax,[X+8] / and dword [rax+8],3FFh / mov rcx,[X+8] / test rcx,rcx
inline Change FindTaken(const uint8_t* apCode, const size_t aSize) noexcept
{
    constexpr uint8_t cAnd[] = {0x81, 0x60, 0x08, 0xFF, 0x03, 0x00, 0x00};
    for (size_t i = 0; i + 18 <= aSize; ++i)
    {
        const uint8_t* pAt = apCode + i;
        const uint8_t cX = pAt[2] & 7;
        if (pAt[0] != 0x48 || pAt[1] != 0x8B || (pAt[2] & 0xF8) != 0x40 || cX == 4 || pAt[3] != 0x08 || std::memcmp(pAt + 4, cAnd, sizeof(cAnd)) != 0)
            continue;
        const uint8_t cLoad = static_cast<uint8_t>(0x48 | cX);
        const uint8_t cRest[] = {0x48, 0x8B, cLoad, 0x08, 0x48, 0x85, 0xC9};
        if (std::memcmp(pAt + 11, cRest, sizeof(cRest)) != 0)
            continue;
        // mov rcx,[X+8] / lock and dword [rcx+8],3FFh / nop
        return {i, 15, {0x48, 0x8B, cLoad, 0x08, 0xF0, 0x81, 0x61, 0x08, 0xFF, 0x03, 0x00, 0x00, 0x0F, 0x1F, 0x00}};
    }
    return {};
}

// mov eax,[free] / and dword [rdi+28h],3FFh / shl eax,0Bh / bts eax,0Ah / or [rdi+28h],eax / mov ecx,[free]
inline Change FindGiven(const uint8_t* apCode, const size_t aSize) noexcept
{
    constexpr uint8_t cMiddle[] = {0x81, 0x67, 0x28, 0xFF, 0x03, 0x00, 0x00, 0xC1, 0xE0, 0x0B, 0x0F, 0xBA, 0xE8, 0x0A, 0x09, 0x47, 0x28, 0x8B, 0x0D};
    for (size_t i = 0; i + 29 <= aSize; ++i)
    {
        const uint8_t* pAt = apCode + i;
        if (pAt[0] != 0x8B || pAt[1] != 0x05 || std::memcmp(pAt + 6, cMiddle, sizeof(cMiddle)) != 0)
            continue;
        int32_t first, second;
        std::memcpy(&first, pAt + 2, 4);
        std::memcpy(&second, pAt + 25, 4);
        if (first != second + 23) // both have to read the same number
            continue;
        // mov eax,[free] / mov ecx,eax / lock and dword [rdi+28h],3FFh / shl eax,0Bh / bts eax,0Ah / lock or [rdi+28h],eax / nop
        return {i, 29, {0x8B, 0x05, pAt[2], pAt[3], pAt[4], pAt[5], 0x8B, 0xC8, 0xF0, 0x81, 0x67, 0x28, 0xFF, 0x03, 0x00, 0x00, 0xC1, 0xE0, 0x0B, 0x0F, 0xBA, 0xE8, 0x0A, 0xF0, 0x09, 0x47, 0x28, 0x66, 0x90}};
    }
    return {};
}

// All the functions of the game with such a place in them, one each, never further in than kLongest
constexpr uint32_t kTaken[] = {13692, 13874, 15973, 19468, 22202, 23811, 24968, 25050, 25183, 35940, 36459, 36470, 36480, 39610, 43824, 43949, 44236, 51756, 53081};
constexpr uint32_t kGiven[] = {12325, 12326, 34361, 36435, 43884};
constexpr size_t kLongest = 0x520;
} // namespace HandleCounts
