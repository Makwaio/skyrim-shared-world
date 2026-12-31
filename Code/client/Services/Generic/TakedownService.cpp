#include <TiltedOnlinePCH.h>

#include <Services/BrawlService.h>
#include <Services/BrawlTools.h>
#include <Services/TakedownService.h>
#include <Services/TransportService.h>
#include <Services/WorldActorsService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/TakedownEndedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyBrawl.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/NotifyTakedown.h>
#include <Messages/RequestTakedown.h>

#include <Interface/UI.h>

#include <mutex>
#include <random>

using namespace BrawlTools;

namespace
{
constexpr float kNear = 130.f;                         // from here on they go the last steps by themselves
constexpr float kFollows = 190.f;                      // and give up if the victim gets away further than that
constexpr float kBehind = 70.f * kPi / 180.f;
constexpr float kApart = 17.f;                         // how far behind the victim's back, as the animations are drawn
constexpr float kOnGround = 1.34f, kOff = 4.42f, kEnds = 4.98f;
constexpr std::array<float, 6> kStabAt{0.55f, 2.05f, 2.45f, 2.85f, 3.25f, 3.80f}; // of the animations
constexpr float kPlayerStab = 0.14f, kPlayerLast = 0.4f; // of all of a player's health
constexpr int kShakes = 8;                             // presses until a player is free, from the first moment on
constexpr auto kAnswerIn = 1500ms;
constexpr uint32_t kIronDagger = 0x1397E;
// In an open fight
constexpr float kGripFar = 52.f;                       // where whoever is held stands, as the animations are drawn
constexpr float kFront = 100.f * kPi / 180.f;          // they have to look about that way
constexpr float kHolds = 1.1f, kLetsGo = 0.6f;         // so long they only hold, and so long after that the hands let go
constexpr float kLunge = 180.f, kLungeOn = 260.f;        // thieves in a fight come from further away than kNear and kFollows
constexpr int kShoves = 4;                             // presses until a player is loose
constexpr float kWeak = 0.4f;                          // with so much of their health somebody can be finished
constexpr float kThrowHarm = 0.12f;                    // of all of their health

std::mutex s_busyLock;
std::vector<uint32_t> s_busy; // the lock above. Twice if somebody is in two

struct HitData
{
    uint8_t pad0[0x50];
    float Total, Physical;
};
thread_local const Actor* s_pStabbed{};
thread_local float s_harm{};
float s_eased = 1.f; // how much less (or more) a stab has to weigh on this difficulty so that a player loses what they should


bool IsOut(const Actor* apActor) noexcept
{
    return IsActor("IsWeaponDrawn", apActor);
}

// A dagger in the right hand. Whoever has none gets a plain one, a thief without a knife is none
void TakeDagger(Actor* apActor) noexcept
{
    constexpr int32_t kRight = 1, kDagger = 2;
    if (Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", -1, apActor, static_cast<int32_t>(kRight)) != kDagger)
    {
        TESForm* pDagger = TESForm::GetById(kIronDagger);
        const void* pEquip = World::Get().ctx().at<PapyrusService>().Get("Actor", "EquipItem");
        if (pDagger && pEquip)
        {
            const PapyrusFunction<void, Actor, TESForm*, bool, bool> cEquip(pEquip); // puts one into their pockets if there is none
            cEquip(apActor, std::move(pDagger), false, true);
        }
    }
    if (!IsOut(apActor))
        apActor->SetWeaponDrawnEx(true);
}

bool IsGone(Actor* apActor) noexcept
{
    return !apActor || !apActor->GetNiNode() || apActor->IsDisabled() || !apActor->currentProcess;
}

Actor* Get(uint32_t aId) noexcept
{
    return Cast<Actor>(TESForm::GetById(aId));
}
} // namespace

TakedownService::TakedownService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&TakedownService::OnUpdate>(this);
    m_notifyConnection = aDispatcher.sink<NotifyTakedown>().connect<&TakedownService::OnNotify>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&TakedownService::OnDisconnected>(this);
}

bool TakedownService::IsBusy(const Actor* apActor) noexcept
{
    if (!apActor)
        return false;
    std::scoped_lock _(s_busyLock);
    return std::find(s_busy.begin(), s_busy.end(), apActor->formID) != s_busy.end();
}

void TakedownService::Mark(uint32_t aId, bool aIsBusy) noexcept
{
    std::scoped_lock _(s_busyLock);
    const auto cIt = std::find(s_busy.begin(), s_busy.end(), aId);
    if (aIsBusy)
        s_busy.push_back(aId);
    else if (cIt != s_busy.end())
        s_busy.erase(cIt);
}

