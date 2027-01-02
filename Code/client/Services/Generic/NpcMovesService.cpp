#include <TiltedOnlinePCH.h>

#include <Services/CombatMovesService.h>
#include <Services/DragonbornService.h>
#include <Services/NpcTalkService.h>
#include <Services/NpcMovesService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>
#include <Services/SharedCharacter.h>
#include <Services/SpecialAttackService.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/HealthChangeEvent.h>
#include <Messages/RequestDodge.h>

#include <AI/AIProcess.h>
#include <Combat/CombatController.h>
#include <Combat/CombatInventory.h>
#include <Components.h>
#include <Forms/BGSAction.h>
#include <Games/ActorExtension.h>
#include <Games/Animation/ActorMediator.h>
#include <Games/Animation/TESActionData.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <cmath>
#include <mutex>
#include <random>
#include <unordered_set>

namespace
{
using Clock = std::chrono::steady_clock;
using Way = RequestDodge::Way;

constexpr auto kStep = 80ms;
constexpr auto kForget = 30s;
constexpr uint32_t kIsPerson = 0x13794;                       // keyword: everybody with a body like the player's
constexpr uint32_t kJump = 0x13006, kLand = 0x937F5, kRightAttack = 0x13005; // the game's own actions
constexpr float kHeight = 90.f;                               // both moves are for level ground

constexpr float kThreat = 230.f, kThreatAngle = 0.8f;         // whom a swing can meet
constexpr float kDodgeStamina = 15.f;
constexpr int kDodgeLeast = 15, kDodgeMost = 60;              // of a hundred blows: at level 1, at level 40 and more
constexpr int kNextDodge = 3500, kNextDodgeMore = 4500;       // milliseconds

constexpr float kJumpFrom = 230.f, kJumpTo = 430.f, kJumpAngle = 0.3f;
constexpr float kLandsBefore = 95.f, kInAir = 0.7f;           // where they come down, and seconds
constexpr float kJumpStamina = 25.f;
constexpr int kJumpLeast = 20, kJumpMost = 60;                // of a hundred times they come within reach
constexpr int kNextJump = 9000, kNextJumpMore = 8000, kNoJump = 2500; // milliseconds
constexpr auto kNextOfAll = 500ms;
constexpr auto kStrikesAfter = 220ms, kLandsAfter = 400ms, kLandsAgain = 250ms, kLandsWithin = 8000ms, kJumpOver = 3000ms;
constexpr float kJumpHeight = 76.f;                           // as high as a player
// The jump from farther away, with a second one and a front flip in the air
constexpr float kFlipFrom = 440.f, kFlipTo = 620.f, kInAirTwice = 1.15f;
constexpr int kFlipLeast = 10, kFlipMost = 40;                // of a hundred times
constexpr auto kFlipsAfter = 330ms, kFlipStrikesAfter = 850ms, kNextOfAllFlips = 4000ms;
constexpr size_t kFlipCrowd = 16;                             // in a bigger battle nobody does it

// Every second the game gives everything somebody can fight with a score. What the enemy is too near or too far away for counts a tenth,
// what they hold already gets 384 units more at the far end, and what they don't hold 256 at the near end. So with a near end for bows and
// spells they take the blade at about 350 units and don't give it back before about 650
constexpr float kNear = 350.f, kNearOnHorse = 200.f;
constexpr float kLeastScore = 0.2f; // of what they do best, so the tenth decides
constexpr uint32_t kBareHands = 0x1F4;

std::atomic<bool> s_isByDistance{};
std::atomic<uint32_t> s_watched{};
std::mutex s_fistsLock;
std::unordered_set<uint32_t> s_fistfighters;
int Dice(int aSides) noexcept
{
    static std::minstd_rand s_random{std::random_device{}()};
    return std::uniform_int_distribution<int>(0, aSides - 1)(s_random);
}

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    return pFunction ? PapyrusFunction<TReturn, TType, TArgs...>(pFunction)(apThis, std::move(aArgs)...) : aDefault;
}

bool IsDoing(const Actor* apActor, const char* acpVariable) noexcept
{
    BSFixedString name(acpVariable);
    return Ask<bool, Actor>("ObjectReference", "GetAnimationVariableBool", false, apActor, &name);
}

