#include <TiltedOnlinePCH.h>

#include <Services/FeetGuard.h>
#include <Services/BrawlService.h>
#include <Services/DragonbornService.h>
#include <Services/HitFeel.h>
#include <Services/ShackleService.h>

#include <AI/AIProcess.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#define FEET_CAN_STAND 1 // the patch sets it when HitFeel::Stand is there

// The legs start to walk with one event, "moveStart", and end with another one. Whoever is walked by another player's game, or
// carried along by one of our own movements, may have missed it: they came into sight in the middle of a walk, a swing or a stagger
// swallowed it, or their animations weren't loaded yet. Then the body travels and the legs stand. So here everybody close enough
// to be seen is looked at: how far does the body get, and how far do the feet get beside it.
namespace
{
using Clock = std::chrono::steady_clock;

constexpr size_t kWorldAt = 0xA0;   // 1.7.104: of every node, where it is
constexpr size_t kOwnTurn = 0x48;   // and how it is turned against the part it hangs on, as the animation has it: Stand() doesn't touch that
constexpr size_t kOnGround = 0x200; // of a character controller: 0 on the ground, 1 jumps, 2 in the air
constexpr float kNear = 4500.f;
constexpr float kLook = 0.05f;      // seconds between two looks at somebody
constexpr float kSmooth = 0.12f;    // how fast the two paces follow, in seconds
constexpr float kGoes = 35.f;       // units in a second: slower than that nobody sees it
constexpr float kStill = 0.28f;     // feet of a walk go back and forth at least this much of the way of the body
constexpr float kThigh = 75.f, kCalf = 38.f; // from the hip and from the knee down to the ground
constexpr float kFeetNear = 2500.f; // closer than that every foot on the ground keeps its place
constexpr size_t kFeetMost = 32; // 0.03 ms each in every picture; HitFeel::Stand takes 48, the rest is for the fist moves
constexpr float kWaits = 0.16f;     // gliding for that long is a case, a walk that starts by itself needs about 0.1 s
constexpr float kWaitsForStop = 0.7f, kWaitsForOurStop = 0.2f;
constexpr float kAgain = 0.6f;      // until the next try
constexpr size_t kMost = 80;

struct Walker
{
    uint32_t Id{};
    Clock::time_point At{}, Try{};
    NiPoint3 Root{};
    float Parts[5][9]{}; // both thighs, both calves, the back
    float Goes{}, Legs{}, Glides{}, Treads{};
    float X{}, Y{}; // the way they go, smoothed
    int Tries{};
    bool IsOurs{};  // walks because we said so
    bool WasSeen{}, IsFrozen{};
};
std::unordered_map<uint32_t, Walker> s_walkers;
int s_how = 1;
bool s_measures = false;
float s_costLook = 0.f, s_costFeet = 0.f; // for tests, milliseconds since the last line
Clock::time_point s_before{};
std::vector<uint32_t> s_asked; // whose feet HitFeel holds

const uint8_t* PartOf(NiNode* apBody, BSFixedString& aName) noexcept
{
    return reinterpret_cast<const uint8_t*>(apBody->GetByName(aName));
}

const NiPoint3& PlaceOf(const void* apNode) noexcept
{
    return *reinterpret_cast<const NiPoint3*>(static_cast<const uint8_t*>(apNode) + kWorldAt);
}

// The angle between two of them
float Between(const float* apOne, const float* apOther) noexcept
{
    float trace = 0.f;
    for (int i = 0; i < 9; ++i)
        trace += apOne[i] * apOther[i];
    return std::acos(std::clamp((trace - 1.f) * 0.5f, -1.f, 1.f));
}

bool Is(Actor* apActor, const char* acpName) noexcept
{
    BSFixedString name(acpName);
    bool is = false;
    return apActor->animationGraphHolder.GetVariableBool(&name, &is) && is;
}

float NumberOf(Actor* apActor, const char* acpName) noexcept
{
    BSFixedString name(acpName);
    float is = 0.f;
    apActor->animationGraphHolder.GetVariableFloat(&name, &is);
    return is;
}

bool Tell(Actor* apActor, const char* acpEvent) noexcept
{
    BSFixedString event(acpEvent);
    return apActor->SendAnimationEvent(&event);
}

// On a horse: the game doesn't count that as sitting
bool IsOnMount(const Actor* apActor) noexcept
{
    using TIsOnMount = bool(const Actor*);
    POINTER_SKYRIMSE(TIsOnMount, s_isOnMount, 17965); // as in RiderService.cpp
    return s_isOnMount.Get()(apActor);
}

// Whose legs are somebody else's business: they sit, ride, lie, fall, swim, fly, are held or dead
bool IsLeftAlone(Actor* apActor) noexcept
{
    const auto& state = apActor->actorState;
    if (IsOnMount(apActor) || apActor->IsDead() || state.IsInFurniture() || state.IsKnockedDown() || state.IsBleedingOut() || state.IsSwimming() || BrawlService::IsHeld(apActor) || ShackleService::IsSeated(apActor) || DragonbornService::IsCarried(apActor))
        return true;
    const auto* pController = apActor->currentProcess ? reinterpret_cast<const uint8_t*>(apActor->currentProcess->GetCharController()) : nullptr;
    return !pController || *reinterpret_cast<const uint32_t*>(pController + kOnGround) != 0;
}

void Look(Actor* apActor, Walker& aWalker, float aDelta) noexcept
{
    static BSFixedString s_parts[]{"NPC L Thigh [LThg]", "NPC R Thigh [RThg]", "NPC L Calf [LClf]", "NPC R Calf [RClf]", "NPC Spine1 [Spn1]"};
    NiNode* pBody = apActor->GetNiNode();
    const uint8_t* parts[5]{};
    for (int i = 0; i < 5; ++i)
    {
        parts[i] = pBody ? PartOf(pBody, s_parts[i]) : nullptr;
        if (!parts[i])
        {
            aWalker.WasSeen = false;
            return;
        }
    }
    const NiPoint3 cRoot = PlaceOf(pBody);
    const float cX = cRoot.x - aWalker.Root.x, cY = cRoot.y - aWalker.Root.y, cWay = std::hypot(cX, cY);
    float turns[5]{};
    bool isSame = true; // out of the picture nobody is animated
    for (int i = 0; i < 5; ++i)
    {
        const auto* pTurn = reinterpret_cast<const float*>(parts[i] + kOwnTurn);
        isSame = isSame && std::memcmp(pTurn, aWalker.Parts[i], sizeof(aWalker.Parts[i])) == 0;
        turns[i] = Between(pTurn, aWalker.Parts[i]);
        std::memcpy(aWalker.Parts[i], pTurn, sizeof(aWalker.Parts[i]));
    }
    aWalker.Root = cRoot;
    aWalker.IsFrozen = isSame;
    if (!std::exchange(aWalker.WasSeen, true) || cWay > 200.f || aDelta > 0.5f || isSame) // set down somewhere else, or not to be seen
    {
        aWalker.Goes = aWalker.Legs = aWalker.Glides = aWalker.Treads = aWalker.X = aWalker.Y = 0.f;
        return;
    }
    const float cLegs = std::max(turns[0] * kThigh + turns[2] * kCalf, turns[1] * kThigh + turns[3] * kCalf);
    const float cNew = 1.f - std::exp(-aDelta / kSmooth);
    aWalker.Goes += (cWay / aDelta - aWalker.Goes) * cNew;
    aWalker.Legs += (cLegs / aDelta - aWalker.Legs) * cNew;
    aWalker.X += (cX / aDelta - aWalker.X) * cNew;
    aWalker.Y += (cY / aDelta - aWalker.Y) * cNew;

    const auto cNow = Clock::now();
    const float cPace = std::hypot(aWalker.X, aWalker.Y);
    const bool cGlides = cPace > kGoes && aWalker.Legs < cPace * kStill;
    const bool cTreads = aWalker.Goes < 12.f && aWalker.Legs > 60.f;
    aWalker.Glides = cGlides ? aWalker.Glides + aDelta : 0.f;
    aWalker.Treads = cTreads ? aWalker.Treads + aDelta : 0.f;
    if (!cGlides && !cTreads)
    {
        if (cNow > aWalker.Try + 2s)
            aWalker.Tries = 0;
        if (aWalker.Goes < 5.f && aWalker.Legs < 5.f)
            aWalker.IsOurs = false;
        return;
    }
    if (cGlides ? aWalker.Glides < kWaits : aWalker.Treads < (aWalker.IsOurs ? kWaitsForOurStop : kWaitsForStop))
        return;
    if (IsLeftAlone(apActor))
        return;
    // A blow, a stagger or a movement of ours plays: the legs belong to that one
    const bool cIsBusy = apActor->actorState.GetAttackState() != 0 || Is(apActor, "IsStaggering") || Is(apActor, "bIsSynced") || Is(apActor, "bAnimationDriven") || Is(apActor, "bInJumpState");
    if (cIsBusy || cNow < aWalker.Try)
        return;
    if (cTreads && !Is(apActor, "bInMoveState")) // draws a weapon, dances, turns round
        return;
    aWalker.Try = cNow + std::chrono::milliseconds(static_cast<int>(kAgain * 1000.f * static_cast<float>(1 + std::min(aWalker.Tries, 6))));
    const float cSpeedWas = NumberOf(apActor, "Speed");
    bool isDone = false;
    if (cGlides)
    {
        if (cSpeedWas < cPace * 0.5f)
        {
            BSFixedString speed("Speed"), direction("Direction");
            const float cTurn = (std::atan2(aWalker.X, aWalker.Y) - apActor->rotation.z) / (2.f * 3.14159265f);
            apActor->animationGraphHolder.SetVariableFloat(&speed, cPace);
            apActor->animationGraphHolder.SetVariableFloat(&direction, cTurn - std::floor(cTurn));
        }
        if (aWalker.Tries == 1) // it believes that it walks already
            Tell(apActor, "moveStop");
        isDone = Tell(apActor, "moveStart");
        aWalker.IsOurs = true;
    }
    else
    {
        isDone = Tell(apActor, "moveStop");
        aWalker.IsOurs = false;
    }
    ++aWalker.Tries;
    static int s_told = 0;
    if (s_how > 1 || s_told < 60)
    {
        ++s_told;
        const auto* pExtension = apActor->GetExtension();
        spdlog::info("Feet: {:X} {} ({}), body {:.0f}, legs {:.0f}, Speed was {:.0f}, in move state {}, last action {} {:X}, flags {:X} {:X}, try {}, taken {}", apActor->formID, cGlides ? "glides" : "walks on the spot", pExtension->IsRemote() ? "copy" : "own", cPace, aWalker.Legs, cSpeedWas,
                     Is(apActor, "bInMoveState"), pExtension->LatestAnimation.EventName.c_str(), pExtension->LatestAnimation.ActionId, apActor->actorState.flags1, apActor->actorState.flags2, aWalker.Tries, isDone);
    }
}
} // namespace

