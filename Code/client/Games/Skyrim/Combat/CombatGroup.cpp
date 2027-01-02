#include <TiltedOnlinePCH.h>
#include <Combat/CombatGroup.h>
#include <Combat/CombatLists.h>
#include <Games/MemoryGuard.h>
#include <Games/References.h>

#include <algorithm>
#include <atomic>
#include <fstream>

// Three of the game's questions about a fight ("is this one an enemy of mine?") go through the list of whom a combat group is after
// without taking the group's lock. When the ninth foe (or the 17th, the 33rd) is added on another thread, the list moves to a bigger
// place, and the old one is given back a moment before the group knows of the new one. Whoever reads in that moment gets any number for
// a handle: crashes at 0x1408525E4, 0x1408528A4 and mostly 0x140726EB0 in the big battles, 31/12 to 2/1.
// Here the handles are copied under the lock first, and the questions are asked afterwards, without it.
//
// To try it out without building again: combat-lists.txt next to the program, with any of these words in it, read every second
//   unlocked  the game's own way, like before
//   norest    big lists are given back at once, like before (MemoryGuard)
//   wait      every time a list like these moved, the moment in between lasts 100 microseconds longer
namespace
{
static_assert(offsetof(CombatGroup, targets) == 0x8 && offsetof(CombatGroup, members) == 0x20 && offsetof(CombatGroup, lock) == 0x160);

constexpr uint32_t kMost = 256;
constexpr uint32_t kNoHandle = 0xFC000000; // a handle has 20 bits of place and 6 of age
constexpr size_t kGetCombatGroup = 0x6A0 / sizeof(void*);

using TAskGroup = bool(void* apManager, Actor* apSelf, Actor* apOther);
using TAskActor = bool(Actor* apSelf, Actor* apOther);
using TAskHostile = bool(Actor* apSelf, Actor* apOther, uint8_t aHow);
using TGetCombatGroup = CombatGroup*(Actor* apThis);
using TLookUp = bool(const uint32_t& acHandle, TESObjectREFR*& apResult);

TAskGroup* RealIsNoFoeOfGroup = nullptr; // 46879
TAskGroup* RealIsNoFoeOfAny = nullptr;   // 46880
TAskGroup* RealIsFoeOfGroup = nullptr;   // 46881
TAskActor* s_pIsFriendly = nullptr;      // 37536
TAskActor* s_pIsHostile = nullptr;       // 37537
TAskHostile* s_pIsHostileHow = nullptr;  // 37533
TLookUp* s_pLookUp = nullptr;            // 17201

std::atomic<bool> s_isUnlocked{false};
std::atomic<uint32_t> s_mostTargets{0};
std::atomic<uint32_t> s_mostMembers{0};
std::atomic<uint32_t> s_broken{0}; // handles that can't be any, seen under the lock: there should never be one
std::atomic<uint32_t> s_cut{0};    // lists that were longer than what fits

// The handles as they were at one moment
struct Handles
{
    uint32_t Count{0};
    uint32_t Data[kMost];

