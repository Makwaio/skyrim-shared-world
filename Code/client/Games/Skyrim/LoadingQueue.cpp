#include <TiltedOnlinePCH.h>

// Skyrim keeps its loading jobs in a list without a lock (IOManager). Whoever takes a job out lets go of it and uses the very same field to
// chain up the entries that are done with. A loading thread that looks at such an entry in that moment takes the next entry for a job, counts
// it up and down and "deletes" it, or it counts up a job that's already gone (0xFC51B9, 30/12, while a battle's soldiers were loading).
// So looking at a job and letting go of one now wait for each other. An entry that's marked as taken out has no job any more, and it's marked
// long before anybody lets go of the job.
namespace
{
struct Job
{
    void* pTable;
    volatile long Users;
};

struct Entry
{
    int64_t Key;
    Job* pJob; // later the next entry that's done with
    volatile uintptr_t Next; // the lowest bit: taken out
};
static_assert(offsetof(Entry, Next) == 0x10);

std::atomic_flag s_isLooking = ATOMIC_FLAG_INIT;

void Enter() noexcept
{
    for (uint32_t i = 1; s_isLooking.test_and_set(std::memory_order_acquire); ++i)
    {
        if (i % 256 == 0)
            SwitchToThread();
        else
            _mm_pause();
    }
}

void Leave() noexcept
{
    s_isLooking.clear(std::memory_order_release);
}

// The job of an entry with one more user, nothing when it's taken out
Job* Look(const Entry* apEntry) noexcept
{
    Enter();
    Job* const pJob = apEntry->Next & 1 ? nullptr : *const_cast<Job* const volatile*>(&apEntry->pJob);
    if (pJob)
        InterlockedIncrement(&pJob->Users);
    Leave();
    return pJob;
}

// Whoever looked before the entry was taken out has counted themselves in after this
void LetThemFinish() noexcept
{
    Enter();
    Leave();
}

struct Place
{
    uint32_t Id;
    uint32_t At;
    uint8_t Code[18];
    uint8_t Size;
    enum class Kind : uint8_t
    {
        kLetGoA, // the entry in rdi
        kLetGoB, // in rsi
        kLookA,  // entry in rax, job to rdx
        kLookB,  // entry in rax, job to rdi
        kFind,   // entry in rcx, job to rax, and without one nothing was found
    } Is;
};
using Kind = Place::Kind;

constexpr Place kPlaces[] = {
    {75676, 0x178, {0x48, 0x8B, 0x7B, 0x28, 0x48, 0x83, 0xE7, 0xFE}, 8, Kind::kLetGoA},
    {75677, 0x1A5, {0x48, 0x8B, 0x73, 0x28, 0x48, 0x83, 0xE6, 0xFE}, 8, Kind::kLetGoB},
    {75689, 0x0C5, {0x48, 0x8B, 0x7B, 0x28, 0x48, 0x83, 0xE7, 0xFE}, 8, Kind::kLetGoA},
    {75692, 0x0C5, {0x48, 0x8B, 0x7B, 0x28, 0x48, 0x83, 0xE7, 0xFE}, 8, Kind::kLetGoA},
    {75696, 0x1F8, {0x48, 0x8B, 0x7B, 0x28, 0x48, 0x83, 0xE7, 0xFE}, 8, Kind::kLetGoA},
    {75696, 0x326, {0x48, 0x8B, 0x7B, 0x28, 0x48, 0x83, 0xE7, 0xFE}, 8, Kind::kLetGoA},
    {75677, 0x0E3, {0x48, 0x8B, 0x78, 0x08, 0x48, 0x85, 0xFF, 0x74, 0x04, 0xF0, 0xFF, 0x47, 0x08}, 13, Kind::kLookB},
    {75678, 0x067, {0x48, 0x8B, 0x41, 0x08, 0x4C, 0x3B, 0xC0, 0x74, 0x2E, 0x48, 0x85, 0xC0, 0x74, 0x04, 0xF0, 0xFF, 0x40, 0x08}, 18, Kind::kFind},
    {75682, 0x148, {0x48, 0x8B, 0x50, 0x08, 0x48, 0x3B, 0xCA, 0x74, 0x2A, 0x48, 0x85, 0xD2, 0x74, 0x04, 0xF0, 0xFF, 0x42, 0x08}, 18, Kind::kLookA},
    {75682, 0x27D, {0x48, 0x8B, 0x50, 0x08, 0x48, 0x3B, 0xCA, 0x74, 0x2A, 0x48, 0x85, 0xD2, 0x74, 0x04, 0xF0, 0xFF, 0x42, 0x08}, 18, Kind::kLookA},
    {75682, 0x345, {0x48, 0x8B, 0x50, 0x08, 0x48, 0x3B, 0xCA, 0x74, 0x2A, 0x48, 0x85, 0xD2, 0x74, 0x04, 0xF0, 0xFF, 0x42, 0x08}, 18, Kind::kLookA},
};
constexpr uint32_t kNotFound = 0xB6; // of 75678

struct Detour : TiltedPhoques::CodeGenerator
{
    static constexpr size_t kSize = 144;