bool TakedownService::Weigh(const Actor* apVictim, void* apHit) noexcept
{
    if (!apVictim || !apHit || s_pStabbed != apVictim)
        return false;
    auto& hit = *static_cast<HitData*>(apHit);
    hit.Total = hit.Physical = s_harm;
    return true;
}

void TakedownService::Send(uint8_t aKind, const Actor* apBy, const Actor* apVictim, bool aIsDead) noexcept
{
    RequestTakedown request{};
    request.Kind = aKind;
    request.IsDead = aIsDead;
    if (aKind != RequestTakedown::kHello)
    {
        const auto cBy = apBy ? ServerIdOf(apBy) : std::nullopt, cVictim = apVictim ? ServerIdOf(apVictim) : std::nullopt;
        if (!cBy)
            return;
        request.ById = *cBy;
        request.VictimId = cVictim.value_or(0);
    }
    m_transport.Send(request);
}

bool TakedownService::IsInReach(Actor* pWho, Actor* pVictim) const noexcept
{
    if (!m_isOn || pWho == pVictim || IsGone(pWho) || IsGone(pVictim) || pWho->GetExtension()->IsPlayer() || pWho->GetExtension()->IsRemote())
        return false;
    for (Actor* pActor : {pWho, pVictim})
    {
        if (!CanBeHeld(pActor) || pActor->actorState.IsKnockedDown() || pActor->actorState.IsSwimming() || BrawlService::IsHeld(pActor))
            return false;
    }
    return Far(pWho->position, pVictim->position) <= (m_fighters.contains(pWho->formID) ? kLunge : kNear) && std::abs(pWho->position.z - pVictim->position.z) <= 60.f;
}

bool TakedownService::CanTakeDown(const Actor* apWho, const Actor* apVictim) const noexcept
{
    auto* pWho = const_cast<Actor*>(apWho);
    auto* pVictim = const_cast<Actor*>(apVictim);
    if (!IsInReach(pWho, pVictim))
        return false;
    if (std::abs(Beside(pVictim, pWho->position)) > kPi - kBehind)
        return true;
    return !IsActor("IsInCombat", pVictim) && !Ask<bool, Actor, Actor*>("Actor", "IsDetectedBy", true, pWho, pVictim);
}

bool TakedownService::Start(Actor* apWho, Actor* apVictim) noexcept
{
    if (!CanTakeDown(apWho, apVictim) || !ServerIdOf(apWho) || !ServerIdOf(apVictim))
        return false;
    Approach(apWho, apVictim, 0);
    return true;
}

void TakedownService::Approach(Actor* apWho, Actor* apVictim, uint8_t aHow) noexcept
{
    const float cApart = std::max(30.f, Far(apWho->position, apVictim->position));
    m_sneaking.push_back({apWho->formID, apVictim->formID, Clock::now(), std::clamp((apVictim->position.z - apWho->position.z) / cApart, -0.5f, 0.5f)});
    m_sneaking.back().How = aHow;
    Mark(apWho->formID, true);
    Tell(apWho, "attackStop");
    Tell(apWho, "moveStop");
    KeepStill(apWho, true);
    if (aHow)
        Perform(NotifyBrawl::kStart, BrawlMove::kGrab, apWho, nullptr);
    else
        TakeDagger(apWho);
    spdlog::info("Takedown: {:X} {} {:X}", apWho->formID, aHow ? "reaches for" : "goes for", apVictim->formID);
}

void TakedownService::Perform(uint8_t aKind, uint8_t aMove, const Actor* apBy, const Actor* apVictim, uint32_t aAmount) noexcept
{
    const auto cBy = apBy ? ServerIdOf(apBy) : std::nullopt, cVictim = apVictim ? ServerIdOf(apVictim) : std::nullopt;
    if (!cBy)
        return;
    NotifyBrawl does{};
    does.Kind = aKind;
    does.Move = aMove;
    does.ById = *cBy;
    does.TargetId = cVictim.value_or(0);
    does.Amount = aAmount;
    m_dispatcher.trigger(does);
}