bool IsPerson(const Actor* apActor) noexcept
{
    TESForm* pKeyword = TESForm::GetById(kIsPerson);
    return pKeyword && Ask<bool, TESForm>("Form", "HasKeyword", false, static_cast<const TESForm*>(apActor), pKeyword);
}

bool IsHostileTo(const Actor* apActor, Actor* apOther) noexcept
{
    return Ask<bool, Actor>("Actor", "IsHostileToActor", false, apActor, apOther);
}

float Flat(const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    return std::hypot(acA.x - acB.x, acA.y - acB.y);
}

// How far round somebody is: 0 ahead, to the right up to pi, to the left down to -pi
float SideOf(const Actor* apActor, const NiPoint3& acAt) noexcept
{
    constexpr float cPi = 3.14159265f;
    return std::remainder(std::atan2(acAt.x - apActor->position.x, acAt.y - apActor->position.y) - apActor->rotation.z, 2.f * cPi);
}

// What keeps them from a move, null if nothing does
const char* WhatHolds(Actor* apActor) noexcept
{
    const auto& cState = apActor->actorState;
    if (!cState.IsWeaponFullyDrawn())
        return "the weapon isn't out";
    if (cState.GetAttackState())
        return "their own swing";
    if (cState.IsInFurniture() || cState.IsKnockedDown() || cState.IsBleedingOut())
        return "not on their feet";
    if (IsDoing(apActor, "bInJumpState") || IsDoing(apActor, "IsStaggering") || IsDoing(apActor, "IsBlocking"))
        return "jumping, staggering or blocking";
    if (cState.IsSwimming())
        return "swimming";
    for (const char* pWhat : {"IsOnMount", "IsInKillMove", "IsSneaking", "IsUnconscious"})
    {
        if (Ask<bool, Actor>("Actor", pWhat, false, apActor))
            return pWhat;
    }
    return nullptr;
}

bool IsFar(CombatInventoryItem::Type aType) noexcept
{
    return aType == CombatInventoryItem::kRanged || aType == CombatInventoryItem::kMagic || aType == CombatInventoryItem::kStaff;
}

bool HasFists(uint32_t aFormId) noexcept
{
    std::scoped_lock _(s_fistsLock);
    return s_fistfighters.contains(aFormId);
}

const char* NameOfArms(int32_t aKind) noexcept
{
    return aKind == 0 ? "fists" : aKind <= 6 ? "a blade" : aKind == 7 || aKind == 12 ? "a bow" : aKind == 8 ? "a staff" : aKind == 9 ? "a spell" : "something else";
}

// 1.7.104: CombatInventory, picks what they take into their hands, from scores that are new. On whatever thread thinks for them
using TPickArms = void(CombatInventory*);
TPickArms* RealPickArms = nullptr;

void ByDistance(CombatInventory* apArms) noexcept
{
    const CombatController* pController = apArms->pController;
    Actor* pActor = pController ? Cast<Actor>(TESObjectREFR::GetByHandle(pController->attackerHandle)) : nullptr;
    if (!pActor || pActor == PlayerCharacter::Get() || DragonbornService::IsHim(pActor) || !IsPerson(pActor) || HasFists(pActor->formID))
        return;

    auto& items = apArms->items[0];
    float blade = 0.f, afar = 0.f; // the best of each
    const auto cIsBlade = [](const CombatInventoryItem* apItem) { return apItem->GetType() == CombatInventoryItem::kMelee && apItem->pItem->formID != kBareHands; };
    for (uint32_t i = 0; i < items.length; ++i)
    {
        const CombatInventoryItem* pItem = items[i];
        if (!pItem || !pItem->pItem)
            continue;
        if (cIsBlade(pItem))
            blade = std::max(blade, pItem->score);
        else if (IsFar(pItem->GetType()))
            afar = std::max(afar, pItem->score);
    }
    const bool cHasBoth = blade > 0.f && afar > 0.f;
    const float cNear = RiderService::StaysUp(pActor) ? kNearOnHorse : kNear;
    const float cMoreBlade = cHasBoth ? std::max(1.f, (afar * kLeastScore + kLeastScore) / blade) : 1.f, cMoreFar = cHasBoth ? std::max(1.f, (blade * kLeastScore + kLeastScore) / afar) : 1.f;
    for (uint32_t i = 0; i < items.length; ++i)
    {
        CombatInventoryItem* pItem = items[i];
        if (!pItem || !pItem->pItem)
            continue;
        const auto cType = pItem->GetType();
        if (cIsBlade(pItem))
            pItem->score *= cMoreBlade;
        else if (IsFar(cType))
        {
            pItem->score *= cMoreFar;
            // Without a blade they go on shooting instead of using their fists
            if (cType == CombatInventoryItem::kRanged)
                pItem->ranged.minRange = blade > 0.f ? cNear : 0.f;
            else if (blade > 0.f)
                pItem->magic.minRange = std::max(pItem->magic.minRange, cNear);
        }
        if (pActor->formID == s_watched)
            spdlog::info("NPC moves: {:X} has {:X}, kind {}, score {:.1f}, from {:.0f}, enemy {:.0f} to {:.0f} away", pActor->formID, pItem->pItem->formID, static_cast<uint32_t>(cType), pItem->score,
                         cType == CombatInventoryItem::kRanged ? pItem->ranged.minRange : IsFar(cType) ? pItem->magic.minRange : 0.f, apArms->leastDistance, apArms->mostDistance);
    }
}

