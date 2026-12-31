#include <Services/BrawlService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyBrawl.h>
#include <Messages/RequestBrawl.h>

#include <console/Setting.h>

extern Console::Setting<bool> bEnablePvp;
extern Console::Setting<bool> bMartialArts;

namespace
{
constexpr float kReach = 600.f, kArmsReach = 350.f; // more than any of them has, for a moment that's late
constexpr auto kLongestHold = 9s;                   // whoever holds lets go before that
constexpr uint32_t kMostInSecond = 40, kMostHarm = 40000;
} // namespace

BrawlService::BrawlService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestBrawl>>().connect<&BrawlService::OnRequest>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&BrawlService::OnLeave>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&BrawlService::OnUpdate>(this);
}

std::optional<float> BrawlService::Between(entt::entity aOne, entt::entity aOther) const noexcept
{
    if (!m_world.valid(aOne) || !m_world.valid(aOther))
        return std::nullopt;
    const auto* pOne = m_world.try_get<MovementComponent>(aOne);
    const auto* pOther = m_world.try_get<MovementComponent>(aOther);
    if (!pOne || !pOther)
        return std::nullopt;
    return glm::distance(static_cast<const glm::vec3&>(pOne->Position), static_cast<const glm::vec3&>(pOther->Position));
}

void BrawlService::Free(size_t aGrip, bool aBrokeFree, const Player* apNot) noexcept
{
    const Grip cGrip = m_grips[aGrip];
    m_grips.erase(m_grips.begin() + aGrip);
    NotifyBrawl notify{};
    notify.Kind = NotifyBrawl::kFreed;
    notify.ById = World::ToInteger(cGrip.By);
    notify.TargetId = World::ToInteger(cGrip.Target);
    notify.Amount = aBrokeFree;
    if (m_world.valid(cGrip.By))
        GameServer::Get()->SendToPlayersInRange(notify, cGrip.By, apNot);
    else if (m_world.valid(cGrip.Target))
        GameServer::Get()->SendToPlayersInRange(notify, cGrip.Target, apNot);
}