    Detour(uint8_t* apFrom, const Place& acPlace)
        : TiltedPhoques::CodeGenerator(kSize)
    {
        const bool cIsLook = acPlace.Is >= Kind::kLookA;
        // Everything a function may change, the game goes on with some of it
        push(rax);
        push(rcx);
        push(rdx);
        push(r8);
        push(r9);
        push(r10);
        push(r11);
        sub(rsp, 0x28);
        if (cIsLook && acPlace.Is != Kind::kFind)
            mov(rcx, rax);
        mov(rax, reinterpret_cast<uint64_t>(cIsLook ? reinterpret_cast<void*>(&Look) : reinterpret_cast<void*>(&LetThemFinish)));
        call(rax);
        if (acPlace.Is == Kind::kLookA)
            mov(ptr[rsp + 0x28 + 0x20], rax); // rdx
        else if (acPlace.Is == Kind::kLookB)
            mov(rdi, rax);
        else if (acPlace.Is == Kind::kFind)
            mov(ptr[rsp + 0x28 + 0x30], rax); // rax
        add(rsp, 0x28);
        pop(r11);
        pop(r10);
        pop(r9);
        pop(r8);
        pop(rdx);
        pop(rcx);
        pop(rax);
        if (acPlace.Is == Kind::kLetGoA)
        {
            mov(rdi, ptr[rbx + 0x28]);
            and_(rdi, -2);
        }
        else if (acPlace.Is == Kind::kLetGoB)
        {
            mov(rsi, ptr[rbx + 0x28]);
            and_(rsi, -2);
        }
        else if (acPlace.Is == Kind::kFind)
        {
            test(rax, rax);
            jnz("found");
            xor_(edi, edi);
            jmp_S(apFrom + kNotFound);
            L("found");
        }
        jmp_S(apFrom + acPlace.At + acPlace.Size);
    }
};

TiltedPhoques::Initializer s_loadingQueue(
    []()
    {
        // All of it or nothing: a lock that only one side takes is none
        for (const Place& place : kPlaces)
        {
            const VersionDbPtr<uint8_t> cFrom(place.Id);
            if (!cFrom.Get() || std::memcmp(cFrom.Get() + place.At, place.Code, place.Size) != 0)
            {
                spdlog::error("Loading queue: {} doesn't look as expected, left alone", place.Id);
                return;
            }
        }
        for (const Place& place : kPlaces)
        {
            const VersionDbPtr<uint8_t> cFrom(place.Id);
            Detour detour(cFrom.Get(), place);
            TiltedPhoques::Jump(cFrom.Get() + place.At, detour.getCode());
            for (uint32_t i = 5; i < place.Size; ++i)
                TiltedPhoques::Put<uint8_t>(cFrom.Get() + place.At + i, 0xCC); // nobody comes by here any more
        }
        spdlog::info("Loading queue: {} places wait for each other", std::size(kPlaces));
    });
} // namespace
