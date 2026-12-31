// Part of BattleService.cpp. Soldiers and guards repair what is broken in their land (31/12/2026 12:30): the gates and walls of a place,
// its houses, and the outposts (BattleOutposts.inl). Half of those who guard a place go to work when nobody attacks it, a group that was sent
// for it all of them (War::KeepWorks), and a player's own men when he tells them to

namespace
{
constexpr double kRepairsLook = 3.;      // seconds
constexpr float kRepairSeen = 9000.f;    // of a player: closer than that somebody has to be seen at it
constexpr float kRepairFrom = 6000.f;    // whoever is this close to what is broken
constexpr float kAtRepair = 230.f;       // so close to his place he's at it
constexpr size_t kMostRepair = 8;        // of one place at once
constexpr double kPlayerRepairs = 900.;  // seconds a player's men stay at it, then he has to say it again
constexpr float kPlayerRepairsAt = 5000.f;
} // namespace

void BattleService::WatchRepairs() noexcept
{
    if (Now() < m_nextRepairs)
        return;
    m_nextRepairs = Now() + kRepairsLook;
    std::erase_if(m_menders, [&](const auto& acOne) { return Now() > acOne.second; });
    Gates& gates = m_war.GetGates();
    auto& ruins = m_world.ctx().at<RuinService>();
    const auto cGates = CityGate::All();
    const auto cIsSeen = [&](double aX, double aY) { return std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.World && std::hypot(acOne.At.X - aX, acOne.At.Y - aY) < kRepairSeen; }); };
    std::vector<Repair> open;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        uint32_t broken = ruins.DamageAt(place);
        for (const CityGate& acGate : CityGate::Of(place))
            broken += gates.Of(acGate.GetIndex()).IsThere && gates.Of(acGate.GetIndex()).Health < 1.;
        m_war.SetDamage(place, broken);
        if (!broken || m_war.IsStormed(place))
            continue;
        for (const CityGate& acGate : CityGate::Of(place))
        {
            if (!gates.MayMend(acGate.GetIndex()) || !cIsSeen(acGate.At.X, acGate.At.Y))
                continue;
            // Behind it, with their faces to the wood
            const double cX = acGate.Inside.X - acGate.At.X, cY = acGate.Inside.Y - acGate.At.Y, cLong = std::max(std::hypot(cX, cY), 1.);
            static constexpr float s_beside[] = {-55.f, 55.f, -130.f, 130.f};
            for (size_t i = 0; i < (acGate.IsCity ? 4u : 2u); ++i)
            {
                Repair spot{};
                spot.Place = place, spot.What = acGate.GetIndex(), spot.Spot = i, spot.IsGate = true;
                spot.At = {static_cast<float>(acGate.At.X + cX / cLong * 105. - cY / cLong * s_beside[i]), static_cast<float>(acGate.At.Y + cY / cLong * 105. + cX / cLong * s_beside[i]), static_cast<float>(acGate.Inside.Z)};
                spot.Turn = static_cast<uint16_t>(std::lround(std::atan2(-cX, -cY) * 57.29578 + 720.) % 360);
                spot.Does = i == 3 ? NotifyOutposts::Job::kPick : NotifyOutposts::Job::kHammer;
                open.push_back(spot);
            }
        }
        for (const RuinService::Site& site : ruins.SitesAt(place))
        {
            if (!cIsSeen(site.At.X, site.At.Y))
                continue;
            Repair spot{};
            spot.Place = place, spot.What = site.Building, spot.Spot = site.Hand;
            spot.At = {static_cast<float>(site.At.X), static_cast<float>(site.At.Y), static_cast<float>(site.At.Z)};
            spot.Turn = site.Turn;
            spot.Does = site.Burns ? NotifyOutposts::Job::kBucket : site.Hand % 3 == 2 ? NotifyOutposts::Job::kPick : NotifyOutposts::Job::kHammer;
            open.push_back(spot);
        }
    }

    // Who can: 0 not at all, 1 of the place, 2 sent for it, or told by his player
    const auto cCan = [&](const Someone& acWho, const Repair& acSpot) {
        if (!acWho.IsSoldier || acWho.IsDead || acWho.IsConjured || acWho.IsLetGo || acWho.IsLed || !acWho.World || std::hypot(acWho.At.X - acSpot.At.X, acWho.At.Y - acSpot.At.Y) > kRepairFrom)
            return 0;
        if (acWho.IsOfPlatoon)
        {
            const auto it = m_platoon.find(acWho.Id);
            if (it == m_platoon.end() || it->second.Step || !m_menders.count(it->second.Account))
                return 0;
            const auto cHis = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.Account == it->second.Account; });
            return cHis != m_players.end() && std::hypot(cHis->Here.X - acSpot.At.X, cHis->Here.Y - acSpot.At.Y) < kPlayerRepairsAt ? 2 : 0;
        }
        const auto cHolder = m_war.HolderOf(acSpot.Place);
        if (!cHolder || *cHolder != acWho.Side)
            return 0;
        if (IsDefender(acWho.Tag))
            return CityOf(acWho) == acSpot.Place ? 1 : 0;
        if (const War::Army* const pArmy = IsPatrol(acWho.Tag) ? nullptr : ArmyOf(acWho.Tag); pArmy && pArmy->IsWorking && !pArmy->Works.empty())
            return pArmy->Works.front().Place == acSpot.Place ? 2 : 0;
        const Patrols::Patrol* const pPatrol = IsPatrol(acWho.Tag) ? m_patrols.Find(ArmyIdOf(acWho.Tag)) : nullptr;
        return pPatrol && pPatrol->Squad && pPatrol->Stands && m_war.IsMender(pPatrol->Squad, acSpot.Place) ? 2 : 0;
    };
    std::map<uint32_t, const Someone*> known;
    std::map<size_t, uint32_t> guards, busy;
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || someone.IsDead)
            continue;
        known[someone.Id] = &someone;
        if (const auto cPlace = IsDefender(someone.Tag) && !someone.IsOfPlatoon ? CityOf(someone) : std::nullopt)
            ++guards[*cPlace];
    }
    // Whoever is at it stays at it, as long as it's broken
    std::map<uint32_t, Repair> still;
    for (const auto& [id, had] : m_repairs)
    {
        const auto it = std::find_if(open.begin(), open.end(), [&](const Repair& acOne) { return acOne.IsGate == had.IsGate && acOne.What == had.What && acOne.Spot == had.Spot; });
        const auto who = known.find(id);
        const int cHow = it == open.end() || who == known.end() ? 0 : cCan(*who->second, *it);
        if (!cHow)
            continue;
        busy[it->Place] += cHow == 1;
        still.emplace(id, *it);
        open.erase(it);
    }
    for (const Repair& spot : open)
    {
        const Someone* pBest = nullptr;
        double nearest = 1e18;
        int how = 0;
        if (std::count_if(still.begin(), still.end(), [&](const auto& acOne) { return acOne.second.Place == spot.Place; }) >= static_cast<std::ptrdiff_t>(kMostRepair))
            continue;
        for (const auto& [id, pWho] : known)
        {
            const int cHow = still.count(id) ? 0 : cCan(*pWho, spot);
            // The other half keeps its posts
            if (!cHow || (cHow == 1 && (busy[spot.Place] + 1) * 2 > guards[spot.Place] + 1))
                continue;
            const double cAway = std::hypot(pWho->At.X - spot.At.X, pWho->At.Y - spot.At.Y) - (cHow == 2 ? 1e6 : 0.);
            if (cAway < nearest)
                nearest = cAway, pBest = pWho, how = cHow;
        }
        if (!pBest)
            continue;
        busy[spot.Place] += how == 1;
        still.emplace(pBest->Id, spot);
        spdlog::info("Repairs: {:X} works at {} {} of {}", pBest->Id, spot.IsGate ? "gate" : "house", spot.What, War::NameOf(spot.Place));
    }
    m_repairs = std::move(still);
    // Two men mend a gate as fast as it mends where nobody looks, four of them twice as fast
    std::map<size_t, uint32_t> at;
    for (const auto& [id, spot] : m_repairs)
    {
        const Someone& who = *known.at(id);
        if (spot.IsGate && std::hypot(who.At.X - spot.At.X, who.At.Y - spot.At.Y) < kAtRepair)
            ++at[spot.What];
    }
    for (const auto& [gate, men] : at)
        gates.Mend(gate, kRepairsLook / gates.GetRules().Rebuilds * std::clamp(men / 2., 0.5, 3.));
    (void)cGates;
}