void HookPickArms(CombatInventory* apArms)
{
    if (s_isByDistance)
        ByDistance(apArms);
    RealPickArms(apArms);
}

TiltedPhoques::Initializer s_armsHook([]() {
    POINTER_SKYRIMSE(TPickArms, s_pickArms, 44899);
    RealPickArms = s_pickArms.Get();
    TP_HOOK(&RealPickArms, HookPickArms);
});
// More with every level up to 40
int ChanceOf(const Actor* apActor, int aLeast, int aMost) noexcept
{
    return aLeast + (aMost - aLeast) * std::min<int>(apActor->GetLevel(), 40) / 40;
}

std::chrono::milliseconds Pause(int aLeast, int aMore) noexcept
{
    return std::chrono::milliseconds(aLeast + Dice(aMore));
}

void Spend(Actor* apActor, float aStamina) noexcept
{
    apActor->actorValueOwner.ForceCurrent(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kStamina, -aStamina);
}

bool Act(Actor* apActor, uint32_t aAction) noexcept
{
    auto* pAction = Cast<BGSAction>(TESForm::GetById(aAction));
    if (!pAction)
        return false;
    TESActionData action(2, apActor, pAction, nullptr);
    // Through the game's own entrance, that's where the other players hear of it. ActorMediator::PerformAction goes past it
    using TPerform = uint8_t(ActorMediator*, TESActionData*);
    POINTER_SKYRIMSE(TPerform, s_perform, 38949);
    return s_perform.Get()(ActorMediator::Get(), &action) != 0;
}

bhkCharacterController* BodyOf(const Actor* apActor) noexcept
{
    return apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
}

// The game lifts nobody but the player for a jump, everybody else only makes the movements on the ground
void Rise(Actor* apActor, float aHigh = kJumpHeight) noexcept
{
    using TJump = void(bhkCharacterController*, float);
    using TGetScale = float(const TESObjectREFR*);
    POINTER_SKYRIMSE(TJump, s_jump, 78262);
    POINTER_SKYRIMSE(TGetScale, s_getScale, 19664);
    if (bhkCharacterController* pBody = BodyOf(apActor))
        s_jump.Get()(pBody, aHigh * s_getScale.Get()(apActor));
}

// 1.7.104: what the body does, 0 it's on the ground
bool IsOnGround(const Actor* apActor) noexcept
{
    const auto* pBody = reinterpret_cast<const uint8_t*>(BodyOf(apActor));
    return pBody && *reinterpret_cast<const uint32_t*>(pBody + 0x200) == 0;
}

// On top of what a jump does by itself, see CombatMovesService
void Throw(Actor* apActor, const NiPoint3& acTo, float aFar, float aSeconds) noexcept
{
    using TPush = void(bhkCharacterController*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TPush, s_push, 78282);
    bhkCharacterController* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    const float cAway = Flat(apActor->position, acTo);
    if (!pController || cAway < 1.f || aFar <= 0.f)
        return;
    const float cSpeed = 2.f * aFar / aSeconds / cAway;
    NiPoint3 way{};
    way.x = (acTo.x - apActor->position.x) * cSpeed;
    way.y = (acTo.y - apActor->position.y) * cSpeed;
    s_push.Get()(pController, &way, aSeconds);
}
} // namespace