bool TakedownService::Grab(Actor* apWho, Actor* apVictim) noexcept
{
    if (!IsInReach(apWho, apVictim) || !ServerIdOf(apWho) || !ServerIdOf(apVictim) || std::abs(Beside(apVictim, apWho->position)) > kFront)
        return false;
    // To the side where there is room, and if there is none nobody is thrown
    static std::minstd_rand s_random{std::random_device{}()};
    const float cYaw = std::atan2(apVictim->position.x - apWho->position.x, apVictim->position.y - apWho->position.y);
    uint8_t how = s_random() & 1 ? BrawlMove::kHipLeft : BrawlMove::kHipRight;
    if (!BrawlService::HasRoom(apWho, how, cYaw))
        how = how == BrawlMove::kHipLeft ? BrawlMove::kHipRight : BrawlMove::kHipLeft;
    if (!BrawlService::HasRoom(apWho, how, cYaw))
        return false;
    Approach(apWho, apVictim, how);
    return true;
}

// Thieves of this game who are in an open fight, now and then
void TakedownService::WatchFighters() noexcept
{
    const auto cNow = Clock::now();
    if (!m_isOn || cNow < m_nextFight)
        return;
    m_nextFight = cNow + 250ms;
    static std::minstd_rand s_random{std::random_device{}()};
    const auto cIn = [&](int aLeast, int aMost) { return cNow + std::chrono::milliseconds(std::uniform_int_distribution<int>(aLeast, aMost)(s_random)); };
    std::erase_if(m_fighters, [&](const auto& acOne) { return !acOne.second.IsTest && cNow - acOne.second.Next > 60s; });
    const auto& cTags = m_world.ctx().at<WorldActorsService>();
    std::vector<Actor*> fight;
    for (const auto cEntity : m_world.view<FormIdComponent, LocalComponent>())
    {
        const uint32_t cId = m_world.get<FormIdComponent>(cEntity).Id;
        const auto cKnown = m_fighters.find(cId);
        if (!(cKnown != m_fighters.end() && cKnown->second.IsTest) && cTags.GetSpawnTag(cId).ModId != NotifySpawnEnemies::kThiefTag)
            continue;
        if (Actor* pActor = Get(cId); !IsGone(pActor) && !pActor->IsDead() && !pActor->GetExtension()->IsPlayer() && !pActor->GetExtension()->IsRemote() && pActor->IsInCombat())
            fight.push_back(pActor);
    }
    for (Actor* pActor : fight)
    {
        Fighter& fighter = m_fighters.try_emplace(pActor->formID, Fighter{cIn(1500, 4000)}).first->second;
        Actor* pFoe = pActor->GetCombatTarget();
        if (pFoe && pFoe->GetExtension()->IsPlayer() && (pFoe->actorState.IsKnockedDown() || pFoe->actorState.IsBleedingOut())) // let them get up first
            fighter.Next = std::max(fighter.Next, cNow + 3s);
        if (cNow < fighter.Next || !pFoe || IsBusy(pActor) || IsBusy(pFoe) || IsVariable(pActor, "IsStaggering") || !IsInReach(pActor, pFoe))
            continue;
        const float cAll = std::max(1.f, pFoe->GetActorPermanentValue(ActorValueInfo::kHealth)), cHas = pFoe->GetActorValue(ActorValueInfo::kHealth);
        if (cHas <= cAll * kWeak && ServerIdOf(pActor) && ServerIdOf(pFoe))
        {
            Approach(pActor, pFoe, 0); // round to their back, wherever they look
            fighter.Next = cIn(8000, 12000);
        }
        else
        {
            // Players lie for some seconds, and then they get a while on their feet
            const bool cIsPlayer = pFoe->GetExtension()->IsPlayer();
            fighter.Next = Grab(pActor, pFoe) ? cIn(cIsPlayer ? 14000 : 8000, cIsPlayer ? 20000 : 13000) : cIn(400, 900);
        }
    }
}

// It never began
void TakedownService::Fail(size_t aSneaking) noexcept
{
    const Sneaking cOne = m_sneaking[aSneaking];
    m_sneaking.erase(m_sneaking.begin() + aSneaking);
    Mark(cOne.By, false);
    if (Actor* pBy = Get(cOne.By); !IsGone(pBy))
    {
        pBy->flags &= ~kNothingPushes;
        KeepStill(pBy, false);
    }
    spdlog::info("Takedown: {:X} didn't get to {:X}", cOne.By, cOne.Victim);
    m_dispatcher.trigger(TakedownEndedEvent{cOne.By, cOne.Victim, false});
}

