// Included at the end of BattleService.cpp: soldiers whose player has gone into a house, and nobody else's game has them.
// They used to be taken away at once, and others came in their place later (31/12 07:16: nobody vanishes, the war goes on somehow).
// Now they stay in the world without a game that runs them. While nobody sees it the server lets them fight on by numbers: men fall where they
// stood, the others go on to the next flag, a shut gate is hacked at. Whoever comes out of the house finds them where they are by then.

namespace
{
constexpr float kOfTheHouse = 9000.f;                    // so far from the door they belong to what the player has just left
constexpr double kComesBack = 20., kSleepsMost = 1200.;  // seconds without a player around there (one who comes out is nowhere for a moment), and at the longest
constexpr double kSettlesIn = 2.5;                       // a game needs that long until it shows them, before it runs them
constexpr uint8_t kTriesMost = 8;
constexpr uint32_t kWakesAtOnce = 20;                     // in a second
constexpr size_t kFallenMost = 25;                       // of the dead, the game leaves everybody after the 128th standing in the air
constexpr float kFightsAt = 2200.f, kGoesAt = 230.f;     // who's in a fight with whom, and how fast they walk to the next
constexpr double kFallsAfter = 55.;                      // seconds a man lasts against one like him
constexpr uint32_t kAtTheDoor = 9;                       // who can reach a gate
} // namespace

bool BattleService::StaysHere(entt::entity aEntity) noexcept
{
    const Someone cWho = See(aEntity);
    if (!cWho.IsSoldier || cWho.IsOfPlatoon || cWho.IsConjured || cWho.IsLed || !cWho.World || (!IsMarcher(cWho.Tag) && (cWho.Tag.BaseId >> 9) == 1))
        return false;
    if (const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity); !pCharacter || pCharacter->RidesOn)
        return false;
    if (!cWho.IsDead && IsDone(cWho))
        return false;
    if (std::none_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return Flat(acPlayer.At, cWho.At) < kOfTheHouse; }))
        return false;
    auto it = m_sleepers.find(cWho.Id);
    if (it == m_sleepers.end())
    {
        if (cWho.IsDead && std::count_if(m_sleepers.begin(), m_sleepers.end(), [](const auto& acOne) { return acOne.second.IsDead; }) >= static_cast<std::ptrdiff_t>(kFallenMost))
            return false;
        it = m_sleepers.emplace(cWho.Id, Sleeper{}).first;
        it->second.Since = it->second.NearAt = Now();
    }
    Sleeper& sleeper = it->second;
    sleeper.IsDead = cWho.IsDead;
    if (sleeper.IsAwake) // a game had him in between
    {
        sleeper.IsAwake = false;
        if (Now() - sleeper.WokeAt > 20.)
        {
            sleeper = Sleeper{};
            sleeper.Since = Now();
            sleeper.IsDead = cWho.IsDead;
        }
        sleeper.NearAt = Now();
    }
    sleeper.SeenAt = 0.;
    return sleeper.Tries < kTriesMost;
}

void BattleService::WatchSleepers() noexcept
{
    if (m_sleepers.empty())
        return;
    std::vector<uint32_t> gone;
    uint32_t woke = 0, count = 0;
    for (auto it = m_sleepers.begin(); it != m_sleepers.end();)
    {
        const auto cEntity = static_cast<entt::entity>(it->first);
        const auto* pOwner = m_world.valid(cEntity) ? m_world.try_get<OwnerComponent>(cEntity) : nullptr;
        Sleeper& sleeper = it->second;
        if (!pOwner || (pOwner->GetOwner() && Now() - sleeper.WokeAt > 30.))
        {
            it = m_sleepers.erase(it);
            continue;
        }
        const uint32_t cId = it->first;
        ++it;
        if (pOwner->GetOwner())
            continue;
        ++count;
        const Someone cWho = See(cEntity);
        const auto* pCell = m_world.try_get<CellIdComponent>(cEntity);
        const Watcher *pHost = nullptr, *pInside = nullptr;
        for (const Watcher& player : m_players)
        {
            if (Flat(player.At, cWho.At) >= kOfTheHouse)
                continue;
            if (player.World != cWho.World)
                pInside = &player;
            else if (pCell && player.pPlayer->GetCellComponent().IsInRange(*pCell, false) && !player.pPlayer->IsPaused() && Answers(player.Id) && (!pHost || Flat(player.At, cWho.At) < Flat(pHost->At, cWho.At)))
                pHost = &player;
        }
        if (pInside || pHost)
            sleeper.NearAt = Now();
        if ((!cWho.IsDead && IsDone(cWho)) || Now() - sleeper.Since > kSleepsMost || Now() - sleeper.NearAt > kComesBack)
        {
            gone.push_back(cId);
            continue;
        }
        if (!pHost)
        {
            sleeper.SeenAt = 0.;
            continue;
        }
        if (sleeper.SeenAt <= 0.)
        {
            sleeper.SeenAt = Now();
            if (sleeper.Tries) // didn't have him the last time
                m_world.GetCharacterService().SendOnceMore(pHost->pPlayer, cEntity);
            continue;
        }
        if (Now() - sleeper.SeenAt < kSettlesIn || woke >= kWakesAtOnce)
            continue;
        ++sleeper.Tries;
        sleeper.IsAwake = true;
        sleeper.WokeAt = Now();
        m_world.GetCharacterService().Wake(pHost->pPlayer, cEntity);
        ++woke;
    }
    for (const uint32_t cId : gone)
    {
        m_sleepers.erase(cId);
        TakeAway(cId);
    }
    if (woke || !gone.empty() || (count && Now() >= m_sleepersTold))
    {
        m_sleepersTold = Now() + 30.;
        spdlog::info("Battle: {} soldiers wait for a player to come out of a house, {} of them go on now, {} are let go", count, woke, gone.size());
    }
}

