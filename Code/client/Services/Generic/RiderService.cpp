#include <TiltedOnlinePCH.h>

#include <Services/BattleService.h>
#include <Services/CharacterService.h>
#include <Services/NpcTalkService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/ActorRemovedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/MountRequest.h>
#include <Messages/NotifyMount.h>

#include <AI/AIProcess.h>
#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <Forms/BGSAction.h>
#include <Games/ActorExtension.h>
#include <Games/Animation/ActorMediator.h>
#include <Games/Animation/TESActionData.h>
#include <Games/Memory.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <BSCore/BSTSmartPointer.h>
#include <PlayerCharacter.h>
#include <Projectiles/Projectile.h>
#include <World.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
using Clock = std::chrono::steady_clock;

constexpr auto kStep = 250ms;
constexpr auto kGetsOnIn = 20s, kTryAgain = 4s; // or they walk
constexpr uint32_t kAtOnce = 3;                 // tries without the walk up to the horse
constexpr float kBeside = 700.f;                // nobody gets on a horse further away
constexpr auto kTellAgain = 10s;                // the server, who rides what
constexpr auto kStands = 20s, kFoughtLately = 12s;
constexpr auto kFrozen = 1s;                     // more than that from one step to the next is no time that passed in the game
constexpr float kAStep = 100.f;
constexpr float kTorn = 600.f;                  // so far from the horse, nobody sits on it anymore
constexpr auto kTornFor = 3s;
constexpr float kReach = 170.f, kHeight = 130.f; // the game gives a rider 135, from body to body
constexpr float kBehind = 2.1f;                  // further round than this no swing goes
constexpr int kSwingEvery = 1700, kSwingMore = 1300; // milliseconds
constexpr float kSees = 2600.f;
constexpr auto kLooseUnseen = 5s, kLooseStays = 180s;
constexpr float kUnseen = 3500.f;
constexpr uint32_t kRightAttack = 0x13005, kLeftAttack = 0x13004; // to that side of the horse
constexpr uint32_t kRightRelease = 0x13454;
constexpr float kShootsTo = 2600.f, kShootsRound = 1.9f;           // about as far round as a player can from the saddle
constexpr int kHoldsFor = 1150, kHoldsMore = 700, kNextShot = 700, kNextShotMore = 1300; // milliseconds
constexpr float kRound = 1000.f, kNextPlace = 1.2f;                // how far from the enemy, and to the next place, in radians
constexpr float kCirclesFrom = 5000.f, kBodyTurns = 5.f; // the second one in radians a second
constexpr float kAlmostThere = 500.f, kHasGone = 400.f;            // then they get the next place: so close, or the enemy went so far away
constexpr auto kPlaceLasts = 4s;
constexpr auto kTurnsBack = 2500ms;
constexpr auto kGivesUp = 9s, kCirclesAgain = 10s, kDrawsFirst = 4s;
constexpr auto kDraws = 2500ms; // to get the weapon into the hand
constexpr uint32_t kOwnPace = 0x2000, kIgnoresCombat = 0x100000, kWeaponOut = 0x800000; // flags of a package
constexpr uint8_t kGallops = 2;
constexpr float kArrowSpeed = 3600.f, kArrowDrop = 120.f;          // units a second, and what it falls in the first one
constexpr float kChest = 85.f;
// 29/12: "stay distant from enemies and use the bow, and also charge and swipe them with their sword on the way past"
constexpr float kChargeFrom = 700.f, kChargeTo = 2200.f;
constexpr float kPassBeside = 120.f, kRideOn = 700.f; // how far beside them the horse goes, and how far beyond
constexpr float kSwingEarly = 310.f;                  // at a gallop the blade arrives this much later
constexpr auto kChargeLasts = 7s;
constexpr int kChargeFirst = 4000, kChargeEvery = 11000, kChargeMore = 9000; // milliseconds
constexpr size_t kWeaponKind = 0x195; // of a TESObjectWEAP, as in GoreService: 1 sword, 2 dagger, 3 axe, 4 mace
constexpr float kCrowd = 300.f;        // 31/12: "archers on horseback that can get off and use a sword"
constexpr int kCrowdMen = 2;           // so many enemies so close
constexpr auto kCrowdedFor = 3s;
constexpr float kSpreadWorst = 0.045f, kSpreadBest = 0.012f;       // of a beginner, and from level 40 on, in radians
// For shots a ridden horse is one tall block with its rider inside. How far beside the middle of the rider a shot may pass, how much there
// is above the head's bone, and how far before and behind the block's side the rider can be
constexpr float kBodyWide = 22.f, kHeadWide = 14.f, kSkull = 13.f, kBodyBefore = 60.f, kBodyBehind = 220.f;

std::mutex s_lock;
std::unordered_set<uint32_t> s_up, s_circling;
std::atomic<RiderService::Way> s_way{RiderService::Way::kFight};
std::atomic<uint32_t> s_kept{}; // how often the game wanted one to get off
struct Prey
{
    uint32_t FormId{};
    float X{}, Y{}, SpeedX{}, SpeedY{}; // units a second
    RiderService::Clock::time_point At{};
};
std::unordered_map<uint32_t, Prey> s_preys; // who they shoot at, by rider, under s_lock
struct Saddle
{
    uint32_t RiderHandle{}, HorseId{};
};
std::vector<Saddle> s_saddles; // everybody around who rides, but this player. Under s_lock
std::atomic<bool> s_someRide{};
struct Shot
{
    uint32_t FormId{}, HorseId{}, RiderHandle{};
};
std::array<Shot, 64> s_shots; // the latest that met a ridden horse and were meant for the rider, under s_lock
size_t s_nextShot{};

// 1.7.104: Actor::Dismount, and the one that makes whoever sits, lies or rides get up before a fight
using TDismount = bool(Actor*);
using TGetUp = uint64_t(Actor*);
TDismount* RealDismount = nullptr;
TGetUp* RealGetUp = nullptr;

// AIProcess::KnockExplosion. A dying horse throws off whoever sat on it last, also when their body has been taken away since. Then the game
// has no AIProcess to call it on, and crashes
using TThrow = void(AIProcess*, Actor*, const NiPoint3*, float);
TThrow* RealThrow = nullptr;
void HookThrow(AIProcess* apProcess, Actor* apActor, const NiPoint3* apFrom, float aForce)
{
    if (apProcess && apActor)
        RealThrow(apProcess, apActor, apFrom, aForce);
}

bool HookDismount(Actor* apActor)
{
    if (RiderService::StaysUp(apActor))
    {
        ++s_kept;
        return false; // not busy getting off, so whatever they wanted to do goes on from the saddle
    }
    return RealDismount(apActor);
}

uint64_t HookGetUp(Actor* apActor)
{
    return RiderService::StaysUp(apActor) ? 0 : RealGetUp(apActor);
}

// 1.7.104: what a flying thing does with whomever it met, one for each kind
enum Flying
{
    kArrow,
    kMissile,
    kStream,
    kRay,
    kFlyings
};
using TAddImpact = void*(Projectile*, TESObjectREFR*, const NiPoint3*, const NiPoint3*, void*, uint32_t, uint8_t);
TAddImpact* RealAddImpact[kFlyings]{};
// What a spell does to them. The game asks this for every kind, true: it flies on
using TMeets = bool(Projectile*, TESObjectREFR*, const NiPoint3*, const NiPoint3*, uint32_t, uint32_t, bool*);
TMeets* RealMeets = nullptr;
// What an arrow does to them
using TStrikes = void(Projectile*, Actor*);
TStrikes* RealStrikes = nullptr;
// Every step of an arrow, a bolt or an aimed spell
using TFlyOn = void(Projectile*, float);
TFlyOn* RealFlyOn = nullptr;

bool MeetsRider(const Projectile* apShot, TESObjectREFR* apMet, const NiPoint3& acFrom, Actor*& arRider, NiPoint3& arAt, void*& arBody) noexcept;
Actor* MeantFor(const Projectile* apShot, Actor* apWhom) noexcept;
void MeetRiderAhead(Projectile* apShot, float aSeconds) noexcept;

template <Flying Kind> void* HookAddImpact(Projectile* apShot, TESObjectREFR* apMet, const NiPoint3* apAt, const NiPoint3* apBack, void* apBody, uint32_t aPart, uint8_t aFlag)
{
    Actor* pRider = nullptr;
    NiPoint3 at;
    void* pBody = nullptr;
    if (s_someRide && apShot && apMet && apAt && apBack && MeetsRider(apShot, apMet, *apAt, pRider, at, pBody))
        return RealAddImpact[Kind](apShot, pRider, &at, apBack, pBody, 0xFFFFFFFF, aFlag);
    return RealAddImpact[Kind](apShot, apMet, apAt, apBack, apBody, aPart, aFlag);
}

