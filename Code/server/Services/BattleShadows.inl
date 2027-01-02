// Part of BattleService.cpp. Spies, and thieves who hunt them, are people where a player can see them: a spy goes along the road like anybody
// else and watches a place from the roadside. Soldiers of whoever isn't his friend look at him, and when they see through him they're after
// him. He runs, and fights when they have him. Thieves creep up behind spies and couriers, and get out of the way of many soldiers
// (31/12/2026 10:47 to 11:57). WarSpies.cpp has the rules, and what happens where nobody looks

namespace
{
constexpr float kShadowSeen = 5200.f, kShadowLost = 8000.f; // from a player
constexpr float kShadowFrom = 1500.f;                       // nobody appears closer than that
constexpr double kShadowComes = 45., kShadowAlone = 20.;    // seconds a game has to bring one in, and until one goes whom nobody sees
constexpr size_t kShadowBodies = 8;
constexpr float kSeesThrough = 640.f, kAfterHim = 2600.f;   // 30 feet: a soldier looks at him, or he sees who is after him. And so far they follow him
constexpr float kThiefSees = 2133.f;                        // a hundred feet
constexpr float kAtHisHeels = 260.f, kManySoldiers = 3500.f;
constexpr uint32_t kTooManyMen = 8, kAfterOne = 4;
constexpr double kEnemyLooks = 0.07, kNeutralLooks = 0.045; // that one of them sees through him, in a second beside him
constexpr double kSpyStands = 0.3;                          // that he turns on a thief instead of running
constexpr double kChased = 25.;                             // seconds that he runs on after nobody is there any more
constexpr float kFallsBack = 900.f;                         // so far behind where he should be: that waits for him
constexpr double kLead = 1100.;                             // he runs for a spot so far ahead of that, so that he never stops at it
constexpr uint32_t kSpyMark = 0x20000000, kHunterMark = 0x40000000; // of their tags

double Luck() noexcept
{
    static std::mt19937 s_random{std::random_device{}()};
    return std::uniform_real_distribution<double>(0., 1.)(s_random);
}
} // namespace