// A soldier has that place at that house already, nobody of the village has to come for it (RuinService)
bool BattleService::IsRepairing(size_t aBuilding, size_t aHand) const noexcept
{
    return std::any_of(m_repairs.begin(), m_repairs.end(), [&](const auto& acOne) { return !acOne.second.IsGate && acOne.second.What == aBuilding && acOne.second.Spot == aHand; });
}

// A player has their men repair what is broken around here
void BattleService::OnRepair(const Watcher& acPlayer) noexcept
{
    const auto cMen = std::count_if(m_platoon.begin(), m_platoon.end(), [&](const auto& acOne) { return acOne.second.Account == acPlayer.Account && !acOne.second.IsBack; });
    if (!cMen)
        return TellPlatoonOwner(acPlayer, "You have no men with you who could do it.");
    const int cSide = m_table.SideOf(acPlayer.Account);
    // An outpost of theirs that burnt or was never done
    for (const War::Outpost& post : m_war.GetOutposts())
    {
        if (post.IsBuilt() || post.Burns > 0. || cSide != post.Side || std::hypot(post.X - acPlayer.Here.X, post.Y - acPlayer.Here.Y) > kPlayerBuilds)
            continue;
        m_war.TakeOutpost(post.Id, acPlayer.Account);
        return TellPlatoonOwner(acPlayer, "Your men repair " + m_war.OutpostName(post) + ". Stay close to it.");
    }
    size_t gates = 0, houses = 0;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        for (const CityGate& acGate : CityGate::Of(place))
            gates += m_war.GetGates().Of(acGate.GetIndex()).IsThere && m_war.GetGates().Of(acGate.GetIndex()).Health < 1. && std::hypot(acGate.At.X - acPlayer.Here.X, acGate.At.Y - acPlayer.Here.Y) < kPlayerRepairsAt;
        std::set<size_t> some;
        for (const RuinService::Site& site : m_world.ctx().at<RuinService>().SitesAt(place))
        {
            if (std::hypot(site.At.X - acPlayer.Here.X, site.At.Y - acPlayer.Here.Y) < kPlayerRepairsAt)
                some.insert(site.Building);
        }
        houses += some.size();
    }
    if (!gates && !houses)
        return TellPlatoonOwner(acPlayer, "Nothing is broken around here that they could repair, or it's still being fought over.");
    m_menders[acPlayer.Account] = Now() + kPlayerRepairs;
    m_nextRepairs = 0.;
    TellPlatoonOwner(acPlayer, std::string("Your men go to work on ") + (gates ? gates == 1 ? "the gate" : std::to_string(gates) + " gates" : "") + (gates && houses ? " and " : "") + (houses ? houses == 1 ? "a house" : std::to_string(houses) + " houses" : "") + ". Tell them to follow you when you go on.");
}