bool HookMeets(Projectile* apShot, TESObjectREFR* apMet, const NiPoint3* apAt, const NiPoint3* apSide, uint32_t aLayer, uint32_t aMaterial, bool* apDone)
{
    Actor* pRider = nullptr;
    NiPoint3 at;
    void* pBody = nullptr;
    if (s_someRide && apShot && apMet && apAt && MeetsRider(apShot, apMet, *apAt, pRider, at, pBody))
        return RealMeets(apShot, pRider, &at, apSide, aLayer, aMaterial, apDone);
    return RealMeets(apShot, apMet, apAt, apSide, aLayer, aMaterial, apDone);
}

void HookStrikes(Projectile* apShot, Actor* apWhom)
{
    RealStrikes(apShot, s_someRide ? MeantFor(apShot, apWhom) : apWhom);
}

void HookFlyOn(Projectile* apShot, float aSeconds)
{
    if (s_someRide && apShot)
        MeetRiderAhead(apShot, aSeconds);
    RealFlyOn(apShot, aSeconds);
}
TiltedPhoques::Initializer s_riderHooks(
    []()
    {
        POINTER_SKYRIMSE(TDismount, s_dismount, 37906);
        POINTER_SKYRIMSE(TGetUp, s_getUp, 37569);
        POINTER_SKYRIMSE(TThrow, s_throw, 39895);
        RealThrow = s_throw.Get();
        TP_HOOK(&RealThrow, HookThrow);
        RealDismount = s_dismount.Get();
        RealGetUp = s_getUp.Get();
        TP_HOOK(&RealDismount, HookDismount);
        TP_HOOK(&RealGetUp, HookGetUp);
        POINTER_SKYRIMSE(TAddImpact, s_arrow, 43710);
        POINTER_SKYRIMSE(TAddImpact, s_missile, 44041);
        POINTER_SKYRIMSE(TAddImpact, s_stream, 43903);
        POINTER_SKYRIMSE(TAddImpact, s_ray, 43757);
        POINTER_SKYRIMSE(TMeets, s_meets, 44205);
        POINTER_SKYRIMSE(TStrikes, s_strikes, 44218);
        POINTER_SKYRIMSE(TFlyOn, s_flyOn, 44027);
        RealAddImpact[kArrow] = s_arrow.Get();
        RealAddImpact[kMissile] = s_missile.Get();
        RealAddImpact[kStream] = s_stream.Get();
        RealAddImpact[kRay] = s_ray.Get();
        RealMeets = s_meets.Get();
        RealStrikes = s_strikes.Get();
        RealFlyOn = s_flyOn.Get();
        TP_HOOK(&RealAddImpact[kArrow], HookAddImpact<kArrow>);
        TP_HOOK(&RealAddImpact[kMissile], HookAddImpact<kMissile>);
        TP_HOOK(&RealAddImpact[kStream], HookAddImpact<kStream>);
        TP_HOOK(&RealAddImpact[kRay], HookAddImpact<kRay>);
        TP_HOOK(&RealMeets, HookMeets);
        TP_HOOK(&RealStrikes, HookStrikes);
        TP_HOOK(&RealFlyOn, HookFlyOn);
    });

bool IsOnMount(const Actor* apActor) noexcept
{
    using TIsOnMount = bool(const Actor*);
    POINTER_SKYRIMSE(TIsOnMount, s_isOnMount, 17965);
    return s_isOnMount.Get()(apActor);
}

struct InSaddle : BSIntrusiveRefCounted // MountInteraction. Only the game makes them, and deletes them
{
    virtual ~InSaddle();
    uint32_t Pad0C, HorseHandle, RiderHandle;
    bool IsTied; // the rider's body goes where the saddle goes
    uint8_t Rest[0x1F];
};
static_assert(sizeof(InSaddle) == 0x38 && offsetof(InSaddle, IsTied) == 0x18);

// The game's way for somebody who's on a horse already when the place loads (Actor::PutActorOnMountQuick, 37904), only with this horse
// and not the nearest one
bool PutInSaddle(Actor* apRider, Actor* apHorse) noexcept
{
    using TCanMount = bool(Actor*, Actor*);
    using TMakeInteraction = InSaddle*(void*, Actor*, Actor*);
    using TBegin = void(BSTSmartPointer<InSaddle>*);
    POINTER_SKYRIMSE(TCanMount, s_canMount, 38706);
    POINTER_SKYRIMSE(TMakeInteraction, s_makeInteraction, 40345);
    POINTER_SKYRIMSE(TBegin, s_begin, 41532);

    if (!s_canMount.Get()(apRider, apHorse))
        return false;
    void* const pMemory = Memory::Allocate(sizeof(InSaddle));
    if (!pMemory)
        return false;
    BSTSmartPointer<InSaddle> spInteraction(s_makeInteraction.Get()(pMemory, apRider, apHorse));
    s_begin.Get()(&spInteraction);
    BSFixedString sits("HorseEnterInstant");
    apRider->SendAnimationEvent(&sits);
    return true;
}
// The way people run through a battle: no fight of the game's own takes them anywhere. Here at a gallop and with the weapon in the hand.
// Only what they do at the moment gets it, so this is for calling again and again
void KeepsOut(Actor* apActor, bool aDoes) noexcept
{
    using TUpdateIgnoring = void(AIProcess*, Actor*, void*);
    POINTER_SKYRIMSE(TUpdateIgnoring, s_updateIgnoring, 39181);
    AIProcess* pProcess = apActor->currentProcess;
    if (!pProcess || !pProcess->package)
        return;
    if (aDoes)
    {
        pProcess->packageFlags |= kOwnPace | kIgnoresCombat | kWeaponOut;
        pProcess->packageInterrupts = 0; // or they stop to watch the others
        pProcess->packagePace = kGallops;
    }
    else
        pProcess->packageFlags &= ~kIgnoresCombat;
    s_updateIgnoring.Get()(pProcess, apActor, nullptr);
}

// What the game does with a rider whose body loads after they got on. False: one of the two has no body yet
bool TieToHorse(Actor* apRider) noexcept
{
    using TGetInteraction = bool(TESObjectREFR*, BSTSmartPointer<InSaddle>*);
    using TTie = uint32_t(InSaddle*);
    POINTER_SKYRIMSE(TGetInteraction, s_getInteraction, 19649);
    POINTER_SKYRIMSE(TTie, s_tie, 40353);

    BSTSmartPointer<InSaddle> spInteraction;
    if (!s_getInteraction.Get()(apRider, &spInteraction) || !spInteraction)
        return false;
    return spInteraction->IsTied || (s_tie.Get()(spInteraction.get()) == 0 && spInteraction->IsTied);
}

// The blade they carry beside the bow
TESForm* SwordOf(Actor* apActor) noexcept
{
    auto* pItems = Cast<TESContainer>(apActor->baseForm);
    for (uint32_t i = 0; pItems && i < pItems->count; ++i)
    {
        TESForm* pForm = pItems->entries[i] ? pItems->entries[i]->form : nullptr;
        if (!pForm || pForm->formType != FormType::Weapon)
            continue;
        const uint8_t cIs = *(reinterpret_cast<const uint8_t*>(pForm) + kWeaponKind);
        if (cIs >= 1 && cIs <= 4)
            return pForm;
    }
    return nullptr;
}

bool IsHostileTo(Actor* apActor, Actor* apOther) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsHostileToActor, Actor*);
    return s_pIsHostileToActor(apActor, apOther);
}

float Flat(const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    return std::hypot(acA.x - acB.x, acA.y - acB.y);
}



// A blow of this player at somebody who isn't their enemy. In the middle of somebody else's fight it was meant for whoever that is, and it's
// never meant for a friend
bool IsMeant(Actor* apRider, Actor* apBy) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsPlayerTeammate);
    PAPYRUS_FUNCTION(int32_t, Actor, GetFactionReaction, Actor*); // 0 none, 1 enemies, 2 allies, 3 friends
    return apBy == PlayerCharacter::Get() && !apRider->IsInCombat() && !s_pIsPlayerTeammate(apRider) && s_pGetFactionReaction(apRider, apBy) < 2;
}
// Who sits on it, and their handle. The player of this game isn't among them
Actor* RiderOf(const Actor* apHorse, uint32_t& arHandle) noexcept
{
    {
        std::scoped_lock _(s_lock);
        const auto cIt = std::find_if(s_saddles.begin(), s_saddles.end(), [&](const Saddle& acSaddle) { return acSaddle.HorseId == apHorse->formID; });
        arHandle = cIt != s_saddles.end() ? cIt->RiderHandle : 0;
    }
    Actor* const pRider = arHandle ? Cast<Actor>(TESObjectREFR::GetByHandle(arHandle)) : nullptr;
    return pRider && IsOnMount(pRider) ? pRider : nullptr;
}

