#include <Services/SpecialAttackService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/PlayerLeaveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifySpecial.h>
#include <Messages/RequestSpecial.h>

#include <console/Setting.h>

extern Console::Setting<bool> bEnablePvp;
extern Console::Setting<bool> bSpecialAttacks;
extern Console::Setting<uint32_t> uSpecialEnergy;
extern Console::Setting<uint32_t> uFreezeSeconds;

namespace
{
constexpr auto kAttackLasts = 4s; // the longest movement, and the way of its last blow through two games and back
constexpr auto kNoIceFor = 3s;    // after thawing
constexpr auto kBrokenFor = 60s;
constexpr auto kGotAway = 150ms;  // before the mark takes its blood: the light has to stop in time
constexpr float kReach = 700.f, kSpellReach = 5000.f; // more than any of them has, for a moment that's late
constexpr uint32_t kMostAmount = 100000;
constexpr uint32_t kMostZap = 100;
constexpr uint32_t kMostKnocks = 20, kLastKnock = 4, kSlammed = 5, kHurled = 6; // a second from one body, the ways there are, the ground under a jump, and thrown back
constexpr uint32_t kLeastHealth = 10, kLeastMagicka = 5, kLeastBlood = 25;

uint32_t Ms(std::chrono::milliseconds aTime) noexcept
{
    return static_cast<uint32_t>(aTime.count());
}
} // namespace

SpecialAttackService::SpecialAttackService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestSpecial>>().connect<&SpecialAttackService::OnRequest>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&SpecialAttackService::OnUpdate>(this);
    m_leaveConnection = aDispatcher.sink<PlayerLeaveEvent>().connect<&SpecialAttackService::OnLeave>(this);
}

float& SpecialAttackService::EnergyOf(const Player& acPlayer) noexcept
{
    Energy& energy = m_energy[acPlayer.GetUsername().c_str()];
    const auto cNow = Clock::now();
    energy.Left = std::min(100.f, energy.Left + std::chrono::duration<float, std::ratio<60>>(cNow - energy.At).count() * static_cast<float>(uSpecialEnergy.value_as<uint32_t>()));
    energy.At = cNow;
    return energy.Left;
}

void SpecialAttackService::TellEnergy(const Player& acPlayer) noexcept
{
    NotifySpecial notify{};
    notify.Kind = NotifySpecial::kEnergy;
    notify.Amount = static_cast<uint32_t>(EnergyOf(acPlayer) * 10.f);
    acPlayer.Send(notify);
}

void SpecialAttackService::Tell(const NotifySpecial& acMessage, entt::entity aWhere, const Player* apNot) const noexcept
{
    GameServer::Get()->SendToPlayersInRange(acMessage, aWhere, apNot);
}

std::optional<float> SpecialAttackService::Between(entt::entity aOne, entt::entity aOther) const noexcept
{
    if (!m_world.valid(aOne) || !m_world.valid(aOther))
        return std::nullopt;
    const auto* pOne = m_world.try_get<MovementComponent>(aOne);
    const auto* pOther = m_world.try_get<MovementComponent>(aOther);
    if (!pOne || !pOther)
        return std::nullopt;
    return glm::distance(static_cast<const glm::vec3&>(pOne->Position), static_cast<const glm::vec3&>(pOther->Position));
}

void SpecialAttackService::OnLeave(const PlayerLeaveEvent& acEvent) noexcept
{
    if (acEvent.pPlayer)
        m_attacks.erase(acEvent.pPlayer->GetId());
}

