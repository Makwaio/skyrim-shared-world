#include <TiltedOnlinePCH.h>

#include <algorithm>
#include <cstddef>

// Planning a way around people who stand there. The game takes in everybody on the ground a way leads over (id 93002 asks the one who keeps them,
// id 42482, for every piece of ground), three circles or so for each, and then tries every circle with every other one. In a battle of 240 that is
// 600 of them: one way took nine seconds (Riften, 30/12), six are planned at the same time, and both armies stood still. Only the closest ones to
// where he sets out count now. Whoever stands further on may be gone by then, and if not he plans anew when he gets there, as he always does

namespace
{
constexpr float kLooksAround = 500.f;
constexpr uint32_t kMostCircles = 24;
constexpr size_t kSetsOutAt = 0x1C0; // of the plan: where the way begins

struct Circle
{
    float X, Y, Z, Radius;
};
static_assert(sizeof(Circle) == 0x10);

// The game's list for things it needs for a moment only
struct CircleList
{
    void* pHeap;
    Circle* pData;
    uint64_t Capacity;
    uint32_t Count;
};
static_assert(offsetof(CircleList, pData) == 0x8 && offsetof(CircleList, Count) == 0x18);

using TTakeIn = void(void* apPlan);
using TPeopleOn = void(void* apKeeper, void* apGround, CircleList* apCircles);
TTakeIn* RealTakeIn = nullptr;
TPeopleOn* RealPeopleOn = nullptr;

thread_local const float* s_pSetsOut = nullptr;
thread_local uint32_t s_left = 0;

void HookTakeIn(void* apPlan)
{
    s_pSetsOut = reinterpret_cast<const float*>(static_cast<const uint8_t*>(apPlan) + kSetsOutAt);
    s_left = kMostCircles;
    RealTakeIn(apPlan);
    s_pSetsOut = nullptr;
}

void HookPeopleOn(void* apKeeper, void* apGround, CircleList* apCircles)
{
    RealPeopleOn(apKeeper, apGround, apCircles);
    if (!s_pSetsOut || !apCircles || !apCircles->pData || !apCircles->Count)
        return;
    const float cX = s_pSetsOut[0], cY = s_pSetsOut[1];
    const auto cAway = [&](const Circle& acOne) { return (acOne.X - cX) * (acOne.X - cX) + (acOne.Y - cY) * (acOne.Y - cY); };
    Circle* const pBegin = apCircles->pData;
    Circle* pEnd = std::partition(pBegin, pBegin + apCircles->Count, [&](const Circle& acOne) { return cAway(acOne) < kLooksAround * kLooksAround; });
    if (static_cast<size_t>(pEnd - pBegin) > s_left)
    {
        std::nth_element(pBegin, pBegin + s_left, pEnd, [&](const Circle& acOne, const Circle& acOther) { return cAway(acOne) < cAway(acOther); });
        pEnd = pBegin + s_left;
    }
    apCircles->Count = static_cast<uint32_t>(pEnd - pBegin);
    s_left -= apCircles->Count;
}

// Four loops of the search count to 50 and sleep for a millisecond then. The jump around that sleep is taken always now. Only where the code is the known one
struct Nap
{
    uint32_t Id, At;
    uint8_t Over;
};
constexpr Nap kNaps[] = {{91606, 0x3CE, 0xB}, {93020, 0xCB, 0xB}, {93058, 0x9C, 0xB}, {92993, 0x3BB, 0xE}};

void StayAwake() noexcept
{
    constexpr uint8_t kJumpIfNot = 0x75, kJump = 0xEB;
    for (const Nap& cNap : kNaps)
    {
        const VersionDbPtr<uint8_t> cCode(cNap.Id);
        uint8_t* const pAt = cCode.Get() ? cCode.Get() + cNap.At : nullptr;
        if (pAt && pAt[-3] == 0x83 && pAt[-1] == 50 && pAt[0] == kJumpIfNot && pAt[1] == cNap.Over)
            TiltedPhoques::Put<uint8_t>(pAt, kJump);
    }
}

TiltedPhoques::Initializer s_waysAroundPeople(
    []()
    {
        StayAwake();
        POINTER_SKYRIMSE(TTakeIn, s_takeIn, 93002);
        POINTER_SKYRIMSE(TPeopleOn, s_peopleOn, 42482);
        RealTakeIn = s_takeIn.Get();
        RealPeopleOn = s_peopleOn.Get();
        TP_HOOK(&RealTakeIn, HookTakeIn);
        TP_HOOK(&RealPeopleOn, HookPeopleOn);
    });
} // namespace
