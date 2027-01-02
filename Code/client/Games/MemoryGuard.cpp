#include <TiltedOnlinePCH.h>

#include <Games/MemoryGuard.h>
#include <Games/References.h>

#include <mimalloc.h>

#include <Windows.h>

#include <atomic>
#include <filesystem>

namespace
{
constexpr size_t kLargest = 1024; // bigger ones go back at once
constexpr size_t kShards = 16;    // by thread, so that threads rarely wait for each other
constexpr size_t kResting = 8192; // per shard
constexpr size_t kSeenSize = 1u << 19;
constexpr size_t kWords = 4; // how much of a resting block is compared
constexpr size_t kFindings = 48;
constexpr size_t kFrames = 24;
constexpr size_t kSamePlace = 5;       // so many frames alike: the same finding
constexpr size_t kGone = 1024;         // deleted actors, they rest for as long as it takes to delete that many others
constexpr size_t kFormIdOffset = 0x14; // in a reference
constexpr size_t kCountOffset = 0x20;  // in a reference: BSHandleRefObject
constexpr size_t kKept = 4096;
constexpr long kNeverZero = 0x200;     // the count of references is the lower ten bits

struct Resting
{
    void* pData;
    const void* pCaller;
    uint64_t Words[kWords];
    uint32_t Size;
};

struct Shard
{
    SRWLOCK Lock;
    size_t Next;
    Resting Entries[kResting];
};

struct Finding
{
    bool IsTwice;
    uint32_t Size;
    uint32_t Count;
    uint32_t Word;
    uint64_t First; // what the block started with, the class for most of the game's objects
    uint64_t Before;
    uint64_t After;
    const void* pCaller;
    const char* pWhat; // only for something that was left out in time
    uint32_t Thread;
    void* Stack[kFrames];
    // Only for a reference
    uint32_t FormId;
    uint32_t DeletedBy; // the thread, 0 when it isn't known any more
    uint64_t DeletedAgo;
    void* DeletedStack[kFrames];
};

// An actor that was deleted
struct Gone
{
    Resting Block;
    uint32_t FormId;
    uint32_t Thread;
    uint32_t References;
    uint64_t At;
    void* Stack[kFrames];
};

struct CodeRange
{
    uintptr_t Start;
    uintptr_t End;
};

bool s_isOn = false;
std::atomic<bool> s_isClosing{false};
Shard* s_pShards = nullptr;
std::atomic<void*>* s_pSeen = nullptr; // which blocks are resting. Two on one place: only the last is recognised.

SRWLOCK s_goneLock = SRWLOCK_INIT;
Gone* s_pGone = nullptr;
size_t s_nextGone = 0;
std::atomic<void*> s_kept[kKept]{}; // never given out again
std::atomic<uint32_t> s_keptCount{0};
const void* s_pCounted = nullptr;   // NiRefObject, what is left of every counted thing once it's deleted
bool s_canTellStarts = false;
size_t s_actorSize = 0;             // what a block for an actor with our extension comes to
CodeRange s_code[2]{};              // the game's and ours

SRWLOCK s_findingsLock = SRWLOCK_INIT;
Finding s_findings[kFindings]{};
size_t s_findingCount = 0;
size_t s_findingsTold = 0;

// Old places of lists that grew, see WatchLists
constexpr size_t kLists = 256;
constexpr size_t kLargestList = 32 * 1024;
constexpr size_t kTargetSize = 0xA8; // in a combat group
std::atomic<void*> s_lists[kLists]{};
std::atomic<uint32_t> s_nextList{0};
std::atomic<const void*> s_pListMoved{nullptr}; // where the game goes on after it gave the old place back
std::atomic<bool> s_areListsResting{false};
std::atomic<bool> s_isListWaiting{false};
std::atomic<uint32_t> s_listsMoved{0};
std::atomic<uint32_t> s_listsWaited{0};
std::atomic<uint32_t> s_listsRested{0};
size_t s_targetSizes[6]{}; // what blocks for 8, 16, 32 and so on come to

void FreeList(void* apData, const size_t aSize) noexcept
{
    if (aSize <= kLargestList && s_areListsResting.load(std::memory_order_relaxed))
    {
        s_listsRested.fetch_add(1, std::memory_order_relaxed);
        if (void* pOldest = s_lists[s_nextList.fetch_add(1, std::memory_order_relaxed) % kLists].exchange(apData, std::memory_order_acq_rel))
            mi_free(pOldest);
    }
    else
        mi_free(apData);

    if (std::find(std::begin(s_targetSizes), std::end(s_targetSizes), aSize) == std::end(s_targetSizes))
        return;
    s_listsMoved.fetch_add(1, std::memory_order_relaxed);
    if (!s_isListWaiting.load(std::memory_order_relaxed))
        return;
    LARGE_INTEGER frequency{}, start{}, now{};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    do
    {
        YieldProcessor();
        QueryPerformanceCounter(&now);
    } while (now.QuadPart - start.QuadPart < frequency.QuadPart / 10000);
    s_listsWaited.fetch_add(1, std::memory_order_relaxed);
}

std::atomic<void*>& SeenAt(const void* apData) noexcept
{
    const auto cValue = reinterpret_cast<uintptr_t>(apData) >> 4;
    return s_pSeen[(cValue ^ (cValue >> 19)) & (kSeenSize - 1)];
}

bool IsCode(const uintptr_t aAddress) noexcept
{
    return std::any_of(std::begin(s_code), std::end(s_code), [aAddress](const CodeRange& acCode) { return aAddress >= acCode.Start + 8 && aAddress < acCode.End; });
}

bool IsBehindCall(const void* apAddress) noexcept
{
    const auto cAddress = reinterpret_cast<uintptr_t>(apAddress);
    if (!IsCode(cAddress))
        return false;
    const auto* pNext = static_cast<const uint8_t*>(apAddress);
    if (pNext[-5] == 0xE8)
    {
        int32_t distance = 0;
        std::memcpy(&distance, pNext - 4, sizeof(distance));
        if (IsCode(cAddress + distance))
            return true;
    }
    for (const int cLength : {2, 3, 4, 6, 7})
    {
        if (pNext[-cLength] == 0xFF && (pNext[1 - cLength] & 0x38) == 0x10)
            return true;
    }
    return false;
}

// Windows doesn't know its way through the game's functions, because our launcher puts them into memory itself. So everything on
// the stack that stands behind a call is taken down. Some of it can be left over from before.
void TakeStack(void** apFrames) noexcept
{
    const auto* pNow = static_cast<void* const*>(_AddressOfReturnAddress());
    const auto* pEnd = std::min(pNow + 768, static_cast<void* const*>(reinterpret_cast<const NT_TIB*>(NtCurrentTeb())->StackBase));
    for (size_t i = 0; pNow < pEnd && i < kFrames; ++pNow)
    {
        const bool cIsOurList = pNow >= apFrames && pNow < apFrames + kFrames;
        if (!cIsOurList && IsBehindCall(*pNow))
            apFrames[i++] = *pNow;
    }
}

size_t KeptAt(const void* apData) noexcept
{
    const auto cValue = reinterpret_cast<uintptr_t>(apData) >> 4;
    return (cValue ^ (cValue >> 12)) % kKept;
}

bool IsKept(const void* apData) noexcept
{
    if (s_keptCount.load(std::memory_order_acquire) == 0)
        return false;
    for (size_t i = 0; i < 16; ++i)
    {
        const void* pThere = s_kept[(KeptAt(apData) + i) % kKept].load(std::memory_order_acquire);
        if (pThere == apData)
            return true;
        if (!pThere)
            return false;
    }
    return false;
}

bool Keep(void* apData) noexcept
{
    for (size_t i = 0; i < 16; ++i)
    {
        void* pThere = nullptr;
        if (s_kept[(KeptAt(apData) + i) % kKept].compare_exchange_strong(pThere, apData))
        {
            s_keptCount.fetch_add(1, std::memory_order_release);
            return true;
        }
        if (pThere == apData)
            return true;
    }
    return false; // full: it's treated like before
}

// Nothing here may ask the game for memory or log: this runs in the middle of anything
void Note(const Finding& acFinding) noexcept
{
    AcquireSRWLockExclusive(&s_findingsLock);
    Finding* pSame = nullptr;
    for (size_t i = 0; i < s_findingCount && !pSame; ++i)
    {
        Finding& other = s_findings[i];
        if (other.IsTwice == acFinding.IsTwice && other.Size == acFinding.Size && other.pCaller == acFinding.pCaller && other.pWhat == acFinding.pWhat && other.Word == acFinding.Word && std::equal(other.Stack, other.Stack + kSamePlace, acFinding.Stack))
            pSame = &other;
    }
    if (pSame)
        ++pSame->Count;
    else if (s_findingCount < kFindings)
        s_findings[s_findingCount++] = acFinding;
    ReleaseSRWLockExclusive(&s_findingsLock);
}

void Release(const Resting& acEntry) noexcept
{
    if (IsKept(acEntry.pData))
        return;
    uint64_t now[kWords]{};
    const size_t cCompared = std::min<size_t>(acEntry.Size, sizeof(now));
    std::memcpy(now, acEntry.pData, cCompared);
    for (uint32_t i = 0; i < kWords; ++i)
    {
        if (now[i] == acEntry.Words[i])
            continue;
        Finding finding{};
        finding.Size = acEntry.Size;
        finding.Count = 1;
        finding.Word = i;
        finding.First = acEntry.Words[0];
        finding.Before = acEntry.Words[i];
        finding.After = now[i];
        finding.pCaller = acEntry.pCaller;
        Note(finding);
        if (Keep(acEntry.pData))
            return;
        break;
    }
    void* pExpected = acEntry.pData;
    SeenAt(acEntry.pData).compare_exchange_strong(pExpected, nullptr);
    mi_free(acEntry.pData);
}

// An actor's block, of which only the count of references is still what it was
bool IsGoneActor(const void* apData, const size_t aSize) noexcept
{
    return aSize == s_actorSize && *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(apData) + kCountOffset) == s_pCounted;
}

