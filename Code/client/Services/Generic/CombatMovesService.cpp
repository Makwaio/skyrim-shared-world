#include <TiltedOnlinePCH.h>

#include <Services/CombatMovesService.h>
#include <Services/BrawlService.h>
#include <Services/HitFeel.h>
#include <Services/GoreService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>
#include <Services/SpecialAttackService.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyDodge.h>
#include <Messages/RequestDodge.h>
#include <Services/MapHands.h>

#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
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
extern std::atomic<uint32_t> g_hotkeys;       // the same
namespace
{
using Clock = std::chrono::steady_clock;
using Way = RequestDodge::Way;

constexpr float kDodgeStamina = 20.f;
constexpr auto kUntouchable = 450ms;
constexpr auto kNextDodge = 1400ms;            // one dodge after the other is never faster than sprinting
constexpr float kFar = 170.f, kSeconds = 0.3f; // a push on top of the player's own steps, with spells in the hands it's all there is
constexpr float kIsForward = 0.4f;             // more than this is a sprint
constexpr float kTap = 0.2f;                   // seconds, held longer it stays a sprint

constexpr float kLeastBetweenCasts = 0.5f, kMostBetweenCasts = 3.f; // seconds, the time the spell takes to charge
constexpr float kLeastBetweenBig = 3.f, kMostBetweenBig = 8.f;     // spells for both hands: twice that time
constexpr auto kKeyArrives = 150ms;                                // the hotkey is used before its button is noted
constexpr uint32_t kBothHands = 0x13F45;                            // an equip slot

const char* const kMoves[] = {"DodgeLeft", "DodgeRight", "DodgeBack"}; // by RequestDodge::Way

// The same for NPCs, with whatever they hold: the first ones come with the animation files of our mod pack
constexpr const char* kNpcMoves[][2] = {{"TgDodgeLeft", "DodgeLeft"}, {"TgDodgeRight", "DodgeRight"}, {"TgDodgeBack", "DodgeBack"}};
static_assert(std::size(kMoves) == Way::kFlip && std::size(kNpcMoves) == Way::kFlip);

// The second jump, by RequestDodge::Way. 30/12: always a roll the way of the key that's held, and "if I let go of W the moment I double
// jump, I want the animation to be different", as in Jedi Academy. Movements of our own, ended from here because none of them has a way out.
// Null: that's no second jump
constexpr const char* InAir(uint8_t aWay) noexcept
{
    switch (aWay)
    {
    case Way::kFlip: return "TgFlip";
    case Way::kBackFlip: return "TgBackFlip";
    case Way::kSideLeft: return "TgSideFlipLeft";
    case Way::kSideRight: return "TgSideFlipRight";
    case Way::kLeapForward: return "TgLeapForward";
    case Way::kLeapBack: return "TgLeapBack";
    case Way::kLeapLeft: return "TgLeapLeft";
    case Way::kLeapRight: return "TgLeapRight";
    case Way::kLeapUp: return "TgLeapUp";
    default: return nullptr;
    }
}
const char* const kRoll = "TgDodgeForward"; // Skyrim's own, for a body whose animation files are older than ours
// Whoever wears the ring turns over in the dash, everybody else leaps forward
const char* DashOf(Actor* apActor) noexcept
{
    const Mod* pMod = apActor ? ModManager::Get()->GetByName("TogetherShinobi.esp") : nullptr;
    if (!pMod || !pMod->IsLoaded())
        return "TgDodgeForward"; // the usual dash, a ground leap
    const uint32_t cRing = pMod->GetFormId(0x800);
    const Inventory cHas = apActor->GetInventory([cRing](TESForm& aForm) { return aForm.formID == cRing; });
    const bool cWears = std::any_of(cHas.Entries.begin(), cHas.Entries.end(), [](const Inventory::Entry& acEntry) { return acEntry.IsWorn(); });
    return cWears ? "TgDash" : "TgDodgeForward";
}
constexpr auto kTurnLasts = 800ms, kLeapLasts = 1050ms;
constexpr uint32_t kFalls = 0x937F4; // the game's action, it shows them falling
std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_inTurn; // until when, under s_npcLock
constexpr float kFlies = 150.f, kMostlySide = 1.5f; // units a second, slower than that they leap straight up
constexpr auto kWaitsForAir = 400ms;                // a second press while the first jump still pushes off
constexpr float kJumpHeight = 76.f; // the game's own, fJumpHeightMin
constexpr auto kKeyIsUp = 400ms;     // nothing heard of a key for so long: a menu took the moment when it was let go
constexpr auto kRises = 480ms;
constexpr auto kFlipLasts = 5s;
constexpr float kFlipsBefore = 200.f; // so far below the highest point, about 3 m, it's no jump anymore. Nobody saves themselves from a cliff with it

// The blow out of a dodge
constexpr auto kDashBlow = 900ms;                         // so long after the key the attack still belongs to the dodge
constexpr float kQuick = 1.35f;                           // times the weapon's own speed, a sword's swipe meets after 0.37 s
constexpr auto kSwipeLasts = 700ms, kSmashLasts = 1200ms; // at most, until then a held button begins nothing
constexpr auto kBegins = 200ms, kSpeedStays = 1500ms;
const char* const kArmSpeeds[] = {"weaponSpeedMult", "leftWeaponSpeedMult"};
// The forward dash: winds up and holds them still, flies, lands. 30/12: "you cannot spam dash really quick to move around"
constexpr auto kWindUp = 65ms, kLands = 300ms, kDashLasts = 340ms; // kWindUp: the stand before the dash. kDashLasts: let go, the blend out ends the leap
constexpr float kDashFar = 230.f, kDashSeconds = 0.36f;
std::atomic<std::chrono::steady_clock::rep> s_rootedUntil{};
// Down after a second jump: the feet stay for a beat, then on. Standing, the crouch is cut sooner: once they idle, the cut is ignored
constexpr auto kPlants = 180ms, kRisesStanding = 120ms;
std::atomic<std::chrono::steady_clock::rep> s_plantedUntil{};
std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_landing;
// The leaping slash of a held attack in the air
constexpr float kSlashStamina = 30.f;
constexpr float kStepsAside = 60.f;                       // faster than this sideways or backwards: no leap down into the ground
constexpr auto kHeldLeaps = 200ms;                        // held so long in the air: the leap, not the quick blow
constexpr auto kSlashRises = 180ms, kSlashGivesUp = 2500ms; // until then the feet may still touch; no ground by then: over
constexpr auto kBites = 90ms, kSlashStands = 750ms;       // after the landing: the blade meets the ground; they're up again
constexpr float kSlashRise = 0.45f;                       // of the game's jump, on top
constexpr float kSlashSpeed = 340.f;                      // forward, units a second, while they fly
constexpr float kSlashGap = 70.f;                         // this close in front of somebody they stop going forward
constexpr float kSlashReach = 180.f, kSlashArc = 0.5f;    // 60 degrees to each side
constexpr float kSlashFactor = 2.f;                       // of the weapon's blow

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
constexpr auto kTurnsOver = 460ms, kKeepsTrying = 900ms; // nobody strikes upside down, and the body takes the blow only near the end of the turn

std::atomic<Clock::rep> s_dashBlowUntil{};
std::atomic<Clock::rep> s_untouchableUntil{};
std::mutex s_npcLock;
std::unordered_map<uint32_t, Clock::time_point> s_untouchableNpcs; // until when

// An NPC's blow out of the front flip throws a player down. They strike half a second after it began and are down after another
constexpr auto kFlipBlow = 1800ms;
constexpr float kThrows = 4.f; // as in PushActorAway
constexpr auto kStands = 3s;   // whoever got up is left standing by hammers for so long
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
const MoveInput* s_held{}; // the walking keys, as the game has them
struct SprintKey
{
    void* pHandler;
    ButtonEvent Event;
    const MoveInput* pMove;
    Clock::time_point Heard;
};
SprintKey s_sprint{}; // as the game last brought it
bool SprintJumpNow() noexcept;

void HookSprintKey(void* apThis, const ButtonEvent* apEvent, const MoveInput* apMove)
{
    if (apEvent && apMove)
        s_sprint = {apThis, *apEvent, apMove, Clock::now()};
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
        if (apMove)
            s_held = apMove;
        if (cIsDown && SpecialAttackService::IsHeld())
            return;
        static bool s_isOurs = false; // this press is a jump out of a sprint, started here
        if (cIsNew)
            s_isOurs = SprintJumpNow();
        if (s_isOurs)
        {
            s_isOurs = cIsDown;
            return;
        }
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
    BrawlService::Weigh(apActor, apHit);
    const uint32_t cThrownBy = apActor && apActor == PlayerCharacter::Get() ? StruckOutOfFlip(static_cast<const Hit*>(apHit)) : 0;
    const uint32_t cHammer = apActor && apActor == PlayerCharacter::Get() ? SpecialAttackService::ThrownBy(apHit) : 0;
    const float cHealth = cThrownBy || cHammer ? apActor->GetActorValue(ActorValueInfo::kHealth) : 0.f;
    const bool cWasDead = !apActor || apActor->IsDead();
    RealTakeHit(apActor, apHit);
    GoreService::OnBlow(apActor, apHit);
    HitFeel::OnBlow(apActor, apHit, cWasDead);
    // Only if it did hurt: not in god mode, nor a blow that was meant for somebody else
    if (cThrownBy && apActor->GetActorValue(ActorValueInfo::kHealth) < cHealth)
        World::Get().ctx().at<CombatMovesService>().OnThrown(cThrownBy);
    else if (cHammer && apActor->GetActorValue(ActorValueInfo::kHealth) < cHealth)
        World::Get().ctx().at<CombatMovesService>().OnThrown(cHammer, true);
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
// The weapon of a jumping blow meets the ground: the game's own sound and dust for what it is made of and what lies
// there. The boom and the shaking belong to the double jump slam alone
void Thud(Actor* apActor) noexcept
{
    const int32_t cType = apActor && apActor->GetNiNode() ? Holds(apActor, 1) : -1;
    if (cType <= kFist || cType > kAxe)
        return;
    PapyrusService& papyrus = World::Get().ctx().at<PapyrusService>();
    // The impact sets of the game's iron weapons: sword, dagger, war axe, mace, greatsword, battleaxe
    constexpr uint32_t kSets[] = {0x13CAC, 0x13CAC, 0x193B8, 0x193B7, 0x949D5, 0x36A5B};
    uint32_t set = kSets[cType - 1];
    if (cType == kAxe) // warhammers and mauls share their number with battleaxes
    {
        const void* pHeld = papyrus.Get("Actor", "GetEquippedWeapon");
        const void* pHas = papyrus.Get("Form", "HasKeyword");
        TESForm* pWeapon = pHeld ? PapyrusFunction<TESForm*, Actor, bool>(pHeld)(apActor, false) : nullptr;
        TESForm* pHammer = TESForm::GetById(0x6D930);
        if (pWeapon && pHas && pHammer && PapyrusFunction<bool, TESForm, TESForm*>(pHas)(pWeapon, pHammer))
            set = 0xE4CB0;
    }
    const void* pPlay = papyrus.Get("ObjectReference", "PlayImpactEffect");
    TESForm* pSet = TESForm::GetById(set);
    if (!pPlay || !pSet)
        return;
    const PapyrusFunction<bool, TESObjectREFR, TESForm*, BSFixedString*, float, float, float, float, bool, bool> cPlay(pPlay);
    // Straight down from the hand that holds it; from the head if the hand is already as low as the ground
    BSFixedString hand("WEAPON"), head("NPC Head [Head]");
    const bool cHeard = cPlay(apActor, pSet, &hand, 0.f, 0.f, -1.f, 256.f, false, false) || cPlay(apActor, pSet, &head, 0.f, 0.f, -1.f, 384.f, false, false);
    spdlog::info("Leap slash: {:X} strikes the ground, set {:X}: {}", apActor->formID, set, cHeard);
}
// The swing of a two-handed blade gets loud this long after it is set off, and the blade is fastest that long after the feet touch the
// ground: it is set off that long before they do
constexpr float kSwingLoud = 0.18f, kBladeDown = 0.08f;
std::chrono::steady_clock::time_point s_swungAt{};
// Another player's blade is about to meet the ground
std::vector<std::pair<uint32_t, std::chrono::steady_clock::time_point>> s_thuds;
// Still on the ground, but the jump just pressed is under way: the game takes a moment to push off
constexpr auto kPushesOff = 600ms;
std::chrono::steady_clock::time_point s_jumpPressed{};
bool IsTakingOff(const Actor* apActor) noexcept
{
    return std::chrono::steady_clock::now() - s_jumpPressed < kPushesOff && IsMoving(apActor, "bInJumpState");
}
// Nothing else has them: the landing may be cut short
bool CanRise(const Actor* apActor) noexcept
{
    return !apActor->IsDead() && !apActor->actorState.IsKnockedDown() && !apActor->actorState.IsBleedingOut() && !apActor->actorState.GetAttackState() && !IsMoving(apActor, "IsStaggering");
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
void Push(Actor* apActor, float aSide, float aAhead, float aFar = kFar, float aSeconds = kSeconds) noexcept
{
    using TPush = void(bhkCharacterController*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TPush, s_push, 78282);
    bhkCharacterController* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    if (!pController)
        return;
    const float cSin = std::sin(apActor->rotation.z), cCos = std::cos(apActor->rotation.z), cLong = std::sqrt(aSide * aSide + aAhead * aAhead);
    NiPoint3 way{};
    const float cSpeed = cLong > 0.f ? 2.f * aFar / aSeconds / cLong : 0.f; // no way: they stop
    way.x = (aSide * cCos + aAhead * cSin) * cSpeed;
    way.y = (aAhead * cCos - aSide * cSin) * cSpeed;
    if (apActor == PlayerCharacter::Get()) // the game only takes a stronger one than what still runs: the older one ends here
    {
        auto* pRuns = reinterpret_cast<uint8_t*>(pController);
        *reinterpret_cast<float*>(pRuns + 0x220) = 0.f;                      // how long it still goes on
        std::fill_n(reinterpret_cast<float*>(pRuns + 0xA0), 4, 0.f); // how it slows down
    }
    if (cSpeed > 0.f)
        s_push.Get()(pController, &way, aSeconds);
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
    for (const char* pName : {InAir(aWay), kRoll})
    {
        BSFixedString name(pName);
        if (apActor->SendAnimationEvent(&name))
            return pName;
    }
    return nullptr;
}

// Which second jump it is. The keys as they are at that moment, the speed in units a second
uint8_t WayInAir(const Actor* apActor, float aSide, float aAhead, const float (&acSpeed)[2]) noexcept
{
    if (std::max(std::abs(aSide), std::abs(aAhead)) > 0.5f)
        return std::abs(aSide) > std::abs(aAhead) ? (aSide < 0.f ? Way::kSideLeft : Way::kSideRight) : aAhead < 0.f ? Way::kBackFlip : Way::kFlip;
    const float cSin = std::sin(apActor->rotation.z), cCos = std::cos(apActor->rotation.z);
    const float cAhead = acSpeed[0] * cSin + acSpeed[1] * cCos, cSide = acSpeed[0] * cCos - acSpeed[1] * cSin;
    if (std::abs(cSide) > kFlies && std::abs(cSide) > std::abs(cAhead) * kMostlySide)
        return cSide < 0.f ? Way::kLeapLeft : Way::kLeapRight;
    return cAhead > kFlies ? Way::kLeapForward : cAhead < -kFlies ? Way::kLeapBack : Way::kLeapUp;
}

// Sideways or backwards as they look. Straight and slantwise ahead isn't, nor is standing still
bool GoesAside(const Actor* apActor, const float (&acSpeed)[2]) noexcept
{
    const float cSin = std::sin(apActor->rotation.z), cCos = std::cos(apActor->rotation.z);
    const float cAhead = acSpeed[0] * cSin + acSpeed[1] * cCos, cSide = acSpeed[0] * cCos - acSpeed[1] * cSin;
    return cAhead < -kStepsAside || (std::abs(cSide) > kStepsAside && std::abs(cSide) > cAhead * kMostlySide);
}

// When it's over. The game would show them falling before that
std::chrono::steady_clock::time_point TurnsUntil(const Actor* apActor, uint8_t aWay) noexcept
{
    const auto cUntil = std::chrono::steady_clock::now() + (aWay < Way::kLeapForward ? kTurnLasts : kLeapLasts);
    std::scoped_lock _(s_npcLock);
    s_inTurn[apActor->formID] = cUntil;
    return cUntil;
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

// "On the ground" with no ground below: something ended the jump in mid air, and they'd hang or sink slowly from there
void DropAgain(const Actor* apActor, Flight* apFlight) noexcept
{
    if (apFlight && apFlight->State == Flight::kOnGround && !(apFlight->Flags & kHasGround))
        JumpAgain(apActor, apFlight, kJumpHeight * 2.f); // StandsOnNothing: no more height, only the fall
}

// Nothing else carries a body forward in the air (a standing jump stays on its spot, the game's push only works on the ground),
// so the leap's own speed goes into the Havok body every frame. Walls still stop it
// Across the ground, in Havok's units. Null: no body of that kind
float* VelocityOf(PlayerCharacter* apPlayer) noexcept
{
    bhkCharacterController* pController = apPlayer->currentProcess ? apPlayer->currentProcess->GetCharController() : nullptr;
    if (!pController || !Cast<bhkCharProxyController>(pController))
        return nullptr;
    // bhkCharProxyController: its hkpCharacterProxy at 0x340, the velocity of that at 0x60, 69.99 units to one of Havok
    uint8_t* pProxy = *reinterpret_cast<uint8_t**>(reinterpret_cast<uint8_t*>(pController) + 0x340);
    return pProxy ? reinterpret_cast<float*>(pProxy + 0x60) : nullptr;
}

// A jump out of a sprint
constexpr auto kTakesOff = 300ms;       // off the ground by then, or the game refused the jump
constexpr auto kLongestJump = 6000ms;   // a fall longer than that isn't a jump any more
constexpr auto kRunsOnWithin = 1500ms;  // after the landing, for a blow out of the air to end first
constexpr auto kSprintHolds = 250ms;    // sprinting that long after the landing: it has taken
constexpr auto kResumesItself = 600ms;  // the game's sprint is a toggle, it comes back on its own by then
constexpr auto kKeepsSpeed = 700ms;     // the landing's own movement refuses the sprint for half a second
constexpr auto kBetweenPresses = 150ms, kHeardNow = 150ms;
constexpr float kSlowestSprint = 200.f, kFastestSprint = 900.f; // units a second

struct SprintJump
{
    Clock::time_point From{};    // none: no such jump
    Clock::time_point Landed{};  // none: not down yet
    Clock::time_point Pressed{}; // the last try to sprint on
    float Speed[2]{};            // units a second, the way they went
    bool WasInAir{};
};
SprintJump s_sprintJump;
float s_goes[2]{}; // the player's speed as of this frame
constexpr uint32_t kActionJump = 0x13006;

bool IsSprinting(const Actor* apActor) noexcept
{
    return (apActor->actorState.flags1 >> 8 & 1) != 0;
}

void Carry(PlayerCharacter* apPlayer, float aSpeed) noexcept
{
    float* pVelocity = VelocityOf(apPlayer);
    if (!pVelocity)
        return;
    float speed = aSpeed / 69.99f;
    if (aSpeed > 0.f)
        speed = std::max(speed, std::hypot(pVelocity[0], pVelocity[1])); // a sprinting leap keeps its own
    pVelocity[0] = std::sin(apPlayer->rotation.z) * speed;
    pVelocity[1] = std::cos(apPlayer->rotation.z) * speed;
}
// The game's own entrance to an action, the other players hear of it from there
bool Perform(PlayerCharacter* apPlayer, uint32_t aAction) noexcept
{
    auto* pAction = Cast<BGSAction>(TESForm::GetById(aAction));
    if (!pAction)
        return false;
    TESActionData action(2, apPlayer, pAction, nullptr);
    using TPerform = uint8_t(ActorMediator*, TESActionData*);
    POINTER_SKYRIMSE(TPerform, s_perform, 38949);
    return s_perform.Get()(ActorMediator::Get(), &action) != 0;
}

// False: not a jump out of a sprint, the game's own to deal with
bool SprintJumpNow() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->GetNiNode() || !IsSprinting(pPlayer) || !IsFree(pPlayer) || pPlayer->actorState.GetAttackState() || Is("Actor", "IsSneaking", pPlayer))
        return false;
    Flight* pFlight = FlightOf(pPlayer);
    const float cSpeed = std::hypot(s_goes[0], s_goes[1]);
    if (!pFlight || pFlight->State != Flight::kOnGround || cSpeed < kSlowestSprint)
        return false;
    const bool cAsked = Perform(pPlayer, kActionJump);
    if (!cAsked)
    {
        BSFixedString up("JumpDirectionalStart");
        if (!pPlayer->SendAnimationEvent(&up))
            return false;
    }
    JumpAgain(pPlayer, pFlight);
    const float cKept = std::min(1.f, kFastestSprint / cSpeed);
    s_sprintJump = {Clock::now(), {}, {}, {s_goes[0] * cKept, s_goes[1] * cKept}, false};
    spdlog::info("Sprint jump: off at {:.0f}, as an action {}", cSpeed * cKept, cAsked);
    return true;
}

// aTurned: they've jumped again or leap with the weapon up. aSlashes: the leaping slash isn't over
void GoOnSprinting(bool aTurned, bool aSlashes, const float (&acSpeed)[2]) noexcept
{
    s_goes[0] = acSpeed[0];
    s_goes[1] = acSpeed[1];
    SprintJump& jump = s_sprintJump;
    if (jump.From == Clock::time_point{})
        return;
    const auto cNow = Clock::now();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const Flight* pFlight = pPlayer && pPlayer->GetNiNode() ? FlightOf(pPlayer) : nullptr;
    if (!pFlight || !IsFree(pPlayer) || Is("Actor", "IsSneaking", pPlayer) || cNow - jump.From > kLongestJump)
    {
        jump = {};
        return;
    }
    const auto Keep = [&]() {
        if (float* pVelocity = VelocityOf(pPlayer))
        {
            pVelocity[0] = jump.Speed[0] / 69.99f;
            pVelocity[1] = jump.Speed[1] / 69.99f;
        }
    };
    if (pFlight->State != Flight::kOnGround)
    {
        if (!jump.WasInAir)
            spdlog::info("Sprint jump: in the air, sprint flag {}", IsSprinting(pPlayer));
        jump.WasInAir = true;
        jump.Landed = {};
        // A second jump, a leaping slash or a blow has its own way through the air
        if (!aTurned && !aSlashes && !pPlayer->actorState.GetAttackState())
            Keep();
        return;
    }
    if (!jump.WasInAir)
    {
        if (cNow - jump.From > kTakesOff)
            jump = {};
        return;
    }
    if (jump.Landed == Clock::time_point{})
    {
        jump.Landed = cNow;
        spdlog::info("Sprint jump: landed, sprint flag {}", IsSprinting(pPlayer));
    }
    const auto cDown = cNow - jump.Landed;
    if (cDown > kRunsOnWithin || (cDown > kSprintHolds && IsSprinting(pPlayer)))
    {
        spdlog::info("Sprint jump: down, {}", IsSprinting(pPlayer) ? "running on" : "not sprinting");
        jump = {};
        return;
    }
    // Only while they're going forward
    if (IsSprinting(pPlayer) || pPlayer->actorState.GetAttackState() || aSlashes || !s_sprint.pMove || s_sprint.pMove->LastAhead <= kIsForward)
        return;
    // No stumble until the sprint takes again, the way they face by now
    if (cDown < kKeepsSpeed)
    {
        const float cSpeed = std::hypot(jump.Speed[0], jump.Speed[1]);
        jump.Speed[0] = std::sin(pPlayer->rotation.z) * cSpeed;
        jump.Speed[1] = std::cos(pPlayer->rotation.z) * cSpeed;
        Keep();
    }
    // Normally the game has it back by itself. If not, a key that's still held gets a fresh press
    if (cDown < kResumesItself || s_sprint.Event.Value == 0.f || cNow - s_sprint.Heard > kHeardNow || cNow - jump.Pressed < kBetweenPresses)
        return;
    spdlog::info("Sprint jump: the sprint key is pressed again");
    // The game only begins a sprint on the first moment of a press
    jump.Pressed = cNow;
    ButtonEvent press = s_sprint.Event;
    press.Value = 1.f;
    press.HeldFor = 0.f;
    RealSprintKey(s_sprint.pHandler, &press, s_sprint.pMove);
}
TESForm* InSlot(uint8_t aSlot) noexcept
{
    using TInSlot = TESForm*(void*, uint8_t);
    POINTER_SKYRIMSE(void*, s_favorites, 403337);
    POINTER_SKYRIMSE(TInSlot, s_inSlot, 52008);
    void* pFavorites = *s_favorites.Get();
    return pFavorites && aSlot < 8 ? s_inSlot.Get()(pFavorites, aSlot) : nullptr;
}

bool NeedsBothHands(const SpellItem* apSpell) noexcept
{
    const auto* pHands = reinterpret_cast<const TESForm*>(apSpell->equipType.unk4);
    return pHands && pHands->formID == kBothHands;
}

// Goes on for as long as the key is held: streams that hurt, healing and wards. Telekinesis and the like need the hand
bool IsHeld(const SpellItem* apSpell) noexcept
{
    return apSpell->eCastingType == MagicSystem::CastingType::CONCENTRATION && (apSpell->iHostileCount > 0 || apSpell->IsHealingSpell() || apSpell->IsWardSpell());
}

// Not the ones that put a weapon into the hand
bool IsQuick(SpellItem* apSpell) noexcept
{
    return apSpell->unk6C[2] == MagicSystem::SpellType::SPELL && (apSpell->eCastingType == MagicSystem::CastingType::FIRE_AND_FORGET || IsHeld(apSpell)) && !apSpell->IsBoundWeaponSpell();
}

using TCost = float(const MagicItem*, const Actor*);
using TIsPaidByCast = bool(const MagicItem*, MagicSystem::CastingSource);
using TCast = uint64_t(MagicCaster*, MagicItem*, bool, TESObjectREFR*, float, bool, float, Actor*);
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

bool CombatMovesService::IsTurning(const Actor* apActor, uint32_t aAction) noexcept
{
    if (aAction != kFalls || !apActor)
        return false;
    std::scoped_lock _(s_npcLock);
    const auto cIt = s_inTurn.find(apActor->formID);
    return cIt != s_inTurn.end() && Clock::now() < cIt->second;
}
void CombatMovesService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    s_untouchableUntil = 0;
    s_dashBlowUntil = 0;
    s_rootedUntil = 0;
    m_dash.From = {};
    m_slash.From = {};
    m_hasStruck = true;
    m_strikeInAir = 0;
    m_heldBack = 0;
    s_sprintJump = {};
    std::scoped_lock _(s_npcLock);
    s_untouchableNpcs.clear();
    s_flippedNpcs.clear();
}

void CombatMovesService::OnThrown(uint32_t aByFormId, bool aIsHammer) noexcept
{
    m_world.GetRunner().Queue(
        [this, aByFormId, aIsHammer]()
        {
            PlayerCharacter* pPlayer = PlayerCharacter::Get();
            if ((!m_world.GetServerSettings().DoubleJumpEnabled && !aIsHammer) || !m_transport.IsOnline() || !pPlayer || !pPlayer->GetNiNode() || !pPlayer->currentProcess || pPlayer->IsDead() || pPlayer->GetActorValue(ActorValueInfo::kHealth) <= 0.f)
                return;
            const auto& cState = pPlayer->actorState;
            if (cState.IsKnockedDown() || cState.IsBleedingOut() || cState.IsInFurniture() || Is("Actor", "IsOnMount", pPlayer) || cState.IsSwimming() || Is("Actor", "IsInKillMove", pPlayer))
                return;
            if (aIsHammer && Clock::now() < m_standsUntil)
                return;
            m_standsUntil = Clock::now() + kStands;
            const Actor* pBy = Cast<Actor>(TESForm::GetById(aByFormId));
            ThrowDown(pPlayer, pBy);
            m_strikeInAir = 0;
            m_heldBack = 0;
            RequestDodge request{};
            request.Where = Way::kFall;
            m_transport.Send(request);
            spdlog::info("Fall: {:X} throws this player off their feet, hammer {}", aByFormId, aIsHammer);
        });
}

bool CombatMovesService::OnSprintKey(float aSide, float aAhead) noexcept
{
    if (m_slash.From != Clock::time_point{})
        return true;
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
    if (m_slash.From != Clock::time_point{})
        return;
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
    s_untouchableUntil = (cNow + kWindUp + kUntouchable).time_since_epoch().count();
    Spend(pPlayer, ActorValueInfo::kStamina, kDodgeStamina);
    BSFixedString move(DashOf(pPlayer));
    const bool cPlays = pPlayer->SendAnimationEvent(&move);
    if (cPlays)
    {
        m_dash = {cNow, aSide, aAhead, 0};
        s_rootedUntil = (cNow + kDashLasts).time_since_epoch().count();
        HitFeel::Lean(6.f, 0.f, -3.f, -5.f);
        RequestDodge request{};
        request.Where = Way::kDash;
        m_world.GetRunner().Queue([this, request]() { m_transport.Send(request); });
    }
    else
        Push(pPlayer, aSide, aAhead); // older animation files: the plain push, the others see fast steps
    spdlog::info("Dodge: forward {} ({:.2f} {:.2f}), animation {}, stamina left {:.0f}", move.AsAscii(), aSide, aAhead, cPlays, pPlayer->GetActorValue(ActorValueInfo::kStamina));
}

// The beat of a landing holds the walking keys, nothing else
bool LandingHolds() noexcept
{
    return std::chrono::steady_clock::now().time_since_epoch().count() < s_plantedUntil.load(std::memory_order_relaxed);
}
bool CombatMovesService::IsRooted() noexcept
{
    return std::chrono::steady_clock::now().time_since_epoch().count() < s_rootedUntil.load(std::memory_order_relaxed);
}

// The way out of the dash first: in the same step the blow is cut off after a fifth of a second
constexpr auto kDashSlashAfter = std::chrono::milliseconds(40);
// The blade's moment in the ground, before a blow that waits gets them up
constexpr auto kSlashFollows = std::chrono::milliseconds(350);
void CombatMovesService::GoOnDashing() noexcept
{
    if (m_dash.From == std::chrono::steady_clock::time_point{})
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cFor = std::chrono::steady_clock::now() - m_dash.From;
    if (!pPlayer || !pPlayer->GetNiNode() || pPlayer->IsDead() || pPlayer->actorState.IsKnockedDown() || pPlayer->actorState.IsBleedingOut() || cFor >= kDashLasts)
        return EndDash(pPlayer);
    if (m_dash.Step == 0 && cFor >= kWindUp)
        Lunge(pPlayer);
    if (m_dash.Step == 1 && cFor >= kLands)
    {
        m_dash.Step = 2;
        HitFeel::Lean(7.f, 0.f, 0.f, -5.f);
    }
}

void CombatMovesService::Lunge(PlayerCharacter* apPlayer) noexcept
{
    m_dash.Step = 1;
    Push(apPlayer, m_dash.Side, m_dash.Ahead, BrawlService::RoomAhead(m_dash.Side, m_dash.Ahead, kDashFar), kDashSeconds);
    HitFeel::Lean(-3.f, 0.f, 6.f, 0.f);
}

void CombatMovesService::EndDash(PlayerCharacter* apPlayer) noexcept
{
    if (m_dash.From == std::chrono::steady_clock::time_point{})
        return;
    m_dash.From = {};
    s_rootedUntil = 0;
    HitFeel::Lean(0.f, 0.f, 0.f, 0.f);
    // The clip has no way out of its own. A blow that runs keeps its state
    if (apPlayer && apPlayer->GetNiNode() && !apPlayer->actorState.GetAttackState() && !apPlayer->actorState.IsKnockedDown())
    {
        BSFixedString out("TgDodgeOut");
        apPlayer->SendAnimationEvent(&out);
    }
}

void CombatMovesService::UseDash() noexcept
{
    m_hasStruck = true;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || m_dash.From == std::chrono::steady_clock::time_point{})
        return;
    if (m_dash.Step)
        Push(pPlayer, 0.f, 0.f, 0.f, 0.01f);
    EndDash(pPlayer);
}
// How the player flies. The second jump's own keys count too: a cartwheel or a backflip out of standing still goes that way as well
static bool FliesAside(const Actor* apPlayer, const float (&acSpeed)[2], bool aHasFlipped, float aSide, float aAhead) noexcept
{
    return (aHasFlipped && std::max(std::abs(aSide), std::abs(aAhead)) > 0.5f && (std::abs(aSide) > std::abs(aAhead) || aAhead < 0.f)) || GoesAside(apPlayer, acSpeed);
}
// Two hands on it: every blow out of a jump is a smash downwards
static bool IsLong(const Actor* apPlayer) noexcept
{
    const int32_t cRight = Holds(apPlayer, 1);
    return cRight >= kGreatsword && cRight <= kAxe;
}
static bool IsUp(const Actor* apPlayer) noexcept
{
    const Flight* pFlight = FlightOf(apPlayer);
    return pFlight && (pFlight->State != Flight::kOnGround || IsMoving(apPlayer, "bInJumpState"));
}
static Clock::time_point s_asideAt{}; // when it last was so. The way is forgotten at landing, a held button isn't
static bool WentAside(const Actor* apPlayer, const float (&acSpeed)[2], bool aHasFlipped, float aSide, float aAhead) noexcept
{
    const auto cNow = Clock::now();
    if (FliesAside(apPlayer, acSpeed, aHasFlipped, aSide, aAhead))
        s_asideAt = cNow;
    return cNow - s_asideAt < std::chrono::milliseconds(300);
}
static Clock::time_point s_groundFor{}, s_landedAt{}; // the blow of that moment waits for the ground, and when it got there