// Round to their back and right up to it, faster than anybody walks
void TakedownService::WatchSneaking() noexcept
{
    const auto cNow = Clock::now();
    const float cStep = std::clamp(std::chrono::duration<float>(cNow - m_lastFrame).count(), 0.f, 0.1f);
    for (size_t i = m_sneaking.size(); i-- > 0;)
    {
        Sneaking& one = m_sneaking[i];
        Actor* pBy = Get(one.By);
        Actor* pVictim = Get(one.Victim);
        const float cFor = std::chrono::duration<float>(cNow - one.Since).count();
        const auto cIsLost = [](Actor* apActor) { return IsGone(apActor) || apActor->IsDead() || apActor->actorState.IsKnockedDown() || apActor->actorState.IsBleedingOut(); };
        const float cFar = pBy && pVictim ? Far(pBy->position, pVictim->position) : 1000.f;
        if (cIsLost(pBy) || cIsLost(pVictim) || cFar > (m_fighters.contains(one.By) ? kLungeOn : kFollows) || (one.HasAsked ? cNow - one.AskedAt > kAnswerIn : cFor > 2.2f) || IsVariable(pBy, "IsStaggering"))
        {
            Fail(i);
            continue;
        }
        const float cApart = (one.How ? kGripFar : kApart) * 0.5f * (SizeOf(pBy) + SizeOf(pVictim));
        const float cRound = one.How ? 0.f : Wrap(Beside(pVictim, pBy->position) + kPi); // 0: right behind them, or right where they come from
        const float cTurned = cRound - std::clamp(cRound, -6.f * cStep, 6.f * cStep);
        const float cGoal = std::abs(cTurned) > 0.4f ? std::max(50.f, std::min(cFar, 70.f)) : cApart;
        const float cNext = cFar + std::clamp(cGoal - cFar, -280.f * cStep, 280.f * cStep);
        const float cWay = one.How ? std::atan2(pBy->position.x - pVictim->position.x, pBy->position.y - pVictim->position.y) : pVictim->rotation.z + kPi + cTurned;
        NiPoint3 to = pVictim->position;
        to.x += std::sin(cWay) * cNext;
        to.y += std::cos(cWay) * cNext;
        to.z -= one.Slope * cNext;
        pBy->flags |= kNothingPushes;
        pBy->ForcePosition(to);
        pBy->SetRotation(0.f, 0.f, cWay + kPi);
        if (one.HasAsked || cNext > cApart + 5.f || std::abs(cTurned) > 0.2f || (one.How ? cFor < 0.2f : !IsOut(pBy) && cFor < 1.2f))
            continue;
        RequestTakedown request{};
        request.Kind = RequestTakedown::kStart;
        const auto cBy = ServerIdOf(pBy), cVictim = ServerIdOf(pVictim);
        if (!cBy || !cVictim)
        {
            Fail(i);
            continue;
        }
        request.ById = *cBy;
        request.VictimId = *cVictim;
        request.How = one.How;
        request.Yaw = one.How ? Wrap(cWay + kPi) : pVictim->rotation.z;
        request.Slope = one.Slope;
        request.X = pVictim->position.x - std::sin(request.Yaw) * cApart;
        request.Y = pVictim->position.y - std::cos(request.Yaw) * cApart;
        request.Z = pVictim->position.z - one.Slope * cApart;
        m_transport.Send(request);
        one.HasAsked = true;
        one.AskedAt = cNow;
    }
}

void TakedownService::Stab(Takedown& aOne) noexcept
{
    Actor* pBy = Get(aOne.By);
    Actor* pVictim = Get(aOne.Victim);
    const bool cIsLast = aOne.Stabs + 1u >= kStabAt.size();
    ++aOne.Stabs;
    Hear(pVictim, BrawlTools::kStabs, 1.f);
    if (pVictim->IsDead() || pVictim->GetExtension()->IsRemote())
        return;
    // The victim's own game does the harm. It ignores blows while somebody is falling
    const bool cIsPlayer = pVictim == PlayerCharacter::Get();
    const float cAll = std::max(1.f, pVictim->GetActorPermanentValue(ActorValueInfo::kHealth)), cHas = pVictim->GetActorValue(ActorValueInfo::kHealth);
    if (cIsPlayer)
        s_harm = cAll * (cIsLast ? kPlayerLast : kPlayerStab) * s_eased;
    else
        s_harm = cIsLast ? cHas * 3.f + 100.f : std::clamp(cAll * 0.17f, 0.f, std::max(0.f, cHas * 0.4f)); // nobody outlives the last one, and nobody dies before it
    using THit = void(Actor*, Actor*, void*, bool);
    POINTER_SKYRIMSE(THit, s_hit, 38627);
    s_pStabbed = pVictim;
    s_hit.Get()(pBy, pVictim, nullptr, false);
    s_pStabbed = nullptr;
    if (cIsPlayer && !cIsLast && !pVictim->IsDead())
    {
        // The difficulty makes the blow bigger or smaller: what's too much is given back right away, and the next one is weighed for it
        const float cWanted = cAll * kPlayerStab, cTook = cHas - pVictim->GetActorValue(ActorValueInfo::kHealth);
        if (cTook > 1.f && s_harm > 1.f)
            s_eased = std::clamp(cWanted / cTook * s_eased, 0.1f, 4.f);
        if (cTook > cWanted + 1.f)
            pVictim->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, cHas - cWanted); // this sets what is left
    }
    if (cIsLast && !cIsPlayer && !pVictim->IsDead())
    {
        if (const void* pKill = World::Get().ctx().at<PapyrusService>().Get("Actor", "Kill")) // whoever may not die stays alive in here too
        {
            const PapyrusFunction<void, Actor, Actor*> cKill(pKill);
            cKill(pVictim, std::move(pBy));
        }
    }
    aOne.HasKilled = pVictim->IsDead();
    spdlog::info("Takedown: stab {} of {:X}, {:.0f} of {:.0f}{}", aOne.Stabs, aOne.Victim, cHas, cAll, aOne.HasKilled ? ", dead" : "");
}