void FeetGuard::Set(int aHow) noexcept
{
    s_how = aHow == 3 ? 0 : aHow;
    s_measures = aHow > 1;
    spdlog::info("Feet: guard {}", aHow);
}

void FeetGuard::Update() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    auto* pLists = ProcessLists::Get();
    if (!s_how || !pPlayer || !pPlayer->GetNiNode() || !pLists)
        return;
    const auto cNow = Clock::now();
    struct Timer
    {
        Clock::time_point From = Clock::now();
        ~Timer() { s_costLook += std::chrono::duration<float, std::milli>(Clock::now() - From).count(); }
    } timer;
    static Clock::time_point s_clean{};
    if (cNow > s_clean)
    {
        s_clean = cNow + 5s;
        std::erase_if(s_walkers, [&](const auto& acOne) { return cNow - acOne.second.At > 5s; });
    }
    size_t looked = 0;
    static uint32_t s_from = 0; // everybody gets their turn when there are too many
    const uint32_t cCount = pLists->highActorHandleArray.length;
    for (uint32_t n = 0; n < cCount && looked < kMost; ++n)
    {
        const uint32_t cAt = (s_from + n) % cCount;
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[cAt]));
        if (!pActor || pActor == pPlayer || !pActor->GetNiNode() || !pActor->animationGraphHolder.IsReady())
            continue;
        const float cX = pActor->position.x - pPlayer->position.x, cY = pActor->position.y - pPlayer->position.y;
        if (cX * cX + cY * cY > kNear * kNear)
            continue;
        Walker& walker = s_walkers[pActor->formID];
        const float cDelta = std::chrono::duration<float>(cNow - walker.At).count();
        if (walker.At != Clock::time_point{} && cDelta < kLook)
            continue;
        ++looked;
        walker.At = cNow;
        Look(pActor, walker, walker.Id ? cDelta : 1.f);
        walker.Id = pActor->formID;
        if (looked == kMost)
            s_from = cAt + 1;
    }
