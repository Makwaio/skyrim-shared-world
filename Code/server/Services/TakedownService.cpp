#include <Services/TakedownService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyTakedown.h>
#include <Messages/RequestTakedown.h>
#include <Structs/BrawlMoves.h>

#include <console/Setting.h>

extern Console::Setting<bool> bTakedowns;

namespace
{
constexpr float kNear = 400.f;  // they are breast to back, this is for a moment that's late
constexpr auto kLongest = 9s;   // whatever goes wrong in a game, by then both are free
} // namespace

TakedownService::TakedownService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestTakedown>>().connect<&TakedownService::OnRequest>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&TakedownService::OnLeave>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&TakedownService::OnUpdate>(this);
}

bool TakedownService::IsBusy(entt::entity aWho) const noexcept
{
    return std::any_of(m_takedowns.begin(), m_takedowns.end(), [&](const Takedown& acOne) { return acOne.By == aWho || acOne.Victim == aWho; });
}

void TakedownService::End(size_t aOne, uint8_t aKind, bool aIsDead, const Player* apNot) noexcept
{
    const Takedown cOne = m_takedowns[aOne];
    m_takedowns.erase(m_takedowns.begin() + aOne);
    NotifyTakedown notify{};
    notify.Kind = aKind;
    notify.ById = World::ToInteger(cOne.By);
    notify.VictimId = World::ToInteger(cOne.Victim);
    notify.IsDead = aIsDead;
    if (m_world.valid(cOne.By))
        GameServer::Get()->SendToPlayersInRange(notify, cOne.By, apNot);
    else if (m_world.valid(cOne.Victim))
        GameServer::Get()->SendToPlayersInRange(notify, cOne.Victim, apNot);
}

void TakedownService::OnRequest(const PacketEvent<RequestTakedown>& acMessage) noexcept
{
    const RequestTakedown& cMessage = acMessage.Packet;
    Player* const pPlayer = acMessage.pPlayer;
    NotifyTakedown notify{};
    notify.ById = cMessage.ById;
    notify.VictimId = cMessage.VictimId;
    if (cMessage.Kind == RequestTakedown::kHello)
    {
        notify.Kind = NotifyTakedown::kOn;
        notify.IsDead = bTakedowns;
        pPlayer->Send(notify);
        return;
    }
    const auto cBy = static_cast<entt::entity>(cMessage.ById), cVictim = static_cast<entt::entity>(cMessage.VictimId);
    const auto cOne = std::find_if(m_takedowns.begin(), m_takedowns.end(), [&](const Takedown& acOne) { return acOne.By == cBy; });
    if (cMessage.Kind == RequestTakedown::kStop)
    {
        if (cOne != m_takedowns.end() && cOne->PlayerId == pPlayer->GetId())
            End(cOne - m_takedowns.begin(), NotifyTakedown::kStop, cMessage.IsDead, pPlayer);
        return;
    }
    if (cMessage.Kind == RequestTakedown::kShakenOff)
    {
        const auto cBody = pPlayer->GetCharacter();
        if (cOne != m_takedowns.end() && cBody && cOne->Victim == *cBody)
        {
            spdlog::info("Takedown: {} throws the thief {:X} off", pPlayer->GetUsername().c_str(), cMessage.ById);
            End(cOne - m_takedowns.begin(), NotifyTakedown::kShakenOff, false, nullptr);
        }
        return;
    }
    if (cMessage.Kind != RequestTakedown::kStart)
        return;

    const auto cAllows = [&]()
    {
        if (!bTakedowns || cBy == cVictim || !m_world.valid(cBy) || !m_world.valid(cVictim) || IsBusy(cBy) || IsBusy(cVictim))
            return false;
        const auto* pBy = m_world.try_get<CharacterComponent>(cBy);
        const auto* pVictim = m_world.try_get<CharacterComponent>(cVictim);
        const auto* pOwner = m_world.try_get<OwnerComponent>(cBy);
        const auto* pFrom = m_world.try_get<MovementComponent>(cBy);
        const auto* pTo = m_world.try_get<MovementComponent>(cVictim);
        if (!pBy || !pVictim || !pOwner || !pFrom || !pTo || pBy->IsPlayer() || pBy->IsDead() || pVictim->IsDead() || pOwner->GetOwner() != pPlayer)
            return false;
        if (cMessage.How && cMessage.How != BrawlMove::kHipLeft && cMessage.How != BrawlMove::kHipRight)
            return false;
        const glm::vec3 cAt{cMessage.X, cMessage.Y, cMessage.Z};
        return std::isfinite(cMessage.Yaw) && std::isfinite(cMessage.Slope) && glm::distance(static_cast<const glm::vec3&>(pFrom->Position), cAt) < kNear && glm::distance(static_cast<const glm::vec3&>(pTo->Position), cAt) < kNear;
    };
    if (!cAllows())
    {
        notify.Kind = NotifyTakedown::kRefused;
        pPlayer->Send(notify);
        return;
    }
    m_takedowns.push_back({cBy, cVictim, Clock::now() + kLongest, pPlayer->GetId()});
    notify.Kind = NotifyTakedown::kStart;
    notify.How = cMessage.How;
    notify.X = cMessage.X;
    notify.Y = cMessage.Y;
    notify.Z = cMessage.Z;
    notify.Yaw = cMessage.Yaw;
    notify.Slope = std::clamp(cMessage.Slope, -0.5f, 0.5f);
    GameServer::Get()->SendToPlayersInRange(notify, cBy);
    spdlog::info("Takedown: {:X} {} {:X}{}, in the game of {}", cMessage.ById, cMessage.How ? "takes hold of" : "takes", cMessage.VictimId, cMessage.How ? "" : " down", pPlayer->GetUsername().c_str());
}

void TakedownService::OnLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    if (!acEvent.pPlayer)
        return;
    const auto cBody = acEvent.pPlayer->GetCharacter();
    for (size_t i = m_takedowns.size(); i-- > 0;)
    {
        if (m_takedowns[i].PlayerId == acEvent.pPlayer->GetId() || (cBody && m_takedowns[i].Victim == *cBody))
            End(i, NotifyTakedown::kStop, false, acEvent.pPlayer);
    }
}

void TakedownService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    for (size_t i = m_takedowns.size(); i-- > 0;)
    {
        if (cNow >= m_takedowns[i].Until || !m_world.valid(m_takedowns[i].By) || !m_world.valid(m_takedowns[i].Victim))
            End(i, NotifyTakedown::kStop, false, nullptr);
    }
}