NpcMovesService::NpcMovesService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&NpcMovesService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&NpcMovesService::OnDisconnected>(this);
}

void NpcMovesService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_fighters.clear();
    m_swings.clear();
    m_hops.clear();
    s_isByDistance = false;
}

// Whoever this game runs and isn't fighting gets better bit by bit. The others' games hear it as any other healing
void NpcMovesService::HealTheIdle(uint32_t aPercent) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    if (!pLists)
        return;

    for (uint32_t i = 0; i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == PlayerCharacter::Get() || !pActor->GetNiNode() || pActor->IsDead() || pActor->IsDisabled())
            continue;
        if (pActor->GetExtension()->IsRemote() || pActor->GetExtension()->IsPlayer() || DragonbornService::IsHim(pActor) || pActor->IsInCombat())
            continue;

        const float cHealth = pActor->GetActorValue(ActorValueInfo::kHealth);
        const float cMost = pActor->GetActorPermanentValue(ActorValueInfo::kHealth);
        if (cHealth <= 0.f || cHealth >= cMost - 0.5f)
            continue;

        pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, std::min(cMost, cHealth + cMost * static_cast<float>(aPercent) * 0.02f)); // every 2 s. It takes what their health is to be, not what comes on top
        if (const float cHealed = pActor->GetActorValue(ActorValueInfo::kHealth) - cHealth; cHealed > 0.f)
            m_world.GetRunner().Trigger(HealthChangeEvent(pActor->formID, cHealed));
    }
}
void NpcMovesService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextStep)
        return;
    m_nextStep = cNow + kStep;

    // Whoever jumped off where they were stuck (HopOff): whatever the settings say, they have to be told that they're down
    for (auto it = m_hops.begin(); it != m_hops.end();)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        bool isOver = !pActor || !pActor->GetNiNode() || pActor->IsDead() || cNow - it->second > kLandsWithin;
        if (!isOver && cNow - it->second >= kLandsAfter && IsOnGround(pActor))
        {
            if (IsDoing(pActor, "bInJumpState"))
                Act(pActor, kLand);
            else
                isOver = true;
        }
        it = isOver ? m_hops.erase(it) : std::next(it);
    }

    const auto& cSettings = m_world.GetServerSettings();
    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    ProcessLists* const pLists = ProcessLists::Get();
    s_isByDistance = cSettings.NpcArmsByDistanceEnabled && m_transport.IsOnline();
    if (cSettings.EnemyHealPercent && cNow >= m_nextHeal && m_transport.IsOnline() && pPlayer && pPlayer->parentCell && !SharedCharacter::IsLoadingScreenUp())
    {
        m_nextHeal = cNow + std::chrono::seconds(2);
        HealTheIdle(cSettings.EnemyHealPercent);
    }
    if ((!cSettings.NpcDodgeEnabled && !cSettings.NpcJumpAttackEnabled && !cSettings.NpcArmsByDistanceEnabled) || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell || !pLists || SharedCharacter::IsLoadingScreenUp())
        return;

    std::unordered_map<uint32_t, uint32_t> ownIds;
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
        ownIds.emplace(m_world.get<FormIdComponent>(entity).Id, m_world.get<LocalComponent>(entity).Id);

    std::unordered_map<uint32_t, uint32_t> swings;
    std::vector<Actor*> attackers; // whose swing begins just now
    std::vector<std::pair<Actor*, Fighter*>> fighters;
    const auto cLook = [&](Actor* apActor)
    {
        if (!apActor || !apActor->GetNiNode() || apActor->IsDead() || apActor->IsDisabled())
            return;
        // 1 to 3 on the way to the hit, 4 the next one begins, 5 the end of it, 6 and 7 a bash
        if (const uint32_t cSwing = apActor->actorState.GetAttackState(); cSwing && cSwing < 6)
        {
            swings.emplace(apActor->formID, cSwing);
            const auto cBefore = m_swings.find(apActor->formID);
            if (cSwing < 4 && (cBefore == m_swings.end() || cBefore->second > cSwing))
                attackers.push_back(apActor);
        }
        if (apActor == pPlayer || apActor->GetExtension()->IsRemote() || apActor->IsMount() || !apActor->actorState.IsWeaponDrawn() || !apActor->IsInCombat() || DragonbornService::IsHim(apActor))
            return;
        const auto cId = ownIds.find(apActor->formID);
        if (cId == ownIds.end() || SpecialAttackService::IsFrozen(apActor))
            return;
        const auto [it, cIsNew] = m_fighters.try_emplace(apActor->formID);
        Fighter& fighter = it->second;
        if (cIsNew)
        {
            if (!IsPerson(apActor))
                fighter.NextDodge = fighter.NextJump = Clock::time_point::max(); // animals, draugr, atronachs: their bodies have no such moves
            else
                fighter.NextJump = cNow + Pause(1000, kNextJumpMore);
        }
        fighter.Id = cId->second;
        fighter.Seen = cNow;
        fighters.emplace_back(apActor, &fighter);
    };
    cLook(pPlayer);
    for (uint32_t i = 0; i < pLists->highActorHandleArray.length; ++i)
        cLook(Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i])));
    m_swings = std::move(swings);

    const auto& cTalk = m_world.ctx().at<NpcTalkService>();
    std::unordered_set<uint32_t> fistfighters;
    for (const auto& [pActor, pFighter] : fighters)
    {
        if (cTalk.IsInFistfight(pActor->formID))
        {
            fistfighters.insert(pActor->formID); // whoever wants that gets it: no weapon, no jumps
            continue;
        }
        if (cSettings.NpcArmsByDistanceEnabled && cNow >= pFighter->NextLook)
            LookAtArms(pActor, *pFighter, cNow);
        Land(pActor, *pFighter, cNow);
        if (pFighter->JumpedAt != Clock::time_point{})
        {
            Fly(pActor, *pFighter, cNow);
            continue;
        }
        if (cSettings.NpcDodgeEnabled && cNow >= pFighter->NextDodge)
        {
            for (Actor* pAttacker : attackers)
            {
                if (pAttacker != pActor && Flat(pAttacker->position, pActor->position) < kThreat && std::abs(pAttacker->position.z - pActor->position.z) < kHeight && std::abs(SideOf(pAttacker, pActor->position)) < kThreatAngle && IsHostileTo(pActor, pAttacker))
                {
                    ThinkOfDodge(pActor, *pFighter, pAttacker, cNow);
                    break;
                }
            }
        }
        if (cSettings.NpcJumpAttackEnabled && cNow >= pFighter->NextJump)
            ThinkOfJump(pActor, *pFighter, cNow);
    }
    std::erase_if(m_fighters, [&](const auto& acOne) { return cNow - acOne.second.Seen > kForget; });
    std::scoped_lock _(s_fistsLock);
    s_fistfighters = std::move(fistfighters);
}