bool BattleService::IsAsleep(uint32_t aId) const noexcept
{
    const auto it = m_sleepers.find(aId);
    return it != m_sleepers.end() && !it->second.IsAwake;
}

void BattleService::MoveTo(uint32_t aId, const Battle::Spot& acAt) noexcept
{
    const auto cEntity = static_cast<entt::entity>(aId);
    auto* pMovement = m_world.valid(cEntity) ? m_world.try_get<MovementComponent>(cEntity) : nullptr;
    auto* pCell = pMovement ? m_world.try_get<CellIdComponent>(cEntity) : nullptr;
    if (!pCell || !IsAsleep(aId))
        return;
    if (const float cX = acAt.X - pMovement->Position.x, cY = acAt.Y - pMovement->Position.y; std::hypot(cX, cY) > 1.f)
        pMovement->Rotation.z = std::atan2(cX, cY); // they look where they go
    pMovement->Position = {acAt.X, acAt.Y, acAt.Z};
    pCell->CenterCoords = GridCellCoords::CalculateGridCellCoords(acAt.X, acAt.Y);
}

// Once a second. A man lasts about as long as in a game, a gate as long as against so many
bool BattleService::FightOn(const Clash& acClash) noexcept
{
    const uint8_t cCity = acClash.City;
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    if (m_sleepers.empty() || acClash.Fight.GetState() != Battle::State::kFight)
        return false;
    if (std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.World && IsAround(acPlayer, cCity); }))
        return false;
    std::vector<const Someone*> defenders, attackers;
    for (const Someone& someone : m_everybody)
    {
        if (someone.IsSoldier && !someone.IsDead && !someone.IsConjured && someone.World == cTamriel && !acClash.Before.count(someone.Id) && IsAsleep(someone.Id) &&
            m_world.valid(static_cast<entt::entity>(someone.Id)) && CityOf(someone) == cCity)
            (IsDefender(someone.Tag) ? defenders : attackers).push_back(&someone);
    }
    if (attackers.empty())
        return false; // the rest of them are counted once it's settled
    const BattleGround& ground = BattleGround::Of(cCity);
    const bool cIsShut = m_war.GetGates().IsShut(cCity);
    const auto cIsIn = [&](const Battle::Spot& acAt) { return CityGate::IsWalledIn(cCity, acAt.X, acAt.Y); };
    std::uniform_real_distribution<double> dice(0., 1.);

    // Where they go: to the first flag the attackers don't have yet
    const auto& poles = acClash.Fight.GetPoles();
    const auto& rules = acClash.Fight.GetRules();
    std::optional<Battle::Spot> goal;
    for (size_t i = 0; i < poles.size() && i < rules.Flags.size() && !goal; ++i)
    {
        if (poles[i].Side != rules.Attacks)
            goal = rules.Flags[i];
    }
    if (!goal && !ground.Goals.empty())
        goal = Battle::Spot{static_cast<float>(ground.Goals.back().X), static_cast<float>(ground.Goals.back().Y), static_cast<float>(ground.Goals.back().Z)};
    // There's ground under these
    std::vector<Battle::Spot> spots;
    const auto cAdd = [&](const BattleGround::Point& acPoint) {
        if (const Battle::Spot cSpot{static_cast<float>(acPoint.X), static_cast<float>(acPoint.Y), static_cast<float>(acPoint.Z) + 10.f}; goal && Flat(cSpot, *goal) < 1600.f && std::abs(cSpot.Z - goal->Z) < 400.f)
            spots.push_back(cSpot);
    };
    if (goal)
    {
        spots.push_back({goal->X, goal->Y, goal->Z + 10.f});
        std::for_each(ground.Goals.begin(), ground.Goals.end(), cAdd);
        std::for_each(ground.Posts.begin(), ground.Posts.end(), cAdd);
        std::for_each(ground.People.begin(), ground.People.end(), [&](const BattleGround::Person& acPerson) { cAdd(acPerson.Door); });
    }

    std::map<size_t, uint32_t> hacks;
    std::vector<uint32_t> fallen;
    const auto cTakeTurn = [&](const std::vector<const Someone*>& acOurs, const std::vector<const Someone*>& acTheirs, bool aAttacks) {
        for (const Someone* pMan : acOurs)
        {
            const bool cAmIn = cIsIn(pMan->At);
            const auto cCount = [&](const std::vector<const Someone*>& acOf) {
                return static_cast<double>(std::count_if(acOf.begin(), acOf.end(), [&](const Someone* apOther) { return Flat(apOther->At, pMan->At) < kFightsAt && (!cIsShut || cIsIn(apOther->At) == cAmIn); }));
            };
            Sleeper& sleeper = m_sleepers[pMan->Id];
            if (const double cFoes = cCount(acTheirs); cFoes > 0.)
            {
                sleeper.There = 0.;
                if (dice(m_random) < std::clamp(cFoes / std::max(cCount(acOurs), 1.), 0.4, 2.5) / kFallsAfter)
                    fallen.push_back(pMan->Id);
                continue;
            }
            if (cIsShut && !cAmIn && BreachesOf(cCity).empty()) // through a gap nobody waits at the gate
            {
                if (!aAttacks)
                    continue;
                const CityGate* pNearest = nullptr;
                float nearest = 6000.f; // so far they walk to it, and stand where they were when somebody looks again
                for (const CityGate& gate : CityGate::Of(cCity))
                {
                    if (const float cAway = Flat(pMan->At, {static_cast<float>(gate.At.X), static_cast<float>(gate.At.Y), 0.f}); cAway < nearest)
                    {
                        nearest = cAway;
                        pNearest = &gate;
                    }
                }
                if (pNearest && Now() - sleeper.Since > nearest / kGoesAt)
                    ++hacks[pNearest->GetIndex()];
                continue;
            }
            if (!goal || (cIsShut && !aAttacks) || Flat(pMan->At, *goal) < 900.f)
            {
                sleeper.There = 0.;
                continue;
            }
            if (sleeper.There <= 0.)
                sleeper.There = Now() + 4. + Flat(pMan->At, *goal) * 1.3 / kGoesAt + dice(m_random) * 6.;
            else if (Now() >= sleeper.There)
            {
                // Everybody at a place of his own
                Battle::Spot at = spots[pMan->Id % spots.size()];
                const float cTurn = static_cast<float>(pMan->Id % 97) * 2.39996f, cOut = 40.f + 15.f * static_cast<float>(pMan->Id % 5);
                at.X += cOut * std::sin(cTurn);
                at.Y += cOut * std::cos(cTurn);
                sleeper.There = 0.;
                MoveTo(pMan->Id, at);
            }
        }
    };
    cTakeTurn(attackers, defenders, true);
    cTakeTurn(defenders, attackers, false);
    for (const auto& [gate, count] : hacks)
        m_war.GetGates().Hack(gate, std::min(count, kAtTheDoor), 1.);
    for (const uint32_t cId : fallen)
    {
        constexpr uint32_t kHealth = 24;
        const auto cEntity = static_cast<entt::entity>(cId);
        const Someone cWho = See(cEntity);
        m_world.get<CharacterComponent>(cEntity).SetDead(true);
        if (auto* pValues = m_world.try_get<ActorValuesComponent>(cEntity))
            pValues->CurrentActorValues.ActorValuesList[kHealth] = 0.f;
        m_sleepers[cId].IsDead = true;
        FallsOut(cWho);
    }
    if (!fallen.empty() || Now() >= m_sleepersTold)
        spdlog::info("Battle: nobody looks at {}: {} against {}, {} of them fall, {} at a gate", ground.cpName, attackers.size(), defenders.size(), fallen.size(), hacks.empty() ? 0u : hacks.begin()->second);
    return true;
}