#if FEET_CAN_STAND
    // And whoever is close: a foot that is down stays where it is. In fights the game carries them along while they strike, block,
    // are pushed or step aside, at another pace than their legs have
    static std::vector<std::pair<float, uint32_t>> s_close;
    static Clock::time_point s_next{};
    if (cNow > s_next)
    {
        s_next = cNow + 100ms;
        s_close.clear();
        for (const auto& [cId, cWalker] : s_walkers)
        {
            const float cX = cWalker.Root.x - pPlayer->position.x, cY = cWalker.Root.y - pPlayer->position.y, cFar = cX * cX + cY * cY;
            if (cWalker.WasSeen && !cWalker.IsFrozen && cFar < kFeetNear * kFeetNear && cNow - cWalker.At < 500ms)
                s_close.emplace_back(cFar, cId);
        }
        std::sort(s_close.begin(), s_close.end());
        std::vector<uint32_t>& ids = s_asked;
        ids.clear();
        for (const auto& [cFar, cId] : s_close)
        {
            Actor* pActor = ids.size() < kFeetMost ? Cast<Actor>(TESForm::GetById(cId)) : nullptr;
            if (pActor && !IsLeftAlone(pActor))
                ids.push_back(cId);
        }
        if (!ids.empty())
            HitFeel::Stand(ids);
    }