void NpcMovesService::LookAtArms(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    aFighter.NextLook = aNow + 500ms;
    const int32_t cHolds = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, apActor, 1);
    const int32_t cBefore = std::exchange(aFighter.Holds, cHolds);
    const Actor* pTarget = apActor->GetCombatTarget();
    if (cBefore >= 0 && pTarget && std::strcmp(NameOfArms(cBefore), NameOfArms(cHolds)) != 0)
        spdlog::info("NPC moves: {:X} takes {} instead of {}, {:.0f} away", apActor->formID, NameOfArms(cHolds), NameOfArms(cBefore), Flat(apActor->position, pTarget->position));
}

void NpcMovesService::TestArms(uint32_t aFormId) noexcept
{
    s_watched = aFormId;
}

void NpcMovesService::ThinkOfDodge(Actor* apActor, Fighter& aFighter, const Actor* apAttacker, Clock::time_point aNow) noexcept
{
    const bool cWants = Dice(100) < ChanceOf(apActor, kDodgeLeast, kDodgeMost), cCan = apActor->GetActorValue(ActorValueInfo::kStamina) >= kDodgeStamina;
    const char* pHeld = WhatHolds(apActor);
    if (apActor->formID == s_watched)
        spdlog::info("NPC moves: {:X} sees a blow coming, wants {}, stamina {}, held by {}", apActor->formID, cWants, cCan, pHeld ? pHeld : "nothing");
    if (!cWants || !cCan || pHeld)
        return;
    const int cDice = Dice(5); // to the side twice as often as back
    const uint8_t cWay = cDice < 2 ? Way::kLeft : cDice < 4 ? Way::kRight : Way::kBack;
    const bool cDodges = Dodge(apActor, aFighter, cWay, aNow);
    spdlog::info("NPC moves: {:X} (level {}) dodges {:X}, {:.0f} away, way {}: {}", apActor->formID, apActor->GetLevel(), apAttacker->formID, Flat(apActor->position, apAttacker->position), cWay, cDodges);
}