bool CombatMovesService::IsInDashAttack() noexcept
{
    return Clock::now().time_since_epoch().count() < s_dashBlowUntil.load(std::memory_order_relaxed);
}

void CombatMovesService::ForgetJump(uint32_t aActorId) noexcept
{
    m_flips.erase(aActorId);
    m_turnsBack.erase(aActorId);
    std::scoped_lock _(s_npcLock);
    s_inTurn.erase(aActorId);
}

CombatMovesService::Blow CombatMovesService::OnAction(TESActionData& arAction) noexcept
{
    const uint32_t cAction = arAction.action->formID;
    if (SpecialAttackService::IsJumpSlam())
        return Blow::kNone;
    // Up in the leaping slash nothing else is begun
    if (m_slash.From != Clock::time_point{} && !m_isStriking && (cAction == kRightAttack || cAction == kLeftAttack || cAction == kDualAttack || cAction == kRightPower || cAction == kLeftPower || cAction == kDualPower))
    {
        if (m_slash.Landed != Clock::time_point{} && (cAction == kRightAttack || cAction == kLeftAttack || cAction == kDualAttack))
            m_afterSlash = cAction;
        return Blow::kNone;
    }
    if (cAction == kRightPower || cAction == kLeftPower || cAction == kDualPower)
    {
        if (IsInDashAttack())
            return Blow::kNone;
        // Sideways or backwards: that way there is no smash, a usual swing comes on the ground
        if (PlayerCharacter* pFlier = PlayerCharacter::Get(); !m_isStriking && IsLong(pFlier) && IsUp(pFlier) && WentAside(pFlier, m_speed, m_hasFlipped, m_secondJump.Side, m_secondJump.Ahead))
        {
            if (!m_heldBack)
            {
                m_heldBack = kRightAttack;
                m_heldBackAt = Clock::now();
            }
            m_strikeInAir = 0;
            return Blow::kNone;
        }
        // The charged blow in the air is the leap down into the ground
        if (!m_isStriking && StartLeapSlash(PlayerCharacter::Get()))
        {
            m_heldBack = 0; // the one that waited is this blow, it must not come after it in the middle of the leap
            m_strikeInAir = 0;
            return Blow::kNone;
        }
        if (m_heldBack && m_flips.count(PlayerCharacter::Get()->formID))
            return Blow::kNone; // still turning over, the blow that waits is enough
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
    if (!m_isStriking && pFlight && (pFlight->State == Flight::kJumps || m_flips.count(pPlayer->formID) || IsMoving(pPlayer, "bInJumpState")) && !pPlayer->actorState.GetAttackState() && !SpecialAttackService::IsHeld() && IsFree(pPlayer) && (HoldsDown(pPlayer, cAction) || (IsLong(pPlayer) && WentAside(pPlayer, m_speed, m_hasFlipped, m_secondJump.Side, m_secondJump.Ahead))))
    {
        m_heldBack = cAction;
        m_heldBackAt = cNow;
        spdlog::info("Jump attack: waits for the button");
        return Blow::kNone;
    }
    // The main attack cuts the dash short and the quick slash comes. Still winding up: the slash takes the way forward with it
    if (m_dashSlash && !m_isStriking)
        return Blow::kNone; // the one on its way is enough
    if (m_dash.From != std::chrono::steady_clock::time_point{} && !m_isStriking)
    {
        if (!m_dash.Step)
            Lunge(pPlayer);
        EndDash(pPlayer);
        m_dashSlash = cAction;
        m_dashSlashAt = cNow;
        RequestDodge request{};
        request.Where = Way::kDashCut;
        m_world.GetRunner().Queue([this, request]() { m_transport.Send(request); });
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
    if (HoldsDown(apPlayer, cAction) || (IsLong(apPlayer) && WentAside(apPlayer, m_speed, m_hasFlipped, m_secondJump.Side, m_secondJump.Ahead)))
    {
        // Still held: this may become the leap
        m_heldBack = cAction;
        m_heldBackAt = cNow;
        return;
    }
    if (!apPlayer->actorState.GetAttackState())
        Strike(apPlayer, cAction);
}

void CombatMovesService::StrikeHeldBack(PlayerCharacter* apPlayer) noexcept
{
    const auto cSince = std::chrono::steady_clock::now() - m_heldBackAt;
    // Sideways or backwards with both hands: a swing on the ground instead of the smash out of the air
    const bool cIsUp = IsUp(apPlayer);
    if (s_groundFor != m_heldBackAt && cIsUp && IsLong(apPlayer) && WentAside(apPlayer, m_speed, m_hasFlipped, m_secondJump.Side, m_secondJump.Ahead))
    {
        s_groundFor = m_heldBackAt;
        s_landedAt = {};
        spdlog::info("Jump attack: sideways or backwards, no smash, the blow waits for the ground. Keys {:.1f} {:.1f}, speed {:.0f} {:.0f}", m_secondJump.Side, m_secondJump.Ahead, m_speed[0], m_speed[1]);
    }
    if (s_groundFor == m_heldBackAt)
    {
        const auto cNow = std::chrono::steady_clock::now();
        if (cIsUp && cSince < 3s)
        {
            s_landedAt = {}; // one stray moment on the ground is no landing
            return;
        }
        if (s_landedAt == Clock::time_point{})
            s_landedAt = cNow;
        if (cNow - s_landedAt < 80ms)
            return;
        const bool cIsLast = cNow - s_landedAt > 500ms;
        if (cIsUp || apPlayer->actorState.GetAttackState() || Strike(apPlayer, m_heldBack, cIsLast) || cIsLast)
            m_heldBack = 0;
        return;
    }
    const bool cIsHeld = HoldsDown(apPlayer, m_heldBack);
    if (cIsHeld && cSince < kHeldLeaps)
        return;
    const auto cFlip = m_flips.find(apPlayer->formID);
    if (cFlip != m_flips.end() && cFlip->second.Turns && std::chrono::steady_clock::now() - cFlip->second.At < kTurnsOver)
        return;
    // Held this long: up, and down into the ground
    if (cIsHeld && StartLeapSlash(apPlayer))
    {
        m_heldBack = 0;
        return;
    }
    if (cIsHeld && cSince < kHeldBackMost)
        return;
    if (apPlayer->actorState.GetAttackState() || !IsFree(apPlayer) || Strike(apPlayer, m_heldBack, cSince > kKeepsTrying) || cSince > kKeepsTrying)
        m_heldBack = 0;
}

bool CombatMovesService::Strike(PlayerCharacter* apPlayer, uint32_t aAction, bool aIsLast) noexcept
{
    auto* pAction = Cast<BGSAction>(TESForm::GetById(aAction));
    if (!pAction)
        return true;
    TESActionData action(2, apPlayer, pAction, nullptr);
    // Through the game's own entrance, that's where the other players hear of it
    using TPerform = uint8_t(ActorMediator*, TESActionData*);
    POINTER_SKYRIMSE(TPerform, s_perform, 38949);
    m_isStriking = true;
    const bool cStrikes = s_perform.Get()(ActorMediator::Get(), &action) != 0;
    m_isStriking = false;
    if (cStrikes || aIsLast)
        spdlog::info("A blow that waited: strikes {}", cStrikes);
    return cStrikes;
}

void CombatMovesService::OnUpdate(const UpdateEvent&) noexcept
{
    GoOnCasting();
    GoOnDashing();
    GoOnSlashing();
    GoOnSprinting(m_hasFlipped, m_slash.From != Clock::time_point{}, m_speed);
    if (m_dashSlash && std::chrono::steady_clock::now() - m_dashSlashAt >= kDashSlashAfter)
    {
        const uint32_t cAction = m_dashSlash;
        m_dashSlash = 0;
        PlayerCharacter* pPlayer = PlayerCharacter::Get();
        if (pPlayer && pPlayer->GetNiNode() && !pPlayer->IsDead() && !pPlayer->actorState.IsKnockedDown() && !pPlayer->actorState.GetAttackState())
            Strike(pPlayer, cAction, false);
    }
    const auto cNow = std::chrono::steady_clock::now();
    if (PlayerCharacter* pStriker = PlayerCharacter::Get(); pStriker && pStriker->GetNiNode())
    {
        if (pStriker->actorState.IsKnockedDown())
            m_standsUntil = cNow + kStands;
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
    std::erase_if(s_thuds, [&](const auto& acThud) {
        if (cNow < acThud.second)
            return false;
        Thud(Cast<Actor>(TESForm::GetById(acThud.first)));
        return true;
    });
    std::erase_if(s_landing, [&](const auto& acDown) {
        if (cNow < acDown.second)
            return false;
        {
            std::scoped_lock _(s_npcLock);
            s_inTurn.erase(acDown.first);
        }
        // Out of the landing's long crouch: standing, or running if a key is down
        Actor* pActor = Cast<Actor>(TESForm::GetById(acDown.first));
        if (Flight* pFlight = pActor && pActor->GetNiNode() ? FlightOf(pActor) : nullptr; pFlight && pFlight->State == Flight::kOnGround && CanRise(pActor))
        {
            BSFixedString out("TgDodgeOut");
            pActor->SendAnimationEvent(&out);
        }
        return true;
    });
    std::erase_if(m_turnsBack, [&](const auto& acTurn) {
        if (cNow < acTurn.second)
            return false;
        {
            std::scoped_lock _(s_npcLock);
            s_inTurn.erase(acTurn.first);
        }
        // After a blow neither of the two is wanted
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(acTurn.first)); pActor && pActor->GetNiNode() && !pActor->actorState.GetAttackState() && FlightOf(pActor))
        {
            BSFixedString next(FlightOf(pActor)->State == Flight::kOnGround ? "TgDodgeOut" : "JumpFall");
            pActor->SendAnimationEvent(&next);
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
        {
            // A blow out of the air has its own way down
            const bool cIsPlayer = pActor == PlayerCharacter::Get();
            if ((cIsPlayer && (m_slash.From != Clock::time_point{} || SpecialAttackService::IsJumpSlam())) || !CanRise(pActor))
            {
                if (const auto cIt = m_turnsBack.find(acFlip.first); cIt != m_turnsBack.end())
                    cIt->second = cNow; // no pose of the air on the ground
                return true;
            }
            m_turnsBack.erase(acFlip.first); // the end of the beat sends them on
            const bool cGoes = !cIsPlayer || (s_held && std::hypot(s_held->LastSide, s_held->LastAhead) > 0.3f);
            s_landing[acFlip.first] = cNow + (cGoes ? kPlants : kRisesStanding);
            // Out of a sprint they keep running (30/12: jumping while sprinting goes on sprinting)
            if (cIsPlayer && cGoes && s_sprintJump.From == Clock::time_point{})
                s_plantedUntil = (cNow + kPlants).time_since_epoch().count();
            spdlog::info("Flip: {:X} down, {}", acFlip.first, cGoes ? "a beat and on" : "stands up");
            return true;
        }
        // The roll ends the jump they were in, a moment after it began and again near the top. They'd sink slowly from there
        JumpAgain(pActor, pFlight, cNow - acFlip.second.At < kRises ? pActor->position.z - acFlip.second.From : kJumpHeight * 2.f);
        return false;
    });
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (const float cSeconds = std::chrono::duration<float>(cNow - m_placeAt).count(); pPlayer && cSeconds > 0.05f)
    {
        // The fastest of the last moment: letting go of the key just before the second jump must not lose how they were flying.
        // Faster than any run was a teleport
        const float cX = (pPlayer->position.x - m_place[0]) / cSeconds, cY = (pPlayer->position.y - m_place[1]) / cSeconds, cFast = std::hypot(cX, cY);
        if (cFast < 2000.f && (cFast >= std::hypot(m_speed[0], m_speed[1]) || cNow - m_speedAt > std::chrono::milliseconds(450)))
        {
            m_speed[0] = cX;
            m_speed[1] = cY;
            m_speedAt = cNow;
        }
        m_place[0] = pPlayer->position.x;
        m_place[1] = pPlayer->position.y;
        m_placeAt = cNow;
    }
    if (cNow < m_secondJump.By)
        JumpInAir();
    if (!m_hasFlipped || (pPlayer && m_flips.count(pPlayer->formID)))
        return;
    const Flight* pFlight = pPlayer ? FlightOf(pPlayer) : nullptr;
    m_hasFlipped = pFlight && (pFlight->State == Flight::kJumps || pFlight->State == Flight::kInAir);
}

void CombatMovesService::OnJumpKey(float aSide, float aAhead) noexcept
{
    if (m_slash.From != Clock::time_point{})
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const Flight* pFlight = pPlayer && pPlayer->GetNiNode() ? FlightOf(pPlayer) : nullptr;
    // A quick second press comes while they're still pushing off: it waits for the air, it isn't lost
    const bool cOnGround = pFlight && pFlight->State == Flight::kOnGround;
    const bool cPushesOff = cOnGround && IsTakingOff(pPlayer);
    if (cOnGround && !cPushesOff) // off again: nothing of the last landing is wanted
    {
        s_landing.erase(pPlayer->formID);
        s_plantedUntil = 0;
    }
    if (cOnGround && !cPushesOff)
        s_jumpPressed = std::chrono::steady_clock::now(); // the first press
    if (m_hasFlipped || !pFlight || (cOnGround && !cPushesOff) || !m_world.GetServerSettings().DoubleJumpEnabled || !m_transport.IsOnline())
        return;
    if (cPushesOff)
        spdlog::info("Flip: pressed again while pushing off, kept for the air");
    m_secondJump = {std::chrono::steady_clock::now() + kWaitsForAir, aSide, aAhead};
    JumpInAir();
}

void CombatMovesService::JumpInAir() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Flight* pFlight = pPlayer && pPlayer->GetNiNode() ? FlightOf(pPlayer) : nullptr;
    if (pFlight && (pFlight->State == Flight::kJumps || (pFlight->State == Flight::kOnGround && IsTakingOff(pPlayer))))
        return; // in a moment
    m_secondJump.By = {};
    if (m_hasFlipped || !pFlight || pFlight->State != Flight::kInAir)
        return;
    const float cBelow = pFlight->HighestPoint - pPlayer->position.z;
    // A blow in the air ends the jump, but it can follow the flip
    if (cBelow > kFlipsBefore || !IsFree(pPlayer) || pPlayer->actorState.GetAttackState())
        return;
    // Fists up and somebody ahead: the second jump is a kick that flies at them
    if (const auto cHigh = m_world.ctx().at<BrawlService>().Soar(m_secondJump.Side, m_secondJump.Ahead))
    {
        m_hasFlipped = true;
        JumpAgain(pPlayer, pFlight, kJumpHeight - *cHigh);
        return;
    }
    const uint8_t cWay = WayInAir(pPlayer, m_secondJump.Side, m_secondJump.Ahead, m_speed);
    const char* pMove = Flips(pPlayer, cWay);
    if (!pMove)
        return;
    const auto cNow = std::chrono::steady_clock::now();
    const bool cIsOwn = pMove != kRoll;
    if (cIsOwn)
        m_turnsBack[pPlayer->formID] = TurnsUntil(pPlayer, cWay);
    m_hasFlipped = true;
    JumpAgain(pPlayer, pFlight);
    m_flips[pPlayer->formID] = {cNow, pPlayer->position.z, !cIsOwn || cWay < Way::kLeapForward};
    RequestDodge request{};
    request.Where = cIsOwn ? cWay : Way::kFlip;
    m_world.GetRunner().Queue([this, request]() { m_transport.Send(request); });
    spdlog::info("Flip: {} in the air, {:.0f} below the highest point, keys {:.1f} {:.1f}, speed {:.0f} {:.0f}", pMove, cBelow, m_secondJump.Side, m_secondJump.Ahead, m_speed[0], m_speed[1]);
}

bool CombatMovesService::FlipAs(Actor* apActor, uint32_t aServerId) noexcept
{
    Flight* pFlight = FlightOf(apActor);
    const char* pMove = pFlight && pFlight->State == Flight::kInAir ? Flips(apActor) : nullptr;
    if (!pMove)
        return false;
    if (pMove != kRoll)
        m_turnsBack[apActor->formID] = TurnsUntil(apActor, Way::kFlip);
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
    if (MapHands::OnOther(pActor, acMessage.Where))
        return;
    if (acMessage.Where == Way::kSlashUp)
    {
        const bool cTwo = Holds(pActor, 1) >= kGreatsword;
        BSFixedString move(cTwo ? "TgSlashUp2" : "TgSlashUp1");
        if (pActor->SendAnimationEvent(&move))
        {
            {
                std::scoped_lock _(s_npcLock);
                s_inTurn[pActor->formID] = std::chrono::steady_clock::now() + kSlashGivesUp;
            }
            m_turnsBack[pActor->formID] = std::chrono::steady_clock::now() + kSlashGivesUp;
        }
        return;
    }
    if (acMessage.Where == Way::kSlashLand)
    {
        const bool cTwo = Holds(pActor, 1) >= kGreatsword;
        BSFixedString move(cTwo ? "TgSlashLand2" : "TgSlashLand1");
        if (pActor->SendAnimationEvent(&move))
            m_turnsBack[pActor->formID] = std::chrono::steady_clock::now() + kSlashStands;
        if (!cTwo)
            s_thuds.emplace_back(pActor->formID, std::chrono::steady_clock::now() + kBites);
        return;
    }
    if (acMessage.Where == Way::kSlashSwing)
        return m_world.ctx().at<SpecialAttackService>().Swish(pActor);
    if (acMessage.Where == Way::kDashCut)
    {
        if (m_turnsBack.erase(pActor->formID))
        {
            BSFixedString out("TgDodgeOut");
            pActor->SendAnimationEvent(&out);
        }
        return;
    }
    if (acMessage.Where == Way::kDash)
    {
        BSFixedString move(DashOf(pActor));
        if (pActor->SendAnimationEvent(&move))
            m_turnsBack[pActor->formID] = std::chrono::steady_clock::now() + kDashLasts;
        return;
    }
    if (InAir(acMessage.Where))
    {
        const char* pMove = Flips(pActor, acMessage.Where); // how high they are comes with their steps
        if (pMove && pMove != kRoll)
            m_turnsBack[pActor->formID] = TurnsUntil(pActor, acMessage.Where);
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
        ThrowDown(pActor, pBy ? pBy : SpecialAttackService::HammerBeside(pActor));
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
    if (cNow < m_nextCast || (m_held.SpellId == pSpell->formID && m_held.Slot == aSlot))
        return true;
    StopCasting("another spell");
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

    POINTER_SKYRIMSE(TCost, s_cost, 11321);
    POINTER_SKYRIMSE(TIsPaidByCast, s_isPaidByCast, 34613);
    const float cCost = s_cost.Get()(pSpell, pPlayer), cBefore = pPlayer->GetActorValue(ActorValueInfo::kMagicka);

    // It comes out of the right hand, not out of the feet
    NiNode* pNode = pCaster->pMagicNode;
    if (pHand)
        pCaster->pMagicNode = reinterpret_cast<NiNode*>(pHand->GetMagicNode());
    // MagicCaster.h leaves out the last one, who is to blame for it
    (*reinterpret_cast<TCast***>(pCaster))[1](pCaster, pSpell, false, nullptr, 1.f, false, 0.f, pPlayer);
    if (IsHeld(pSpell))
    {
        // The stream stays with the hand until the key is let go, see GoOnCasting
        m_held = {pSpell->formID, aSlot, cCost, cNow};
        spdlog::info("Quick cast: slot {} {:X} begins, {:.1f} magicka a second, has {:.0f}", aSlot + 1, pSpell->formID, cCost, cBefore);
        return true;
    }
    pCaster->pMagicNode = pNode;

    // Usually it's paid for while the hand charges, only spells without that are paid for by the cast
    if (cCost > 0.f && !s_isPaidByCast.Get()(pSpell, MagicSystem::CastingSource::INSTANT))
        Spend(pPlayer, ActorValueInfo::kMagicka, cCost);
    const float cWait = NeedsBothHands(pSpell) ? std::clamp(pSpell->castTime * 2.f, kLeastBetweenBig, kMostBetweenBig) : std::clamp(pSpell->castTime, kLeastBetweenCasts, kMostBetweenCasts);
    m_nextCast = cNow + std::chrono::milliseconds(static_cast<int>(cWait * 1000.f));
    spdlog::info("Quick cast: slot {} {:X}, cost {:.0f}, magicka {:.0f} to {:.0f}, next in {:.1f} s", aSlot + 1, pSpell->formID, cCost, cBefore, pPlayer->GetActorValue(ActorValueInfo::kMagicka), std::chrono::duration<float>(m_nextCast - cNow).count());
    return true;
}

void CombatMovesService::GoOnCasting() noexcept
{
    if (!m_held.SpellId)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    const auto* pSpell = Cast<SpellItem>(TESForm::GetById(m_held.SpellId));
    if (!pPlayer || !pSpell || !m_transport.IsOnline() || !IsFree(pPlayer))
        return StopCasting("not free");
    if (cNow - m_held.Since > kKeyArrives && !(g_hotkeys.load(std::memory_order_relaxed) & (1u << m_held.Slot)))
        return StopCasting("let go");
    const auto* pCaster = pPlayer->GetMagicCaster(MagicSystem::CastingSource::INSTANT);
    if (!pCaster || !pCaster->pCurrentSpell || pCaster->pCurrentSpell->formID != m_held.SpellId)
        return StopCasting("the game ended it");

    // The game takes the magicka for it by itself
    if (m_held.PerSecond > 0.f && pPlayer->GetActorValue(ActorValueInfo::kMagicka) <= 0.f)
    {
        Blink(ActorValueInfo::kMagicka);
        StopCasting("no magicka");
    }
}

void CombatMovesService::StopCasting(const char* acpWhy) noexcept
{
    if (!m_held.SpellId)
        return;
    const auto cNow = Clock::now();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (auto* pCaster = pPlayer ? static_cast<ActorMagicCaster*>(pPlayer->GetMagicCaster(MagicSystem::CastingSource::INSTANT)) : nullptr)
    {
        if (pCaster->pCurrentSpell && pCaster->pCurrentSpell->formID == m_held.SpellId)
            pCaster->InterruptCast();
        pCaster->ClearMagicNode();
    }
    m_nextCast = cNow + std::chrono::milliseconds(static_cast<int>(kLeastBetweenCasts * 1000.f));
    spdlog::info("Quick cast: {:X} ends after {:.1f} s, {}, magicka {:.0f}", m_held.SpellId, std::chrono::duration<float>(cNow - m_held.Since).count(), acpWhy, pPlayer ? pPlayer->GetActorValue(ActorValueInfo::kMagicka) : 0.f);
    m_held = {};
}

bool CombatMovesService::StartLeapSlash(PlayerCharacter* apPlayer) noexcept
{
    Flight* pFlight = apPlayer && apPlayer->GetNiNode() ? FlightOf(apPlayer) : nullptr;
    if (!pFlight || m_slash.From != std::chrono::steady_clock::time_point{} || !m_world.GetServerSettings().DoubleJumpEnabled || !m_transport.IsOnline() || !IsFree(apPlayer) ||
        SpecialAttackService::IsHeld() || Is("Actor", "IsSneaking", apPlayer) || !apPlayer->actorState.IsWeaponFullyDrawn() || apPlayer->actorState.GetAttackState())
        return false;
    if (pFlight->State == Flight::kOnGround && !IsMoving(apPlayer, "bInJumpState"))
        return false;
    const int32_t cRight = Holds(apPlayer, 1);
    if (cRight <= kFist || cRight > kAxe)
        return false; // fists, bows and spells have their own
    if (apPlayer->GetActorValue(ActorValueInfo::kStamina) <= 0.f)
        return false; // the game refuses it itself
    if (WentAside(apPlayer, m_speed, m_hasFlipped, m_secondJump.Side, m_secondJump.Ahead))
        return false; // sideways or backwards it stays the jump it is
    const bool cTwo = cRight >= kGreatsword;
    // Once round, one strike, then the ground bursts: the special attacks' own, to its end. When it can't, the leap slash
    // Out of one jump. After a second one it is the leap slash (31/12: "just reverse them")
    if (cTwo && !m_hasFlipped && m_world.ctx().at<SpecialAttackService>().StartJumpSlam())
    {
        m_hasFlipped = true; // no second jump out of it
        m_flips.erase(apPlayer->formID);
        m_turnsBack.erase(apPlayer->formID);
        {
            std::scoped_lock _(s_npcLock);
            s_inTurn[apPlayer->formID] = std::chrono::steady_clock::now() + kSlashGivesUp; // no falling movement over theirs
        }
        spdlog::info("Jump attack: the ground slam takes it");
        return true;
    }
    BSFixedString up(cTwo ? "TgSlashUp2" : "TgSlashUp1");
    if (!apPlayer->SendAnimationEvent(&up))
    {
        spdlog::info("Leap slash: the body has no movement for it");
        return false;
    }
    const auto cNow = std::chrono::steady_clock::now();
    Spend(apPlayer, ActorValueInfo::kStamina, kSlashStamina);
    // A second jump's turn ends here, the slash takes over
    m_flips.erase(apPlayer->formID);
    m_turnsBack.erase(apPlayer->formID);
    {
        std::scoped_lock _(s_npcLock);
        s_inTurn[apPlayer->formID] = cNow + kSlashGivesUp; // no falling movement in between
    }
    m_hasFlipped = true;
    auto* pCamera = PlayerCamera::Get();
    const bool cIsFirst = pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kFirstPerson;
    if (cIsFirst)
        pCamera->ForceThirdPerson(); // or they'd see nothing of it
    m_slash = {cNow, {}, cTwo, false, cIsFirst};
    s_swungAt = {};
    s_rootedUntil = (cNow + kSlashGivesUp).time_since_epoch().count();
    JumpAgain(apPlayer, pFlight, kJumpHeight * (1.f - kSlashRise));
    Carry(apPlayer, m_world.ctx().at<SpecialAttackService>().IsFoeAhead(kSlashGap, 0.7f) ? 0.f : kSlashSpeed);
    HitFeel::Lean(-5.f, 0.f, -4.f, 5.f);
    RequestDodge request{};
    request.Where = Way::kSlashUp;
    m_world.GetRunner().Queue([this, request]() { m_transport.Send(request); });
    spdlog::info("Leap slash: up, two hands {}, flight {}, stamina left {:.0f}", cTwo, pFlight->State, apPlayer->GetActorValue(ActorValueInfo::kStamina));
    return true;
}

// Once in a leap, in every game near
void CombatMovesService::SwingHeavy(PlayerCharacter* apPlayer) noexcept
{
    s_swungAt = std::chrono::steady_clock::now();
    m_world.ctx().at<SpecialAttackService>().Swish(apPlayer);
    RequestDodge request{};
    request.Where = Way::kSlashSwing;
    m_world.GetRunner().Queue([this, request]() { m_transport.Send(request); });
}

void CombatMovesService::GoOnSlashing() noexcept
{
    if (m_slash.From == std::chrono::steady_clock::time_point{})
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Flight* pFlight = pPlayer && pPlayer->GetNiNode() ? FlightOf(pPlayer) : nullptr;
    if (!pFlight || pPlayer->IsDead() || pPlayer->actorState.IsKnockedDown() || pPlayer->actorState.IsBleedingOut())
        return EndSlash(pPlayer);
    const auto cNow = std::chrono::steady_clock::now();
    if (m_slash.Landed == std::chrono::steady_clock::time_point{})
    {
        if (cNow - m_slash.From > kSlashGivesUp)
            return EndSlash(pPlayer);
        DropAgain(pPlayer, pFlight);
        if (cNow - m_slash.From < kSlashRises || pFlight->State != Flight::kOnGround || !(pFlight->Flags & kHasGround))
        {
            // How long until the feet are down, over ground as high as where they jumped
            if (const float* pVelocity = VelocityOf(pPlayer); m_slash.TwoHands && pVelocity && s_swungAt == std::chrono::steady_clock::time_point{} && cNow - m_slash.From >= kSlashRises)
            {
                const float cFalls = -pVelocity[2] * 69.99f, cHigh = pPlayer->position.z - m_world.ctx().at<SpecialAttackService>().GroundHeight();
                if (cFalls > 60.f && cHigh < cFalls * (kSwingLoud - kBladeDown))
                {
                    SwingHeavy(pPlayer);
                    spdlog::info("Leap slash: swings {:.0f} above the ground, falls {:.0f}", cHigh, cFalls);
                }
            }
            Carry(pPlayer, m_world.ctx().at<SpecialAttackService>().IsFoeAhead(kSlashGap, 0.7f) ? 0.f : kSlashSpeed);
            return;
        }
        m_slash.Landed = cNow;
        // Higher ground than where they jumped: not heard yet. Much lower: heard too long ago
        if (m_slash.TwoHands && cNow - s_swungAt > 450ms)
            SwingHeavy(pPlayer);
        if (m_slash.TwoHands)
            spdlog::info("Leap slash: the swing began {} ms before the landing", std::chrono::duration_cast<std::chrono::milliseconds>(cNow - s_swungAt).count());
        BSFixedString land(m_slash.TwoHands ? "TgSlashLand2" : "TgSlashLand1");
        pPlayer->SendAnimationEvent(&land);
        Carry(pPlayer, 0.f);
        s_rootedUntil = (cNow + kSlashStands).time_since_epoch().count();
        HitFeel::Lean(12.f, 0.f, 3.f, -8.f);
        RequestDodge request{};
        request.Where = Way::kSlashLand;
        m_world.GetRunner().Queue([this, request]() { m_transport.Send(request); });
        spdlog::info("Leap slash: down after {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(cNow - m_slash.From).count());
        return;
    }
    if (!m_slash.HasStruck && cNow - m_slash.Landed >= kBites)
    {
        m_slash.HasStruck = true;
        if (!m_slash.TwoHands) // two-handers are heard swinging, not hitting the ground (31/12)
            Thud(pPlayer);
        m_world.ctx().at<SpecialAttackService>().Cleave(kSlashReach, kSlashArc, kSlashFactor);
    }
    if (m_afterSlash && m_slash.HasStruck && cNow - m_slash.Landed >= kSlashFollows)
    {
        m_dashSlash = m_afterSlash;
        m_dashSlashAt = cNow;
        EndSlash(pPlayer);
        RequestDodge request{};
        request.Where = Way::kDashCut; // for the others too: out of the move, or they never see the blow
        m_world.GetRunner().Queue([this, request]() { m_transport.Send(request); });
        return;
    }
    if (cNow - m_slash.Landed >= kSlashStands)
        EndSlash(pPlayer);
}

void CombatMovesService::EndSlash(PlayerCharacter* apPlayer) noexcept
{
    if (m_slash.From == std::chrono::steady_clock::time_point{})
        return;
    const bool cLanded = m_slash.Landed != std::chrono::steady_clock::time_point{};
    const bool cWasFirst = m_slash.WasFirstPerson;
    m_slash.From = {};
    m_afterSlash = 0;
    s_rootedUntil = 0;
    HitFeel::Lean(0.f, 0.f, 0.f, 0.f);
    if (!apPlayer)
        return;
    {
        std::scoped_lock _(s_npcLock);
        s_inTurn.erase(apPlayer->formID);
    }
    if (apPlayer->GetNiNode() && !apPlayer->actorState.GetAttackState() && !apPlayer->actorState.IsKnockedDown())
    {
        BSFixedString out(cLanded ? "TgDodgeOut" : "JumpFall");
        apPlayer->SendAnimationEvent(&out);
        if (!cLanded) // still up: falling, whatever the movement did to the jump
            DropAgain(apPlayer, FlightOf(apPlayer));
    }
    if (cWasFirst && !apPlayer->IsDead())
        PlayerCamera::Get()->ForceFirstPerson();
}
