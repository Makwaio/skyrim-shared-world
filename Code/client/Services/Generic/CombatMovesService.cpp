#include <TiltedOnlinePCH.h>

#include <Services/CombatMovesService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>
#include <Services/SpecialAttackService.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyDodge.h>
#include <Messages/RequestDodge.h>

#include <AI/AIProcess.h>
#include <Forms/BGSAction.h>
#include <Forms/SpellItem.h>
#include <Forms/TESIdleForm.h>
#include <Games/ActorExtension.h>
#include <Games/Animation/ActorMediator.h>
#include <Games/Animation/TESActionData.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Magic/ActorMagicCaster.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <atomic>
#include <cmath>
#include <mutex>
#include <unordered_map>

extern std::atomic<uint32_t> g_attackButtons; // PlayerControls.cpp
namespace
{
using Clock = std::chrono::steady_clock;
using Way = RequestDodge::Way;

constexpr float kDodgeStamina = 20.f;
constexpr auto kUntouchable = 450ms;
constexpr auto kNextDodge = 1s;                // the longest of the three moves takes 0.9 s
constexpr float kFar = 170.f, kSeconds = 0.3f; // a push on top of the player's own steps, with spells in the hands it's all there is
constexpr float kIsForward = 0.4f;             // more than this is a sprint
constexpr float kTap = 0.2f;                   // seconds, held longer it stays a sprint

constexpr float kLeastBetweenCasts = 0.5f, kMostBetweenCasts = 3.f; // seconds, the time the spell takes to charge
constexpr uint32_t kBothHands = 0x13F45;                            // an equip slot

const char* const kMoves[] = {"DodgeLeft", "DodgeRight", "DodgeBack"}; // by RequestDodge::Way

// The same for NPCs, with whatever they hold: the first ones come with the animation files of our mod pack
constexpr const char* kNpcMoves[][2] = {{"TgDodgeLeft", "DodgeLeft"}, {"TgDodgeRight", "DodgeRight"}, {"TgDodgeBack", "DodgeBack"}};
static_assert(std::size(kMoves) == Way::kFlip && std::size(kNpcMoves) == Way::kFlip);

// The first one comes with later versions of the animation files, the other one is the roll in them that's there since the NPCs dodge
const char* const kFlips[] = {"TgFlip", "TgDodgeForward"};
// 29/12: "a backflip animation for when you're moving backwards and double jump". Skyrim's roll, played from its end. It has no
// way out of its own, so it is ended from here
const char* const kBackFlip = "TgBackFlip";
constexpr auto kBackTurns = 950ms;
// 29/12: "side ways jumping animations. Maybe like a cartwheel". Ours, ended from here like the backflip
const char* const kSideFlips[] = {"TgSideFlipLeft", "TgSideFlipRight"}; // by RequestDodge::Way, from kSideLeft
constexpr float kJumpHeight = 76.f; // the game's own, fJumpHeightMin
constexpr auto kKeyIsUp = 400ms;     // nothing heard of a key for so long: a menu took the moment when it was let go
constexpr auto kRises = 480ms;
constexpr auto kFlipLasts = 5s;
constexpr float kFlipsBefore = 200.f; // so far below the highest point, about 3 m, it's no jump anymore. Nobody saves themselves from a cliff with it

// The blow out of a dodge
constexpr auto kDashBlow = 750ms;                         // so long after the key the attack still belongs to the dodge
constexpr float kQuick = 1.35f;                           // times the weapon's own speed, a sword's swipe meets after 0.37 s
constexpr auto kSwipeLasts = 700ms, kSmashLasts = 1200ms; // at most, until then a held button begins nothing
constexpr auto kBegins = 200ms, kSpeedStays = 1500ms;
const char* const kArmSpeeds[] = {"weaponSpeedMult", "leftWeaponSpeedMult"};

// The game's own actions, and the types of GetEquippedItemType
constexpr uint32_t kRightAttack = 0x13005, kLeftAttack = 0x13004, kDualAttack = 0x50C96;
constexpr uint32_t kRightPower = 0x13383, kLeftPower = 0x2E2F6, kDualPower = 0x2E2F7;
constexpr int32_t kFist = 0, kMace = 4, kGreatsword = 5, kAxe = 6;

struct Movement
{
    const char* cpEvent; // one that the attack data of the races know, or it would do no damage
    uint32_t Idle;
};
// The sideways power attack is the game's wide slash. Without stamina the usual swing
constexpr Movement kSlash{"attackPowerStartRight", 0x19B24}, kLeftSlash{"attackPowerStartRightLeftHand", 0xE3F38};
constexpr Movement kQuickSwing{"attackStart", 0x13215}, kLeftQuickSwing{"attackStartLeftHand", 0xBACC3};
constexpr Movement kPunch{"AttackStartH2HRight", 0x870D6}, kLeftPunch{"AttackStartH2HLeft", 0x870D5};


// An attack pressed so shortly before the jump was meant for the jump. No swing has met anything by then
constexpr auto kSwingBefore = 220ms;
constexpr auto kOffGround = 180ms, kGivesUp = 700ms, kJumpsWithin = 300ms;
constexpr auto kHeldBackMost = 600ms; // the game makes the charged blow after 0.3 s of the button

std::atomic<Clock::rep> s_dashBlowUntil{};
std::atomic<Clock::rep> s_untouchableUntil{};
std::mutex s_npcLock;
std::unordered_map<uint32_t, Clock::time_point> s_untouchableNpcs; // until when

// An NPC's blow out of the front flip throws a player down. They strike half a second after it began and are down after another
constexpr auto kFlipBlow = 1800ms;
constexpr float kThrows = 4.f; // as in PushActorAway
std::unordered_map<uint32_t, Clock::time_point> s_flippedNpcs; // when, also in other games. The lock above

struct ButtonEvent
{
    uint8_t pad0[0x28];
    float Value; // 0 when it's let go
    float HeldFor;
};
static_assert(offsetof(ButtonEvent, HeldFor) == 0x2C);

// PlayerControlsData. The keys of this frame come one after the other, only the last frame's move is complete
struct MoveInput
{
    float Side, Ahead;
    float Look[2];
    float LastSide, LastAhead;
};
static_assert(offsetof(MoveInput, LastSide) == 0x10);

// 1.7.104: a bhkCharacterController on its way through the air
struct Flight
{
    enum States : uint32_t
    {
        kOnGround,
        kJumps,
        kInAir
    };