void LookWhoRides() noexcept
{
    using TGetInteraction = bool(TESObjectREFR*, BSTSmartPointer<InSaddle>*);
    POINTER_SKYRIMSE(TGetInteraction, s_getInteraction, 19649);
    std::vector<Saddle> saddles;
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* const pRider = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pRider || pRider->IsDead() || !IsOnMount(pRider))
            continue;
        BSTSmartPointer<InSaddle> spInteraction;
        if (!s_getInteraction.Get()(pRider, &spInteraction) || !spInteraction)
            continue;
        if (const TESObjectREFR* pHorse = TESObjectREFR::GetByHandle(spInteraction->HorseHandle))
            saddles.push_back({spInteraction->RiderHandle, pHorse->formID});
    }
    std::scoped_lock _(s_lock);
    s_someRide = !saddles.empty();
    s_saddles = std::move(saddles);
}

// Whether a straight way goes through somebody's body or head, from the hips up, and where. As far as from aFrom to aTo along it
enum class Struck
{
    kNo,
    kBody,
    kHead
};
Struck GoesThrough(Actor* apWhom, NiPoint3& arAt, const NiPoint3& acWay, float aFrom, float aTo) noexcept
{
    static BSFixedString s_head("NPC Head [Head]"), s_hips("NPC Pelvis [Pelv]");
    constexpr size_t kPlaceInWorld = 0xA0; // of a node
    if (!apWhom->GetNiNode())
        return Struck::kNo;
    const auto* pHead = reinterpret_cast<const uint8_t*>(apWhom->GetNiNode()->GetByName(s_head));
    const auto* pHips = reinterpret_cast<const uint8_t*>(apWhom->GetNiNode()->GetByName(s_hips));
    if (!pHead || !pHips)
        return Struck::kNo;
    const NiPoint3 cHead = *reinterpret_cast<const NiPoint3*>(pHead + kPlaceInWorld), cHips = *reinterpret_cast<const NiPoint3*>(pHips + kPlaceInWorld);
    const float cUpX = cHead.x - cHips.x, cUpY = cHead.y - cHips.y, cUpZ = cHead.z - cHips.z;
    const float cTall = std::sqrt(cUpX * cUpX + cUpY * cUpY + cUpZ * cUpZ);
    if (!(cTall > 5.f) || cTall > 120.f)
        return Struck::kNo;

    constexpr int kSteps = 16;
    float closest = 1.f, on = 0.f; // of 1, which is the side of the body
    Struck struck = Struck::kNo;
    for (int i = 0; i <= kSteps; ++i)
    {
        const float cUp = (cTall + kSkull) * i / kSteps, cPart = cUp / cTall;
        const float cX = cHips.x + cUpX * cPart - arAt.x, cY = cHips.y + cUpY * cPart - arAt.y, cZ = cHips.z + cUpZ * cPart - arAt.z;
        const float cOn = cX * acWay.x + cY * acWay.y + cZ * acWay.z;
        if (cOn < aFrom || cOn > aTo)
            continue;
        const bool cIsHead = cUp > cTall - 5.f;
        const float cBeside = std::sqrt(std::max(0.f, cX * cX + cY * cY + cZ * cZ - cOn * cOn)) / (cIsHead ? kHeadWide : kBodyWide);
        if (cBeside < closest)
        {
            closest = cBeside;
            on = cOn;
            struck = cIsHead ? Struck::kHead : Struck::kBody;
        }
    }
    if (struck != Struck::kNo)
    {
        arAt.x += acWay.x * on;
        arAt.y += acWay.y * on;
        arAt.z += acWay.z * on;
    }
    return struck;
}
const NiPoint3& SpeedOf(const Projectile* apShot) noexcept
{
    constexpr size_t kSpeed = 0xF8; // 1.7.104, units a second
    return *reinterpret_cast<const NiPoint3*>(reinterpret_cast<const uint8_t*>(apShot) + kSpeed);
}

// The way from one place to another, one unit long. Nothing when they're the same
bool WayTo(const NiPoint3& acFrom, const NiPoint3& acTo, NiPoint3& arWay) noexcept
{
    const float cX = acTo.x - acFrom.x, cY = acTo.y - acFrom.y, cZ = acTo.z - acFrom.z, cFar = std::sqrt(cX * cX + cY * cY + cZ * cZ);
    if (!(cFar > 1.f))
        return false;
    arWay.x = cX / cFar;
    arWay.y = cY / cFar;
    arWay.z = cZ / cFar;
    return true;
}

// The game's own search for the limb there, it also puts the place on the skin. Havok's body of it, the arrow sticks to that
void* LimbAt(Actor* apWhom, NiPoint3& arAt, const NiPoint3& acWay) noexcept
{
    constexpr size_t kCollision = 0x40; // of a node
    using TFindLimb = uint8_t*(Actor*, NiPoint3*, const NiPoint3*);
    POINTER_SKYRIMSE(TFindLimb, s_findLimb, 37632);
    uint8_t* pStep = s_findLimb.Get()(apWhom, &arAt, &acWay);
    pStep = pStep ? *reinterpret_cast<uint8_t**>(pStep + kCollision) : nullptr;
    pStep = pStep ? *reinterpret_cast<uint8_t**>(pStep + 0x20) : nullptr; // the game's own body around Havok's
    pStep = pStep ? *reinterpret_cast<uint8_t**>(pStep + 0x10) : nullptr;
    return pStep ? pStep + 0x20 : nullptr;
}

// Whose shot at somebody in the saddle this is. Nullptr: nobody's that counts. An NPC's shot at a player on a horse stays what it was
Actor* ShooterAt(const Projectile* apShot, Actor* apRider) noexcept
{
    Actor* const pBy = Cast<Actor>(TESObjectREFR::GetByHandle(apShot->hShooter));
    return pBy && pBy != apRider && (!apRider->GetExtension()->IsPlayer() || pBy->GetExtension()->IsPlayer()) ? pBy : nullptr;
}

// A shot met a ridden horse. When its way goes on through the rider's body or head it was meant for them (29/12: "without hitting the
// horse when aiming directly at their body"), otherwise the horse has it
bool MeetsRider(const Projectile* apShot, TESObjectREFR* apMet, const NiPoint3& acFrom, Actor*& arRider, NiPoint3& arAt, void*& arBody) noexcept
{
    Actor* const pHorse = Cast<Actor>(apMet);
    if (!pHorse || !pHorse->IsMount())
        return false;
    uint32_t handle{};
    Actor* const pRider = RiderOf(pHorse, handle);
    Actor* const pBy = pRider && !pRider->IsDead() ? ShooterAt(apShot, pRider) : nullptr;
    // Flames come with the place of whom they met, their own is nearer to the truth
    const bool cIsPlaceOfHorse = std::abs(acFrom.x - pHorse->position.x) < 0.1f && std::abs(acFrom.y - pHorse->position.y) < 0.1f;
    arAt = cIsPlaceOfHorse ? apShot->position : acFrom;
    // Lightning is there at once, it has no speed
    NiPoint3 way;
    if (!pBy || (!WayTo({}, SpeedOf(apShot), way) && !WayTo(apShot->position, arAt, way)))
        return false;
    const Struck cStruck = GoesThrough(pRider, arAt, way, -kBodyBefore, kBodyBehind);
    std::unique_lock lock(s_lock);
    const auto cIt = std::find_if(s_shots.begin(), s_shots.end(), [&](const Shot& acShot) { return acShot.FormId == apShot->formID && acShot.HorseId == pHorse->formID; });
    const bool cIsKnown = cIt != s_shots.end();
    if (cStruck == Struck::kNo)
    {
        if (cIsKnown)
            *cIt = {};
        return false;
    }
    (cIsKnown ? *cIt : s_shots[s_nextShot++ % s_shots.size()]) = {apShot->formID, pHorse->formID, handle};
    lock.unlock();
    arBody = LimbAt(pRider, arAt, way);
    arRider = pRider;
    if (!cIsKnown)
        spdlog::info("Riders: a shot by {:X} hits the rider {:X} and not the horse, {}", pBy->formID, pRider->formID, cStruck == Struck::kHead ? "head" : "body");
    return true;
}

// An arrow's damage goes by whom the game found there, so it asks once more
Actor* MeantFor(const Projectile* apShot, Actor* apWhom) noexcept
{
    if (!apShot || !apWhom || !apWhom->IsMount())
        return apWhom;
    uint32_t handle{};
    {
        std::scoped_lock _(s_lock);
        const auto cIt = std::find_if(s_shots.begin(), s_shots.end(), [&](const Shot& acShot) { return acShot.FormId == apShot->formID && acShot.HorseId == apWhom->formID; });
        handle = cIt != s_shots.end() ? cIt->RiderHandle : 0;
    }
    Actor* const pRider = handle ? Cast<Actor>(TESObjectREFR::GetByHandle(handle)) : nullptr;
    return pRider ? pRider : apWhom;
}