bool NpcMovesService::Dodge(Actor* apActor, Fighter& aFighter, uint8_t aWay, Clock::time_point aNow) noexcept
{
    aFighter.NextDodge = aNow + Pause(kNextDodge, kNextDodgeMore);
    const char* pMove = m_world.ctx().at<CombatMovesService>().DodgeAs(apActor, aFighter.Id, aWay);
    if (!pMove)
        return false;
    Spend(apActor, kDodgeStamina);
    return true;
}

void NpcMovesService::ThinkOfJump(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    const Actor* pTarget = apActor->GetCombatTarget();
    const float cAway = pTarget ? Flat(apActor->position, pTarget->position) : 0.f;
    const bool cIsAhead = pTarget && std::abs(apActor->position.z - pTarget->position.z) < kHeight && std::abs(SideOf(apActor, pTarget->position)) < kJumpAngle;
    const bool cIsInReach = cIsAhead && cAway >= kJumpFrom && cAway <= kJumpTo;
    const bool cIsInFlipReach = cIsAhead && cAway >= kFlipFrom && cAway <= kFlipTo && m_world.GetServerSettings().DoubleJumpEnabled && m_fighters.size() <= kFlipCrowd;
    const bool cCanFlip = !std::exchange(aFighter.IsInFlipReach, cIsInFlipReach) && cIsInFlipReach && aNow >= m_nextFlip;
    if ((!std::exchange(aFighter.IsInReach, cIsInReach) && cIsInReach) || cCanFlip)
    {
        // Fists, swords, daggers, axes, maces and the big ones. From 7 on bows, staffs and spells
        const int32_t cHolds = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, apActor, 1);
        const bool cWants = Dice(100) < (cCanFlip ? ChanceOf(apActor, kFlipLeast, kFlipMost) : ChanceOf(apActor, kJumpLeast, kJumpMost)) && aNow >= m_nextJump;
        if (!cWants || cHolds < 0 || cHolds > 6 || pTarget->IsDead() || apActor->GetActorValue(ActorValueInfo::kStamina) < kJumpStamina || WhatHolds(apActor) || !Ask<bool, Actor, TESObjectREFR*>("Actor", "HasLOS", false, apActor, const_cast<Actor*>(pTarget)))
        {
            if (!cCanFlip) // up close they may still jump
                aFighter.NextJump = aNow + Pause(kNoJump, kNoJump);
            return;
        }
        Jump(apActor, aFighter, pTarget, cCanFlip, aNow);
    }
}

bool NpcMovesService::Jump(Actor* apActor, Fighter& aFighter, const Actor* apTarget, bool aFlips, Clock::time_point aNow) noexcept
{
    const float cAway = Flat(apActor->position, apTarget->position), cSpeed = apActor->GetSpeed();
    aFighter.NextJump = aNow + Pause(kNextJump, kNextJumpMore);
    const bool cJumps = Act(apActor, kJump);
    if (cJumps)
    {
        aFighter.JumpedAt = m_nextJump = aNow;
        m_nextJump += kNextOfAll;
        aFighter.HasStruck = aFighter.HasFlipped = false;
        aFighter.WantsFlip = aFlips;
        if (aFlips)
            m_nextFlip = aNow + kNextOfAllFlips;
        aFighter.NextLanding = aNow + kLandsAfter;
        aFighter.LandsUntil = aNow + kLandsWithin;
        Spend(apActor, kJumpStamina);
        Rise(apActor);
        Throw(apActor, apTarget->position, cAway - kLandsBefore, aFlips ? kInAirTwice : kInAir);
    }
    spdlog::info("NPC moves: {:X} (level {}) jumps at {:X}, {:.0f} away, speed {:.0f}{}: {}", apActor->formID, apActor->GetLevel(), apTarget->formID, cAway, cSpeed, aFlips ? ", wants a flip" : "", cJumps);
    return cJumps;
}