    uint8_t pad0[0x200];
    uint32_t State;
    uint8_t pad204[0x218 - 0x204];
    uint32_t Flags;
    uint8_t pad21C[0x240 - 0x21C];
    float HighestPoint; // the damage of the fall counts from there
};
static_assert(offsetof(Flight, Flags) == 0x218 && offsetof(Flight, HighestPoint) == 0x240);
constexpr uint32_t kHasGround = 0x700; // of the flags

// 1.7.104: SprintHandler::ProcessButton, JumpHandler::ProcessButton, the function behind the eight hotkeys, and where a blow or an arrow arrives
using TSprintKey = void(void*, const ButtonEvent*, const MoveInput*);
using TUseHotkey = bool(uint8_t, void*);
using TTakeHit = void(Actor*, void*);
TSprintKey* RealSprintKey = nullptr;
TSprintKey* RealJumpKey = nullptr;
TUseHotkey* RealUseHotkey = nullptr;
TTakeHit* RealTakeHit = nullptr;

struct JumpKey
{
    void* pHandler;
    ButtonEvent Event;
    const MoveInput* pMove;
};
JumpKey s_lastJump{}; // the one that came in a swing

void HookSprintKey(void* apThis, const ButtonEvent* apEvent, const MoveInput* apMove)
{
    if (apEvent && apEvent->Value != 0.f && SpecialAttackService::IsHeld())
        return;
    if (apEvent && apMove && apEvent->Value != 0.f && apEvent->HeldFor == 0.f && World::Get().ctx().at<CombatMovesService>().OnSprintKey(apMove->LastSide, apMove->LastAhead))
        return;
    RealSprintKey(apThis, apEvent, apMove);
    if (apEvent && apMove && apEvent->Value == 0.f && apEvent->HeldFor > 0.f && apEvent->HeldFor < kTap)
        World::Get().ctx().at<CombatMovesService>().OnSprintTap(apMove->LastSide, apMove->LastAhead);
}

void HookJumpKey(void* apThis, const ButtonEvent* apEvent, const MoveInput* apMove)
{
    // The game brings the first moment of one press twice, the second time when they're off the ground already
    static bool s_isDown = false;
    static Clock::time_point s_heard{};
    if (apEvent)
    {
        const auto cNow = Clock::now();
        const bool cIsDown = apEvent->Value != 0.f;
        const bool cIsNew = cIsDown && apEvent->HeldFor == 0.f && (!s_isDown || cNow - s_heard > kKeyIsUp);
        s_isDown = cIsDown;
        s_heard = cNow;
        if (cIsDown && SpecialAttackService::IsHeld())
            return;
        if (cIsNew)
        {
            if (World::Get().ctx().at<CombatMovesService>().OnJumpInSwing())
                s_lastJump = {apThis, *apEvent, apMove};
            World::Get().ctx().at<CombatMovesService>().OnJumpKey(apMove ? apMove->LastSide : 0.f, apMove ? apMove->LastAhead : 0.f);
        }
    }
    RealJumpKey(apThis, apEvent, apMove);
}

bool HookUseHotkey(uint8_t aSlot, void* apHand)
{
    return World::Get().ctx().at<CombatMovesService>().OnHotkey(aSlot) || RealUseHotkey(aSlot, apHand);
}

// 1.7.104: what a blow is made of, as far as it's needed here
struct Hit
{
    uint8_t pad0[0x18];
    uint32_t hAggressor;
    uint8_t pad1C[0x5C - 0x1C];
    float Blocked; // which part of it
};
static_assert(offsetof(Hit, hAggressor) == 0x18 && offsetof(Hit, Blocked) == 0x5C);

// Once for each flip. 0: it's no such blow
uint32_t StruckOutOfFlip(const Hit* apHit) noexcept
{
    const TESObjectREFR* pBy = apHit && apHit->hAggressor ? TESObjectREFR::GetByHandle(apHit->hAggressor) : nullptr;
    if (!pBy)
        return 0;
    std::scoped_lock _(s_npcLock);
    const auto cIt = s_flippedNpcs.find(pBy->formID);
    if (cIt == s_flippedNpcs.end())
        return 0;
    const auto cSince = Clock::now() - cIt->second;
    s_flippedNpcs.erase(cIt);
    spdlog::info("Fall: {:X} strikes this player {} ms after the flip, blocked {:.2f}", pBy->formID, std::chrono::duration_cast<std::chrono::milliseconds>(cSince).count(), apHit->Blocked);
    return cSince < kFlipBlow && apHit->Blocked <= 0.f ? pBy->formID : 0;
}

void HookTakeHit(Actor* apActor, void* apHit)
{
    // Whoever swings at an enemy's horse means the one on it, and couldn't reach them
    if (Actor* pRider = RiderService::StruckInstead(apActor, apHit))
        apActor = pRider;
    // No damage, no stagger, no push and no sound
    if (CombatMovesService::IsUntouchable(apActor))
    {
        spdlog::info("Dodge: a hit went past");
        return;
    }
    SpecialAttackService::Weigh(apActor, apHit);
    const uint32_t cThrownBy = apActor && apActor == PlayerCharacter::Get() ? StruckOutOfFlip(static_cast<const Hit*>(apHit)) : 0;
    const float cHealth = cThrownBy ? apActor->GetActorValue(ActorValueInfo::kHealth) : 0.f;
    RealTakeHit(apActor, apHit);
    // Only if it did hurt: not in god mode, nor a blow that was meant for somebody else
    if (cThrownBy && apActor->GetActorValue(ActorValueInfo::kHealth) < cHealth)
        World::Get().ctx().at<CombatMovesService>().OnThrown(cThrownBy);
}

TiltedPhoques::Initializer s_combatMovesHooks(
    []()
    {
        POINTER_SKYRIMSE(TSprintKey, s_sprintKey, 42432);
        POINTER_SKYRIMSE(TSprintKey, s_jumpKey, 42423);
        POINTER_SKYRIMSE(TUseHotkey, s_useHotkey, 51543);
        POINTER_SKYRIMSE(TTakeHit, s_takeHit, 38586);
        RealSprintKey = s_sprintKey.Get();
        RealJumpKey = s_jumpKey.Get();
        RealUseHotkey = s_useHotkey.Get();
        RealTakeHit = s_takeHit.Get();
        TP_HOOK(&RealSprintKey, HookSprintKey);
        TP_HOOK(&RealJumpKey, HookJumpKey);
        TP_HOOK(&RealUseHotkey, HookUseHotkey);
        TP_HOOK(&RealTakeHit, HookTakeHit);
    });

template <class... TArgs> bool Is(const char* acpType, const char* acpName, const Actor* apActor, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    return pFunction && PapyrusFunction<bool, Actor, TArgs...>(pFunction)(apActor, std::move(aArgs)...);
}

bool IsMoving(const Actor* apActor, const char* acpVariable) noexcept
{
    BSFixedString name(acpVariable);
    return Is("ObjectReference", "GetAnimationVariableBool", apActor, &name);
}

bool IsFree(PlayerCharacter* apPlayer) noexcept
{
    const auto& cState = apPlayer->actorState;
    return apPlayer->GetNiNode() && !apPlayer->IsDead() && !cState.IsInFurniture() && !cState.IsKnockedDown() && !cState.IsBleedingOut() && !Is("Actor", "IsOnMount", apPlayer) && !cState.IsSwimming() &&
           !Is("Actor", "IsInKillMove", apPlayer) && !IsMoving(apPlayer, "IsStaggering");
}

// 0 the left hand, 1 the right one
int32_t Holds(const Actor* apActor, int32_t aHand) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "GetEquippedItemType");
    return pFunction ? PapyrusFunction<int32_t, Actor, int32_t>(pFunction)(apActor, aHand) : -1;
}