void SpecialAttackService::OnRequest(const PacketEvent<RequestSpecial>& acMessage) noexcept
{
    const RequestSpecial& cMessage = acMessage.Packet;
    Player* const pPlayer = acMessage.pPlayer;
    const auto cBody = pPlayer->GetCharacter();
    if (!bSpecialAttacks || !cBody || !m_world.valid(*cBody) || cMessage.Kind >= RequestSpecial::kMax || cMessage.Move >= SpecialMove::kMax)
        return;
    if (cMessage.Kind == RequestSpecial::kEnergy)
        return TellEnergy(*pPlayer);
    if (cMessage.Kind == RequestSpecial::kStart)
        return Start(*pPlayer, *cBody, cMessage.Move);

    const auto cTarget = static_cast<entt::entity>(cMessage.TargetId);
    const auto cBy = cMessage.ById ? static_cast<entt::entity>(cMessage.ById) : *cBody;
    const bool cIsSlam = cMessage.Kind == RequestSpecial::kKnock && cMessage.Amount == kSlammed && cTarget == cBy;
    if (!m_world.valid(cTarget) || !m_world.valid(cBy) || (cTarget == cBy && !cIsSlam))
        return;
    const auto* pTarget = m_world.try_get<CharacterComponent>(cTarget);
    const auto* pTargetOwner = m_world.try_get<OwnerComponent>(cTarget);
    const auto* pByOwner = m_world.try_get<OwnerComponent>(cBy);
    Player* const pAttacker = pByOwner ? pByOwner->GetOwner() : nullptr;
    if (cMessage.Kind == RequestSpecial::kZap || cMessage.Kind == RequestSpecial::kKnock)
    {
        // The game that simulates whoever swung the weapon says so, an NPC's or a player's own
        if (!pTarget || pAttacker != pPlayer)
            return;
    }
    // A player speaks for themselves: for what they do to NPCs, and for what others do to them
    else if (!pTarget || !pTargetOwner || !pAttacker || pAttacker->GetCharacter() != std::optional(cBy) || (cBy != *cBody && cTarget != *cBody))
        return;

    if (cMessage.Kind == RequestSpecial::kZap)
    {
        // Not a special attack: the lightning of a sword of light, seen by everybody near whom it strikes
        const auto cFarOff = Between(cBy, cTarget);
        auto& again = m_zapped[cBy];
        if (!cFarOff || *cFarOff > kReach || Clock::now() < again)
            return;
        again = Clock::now() + 1s;
        NotifySpecial notify{};
        notify.Kind = NotifySpecial::kZap;
        notify.ById = World::ToInteger(cBy);
        notify.TargetId = cMessage.TargetId;
        notify.Amount = std::min(cMessage.Amount, kMostZap);
        GameServer::Get()->SendToPlayersInRange(notify, cTarget, pPlayer);
        return;
    }

    if (cMessage.Kind == RequestSpecial::kKnock)
    {
        // A heavy blow threw somebody over: seen by everybody near them. Players stand their own ground
        const auto cFarOff = Between(cBy, cTarget);
        if (!cIsSlam && (!cFarOff || *cFarOff > kReach || pTarget->IsPlayer() || !cMessage.Amount || (cMessage.Amount > kLastKnock && cMessage.Amount != kHurled)))
            return;
        auto& knocks = m_knocks[cBy];
        if (Clock::now() - knocks.first > 1s)
            knocks = {Clock::now(), 0};
        if (++knocks.second > kMostKnocks)
            return;
        NotifySpecial notify{};
        notify.Kind = NotifySpecial::kKnock;
        notify.ById = World::ToInteger(cBy);
        notify.TargetId = cMessage.TargetId;
        notify.Amount = cMessage.Amount;
        GameServer::Get()->SendToPlayersInRange(notify, cTarget, pPlayer);
        return;
    }

    if (cMessage.Kind == RequestSpecial::kBled)
    {
        const auto cIt = std::find_if(m_marks.begin(), m_marks.end(), [&](const Mark& acMark) { return acMark.IsTaken && acMark.By == cBy && acMark.Target == cTarget; });
        if (cIt == m_marks.end())
            return;
        m_marks.erase(cIt);
        if (cMessage.Amount)
            Heal(cBy, SpecialMove::kSacrifice, std::min(cMessage.Amount, kMostAmount), 0);
        return;
    }

    const auto cAttack = m_attacks.find(pAttacker->GetId());
    if (cAttack == m_attacks.end() || cAttack->second.Move != cMessage.Move || Clock::now() > cAttack->second.Until)
        return;
    const auto cFar = Between(cBy, cTarget);
    if (!cFar || *cFar > (cMessage.Move == SpecialMove::kIceBarrage ? kSpellReach : kReach))
        return;

    if (cMessage.Kind == RequestSpecial::kStrike)
    {
        if (cBy != *cBody || !pTarget->IsPlayer() || !bEnablePvp || !cAttack->second.Strikes)
            return;
        --cAttack->second.Strikes;
        NotifySpecial notify{};
        notify.Kind = NotifySpecial::kStrike;
        notify.Move = cMessage.Move;
        notify.Blow = cMessage.Blow;
        notify.ById = World::ToInteger(cBy);
        notify.TargetId = cMessage.TargetId;
        if (pTargetOwner->GetOwner())
            pTargetOwner->GetOwner()->Send(notify);
        return;
    }
    // What was done to a player counts from their own game only
    if (pTarget->IsPlayer() == (cTarget == *cBody))
        Follow(cBy, cTarget, cMessage.Move, cMessage.Blow, std::min(cMessage.Amount, kMostAmount));
}

