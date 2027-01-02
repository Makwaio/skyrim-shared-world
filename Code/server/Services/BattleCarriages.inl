// Part of BattleService.cpp. 1/1/2027: "My soldiers arrest my attackers instead of killing them, one in-game day in jail", and of the
// prison carriage: "people in the carriage can be rescued", "all units including horse archers can damage the carriage and make it break",
// "soldiers escorting the carriage don't need to be killed for the prisoners to be freed, but the guards will also target prisoners if they
// get off before their destination". Nobody fights harder or weaker for any of it: a carriage is no fighter, and only whom they go for changes

namespace
{
constexpr double kMeleeAt = 600., kShootsFrom = 2500.; // how close one has to be to damage a carriage
constexpr double kBlow = 0.02, kShot = 0.01, kMostBlows = 0.10; // of the whole of it, a second
constexpr double kCutsLoose = 350.;                    // so close to one that stands still
constexpr double kHunts = 2500., kHuntsFor = 60.;      // its guards, and how long
constexpr double kFightOver = 2000.;                   // no enemy that close: the subdued one is led off
constexpr double kLedAtLast = 180., kBroughtAtLast = 300., kWaitsForOne = 240.; // seconds
} // namespace

bool BattleService::CallCarriage(uint8_t aSide, float aX, float aY) noexcept
{
    auto& shackles = m_world.ctx().at<ShackleService>();
    // One that is on its way there or waits there does for them too
    for (const auto& [id, trip] : shackles.GetTrips())
    {
        if (trip.Side == aSide && !trip.IsBroken && trip.Is.Now <= CartCall::Stage::kWaits && std::hypot(trip.Is.Where.X - aX, trip.Is.Where.Y - aY) < 3.f * CartCall::Rules{}.MostOff)
            return true;
    }
    for (const auto& [city, wagons] : m_war.GetWagons())
    {
        for (const War::CarriageCall& call : wagons.Waiting)
        {
            if (call.Side == aSide && std::hypot(call.X - aX, call.Y - aY) < 3. * CartCall::Rules{}.MostOff)
                return true;
        }
    }
    War::CarriageCall call{aSide, aX, aY};
    uint32_t army = 0;
    for (const War::Army& one : m_war.GetArmies())
    {
        const auto cAt = one.Side == aSide && one.Is <= War::State::kSiege && m_war.IsLed(one) ? m_war.SpotOf(one) : std::nullopt;
        if (cAt && std::hypot(cAt->X - aX, cAt->Y - aY) < 5000.)
            army = one.Id;
    }
    call.Army = army;
    std::string why;
    if (m_war.OrderCarriage(call, "", why))
    {
        spdlog::info("Battle: {} of side {} call a prison carriage to {:.0f} {:.0f}", army ? "the commander" : "the men", aSide, aX, aY);
        return true;
    }
    spdlog::info("Battle: no carriage can be made ({}), a cart is called instead", why);
    return shackles.SendCart(aSide, aX, aY).has_value();
}

std::optional<uint8_t> BattleService::SideOfPrisoner(uint32_t aWho) const noexcept
{
    for (const Watcher& player : m_players)
    {
        if (player.pPlayer && player.pPlayer->GetCharacter() == static_cast<entt::entity>(aWho))
        {
            const int cSide = m_table.SideOf(player.Account);
            return cSide < 0 ? std::nullopt : std::optional(static_cast<uint8_t>(cSide));
        }
    }
    const std::string cKey = KeyOfBody(aWho);
    for (const auto& captive : m_war.GetCaptives().All())
    {
        if (!cKey.empty() && captive.Key == cKey)
            return captive.Side;
    }
    return SideOfBody(aWho);
}