// The button of that attack is still down, and the hand holds something to strike with
bool HoldsDown(const Actor* apActor, uint32_t aAction) noexcept
{
    const uint32_t cBits = aAction == kDualAttack ? 3 : aAction == kLeftAttack ? 2 : 1;
    if (!(g_attackButtons.load(std::memory_order_relaxed) & cBits))
        return false;
    const int32_t cHeld = Holds(apActor, aAction == kLeftAttack ? 0 : 1);
    return cHeld >= kFist && cHeld <= kAxe;
}
bool IsBlade(int32_t aType) noexcept
{
    return aType > kFist && aType <= kMace;
}

// The bar on the screen blinks, as it does when there's too little for a sprint
void Blink(uint32_t aActorValue) noexcept
{
    using TBlink = void(uint32_t);
    POINTER_SKYRIMSE(TBlink, s_blink, 52845);
    s_blink.Get()(aActorValue);
}

void Spend(PlayerCharacter* apPlayer, uint32_t aActorValue, float aAmount) noexcept
{
    apPlayer->actorValueOwner.ForceCurrent(ActorValueOwner::ForceMode::DAMAGE, aActorValue, -aAmount);
}

// The way a hard blow pushes its victim back, walls still stop it. It starts at the speed it's given and dies away evenly, so it needs
// twice the average speed for the distance
void Push(Actor* apActor, float aSide, float aAhead) noexcept
{
    using TPush = void(bhkCharacterController*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TPush, s_push, 78282);
    bhkCharacterController* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    if (!pController)
        return;
    const float cSin = std::sin(apActor->rotation.z), cCos = std::cos(apActor->rotation.z), cLong = std::sqrt(aSide * aSide + aAhead * aAhead);
    NiPoint3 way{};
    const float cSpeed = 2.f * kFar / kSeconds / cLong;
    way.x = (aSide * cCos + aAhead * cSin) * cSpeed;
    way.y = (aAhead * cCos - aSide * cSin) * cSpeed;
    s_push.Get()(pController, &way, kSeconds);
}

// Which move it was, null when their body has none
const char* NpcDodges(Actor* apActor, uint8_t aWay) noexcept
{
    for (const char* pName : kNpcMoves[aWay])
    {
        BSFixedString name(pName);
        if (!apActor->SendAnimationEvent(&name))
            continue;
        const auto cNow = Clock::now();
        std::scoped_lock _(s_npcLock);
        std::erase_if(s_untouchableNpcs, [&](const auto& acOne) { return acOne.second <= cNow; });
        s_untouchableNpcs[apActor->formID] = cNow + kUntouchable;
        return pName;
    }
    return nullptr;
}
void RememberFlip(const Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    std::scoped_lock _(s_npcLock);
    std::erase_if(s_flippedNpcs, [&](const auto& acOne) { return cNow - acOne.second > kFlipBlow; });
    s_flippedNpcs[apActor->formID] = cNow;
}