    template <class TList, class TGet> void Take(const TList& acList, std::atomic<uint32_t>& aMost, TGet aGet) noexcept
    {
        const uint32_t cLength = acList.data ? acList.length : 0;
        uint32_t most = aMost.load(std::memory_order_relaxed);
        while (cLength > most && !aMost.compare_exchange_weak(most, cLength, std::memory_order_relaxed))
            ;
        if (cLength > kMost)
            s_cut.fetch_add(1, std::memory_order_relaxed);
        for (uint32_t i = 0; i < std::min(cLength, kMost); ++i)
        {
            const uint32_t cHandle = aGet(acList.data[i]);
            if (cHandle & kNoHandle)
                s_broken.fetch_add(1, std::memory_order_relaxed);
            else if (cHandle)
                Data[Count++] = cHandle;
        }
    }
};

void TakeTargets(Handles& aHandles, const CombatGroup* apGroup) noexcept
{
    aHandles.Take(apGroup->targets, s_mostTargets, [](const CombatTarget& acTarget) { return acTarget.targetHandle; });
}

void TakeMembers(Handles& aHandles, const CombatGroup* apGroup) noexcept
{
    static_assert(offsetof(CombatMember, hMember) == 0 && sizeof(CombatMember::hMember) == sizeof(uint32_t));
    aHandles.Take(apGroup->members, s_mostMembers, [](const CombatMember& acMember) { return *reinterpret_cast<const uint32_t*>(&acMember.hMember); });
}

// The player has their own version of this, so it goes through the table of the class like the game does it
CombatGroup* GroupOf(Actor* apActor) noexcept
{
    return (*reinterpret_cast<TGetCombatGroup* const* const*>(apActor))[kGetCombatGroup](apActor);
}

// True as soon as one of them gets a yes. Whoever it is stays counted for as long as it's asked about, as in the game
template <class TAsk> bool IsAny(const Handles& acHandles, TAsk aAsk) noexcept
{
    for (uint32_t i = 0; i < acHandles.Count; ++i)
    {
        TESObjectREFR* pThere = nullptr;
        s_pLookUp(acHandles.Data[i], pThere);
        if (!pThere)
            continue;
        const bool cIsYes = aAsk(static_cast<Actor*>(pThere));
        pThere->handleRefObject.DecRefHandle();
        if (cIsYes)
            return true;
    }
    return false;
}

void SayFirst(std::atomic<bool>& aIsSaid, const int aId) noexcept
{
    if (!aIsSaid.load(std::memory_order_relaxed) && !aIsSaid.exchange(true))
        spdlog::info("Combat lists: {} asked for the first time, {}", aId, s_isUnlocked ? "the game's own way" : "read under the lock");
}

bool HookIsFoeOfGroup(void* apManager, Actor* apSelf, Actor* apOther)
{
    static std::atomic<bool> s_isSaid{false};
    SayFirst(s_isSaid, 46881);
    if (s_isUnlocked.load(std::memory_order_relaxed))
        return RealIsFoeOfGroup(apManager, apSelf, apOther);

    CombatGroup* pGroup = GroupOf(apOther);
    if (!pGroup || !apSelf)
        return false;
    Handles targets;
    pGroup->lock.LockForRead();
    TakeTargets(targets, pGroup);
    pGroup->lock.UnlockRead();
    return IsAny(targets, [apSelf](Actor* apTarget) { return s_pIsHostile(apSelf, apTarget); });
}

bool HookIsNoFoeOfGroup(void* apManager, Actor* apSelf, Actor* apOther)
{
    static std::atomic<bool> s_isSaid{false};
    SayFirst(s_isSaid, 46879);
    if (s_isUnlocked.load(std::memory_order_relaxed))
        return RealIsNoFoeOfGroup(apManager, apSelf, apOther);

    if (!s_pIsFriendly(apSelf, apOther))
        return false;
    CombatGroup* pGroup = apSelf && apOther ? GroupOf(apOther) : nullptr;
    if (!pGroup)
        return true;
    Handles targets;
    Handles members;
    pGroup->lock.LockForRead();
    TakeTargets(targets, pGroup);
    TakeMembers(members, pGroup);
    pGroup->lock.UnlockRead();
    return !IsAny(targets, [apSelf](Actor* apTarget) { return s_pIsFriendly(apSelf, apTarget); }) &&
           !IsAny(members, [apSelf](Actor* apMember) { return s_pIsHostileHow(apSelf, apMember, 0xFF); });
}

bool HookIsNoFoeOfAny(void* apManager, Actor* apSelf, Actor* apOther)
{
    static std::atomic<bool> s_isSaid{false};
    SayFirst(s_isSaid, 46880);
    if (s_isUnlocked.load(std::memory_order_relaxed))
        return RealIsNoFoeOfAny(apManager, apSelf, apOther);

    CombatGroup* pGroup = GroupOf(apOther);
    if (!pGroup)
        return false;
    Handles targets;
    pGroup->lock.LockForRead();
    TakeTargets(targets, pGroup);
    pGroup->lock.UnlockRead();
    return IsAny(targets, [apManager, apSelf](Actor* apTarget) { return HookIsNoFoeOfGroup(apManager, apSelf, apTarget); });
}

TiltedPhoques::Initializer s_combatListHooks(
    []()
    {
        POINTER_SKYRIMSE(TAskActor, s_isFriendly, 37536);
        POINTER_SKYRIMSE(TAskActor, s_isHostile, 37537);
        POINTER_SKYRIMSE(TAskHostile, s_isHostileHow, 37533);
        POINTER_SKYRIMSE(TLookUp, s_lookUp, 17201);
        s_pIsFriendly = s_isFriendly.Get();
        s_pIsHostile = s_isHostile.Get();
        s_pIsHostileHow = s_isHostileHow.Get();
        s_pLookUp = s_lookUp.Get();

        POINTER_SKYRIMSE(TAskGroup, s_isNoFoeOfGroup, 46879);
        POINTER_SKYRIMSE(TAskGroup, s_isNoFoeOfAny, 46880);
        POINTER_SKYRIMSE(TAskGroup, s_isFoeOfGroup, 46881);
        RealIsNoFoeOfGroup = s_isNoFoeOfGroup.Get();
        RealIsNoFoeOfAny = s_isNoFoeOfAny.Get();
        RealIsFoeOfGroup = s_isFoeOfGroup.Get();
        TP_HOOK(&RealIsNoFoeOfGroup, HookIsNoFoeOfGroup);
        TP_HOOK(&RealIsNoFoeOfAny, HookIsNoFoeOfAny);
        TP_HOOK(&RealIsFoeOfGroup, HookIsFoeOfGroup);
    });
} // namespace