// Nobody else tells them that they are down again, and they would keep the pose. It can come back when a blow in the air ends
void NpcMovesService::Land(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    if (aNow > aFighter.LandsUntil || aNow < aFighter.NextLanding || !IsOnGround(apActor) || !IsDoing(apActor, "bInJumpState"))
        return;
    aFighter.NextLanding = aNow + kLandsAgain;
    const bool cLands = Act(apActor, kLand);
    spdlog::info("NPC moves: {:X} lands {}, {} ms before it doesn't matter", apActor->formID, cLands, std::chrono::duration_cast<std::chrono::milliseconds>(aFighter.LandsUntil - aNow).count());
}

void NpcMovesService::Fly(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    const auto cSince = aNow - aFighter.JumpedAt;
    const bool cHasPose = IsDoing(apActor, "bInJumpState"), cIsOnGround = IsOnGround(apActor), cIsInAir = cHasPose || !cIsOnGround;
    if (aFighter.WantsFlip && !aFighter.HasFlipped && cSince >= kFlipsAfter)
    {
        aFighter.HasFlipped = true;
        aFighter.WantsFlip = m_world.ctx().at<CombatMovesService>().FlipAs(apActor, aFighter.Id);
        spdlog::info("NPC moves: {:X} flips in the air {}, after {} ms", apActor->formID, aFighter.WantsFlip, std::chrono::duration_cast<std::chrono::milliseconds>(cSince).count());
    }
    if (!aFighter.HasStruck && !cIsOnGround && cSince >= (aFighter.WantsFlip ? kFlipStrikesAfter : kStrikesAfter))
    {
        const bool cStrikes = apActor->actorState.GetAttackState() || Act(apActor, kRightAttack);
        if (!cStrikes && aFighter.WantsFlip) // still turning over, so again in a moment
            return;
        aFighter.HasStruck = true;
        const Actor* pTarget = apActor->GetCombatTarget();
        spdlog::info("NPC moves: {:X} strikes in the air {}, after {} ms, {:.0f} away", apActor->formID, cStrikes, std::chrono::duration_cast<std::chrono::milliseconds>(cSince).count(), pTarget ? Flat(apActor->position, pTarget->position) : -1.f);
    }
    if (cSince >= kJumpOver || (cSince >= kStrikesAfter * 2 && !cIsInAir) || (cIsOnGround && aNow >= aFighter.NextLanding))
    {
        if (!aFighter.HasStruck)
            spdlog::info("NPC moves: {:X} never got off the ground", apActor->formID);
        aFighter.JumpedAt = {};
    }
}

bool NpcMovesService::HopOff(Actor* apActor, const NiPoint3& acTo, float aFar, float aHigh) noexcept
{
    if (!BodyOf(apActor) || Flat(apActor->position, acTo) < 1.f)
        return false;
    const bool cShows = Act(apActor, kJump); // without the move they still go, as if thrown
    Rise(apActor, aHigh > 0.f ? aHigh : kJumpHeight);
    Throw(apActor, acTo, aFar, kInAir);
    m_hops[apActor->formID] = Clock::now();
    spdlog::info("NPC moves: {:X} jumps off where they're stuck, {:.0f} on, {:.0f} high, shown {}", apActor->formID, aFar, aHigh > 0.f ? aHigh : kJumpHeight, cShows);
    return true;
}

void NpcMovesService::TestJump(uint32_t aFormId, bool aFlips) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    const Actor* pTarget = pActor && pActor->GetNiNode() ? pActor->GetCombatTarget() : nullptr;
    if (!pActor || !pActor->GetNiNode())
        return;
    if (!pTarget)
        pTarget = PlayerCharacter::Get();
    Fighter& fighter = m_fighters[aFormId];
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
    {
        if (m_world.get<FormIdComponent>(entity).Id == aFormId)
            fighter.Id = m_world.get<LocalComponent>(entity).Id;
    }
    Jump(pActor, fighter, pTarget, aFlips, Clock::now());
}

void NpcMovesService::TestDodge(uint32_t aFormId, uint8_t aWay) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pActor || !pActor->GetNiNode())
        return;
    Fighter& fighter = m_fighters[aFormId];
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
    {
        if (m_world.get<FormIdComponent>(entity).Id == aFormId)
            fighter.Id = m_world.get<LocalComponent>(entity).Id;
    }
    spdlog::info("NPC moves: {:X} dodges for a test, way {}, server id {:X}: {}", aFormId, aWay, fighter.Id, fighter.Id && Dodge(pActor, fighter, aWay, Clock::now()));
}