// Away from whoever it was. Nobody: they just drop
void ThrowDown(Actor* apActor, const Actor* apBy) noexcept
{
    const NiPoint3 cFrom = apBy ? apBy->position : apActor->position;
    apActor->currentProcess->KnockExplosion(apActor, &cFrom, apBy ? kThrows : 0.f);
}

Flight* FlightOf(const Actor* apActor) noexcept
{
    return reinterpret_cast<Flight*>(apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr);
}

// The movement alone, null when their body has none
const char* Flips(Actor* apActor, uint8_t aWay = Way::kFlip) noexcept
{
    if (const char* pOwn = aWay == Way::kBackFlip ? kBackFlip : aWay == Way::kSideLeft || aWay == Way::kSideRight ? kSideFlips[aWay - Way::kSideLeft] : nullptr)
    {
        BSFixedString name(pOwn);
        if (apActor->SendAnimationEvent(&name))
            return pOwn;
    }
    for (const char* pName : kFlips)
    {
        BSFixedString name(pName);
        if (apActor->SendAnimationEvent(&name))
            return pName;
    }
    return nullptr;
}

// As if there was ground under their feet
void JumpAgain(const Actor* apActor, Flight* apFlight, float aRisen = 0.f) noexcept
{
    using TJump = void(Flight*, float);
    using TGetScale = float(const Actor*);
    POINTER_SKYRIMSE(TJump, s_jump, 78262);
    POINTER_SKYRIMSE(TGetScale, s_getScale, 19664);
    s_jump.Get()(apFlight, std::max(kJumpHeight * s_getScale.Get()(apActor) - aRisen, 0.f));
    apFlight->State = Flight::kJumps;
}

TESForm* InSlot(uint8_t aSlot) noexcept
{
    using TInSlot = TESForm*(void*, uint8_t);
    POINTER_SKYRIMSE(void*, s_favorites, 403337);
    POINTER_SKYRIMSE(TInSlot, s_inSlot, 52008);
    void* pFavorites = *s_favorites.Get();
    return pFavorites && aSlot < 8 ? s_inSlot.Get()(pFavorites, aSlot) : nullptr;
}

// Not the ones that go on for as long as the key is held, nor those that need both hands or put a weapon into one
bool IsQuick(SpellItem* apSpell) noexcept
{
    const auto* pHands = reinterpret_cast<const TESForm*>(apSpell->equipType.unk4);
    return apSpell->unk6C[2] == MagicSystem::SpellType::SPELL && apSpell->eCastingType == MagicSystem::CastingType::FIRE_AND_FORGET && !(pHands && pHands->formID == kBothHands) && !apSpell->IsBoundWeaponSpell();
}
} // namespace

CombatMovesService::CombatMovesService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_dodgeConnection = aDispatcher.sink<NotifyDodge>().connect<&CombatMovesService::OnNotifyDodge>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&CombatMovesService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&CombatMovesService::OnDisconnected>(this);
}

bool CombatMovesService::IsUntouchable(const Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    if (apActor == PlayerCharacter::Get())
        return cNow.time_since_epoch().count() < s_untouchableUntil.load(std::memory_order_relaxed);
    std::scoped_lock _(s_npcLock);
    const auto cIt = apActor ? s_untouchableNpcs.find(apActor->formID) : s_untouchableNpcs.end();
    return cIt != s_untouchableNpcs.end() && cNow < cIt->second;
}

void CombatMovesService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    s_untouchableUntil = 0;
    s_dashBlowUntil = 0;
    m_hasStruck = true;
    m_strikeInAir = 0;
    m_heldBack = 0;
    std::scoped_lock _(s_npcLock);
    s_untouchableNpcs.clear();
    s_flippedNpcs.clear();
}

void CombatMovesService::OnThrown(uint32_t aByFormId) noexcept
{
    m_world.GetRunner().Queue(
        [this, aByFormId]()
        {
            PlayerCharacter* pPlayer = PlayerCharacter::Get();
            if (!m_world.GetServerSettings().DoubleJumpEnabled || !m_transport.IsOnline() || !pPlayer || !pPlayer->GetNiNode() || !pPlayer->currentProcess || pPlayer->IsDead() || pPlayer->GetActorValue(ActorValueInfo::kHealth) <= 0.f)
                return;
            const auto& cState = pPlayer->actorState;
            if (cState.IsKnockedDown() || cState.IsBleedingOut() || cState.IsInFurniture() || Is("Actor", "IsOnMount", pPlayer) || cState.IsSwimming() || Is("Actor", "IsInKillMove", pPlayer))
                return;
            const Actor* pBy = Cast<Actor>(TESForm::GetById(aByFormId));
            ThrowDown(pPlayer, pBy);
            m_strikeInAir = 0;
            m_heldBack = 0;
            RequestDodge request{};
            request.Where = Way::kFall;
            m_transport.Send(request);
            spdlog::info("Fall: {:X} throws this player off their feet", aByFormId);
        });
}

bool CombatMovesService::OnSprintKey(float aSide, float aAhead) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!m_world.GetServerSettings().DodgeEnabled || !m_transport.IsOnline() || !pPlayer || aAhead > kIsForward || (std::abs(aSide) < kIsForward && aAhead > -kIsForward))
        return false;
    // Not in the middle of a swing, a shot or a jump. With nothing out there's no animation, only the push
    if (!IsFree(pPlayer) || pPlayer->actorState.GetAttackState() || Is("Actor", "IsSneaking", pPlayer) || IsMoving(pPlayer, "bInJumpState"))
        return false;

    const auto cNow = Clock::now();
    if (cNow < m_nextDodge)
        return true;
    if (pPlayer->GetActorValue(ActorValueInfo::kStamina) <= 0.f)
    {
        Blink(ActorValueInfo::kStamina);
        return true;
    }
    m_nextDodge = cNow + kNextDodge;
    m_dashedAt = cNow;
    m_hasStruck = false;
    s_untouchableUntil = (cNow + kUntouchable).time_since_epoch().count();
    Spend(pPlayer, ActorValueInfo::kStamina, kDodgeStamina);

    RequestDodge request{};
    request.Where = std::abs(aSide) < std::abs(aAhead) ? Way::kBack : aSide < 0.f ? Way::kLeft : Way::kRight;
    BSFixedString move(kMoves[request.Where]);
    const bool cPlays = pPlayer->SendAnimationEvent(&move);
    Push(pPlayer, aSide, aAhead);
    spdlog::info("Dodge: {} ({:.2f} {:.2f}), animation {}, stamina left {:.0f}", kMoves[request.Where], aSide, aAhead, cPlays, pPlayer->GetActorValue(ActorValueInfo::kStamina));
    m_world.GetRunner().Queue([this, request]() { m_transport.Send(request); });
    return true;
}