void CombatLists::Update() noexcept
{
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 1s;

    bool isUnlocked = false, isResting = true, isWaiting = false;
    {
        std::ifstream file(std::filesystem::path(TiltedPhoques::GetPath()) / "combat-lists.txt");
        for (std::string word; file >> word;)
        {
            isUnlocked = isUnlocked || word == "unlocked";
            isResting = isResting && word != "norest";
            isWaiting = isWaiting || word == "wait";
        }
    }
    s_isUnlocked = isUnlocked;
    const bool cIsWatching = MemoryGuard::WatchLists(isResting, isWaiting);
    static int s_was = -1;
    if (const int cIs = isUnlocked | isResting << 1 | isWaiting << 2 | cIsWatching << 3; cIs != s_was)
    {
        s_was = cIs;
        spdlog::info(
            "Combat lists: {}, old lists {}, {}", isUnlocked ? "the game's own way" : "read under the lock",
            !cIsWatching ? "aren't watched (no memory guard, or another version of the game)" : isResting ? "rest" : "are given back at once",
            isWaiting && cIsWatching ? "waiting after each move" : "no waiting");
    }

    static uint32_t s_saidTargets = 0, s_saidMembers = 0, s_saidBroken = 0, s_saidCut = 0;
    const uint32_t cTargets = s_mostTargets, cMembers = s_mostMembers, cBroken = s_broken, cCut = s_cut;
    if (cTargets != s_saidTargets || cMembers != s_saidMembers)
        spdlog::info("Combat lists: most targets in a group so far {}, most members {}", cTargets, cMembers);
    if (cBroken != s_saidBroken)
        spdlog::warn("Combat lists: {} broken handles so far, even under the lock", cBroken);
    if (cCut != s_saidCut)
        spdlog::warn("Combat lists: {} times a list was longer than {}, the rest was left out", cCut, kMost);
    s_saidTargets = cTargets, s_saidMembers = cMembers, s_saidBroken = cBroken, s_saidCut = cCut;

    static uint32_t s_saidMoved = 0, s_saidWaited = 0;
    static std::chrono::steady_clock::time_point s_nextCount{};
    if (const MemoryGuard::ListCounts cCounts = MemoryGuard::CountLists(); cNow >= s_nextCount && (cCounts.Moved != s_saidMoved || cCounts.Waited != s_saidWaited))
    {
        s_nextCount = cNow + 10s;
        s_saidMoved = cCounts.Moved, s_saidWaited = cCounts.Waited;
        spdlog::info("Combat lists: {} lists the size of 8 targets or more moved so far, waited after {} of them, {} big blocks rested", cCounts.Moved, cCounts.Waited, cCounts.Rested);
    }
}