void BattleService::KeepShadows() noexcept
{
    using One = NotifyShadows::One;
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    struct Mover
    {
        uint32_t Key{}, Id{};
        uint8_t Side{};
        bool IsThief{}, IsWatching{}, IsHiding{}, IsBack{};
        Battle::Spot At, Goes; // on the map, and where he heads for
        Battle::Spot Runs{};   // and when he's on his way: the spot ahead that he runs for
        float Away{1e9f};      // from the closest player
    };
    const auto cNearest = [&](const Battle::Spot& acAt) {
        float nearest = 1e9f;
        for (const Watcher& player : m_players)
            nearest = player.World == cTamriel ? std::min(nearest, Flat(player.At, acAt)) : nearest;
        return nearest;
    };
    const auto cSpot = [](const BattleRoad::Place& acPlace) { return Battle::Spot{acPlace.X, acPlace.Y, acPlace.Z}; };
    const auto cIsFriend = [&](uint8_t aSide, uint8_t aOther) { return aSide == aOther || m_war.GetRelation(aSide, aOther) == War::Relation::kAlly; };

    // ---- Who is out there, and how close to somebody
    std::vector<Mover> movers;
    for (const War::Spy& spy : m_war.GetSpies())
    {
        if (spy.Is == War::Spy::State::kDead || spy.Is == War::Spy::State::kWaits)
            continue;
        const bool cWatches = spy.Is == War::Spy::State::kWatches;
        const auto cAt = m_war.ShadowAt(spy.Start, spy.Place, cWatches ? 1e12 : spy.Way, cWatches ? 1300. : 0.);
        if (!cAt)
            continue;
        Mover one{kSpyMark | spy.Id, spy.Id, spy.Side, false, cWatches, false, spy.IsBack, cSpot(*cAt), cSpot(*cAt)};
        one.Away = cNearest(one.At);
        const auto cAhead = cWatches ? std::nullopt : m_war.ShadowAt(spy.Start, spy.Place, spy.Way, !spy.IsScout && spy.IsBack ? kLead : -kLead);
        one.Runs = cAhead ? cSpot(*cAhead) : one.Goes;
        // Where he watches from he isn't there all of a sudden: a bit further down the road when somebody stands right at that spot
        for (double before = 1700.; cWatches && !m_shadows.count(one.Key) && one.Away < kShadowFrom && before < 5000.; before += 400.)
        {
            if (const auto cOther = m_war.ShadowAt(spy.Start, spy.Place, 1e12, before))
                one.At = cSpot(*cOther), one.Away = cNearest(one.At);
        }
        movers.push_back(one);
    }
    for (const War::Thief& thief : m_war.GetThieves())
    {
        if (!thief.Hunts || thief.Is == War::Thief::State::kDead || thief.Is == War::Thief::State::kWaits)
            continue;
        const auto cAt = m_war.ShadowAt(thief.Goes.Start, thief.Goes.Place, thief.Way, 0.), cBehind = m_war.ShadowAt(thief.Goes.Start, thief.Goes.Place, thief.Way, 2500.);
        if (!cAt)
            continue;
        const bool cHides = thief.Hides > 0.;
        Mover one{kHunterMark | thief.Id, thief.Id, thief.Side, true, false, cHides, thief.Goes.IsBack, cSpot(*cAt), cSpot(cHides && cBehind ? *cBehind : *cAt)};
        one.Away = cNearest(one.At);
        const auto cAhead = cHides ? std::nullopt : m_war.ShadowAt(thief.Goes.Start, thief.Goes.Place, thief.Way + kLead, 0.);
        one.Runs = cAhead ? cSpot(*cAhead) : one.Goes;
        movers.push_back(one);
    }

    // ---- Their bodies
    const auto cBodyOf = [&](uint32_t aKey) -> const Someone* {
        const auto it = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Tag == GameId(NotifySpawnEnemies::kThiefTag, aKey); });
        return it == m_everybody.end() ? nullptr : &*it;
    };
    const auto cById = [&](uint32_t aId) -> const Someone* {
        const auto it = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == aId; });
        return it == m_everybody.end() ? nullptr : &*it;
    };
    const auto cTogether = [](const Someone& acA, const Someone& acB) { return acA.World == acB.World && (acA.World || acA.Cell == acB.Cell) && std::abs(acA.At.Z - acB.At.Z) < 700.f; };
    const auto cUnseen = [&](uint32_t aKey) {
        const uint32_t cId = aKey & ~(kSpyMark | kHunterMark);
        const bool cIsThief = (aKey & kHunterMark) != 0;
        m_war.HoldShadow(cId, cIsThief, false);
        cIsThief ? m_war.ShowHunter(cId, false) : m_war.ShowSpy(cId, false);
    };
    std::sort(movers.begin(), movers.end(), [](const Mover& acA, const Mover& acB) { return acA.Away < acB.Away; });
    std::vector<One> tells;
    const auto cTell = [&](uint32_t aWho, One::Kind aDoes, uint32_t aWhom, const Battle::Spot* apAt, uint8_t aName = 0) {
        One& one = tells.emplace_back();
        one.Who = aWho, one.Whom = aWhom, one.Does = aDoes, one.Name = aName;
        if (apAt)
            one.X = static_cast<int32_t>(apAt->X), one.Y = static_cast<int32_t>(apAt->Y), one.Z = static_cast<int32_t>(apAt->Z);
    };
    struct Seen // with a body, alive
    {
        const Mover* pIs;
        const Someone* pBody;
        Shadow* pShadow;
    };
    std::vector<Seen> spies, thieves;
    for (const Mover& mover : movers)
    {
        auto known = m_shadows.find(mover.Key);
        const Someone* pBody = known != m_shadows.end() ? cBodyOf(mover.Key) : nullptr;
        const float cAway = pBody ? std::min(mover.Away, cNearest(pBody->At)) : mover.Away;
        if (known == m_shadows.end())
        {
            if (mover.Away > kShadowSeen || mover.Away < kShadowFrom || mover.IsHiding || m_shadows.size() >= kShadowBodies)
                continue;
            known = m_shadows.emplace(mover.Key, Shadow{}).first;
            known->second.Watched = Now();
            mover.IsThief ? m_war.ShowHunter(mover.Id, true) : m_war.ShowSpy(mover.Id, true);
        }
        Shadow& shadow = known->second;
        if (cAway < kShadowLost)
            shadow.Watched = Now();
        if (shadow.IsGivenUp && !pBody)
        {
            if (Now() - shadow.Watched > kShadowAlone)
                m_shadows.erase(known);
            continue;
        }
        if (pBody && pBody->IsDead)
        {
            // Who has done it: whoever was after him last, else whoever fights for somebody and stands there
            std::optional<uint8_t> by = shadow.BySide < BattleSide::All().size() ? std::optional<uint8_t>(shadow.BySide) : std::nullopt;
            float nearest = 900.f;
            for (const Someone& other : m_everybody)
            {
                if (by || other.IsDead || other.Id == pBody->Id || !cTogether(other, *pBody) || Flat(other.At, pBody->At) >= nearest)
                    continue;
                std::optional<uint8_t> side = other.IsSoldier && other.Side < BattleSide::All().size() ? std::optional<uint8_t>(other.Side) : std::nullopt;
                if (const auto player = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return other.IsPlayer && acPlayer.pPlayer && acPlayer.pPlayer->GetCharacter() == static_cast<entt::entity>(other.Id); }); player != m_players.end())
                {
                    const int cSworn = m_table.SideOf(player->Account);
                    side = cSworn < 0 ? std::nullopt : std::optional<uint8_t>(static_cast<uint8_t>(cSworn));
                }
                if (side && !cIsFriend(*side, mover.Side))
                    nearest = Flat(other.At, pBody->At), by = side;
            }
            spdlog::info("Shadow: {} {} of {} is dead, by {}", mover.IsThief ? "thief" : "spy", mover.Id, BattleSide::All()[mover.Side].cpName, by ? BattleSide::All()[*by].cpName : "nobody's man");
            if (mover.IsThief)
                m_war.ThiefFell(mover.Id);
            else
                m_war.SpyKilled(mover.Id, by);
            if (shadow.ByThief)
                m_war.HunterKilled(shadow.ByThief);
            cUnseen(mover.Key);
            m_shadows.erase(known);
            continue;
        }
        if (Now() - shadow.Watched > kShadowAlone)
        {
            if (pBody)
                TakeAway(pBody->Id);
            cUnseen(mover.Key);
            m_shadows.erase(known);
            continue;
        }
        if (!pBody)
        {
            m_war.HoldShadow(mover.Id, mover.IsThief, true); // on the map he waits for his body
            if (m_players.empty())
                continue; // the last one left: nobody to bring him in (a server crash on 1/1)
            if (Now() - shadow.Asked < kShadowComes)
                continue;
            if (++shadow.Tries > 2) // no game could: the numbers go on without
            {
                cUnseen(mover.Key);
                shadow.IsGivenUp = true;
                continue;
            }
            if (m_players.empty()) // the last player left while he waits
                continue;
            const auto pHost = std::min_element(m_players.begin(), m_players.end(), [&](const Watcher& acA, const Watcher& acB) {
                return (acA.World == cTamriel ? Flat(acA.At, mover.At) : 1e9f) < (acB.World == cTamriel ? Flat(acB.At, mover.At) : 1e9f);
            });
            shadow.Asked = Now();
            BringIn(pHost->Id, mover.At, cTamriel, GameId(NotifySpawnEnemies::kThiefTag, mover.Key), {{0x2C80u + mover.Side, false}});
            spdlog::info("Shadow: {} {} of {} comes at {:.0f} {:.0f}, {:.0f} from {}", mover.IsThief ? "thief" : "spy", mover.Id, BattleSide::All()[mover.Side].cpName, mover.At.X, mover.At.Y, mover.Away, pHost->Name);
            continue;
        }
        if (!mover.IsWatching && !mover.IsHiding)
            m_war.FollowShadow(mover.Id, mover.IsThief, pBody->At.X, pBody->At.Y);
        // Only one who is behind is waited for, not one who runs ahead
        m_war.HoldShadow(mover.Id, mover.IsThief, Flat(pBody->At, mover.At) > kFallsBack && Flat(pBody->At, mover.Runs) > Flat(mover.At, mover.Runs));
        (mover.IsThief ? thieves : spies).push_back({&mover, pBody, &shadow});
    }
    // Whoever is gone from the war: home, or called back
    std::erase_if(m_shadows, [&](const auto& acOne) {
        if (std::any_of(movers.begin(), movers.end(), [&](const Mover& acMover) { return acMover.Key == acOne.first; }))
            return false;
        if (const Someone* pBody = cBodyOf(acOne.first); pBody && !pBody->IsDead)
            TakeAway(pBody->Id);
        cUnseen(acOne.first);
        return true;
    });

    // ---- Couriers with a body: nobody but a thief does them any harm
    struct Rider
    {
        const Someone* pBody;
        uint8_t Side;
    };
    std::vector<Rider> riders;
    for (const Someone& one : m_everybody)
    {
        const Patrols::Patrol* pPatrol = !thieves.empty() || m_runningRiders.count(one.Id) ? (one.IsSoldier && IsPatrol(one.Tag) ? m_patrols.Find(ArmyIdOf(one.Tag)) : nullptr) : nullptr;
        if (!pPatrol || !Patrols::IsCourier(*pPatrol) || pPatrol->Walk.GetAlive() > 1)
            continue;
        const auto running = m_runningRiders.find(one.Id);
        if (one.IsDead)
        {
            if (running != m_runningRiders.end())
            {
                spdlog::info("Shadow: a courier of {} is dead, by a thief of {}", BattleSide::All()[pPatrol->Side].cpName, BattleSide::All()[running->second.first].cpName);
                m_war.CourierFell(pPatrol->Side, running->second.first);
                m_runningRiders.erase(running);
            }
            continue;
        }
        riders.push_back({&one, pPatrol->Side});
    }

    // ---- Thieves: whom they're after, and whom they get out of the way of
    std::map<uint32_t, std::pair<const Seen*, float>> after; // by the body of whoever they're after
    for (Seen& thief : thieves)
    {
        uint32_t many = 0;
        const Someone* pGuard = nullptr; // who has noticed him
        for (const Someone& other : m_everybody)
        {
            if (!other.IsSoldier || other.IsDead || other.IsLed || other.Side >= BattleSide::All().size() || cIsFriend(other.Side, thief.pIs->Side) || !cTogether(other, *thief.pBody) || IsAsleep(other.Id))
                continue;
            const float cAway = Flat(other.At, thief.pBody->At);
            const auto* pPatrol = IsPatrol(other.Tag) ? m_patrols.Find(ArmyIdOf(other.Tag)) : nullptr;
            if (pPatrol && Patrols::IsCourier(*pPatrol))
                continue;
            many += cAway < kManySoldiers;
            if (cAway < kSeesThrough && Luck() < kEnemyLooks && !pGuard)
                pGuard = &other;
        }
        if (many >= kTooManyMen && !thief.pIs->IsHiding)
        {
            m_war.HideHunter(thief.pIs->Id);
            spdlog::info("Shadow: thief {} gets out of the way of {} soldiers", thief.pIs->Id, many);
        }
        if (pGuard && !thief.pShadow->By)
        {
            thief.pShadow->By = pGuard->Id, thief.pShadow->BySide = pGuard->Side, thief.pShadow->Chased = Now();
            spdlog::info("Shadow: thief {} is seen by a soldier of {}", thief.pIs->Id, BattleSide::All()[pGuard->Side].cpName);
        }
        if (thief.pIs->IsHiding || thief.pShadow->By)
            continue;
        const Someone* pPrey = nullptr;
        float nearest = kThiefSees;
        const auto cLook = [&](const Someone* apBody, uint8_t aSide) {
            const float cAway = Flat(apBody->At, thief.pBody->At);
            if (cAway < nearest && !cIsFriend(aSide, thief.pIs->Side) && cTogether(*apBody, *thief.pBody) && !after.count(apBody->Id))
                nearest = cAway, pPrey = apBody;
        };
        for (const Seen& spy : spies)
            cLook(spy.pBody, spy.pIs->Side);
        for (const Rider& rider : riders)
            cLook(rider.pBody, rider.Side);
        if (pPrey)
            after[pPrey->Id] = {&thief, nearest};
        if (thief.pShadow->Prey != (pPrey ? pPrey->Id : 0) && pPrey)
            spdlog::info("Shadow: thief {} of {} is after {:X}, {:.0f} away", thief.pIs->Id, BattleSide::All()[thief.pIs->Side].cpName, pPrey->Id, nearest);
        thief.pShadow->Prey = pPrey ? pPrey->Id : 0;
    }

    // Everybody who goes for one of them. He runs, or turns round when they have him
    const auto cHunt = [&](Seen& aOne) {
        Shadow& shadow = *aOne.pShadow;
        std::vector<std::pair<float, const Someone*>> men;
        for (const Someone& other : m_everybody)
        {
            if (other.IsSoldier && !other.IsDead && !other.IsLed && !other.IsOfPlatoon && other.Side == shadow.BySide && cTogether(other, *aOne.pBody) && Flat(other.At, aOne.pBody->At) < kAfterHim && !IsAsleep(other.Id))
                men.emplace_back(Flat(other.At, aOne.pBody->At), &other);
        }
        std::sort(men.begin(), men.end(), [](const auto& acA, const auto& acB) { return acA.first < acB.first; });
        men.resize(std::min<size_t>(men.size(), kAfterOne));
        for (const auto& [_, pMan] : men)
            cTell(pMan->Id, One::kFights, aOne.pBody->Id, nullptr);
        if (!men.empty())
            shadow.Chased = Now();
        const bool cHaveHim = !men.empty() && men.front().first < kAtHisHeels;
        if (cHaveHim)
            cTell(aOne.pBody->Id, One::kFights, men.front().second->Id, nullptr);
        else
            cTell(aOne.pBody->Id, One::kRuns, 0, &aOne.pIs->Goes);
        if (Now() - shadow.Chased > kChased) // they've lost him
        {
            spdlog::info("Shadow: {} {} got away", aOne.pIs->IsThief ? "thief" : "spy", aOne.pIs->Id);
            shadow.By = 0, shadow.BySide = 0xFF;
        }
    };
    for (Seen& spy : spies)
    {
        Shadow& shadow = *spy.pShadow;
        // ---- Soldiers look at him
        for (const Someone& other : m_everybody)
        {
            if (shadow.By || !other.IsSoldier || other.IsDead || other.IsLed || other.IsOfPlatoon || other.Side >= BattleSide::All().size() || cIsFriend(other.Side, spy.pIs->Side) || Flat(other.At, spy.pBody->At) > kSeesThrough || !cTogether(other, *spy.pBody) || IsAsleep(other.Id))
                continue;
            if (const auto* pPatrol = IsPatrol(other.Tag) ? m_patrols.Find(ArmyIdOf(other.Tag)) : nullptr; pPatrol && Patrols::IsCourier(*pPatrol))
                continue;
            const bool cIsEnemy = m_war.GetRelation(other.Side, spy.pIs->Side) == War::Relation::kEnemy;
            if (Luck() >= (cIsEnemy ? kEnemyLooks : kNeutralLooks))
                continue;
            shadow.By = other.Id, shadow.BySide = other.Side, shadow.Chased = Now();
            m_war.SpySeen(spy.pIs->Id, other.Side);
        }
        const auto hunter = after.find(spy.pBody->Id);
        const bool cIsClose = hunter != after.end() && hunter->second.second < kSeesThrough;
        if (hunter != after.end())
            shadow.ByThief = hunter->second.first->pIs->Id;
        else if (Now() - shadow.Fled > kChased)
            shadow.ByThief = 0;
        // He knows to run the moment he sees a thief go for him. Not everybody does
        if (cIsClose && !(shadow.Fled > 0.) && Luck() < 0.5)
        {
            shadow.Fled = Now();
            shadow.Stands = Luck() < kSpyStands;
            spdlog::info("Shadow: spy {} sees the thief and {}", spy.pIs->Id, shadow.Stands ? "turns on him" : "runs");
        }
        if (shadow.By)
            cHunt(spy);
        else if (shadow.Fled > 0. && hunter != after.end())
        {
            const bool cFights = shadow.Stands || hunter->second.second < kAtHisHeels;
            cTell(spy.pBody->Id, cFights ? One::kFights : One::kRuns, hunter->second.first->pBody->Id, cFights ? nullptr : &spy.pIs->Goes);
        }
        else
        {
            if (Now() - shadow.Fled > kChased)
                shadow.Fled = 0.;
            cTell(spy.pBody->Id, spy.pIs->IsWatching ? One::kHides : One::kWalks, 0, spy.pIs->IsWatching ? &spy.pIs->Goes : &spy.pIs->Runs, 1);
        }
    }
    for (const Rider& rider : riders)
    {
        const auto hunter = after.find(rider.pBody->Id);
        if (hunter == after.end())
            continue;
        const auto [it, isNew] = m_runningRiders.emplace(rider.pBody->Id, std::pair<uint8_t, double>{hunter->second.first->pIs->Side, 0.});
        it->second.first = hunter->second.first->pIs->Side;
        if (hunter->second.second < kSeesThrough && !(it->second.second > 0.) && Luck() < 0.5)
        {
            it->second.second = Now();
            spdlog::info("Shadow: the courier {:X} of {} sees the thief and runs", rider.pBody->Id, BattleSide::All()[rider.Side].cpName);
        }
        if (it->second.second > 0.)
            cTell(rider.pBody->Id, One::kRuns, hunter->second.first->pBody->Id, nullptr);
    }
    std::erase_if(m_runningRiders, [&](const auto& acOne) { return !cById(acOne.first); });
    for (Seen& thief : thieves)
    {
        if (thief.pShadow->By)
        {
            cHunt(thief);
            continue;
        }
        const Someone* pPrey = thief.pShadow->Prey ? cById(thief.pShadow->Prey) : nullptr;
        if (!pPrey)
        {
            cTell(thief.pBody->Id, thief.pIs->IsHiding ? One::kHides : One::kWalks, 0, thief.pIs->IsHiding ? &thief.pIs->Goes : &thief.pIs->Runs);
            continue;
        }
        const auto spy = std::find_if(spies.begin(), spies.end(), [&](const Seen& acOne) { return acOne.pBody == pPrey; });
        const auto rider = m_runningRiders.find(pPrey->Id);
        const bool cKnows = spy != spies.end() ? spy->pShadow->Fled > 0. : rider != m_runningRiders.end() && rider->second.second > 0.;
        cTell(thief.pBody->Id, cKnows ? One::kFights : One::kCreeps, pPrey->Id, &pPrey->At);
    }

    // ---- And the games around them hear of it
    for (const Watcher& player : m_players)
    {
        NotifyShadows notify{};
        for (const One& one : tells)
        {
            const Someone* pWho = cById(one.Who);
            if (pWho && player.World == pWho->World && player.World && Flat(player.At, pWho->At) < 12000.f && notify.All.size() < NotifyShadows::kMost)
                notify.All.push_back(one);
        }
        const bool cHadSome = m_shadowsTold.count(player.Id) != 0;
        if (notify.All.empty() && !cHadSome)
            continue;
        if (notify.All.empty())
            m_shadowsTold.erase(player.Id);
        else
            m_shadowsTold.insert(player.Id);
        if (player.pPlayer)
            player.pPlayer->Send(notify);
    }
}