void CombatMovesService::OnSprintTap(float aSide, float aAhead) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    if (!m_world.GetServerSettings().DodgeEnabled || !m_transport.IsOnline() || !pPlayer || aAhead <= kIsForward || cNow < m_nextDodge || SpecialAttackService::IsHeld())
        return;
    if (!IsFree(pPlayer) || pPlayer->actorState.GetAttackState() || Is("Actor", "IsSneaking", pPlayer) || IsMoving(pPlayer, "bInJumpState"))
        return;
    if (pPlayer->GetActorValue(ActorValueInfo::kStamina) <= 0.f)
    {
        Blink(ActorValueInfo::kStamina);
        return;
    }
    m_nextDodge = cNow + kNextDodge;
    m_dashedAt = cNow;
    m_hasStruck = false;
    s_untouchableUntil = (cNow + kUntouchable).time_since_epoch().count();
    Spend(pPlayer, ActorValueInfo::kStamina, kDodgeStamina);
    // Skyrim has no move for this one. The others see it as fast steps
    Push(pPlayer, aSide, aAhead);
    spdlog::info("Dodge: forward ({:.2f} {:.2f}), stamina left {:.0f}", aSide, aAhead, pPlayer->GetActorValue(ActorValueInfo::kStamina));
}

bool CombatMovesService::IsInDashAttack() noexcept
{
    return Clock::now().time_since_epoch().count() < s_dashBlowUntil.load(std::memory_order_relaxed);
}

CombatMovesService::Blow CombatMovesService::OnAction(TESActionData& arAction) noexcept
{
    const uint32_t cAction = arAction.action->formID;
    if (cAction == kRightPower || cAction == kLeftPower || cAction == kDualPower)
    {
        if (IsInDashAttack())
            return Blow::kNone;
        m_heldBack = 0; // the charged one takes the place of the blow that waited
        m_strikeInAir = 0;
        return Blow::kUsual;
    }
    if (cAction != kRightAttack && cAction != kLeftAttack && cAction != kDualAttack)
        return Blow::kUsual;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    const Flight* pFlight = FlightOf(pPlayer);
    const bool cIsOnGround = pFlight && pFlight->State == Flight::kOnGround && !pPlayer->actorState.GetAttackState();
    m_lastSwing = cIsOnGround ? cAction : 0;
    m_lastSwingAt = cNow;
    // The game begins the quick blow at once and cuts it off with the charged one when the button stays down. In the air that
    // looked broken, so the blow there waits until the button is let go or the charged one comes
    if (!m_isStriking && pFlight && (pFlight->State == Flight::kJumps || IsMoving(pPlayer, "bInJumpState")) && !pPlayer->actorState.GetAttackState() && !SpecialAttackService::IsHeld() && IsFree(pPlayer) && HoldsDown(pPlayer, cAction))
    {
        m_heldBack = cAction;
        m_heldBackAt = cNow;
        spdlog::info("Jump attack: waits for the button");
        return Blow::kNone;
    }
    if (m_hasStruck || cNow - m_dashedAt > kDashBlow || !m_world.GetServerSettings().DodgeEnabled || SpecialAttackService::IsHeld())
        return Blow::kUsual;
    // The push of the dodge lifts them off uneven ground for a moment, that's no jump and the usual attack would do nothing there
    const bool cHasJumped = !pFlight || pFlight->State == Flight::kJumps || IsMoving(pPlayer, "bInJumpState");
    if (cHasJumped || pPlayer->actorState.GetAttackState() || !pPlayer->actorState.IsWeaponFullyDrawn() || Is("Actor", "IsSneaking", pPlayer) || !IsFree(pPlayer))
    {
        spdlog::info("Dash attack: not now, jumped {}, attack {}, flags {:X} {:X}, free {}", cHasJumped, pPlayer->actorState.GetAttackState(), pPlayer->actorState.flags1, pPlayer->actorState.flags2, IsFree(pPlayer));
        return Blow::kUsual;
    }

    const int32_t cRight = Holds(pPlayer, 1), cLeft = Holds(pPlayer, 0);
    const Movement* pMovement = nullptr;
    if (cAction == kRightAttack)
    {
        const bool cIsStrong = pPlayer->GetActorValue(ActorValueInfo::kStamina) > 0.f;
        if (IsBlade(cRight) || cRight == kGreatsword || cRight == kAxe)
            pMovement = cIsStrong ? &kSlash : &kQuickSwing;
        else if (cRight == kFist)
            pMovement = &kPunch;
    }
    else if (cAction == kLeftAttack)
    {
        if (IsBlade(cLeft))
            pMovement = pPlayer->GetActorValue(ActorValueInfo::kStamina) > 0.f ? &kLeftSlash : &kLeftQuickSwing;
        else if (cLeft == kFist && cRight == kFist)
            pMovement = &kLeftPunch;
    }
    if (cAction == kDualAttack && IsBlade(cLeft) && IsBlade(cRight)) // both keys: the same slash with the right one
        pMovement = pPlayer->GetActorValue(ActorValueInfo::kStamina) > 0.f ? &kSlash : &kQuickSwing;
    if (!pMovement)
        return Blow::kUsual;

    // One for each dodge, and it belongs to the dodge: a jump doesn't call it off
    m_hasStruck = true;
    m_lastSwing = 0;
    m_strikesSince = cNow;
    s_dashBlowUntil = (cNow + (cRight == kFist ? kSwipeLasts : kSmashLasts)).time_since_epoch().count();
    Quicken(pPlayer);
    spdlog::info("Dash attack: {} {} ms after the dodge, hands {} {}", pMovement->cpEvent, std::chrono::duration_cast<std::chrono::milliseconds>(cNow - m_dashedAt).count(), cRight, cLeft);

    arAction.eventName = BSFixedString(pMovement->cpEvent);
    arAction.idleForm = Cast<TESIdleForm>(TESForm::GetById(pMovement->Idle));
    return Blow::kOutOfDash;
}