void RestActor(const Resting& acEntry) noexcept
{
    const auto* pBytes = static_cast<const uint8_t*>(acEntry.pData);
    Gone gone{};
    gone.Block = acEntry;
    std::memcpy(&gone.FormId, pBytes + kFormIdOffset, sizeof(gone.FormId));
    std::memcpy(&gone.References, pBytes + kCountOffset + 8, sizeof(gone.References));
    gone.Thread = GetCurrentThreadId();
    gone.At = GetTickCount64();
    TakeStack(gone.Stack);

    AcquireSRWLockExclusive(&s_goneLock);
    std::swap(s_pGone[s_nextGone], gone);
    s_nextGone = (s_nextGone + 1) % kGone;
    ReleaseSRWLockExclusive(&s_goneLock);
    if (!gone.Block.pData)
        return;
    // Somebody has counted itself in and will want to count itself out one day
    uint32_t references = 0;
    std::memcpy(&references, static_cast<const uint8_t*>(gone.Block.pData) + kCountOffset + 8, sizeof(references));
    if (references == gone.References || !Keep(gone.Block.pData))
        Release(gone.Block);
}

// Who it was, and who deleted it
void Describe(Finding& aFinding, const uint8_t* apReference) noexcept
{
    std::memcpy(&aFinding.FormId, apReference + kFormIdOffset, sizeof(aFinding.FormId));
    AcquireSRWLockShared(&s_goneLock);
    const auto* pGone = std::find_if(s_pGone, s_pGone + kGone, [apReference](const Gone& acGone) { return acGone.Block.pData == apReference; });
    if (pGone != s_pGone + kGone)
    {
        aFinding.FormId = pGone->FormId;
        aFinding.DeletedBy = pGone->Thread;
        aFinding.DeletedAgo = GetTickCount64() - pGone->At;
        std::copy(std::begin(pGone->Stack), std::end(pGone->Stack), aFinding.DeletedStack);
    }
    ReleaseSRWLockShared(&s_goneLock);
}