void BattleService::Subdue(uint32_t aWho, uint32_t aSoldier) noexcept
{
    if (!ShackleService::IsOn() || m_subdued.size() >= 32 || m_subdued.count(aWho) || HeadOf(aWho))
        return;
    const auto cBodyOf = [&](uint32_t aId) { return std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == aId; }); };
    const auto who = cBodyOf(aWho), soldier = cBodyOf(aSoldier);
    if (who == m_everybody.end() || soldier == m_everybody.end() || who->IsDead || who->IsPlayer || who->IsConjured || who->Tag.ModId == NotifySpawnEnemies::kCaptiveTag || who->Tag.ModId == NotifySpawnEnemies::kThiefTag ||
        !soldier->IsSoldier || soldier->IsDead || soldier->Side >= BattleSide::All().size() || soldier->World != who->World || std::hypot(soldier->At.X - who->At.X, soldier->At.Y - who->At.Y) > 4000.f)
        return;
    auto& shackles = m_world.ctx().at<ShackleService>();
    const auto cWho = static_cast<entt::entity>(aWho);
    if (shackles.HolderOf(cWho))
        return;
    const Someone cHim = *who;
    const uint8_t cSide = soldier->Side;
    if (!shackles.Bind(cWho, entt::null, cSide))
        return;
    shackles.Kneel(cWho);
    Subdued one{cSide, 0, Now()};
    if (cHim.IsSoldier) // he is out of the fight as if he had fallen
    {
        FallsOut(cHim);
        const std::string cKey = m_war.GetCaptives().NewKey();
        one.Number = static_cast<uint32_t>(std::strtoul(cKey.c_str() + 7, nullptr, 10));
        if (auto* pCharacter = m_world.try_get<CharacterComponent>(cWho))
            pCharacter->SpawnTag = GameId(NotifySpawnEnemies::kCaptiveTag, one.Number);
    }
    if (cHim.World == IdOf(kSkyrim, kTamriel))
        one.Called = CallCarriage(cSide, cHim.At.X, cHim.At.Y);
    m_subdued[aWho] = one;
    spdlog::info("Battle: {:X} attacked a player and is arrested by the men of {}", aWho, BattleSide::All()[cSide].cpName);
    SaveIn(1.);
}