void SpecialAttackService::Start(Player& aPlayer, entt::entity aBody, uint8_t aMove) noexcept
{
    const SpecialMove& cMove = kSpecialMoves[aMove];
    float& energy = EnergyOf(aPlayer);
    if (cMove.Cost && energy + 0.5f < cMove.Cost)
    {
        spdlog::info("Special attack: {} has {:.0f} left, too little for {}", aPlayer.GetUsername().c_str(), energy, cMove.cpName);
        return TellEnergy(aPlayer);
    }
    energy = std::max(0.f, energy - cMove.Cost);
    if (cMove.Cost)
        TellEnergy(aPlayer);
    uint32_t strikes = 0; // as many as its blows can meet
    for (uint8_t i = 0; i < cMove.Blows; ++i)
        strikes += cMove.Hits[i].Area > 0.f ? std::max(cMove.Most, kMostArea) : cMove.Most;
    m_attacks[aPlayer.GetId()] = {aMove, Clock::now() + kAttackLasts, strikes};
    NotifySpecial notify{};
    notify.Kind = NotifySpecial::kStart;
    notify.Move = aMove;
    notify.ById = World::ToInteger(aBody);
    Tell(notify, aBody, &aPlayer);
    spdlog::info("Special attack: {} does {}, {:.0f} left", aPlayer.GetUsername().c_str(), cMove.cpName, energy);
}

void SpecialAttackService::Follow(entt::entity aBy, entt::entity aTarget, uint8_t aMove, uint8_t aBlow, uint32_t aAmount) noexcept
{
    const SpecialMove& cMove = kSpecialMoves[aMove];
    // The spell freezes whoever it reaches, a blow has to hurt
    if (!aAmount && aMove != SpecialMove::kIceBarrage && aMove != SpecialMove::kSever)
        return;
    if (aMove == SpecialMove::kSever)
    {
        NotifySpecial notify{};
        notify.Kind = NotifySpecial::kBreak;
        notify.Move = aMove;
        notify.ById = World::ToInteger(aBy);
        notify.TargetId = World::ToInteger(aTarget);
        notify.Ms = kSeveredMs;
        Tell(notify, aTarget);
    }
    if (aMove == SpecialMove::kLash)
    {
        NotifySpecial notify{};
        notify.Kind = NotifySpecial::kBreak;
        notify.Move = aMove;
        notify.ById = World::ToInteger(aBy);
        notify.TargetId = World::ToInteger(aTarget);
        notify.Amount = kDrainedStamina;
        Tell(notify, aTarget);
        Heal(aBy, aMove, kDrainedStamina, 0);
    }
    if (cMove.Breaks && !aBlow) // by the weapon itself, not by what bursts after it
    {
        NotifySpecial notify{};
        notify.Kind = NotifySpecial::kBreak;
        notify.Move = aMove;
        notify.ById = World::ToInteger(aBy);
        notify.TargetId = World::ToInteger(aTarget);
        notify.Amount = cMove.Breaks;
        notify.Ms = Ms(kBrokenFor);
        Tell(notify, aTarget);
    }
    if (aMove == SpecialMove::kHealing)
    {
        NotifySpecial notify{};
        notify.Kind = NotifySpecial::kZap;
        notify.Move = aMove;
        notify.ById = World::ToInteger(aBy);
        notify.TargetId = World::ToInteger(aTarget);
        Tell(notify, aTarget);
    }
    if (aMove == SpecialMove::kHealing && !aBlow) // the blade gives back, not the bolts after it
        Heal(aBy, aMove, std::max(aAmount / 2, kLeastHealth), std::max(aAmount / 4, kLeastMagicka));
    if (aMove == SpecialMove::kIceCleave || (aMove == SpecialMove::kIceBarrage && !aBlow)) // the cut, and whoever the stab into the ground reaches
        Freeze(aBy, aTarget, aMove);
    if (aMove == SpecialMove::kSacrifice && !aBlow)
    {
        NotifySpecial notify{};
        notify.Kind = NotifySpecial::kMark;
        notify.Move = aMove;
        notify.ById = World::ToInteger(aBy);
        notify.TargetId = World::ToInteger(aTarget);
        notify.Ms = kBloodMarkMs;
        Tell(notify, aTarget);
        std::erase_if(m_marks, [&](const Mark& acMark) { return acMark.By == aBy && acMark.Target == aTarget; });
        m_marks.push_back({aBy, aTarget, std::max(aAmount, kLeastBlood), Clock::now() + std::chrono::milliseconds(kBloodMarkMs), false});
    }
}