// Held from the front and thrown. Every game shows it as it shows what another player does, the victim's own game does the harm
bool TakedownService::WatchThrow(Takedown& aOne) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Actor* pBy = Get(aOne.By);
    Actor* pVictim = Get(aOne.Victim);
    const BrawlMove& cMove = kBrawlMoves[aOne.How];
    const float cFor = std::chrono::duration<float>(Clock::now() - aOne.Since).count(), cLands = kHolds + cMove.At[0];
    const bool cIsOwn = pBy && !pBy->GetExtension()->IsRemote();
    const auto cLost = [](Actor* apActor) { return IsGone(apActor) || apActor->IsDead() || apActor->actorState.IsKnockedDown() || apActor->actorState.IsBleedingOut(); };
    const bool cIsHurt = cIsOwn && cFor > 0.3f && cFor < kHolds + kLetsGo && IsVariable(pBy, "IsStaggering"); // whoever helps the victim
    if (cLost(pBy) || (aOne.Did < 3 && cLost(pVictim)) || cIsHurt || cFor > kHolds + cMove.Seconds || (aOne.ShovedAt > 0.f && cFor > aOne.ShovedAt + kBrawlMoves[BrawlMove::kPushedOff].Seconds))
    {
        if (cIsOwn)
            Send(RequestTakedown::kStop, pBy, pVictim, pVictim && pVictim->IsDead());
        End(aOne, false);
        return false;
    }
    if (aOne.ShovedAt > 0.f)
        return true;
    const float cPart = std::clamp(cFor / 0.15f, 0.25f, 1.f);
    pBy->flags |= kNothingPushes;
    NiPoint3 to = pBy->position;
    to.x += (aOne.At.x - to.x) * cPart;
    to.y += (aOne.At.y - to.y) * cPart;
    to.z += (aOne.At.z - to.z) * cPart;
    pBy->ForcePosition(to);
    pBy->SetRotation(0.f, 0.f, aOne.Yaw);
    if (!aOne.Did)
    {
        aOne.Did = 1;
        Perform(NotifyBrawl::kHeld, BrawlMove::kGrab, pBy, pVictim);
        Perform(NotifyBrawl::kStart, BrawlMove::kHold, pBy, pVictim);
    }
    if (aOne.Did == 1 && cFor >= kHolds)
    {
        aOne.Did = 2;
        Perform(NotifyBrawl::kStart, aOne.How, pBy, pVictim);
    }
    if (aOne.Did == 2 && cFor >= cLands)
    {
        aOne.Did = 3;
        Perform(NotifyBrawl::kFreed, aOne.How, pBy, pVictim);
        const float cAll = std::max(1.f, pVictim->GetActorPermanentValue(ActorValueInfo::kHealth)), cHas = pVictim->GetActorValue(ActorValueInfo::kHealth);
        if (pVictim == pPlayer)
            Perform(NotifyBrawl::kStrike, aOne.How, pBy, pVictim, static_cast<uint32_t>(cAll * kThrowHarm * 100.f));
        else if (!pVictim->GetExtension()->IsPlayer()) // another player falls in their own game, and says so
        {
            if (!pVictim->GetExtension()->IsRemote())
            {
                using THit = void(Actor*, Actor*, void*, bool);
                POINTER_SKYRIMSE(THit, s_hit, 38627);
                s_harm = std::clamp(cAll * kThrowHarm, 0.f, std::max(0.f, cHas * 0.5f)); // nobody dies of it
                s_pStabbed = pVictim;
                s_hit.Get()(pBy, pVictim, nullptr, false);
                s_pStabbed = nullptr;
            }
            Perform(NotifyBrawl::kEffect, aOne.How, pBy, pVictim, cMove.Does);
        }
        spdlog::info("Takedown: {:X} has thrown {:X}, {:.0f} of {:.0f}, now {:.0f}", aOne.By, aOne.Victim, cHas, cAll, pVictim->GetActorValue(ActorValueInfo::kHealth));
    }
    return true;
}