void BattleService::WatchSubdued() noexcept
{
    if (m_subdued.empty())
        return;
    auto& shackles = m_world.ctx().at<ShackleService>();
    for (auto it = m_subdued.begin(); it != m_subdued.end();)
    {
        const auto& [id, one] = *it;
        const auto cWho = static_cast<entt::entity>(id);
        const auto body = std::find_if(m_everybody.begin(), m_everybody.end(), [&, cId = id](const Someone& acOne) { return acOne.Id == cId; });
        const auto cHolder = m_world.valid(cWho) ? shackles.HolderOf(cWho) : std::nullopt;
        if (body == m_everybody.end() || body->IsDead || !cHolder) // gone, or somebody cut them loose
        {
            it = m_subdued.erase(it);
            continue;
        }
        const double cSince = Now() - one.Since;
        if (one.Called)
        {
            // Into the carriage when it's there and stands. It takes them to its city
            bool isIn = false, isComing = false;
            for (const auto& [trip, cart] : shackles.GetTrips())
            {
                if (cart.Side != one.Side || cart.IsBroken || cart.Is.Now > CartCall::Stage::kWaits)
                    continue;
                isComing = true;
                if (cart.Is.Now == CartCall::Stage::kWaits && shackles.PutIn(cWho, trip, 3.f * CartCall::Rules{}.MostOff))
                {
                    isIn = true;
                    m_riding.insert(id);
                    break;
                }
            }
            if (isIn)
            {
                it = m_subdued.erase(it);
                continue;
            }
            if (isComing || cSince < kWaitsForOne)
            {
                ++it;
                continue;
            }
        }
        const Someone* pGuard = nullptr;
        bool isFoeNear = false;
        double nearest = 1500.;
        for (const Someone& other : m_everybody)
        {
            if (!other.IsSoldier || other.IsDead || other.Side >= BattleSide::All().size() || other.World != body->World || other.Id == id || m_subdued.count(other.Id))
                continue;
            const double cAway = std::hypot(other.At.X - body->At.X, other.At.Y - body->At.Y);
            if (cAway < kFightOver && other.Side != one.Side && m_war.GetRelation(one.Side, other.Side) == War::Relation::kEnemy && !shackles.HolderOf(static_cast<entt::entity>(other.Id)))
                isFoeNear = true;
            if (other.Side == one.Side && cAway < nearest && !shackles.BoundBy(static_cast<entt::entity>(other.Id)) && !shackles.HolderOf(static_cast<entt::entity>(other.Id)))
                nearest = cAway, pGuard = &other;
        }
        if ((isFoeNear || cSince < 8.) && cSince < kLedAtLast)
        {
            ++it;
            continue;
        }
        size_t city = BattleRoad::kPlaces;
        double closestSoFar = 1e18;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            const BattleMuster* pNew = i >= BattleRoad::kNewCities ? BattleMuster::At(i) : nullptr;
            if (!CaptiveGround::Has(i) || (i >= BattleRoad::kNewCities && !pNew))
                continue;
            const BattleGround::Point& middle = pNew ? pNew->Middle : BattleGround::All()[i].Middle;
            const double cAway = std::hypot(middle.X - body->At.X, middle.Y - body->At.Y);
            if (m_war.HolderOf(i) == one.Side && cAway < closestSoFar)
                city = i, closestSoFar = cAway;
        }
        if (city >= BattleRoad::kPlaces) // they have no jail: let go after a while
        {
            if (cSince < kBroughtAtLast)
            {
                ++it;
                continue;
            }
            shackles.Untie(cWho);
        }
        else if (pGuard && shackles.Pass(cWho, static_cast<entt::entity>(pGuard->Id), one.Side) && shackles.MarchToJail(cWho, city, 1))
            spdlog::info("Battle: {:X} walks {:X} to the jail of {}", pGuard->Id, id, War::NameOf(city));
        else
        {
            shackles.Pass(cWho, entt::null, one.Side);
            if (cSince < kBroughtAtLast)
            {
                ++it;
                continue;
            }
            shackles.SendToJail(cWho, city, 1);
        }
        it = m_subdued.erase(it);
    }
}