// Somebody in the saddle has no body of their own for the game: whatever flies above the horse's block goes right through their chest and
// head. So whoever is on the shot's way in this step is met from here, the way the game itself does it (44204)
void MeetRiderAhead(Projectile* apShot, float aSeconds) noexcept
{
    struct InFlight // 1.7.104: a Projectile
    {
        uint8_t Pad0[0xA0];
        void* FirstMet;
        void* MoreMet;
        uint8_t PadB0[0x1D4 - 0xB0];
        uint32_t Flags;
        uint8_t Pad1D8[0x1E0 - 0x1D8];
        uint32_t Result;
    };
    static_assert(offsetof(InFlight, Flags) == 0x1D4 && offsetof(InFlight, Result) == 0x1E0);
    constexpr uint32_t kIsOver = 1 << 22, kBody = 8; // the layer of bodies
    constexpr size_t kAddImpact = 0xBD;

    const auto* pFlight = reinterpret_cast<const InFlight*>(apShot);
    const NiPoint3 cSpeed = SpeedOf(apShot);
    NiPoint3 way;
    if (pFlight->FirstMet || pFlight->MoreMet || pFlight->Result || (pFlight->Flags & kIsOver) || !(aSeconds > 0.f) || !WayTo({}, cSpeed, way))
        return;
    std::vector<Saddle> saddles;
    {
        std::scoped_lock _(s_lock);
        saddles = s_saddles;
    }
    const float cFar = std::min(std::sqrt(cSpeed.x * cSpeed.x + cSpeed.y * cSpeed.y + cSpeed.z * cSpeed.z) * aSeconds, 1000.f) + 5.f;
    for (const Saddle& cSaddle : saddles)
    {
        Actor* const pRider = Cast<Actor>(TESObjectREFR::GetByHandle(cSaddle.RiderHandle));
        if (!pRider || pRider->IsDead() || !IsOnMount(pRider) || Flat(pRider->position, apShot->position) > cFar + 200.f)
            continue;
        NiPoint3 at = apShot->position;
        const Struck cStruck = GoesThrough(pRider, at, way, 0.f, cFar);
        Actor* const pBy = cStruck != Struck::kNo ? ShooterAt(apShot, pRider) : nullptr;
        if (!pBy || (!pBy->GetExtension()->IsPlayer() && !IsHostileTo(pRider, pBy)))
            continue;
        void* const pBody = LimbAt(pRider, at, way);
        spdlog::info("Riders: a shot by {:X} hits the rider {:X} above the horse, {}", pBy->formID, pRider->formID, cStruck == Struck::kHead ? "head" : "body");
        NiPoint3 back;
        back.x = -cSpeed.x;
        back.y = -cSpeed.y;
        back.z = -cSpeed.z;
        NiPoint3 side;
        side.x = -way.x;
        side.y = -way.y;
        side.z = -way.z;
        bool isDone = false;
        if (!RealMeets(apShot, pRider, &at, &side, kBody, 0, &isDone))
            (*reinterpret_cast<TAddImpact***>(apShot))[kAddImpact](apShot, pRider, &at, &back, pBody, 0xFFFFFFFF, isDone);
        return;
    }
}
// How far round somebody is: 0 ahead, to the right up to pi, to the left down to -pi
float SideOf(const Actor* apActor, const NiPoint3& acAt) noexcept
{
    constexpr float cPi = 3.14159265f;
    float turn = std::atan2(acAt.x - apActor->position.x, acAt.y - apActor->position.y) - apActor->rotation.z;
    while (turn > cPi)
        turn -= 2.f * cPi;
    while (turn < -cPi)
        turn += 2.f * cPi;
    return turn;
}

template <class T> void ForEachNear(const T& acCallback) noexcept
{
    acCallback(static_cast<Actor*>(PlayerCharacter::Get()));
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor->baseForm && !pActor->IsDisabled())
            acCallback(pActor);
    }
}

float ToNearestPlayer(const NiPoint3& acAt) noexcept
{
    float nearest = Flat(PlayerCharacter::Get()->position, acAt);
    const auto cView = World::Get().view<FormIdComponent, PlayerComponent>();
    for (const auto entity : cView)
    {
        if (const Actor* pOther = Cast<Actor>(TESForm::GetById(cView.get<FormIdComponent>(entity).Id)))
            nearest = std::min(nearest, Flat(pOther->position, acAt));
    }
    return nearest;
}

const LocalComponent* FindOwn(World& aWorld, uint32_t aFormId) noexcept
{
    const auto cView = aWorld.view<FormIdComponent, LocalComponent>();
    for (const auto entity : cView)
    {
        if (cView.get<FormIdComponent>(entity).Id == aFormId)
            return &cView.get<LocalComponent>(entity);
    }
    return nullptr;
}

// Of anybody the server knows, whoever's game runs them
uint32_t FindForm(World& aWorld, uint32_t aServerId) noexcept
{
    for (const auto entity : aWorld.view<FormIdComponent, RemoteComponent>())
    {
        if (aWorld.get<RemoteComponent>(entity).Id == aServerId)
            return aWorld.get<FormIdComponent>(entity).Id;
    }
    for (const auto entity : aWorld.view<FormIdComponent, LocalComponent>())
    {
        if (aWorld.get<LocalComponent>(entity).Id == aServerId)
            return aWorld.get<FormIdComponent>(entity).Id;
    }
    return 0;
}

// 1 to 4 one-handed, 5 and 6 two-handed, 7 a bow, 12 a crossbow
int32_t HoldsOf(Actor* apActor) noexcept
{
    PAPYRUS_FUNCTION(int32_t, Actor, GetEquippedItemType, int32_t);
    return s_pGetEquippedItemType(apActor, 1);
}
int Dice(int aSides) noexcept
{
    static std::minstd_rand s_random{std::random_device{}()};
    return std::uniform_int_distribution<int>(0, aSides - 1)(s_random);
}
// Through the game's own entrance, that's where the other players hear of it. ActorMediator::PerformAction goes past it
bool Act(Actor* apActor, uint32_t aAction) noexcept
{
    auto* pAction = Cast<BGSAction>(TESForm::GetById(aAction));
    if (!pAction)
        return false;
    TESActionData action(2, apActor, pAction, nullptr);
    using TPerform = uint8_t(ActorMediator*, TESActionData*);
    POINTER_SKYRIMSE(TPerform, s_perform, 38949);
    return s_perform.Get()(ActorMediator::Get(), &action) != 0;
}

// Keeps the weapon in the hand without a fight
void SetAlert(Actor* apActor, bool aIsAlert) noexcept
{
    PAPYRUS_FUNCTION(void, Actor, SetAlert, bool);
    s_pSetAlert(apActor, aIsAlert);
}

bool Sees(Actor* apActor, Actor* apOther) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, HasLOS, TESObjectREFR*);
    return s_pHasLOS(apActor, apOther);
}
} // namespace

// A blow from close by finds the horse: from the ground Skyrim's reach and aim get no further. So whoever swings at the horse of an enemy
// hits the one who sits on it (29/12: "I can't damage enemies on horseback"). Shots are decided in MeetsRider.
Actor* RiderService::StruckInstead(Actor* apHorse, void* apHit) noexcept
{
    struct Blow // 1.7.104: the start of a HitData
    {
        uint8_t Pad0[0x18];
        uint32_t Aggressor, Target, Source; // the source is an arrow
    };
    static_assert(offsetof(Blow, Target) == 0x1C && offsetof(Blow, Source) == 0x20);

    Blow* const pBlow = static_cast<Blow*>(apHit);
    if (!apHorse || !pBlow || !apHorse->IsMount() || pBlow->Source || !pBlow->Aggressor)
        return nullptr;
    Actor* const pBy = Cast<Actor>(TESObjectREFR::GetByHandle(pBlow->Aggressor));
    if (!pBy)
        return nullptr;

    uint32_t handle{};
    Actor* const pRider = RiderOf(apHorse, handle);
    if (!pRider || pRider == pBy || pRider->GetExtension()->IsPlayer() || pRider->IsDead() || (!IsHostileTo(pRider, pBy) && !IsMeant(pRider, pBy)))
        return nullptr;
    pBlow->Target = handle;
    spdlog::info("Riders: a blow by {:X} at the horse {:X} goes to the rider {:X}", pBy->formID, apHorse->formID, pRider->formID);
    return pRider;
}
RiderService::RiderService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&RiderService::OnUpdate>(this);
    m_mountConnection = aDispatcher.sink<NotifyMount>().connect<&RiderService::OnNotifyMount>(this);
    m_removedConnection = aDispatcher.sink<ActorRemovedEvent>().connect<&RiderService::OnActorRemoved>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&RiderService::OnDisconnected>(this);
}

bool RiderService::StaysUp(const Actor* apActor) noexcept
{
    if (!apActor)
        return false;
    {
        std::scoped_lock _(s_lock);
        if (!s_up.count(apActor->formID))
            return false;
    }
    return IsOnMount(apActor) && !const_cast<Actor*>(apActor)->IsDead();
}