bool TakedownService::Watch(Takedown& aOne) noexcept
{
    if (aOne.How)
        return WatchThrow(aOne);
    Actor* pBy = Get(aOne.By);
    Actor* pVictim = Get(aOne.Victim);
    const float cFor = std::chrono::duration<float>(Clock::now() - aOne.Since).count();
    const bool cIsOwn = pBy && !pBy->GetExtension()->IsRemote();
    const auto cStop = [&](bool aIsThrownOff)
    {
        if (cIsOwn)
            Send(RequestTakedown::kStop, pBy, pVictim, pVictim && pVictim->IsDead());
        End(aOne, aIsThrownOff);
        return false;
    };
    if (IsGone(pBy) || IsGone(pVictim) || pBy->IsDead() || pBy->actorState.IsKnockedDown() || pBy->actorState.IsBleedingOut() || (pVictim->IsDead() && !aOne.Stabs))
        return cStop(false);
    if (cIsOwn && cFor > 0.3f && IsVariable(pBy, "IsStaggering"))
        return cStop(false);
    if (cFor > kEnds)
        return cStop(false);

    // Both where the animations are drawn for them to be
    const float cPart = std::clamp(cFor / 0.15f, 0.25f, 1.f);
    const auto cPut = [&](Actor* apActor, const NiPoint3& acAt, float aYaw)
    {
        apActor->flags |= kNothingPushes;
        const NiPoint3 cIs = apActor->position;
        if (std::hypot(acAt.x - cIs.x, acAt.y - cIs.y, acAt.z - cIs.z) > 0.3f)
        {
            NiPoint3 to{};
            to.x = cIs.x + (acAt.x - cIs.x) * cPart;
            to.y = cIs.y + (acAt.y - cIs.y) * cPart;
            to.z = cIs.z + (acAt.z - cIs.z) * cPart;
            apActor->ForcePosition(to);
        }
        apActor->SetRotation(0.f, 0.f, aYaw);
    };
    cPut(pBy, aOne.At, aOne.Yaw);
    if (!pVictim->IsDead() && !aOne.IsOver)
    {
        const float cApart = kApart * 0.5f * (SizeOf(pBy) + SizeOf(pVictim));
        NiPoint3 at = aOne.At;
        at.x += std::sin(aOne.Yaw) * cApart;
        at.y += std::cos(aOne.Yaw) * cApart;
        at.z += aOne.Slope * cApart;
        cPut(pVictim, at, aOne.Yaw - Wrap(aOne.Yaw - aOne.VictimYaw) * (1.f - std::clamp(cFor / 0.15f, 0.f, 1.f)));
    }

    // What it sounds like
    struct Noise
    {
        float At;
        Sound What;
        float Loud;
    };
    constexpr std::array<Noise, 11> cNoises{{{0.30f, kCloth, 1.f}, {0.34f, kStruggles, 0.8f}, {0.80f, kPullsOut, 0.9f}, {1.00f, kStruggles, 0.7f}, {kOnGround, kLands, 1.f}, {1.70f, kStruggles, 0.8f}, {2.22f, kPullsOut, 0.8f}, {2.62f, kPullsOut, 0.8f},
                                             {3.02f, kPullsOut, 0.8f}, {3.44f, kPullsOut, 0.8f}, {4.20f, kPullsOut, 1.f}}};
    for (; aOne.Heard < cNoises.size() && cFor >= cNoises[aOne.Heard].At; ++aOne.Heard)
    {
        if (cNoises[aOne.Heard].What != kStruggles || !pVictim->IsDead())
            Hear(pVictim, cNoises[aOne.Heard].What, cNoises[aOne.Heard].Loud);
    }
    if (aOne.Stabs < kStabAt.size() && cFor >= kStabAt[aOne.Stabs])
        Stab(aOne);
    if (cFor > kOff && !aOne.IsOver) // whoever got through it lies there until the thief is off
    {
        aOne.IsOver = true;
        if (!pVictim->IsDead())
        {
            pVictim->flags &= ~kNothingPushes;
            m_world.ctx().at<BrawlService>().StandLater(pVictim, 700ms); // they fall out of the pose they lie in
            pVictim->currentProcess->KnockExplosion(pVictim, &pVictim->position, 0.f);
        }
    }
    return true;
}