void BattleService::WatchCarriages() noexcept
{
    if (!ShackleService::IsOn())
        return;
    auto& shackles = m_world.ctx().at<ShackleService>();
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    const auto cIsEnemy = [&](uint8_t aOne, uint8_t aOther) { return aOne != aOther && aOne < BattleSide::All().size() && aOther < BattleSide::All().size() && m_war.GetRelation(aOne, aOther) == War::Relation::kEnemy; };
    std::set<uint32_t> live;
    for (const auto& [id, trip] : shackles.GetTrips())
    {
        live.insert(id);
        const auto cAt = shackles.TripAt(id);
        if (!cAt || trip.Is.Now == CartCall::Stage::kIsHome)
            continue;
        const auto cFar = [&](double aX, double aY) { return std::hypot(aX - cAt->x, aY - cAt->y); };
        // Whoever was on it and is loose now got off before it was there
        std::set<uint32_t> aboard;
        for (const auto cWho : shackles.InCart(id))
            aboard.insert(World::ToInteger(cWho));
        for (const uint32_t cWho : m_aboard[id])
        {
            const auto cEntity = static_cast<entt::entity>(cWho);
            if (!aboard.count(cWho) && m_world.valid(cEntity) && !shackles.HolderOf(cEntity))
                m_escaped[cWho] = {trip.Side, Now()};
        }
        m_aboard[id] = aboard;

        if (!trip.IsBroken)
        {
            double blows = 0.;
            for (const Someone& someone : m_everybody)
            {
                if (!someone.IsSoldier || someone.IsDead || someone.World != cTamriel || !cIsEnemy(someone.Side, trip.Side) || shackles.HolderOf(static_cast<entt::entity>(someone.Id)))
                    continue;
                const double cAway = cFar(someone.At.X, someone.At.Y);
                const uint8_t cKind = static_cast<uint8_t>(someone.Kind & ~BattleSide::kBetter);
                const bool cShoots = cKind == BattleSide::kSword /* the archer on a horse */ || cKind == BattleSide::kBow || cKind == BattleSide::kMage || cKind == BattleSide::kEliteBow;
                blows += cAway < kMeleeAt ? kBlow : cShoots && cAway < kShootsFrom ? kShot : 0.;
            }
            // Those nobody sees right now are there as well
            const auto cUnseen = [&](uint8_t aSide, const March& acWalk) {
                if (!cIsEnemy(aSide, trip.Side) || !acWalk.IsOn() || acWalk.AreHiding())
                    return;
                for (const March::Lead& lead : acWalk.Unseen())
                {
                    if (cFar(lead.At.X, lead.At.Y) < kMeleeAt)
                        blows += kBlow * std::min<uint32_t>(lead.Men, 5);
                }
            };
            for (const War::Army& army : m_war.GetArmies())
            {
                if (army.Is <= War::State::kSiege && army.Waits <= 0.)
                    cUnseen(army.Side, army.Walk);
            }
            for (const Patrols::Patrol& patrol : m_patrols.All())
            {
                if (patrol.Waits <= 0.)
                    cUnseen(patrol.Side, patrol.Walk);
            }
            if (blows > 0. && shackles.Damage(id, std::min(blows, kMostBlows)))
                m_war.Tell(fmt::format("A prison carriage of {} is broken and stands still", BattleSide::All()[trip.Side].cpName));
        }
        // It stands still: one of theirs, or an enemy of its guards, cuts them loose. The guards can stay alive
        if (trip.IsBroken || (trip.Is.Speed <= 0.f && trip.Is.Now == CartCall::Stage::kGoesHome))
        {
            for (const uint32_t cWho : aboard)
            {
                const auto cTheirs = SideOfPrisoner(cWho);
                const bool cIsFreed = std::any_of(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) {
                    return acOne.IsSoldier && !acOne.IsDead && acOne.World == cTamriel && acOne.Side != trip.Side && acOne.Side < BattleSide::All().size() && ((cTheirs && acOne.Side == *cTheirs) || cIsEnemy(acOne.Side, trip.Side)) && cFar(acOne.At.X, acOne.At.Y) < kCutsLoose;
                });
                if (cIsFreed)
                {
                    shackles.Loose(static_cast<entt::entity>(cWho));
                    spdlog::info("Battle: {:X} is cut loose from the standing carriage {}", cWho, id);
                }
            }
        }
    }
    std::erase_if(m_aboard, [&](const auto& acOne) { return !live.count(acOne.first); });

    // Its guards go for those who got off
    std::map<uint32_t, uint32_t> hunts;
    for (auto it = m_escaped.begin(); it != m_escaped.end();)
    {
        const auto& [id, one] = *it;
        const auto body = std::find_if(m_everybody.begin(), m_everybody.end(), [&, cId = id](const Someone& acOne) { return acOne.Id == cId; });
        if (body == m_everybody.end() || body->IsDead || Now() - one.Since > kHuntsFor || shackles.HolderOf(static_cast<entt::entity>(id)))
        {
            it = m_escaped.erase(it);
            continue;
        }
        for (const Someone& guard : m_everybody)
        {
            if (guard.IsSoldier && !guard.IsDead && guard.Side == one.Side && guard.Id != id && guard.World == body->World && std::hypot(guard.At.X - body->At.X, guard.At.Y - body->At.Y) < kHunts)
                hunts[guard.Id] = id;
        }
        ++it;
    }
    shackles.SetHunts(std::move(hunts));
}
