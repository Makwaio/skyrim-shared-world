
// Deliberately in no namespace...

#include <cstdint>
#include <cstring>

#include <Windows.h>

// highrip isn't free: the linker puts it before game_seg, so it lies on the game's own first functions (0x140001000).
// These pages are ours alone and near enough for a short jump, both ways.
alignas(4096) static uint8_t s_room[0x10000];
static uint8_t* globalPointer = nullptr;

void* RipAllocateN(size_t blockLength)
{
    // Typical alignment size for function calls on x64 systems
    const size_t alignment = 16;

    if (!globalPointer)
    {
        DWORD before = 0;
        VirtualProtect(s_room, sizeof(s_room), PAGE_EXECUTE_READWRITE, &before);
        globalPointer = &s_room[0];
    }

    if (globalPointer + blockLength + 2 * alignment > &s_room[0] + sizeof(s_room))
        return nullptr;

    // Calculate the next aligned address for the start of the block
    uintptr_t currentPtr = reinterpret_cast<uintptr_t>(globalPointer);
    uintptr_t alignedPtr = (currentPtr + (alignment - 1)) & ~(alignment - 1);

    // Pad the unused space with 0xCC
    size_t paddingSize = alignedPtr - currentPtr;
    memset(reinterpret_cast<void*>(currentPtr), 0xCC, paddingSize);

    // Align the block length as well
    size_t alignedBlockLength = (blockLength + (alignment - 1)) & ~(alignment - 1);

    // Advance the global pointer by the aligned block length plus the padding
    globalPointer += alignedBlockLength + paddingSize;

    // Pad the end of the block if there is any space remaining due to alignment
    if (alignedBlockLength > blockLength)
    {
        size_t endPaddingSize = alignedBlockLength - blockLength;
        memset(reinterpret_cast<void*>(alignedPtr + blockLength), 0xCC, endPaddingSize);
    }

    // Return the aligned pointer
    return reinterpret_cast<void*>(alignedPtr);
}

// TBD
void RipFree(void* apBlock)
{
}