bool RiderService::IsGettingOn(const Actor* apActor) noexcept
{
    {
        std::scoped_lock _(s_lock);
        if (!s_up.count(apActor->formID))
            return false;
    }
    return !IsOnMount(apActor);
}
bool RiderService::IsRidingPast(uint32_t aFormId) noexcept
{
    if (s_way == Way::kFight)
        return false;
    std::scoped_lock _(s_lock);
    return s_up.count(aFormId) != 0;
}

bool RiderService::IsCircling(uint32_t aFormId) noexcept
{
    std::scoped_lock _(s_lock);
    return s_circling.count(aFormId) != 0;
}

void RiderService::SetWay(Way aWay) noexcept
{
    s_way = aWay;
}

void RiderService::Remember() noexcept
{
    std::scoped_lock _(s_lock);
    s_up.clear();
    for (const auto& [formId, rider] : m_riders)
        s_up.insert(formId);
    std::erase_if(s_circling, [](uint32_t aFormId) { return !s_up.count(aFormId); });
    std::erase_if(s_preys, [](const auto& acOne) { return !s_up.count(acOne.first); });
}

void RiderService::Pair(uint32_t aRiderId, uint32_t aHorseId) noexcept
{
    const auto cNow = Clock::now();
    m_loose.erase(aHorseId);
    Rider rider{};
    rider.HorseId = aHorseId;
    rider.Since = rider.MovedAt = cNow;
    m_riders.insert_or_assign(aRiderId, rider);
    Remember();
}

void RiderService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    m_loose.erase(acEvent.FormId);
    if (const auto it = m_riders.find(acEvent.FormId); it != m_riders.end())
    {
        m_loose[it->second.HorseId] = Clock::now();
        m_riders.erase(it);
        Remember();
    }
}

void RiderService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_riders.clear();
    m_loose.clear();
    Remember();
}

// ---- Between the games -----------------------------------------------------------------------------------------------------

void RiderService::Tell(uint32_t aRiderId, uint32_t aHorseId, uint8_t aKind) noexcept
{
    const LocalComponent* pRider = FindOwn(m_world, aRiderId);
    if (!pRider || !m_transport.IsOnline())
        return;
    MountRequest request{};
    request.Kind = aKind;
    request.RiderId = pRider->Id;
    request.RiderOwnershipEpoch = pRider->OwnershipEpoch;
    if (aKind == MountRequest::kRides)
    {
        const LocalComponent* pHorse = FindOwn(m_world, aHorseId);
        if (!pHorse)
            return;
        request.MountId = pHorse->Id;
        request.MountOwnershipEpoch = pHorse->OwnershipEpoch;
    }
    m_transport.Send(request);
}

void RiderService::OnNotifyMount(const NotifyMount& acMessage) noexcept
{
    if (acMessage.Kind == MountRequest::kGetsOn)
        return; // one of the game's own, see CharacterService
    const uint32_t cRiderId = FindForm(m_world, acMessage.RiderId);
    if (!cRiderId || FindOwn(m_world, cRiderId)) // not here yet, it comes again. Or this game knows better
        return;
    const auto it = m_riders.find(cRiderId);
    if (acMessage.Kind == MountRequest::kGotOff)
    {
        if (it != m_riders.end())
            GetOff(cRiderId, "their game says so");
        return;
    }
    const uint32_t cHorseId = FindForm(m_world, acMessage.MountId);
    if (cHorseId && (it == m_riders.end() || it->second.HorseId != cHorseId))
        Pair(cRiderId, cHorseId);
}

void RiderService::GetOff(uint32_t aRiderId, const char* acpWhy) noexcept
{
    const auto it = m_riders.find(aRiderId);
    if (it == m_riders.end())
        return;
    const Rider cRider = it->second;
    const auto cNow = Clock::now();
    spdlog::info("Riders: {:X} gets off {:X} after {} s, {}. {} swings", aRiderId, cRider.HorseId, std::chrono::duration_cast<std::chrono::seconds>(cNow - cRider.Since).count(), acpWhy, cRider.Swings);
    Tell(aRiderId, cRider.HorseId, MountRequest::kGotOff);
    m_riders.erase(it);
    m_loose[cRider.HorseId] = cNow;
    Remember();
    Actor* pRider = Cast<Actor>(TESForm::GetById(aRiderId));
    if (!pRider || pRider->IsDead() || !pRider->GetNiNode())
        return;
    if (cRider.PreyId)
        NpcTalkService::StopRiding(pRider);
    if (cRider.IsCircling)
    {
        SetAlert(pRider, false);
        m_world.ctx().at<BattleService>().SetLed(pRider, false);
        KeepsOut(pRider, false);
    }
    if (IsOnMount(pRider))
        RealDismount(pRider);
}

// ---- Four times a second ---------------------------------------------------------------------------------------------------

void RiderService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    TurnBodies(static_cast<float>(acEvent.Delta));
    const auto cNow = Clock::now();
    static Clock::time_point s_nextLook;
    if (cNow > s_nextLook)
    {
        s_nextLook = cNow + 100ms;
        LookWhoRides();
    }
    if (cNow < m_nextStep || (m_riders.empty() && m_loose.empty()))
        return;
    m_nextStep = cNow + kStep;
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;
    // Nobody gets on while the game stands still, for a moment or behind an open map
    static Clock::time_point s_lastStep = cNow;
    const auto cSinceThen = cNow - std::exchange(s_lastStep, cNow);
    const UI* pUI = UI::Get();
    const bool cIsPaused = pUI && pUI->IsGamePaused();
    for (auto& [formId, rider] : m_riders)
    {
        if (!cIsPaused && cSinceThen <= kFrozen)
            break;
        for (Clock::time_point* pSince : {&rider.Since, &rider.MovedAt, &rider.SwungAt})
            *pSince = std::min(cNow, *pSince + cSinceThen);
    }
    if (cIsPaused)
        return;

    std::vector<std::pair<uint32_t, const char*>> done;
    for (auto& [formId, rider] : m_riders)
    {
        Actor* pRider = Cast<Actor>(TESForm::GetById(formId));
        Actor* pHorse = Cast<Actor>(TESForm::GetById(rider.HorseId));
        const char* cpWhy = nullptr;
        if (!pRider || pRider->IsDead())
            cpWhy = "dead";
        else if (!pHorse || pHorse->IsDead())
            cpWhy = "the horse is dead";
        else if (pHorse->IsDeleted())
            cpWhy = "the horse is gone";
        else if (IsTorn(rider, pRider, pHorse, cNow))
            cpWhy = "the horse went on alone";
        else if (pRider->GetNiNode() && pHorse->GetNiNode())
            cpWhy = Ride(rider, pRider, pHorse, FindOwn(m_world, formId) != nullptr, cNow);
        else
            rider.Since = rider.MovedAt = cNow; // the time to get on begins when both are there
        if (cpWhy)
            done.emplace_back(formId, cpWhy);
    }
    for (const auto& [formId, cpWhy] : done)
        GetOff(formId, cpWhy);
    ClearHorses(cNow);
}

// The horse ran out of the loaded map, or somebody put its rider somewhere else
bool RiderService::IsTorn(Rider& aRider, Actor* apRider, Actor* apHorse, Clock::time_point aNow) noexcept
{
    if (!apRider->GetNiNode() || !IsOnMount(apRider) || (apHorse->GetNiNode() && Flat(apRider->position, apHorse->position) < kTorn))
    {
        aRider.TornSince = {};
        return false;
    }
    if (aRider.TornSince == Clock::time_point{})
        aRider.TornSince = aNow;
    return aNow - aRider.TornSince > kTornFor;
}

