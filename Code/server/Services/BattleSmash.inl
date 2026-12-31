// Part of BattleService.cpp. Soldiers who storm a place smash its houses and walls (31/12/2026 14:45): whoever isn't fighting somebody
// goes to a house or a piece of wall and hits it with his weapon until it's down. What stands in a game is decided there, this one only
// says who goes where and takes what each does off the house once he's really at it

namespace
{
constexpr double kSmashLook = 2.;       // seconds
constexpr float kSmashFrom = 3500.f;    // so far somebody goes for a house
constexpr float kSmashAt = 240.f;       // so close to his place he's at it
constexpr double kSmashes = 6.;         // health a second, each of them
constexpr size_t kMostSmash = 160;      // of one place at once
constexpr uint32_t kMostAtHouse = 8, kMostAtWall = 6;
constexpr float kBreachFrom = 12000.f;   // from so far somebody walks to a gap in the wall around a place
constexpr float kBreachPast = 200.f;    // so far behind it he is sent
constexpr size_t kMostThrough = 90;     // at once, the others follow
} // namespace

// The fallen stretches of the wall around a place that can be walked through: the walk map has to run under them
std::vector<BattleService::Breach> BattleService::BreachesOf(size_t aPlace) const noexcept
{
    std::vector<Breach> out;
    const Ruin& ruin = m_world.ctx().at<RuinService>().Get();
    for (const auto& wall : Building::Of(aPlace))
    {
        if (wall.Is != Building::kWall || !wall.Through || ruin.Of(wall.GetIndex()).Is != Building::kRuin)
            continue;
        const auto cMiddle = wall.GetMiddle();
        const float cX = static_cast<float>(cMiddle.X), cY = static_cast<float>(cMiddle.Y), cTurn = wall.Turn * 0.01745329f;
        const float cFar = static_cast<float>(wall.High.Y - wall.Low.Y) * wall.Scale / 2.f + kBreachPast;
        const float cOnX = std::sin(cTurn) * cFar, cOnY = std::cos(cTurn) * cFar;
        const bool cIsAhead = CityGate::IsWalledIn(aPlace, cX + cOnX, cY + cOnY);
        if (cIsAhead == CityGate::IsWalledIn(aPlace, cX - cOnX, cY - cOnY))
            continue; // not a stretch of the wall around it
        const float cSide = cIsAhead ? 1.f : -1.f;
        Breach breach{};
        breach.Building = wall.GetIndex();
        breach.In = {cX + cSide * cOnX, cY + cSide * cOnY, static_cast<float>(wall.At.Z)};
        breach.Turn = static_cast<uint16_t>(std::lround(std::atan2(cSide * cOnX, cSide * cOnY) * 57.29578 + 720.) % 360);
        out.push_back(breach);
    }
    return out;
}

