#include "AIProcess.h"

#include <algorithm>
#include <bit>
#include <mutex>
#include <vector>

bhkCharacterController* AIProcess::GetCharController() noexcept
{
    TP_THIS_FUNCTION(TGetCharController, bhkCharacterController*, AIProcess);
    POINTER_SKYRIMSE(TGetCharController, getCharController, 39856);
    return TiltedPhoques::ThisCall(getCharController, this);
}

void AIProcess::SetHeadTrackTarget(Actor* apOwner, const NiPoint3& acTarget) noexcept
{
    TP_THIS_FUNCTION(TSetHeadTrackTarget, void, AIProcess, Actor*, const NiPoint3&);
    POINTER_SKYRIMSE(TSetHeadTrackTarget, setHeadTrackTarget, 39887);
    TiltedPhoques::ThisCall(setHeadTrackTarget, this, apOwner, acTarget);
}

void AIProcess::KnockExplosion(Actor* apActor, const NiPoint3* aSourceLocation, float afMagnitude)
{
    TP_THIS_FUNCTION(TKnockExplosion, void, AIProcess, Actor*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TKnockExplosion, knockExplosion, 39895);
    TiltedPhoques::ThisCall(knockExplosion, this, apActor, aSourceLocation, afMagnitude);
}

// An NPC's package looks up one of its settings on a worker thread, and that setting can be one that another thread is just
// making or throwing away: its memory is there, but it has no functions yet. The game calls into nothing then
// (0x45C19F, Salvius Farmhouse, 25/12). It already knows "there is no value", so take that way out.
static TiltedPhoques::Initializer s_packageDataHooks(
    []()
    {
        VersionDbPtr<uint8_t> evaluate(28181);

        struct C : TiltedPhoques::CodeGenerator
        {
            C(uint8_t* apLoc)
            {
                mov(r8, ptr[rbx]);
                test(r8, r8);
                jz("nothing");

                // what was there
                mov(ptr[rsp + 0x20], rcx);
                mov(rcx, rbx);
                mov(ptr[rsp + 0x28], rdx);
                lea(rdx, ptr[rsp + 0x20]);
                jmp_S(apLoc + 0x12F);

                L("nothing");
                jmp_S(apLoc + 0x136);
            }
        } gen(evaluate.Get());

        TiltedPhoques::Jump(evaluate.Get() + 0x11A, gen.getCode());
    });

// What someone holds in one hand. The game asks it about whoever gets a weapon and never looks whether they have a process at all.
// Guards who had just been handed over to this game had none yet (Dragonsreach, 16:47, 27/12). They hold nothing then.
TP_THIS_FUNCTION(TGetEquippedInHand, void*, AIProcess, bool aIsLeft);
static TGetEquippedInHand* RealGetEquippedInHand = nullptr;

void* TP_MAKE_THISCALL(HookGetEquippedInHand, AIProcess, bool aIsLeft)
{
    return apThis ? TiltedPhoques::ThisCall(RealGetEquippedInHand, apThis, aIsLeft) : nullptr;
}

static TiltedPhoques::Initializer s_equippedInHandHook(
    []()
    {
        POINTER_SKYRIMSE(TGetEquippedInHand, s_getEquippedInHand, 39806);
        RealGetEquippedInHand = s_getEquippedInHand.Get();
        TP_HOOK(&RealGetEquippedInHand, HookGetEquippedInHand);
    });

// Where an archer's arrow leaves from is a bone of the body, and the game remembers it as a plain pointer that nobody clears
// when the body is made anew. The next look at it in a fight counts itself in and out of freed memory: a crash at 0x80B7A8,
// or a second "free" of whatever lies there by then (a raid with two games, 27/12). All three places that ask for the
// remembered bone look for it themselves when there is none, so there never is one.
static TiltedPhoques::Initializer s_arrowBoneHook(
    []()
    {
        VersionDbPtr<uint8_t> getRemembered(39825);

        // mov rax, [rcx+8]; test rax, rax
        constexpr uint8_t cExpected[] = {0x48, 0x8B, 0x41, 0x08, 0x48, 0x85, 0xC0};
        if (std::memcmp(getRemembered.Get(), cExpected, sizeof(cExpected)) != 0)
        {
            spdlog::error("Archers: the remembered bone isn't where it should be, left alone");
            return;
        }

        // xor eax, eax; ret
        size_t i = 0;
        for (const uint8_t cCode : {0x31, 0xC0, 0xC3})
            TiltedPhoques::Put<uint8_t>(getRemembered.Get() + i++, cCode);
    });