void CombatMovesService::OnRefused(TESActionData& arAction) noexcept
{
    spdlog::warn("Dash attack: the body doesn't take {}", arAction.eventName.AsAscii());
    arAction.eventName = BSFixedString("");
    arAction.targetEventName = BSFixedString("");
    arAction.idleForm = nullptr;
    s_dashBlowUntil = 0;
}

void CombatMovesService::Quicken(PlayerCharacter* apPlayer) noexcept
{
    for (size_t i = 0; i < std::size(kArmSpeeds); ++i)
    {
        BSFixedString name(kArmSpeeds[i]);
        float was = 0.f;
        if (m_speeds[i].Is != 0.f || !apPlayer->animationGraphHolder.GetVariableFloat(&name, &was) || was <= 0.f)
            continue;
        if (apPlayer->animationGraphHolder.SetVariableFloat(&name, was * kQuick))
            m_speeds[i] = {was, was * kQuick};
    }
}

void CombatMovesService::Slow(PlayerCharacter* apPlayer) noexcept
{
    for (size_t i = 0; i < std::size(kArmSpeeds); ++i)
    {
        BSFixedString name(kArmSpeeds[i]);
        float is = 0.f;
        // Another weapon in the hand has its own speed already
        if (m_speeds[i].Is != 0.f && apPlayer->animationGraphHolder.GetVariableFloat(&name, &is) && std::abs(is - m_speeds[i].Is) < 0.001f)
            apPlayer->animationGraphHolder.SetVariableFloat(&name, m_speeds[i].Was);
        m_speeds[i] = {};
    }
}

// The game lets nobody jump in a swing, and the body takes the end of it only when it is really in it
static void StopSwing(PlayerCharacter* apPlayer) noexcept
{
    static BSFixedString s_stop("attackStop");
    apPlayer->SendAnimationEvent(&s_stop);
    apPlayer->actorState.flags1 &= 0x0FFFFFFF;
}

bool CombatMovesService::OnJumpInSwing() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    if (!m_lastSwing || cNow - m_lastSwingAt > kSwingBefore || !m_world.GetServerSettings().DoubleJumpEnabled || !m_transport.IsOnline() || !pPlayer || !IsFree(pPlayer) || Is("Actor", "IsSneaking", pPlayer))
        return false;
    const Flight* pFlight = FlightOf(pPlayer);
    if (!pFlight || pFlight->State != Flight::kOnGround)
        return false;
    StopSwing(pPlayer);
    m_strikeInAir = m_lastSwing;
    m_strikeBy = cNow + kGivesUp;
    m_offGroundAt = {};
    m_lastSwing = 0;
    spdlog::info("Jump attack: the swing of {} ms ago waits for the jump", std::chrono::duration_cast<std::chrono::milliseconds>(cNow - m_lastSwingAt).count());
    return true;
}

void CombatMovesService::StrikeInAir(PlayerCharacter* apPlayer) noexcept
{
    const auto cNow = Clock::now();
    const Flight* pFlight = FlightOf(apPlayer);
    if (cNow > m_strikeBy || !pFlight || !IsFree(apPlayer))
    {
        m_strikeInAir = 0;
        return;
    }
    if (pFlight->State == Flight::kOnGround)
    {
        // The body is still letting go of the swing when the key comes, and the jump gets lost
        if (m_strikeBy - cNow <= kGivesUp - kJumpsWithin)
            return;
        StopSwing(apPlayer);
        RealJumpKey(s_lastJump.pHandler, &s_lastJump.Event, s_lastJump.pMove);
        return;
    }
    if (m_offGroundAt == Clock::time_point{})
        m_offGroundAt = cNow;
    if (cNow - m_offGroundAt < kOffGround)
        return;
    const uint32_t cAction = std::exchange(m_strikeInAir, 0);
    if (!apPlayer->actorState.GetAttackState())
        Strike(apPlayer, cAction);
}

void CombatMovesService::StrikeHeldBack(PlayerCharacter* apPlayer) noexcept
{
    if (HoldsDown(apPlayer, m_heldBack) && std::chrono::steady_clock::now() - m_heldBackAt < kHeldBackMost)
        return;
    const uint32_t cAction = std::exchange(m_heldBack, 0);
    if (!apPlayer->actorState.GetAttackState() && IsFree(apPlayer))
        Strike(apPlayer, cAction);
}

void CombatMovesService::Strike(PlayerCharacter* apPlayer, uint32_t aAction) noexcept
{
    auto* pAction = Cast<BGSAction>(TESForm::GetById(aAction));
    if (!pAction)
        return;
    TESActionData action(2, apPlayer, pAction, nullptr);
    // Through the game's own entrance, that's where the other players hear of it
    using TPerform = uint8_t(ActorMediator*, TESActionData*);
    POINTER_SKYRIMSE(TPerform, s_perform, 38949);
    m_isStriking = true;
    const bool cStrikes = s_perform.Get()(ActorMediator::Get(), &action) != 0;
    m_isStriking = false;
    spdlog::info("Jump attack: strikes in the air {}", cStrikes);
}