void TakedownService::End(const Takedown& acOne, bool aIsThrownOff) noexcept
{
    Mark(acOne.By, false);
    if (acOne.ShovedAt <= 0.f) // else they are free already
        Mark(acOne.Victim, false);
    Actor* pBy = Get(acOne.By);
    Actor* pVictim = Get(acOne.Victim);
    if (acOne.How)
    {
        if (pBy && pVictim && acOne.Did && acOne.Did < 3 && acOne.ShovedAt <= 0.f)
            Perform(NotifyBrawl::kFreed, acOne.How, pBy, pVictim);
        if (!IsGone(pBy))
        {
            pBy->flags &= ~kNothingPushes;
            if (!pBy->IsDead())
            {
                Tell(pBy, kBrawlOut);
                if (!pBy->GetExtension()->IsRemote())
                    KeepStill(pBy, false);
            }
        }
        spdlog::info("Takedown: {:X} is done with throwing {:X}, step {}{}", acOne.By, acOne.Victim, acOne.Did, acOne.ShovedAt > 0.f ? ", shoved off" : "");
        m_dispatcher.trigger(TakedownEndedEvent{acOne.By, acOne.Victim, pVictim && pVictim->IsDead()});
        return;
    }
    const float cFor = std::chrono::duration<float>(Clock::now() - acOne.Since).count();
    if (!IsGone(pBy))
    {
        pBy->flags &= ~kNothingPushes;
        if (!pBy->IsDead())
        {
            Tell(pBy, kBrawlOut);
            if (!pBy->GetExtension()->IsRemote())
            {
                KeepStill(pBy, false);
                if (aIsThrownOff)
                    Stagger(pBy, 1.f);
            }
        }
    }
    const bool cIsDead = pVictim && pVictim->IsDead();
    if (!IsGone(pVictim) && !cIsDead)
    {
        pVictim->flags &= ~kNothingPushes;
        const bool cLies = cFor > 0.95f && !acOne.IsOver;
        if (!acOne.IsOver)
            m_world.ctx().at<BrawlService>().StandLater(pVictim, cLies ? 700ms : 0ms);
        if (cLies) // from the ground they get up on their own
            pVictim->currentProcess->KnockExplosion(pVictim, &pVictim->position, 0.f);
        if (!pVictim->GetExtension()->IsRemote() && pVictim != PlayerCharacter::Get())
            KeepStill(pVictim, false);
    }
    spdlog::info("Takedown: {:X} is done with {:X} after {:.1f}{}", acOne.By, acOne.Victim, cFor, cIsDead ? ", dead" : aIsThrownOff ? ", thrown off" : "");
    m_dispatcher.trigger(TakedownEndedEvent{acOne.By, acOne.Victim, cIsDead});
}

void TakedownService::Shake() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    for (Takedown& one : m_takedowns)
    {
        if (one.Victim != pPlayer->formID || one.IsOver)
            continue;
        const float cFor = std::chrono::duration<float>(Clock::now() - one.Since).count();
        if (one.How && (one.ShovedAt > 0.f || cFor > kHolds + kLetsGo)) // in the air already
            continue;
        one.Shaken += 1.f / (one.How ? kShoves : kShakes);
        spdlog::info("Takedown: struggles, {:.2f} after {:.2f} s", one.Shaken, cFor);
        if (one.Shaken < 0.999f || cFor < (one.How ? 0.35f : kOnGround)) // they count while falling already, but nobody is thrown off in mid-air
            continue;
        one.Shaken = -10.f;
        Send(RequestTakedown::kShakenOff, Get(one.By), pPlayer);
    }
}

void TakedownService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    const auto cStep = cNow - m_lastFrame;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (pPlayer && pPlayer->GetNiNode())
    {
        if (m_transport.IsOnline() && !m_isOn && cNow >= m_nextHello && ServerIdOf(pPlayer))
        {
            m_nextHello = cNow + 10s;
            Send(RequestTakedown::kHello, nullptr, nullptr);
        }
        if (UI::Get()->IsGamePaused())
        {
            for (Takedown& one : m_takedowns)
                one.Since += cStep;
            for (Sneaking& one : m_sneaking)
                one.Since += cStep;
        }
        else
        {
            WatchFighters();
            WatchSneaking();
            for (size_t i = m_takedowns.size(); i-- > 0;)
            {
                if (!Watch(m_takedowns[i]))
                    m_takedowns.erase(m_takedowns.begin() + i);
            }
        }
    }
    m_lastFrame = cNow;
}