const char* RiderService::Ride(Rider& aRider, Actor* apRider, Actor* apHorse, bool aIsOwn, Clock::time_point aNow) noexcept
{
    const bool cWasUp = std::exchange(aRider.IsUp, IsOnMount(apRider));
    if (!aRider.IsUp)
    {
        if (!aIsOwn) // sits already in the game it comes from
        {
            if (aNow >= aRider.NextTry)
            {
                aRider.NextTry = aNow + kTryAgain;
                ++aRider.Tries;
                spdlog::info("Riders: {:X} is put on {:X}, {}. try: {}", apRider->formID, aRider.HorseId, aRider.Tries, PutInSaddle(apRider, apHorse));
                aRider.IsLoose = true;
            }
            return nullptr;
        }
        if (aNow - aRider.Since > kGetsOnIn)
            return aRider.NextTold == Clock::time_point{} ? "couldn't get on" : "was thrown off";
        // A fight takes them away from the horse, and asking somebody again who's halfway up makes the game get them down
        if (apRider->IsInCombat())
        {
            apRider->StopCombat();
            aRider.NextTry = std::min(aRider.NextTry, aNow + 1s);
        }
        if (apRider->actorState.IsInFurniture())
            return nullptr;
        if (aNow >= aRider.NextTry && aRider.Tries < kAtOnce)
        {
            aRider.NextTry = aNow + 1s;
            ++aRider.Tries;
            const bool cSits = aRider.IsLoose = PutInSaddle(apRider, apHorse);
            spdlog::info("Riders: {:X} is put on {:X}, {}. try: {}", apRider->formID, aRider.HorseId, aRider.Tries, cSits);
            return nullptr;
        }
        if (aNow >= aRider.NextTry && Flat(apRider->position, apHorse->position) < kBeside)
        {
            aRider.NextTry = aNow + (aRider.Tries > 4 ? 30s : kTryAgain);
            ++aRider.Tries;
            const bool cStarts = apRider->InitiateMountPackage(apHorse);
            spdlog::info("Riders: {:X} gets on {:X}, {}. try: {}", apRider->formID, aRider.HorseId, aRider.Tries, cStarts);
        }
        return nullptr;
    }
    if (!cWasUp)
    {
        spdlog::info("Riders: {:X} is up on {:X}, own {}", apRider->formID, aRider.HorseId, aIsOwn);
        aRider.MovedAt = aRider.SwungAt = aNow;
        aRider.Tries = 0;
        aRider.NextTry = aNow;
    }
    if (aRider.IsLoose && aNow >= aRider.NextTry)
    {
        aRider.NextTry = aNow + 500ms;
        aRider.IsLoose = !TieToHorse(apRider);
        if (!aRider.IsLoose || ++aRider.Tries == 6)
            spdlog::info("Riders: {:X} is tied to {:X}: {}", apRider->formID, aRider.HorseId, !aRider.IsLoose);
    }
    // A bow or a blade that comes into the hand can put the body back on foot. Whoever sits doesn't take this
    const uint32_t cWeapon = apRider->actorState.GetWeaponState(); // 1 and 2: on its way into the hand. Sitting down would stop that
    if (cWeapon != 1 && cWeapon != 2)
        aRider.DrawsSince = {};
    else if (aRider.DrawsSince == Clock::time_point{})
        aRider.DrawsSince = aNow;
    const bool cDraws = aRider.DrawsSince != Clock::time_point{} && aNow - aRider.DrawsSince < kDraws;
    if (!aRider.IsLoose && !cDraws && aNow >= aRider.NextSit)
    {
        aRider.NextSit = aNow + 500ms;
        BSFixedString sits("HorseEnterInstant");
        if (apRider->SendAnimationEvent(&sits))
        {
            ++aRider.Sits;
            spdlog::info("Riders: {:X} stood on {:X} and sits down, {}. time", apRider->formID, aRider.HorseId, aRider.Sits);
        }
    }
    // The body can still hold the blade from before while the game waits for the bow to come out. With empty hands the draw begins again
    if (cWeapon == 1 && !cDraws)
    {
        aRider.DrawsSince = aNow;
        BSFixedString away("UnequipNoAnim");
        spdlog::info("Riders: {:X} waits for the weapon, once more with empty hands: {}", apRider->formID, apRider->SendAnimationEvent(&away));
    }
    if (!aIsOwn)
    {
        if (aRider.IsCircling) // they went on in another game
            SetCircling(aRider, apRider, nullptr, aNow);
        return nullptr;
    }

    if (aNow >= aRider.NextTold)
    {
        aRider.NextTold = aNow + (FindOwn(m_world, aRider.HorseId) ? kTellAgain : 1s); // the server doesn't know the horse at first
        Tell(apRider->formID, aRider.HorseId, MountRequest::kRides);
    }
    Fight(aRider, apRider, aNow);

    if (std::hypot(apRider->position.x - aRider.LastX, apRider->position.y - aRider.LastY) > kAStep)
    {
        aRider.LastX = apRider->position.x;
        aRider.LastY = apRider->position.y;
        aRider.MovedAt = aNow;
    }
    if (aRider.CrowdedSince != Clock::time_point{} && aNow - aRider.CrowdedSince > kCrowdedFor)
    {
        if (TESForm* pSword = SwordOf(apRider))
            EquipManager::Get()->Equip(apRider, pSword, nullptr, 1, DefaultObjectManager::Get().rightEquipSlot, false, true, false, false);
        return "too many around the horse, on with the sword";
    }
    if (apRider->IsInCombat() && aNow - aRider.MovedAt > kStands && aNow - aRider.SwungAt > kFoughtLately)
        return "gets nowhere";
    return nullptr;
}

// The game's own fighting leaves archers standing far off, or takes them right up to the enemy. So whoever has a bow in the hand rides
// around the one they fight. Only where they can't get on, the game takes over for a while
bool RiderService::Circles(Rider& aRider, Actor* apRider, Clock::time_point aNow) noexcept
{
    Actor* pTarget = aRider.IsCircling ? Cast<Actor>(TESForm::GetById(aRider.PreyId)) : apRider->IsInCombat() ? apRider->GetCombatTarget() : nullptr;
    const float cAway = pTarget ? Flat(pTarget->position, apRider->position) : 0.f;
    const int32_t cHolds = HoldsOf(apRider);
    bool circles = s_way == Way::kFight && (cHolds == 7 || cHolds == 12 || aRider.IsCharging) && aNow >= aRider.NextCircle && pTarget && !pTarget->IsDead() && (aRider.IsCircling || !pTarget->actorState.IsBleedingOut()) && cAway < kCirclesFrom;
    if (!circles || aRider.IsCircling || apRider->actorState.IsWeaponDrawn())
        aRider.DrawsBy = {};
    else // the game's own fight is the best at getting the bow into the hand, so that comes first
    {
        if (aRider.DrawsBy == Clock::time_point{})
            aRider.DrawsBy = aNow + kDrawsFirst;
        circles = aNow >= aRider.DrawsBy;
    }
    if (circles && !aRider.IsCircling)
    {
        size_t seat = 0;
        while (std::any_of(m_riders.begin(), m_riders.end(), [&](const auto& acOne) { return acOne.second.IsCircling && acOne.second.Spot / 2 == seat; }))
            ++seat;
        circles = seat < BattleService::kSpots / 2;
        aRider.Spot = seat * 2;
    }
    if (circles && aRider.IsCircling && aNow - aRider.MovedAt > kGivesUp)
    {
        aRider.NextCircle = aNow + kCirclesAgain;
        circles = false;
    }
    if (circles != aRider.IsCircling)
    {
        spdlog::info("Riders: {:X} {}, holds {}, target {:X} {:.0f} away", apRider->formID, circles ? "begins to circle" : "stops circling", cHolds, pTarget ? pTarget->formID : 0, cAway);
        SetCircling(aRider, apRider, circles ? pTarget : nullptr, aNow);
    }
    return circles;
}

void RiderService::SetCircling(Rider& aRider, Actor* apRider, const Actor* apTarget, Clock::time_point aNow) noexcept
{
    if (!apTarget && aRider.IsCharging)
        EndCharge(aRider, apRider, aNow);
    if (apTarget)
        aRider.NextCharge = aNow + std::chrono::milliseconds(kChargeFirst + Dice(kChargeMore));
    aRider.IsCircling = apTarget != nullptr;
    aRider.PreyId = apTarget ? apTarget->formID : 0;
    if (apTarget)
    {
        aRider.GoesLeft = Dice(2) != 0;
        aRider.MovedAt = aNow;
        aRider.NextPlace = {};
        aRider.NextHunt = aNow + 2s;
    }
    SetAlert(apRider, aRider.IsCircling);
    m_world.ctx().at<BattleService>().SetLed(apRider, aRider.IsCircling);
    KeepsOut(apRider, aRider.IsCircling);
    std::scoped_lock _(s_lock);
    if (aRider.IsCircling)
        s_circling.insert(apRider->formID);
    else
        s_circling.erase(apRider->formID);
}

void RiderService::RideAround(Rider& aRider, Actor* apRider, Actor* apTarget, Clock::time_point aNow) noexcept
{
    KeepsOut(apRider, true);
    const bool cStands = aNow - aRider.MovedAt > kTurnsBack && aNow >= aRider.NextSide;
    if (cStands)
    {
        aRider.GoesLeft = !aRider.GoesLeft;
        aRider.NextSide = aNow + kTurnsBack;
    }
    const float cToPlace = std::hypot(aRider.PlaceX - apRider->position.x, aRider.PlaceY - apRider->position.y);
    const float cGone = std::abs(std::hypot(aRider.PlaceX - apTarget->position.x, aRider.PlaceY - apTarget->position.y) - kRound);
    if (!cStands && aNow < aRider.NextPlace && cToPlace > kAlmostThere && cGone < kHasGone)
        return;
    aRider.NextPlace = aNow + kPlaceLasts;
    const float cAt = std::atan2(apRider->position.y - apTarget->position.y, apRider->position.x - apTarget->position.x) + (aRider.GoesLeft ? kNextPlace : -kNextPlace);
    NiPoint3 place{};
    place.x = aRider.PlaceX = apTarget->position.x + kRound * std::cos(cAt);
    place.y = aRider.PlaceY = apTarget->position.y + kRound * std::sin(cAt);
    place.z = (apRider->position.z + apTarget->position.z) / 2.f;
    aRider.Spot ^= 1;
    m_world.ctx().at<BattleService>().LeadTo(apRider, aRider.Spot, place);
    KeepsOut(apRider, true); // a new package
}