void SpecialAttackService::Heal(entt::entity aBy, uint8_t aMove, uint32_t aHealth, uint32_t aMagicka) const noexcept
{
    NotifySpecial notify{};
    notify.Kind = NotifySpecial::kHeal;
    notify.Move = aMove;
    notify.ById = World::ToInteger(aBy);
    notify.Amount = aHealth;
    notify.More = aMagicka;
    Tell(notify, aBy);
}

void SpecialAttackService::Freeze(entt::entity aBy, entt::entity aTarget, uint8_t aMove) noexcept
{
    const auto cNow = Clock::now();
    const uint32_t cSeconds = std::min(uFreezeSeconds.value_as<uint32_t>(), 60u);
    std::erase_if(m_thawed, [&](const auto& acOne) { return acOne.second <= cNow; });
    if (!cSeconds || m_thawed.count(aTarget))
        return;
    const auto cTime = std::chrono::seconds(cSeconds);
    m_thawed[aTarget] = cNow + cTime + kNoIceFor;
    NotifySpecial notify{};
    notify.Kind = NotifySpecial::kFreeze;
    notify.Move = aMove;
    notify.ById = World::ToInteger(aBy);
    notify.TargetId = World::ToInteger(aTarget);
    notify.Ms = Ms(cTime);
    Tell(notify, aTarget);
}

void SpecialAttackService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    std::erase_if(m_marks,
        [&](Mark& aMark)
        {
            if (aMark.IsTaken)
                return cNow > aMark.At + kAttackLasts;
            if (cNow < aMark.At - kGotAway)
                return false;
            const auto cFar = Between(aMark.By, aMark.Target);
            const auto* pTarget = m_world.valid(aMark.Target) ? m_world.try_get<CharacterComponent>(aMark.Target) : nullptr;
            if (!cFar || !pTarget || pTarget->IsDead())
                return true;
            NotifySpecial notify{};
            notify.Move = SpecialMove::kSacrifice;
            notify.ById = World::ToInteger(aMark.By);
            notify.TargetId = World::ToInteger(aMark.Target);
            if (*cFar > kBloodMarkFar)
            {
                spdlog::info("Special attack: {:X} got away from the mark, {:.0f} far", notify.TargetId, *cFar);
                notify.Kind = NotifySpecial::kMark;
                Tell(notify, aMark.Target);
                return true;
            }
            if (cNow < aMark.At)
                return false;
            const auto* pOwner = m_world.try_get<OwnerComponent>(pTarget->IsPlayer() ? aMark.Target : aMark.By);
            if (!pOwner || !pOwner->GetOwner())
                return true;
            notify.Kind = NotifySpecial::kBleed;
            notify.Amount = aMark.Amount;
            pOwner->GetOwner()->Send(notify);
            aMark.IsTaken = true;
            return false;
        });
}