#endif
}

void FeetGuard::Before() noexcept
{
    s_before = Clock::now();
}

// What is really drawn in the end: how long, how far feet that should stand go over the ground. For tests
void FeetGuard::Drawn() noexcept
{
    s_costFeet += std::chrono::duration<float, std::milli>(Clock::now() - s_before).count();
    if (!s_measures)
        return;
    struct Seen
    {
        Clock::time_point At{};
        NiPoint3 Root{}, Feet[2]{};
        float Back[9]{};
        float Low{1000.f}; // how low the lower foot gets: higher than that, a runner is off the ground
    };
    struct Sum
    {
        float Seen{}, Goes{}, Slides{}, Slid{}, Frozen{}, Flies{};
    };
    static std::unordered_map<uint32_t, Seen> s_seen;
    static Sum s_sums[3]; // up to 800, up to 1500, further
    struct One
    {
        float Goes{}, Slides{}, Slid{};
        uint32_t State{};
        bool IsAsked{};
    };
    static std::unordered_map<uint32_t, One> s_ones;
    static Clock::time_point s_told = Clock::now();
    static BSFixedString s_feet[]{"NPC L Foot [Lft ]", "NPC R Foot [Rft ]"}, s_back("NPC Spine1 [Spn1]");
    auto* pPlayer = PlayerCharacter::Get();
    auto* pLists = ProcessLists::Get();
    if (!pPlayer || !pLists)
        return;
    const auto cNow = Clock::now();
    static int s_pictures = 0;
    ++s_pictures;
    for (uint32_t n = 0; n < pLists->highActorHandleArray.length; ++n)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[n]));
        NiNode* pBody = pActor && pActor != pPlayer ? pActor->GetNiNode() : nullptr;
        if (!pBody || pActor->IsDead() || IsOnMount(pActor))
            continue;
        const float cFar = std::hypot(pActor->position.x - pPlayer->position.x, pActor->position.y - pPlayer->position.y);
        const uint8_t *pLeft = cFar < kNear ? PartOf(pBody, s_feet[0]) : nullptr, *pRight = pLeft ? PartOf(pBody, s_feet[1]) : nullptr, *pBack = pRight ? PartOf(pBody, s_back) : nullptr;
        if (!pBack)
            continue;
        Seen& seen = s_seen[pActor->formID];
        const float cDelta = std::chrono::duration<float>(cNow - seen.At).count();
        const Seen cIs = [&]
        {
            Seen is{cNow, PlaceOf(pBody), {}, {}, 1000.f};
            for (int i = 0; i < 2; ++i)
            {
                // The toes, ten units ahead of the ankle: a heel may lift
                const uint8_t* pFoot = i ? pRight : pLeft;
                const auto* pTurn = reinterpret_cast<const float*>(pFoot + kWorldAt - 0x24);
                is.Feet[i] = PlaceOf(pFoot);
                is.Feet[i].x += 10.f * pTurn[2];
                is.Feet[i].y += 10.f * pTurn[5];
            }
            std::memcpy(is.Back, pBack + kOwnTurn, sizeof(is.Back));
            return is;
        }();
        const Seen cWas = std::exchange(seen, cIs);
        const float cHigh = std::min(cIs.Feet[0].z, cIs.Feet[1].z) - cIs.Root.z;
        seen.Low = std::min(cHigh, cWas.Low + 3.f * std::min(cDelta, 0.2f));
        const bool cFlies = cHigh > seen.Low + 4.f;
        if (cDelta > 0.2f || cDelta < 1e-4f)
            continue;
        const auto cWay = [](const NiPoint3& acOne, const NiPoint3& acOther) { return std::hypot(acOne.x - acOther.x, acOne.y - acOther.y); };
        const int cLower = cIs.Feet[0].z <= cIs.Feet[1].z ? 0 : 1; // the other one may be on its way
        const float cGoes = cWay(cIs.Root, cWas.Root), cSlides = cWay(cIs.Feet[cLower], cWas.Feet[cLower]);
        if (cGoes > 200.f)
            continue;
        Sum& sum = s_sums[cFar < 800.f ? 0 : cFar < 1500.f ? 1 : 2];
        sum.Seen += cDelta;
        if (cGoes < 25.f * cDelta)
            continue;
        if (std::memcmp(cIs.Back, cWas.Back, sizeof(cIs.Back)) == 0)
        {
            sum.Frozen += cDelta;
            continue;
        }
        if (cFlies) // nothing of this one touches the ground
        {
            sum.Flies += cDelta;
            continue;
        }
        sum.Goes += cDelta;
        if (cSlides > 28.f * cDelta && cSlides > 0.5f * cGoes)
            sum.Slides += cDelta;
        sum.Slid += cSlides;
        One& one = s_ones[pActor->formID];
        one.Goes += cDelta;
        if (cSlides > 28.f * cDelta && cSlides > 0.5f * cGoes)
        {
            one.Slides += cDelta;
            one.Slid += cSlides;
            one.State = pActor->actorState.flags1;
            one.IsAsked = std::find(s_asked.begin(), s_asked.end(), pActor->formID) != s_asked.end();
        }
    }
    if (cNow - s_told < 10s)
        return;
    spdlog::info("Feet: guard {}, {:.1f} pictures a second, {} people held, a picture costs {:.3f} ms to look and {:.3f} ms for all feet and moves", s_how, s_pictures / std::chrono::duration<float>(cNow - s_told).count(), s_how ? s_asked.size() : 0, s_costLook / s_pictures, s_costFeet / s_pictures);
    s_pictures = 0;
    s_costLook = s_costFeet = 0.f;
    s_told = cNow;
    static constexpr const char* s_names[]{"up to 800", "up to 1500", "further"};
    for (int i = 0; i < 3; ++i)
    {
        const Sum& sum = s_sums[i];
        if (sum.Goes > 0.5f)
            spdlog::info("Feet: guard {}, {}: {:.0f} s seen, {:.1f} s on the move, sliding {:.1f} s ({:.0f} %), {:.0f} units, not animated {:.1f} s, off the ground {:.1f} s", s_how, s_names[i], sum.Seen, sum.Goes, sum.Slides, 100.f * sum.Slides / sum.Goes, sum.Slid, sum.Frozen, sum.Flies);
        s_sums[i] = {};
    }
    std::erase_if(s_seen, [&](const auto& acOne) { return cNow - acOne.second.At > 5s; });
    std::vector<std::pair<uint32_t, One>> worst(s_ones.begin(), s_ones.end());
    std::sort(worst.begin(), worst.end(), [](const auto& acOne, const auto& acOther) { return acOne.second.Slid > acOther.second.Slid; });
    for (size_t i = 0; i < std::min<size_t>(worst.size(), 5) && worst[i].second.Slides > 0.3f; ++i)
    {
        const auto& [cId, cOne] = worst[i];
        Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
        if (pActor)
            spdlog::info("Feet: guard {}, most by {:X}: {:.1f} of {:.1f} s, {:.0f} units, asked {}, flags {:X}, stagger {}, animation driven {}, move state {}, last action {}", s_how, cId, cOne.Slides, cOne.Goes, cOne.Slid, cOne.IsAsked, cOne.State, Is(pActor, "IsStaggering"), Is(pActor, "bAnimationDriven"),
                         Is(pActor, "bInMoveState"), pActor->GetExtension()->LatestAnimation.EventName.c_str());
    }
    s_ones.clear();
}