void FindCode() noexcept
{
    // The game's headers are where Windows put ours, its code is the first section
    const auto cBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* pNt = reinterpret_cast<const IMAGE_NT_HEADERS*>(cBase + reinterpret_cast<const IMAGE_DOS_HEADER*>(cBase)->e_lfanew);
    const auto* pSection = IMAGE_FIRST_SECTION(pNt);
    s_code[0] = {cBase + pSection->VirtualAddress, cBase + pSection->VirtualAddress + pSection->Misc.VirtualSize};
    const auto* pOwn = reinterpret_cast<const void*>(&FindCode);
    MEMORY_BASIC_INFORMATION info{};
    if (VirtualQuery(pOwn, &info, sizeof(info)))
        s_code[1] = {reinterpret_cast<uintptr_t>(info.BaseAddress), reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize};
    // Only whole pages that can be read
    for (CodeRange& code : s_code)
    {
        if (!VirtualQuery(reinterpret_cast<const void*>(code.Start), &info, sizeof(info)) || info.State != MEM_COMMIT)
            code = {};
        for (uintptr_t at = code.Start; at < code.End; at = reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize)
        {
            if (!VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof(info)) || info.State != MEM_COMMIT || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD | PAGE_EXECUTE)))
            {
                code.End = at;
                break;
            }
        }
    }
}