void BrawlService::OnRequest(const PacketEvent<RequestBrawl>& acMessage) noexcept
{
    const RequestBrawl& cMessage = acMessage.Packet;
    Player* const pPlayer = acMessage.pPlayer;
    NotifyBrawl notify{};
    if (cMessage.Kind == RequestBrawl::kHello)
    {
        notify.Kind = NotifyBrawl::kOn;
        notify.Amount = bMartialArts ? 1 : 0;
        pPlayer->Send(notify);
        return;
    }
    const auto cBody = pPlayer->GetCharacter();
    if (!bMartialArts || !cBody || !m_world.valid(*cBody) || cMessage.Kind >= RequestBrawl::kMax || cMessage.Move >= BrawlMove::kMax)
        return;
    Rate& rate = m_rates[pPlayer->GetId()];
    if (Clock::now() - rate.Since > 1s)
        rate = {Clock::now(), 0};
    if (++rate.Count > kMostInSecond)
        return;

    notify.Move = cMessage.Move;
    notify.ById = World::ToInteger(*cBody);
    notify.TargetId = cMessage.TargetId;
    notify.Amount = cMessage.Amount;
    const auto cHeldByThem = std::find_if(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return acGrip.By == *cBody; });
    if (cMessage.Kind == RequestBrawl::kStart || cMessage.Kind == RequestBrawl::kStop)
    {
        notify.Kind = cMessage.Kind == RequestBrawl::kStart ? NotifyBrawl::kStart : NotifyBrawl::kStop;
        notify.TargetId = cHeldByThem == m_grips.end() ? 0 : World::ToInteger(cHeldByThem->Target);
        GameServer::Get()->SendToPlayersInRange(notify, *cBody, pPlayer);
        return;
    }
    if (cMessage.Kind == RequestBrawl::kLetGo)
    {
        if (cHeldByThem != m_grips.end())
            Free(cHeldByThem - m_grips.begin(), false, pPlayer);
        return;
    }
    if (cMessage.Kind == RequestBrawl::kBreakFree)
    {
        const auto cHolds = std::find_if(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return acGrip.Target == *cBody; });
        if (cHolds != m_grips.end())
            Free(cHolds - m_grips.begin(), !cMessage.Amount, nullptr); // 1: they died in those hands
        const auto cSits = std::find_if(m_pins.begin(), m_pins.end(), [&](const Grip& acPin) { return acPin.Target == *cBody; });
        if (cSits != m_pins.end())
        {
            notify.Kind = NotifyBrawl::kFreed;
            notify.ById = World::ToInteger(cSits->By);
            notify.TargetId = World::ToInteger(*cBody);
            notify.Amount = cMessage.Amount ? 0 : 1;
            GameServer::Get()->SendToPlayersInRange(notify, *cBody, nullptr);
            m_pins.erase(cSits);
        }
        return;
    }

    const auto cTarget = static_cast<entt::entity>(cMessage.TargetId);
    if (cMessage.Kind == RequestBrawl::kEffect && cTarget == *cBody) // a player who fell in their own game
    {
        if (!bEnablePvp || cMessage.Amount != BrawlMove::kDown)
            return;
        notify.Kind = NotifyBrawl::kEffect;
        GameServer::Get()->SendToPlayersInRange(notify, *cBody, pPlayer);
        return;
    }
    const auto cFar = Between(*cBody, cTarget);
    const auto* pTarget = m_world.valid(cTarget) ? m_world.try_get<CharacterComponent>(cTarget) : nullptr;
    const auto* pOwner = pTarget ? m_world.try_get<OwnerComponent>(cTarget) : nullptr;
    if (!pTarget || !cFar || cTarget == *cBody)
        return;
    const bool cIsNear = *cFar < (cMessage.Kind == RequestBrawl::kGrab ? kArmsReach : kReach);
    const bool cIsAllowed = cIsNear && !(pTarget->IsPlayer() && !bEnablePvp);
    if (cMessage.Kind == RequestBrawl::kEffect && cMessage.Amount == BrawlMove::kPlays) // only how it looks: somebody is tied, or an NPC of this player's game ties somebody
    {
        if (cMessage.Move < BrawlMove::kBind || cMessage.Move > BrawlMove::kBoundLow || pTarget->IsDead() || *cFar > 6000.f)
            return;
        notify.Kind = NotifyBrawl::kEffect;
        GameServer::Get()->SendToPlayersInRange(notify, cTarget, pPlayer);
        return;
    }
    if (cMessage.Kind == RequestBrawl::kStrike)
    {
        if (!cIsAllowed || !pTarget->IsPlayer() || !pOwner || !pOwner->GetOwner())
            return;
        notify.Kind = NotifyBrawl::kStrike;
        notify.Amount = std::min(cMessage.Amount, kMostHarm);
        pOwner->GetOwner()->Send(notify);
    }
    else if (cMessage.Kind == RequestBrawl::kEffect)
    {
        if (!cIsAllowed || cMessage.Amount >= BrawlMove::kEffectMax)
            return;
        if (pTarget->IsPlayer()) // only sat on, their own game does the rest
        {
            if (cMessage.Amount != BrawlMove::kPinned || pTarget->IsDead())
                return;
            const auto cPin = std::find_if(m_pins.begin(), m_pins.end(), [&](const Grip& acPin) { return acPin.Target == cTarget; });
            if (cPin == m_pins.end())
            {
                m_pins.push_back({*cBody, cTarget, Clock::now() + 1s, pPlayer->GetId()});
                spdlog::info("Martial arts: {} sits on {:X}", pPlayer->GetUsername().c_str(), cMessage.TargetId);
            }
            else if (cPin->By == *cBody)
                cPin->Until = Clock::now() + 1s;
            else // somebody was faster
            {
                notify.Kind = NotifyBrawl::kFreed;
                pPlayer->Send(notify);
                return;
            }
        }
        notify.Kind = NotifyBrawl::kEffect;
        GameServer::Get()->SendToPlayersInRange(notify, cTarget, pPlayer);
    }
    else if (cMessage.Kind == RequestBrawl::kGrab)
    {
        const bool cIsTaken = std::any_of(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return acGrip.Target == cTarget || acGrip.By == cTarget || acGrip.Target == *cBody; });
        if (!cIsAllowed || pTarget->IsDead() || cIsTaken)
        {
            notify.Kind = NotifyBrawl::kFreed; // somebody was faster
            pPlayer->Send(notify);
            return;
        }
        if (cHeldByThem != m_grips.end())
            Free(cHeldByThem - m_grips.begin(), false, pPlayer);
        const auto cLongest = cMessage.Amount >= 2 ? std::chrono::seconds(45) : std::chrono::seconds(kLongestHold); // from 2 on they lie, and somebody sits on them
        m_grips.push_back({*cBody, cTarget, Clock::now() + cLongest, pPlayer->GetId()});
        notify.Kind = NotifyBrawl::kHeld;
        GameServer::Get()->SendToPlayersInRange(notify, *cBody, pPlayer);
        spdlog::info("Martial arts: {} holds {:X}{}", pPlayer->GetUsername().c_str(), cMessage.TargetId, cMessage.Amount == 1 ? " from behind" : cMessage.Amount ? " down" : "");
    }
}

void BrawlService::OnLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    if (!acEvent.pPlayer)
        return;
    m_rates.erase(acEvent.pPlayer->GetId());
    std::erase_if(m_pins, [&](const Grip& acPin) { return acPin.PlayerId == acEvent.pPlayer->GetId(); });
    const auto cBody = acEvent.pPlayer->GetCharacter();
    for (size_t i = m_grips.size(); i-- > 0;)
    {
        if (m_grips[i].PlayerId == acEvent.pPlayer->GetId() || (cBody && m_grips[i].Target == *cBody))
            Free(i, false, acEvent.pPlayer);
    }
}

void BrawlService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    std::erase_if(m_pins, [&](const Grip& acPin) { return cNow >= acPin.Until || !m_world.valid(acPin.Target) || !m_world.valid(acPin.By); });
    for (size_t i = m_grips.size(); i-- > 0;)
    {
        if (cNow >= m_grips[i].Until || !m_world.valid(m_grips[i].By) || !m_world.valid(m_grips[i].Target))
            Free(i, true, nullptr);
    }
}