bool RiderService::Charge(Rider& aRider, Actor* apRider, Actor* apTarget, Clock::time_point aNow) noexcept
{
    const float cAway = Flat(apTarget->position, apRider->position);
    if (!aRider.IsCharging)
    {
        if (aNow < aRider.NextCharge || cAway < kChargeFrom || cAway > kChargeTo || apTarget->actorState.IsBleedingOut() || apRider->actorState.GetAttackState() != 0 ||
            std::abs(apTarget->position.z - apRider->position.z) > 300.f)
            return false;
        TESForm* pSword = SwordOf(apRider);
        TESForm* pBow = apRider->GetEquippedWeapon(0);
        if (!pBow || pBow == pSword)
            pBow = apRider->GetEquippedWeapon(1);
        if (!pSword || !pBow || pBow == pSword)
            return false;
        aRider.BowId = pBow->formID;
        aRider.IsCharging = true;
        aRider.WasClose = false;
        aRider.ChargeBest = cAway;
        aRider.ChargeEnds = aNow + kChargeLasts;
        aRider.NextPlace = {};
        aRider.NextSwing = aNow;
        EquipManager::Get()->Equip(apRider, pSword, nullptr, 1, DefaultObjectManager::Get().rightEquipSlot, false, true, false, false);
        spdlog::info("Riders: {:X} charges {:X} from {:.0f}", apRider->formID, apTarget->formID, cAway);
    }
    aRider.WasClose = aRider.WasClose || cAway < kSwingEarly;
    aRider.ChargeBest = std::min(aRider.ChargeBest, cAway);
    // Past them, or the way there leads somewhere else
    if (apTarget->IsDead() || aNow > aRider.ChargeEnds || cAway > aRider.ChargeBest + 400.f)
    {
        EndCharge(aRider, apRider, aNow);
        return false;
    }
    KeepsOut(apRider, true);
    if (aNow >= aRider.NextPlace)
    {
        // Once close they keep going to the same place, which lies beyond the enemy
        aRider.NextPlace = cAway < 500.f ? aRider.ChargeEnds : aNow + kPlaceLasts; // a new place every second and the horse never gets going
        const float cFar = std::max(cAway, 200.f);
        const float cX = (apTarget->position.x - apRider->position.x) / cFar, cY = (apTarget->position.y - apRider->position.y) / cFar;
        const float cBeside = kPassBeside * (cFar + kRideOn) / cFar * (aRider.GoesLeft ? 1.f : -1.f);
        NiPoint3 place{};
        place.x = aRider.PlaceX = apTarget->position.x + cX * kRideOn - cY * cBeside;
        place.y = aRider.PlaceY = apTarget->position.y + cY * kRideOn + cX * cBeside;
        place.z = apTarget->position.z;
        aRider.Spot ^= 1;
        m_world.ctx().at<BattleService>().LeadTo(apRider, aRider.Spot, place);
        KeepsOut(apRider, true); // a new package
    }
    return true;
}

void RiderService::EndCharge(Rider& aRider, Actor* apRider, Clock::time_point aNow) noexcept
{
    aRider.IsCharging = false;
    aRider.NextCharge = aNow + std::chrono::milliseconds(kChargeEvery + Dice(kChargeMore));
    aRider.NextShot = aNow + 1500ms;
    aRider.NextPlace = {};
    if (TESForm* pBow = TESForm::GetById(aRider.BowId))
        EquipManager::Get()->Equip(apRider, pBow, nullptr, 1, DefaultObjectManager::Get().rightEquipSlot, false, true, false, false);
    spdlog::info("Riders: {:X} rode past, back to the bow", apRider->formID);
}
// To the enemy while the bow is drawn. The game only does that in a fight of its own
void RiderService::TurnBodies(float aSeconds) noexcept
{
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(void, ObjectReference, SetAnimationVariableFloat, BSFixedString*, float);
    for (auto& [formId, rider] : m_riders)
    {
        if (!rider.IsCircling && rider.BodyTurn == 0.f && rider.BodyTilt == 0.f)
            continue;
        Actor* pRider = Cast<Actor>(TESForm::GetById(formId));
        if (!pRider || !pRider->GetNiNode() || pRider->IsDead())
            continue;
        const Actor* pTarget = rider.IsCircling && pRider->actorState.GetAttackState() != 0 ? Cast<Actor>(TESForm::GetById(rider.PreyId)) : nullptr;
        const float cSide = pTarget ? SideOf(pRider, pTarget->position) : 0.f;
        const bool cTurns = pTarget && std::abs(cSide) <= kShootsRound;
        const float cTilt = cTurns ? std::atan2(pTarget->position.z - pRider->position.z, std::max(Flat(pTarget->position, pRider->position), 1.f)) : 0.f, cMost = kBodyTurns * aSeconds;
        rider.BodyTurn += std::clamp((cTurns ? -cSide : 0.f) - rider.BodyTurn, -cMost, cMost);
        rider.BodyTilt += std::clamp(cTilt - rider.BodyTilt, -cMost, cMost);
        BSFixedString turn("AimHeadingCurrent"), tilt("AimPitchCurrent");
        s_pSetAnimationVariableFloat(pRider, &turn, rider.BodyTurn);
        s_pSetAnimationVariableFloat(pRider, &tilt, rider.BodyTilt);
    }
}

void RiderService::Fight(Rider& aRider, Actor* apRider, Clock::time_point aNow) noexcept
{
    const bool cCircles = Circles(aRider, apRider, aNow);
    const Way cWay = cCircles ? Way::kHunt : s_way.load();
    const bool cIsFighting = apRider->IsInCombat();
    if (cWay != Way::kFight && cIsFighting)
        apRider->StopCombat();

    // Whoever is beside them, and with kHunt the one to go for
    Actor *pBeside = nullptr, *pPrey = nullptr;
    float beside = aRider.IsCharging ? kSwingEarly : kReach, prey = kSees;
    const bool cLooks = cWay == Way::kHunt && !aRider.IsCharging && aNow >= aRider.NextHunt;
    const Actor* pTarget = cWay == Way::kFight && cIsFighting ? apRider->GetCombatTarget() : nullptr;
    const float cHeight = aRider.IsCharging ? kHeight + 90.f : kHeight; // from the saddle, on uneven ground
    int crowd = 0;
    ForEachNear([&](Actor* apOther) {
        if (apOther == apRider || apOther->formID == aRider.HorseId || apOther->IsMount() || apOther->IsDead())
            return;
        const float cAway = Flat(apOther->position, apRider->position), cAbove = std::abs(apOther->position.z - apRider->position.z);
        crowd += cAway < kCrowd && cAbove < kCrowd && crowd < kCrowdMen && IsHostileTo(apRider, apOther);
        if (cAway >= (cLooks ? prey : beside) || cAbove > (cAway < kReach ? cHeight : 500.f) || !((cCircles && apOther->formID == aRider.PreyId) || IsHostileTo(apRider, apOther)))
            return;
        if (cLooks && !apOther->actorState.IsBleedingOut()) // some can't die, no arrow helps there
        {
            prey = cAway;
            pPrey = apOther;
        }
        if (cAway < beside && cAbove <= cHeight && std::abs(SideOf(apRider, apOther->position)) < kBehind)
        {
            beside = apOther == pTarget || (aRider.IsCharging && apOther->formID == aRider.PreyId) ? 0.f : cAway;
            pBeside = apOther;
        }
    });

    if (crowd < kCrowdMen || aRider.IsCharging)
        aRider.CrowdedSince = {};
    else if (aRider.CrowdedSince == Clock::time_point{})
        aRider.CrowdedSince = aNow;
    if (cLooks)
    {
        aRider.NextHunt = aNow + 2s;
        const Actor* pBefore = cCircles ? Cast<Actor>(TESForm::GetById(aRider.PreyId)) : nullptr;
        aRider.PreyId = pPrey ? pPrey->formID : pBefore && !pBefore->actorState.IsBleedingOut() ? pBefore->formID : 0;
    }
    if (cWay == Way::kHunt)
    {
        if (Actor* pGoesFor = Cast<Actor>(TESForm::GetById(aRider.PreyId)); pGoesFor && !pGoesFor->IsDead())
        {
            if (!cCircles)
                NpcTalkService::RideTo(apRider, pGoesFor);
            else if (!Charge(aRider, apRider, pGoesFor, aNow))
                RideAround(aRider, apRider, pGoesFor, aNow);
        }
        else if (std::exchange(aRider.PreyId, 0))
            NpcTalkService::StopRiding(apRider);
    }

    if (!pBeside && !cIsFighting && !aRider.PreyId)
        return;
    if (!apRider->actorState.IsWeaponDrawn())
    {
        if (aNow >= aRider.NextDraw)
        {
            aRider.NextDraw = aNow + 3s;
            apRider->SetWeaponDrawn(true);
        }
        return;
    }
    if (const int32_t cHolds = HoldsOf(apRider); cHolds == 7 || cHolds == 12)
    {
        if (!aRider.IsCharging) // then the sword is on its way into the hand
            Shoot(aRider, apRider, cWay == Way::kFight ? apRider->GetCombatTarget() : Cast<Actor>(TESForm::GetById(aRider.PreyId)), aNow);
        return;
    }
    if (!pBeside || aNow < aRider.NextSwing || apRider->actorState.GetAttackState() != 0)
        return;
    aRider.NextSwing = aNow + std::chrono::milliseconds(kSwingEvery + Dice(kSwingMore));
    const float cSide = SideOf(apRider, pBeside->position);
    const bool cSwings = Act(apRider, cSide >= 0.f ? kRightAttack : kLeftAttack);
    if (cSwings)
    {
        ++aRider.Swings;
        aRider.SwungAt = aNow;
    }
    else if (aRider.IsCharging) // the arm was still busy, and they're past in a moment
        aRider.NextSwing = aNow;
    spdlog::info("Riders: {:X} swings at {:X}, {:.0f} away, {:.0f} degrees round, health {:.0f}: {}", apRider->formID, pBeside->formID, Flat(pBeside->position, apRider->position), cSide * 57.3f, pBeside->GetActorValue(ActorValueInfo::kHealth), cSwings);
}