// Blocks start at a multiple of their size. If a new version of the allocator does it differently, nothing is told from it.
bool CanTellStarts() noexcept
{
    for (const size_t cSize : {160, 224, 320, 448, 512, 640, 896, 1024})
    {
        void* blocks[8]{};
        bool isRight = true;
        for (void*& pBlock : blocks)
        {
            pBlock = mi_malloc_aligned(cSize, 16);
            isRight = isRight && pBlock && reinterpret_cast<uintptr_t>(pBlock) % mi_usable_size(pBlock) == 0;
        }
        for (void* pBlock : blocks)
            mi_free(pBlock);
        if (!isRight)
            return false;
    }
    return true;
}

std::string Name(uint64_t aAddress) noexcept
{
    static const auto s_base = reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr));
    static const auto s_size = [] {
        const auto* pDos = reinterpret_cast<const IMAGE_DOS_HEADER*>(s_base);
        return reinterpret_cast<const IMAGE_NT_HEADERS*>(s_base + pDos->e_lfanew)->OptionalHeader.SizeOfImage;
    }();
    return aAddress >= s_base && aAddress < s_base + s_size ? fmt::format("game+{:X}", aAddress - s_base) : fmt::format("{:X}", aAddress);
}
} // namespace

namespace MemoryGuard
{
void Init() noexcept
{
    char path[MAX_PATH]{};
    GetModuleFileNameA(nullptr, path, sizeof(path));
    const auto cGame = std::filesystem::path(path).parent_path();
    std::error_code ec;
    if (std::filesystem::exists(cGame / "Data" / "SKSE" / "Plugins" / "EngineFixes.dll", ec) || GetModuleHandleW(L"EngineFixes.dll") ||
        std::filesystem::exists(TiltedPhoques::GetPath() / "no_memory_guard.txt", ec))
    {
        spdlog::info("Memory guard: off");
        return;
    }
    s_pShards = static_cast<Shard*>(VirtualAlloc(nullptr, sizeof(Shard) * kShards, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    s_pSeen = static_cast<std::atomic<void*>*>(VirtualAlloc(nullptr, sizeof(std::atomic<void*>) * kSeenSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    s_pGone = static_cast<Gone*>(VirtualAlloc(nullptr, sizeof(Gone) * kGone, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    VersionDbPtr<void> counted(188227);
    s_pCounted = counted.Get();
    s_actorSize = mi_good_size(sizeof(ExActor));
    s_canTellStarts = CanTellStarts();
    FindCode();
    s_isOn = s_pShards && s_pSeen && s_pGone && s_pCounted; // all zero: unlocked and empty
    spdlog::info("Memory guard: {}{}", s_isOn ? "on" : "no memory for it", s_canTellStarts ? "" : ", can't tell where a block starts");
    spdlog::debug("Memory guard: code at {:X} to {:X} and {:X} to {:X}", s_code[0].Start, s_code[0].End, s_code[1].Start, s_code[1].End);
}

void* Allocate(size_t aSize, size_t aAlignment, bool aAligned) noexcept
{
    // The game has a special answer for nothing at all
    if (!s_isOn || aSize == 0)
        return nullptr;
    return aAligned && aAlignment > 16 ? mi_malloc_aligned(aSize, aAlignment) : mi_malloc_aligned(aSize, 16);
}

bool Free(void* apData, const void* apCaller) noexcept
{
    if (!s_isOn || !mi_is_in_heap_region(apData))
        return false;
    if (s_isClosing.load(std::memory_order_acquire))
        return true;
    std::atomic<void*>& seen = SeenAt(apData);
    const size_t cSize = mi_usable_size(apData);
    const bool cIsCounted = cSize >= 0x10 && *static_cast<void* const*>(apData) == s_pCounted;
    // Not the start of a block but the count of a reference that was deleted before
    const bool cIsInside = cIsCounted && s_canTellStarts && cSize > kCountOffset && reinterpret_cast<uintptr_t>(apData) % cSize == kCountOffset;
    if (cIsInside || seen.load(std::memory_order_acquire) == apData || IsKept(apData))
    {
        Finding finding{};
        finding.IsTwice = true;
        finding.Count = 1;
        finding.Size = static_cast<uint32_t>(cSize);
        std::memcpy(&finding.First, apData, sizeof(finding.First));
        finding.pCaller = apCaller;
        finding.Thread = GetCurrentThreadId();
        TakeStack(finding.Stack);
        // Whoever it is will count itself in and out again. It never gets back to 0 from now on.
        if (cIsCounted)
            InterlockedOr(reinterpret_cast<volatile long*>(static_cast<uint8_t*>(apData) + 8), kNeverZero);
        if (cIsInside)
        {
            uint8_t* pReference = static_cast<uint8_t*>(apData) - kCountOffset;
            Describe(finding, pReference);
            if (SeenAt(pReference).load(std::memory_order_acquire) == pReference)
                Keep(pReference);
        }
        else
            Keep(apData);
        Note(finding);
        return true;
    }
    const bool cIsActor = IsGoneActor(apData, cSize);
    if (cSize > kLargest && !cIsActor)
    {
        if (apCaller && apCaller == s_pListMoved.load(std::memory_order_acquire))
            FreeList(apData, cSize);
        else
            mi_free(apData);
        return true;
    }

    Resting entry{};
    entry.pData = apData;
    entry.pCaller = apCaller;
    entry.Size = static_cast<uint32_t>(cSize);
    std::memcpy(entry.Words, apData, std::min(cSize, sizeof(entry.Words)));
    // Two threads freeing it in the same moment: only one gets to
    void* pBefore = seen.exchange(apData);
    if (pBefore == apData)
        return true;

    if (cIsActor)
    {
        RestActor(entry);
        return true;
    }

    Shard& shard = s_pShards[(GetCurrentThreadId() >> 2) % kShards];
    AcquireSRWLockExclusive(&shard.Lock);
    std::swap(shard.Entries[shard.Next], entry);
    shard.Next = (shard.Next + 1) % kResting;
    ReleaseSRWLockExclusive(&shard.Lock);
    if (entry.pData)
        Release(entry);
    return true;
}

bool WasFreed(const void* apData) noexcept
{
    return s_isOn && apData && SeenAt(apData).load(std::memory_order_acquire) == apData;
}

void NoteUse(void* apData, const char* apWhat) noexcept
{
    if (!WasFreed(apData))
        return;
    Finding finding{};
    finding.IsTwice = true;
    finding.Count = 1;
    finding.Size = static_cast<uint32_t>(mi_usable_size(apData));
    std::memcpy(&finding.First, apData, sizeof(finding.First));
    finding.pWhat = apWhat;
    finding.Thread = GetCurrentThreadId();
    TakeStack(finding.Stack);
    Keep(apData); // whoever it is may come back with it
    Note(finding);
}

bool WatchLists(const bool aIsResting, const bool aIsWaiting) noexcept
{
    static const bool s_canWatch = []
    {
        if (!s_isOn)
            return false;
        // The game's BSTArrayHeapAllocator, where a list moves: it calls its free, and the next thing is mov [rbx], rbp, the new place
        constexpr uint8_t kNext[] = {0x48, 0x89, 0x2B};
        VersionDbPtr<uint8_t> move(68169);
        if (!move.Get())
            return false;
        const uint8_t* pNext = move.Get() + 0x152;
        if (pNext[-5] != 0xE8 || std::memcmp(pNext, kNext, sizeof(kNext)) != 0)
            return false;
        for (size_t i = 0; i < std::size(s_targetSizes); ++i)
            s_targetSizes[i] = mi_good_size(kTargetSize * (size_t{8} << i));
        s_pListMoved.store(pNext, std::memory_order_release);
        return true;
    }();
    s_areListsResting = aIsResting;
    s_isListWaiting = aIsWaiting;
    return s_canWatch;
}

ListCounts CountLists() noexcept
{
    return {s_listsMoved, s_listsWaited, s_listsRested};
}

void Close() noexcept
{
    s_isClosing.store(true, std::memory_order_release);
}

std::string TakeFindings() noexcept
{
    static Finding s_new[kFindings];
    size_t count = 0;
    AcquireSRWLockExclusive(&s_findingsLock);
    for (; s_findingsTold < s_findingCount; ++s_findingsTold)
        s_new[count++] = s_findings[s_findingsTold];
    ReleaseSRWLockExclusive(&s_findingsLock);

    std::string text;
    const auto cAddStack = [&text](void* const (&acStack)[kFrames])
    {
        for (const void* pFrame : acStack)
        {
            if (pFrame)
                text += " " + Name(reinterpret_cast<uint64_t>(pFrame));
        }
    };
    for (size_t i = 0; i < count; ++i)
    {
        const Finding& cFinding = s_new[i];
        if (cFinding.IsTwice)
        {
            if (cFinding.pWhat)
                text += fmt::format("already gone, left out ({}): {} bytes, starts with {}, thread {}, stack", cFinding.pWhat, cFinding.Size, Name(cFinding.First), cFinding.Thread);
            else if (cFinding.FormId || cFinding.DeletedBy)
                text += fmt::format("somebody still holds on to {:X}, which was deleted: {} bytes, thread {}, stack", cFinding.FormId, cFinding.Size, cFinding.Thread);
            else
                text += fmt::format("freed twice: {} bytes, starts with {}, thread {}, stack", cFinding.Size, Name(cFinding.First), cFinding.Thread);
            cAddStack(cFinding.Stack);
            if (cFinding.DeletedBy)
            {
                text += fmt::format("\n  it was deleted {} ms before by thread {}, stack", cFinding.DeletedAgo, cFinding.DeletedBy);
                cAddStack(cFinding.DeletedStack);
            }
        }
        else
        {
            text += fmt::format("written after it was freed: {} bytes, starts with {}, word {} from {} to {}, freed by {}, {} times so far", cFinding.Size, Name(cFinding.First), cFinding.Word, Name(cFinding.Before), Name(cFinding.After),
                                Name(reinterpret_cast<uint64_t>(cFinding.pCaller)), cFinding.Count);
        }
        text += "\n";
    }
    return text;
}
} // namespace MemoryGuard

// A light can lose what it shines with (its NiLight) between being put on the list of what is drawn and the drawing itself,
// when whoever carried it is taken out of the game. Skyrim then reads from nothing: a crash at 0x154BC2B (27/12, once).
// Lights from the first empty one on are left out for that one frame.
namespace
{
using TSetPointLights = void(void* apConstants, uint8_t* apPass, void* apMatrix, int32_t aCount, int32_t aShadows, float aScale, int32_t aSpace);
TSetPointLights* RealSetPointLights = nullptr;

// Memory that was given back can hold anything by now
bool IsGameObject(const void* apData) noexcept
{
    const auto cAddress = reinterpret_cast<uintptr_t>(apData);
    if (cAddress < 0x10000 || cAddress >= 0x7FFFFFFF0000 || cAddress % 8 || MemoryGuard::WasFreed(apData))
        return false;
    static const uintptr_t s_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const uintptr_t cTable = *static_cast<const uintptr_t*>(apData);
    return cTable > s_base && cTable < s_base + 0x4000000;
}

void HookSetPointLights(void* apConstants, uint8_t* apPass, void* apMatrix, int32_t aCount, int32_t aShadows, float aScale, int32_t aSpace)
{
    // Skyrim gets copies of what it reads: another thread can take the light away between a look at it here and the use of it there
    constexpr int32_t kMostLights = 16;
    struct LightCopy
    {
        uint8_t Data[0x528];
    };
    LightCopy copies[kMostLights];
    uint8_t* copiedLights[kMostLights + 1]{};
    uint8_t copiedPass[0x48];

    uint8_t** pLights = apPass && apPass[0x1F] ? *reinterpret_cast<uint8_t***>(apPass + 0x38) : nullptr;
    const bool cIsCopied = pLights && aCount <= kMostLights;
    // The first one is the sun, which isn't looked at here
    for (int32_t i = 0; pLights && i < aCount; ++i)
    {
        const uint8_t* pLight = pLights[i + 1];
        void* pShine = IsGameObject(pLight) ? *reinterpret_cast<void* const volatile*>(pLight + 0x48) : nullptr;
        if (!IsGameObject(pShine))
            pShine = nullptr;
        if (pShine)
        {
            if (cIsCopied)
            {
                uint8_t* pCopy = copies[i].Data;
                std::memcpy(pCopy + 0x14, pLight + 0x14, sizeof(float));
                std::memcpy(pCopy + 0x48, &pShine, sizeof(pShine));
                if (i < aShadows) // only lights with a shadow are that long
                    std::memcpy(pCopy + 0x520, pLight + 0x520, sizeof(uint32_t));
                copiedLights[i + 1] = pCopy;
            }
            continue;
        }
        static std::atomic<uint32_t> s_count{0};
        if (++s_count <= 5)
            spdlog::warn("A light without anything to shine with is left out ({} of {})", i + 1, aCount);
        aCount = i;
        break;
    }
    aShadows = std::min(aShadows, aCount);
    if (cIsCopied)
    {
        uint8_t** pCopies = copiedLights;
        std::memcpy(copiedPass, apPass, sizeof(copiedPass));
        std::memcpy(copiedPass + 0x38, &pCopies, sizeof(pCopies));
        apPass = copiedPass;
    }
    RealSetPointLights(apConstants, apPass, apMatrix, aCount, aShadows, aScale, aSpace);
}

TiltedPhoques::Initializer s_pointLightHook([]() {
    static VersionDbPtr<TSetPointLights> s_setPointLights(107313);
    RealSetPointLights = s_setPointLights.Get();
    TP_HOOK(&RealSetPointLights, HookSetPointLights);
});
} // namespace

// Skyrim's way out, once the player has quit. It deletes the forms first and the faces that still use their textures later, which
// only goes well as long as that memory can be read (a crash at 0x1523738, 28/12 06:39 and 10:37).
namespace
{
using TCloseGame = void(void* apMain);
TCloseGame* RealCloseGame = nullptr;

void HookCloseGame(void* apMain)
{
    spdlog::info("The game is closing");
    MemoryGuard::Close();
    RealCloseGame(apMain);
}

TiltedPhoques::Initializer s_closeGameHook([]() {
    static VersionDbPtr<TCloseGame> s_closeGame(36551);
    RealCloseGame = s_closeGame.Get();
    TP_HOOK(&RealCloseGame, HookCloseGame);
});
} // namespace