void BattleService::WatchSmash() noexcept
{
    if (Now() < m_nextSmash)
        return;
    const double cPassed = std::clamp(Now() - std::exchange(m_smashAt, Now()), 0., 4.);
    m_nextSmash = Now() + kSmashLook;
    auto& ruins = m_world.ctx().at<RuinService>();
    const auto cAll = Building::All();
    std::vector<size_t> stormed;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        if (!Building::Of(place).empty() && (ruins.IsSmashing(place) || m_war.IsStormed(place)))
            stormed.push_back(place);
    if (stormed.empty())
    {
        m_smashers.clear();
        return;
    }
    std::map<uint32_t, const Someone*> men;
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || someone.IsDead || someone.IsConjured || someone.IsLetGo || someone.IsLed || !someone.World || m_repairs.count(someone.Id) || IsArcher(someone.Kind))
            continue;
        if (someone.IsOfPlatoon)
        {
            // Whoever follows his player stays with him
            const auto it = m_platoon.find(someone.Id);
            if (it == m_platoon.end() || !it->second.Step || it->second.Step->What != SquadStep::kTake)
                continue;
        }
        men.emplace(someone.Id, &someone);
    }
    // Who storms there: not the holder's and not a friend of theirs. The test order /ruin smash lets anybody
    const auto cStorms = [&](const Someone& acWho, size_t aPlace) {
        if (ruins.IsSmashing(aPlace))
            return true;
        const auto cHolder = m_war.HolderOf(aPlace);
        return acWho.Side != 0xFF && !IsDefender(acWho.Tag) && (!cHolder || (*cHolder != acWho.Side && m_war.GetRelation(*cHolder, acWho.Side) != War::Relation::kAlly));
    };
    std::map<size_t, uint32_t> at;      // by building
    std::map<size_t, uint32_t> atPlace; // and by place
    std::map<uint32_t, Smasher> still;
    // First in: whoever stands outside a place with a gap in its wall walks through it, gate or no gate
    size_t through = 0;
    for (const size_t cPlace : stormed)
    {
        const auto cBreaches = BreachesOf(cPlace);
        if (cBreaches.empty())
            continue;
        size_t here = 0;
        for (const auto& [id, pWho] : men)
        {
            if (here >= kMostThrough)
                break;
            const float cX = static_cast<float>(pWho->At.X), cY = static_cast<float>(pWho->At.Y);
            if (still.count(id) || !cStorms(*pWho, cPlace) || CityGate::IsWalledIn(cPlace, cX, cY))
                continue;
            const Breach* pBest = nullptr;
            float nearest = kBreachFrom;
            for (const Breach& breach : cBreaches)
                if (const float cAway = std::hypot(static_cast<float>(breach.In.X) - cX, static_cast<float>(breach.In.Y) - cY); cAway < nearest)
                    nearest = cAway, pBest = &breach;
            if (!pBest)
                continue;
            Smasher spot{};
            spot.Building = pBest->Building;
            spot.At = pBest->In;
            spot.Turn = pBest->Turn;
            spot.IsThrough = true;
            still.emplace(id, spot);
            ++here;
            ++through;
        }
    }
    for (const auto& [id, spot] : m_smashers)
    {
        if (spot.IsThrough || still.count(id))
            continue;
        const auto who = men.find(id);
        const size_t cPlace = cAll[spot.Building].Place;
        if (who == men.end() || std::find(stormed.begin(), stormed.end(), cPlace) == stormed.end() || !ruins.IsSmashable(spot.Building) || !cStorms(*who->second, cPlace) || std::hypot(who->second->At.X - spot.At.X, who->second->At.Y - spot.At.Y) > kSmashFrom)
            continue;
        if (std::hypot(who->second->At.X - spot.At.X, who->second->At.Y - spot.At.Y) < kSmashAt)
            ruins.Smash(spot.Building, kSmashes * cPassed, who->second->Side);
        ++at[spot.Building];
        ++atPlace[cPlace];
        still.emplace(id, spot);
    }
    for (const size_t cPlace : stormed)
    {
        const auto cHouses = Building::Of(cPlace);
        std::vector<size_t> open;
        for (const auto& house : cHouses)
            if (ruins.IsSmashable(house.GetIndex()))
                open.push_back(house.GetIndex());
        for (const auto& [id, pWho] : men)
        {
            if (atPlace[cPlace] >= kMostSmash)
                break;
            if (still.count(id) || !cStorms(*pWho, cPlace))
                continue;
            const float cX = static_cast<float>(pWho->At.X), cY = static_cast<float>(pWho->At.Y);
            size_t best = cAll.size();
            float nearest = kSmashFrom;
            for (const size_t cIndex : open)
            {
                const auto& house = cAll[cIndex];
                if (at[cIndex] >= (house.Is == Building::kWall ? kMostAtWall : kMostAtHouse))
                    continue;
                // Those who already have somebody go first, so it comes down and they move on
                const float cAway = house.DistanceTo(cX, cY) - static_cast<float>(at[cIndex]) * 60.f;
                if (cAway < nearest)
                    nearest = cAway, best = cIndex;
            }
            if (best >= cAll.size())
                continue;
            const auto& house = cAll[best];
            const uint32_t cNumber = at[best];
            const auto cMiddle = house.GetMiddle();
            Smasher spot{};
            spot.Building = best;
            const Building::Hand* pHand = nullptr;
            float close = 700.f;
            for (size_t i = 0; i < house.Hands.size(); ++i)
            {
                const auto& hand = house.Hands[(i + cNumber) % house.Hands.size()];
                const float cAway = std::hypot(static_cast<float>(hand.At.X) - cX, static_cast<float>(hand.At.Y) - cY);
                if (cAway < close)
                    close = cAway, pHand = &hand;
            }
            // Side by side, not all on one spot
            const float cSide = (static_cast<float>(cNumber % 8) - 3.5f) * 65.f;
            const auto cOut = pHand ? pHand->At : house.GetWayOut(cX, cY, 60.f);
            const double cToX = cMiddle.X - cOut.X, cToY = cMiddle.Y - cOut.Y, cLong = std::max(std::hypot(cToX, cToY), 1.);
            spot.At = {static_cast<float>(cOut.X - cToY / cLong * cSide), static_cast<float>(cOut.Y + cToX / cLong * cSide), static_cast<float>(pHand ? static_cast<double>(pHand->At.Z) : pWho->At.Z)};
            spot.Turn = static_cast<uint16_t>(std::lround(std::atan2(cToX, cToY) * 57.29578 + 720.) % 360);
            ++at[best];
            ++atPlace[cPlace];
            still.emplace(id, spot);
        }
    }
    if (still.size() != m_smashers.size())
        spdlog::info("Smashing: {} soldiers are at {} houses and walls, {} walk in through a gap", still.size() - through, std::count_if(at.begin(), at.end(), [](const auto& acOne) { return acOne.second != 0; }), through);
    m_smashers = std::move(still);
}