// What somebody knows about somebody else has a list of those who wait for news about it. One worker thread goes through that
// list and asks each of them, which takes a while, and meanwhile another one puts somebody on it: the list moves to a bigger
// place, and the first thread goes on where it was (0x7C4464, a hundred fighting in Windhelm, 27/12). So the three functions
// that touch the list are done here: nobody is asked while the list is held, and it's only held to read or change it.
namespace
{
struct Knowledge;
struct NewsListener
{
    virtual ~NewsListener() = 0;
    virtual void DeleteThis() = 0;
    virtual int32_t Check(Knowledge* apKnowledge) = 0; // how soon to ask again, or 0 when they don't want to know any more
    virtual void OnAdded(Knowledge* apKnowledge) = 0;
    virtual void OnRemoved(Knowledge* apKnowledge) = 0;

    volatile long References;
};
struct NewsState
{
    void* pVirtual;
    volatile long References;
    uint8_t Pad0C[0x38 - 0xC];
    float LookedAt;
};
struct Knowledge
{
    void* pVirtual;
    volatile long References;
    uint8_t Pad0C[0x20 - 0xC];
    NewsState* pState;
    GameArray<NewsListener*> Listeners;
    uint32_t Flags;
};
static_assert(offsetof(NewsState, LookedAt) == 0x38);
static_assert(offsetof(Knowledge, pState) == 0x20);
static_assert(offsetof(Knowledge, Listeners) == 0x28);
static_assert(offsetof(Knowledge, Listeners.length) == 0x38);
static_assert(offsetof(Knowledge, Flags) == 0x40);

struct Interval
{
    float Again, Fresh;
};

TP_THIS_FUNCTION(TAddListener, void, Knowledge, NewsListener*, int32_t);
TP_THIS_FUNCTION(TRemoveListener, void, Knowledge, NewsListener*);
TP_THIS_FUNCTION(TAskListeners, void, Knowledge);
TP_THIS_FUNCTION(TLookAgain, void, Knowledge, uint32_t);
TP_THIS_FUNCTION(TPushListener, void, GameArray<NewsListener*>, NewsListener*);
TAddListener* RealAddListener = nullptr;
TRemoveListener* RealRemoveListener = nullptr;
TAskListeners* RealAskListeners = nullptr;

std::mutex s_listenerLock;

template <class T> void Hold(T* apThing) noexcept
{
    if (apThing)
        _InterlockedIncrement(&apThing->References);
}

template <class T> void LetGo(T* apThing) noexcept
{
    if (!apThing || _InterlockedDecrement(&apThing->References) != 0)
        return;
    using TDelete = void(void*);
    reinterpret_cast<TDelete*>((*reinterpret_cast<void***>(apThing))[1])(apThing);
}

void LookAgain(Knowledge* apKnowledge, float aIn) noexcept
{
    POINTER_SKYRIMSE(TLookAgain, s_lookAgain, 42712);
    POINTER_SKYRIMSE(float, s_now, 404125);
    const float cAt = *s_now.Get() + aIn;
    TiltedPhoques::ThisCall(s_lookAgain, apKnowledge, std::bit_cast<uint32_t>(cAt));
}

const Interval& IntervalOf(int32_t aLevel) noexcept
{
    POINTER_SKYRIMSE(Interval, s_intervals, 382129);
    return s_intervals.Get()[aLevel];
}

// True when they were on it. Their reference is let go of too
bool TakeOff(Knowledge* apKnowledge, NewsListener* apListener) noexcept
{
    {
        std::scoped_lock _(s_listenerLock);
        auto& listeners = apKnowledge->Listeners;
        NewsListener** const pEnd = listeners.data + listeners.length;
        NewsListener** const pFound = std::find(listeners.data, pEnd, apListener);
        if (pFound == pEnd)
            return false;
        std::copy(pFound + 1, pEnd, pFound);
        --listeners.length;
    }
    apListener->OnRemoved(apKnowledge);
    LetGo(apListener);
    return true;
}
} // namespace

