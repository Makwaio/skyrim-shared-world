// Part of BattleService.cpp, behind BattleSiege.inl. The garrison bell (1/1/2027): while it is in force the soldiers of the side that
// holds the place come in through its gates, the gates shut when most of them are in (the server counts), and then they stand in the rows
// behind the gate (BattleGates.cpp, GateRows.h). Once there is a fight at the gate, the battle's own ranks and ladders take over

namespace
{
constexpr float kOfThePlace = 12000.f; // this close to its middle, a soldier belongs to the place
constexpr float kNearlyHome = 5000.f;  // whoever marches in a column finishes the road until he is this close to a gate
} // namespace

// Whether the bell has their say: on the way in, or waiting inside
bool BattleService::RetreatsIn(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    const uint32_t cId = apActor->formID;
    const auto cLeave = [&] {
        m_retreating.erase(cId);
        if (m_garrisoned.erase(cId))
        {
            aFighter.LineSpot = -1;
            aFighter.pLineGate = nullptr;
        }
        return false;
    };
    const auto& cCalled = m_world.ctx().at<GateService>().Garrisons();
    const auto cRole = m_roles.find(cId);
    if (cCalled.empty() || cRole == m_roles.end() || (cRole->second.Is != Role::kRaider && cRole->second.Is != Role::kDefender))
        return cLeave();
    const auto* pWorld = apActor->GetWorldSpace();
    if (!pWorld || pWorld->formID != 0x3C || apActor->actorState.IsBleedingOut() || RiderService::StaysUp(apActor) || m_workers.count(cId) ||
        m_world.ctx().at<WorldActorsService>().GetPostOf(cId)) // the guards of the slaves stay with them
        return cLeave();
    size_t place = BattleRoad::kPlaces;
    for (const auto& [at, side] : cCalled)
    {
        if (side == cRole->second.Side && BattleGround::Has(at) && !CityGate::Of(at).empty() && Flat(ToPoint(BattleGround::Of(at).Middle), apActor->position) < kOfThePlace)
        {
            place = at;
            break;
        }
    }
    if (place == BattleRoad::kPlaces)
        return cLeave();
    const auto cGates = CityGate::Of(place);
    const CityGate* pGate = &cGates.front();
    for (const CityGate& acGate : cGates)
    {
        if (Flat(ToPoint(acGate.At), apActor->position) < Flat(ToPoint(pGate->At), apActor->position))
            pGate = &acGate;
    }
    const float cToGate = Flat(ToPoint(pGate->At), apActor->position);
    if (ColumnOf(apActor) && cToGate > kNearlyHome)
        return cLeave();
    const bool cIsIn = cToGate < 600.f ? !pGate->IsOutside(apActor->position.x, apActor->position.y) : CityGate::IsWalledIn(place, apActor->position.x, apActor->position.y);
    const bool cIsShut = m_world.ctx().at<GateService>().IsShutIn(place);

    if (!cIsIn)
    {
        if (cIsShut) // too late, they fight out here
            return cLeave();
        m_garrisoned.erase(cId);
        // In, without a look at anybody on the way
        if (apActor->GetActorValue(ActorValueInfo::kAggression) > 0.f)
        {
            aFighter.Temper = std::max(1.f, apActor->GetActorValue(ActorValueInfo::kAggression));
            Soothe(apActor, 0.f);
        }
        aFighter.CalmUntil = aNow + 5s;
        if (apActor->IsInCombat())
            apActor->StopCombat();
        auto& next = m_retreating[cId];
        if (aNow >= next)
        {
            const float cX = static_cast<float>(pGate->Inside.X - pGate->At.X), cY = static_cast<float>(pGate->Inside.Y - pGate->At.Y), cLong = std::max(1.f, std::hypot(cX, cY));
            const float cInX = cX / cLong, cInY = cY / cLong;
            const uint32_t cMix = cId * 2654435761u >> 16;
            const float cDeep = 250.f + static_cast<float>(cMix % 4) * 90.f, cBeside = (static_cast<float>((cMix >> 3) % 7) - 3.f) * 80.f;
            NiPoint3 to{};
            to.x = static_cast<float>(pGate->Inside.X) + cInX * cDeep - cInY * cBeside;
            to.y = static_cast<float>(pGate->Inside.Y) + cInY * cDeep + cInX * cBeside;
            to.z = GroundBehind(*pGate, to.x, to.y);
            if (SendToPost(apActor, to))
            {
                if (next == Clock::time_point{})
                    spdlog::info("Garrison: {:X} comes in by {}, {:.0f} away", cId, pGate->cpName, cToGate);
                next = aNow + 6s;
            }
        }
        aFighter.MovedAt = aNow;
        aFighter.Stuck = 0;
        aFighter.IsInside = false;
        return true;
    }

    // Inside: themselves again
    if (aFighter.CalmUntil != Clock::time_point{} && m_retreating.count(cId))
    {
        Soothe(apActor, aFighter.Temper);
        aFighter.CalmUntil = {};
    }
    m_retreating.erase(cId);
    if (apActor->IsInCombat() || (m_isOn && m_battle.City == place && (m_pFront || !cIsShut))) // the battle's own ranks, or a fight with the gates open
        return cLeave();
    if (cIsShut)
    {
        m_garrisoned[cId] = static_cast<uint8_t>(place);
        LineUp(apActor, aFighter, cGates.front(), false, aNow);
    }
    aFighter.MovedAt = aNow;
    aFighter.Stuck = 0;
    return true;
}
