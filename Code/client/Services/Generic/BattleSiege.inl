// Part of BattleService.cpp, behind BattleOutposts.inl. Inside a locked gate the bows go up ladders onto the walls (1/1 22:21): on
// each side of every gate of the shut city a scaffold with its ladder stands against the wall. Every game places the same wood by itself,
// from the table of the gates, and the way up and the hands on the rungs are the outposts' own. Everybody else stands in rows behind the
// gate (BattleGates.cpp)

namespace
{
constexpr uint32_t kSiegeIds = 0xFF000000;                // the server counts its posts from one
constexpr float kBehindWall = 220.f, kBesideGate = 520.f; // where the middle of one is, seen from the gate
constexpr uint32_t kBowsUp = 3;                           // on each
constexpr float kShootsAt = 3500.f;
constexpr float kComesToLadder = 2500.f;
} // namespace

// A scaffold, its ladder and the way to the ladder: nobody's place in a row is there
bool BattleService::IsUnderLadder(const NiPoint3& acAt) const noexcept
{
    return std::any_of(m_towers.begin(), m_towers.end(), [&](const auto& acOne) {
        if (!acOne.second.IsSiege)
            return false;
        const NiPoint3 cIn = InTower(acOne.second.Is, acAt);
        return std::abs(cIn.x) < 200.f && cIn.y > kFootBack - 50.f && cIn.y < 190.f;
    });
}

// Somebody of the besiegers that can be seen from up there, the closest one
Actor* BattleService::BesiegerFor(Actor* apActor, const CityGate& acGate) noexcept
{
    std::vector<std::pair<float, Actor*>> likely;
    ForEachNear([&](Actor* apOther) {
        const float cAway = Flat(apOther->position, apActor->position);
        if (apOther != apActor && !apOther->IsDead() && cAway < kShootsAt && acGate.IsOutside(apOther->position.x, apOther->position.y) &&
            Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apActor, apOther))
            likely.emplace_back(cAway, apOther);
    });
    std::sort(likely.begin(), likely.end(), [](const auto& acA, const auto& acB) { return acA.first < acB.first; });
    for (size_t i = 0; i < likely.size() && i < 8; ++i)
    {
        if (Ask<bool, Actor, TESObjectREFR*>("Actor", "HasLOS", false, apActor, likely[i].second))
            return likely[i].second;
    }
    return nullptr;
}

void BattleService::UpdateSiege(Clock::time_point aNow) noexcept
{
    if (aNow < m_nextSiege)
        return;
    m_nextSiege = aNow + 2s;
    const bool cHolds = m_isOn && m_isShutIn;
    std::set<uint32_t> wanted;
    if (cHolds)
    {
        for (const CityGate& acGate : CityGate::Of(m_battle.City))
        {
            const float cX = static_cast<float>(acGate.Inside.X - acGate.At.X), cY = static_cast<float>(acGate.Inside.Y - acGate.At.Y), cLong = std::max(1.f, std::hypot(cX, cY));
            const float cInX = cX / cLong, cInY = cY / cLong;
            for (uint32_t side = 0; side < 2; ++side)
            {
                const uint32_t cId = kSiegeIds | static_cast<uint32_t>(acGate.GetIndex()) << 1 | side;
                wanted.insert(cId);
                if (m_towers.count(cId))
                    continue;
                const float cBeside = side ? -kBesideGate : kBesideGate;
                const float cAtX = static_cast<float>(acGate.At.X) + cInX * kBehindWall - cInY * cBeside;
                const float cAtY = static_cast<float>(acGate.At.Y) + cInY * kBehindWall + cInX * cBeside;
                Tower& tower = m_towers[cId];
                tower.IsSiege = true;
                tower.pGate = &acGate;
                tower.Is.Id = cId;
                tower.Is.X = static_cast<int32_t>(std::lround(cAtX));
                tower.Is.Y = static_cast<int32_t>(std::lround(cAtY));
                // The ground where the ladder stands, that's inward of the middle
                tower.Is.Z = static_cast<int32_t>(std::lround(GroundBehind(acGate, cAtX - cInX * kFootBack, cAtY - cInY * kFootBack)));
                tower.Is.Turn = static_cast<uint16_t>((std::lround(std::atan2(-cInX, -cInY) * 57.29578f) + 360) % 360); // it looks at the wall
                tower.Is.Work = 100;
                tower.Is.Health = 100;
            }
        }
    }
    for (auto it = m_towers.begin(); it != m_towers.end();)
    {
        const bool cIsUsed = std::any_of(m_climbers.begin(), m_climbers.end(), [&](const auto& acOne) { return acOne.second.Tower == it->first && acOne.second.Is != Climber::kGoes; });
        if (!it->second.IsSiege || wanted.count(it->first) || cIsUsed)
        {
            ++it;
            continue;
        }
        TakeTower(it->second);
        it = m_towers.erase(it);
    }
    if (!cHolds || !m_pFront)
        return;
    // The closest bows of those inside go up beside the gate the enemy is at
    for (const auto& [id, tower] : m_towers)
    {
        if (!tower.IsSiege || tower.pGate != m_pFront || !tower.Wood[3].Ref || aNow < tower.NoUseUntil)
            continue;
        std::array<bool, kBowsUp> taken{};
        for (const auto& [_, climber] : m_climbers)
        {
            if (climber.Tower == id && climber.IsSiege)
                taken[climber.Spot % kBowsUp] = true;
        }
        const NiPoint3 cFoot = OfTower(tower.Is, 0.f, kFootBack, 0.f);
        for (uint32_t spot = 0; spot < kBowsUp; ++spot)
        {
            if (taken[spot])
                continue;
            Actor* pBest = nullptr;
            float best = kComesToLadder;
            for (const auto& [formId, fighter] : m_fighters)
            {
                if (!HoldsInside(formId) || !IsOwn(formId) || m_climbers.count(formId) || m_workers.count(formId) || m_orders.count(formId) || m_marching.count(formId) || m_healers.count(formId))
                    continue;
                if (const auto cNot = m_noClimb.find(formId); cNot != m_noClimb.end() && aNow < cNot->second)
                    continue;
                Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
                if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || pActor->actorState.IsBleedingOut() || RiderService::StaysUp(pActor) || m_pFront->IsOutside(pActor->position.x, pActor->position.y))
                    continue;
                const float cAway = Flat(pActor->position, cFoot);
                if (cAway >= best || (!m_bowmen.count(formId) && !HoldsBow(pActor)))
                    continue;
                best = cAway;
                pBest = pActor;
            }
            if (!pBest)
                break;
            m_bowmen.insert(pBest->formID);
            Climber climber{id, 0};
            climber.IsSiege = true;
            climber.Spot = static_cast<uint8_t>(spot);
            m_climbers[pBest->formID] = climber;
            Fighter& fighter = m_fighters[pBest->formID];
            fighter.LineSpot = -1;
            fighter.pLineGate = nullptr;
            spdlog::info("Siege: {:X} is sent to the ladder {} beside {}", pBest->formID, id, m_pFront->cpName);
        }
    }
}