void TakedownService::OnNotify(const NotifyTakedown& acMessage) noexcept
{
    if (acMessage.Kind == NotifyTakedown::kOn)
    {
        m_isOn = acMessage.IsDead;
        spdlog::info("Takedown: {}", m_isOn ? "on" : "not on this server");
        return;
    }
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Actor* pBy = Utils::GetByServerId<Actor>(acMessage.ById);
    Actor* pVictim = acMessage.VictimId ? Utils::GetByServerId<Actor>(acMessage.VictimId) : nullptr;
    const auto cSneaks = std::find_if(m_sneaking.begin(), m_sneaking.end(), [&](const Sneaking& acOne) { return pBy && acOne.By == pBy->formID; });
    if (acMessage.Kind == NotifyTakedown::kRefused)
    {
        if (cSneaks != m_sneaking.end())
            Fail(cSneaks - m_sneaking.begin());
        return;
    }
    if (acMessage.Kind == NotifyTakedown::kStop || acMessage.Kind == NotifyTakedown::kShakenOff)
    {
        for (size_t i = m_takedowns.size(); i-- > 0;)
        {
            const Takedown cOne = m_takedowns[i];
            if (!pBy || cOne.By != pBy->formID)
                continue;
            if (cOne.How && acMessage.Kind == NotifyTakedown::kShakenOff) // both are seen to come apart
            {
                Actor* pHeld = Get(cOne.Victim);
                m_takedowns[i].ShovedAt = std::max(0.01f, std::chrono::duration<float>(Clock::now() - cOne.Since).count());
                Mark(cOne.Victim, false);
                pBy->flags &= ~kNothingPushes;
                if (pHeld)
                {
                    Perform(NotifyBrawl::kStart, BrawlMove::kPushedOff, pBy, pHeld);
                    Perform(NotifyBrawl::kFreed, BrawlMove::kPushedOff, pBy, pHeld);
                }
                continue;
            }
            m_takedowns.erase(m_takedowns.begin() + i);
            End(cOne, acMessage.Kind == NotifyTakedown::kShakenOff);
        }
        return;
    }
    if (acMessage.Kind != NotifyTakedown::kStart || IsGone(pBy) || IsGone(pVictim) || pBy->IsDead() || pVictim->IsDead())
    {
        if (acMessage.Kind == NotifyTakedown::kStart && cSneaks != m_sneaking.end())
        {
            Send(RequestTakedown::kStop, pBy, pVictim);
            Fail(cSneaks - m_sneaking.begin());
        }
        return;
    }
    if (cSneaks != m_sneaking.end())
        m_sneaking.erase(cSneaks); // and they stay marked
    else
        Mark(pBy->formID, true);
    Mark(pVictim->formID, true);
    if (!pVictim->GetExtension()->IsRemote())
    {
        Tell(pVictim, "attackStop");
        Tell(pVictim, "blockStop");
        Tell(pVictim, "moveStop");
        if (pVictim != pPlayer)
            KeepStill(pVictim, true);
        else if (!acMessage.How)
        {
            if (IsFirstPerson())
                PlayerCamera::Get()->ForceThirdPerson();
            Utils::ShowHudMessage("A thief is on you! Hit the attack buttons to throw them off!");
        }
    }
    Takedown one{pBy->formID, pVictim->formID, Clock::now(), {}, acMessage.Yaw, acMessage.Slope, pVictim->rotation.z};
    one.At.x = acMessage.X;
    one.At.y = acMessage.Y;
    one.At.z = acMessage.Z;
    one.How = acMessage.How;
    if (one.How) // it begins with the next frame
    {
        m_takedowns.push_back(one);
        spdlog::info("Takedown: {:X} takes hold of {:X}", pBy->formID, pVictim->formID);
        return;
    }
    const bool cPlays = Tell(pBy, kBrawlMoves[BrawlMove::kSlay].cpEvent), cPlaysToo = Tell(pVictim, kBrawlMoves[BrawlMove::kSlain].cpEvent);
    m_takedowns.push_back(one);
    spdlog::info("Takedown: {:X} takes {:X} down, animations {} {}", pBy->formID, pVictim->formID, cPlays, cPlaysToo);
}

void TakedownService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    while (!m_sneaking.empty())
        Fail(m_sneaking.size() - 1);
    while (!m_takedowns.empty())
    {
        const Takedown cOne = m_takedowns.back();
        m_takedowns.pop_back();
        End(cOne, false);
    }
    m_isOn = false;
    m_nextHello = {};
}