void CombatMovesService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (PlayerCharacter* pStriker = PlayerCharacter::Get(); pStriker && pStriker->GetNiNode())
    {
        if (m_strikeInAir)
            StrikeInAir(pStriker);
        if (m_heldBack)
            StrikeHeldBack(pStriker);
        const auto cFor = cNow - m_strikesSince;
        const bool cIsOver = cFor > kBegins && !pStriker->actorState.GetAttackState(); // at its end, or staggered
        if (cIsOver && IsInDashAttack())
            s_dashBlowUntil = 0;
        if ((m_speeds[0].Is != 0.f || m_speeds[1].Is != 0.f) && (cIsOver || cFor > kSpeedStays))
            Slow(pStriker);
    }
    std::erase_if(m_turnsBack, [&](const auto& acTurn) {
        if (cNow < acTurn.second)
            return false;
        // In the air the jump has ended it by then, and this would cut off whatever came after
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(acTurn.first)); pActor && pActor->GetNiNode() && !pActor->actorState.GetAttackState() && FlightOf(pActor) && FlightOf(pActor)->State == Flight::kOnGround)
        {
            BSFixedString out("TgDodgeOut");
            pActor->SendAnimationEvent(&out);
        }
        return true;
    });
    std::erase_if(m_flips, [&](const auto& acFlip) {
        Actor* pActor = Cast<Actor>(TESForm::GetById(acFlip.first));
        Flight* pFlight = pActor && pActor->GetNiNode() ? FlightOf(pActor) : nullptr;
        if (!pFlight || cNow - acFlip.second.At > kFlipLasts)
            return true;
        if (pFlight->State != Flight::kOnGround)
            return false;
        if (pFlight->Flags & kHasGround)
            return true;
        // The roll ends the jump they were in, a moment after it began and again near the top. They'd sink slowly from there
        JumpAgain(pActor, pFlight, cNow - acFlip.second.At < kRises ? pActor->position.z - acFlip.second.From : kJumpHeight * 2.f);
        return false;
    });
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!m_hasFlipped || (pPlayer && m_flips.count(pPlayer->formID)))
        return;
    const Flight* pFlight = pPlayer ? FlightOf(pPlayer) : nullptr;
    m_hasFlipped = pFlight && (pFlight->State == Flight::kJumps || pFlight->State == Flight::kInAir);
}

void CombatMovesService::OnJumpKey(float aSide, float aAhead) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (m_hasFlipped || !m_world.GetServerSettings().DoubleJumpEnabled || !m_transport.IsOnline() || !pPlayer || !pPlayer->GetNiNode())
        return;
    Flight* pFlight = FlightOf(pPlayer);
    if (!pFlight || pFlight->State != Flight::kInAir)
        return;
    const float cBelow = pFlight->HighestPoint - pPlayer->position.z;
    // A blow in the air ends the jump, but it can follow the flip
    if (cBelow > kFlipsBefore || !IsFree(pPlayer) || pPlayer->actorState.GetAttackState())
        return;
    const bool cSideways = std::abs(aSide) > std::abs(aAhead) && std::abs(aSide) > 0.5f;
    const uint8_t cWay = cSideways ? (aSide < 0.f ? Way::kSideLeft : Way::kSideRight) : aAhead < -0.5f ? Way::kBackFlip : Way::kFlip;
    const char* pMove = Flips(pPlayer, cWay);
    if (!pMove)
        return;
    const bool cOwn = pMove == kBackFlip || pMove == kSideFlips[0] || pMove == kSideFlips[1]; // none of them ends by itself
    if (cOwn)
        m_turnsBack[pPlayer->formID] = std::chrono::steady_clock::now() + kBackTurns;
    m_hasFlipped = true;
    JumpAgain(pPlayer, pFlight);
    m_flips[pPlayer->formID] = {std::chrono::steady_clock::now(), pPlayer->position.z};
    RequestDodge request{};
    request.Where = cOwn ? cWay : Way::kFlip;
    m_world.GetRunner().Queue([this, request]() { m_transport.Send(request); });
    spdlog::info("Flip: {} in the air, {:.0f} below the highest point", pMove, cBelow);
}

bool CombatMovesService::FlipAs(Actor* apActor, uint32_t aServerId) noexcept
{
    Flight* pFlight = FlightOf(apActor);
    if (!pFlight || pFlight->State != Flight::kInAir || !Flips(apActor))
        return false;
    JumpAgain(apActor, pFlight);
    m_flips[apActor->formID] = {std::chrono::steady_clock::now(), apActor->position.z};
    RememberFlip(apActor);
    RequestDodge request{};
    request.ActorId = aServerId;
    request.Where = Way::kFlip;
    m_transport.Send(request);
    return true;
}