void BattleService::LogGaits() noexcept
{
    if (Now() < m_nextGaits)
        return;
    m_nextGaits = Now() + 5.;
    std::map<uint32_t, std::pair<Battle::Spot, double>> seen;
    for (const Someone& one : m_everybody)
    {
        const char* cpWho = nullptr;
        if (one.IsDead)
            continue;
        if (one.Tag.ModId == NotifySpawnEnemies::kThiefTag)
        {
            const uint32_t cId = one.Tag.BaseId & ~(kSpyMark | kHunterMark);
            if (one.Tag.BaseId & kHunterMark)
            {
                for (const War::Thief& thief : m_war.GetThieves())
                    cpWho = thief.Id == cId && thief.Hides <= 0. ? "thief" : cpWho;
            }
            else if (one.Tag.BaseId & kSpyMark)
            {
                for (const War::Spy& spy : m_war.GetSpies())
                    cpWho = spy.Id == cId && spy.Is != War::Spy::State::kWatches ? "spy" : cpWho;
            }
        }
        else if (one.IsSoldier && IsPatrol(one.Tag))
        {
            const Patrols::Patrol* pPatrol = m_patrols.Find(ArmyIdOf(one.Tag));
            if (pPatrol && pPatrol->Walk.IsOn() && pPatrol->Waits <= 0.)
                cpWho = pPatrol->IsScout ? "scout" : pPatrol->Brings || Patrols::IsCourier(*pPatrol) ? "courier" : nullptr;
        }
        if (!cpWho)
            continue;
        if (const auto it = m_gaits.find(one.Id); it != m_gaits.end() && Now() - it->second.second < 7.)
            spdlog::info("Gait: {} {:X} {:.0f} a second at {:.0f} {:.0f}", cpWho, one.Id, Flat(one.At, it->second.first) / (Now() - it->second.second), one.At.X, one.At.Y);
        seen[one.Id] = {one.At, Now()};
    }
    m_gaits.swap(seen);
}
