#include <TiltedOnlinePCH.h>

#include <Services/CombatMovesService.h>
#include <Services/PapyrusService.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Messages/NotifyDodge.h>
#include <Messages/RequestDodge.h>

#include <AI/AIProcess.h>
#include <Forms/SpellItem.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Magic/ActorMagicCaster.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <atomic>
#include <cmath>

namespace
{
using Clock = std::chrono::steady_clock;
using Way = RequestDodge::Way;

constexpr float kDodgeStamina = 20.f;
constexpr auto kUntouchable = 450ms;
constexpr auto kNextDodge = 1s;                // the longest of the three moves takes 0.9 s
constexpr float kFar = 170.f, kSeconds = 0.3f; // a push on top of the player's own steps, with spells in the hands it's all there is
constexpr float kIsForward = 0.4f;             // more than this is a sprint

constexpr float kLeastBetweenCasts = 0.5f, kMostBetweenCasts = 3.f; // seconds, the time the spell takes to charge
constexpr uint32_t kBothHands = 0x13F45;                            // an equip slot

const char* const kMoves[] = {"DodgeLeft", "DodgeRight", "DodgeBack"}; // by RequestDodge::Way

std::atomic<Clock::rep> s_untouchableUntil{};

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

// 1.7.104: SprintHandler::ProcessButton, the function behind the eight hotkeys, and where a blow or an arrow arrives
using TSprintKey = void(void*, const ButtonEvent*, const MoveInput*);
using TUseHotkey = bool(uint8_t, void*);
using TTakeHit = void(Actor*, void*);
TSprintKey* RealSprintKey = nullptr;
TUseHotkey* RealUseHotkey = nullptr;
TTakeHit* RealTakeHit = nullptr;

void HookSprintKey(void* apThis, const ButtonEvent* apEvent, const MoveInput* apMove)
{
    if (apEvent && apMove && apEvent->Value != 0.f && apEvent->HeldFor == 0.f && World::Get().ctx().at<CombatMovesService>().OnSprintKey(apMove->LastSide, apMove->LastAhead))
        return;
    RealSprintKey(apThis, apEvent, apMove);
}

bool HookUseHotkey(uint8_t aSlot, void* apHand)
{
    return World::Get().ctx().at<CombatMovesService>().OnHotkey(aSlot) || RealUseHotkey(aSlot, apHand);
}

void HookTakeHit(Actor* apActor, void* apHit)
{
    // No damage, no stagger, no push and no sound
    if (CombatMovesService::IsUntouchable(apActor))
    {
        spdlog::info("Dodge: a hit went past");
        return;
    }
    RealTakeHit(apActor, apHit);
}

TiltedPhoques::Initializer s_combatMovesHooks(
    []()
    {
        POINTER_SKYRIMSE(TSprintKey, s_sprintKey, 42432);
        POINTER_SKYRIMSE(TUseHotkey, s_useHotkey, 51543);
        POINTER_SKYRIMSE(TTakeHit, s_takeHit, 38586);
        RealSprintKey = s_sprintKey.Get();
        RealUseHotkey = s_useHotkey.Get();
        RealTakeHit = s_takeHit.Get();
        TP_HOOK(&RealSprintKey, HookSprintKey);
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
    return apPlayer->GetNiNode() && !apPlayer->IsDead() && !cState.IsInFurniture() && !cState.IsKnockedDown() && !cState.IsBleedingOut() && !Is("Actor", "IsOnMount", apPlayer) && !Is("Actor", "IsSwimming", apPlayer) &&
           !Is("Actor", "IsInKillMove", apPlayer) && !IsMoving(apPlayer, "IsStaggering");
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
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&CombatMovesService::OnDisconnected>(this);
}

bool CombatMovesService::IsUntouchable(const Actor* apActor) noexcept
{
    return Clock::now().time_since_epoch().count() < s_untouchableUntil.load(std::memory_order_relaxed) && apActor == PlayerCharacter::Get();
}

void CombatMovesService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    s_untouchableUntil = 0;
}

bool CombatMovesService::OnSprintKey(float aSide, float aAhead) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!m_world.GetServerSettings().DodgeEnabled || !m_transport.IsOnline() || !pPlayer || aAhead > kIsForward || (std::abs(aSide) < kIsForward && aAhead > -kIsForward))
        return false;
    // With a weapon, fists or spells out, and not in the middle of a swing, a shot or a jump
    if (!IsFree(pPlayer) || !pPlayer->actorState.IsWeaponDrawn() || pPlayer->actorState.GetAttackState() || Is("Actor", "IsSneaking", pPlayer) || IsMoving(pPlayer, "bInJumpState"))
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

void CombatMovesService::OnNotifyDodge(const NotifyDodge& acMessage) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ActorId);
    if (acMessage.Where >= Way::kWayMax || !pActor || !pActor->GetNiNode() || pActor->IsDead())
        return;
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