// Draws, holds for a moment and lets go, whichever side the enemy is on
void RiderService::Shoot(Rider& aRider, Actor* apRider, Actor* apTarget, Clock::time_point aNow) noexcept
{
    const bool cHasTarget = apTarget && !apTarget->IsDead();
    if (cHasTarget)
    {
        std::scoped_lock _(s_lock);
        Prey& prey = s_preys[apRider->formID];
        const float cSeconds = std::chrono::duration<float>(aNow - prey.At).count();
        const bool cIsNew = prey.FormId != apTarget->formID || cSeconds > 2.f || cSeconds <= 0.f;
        prey = {apTarget->formID, apTarget->position.x, apTarget->position.y, cIsNew ? 0.f : (apTarget->position.x - prey.X) / cSeconds, cIsNew ? 0.f : (apTarget->position.y - prey.Y) / cSeconds, aNow};
    }
    const uint32_t cState = apRider->actorState.GetAttackState(); // 8 draws, 9 has the arrow on the string, 10 has drawn, 11 and more lets go
    const bool cCanHit = cHasTarget && Flat(apRider->position, apTarget->position) <= kShootsTo && std::abs(SideOf(apRider, apTarget->position)) <= kShootsRound;
    if (cState == 0)
    {
        aRider.LetsGoAt = {};
        if (aNow < aRider.NextShot || !cCanHit || !Sees(apRider, apTarget))
            return;
        aRider.NextShot = aNow + 1s; // or it didn't work
        if (Act(apRider, kRightAttack))
            aRider.LetsGoAt = aNow + std::chrono::milliseconds(kHoldsFor + Dice(kHoldsMore));
        else
            spdlog::info("Riders: {:X} can't draw", apRider->formID);
        return;
    }
    if (cState > 10)
    {
        aRider.LetsGoAt = {};
        return;
    }
    // The game draws for them as well, but then it waits for an aim that nobody has on a horse
    if (aRider.LetsGoAt == Clock::time_point{})
        aRider.LetsGoAt = aNow + std::chrono::milliseconds(kHoldsFor + Dice(kHoldsMore));
    if (aNow < aRider.LetsGoAt || cState != 10 || !cCanHit || !Sees(apRider, apTarget))
        return;
    const bool cShoots = Act(apRider, kRightRelease);
    aRider.LetsGoAt = {};
    aRider.NextShot = aNow + std::chrono::milliseconds(kNextShot + Dice(kNextShotMore));
    if (cShoots)
    {
        ++aRider.Shots;
        aRider.SwungAt = aNow;
    }
    spdlog::info("Riders: {:X} shoots at {:X}, {:.0f} away, {:.0f} degrees round, state {}: {}", apRider->formID, apTarget ? apTarget->formID : 0, apTarget ? Flat(apTarget->position, apRider->position) : 0.f,
                 apTarget ? SideOf(apRider, apTarget->position) * 57.3f : 0.f, cState, cShoots);
}

bool RiderService::Aim(const Actor* apRider, const NiPoint3& acFrom, float& arHeading, float& arPitch) noexcept
{
    Prey prey;
    {
        std::scoped_lock _(s_lock);
        const auto it = s_preys.find(apRider->formID);
        if (it == s_preys.end() || !s_up.count(apRider->formID) || Clock::now() - it->second.At > 2s)
            return false;
        prey = it->second;
    }
    const Actor* pTarget = Cast<Actor>(TESForm::GetById(prey.FormId));
    if (!pTarget || !IsOnMount(apRider) || Flat(acFrom, apRider->position) > 300.f)
        return false;
    const float cSeconds = Flat(acFrom, pTarget->position) / kArrowSpeed;
    NiPoint3 to = pTarget->position;
    to.x += prey.SpeedX * cSeconds;
    to.y += prey.SpeedY * cSeconds;
    to.z += kChest + kArrowDrop * cSeconds * cSeconds;
    const float cSpread = kSpreadWorst + (kSpreadBest - kSpreadWorst) * std::min<int>(apRider->GetLevel(), 40) / 40.f;
    arHeading = std::atan2(to.x - acFrom.x, to.y - acFrom.y) + cSpread * (Dice(201) - 100) / 100.f;
    if (arHeading < 0.f)
        arHeading += 6.2831853f;
    arPitch = -std::atan2(to.z - acFrom.z, Flat(acFrom, to)) + cSpread * (Dice(201) - 100) / 200.f;
    return true;
}

// They were only made for their rider. Whoever's game runs a horse takes it away, best when nobody looks
void RiderService::ClearHorses(Clock::time_point aNow) noexcept
{
    std::erase_if(m_loose, [&](const auto& acLoose) {
        const auto& [formId, since] = acLoose;
        const Actor* pHorse = Cast<Actor>(TESForm::GetById(formId));
        if (!pHorse)
            return true;
        if (aNow - since < kLooseUnseen || (aNow - since < kLooseStays && ToNearestPlayer(pHorse->position) < kUnseen) || !FindOwn(m_world, formId))
            return false;
        CharacterService::DeleteTempActor(formId);
        return true;
    });
}

std::string RiderService::Report() noexcept
{
    const auto cNow = Clock::now();
    std::string text = fmt::format("way {}, {} riders, {} loose horses, kept in the saddle {} times\n", static_cast<int>(s_way.load()), m_riders.size(), m_loose.size(), s_kept.load());
    for (const auto& [formId, rider] : m_riders)
    {
        Actor* pRider = Cast<Actor>(TESForm::GetById(formId));
        const Actor* pHorse = Cast<Actor>(TESForm::GetById(rider.HorseId));
        if (!pRider || !pHorse)
            continue;
        const Actor* pTarget = rider.PreyId ? Cast<Actor>(TESForm::GetById(rider.PreyId)) : pRider->IsInCombat() ? pRider->GetCombatTarget() : nullptr;
        text += fmt::format("{:08X} on {:08X}{}{}{}{} at {:.0f} {:.0f} {:.0f}, horse {:.0f} away, stood {:.0f} s, target {:X} {:.0f} away, health {:.0f}, horse's {:.0f}, {} swings, {} shots, sat down again {} times\n", formId, rider.HorseId, FindOwn(m_world, formId) ? " own" : "", rider.IsUp ? " up" : " on foot",
                            rider.IsCircling ? " circles" : pRider->IsInCombat() ? " fights" : "", pRider->actorState.IsWeaponDrawn() ? fmt::format(" drawn {} state {}", HoldsOf(pRider), static_cast<int>(pRider->actorState.GetAttackState())) : "", pRider->position.x, pRider->position.y, pRider->position.z, Flat(pRider->position, pHorse->position), std::chrono::duration<float>(cNow - rider.MovedAt).count(), pTarget ? pTarget->formID : 0,
                            pTarget ? Flat(pTarget->position, pRider->position) : 0.f, pRider->GetActorValue(ActorValueInfo::kHealth), const_cast<Actor*>(pHorse)->GetActorValue(ActorValueInfo::kHealth), rider.Swings, rider.Shots, rider.Sits);
    }
    return text;
}