const char* CombatMovesService::DodgeAs(Actor* apActor, uint32_t aServerId, uint8_t aWay) noexcept
{
    constexpr float kWays[][2] = {{-1.f, 0.f}, {1.f, 0.f}, {0.f, -1.f}};
    const char* pMove = aWay < std::size(kWays) ? NpcDodges(apActor, aWay) : nullptr;
    if (!pMove)
        return nullptr;
    Push(apActor, kWays[aWay][0], kWays[aWay][1]);
    RequestDodge request{};
    request.ActorId = aServerId;
    request.Where = aWay;
    m_transport.Send(request);
    return pMove;
}
void CombatMovesService::OnNotifyDodge(const NotifyDodge& acMessage) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ActorId);
    if (acMessage.Where >= Way::kWayMax || !pActor || !pActor->GetNiNode() || pActor->IsDead())
        return;
    if (acMessage.Where == Way::kFlip || acMessage.Where == Way::kBackFlip || acMessage.Where == Way::kSideLeft || acMessage.Where == Way::kSideRight)
    {
        const char* pMove = Flips(pActor, acMessage.Where); // how high they are comes with their steps
        if (pMove == kBackFlip || pMove == kSideFlips[0] || pMove == kSideFlips[1])
            m_turnsBack[pActor->formID] = std::chrono::steady_clock::now() + kBackTurns;
        if (!pActor->GetExtension()->IsPlayer())
            RememberFlip(pActor);
        spdlog::info("Flip: {:X} in another game, animation {}", pActor->formID, pMove ? pMove : "none");
        return;
    }
    if (acMessage.Where == Way::kFall)
    {
        if (!pActor->GetExtension()->IsPlayer() || !pActor->currentProcess || pActor->actorState.IsKnockedDown())
            return;
        // Whoever flipped last beside them
        uint32_t by = 0;
        {
            std::scoped_lock _(s_npcLock);
            Clock::time_point last{};
            for (const auto& [cFormId, cAt] : s_flippedNpcs)
            {
                if (cAt > last)
                {
                    last = cAt;
                    by = cFormId;
                }
            }
        }
        Actor* pBy = by ? Cast<Actor>(TESForm::GetById(by)) : nullptr;
        if (pBy && (!pBy->GetNiNode() || std::hypot(pBy->position.x - pActor->position.x, pBy->position.y - pActor->position.y) > 400.f))
            pBy = nullptr;
        ThrowDown(pActor, pBy);
        spdlog::info("Fall: {:X} is thrown down in another game, by {:X}", pActor->formID, pBy ? pBy->formID : 0);
        return;
    }
    if (!pActor->GetExtension()->IsPlayer())
    {
        // Untouchable here too: whether a blow meets an NPC is up to the game of whoever strikes
        const char* pMove = NpcDodges(pActor, acMessage.Where);
        spdlog::info("Dodge: NPC {:X} dodges, way {}, animation {}", pActor->formID, acMessage.Where, pMove ? pMove : "none");
        return;
    }
    BSFixedString move(kMoves[acMessage.Where]);
    const bool cPlays = pActor->SendAnimationEvent(&move);
    spdlog::info("Dodge: {:X} does {}, animation {}", pActor->formID, kMoves[acMessage.Where], cPlays);
}

bool CombatMovesService::OnHotkey(uint8_t aSlot) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!m_world.GetServerSettings().QuickCastEnabled || !m_transport.IsOnline() || !pPlayer)
        return false;
    TESForm* pForm = InSlot(aSlot);
    auto* pSpell = pForm ? Cast<SpellItem>(pForm) : nullptr;
    if (!pSpell || !IsQuick(pSpell) || !IsFree(pPlayer))
        return false;

    const auto cNow = Clock::now();
    if (cNow < m_nextCast)
        return true;
    auto* pCaster = static_cast<ActorMagicCaster*>(pPlayer->GetMagicCaster(MagicSystem::CastingSource::INSTANT));
    auto* pHand = pPlayer->GetMagicCaster(MagicSystem::CastingSource::RIGHT_HAND);
    if (!pCaster)
        return false;

    float strength = 1.f;
    auto reason = MagicSystem::CannotCastReason::NOCAST_OK;
    if (!(pCaster->CheckCast(pSpell, false, &strength, &reason, false) & 0xFF))
    {
        spdlog::info("Quick cast: {:X} can't be cast, reason {}", pSpell->formID, static_cast<int>(reason));
        if (reason == MagicSystem::CannotCastReason::NOCAST_MAGICKA)
            Blink(ActorValueInfo::kMagicka);
        return true;
    }

    using TCost = float(const MagicItem*, const Actor*);
    using TIsPaidByCast = bool(const MagicItem*, MagicSystem::CastingSource);
    using TCast = uint64_t(MagicCaster*, MagicItem*, bool, TESObjectREFR*, float, bool, float, Actor*);
    POINTER_SKYRIMSE(TCost, s_cost, 11321);
    POINTER_SKYRIMSE(TIsPaidByCast, s_isPaidByCast, 34613);
    const float cCost = s_cost.Get()(pSpell, pPlayer), cBefore = pPlayer->GetActorValue(ActorValueInfo::kMagicka);

    // It comes out of the right hand, not out of the feet
    NiNode* pNode = pCaster->pMagicNode;
    if (pHand)
        pCaster->pMagicNode = reinterpret_cast<NiNode*>(pHand->GetMagicNode());
    // MagicCaster.h leaves out the last one, who is to blame for it
    (*reinterpret_cast<TCast***>(pCaster))[1](pCaster, pSpell, false, nullptr, 1.f, false, 0.f, pPlayer);
    pCaster->pMagicNode = pNode;

    // Usually it's paid for while the hand charges, only spells without that are paid for by the cast
    if (cCost > 0.f && !s_isPaidByCast.Get()(pSpell, MagicSystem::CastingSource::INSTANT))
        Spend(pPlayer, ActorValueInfo::kMagicka, cCost);
    m_nextCast = cNow + std::chrono::milliseconds(static_cast<int>(std::clamp(pSpell->castTime, kLeastBetweenCasts, kMostBetweenCasts) * 1000.f));
    spdlog::info("Quick cast: slot {} {:X}, cost {:.0f}, magicka {:.0f} to {:.0f}, next in {:.1f} s", aSlot + 1, pSpell->formID, cCost, cBefore, pPlayer->GetActorValue(ActorValueInfo::kMagicka), std::chrono::duration<float>(m_nextCast - cNow).count());
    return true;
}