void TP_MAKE_THISCALL(HookAddListener, Knowledge, NewsListener* apListener, int32_t aLevel)
{
    apListener->OnAdded(apThis);
    float again = 0.f;
    if (aLevel != 0)
    {
        POINTER_SKYRIMSE(float, s_now, 404125);
        NewsState* const pState = apThis->pState;
        Hold(pState);
        const bool cIsFresh = pState && *s_now.Get() - pState->LookedAt < IntervalOf(aLevel).Fresh;
        LetGo(pState);
        if (cIsFresh)
        {
            Hold(apThis);
            const int32_t cLevel = apListener->Check(apThis);
            if (cLevel == 0)
                apListener->OnRemoved(apThis);
            LetGo(apThis);
            if (cLevel == 0)
                return;
            again = IntervalOf(cLevel).Again;
        }
    }
    {
        std::scoped_lock _(s_listenerLock);
        auto& listeners = apThis->Listeners;
        if (std::find(listeners.data, listeners.data + listeners.length, apListener) == listeners.data + listeners.length)
        {
            POINTER_SKYRIMSE(TPushListener, s_push, 42716); // counts the reference too
            TiltedPhoques::ThisCall(s_push, &listeners, apListener);
        }
    }
    LookAgain(apThis, again);
}

void TP_MAKE_THISCALL(HookRemoveListener, Knowledge, NewsListener* apListener)
{
    TakeOff(apThis, apListener);
}

void TP_MAKE_THISCALL(HookAskListeners, Knowledge)
{
    if (apThis->Listeners.length == 0)
        return;
    thread_local std::vector<NewsListener*> s_spare;
    std::vector<NewsListener*> listeners = std::move(s_spare); // one of them may lead back here
    listeners.clear();
    {
        std::scoped_lock _(s_listenerLock);
        listeners.assign(apThis->Listeners.data, apThis->Listeners.data + apThis->Listeners.length);
        for (NewsListener* pListener : listeners)
            Hold(pListener);
    }
    Hold(apThis);
    const bool cIsLast = apThis->Flags & 1;
    int32_t highest = 0;
    for (NewsListener* pListener : listeners)
    {
        const int32_t cLevel = pListener ? pListener->Check(apThis) : 0;
        if (cLevel == 0 || cIsLast)
            TakeOff(apThis, pListener);
        else
            highest = std::max(highest, cLevel);
        LetGo(pListener);
    }
    if (highest != 0)
        LookAgain(apThis, IntervalOf(highest).Again);
    LetGo(apThis);
    s_spare = std::move(listeners);
}

static TiltedPhoques::Initializer s_detectionHooks(
    []()
    {
        POINTER_SKYRIMSE(TAddListener, s_addListener, 42700);
        POINTER_SKYRIMSE(TRemoveListener, s_removeListener, 42701);
        POINTER_SKYRIMSE(TAskListeners, s_askListeners, 42710);
        RealAddListener = s_addListener.Get();
        RealRemoveListener = s_removeListener.Get();
        RealAskListeners = s_askListeners.Get();
        TP_HOOK(&RealAddListener, HookAddListener);
        TP_HOOK(&RealRemoveListener, HookRemoveListener);
        TP_HOOK(&RealAskListeners, HookAskListeners);
    });

// Whoever looks for a way in a fight and finds none all along it can take the one that ends closest. The game then puts the exact spot
// of the goal in place of the last step, but nobody was reached, so no goal is picked (number -1) and it reads in front of their
// list (0x85D6E3, 14 people on horseback, 29/12). In that case the last step stays the way it was found.
static TiltedPhoques::Initializer s_closestWayHook(
    []()
    {
        VersionDbPtr<uint8_t> search(47061);
        uint8_t* const pLoc = search.Get();

        // test rax, rax; je; mov ecx, [rax+6C]; mov rax, [rax+30]; shl rcx, 5
        constexpr uint8_t cExpected[] = {0x48, 0x85, 0xC0, 0x74, 0x20, 0x8B, 0x48, 0x6C, 0x48, 0x8B, 0x40, 0x30, 0x48, 0xC1, 0xE1, 0x05};
        if (std::memcmp(pLoc + 0xC3, cExpected, sizeof(cExpected)) != 0)
        {
            spdlog::error("Ways: the search isn't where it should be, left alone");
            return;
        }

        struct C : TiltedPhoques::CodeGenerator
        {
            C(uint8_t* apLoc)
            {
                test(rax, rax);
                jz("single");
                mov(ecx, dword[rax + 0x6C]);
                test(ecx, ecx);
                js("none");
                mov(rax, ptr[rax + 0x30]);
                shl(rcx, 5);
                jmp_S(apLoc + 0xD3);

                L("single");
                jmp_S(apLoc + 0xE8);

                L("none");
                jmp_S(apLoc + 0x1A6);
            }
        } gen(pLoc);

        TiltedPhoques::Jump(pLoc + 0xC3, gen.getCode());
    });
