// Included at the end of BattleService.cpp: the men the players lead (Squads.h) and what that does to the war's books.
// Whoever is asked into a player's platoon leaves the unit he was counted in without being a loss of it, and his old unit neither
// calls him back nor takes him away. Let go, he's in a barracks of his side again, and his body goes when nobody looks.

namespace
{
// SpawnTag.BaseId as the server sees it while a player leads him: of no army and no city. Where a battle is next to him it's that city's
constexpr uint32_t kPlatoonTag = 1u << 9;

// How far a man may fall behind before he counts as left behind (fast travel), how long he has to be away (seconds), how long
// after the player got somewhere his men come, how long their game has to bring them, and how near a spot somebody held is
constexpr float kLeftBehind = 11000.f, kBackNear = 8000.f;
// Whoever walks after a player is made this far from them, or at a door
constexpr float kAppears = 6500.f, kAtDoor = 300.f;
constexpr double kThroughDoor = 3.;
constexpr uint8_t kAwayFor = 4;
constexpr double kSettles = 3., kTrailComes = 20.;

// The place somebody is in: the land outdoors, the room indoors
GameId PlaceOf(const GameId& acWorld, const GameId& acCell) noexcept
{
    return acWorld ? acWorld : acCell;
}

// Sent to a spot from the war table: their step says so, and they walk there however far their player is
constexpr const char* kRallyName = "the marked spot";

bool IsRally(const std::optional<SquadStep>& acStep) noexcept
{
    return acStep && acStep->What == SquadStep::kTake && acStep->Place < 0 && acStep->Name == kRallyName;
}

// Which number of War::Kinds somebody with that BattleSide::Kind is, -1 for a commander or a lord
int MixKindOf(uint8_t aKind) noexcept
{
    if (aKind >= BattleSide::kHealer)
        return 6 + std::min<int>(aKind & 7, 2);
    if (BattleSide::IsCaptain(aKind) || aKind == BattleSide::kLord)
        return -1;
    return std::min<int>(aKind & 7, 5);
}

// Where somebody who walked here from there turns up: where the player walked, far enough back, or else as far towards him
Battle::Spot FarSpot(const Battle::Spot& acHere, float aHeading, const std::vector<Battle::Spot>& acCrumbs, const Battle::Spot& acFrom) noexcept
{
    float x = acFrom.X - acHere.X, y = acFrom.Y - acHere.Y;
    float length = std::sqrt(x * x + y * y);
    if (length < 1000.f)
        x = -std::sin(aHeading), y = -std::cos(aHeading), length = 1.f;
    for (const bool cIsAnySide : {false, true})
    {
        for (auto it = acCrumbs.rbegin(); it != acCrumbs.rend(); ++it)
        {
            const float cOff = Flat(*it, acHere);
            if (cOff >= kAppears - 500.f && cOff <= kAppears + 1500.f && (cIsAnySide || (it->X - acHere.X) * x + (it->Y - acHere.Y) * y > 0.f))
                return *it;
        }
    }
    return {acHere.X + x / length * kAppears, acHere.Y + y / length * kAppears, acHere.Z};
}
} // namespace

bool BattleService::MayJoin(const Player& acPlayer, uint32_t aMan, size_t* apLent) const noexcept
{
    const auto cEntity = static_cast<entt::entity>(aMan);
    if (!m_world.valid(cEntity) || !m_world.try_get<CharacterComponent>(cEntity))
        return false;
    const Someone cWho = See(cEntity);
    if (cWho.IsDead || cWho.IsPlayer || cWho.IsConjured)
        return false;
    if (!cWho.IsSoldier || cWho.IsOfPlatoon && !cWho.IsLetGo)
        return true; // Squads knows whose he is
    const auto cIs = BattleSide::WhoIs(cWho.Base);
    if (!cIs || cIs->Is >= BattleSide::kRuler || MixKindOf(cWho.Kind) < 0)
        return false; // commanders and leaders stay where they are
    bool isLent = false;
    for (const Watcher& watcher : m_players)
    {
        if (watcher.pPlayer != &acPlayer)
            continue;
        const int cMine = m_table.SideOf(watcher.Account);
        if (cMine < 0 || cWho.Side == static_cast<uint8_t>(cMine))
            continue;
        if (cWho.Side >= BattleSide::All().size() || !Lends(watcher.Account, cWho.Side, static_cast<uint8_t>(cMine), apLent ? *apLent : 0))
            return false;
        isLent = true;
    }
    // Somebody who carries a message or a chest of gold goes on with it
    const Patrols::Patrol* pPatrol = IsPatrol(cWho.Tag) ? m_patrols.Find(ArmyIdOf(cWho.Tag)) : nullptr;
    const bool cMay = !pPatrol || !(pPatrol->Message || pPatrol->Gold > 0. || pPatrol->Order || pPatrol->Brings || pPatrol->IsForKey);
    if (cMay && isLent && apLent)
        ++*apLent;
    return cMay;
}

// acWho as he was before anybody led him
void BattleService::LeavesUnit(const Someone& acWho, uint8_t aKind) noexcept
{
    const uint32_t cGroup = GroupOf(acWho.Tag);
    if (IsPatrol(acWho.Tag))
    {
        if (Patrols::Patrol* pPatrol = m_patrols.Find(ArmyIdOf(acWho.Tag)))
            pPatrol->Walk.Leave(cGroup);
        return;
    }
    if (Musters::Crowd* pCrowd = IsWaiting(acWho.Tag) ? m_musters.Find(ArmyIdOf(acWho.Tag)) : nullptr)
    {
        pCrowd->Walk.Leave(cGroup);
        m_war.TakeOut(acWho.Side, BattleMuster::All()[pCrowd->Post].Hold, aKind);
        return;
    }
    War::Army* pArmy = IsMarcher(acWho.Tag) ? m_war.Find(ArmyIdOf(acWho.Tag)) : nullptr;
    if (pArmy && pArmy->Is == War::State::kMarch)
    {
        pArmy->Walk.Leave(cGroup);
        return;
    }
    const auto cCity = CityOf(acWho);
    const auto it = cCity ? m_clashes.find(*cCity) : m_clashes.end();
    if (it != m_clashes.end() && it->second.Fight.IsOn())
    {
        // To the battle he's gone like somebody who fell, it brings the next one
        if (!it->second.Before.count(acWho.Id))
            it->second.Fight.OnDeath(acWho.Id, IsDefender(acWho.Tag) ? Battle::Side::kDefender : Battle::Side::kAttacker);
        return;
    }
    if (pArmy && pArmy->Left)
        --*pArmy->Left;
    else if (cCity && IsDefender(acWho.Tag))
        m_war.TakeOut(acWho.Side, *cCity, aKind);
}

// A barracks of that side, the closest one
std::optional<size_t> BattleService::BarracksNear(uint8_t aSide, const Battle::Spot& acAt) const noexcept
{
    std::optional<size_t> found;
    float nearest = 0.f;
    for (const BattleMuster& post : BattleMuster::All())
    {
        const float cAway = Flat(acAt, {static_cast<float>(post.Middle.X), static_cast<float>(post.Middle.Y), 0.f});
        if (m_war.HolderOf(post.Hold) == aSide && (!found || cAway < nearest))
            found = post.Hold, nearest = cAway;
    }
    return found;
}

// Under the sky of Skyrim's own map: the land and the cities' lands on it. Solstheim, Blackreach and the like count from elsewhere
bool BattleService::IsOnMap(const GameId& acWorld) const noexcept
{
    const auto cGrounds = BattleGround::All();
    return acWorld && (acWorld == IdOf(kSkyrim, kTamriel) || std::any_of(cGrounds.begin(), cGrounds.end(), [&](const BattleGround& acGround) { return acWorld == IdOf(kSkyrim, acGround.WorldId); }));
}

// He can't walk to where his player went (a door, fast travel, caves, a new login): his body goes and he comes after, as
// somebody new with the same face. He stays on the war's books as out with a player. False when he isn't one of those
bool BattleService::Strand(uint32_t aMan) noexcept
{
    const auto it = m_platoon.find(aMan);
    if (it == m_platoon.end() || it->second.IsBack || it->second.Account.empty() || !it->second.Base)
        return false;
    const auto cEntity = static_cast<entt::entity>(aMan);
    const auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr;
    if (pCharacter && pCharacter->IsDead())
        return false;
    const PlatoonMan man = it->second;
    m_trailers.push_back({man.Account, man.Side, man.Kind, man.Base, man.Step, man.At, man.In, man.From, Now() + kThroughDoor});
    m_trailers.back().Outdoors = man.Outdoors;
    m_trailers.back().Out = man.Outdoors ? man.At : man.Out;
    m_platoon.erase(it);
    if (pCharacter)
        TakeAway(aMan);
    spdlog::info("Platoon: {:X} couldn't go along with {}, comes after", aMan, man.Account);
    return true;
}

void BattleService::FollowPlatoons() noexcept
{
    SquadService& squads = m_world.ctx().at<SquadService>();
    struct Led
    {
        uint32_t Leader{};
        std::optional<SquadStep> Step; // none: he follows
    };
    std::map<uint32_t, Led> led;
    for (const auto& [leader, squad] : squads.GetSquads().All())
    {
        for (const auto& man : squad.Men)
        {
            Led& one = led[man.Id];
            one.Leader = leader;
            for (const auto& group : squad.Groups)
            {
                if (man.Group && group.Id == man.Group && !group.Steps.empty())
                    one.Step = group.Steps.front();
            }
        }
    }
    // Whoever serves a side that is now at war with their player's doesn't stay with them: after an oath broken and another sworn, or a
    // war declared (1/1/2027, Imperial soldiers in a Stormcloak's list). He leaves the list and walks home
    for (const Watcher& watcher : m_players)
    {
        const int cMine = watcher.Account.empty() ? -1 : m_table.SideOf(watcher.Account);
        if (cMine < 0 || !watcher.pPlayer)
            continue;
        std::vector<uint32_t> gone;
        for (const auto& [cMan, one] : led)
        {
            const auto cEntity = static_cast<entt::entity>(cMan);
            if (one.Leader != watcher.Id || !m_world.valid(cEntity) || !m_world.try_get<CharacterComponent>(cEntity))
                continue;
            const Someone cWho = See(cEntity);
            if (cWho.IsSoldier && cWho.Side < BattleSide::All().size() && m_war.GetRelation(cWho.Side, static_cast<uint8_t>(cMine)) == War::Relation::kEnemy)
                gone.push_back(cMan);
        }
        for (const uint32_t cMan : gone)
        {
            squads.Strand(watcher.Id, cMan);
            led.erase(cMan);
        }
        if (!gone.empty())
        {
            spdlog::info("Platoon: {} men leave {}, their side is at war with {}", gone.size(), watcher.Account, BattleSide::All()[static_cast<size_t>(cMine)].cpName);
            TellPlatoonOwner(watcher, std::to_string(gone.size()) + (gone.size() == 1 ? " of your men leaves: he serves your enemy now." : " of your men leave: they serve your enemy now."));
        }
    }
    std::vector<std::pair<uint32_t, uint32_t>> behind; // man and leader
    for (const auto& [cMan, one] : led)
    {
        const auto cEntity = static_cast<entt::entity>(cMan);
        if (!m_world.valid(cEntity) || !m_world.try_get<CharacterComponent>(cEntity))
        {
            behind.emplace_back(cMan, one.Leader);
            continue;
        }
        const Someone cWho = See(cEntity);
        auto it = m_platoon.find(cMan);
        if (it == m_platoon.end())
        {
            const int cKind = cWho.IsSoldier ? MixKindOf(cWho.Kind) : -1;
            if (cWho.IsDead || cWho.IsConjured || cKind < 0 || cWho.Side >= BattleSide::All().size())
                continue;
            const Post cFrom = PostOf(cWho); // asked before he leaves it
            LeavesUnit(cWho, static_cast<uint8_t>(cKind));
            m_war.Lend(cWho.Side, static_cast<uint8_t>(cKind));
            it = m_platoon.emplace(cMan, PlatoonMan{cWho.Side, static_cast<uint8_t>(cKind), cWho.At, false}).first;
            it->second.From = cFrom;
            spdlog::info("Platoon: {:X} of {} left his unit for a player's platoon", cMan, BattleSide::All()[cWho.Side].cpMen);
            SaveIn(1.);
        }
        else if (std::exchange(it->second.IsBack, false)) // asked again after he had been let go
        {
            const auto cOn = std::find_if(m_leaving.begin(), m_leaving.end(), [&](const Leaving& acOne) { return acOne.Man == cMan; });
            if (cOn != m_leaving.end())
                m_leaving.erase(cOn); // still on his way, and still on the books as out
            else
            {
                const auto cPlace = static_cast<uint32_t>(BarracksNear(it->second.Side, cWho.At).value_or(BattleRoad::kPlaces));
                it->second.From = {Post::kPlace, cPlace};
                it->second.From.Full = StrengthOf(it->second.From, it->second.Side) - 1.; // he counts twice just now
                m_war.TakeOut(it->second.Side, cPlace, it->second.Kind);
                m_war.Lend(it->second.Side, it->second.Kind);
            }
        }
        PlatoonMan& man = it->second;
        if (cWho.IsDead)
            continue;
        man.Base = cWho.Base;
        man.In = PlaceOf(cWho.World, cWho.Cell);
        man.Outdoors = IsOnMap(cWho.World);
        if (man.Outdoors)
            man.Out = cWho.At;
        else if (cWho.World)
            man.Out = {}; // over the sea or under the ground: no spot of Skyrim to go back to
        // Called back is following: he comes wherever his player goes
        const bool cIsBack = one.Step && one.Step->What == SquadStep::kFallBack;
        man.Step = cIsBack ? std::nullopt : one.Step;
        const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.Id == one.Leader; });
        if (cWatcher == m_players.end() || cWatcher->Account.empty())
            continue;
        man.Account = cWatcher->Account;
        // Whoever was told to do something stays with that, the others are with their player or come after
        const bool cIsApart = (!man.Step || IsRally(man.Step)) && (man.In != PlaceOf(cWatcher->World, cWatcher->Cell) || (cWatcher->World && Flat(cWho.At, cWatcher->Here) > kLeftBehind));
        man.Apart = cIsApart ? static_cast<uint8_t>(man.Apart + 1) : uint8_t{0};
        if (man.Apart >= kAwayFor)
            behind.emplace_back(cMan, one.Leader);
    }
    for (const auto& [man, leader] : behind)
    {
        if (Strand(man))
            squads.Strand(leader, man);
    }
    for (auto it = m_platoon.begin(); it != m_platoon.end();)
    {
        const auto cEntity = static_cast<entt::entity>(it->first);
        PlatoonMan& man = it->second;
        const auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr;
        const bool cIsDead = pCharacter && pCharacter->IsDead();
        if (pCharacter && !cIsDead)
            man.At = See(cEntity).At;
        // Let go, or lost from sight: on his way to where he is wanted (SendHome). Fallen: no longer out with a player
        if (!man.IsBack && (cIsDead || !pCharacter || !led.count(it->first)))
        {
            man.IsBack = true;
            if (cIsDead)
            {
                m_war.Unlend(man.Side, man.Kind);
                spdlog::info("Platoon: {:X} fell", it->first);
            }
            else
                m_leaving.push_back({man.Side, man.Kind, it->first, man.From, {}, 0, man.At});
            SaveIn(1.);
        }
        it = pCharacter ? std::next(it) : m_platoon.erase(it);
    }
}

// ---- "New soldiers join me" (30/12): as many of each kind as the player asked for, out of a barracks of their side ------

namespace
{
constexpr double kAsksEvery = 20., kRuns = 350., kWaitsLeast = 30., kWaitsMost = 600., kComesWithin = 60.;

uint8_t KindOfMix(size_t aKind) noexcept
{
    constexpr uint8_t kKindsOf[] = {BattleSide::kShield, BattleSide::kSword, BattleSide::kGreatsword, BattleSide::kBow, BattleSide::kMage, BattleSide::kElite, BattleSide::kHealer, BattleSide::kSpecial, BattleSide::kOther};
    return kKindsOf[std::min<size_t>(aKind, std::size(kKindsOf) - 1)];
}

// SpawnTag.BaseId of the ones who come for a player: kPlatoonTag and the number of their group, 1 to 511
bool IsJoinTag(const GameId& acTag) noexcept
{
    return acTag.ModId == NotifySpawnEnemies::kBattleTag && acTag.BaseId > kPlatoonTag && acTag.BaseId < kPlatoonTag * 2;
}

uint32_t CountKinds(const War::Kinds& acMen) noexcept
{
    return std::accumulate(acMen.begin(), acMen.end(), 0u);
}
} // namespace

War::Kinds BattleService::PlatoonHaveOf(const std::string& acAccount) const noexcept
{
    War::Kinds have{};
    for (const Watcher& watcher : m_players)
    {
        if (watcher.Account != acAccount)
            continue;
        if (const NotifySquad* pSquad = m_world.ctx().at<SquadService>().GetSquads().Get(watcher.Id))
        {
            for (const auto& man : pSquad->Men)
            {
                const auto cEntity = static_cast<entt::entity>(man.Id);
                const Someone cWho = m_world.valid(cEntity) && m_world.try_get<CharacterComponent>(cEntity) ? See(cEntity) : Someone{};
                if (const int cKind = cWho.IsSoldier ? MixKindOf(cWho.Kind) : -1; cKind >= 0)
                    ++have[cKind];
            }
        }
    }
    return have;
}

War::Kinds BattleService::PlatoonComingOf(const std::string& acAccount) const noexcept
{
    War::Kinds coming{};
    for (const auto& [_, joiner] : m_joiners)
    {
        for (size_t i = 0; joiner.Account == acAccount && i < coming.size(); ++i)
            coming[i] = static_cast<uint16_t>(coming[i] + joiner.Men[i]);
    }
    const auto cCount = [&](const Trailer& acMan) {
        if (acMan.Account == acAccount && acMan.Kind < coming.size())
            ++coming[acMan.Kind];
    };
    for (const Trailer& man : m_trailers)
        cCount(man);
    for (const auto& [_, trail] : m_trails)
    {
        for (const Trailer& man : trail.Men)
            cCount(man);
    }
    return coming;
}

void BattleService::TellPlatoonOwner(const Watcher& acPlayer, const std::string& acText) const noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.PlayerName = "Orders";
    chat.ChatMessage = acText.c_str();
    acPlayer.pPlayer->Send(chat);
}

// Those of a group who never got there are in the barracks again
void BattleService::SendBack(const Joiners& acJoiners) noexcept
{
    for (size_t i = 0; i < acJoiners.Men.size(); ++i)
    {
        if (!acJoiners.Men[i])
            continue;
        for (uint32_t n = 0; n < acJoiners.Men[i]; ++n)
            m_war.Unlend(acJoiners.Side, static_cast<uint8_t>(i));
        BattleSide::Mix mix{};
        mix[i] = 100;
        m_war.TakeIn(acJoiners.Side, acJoiners.From, mix, acJoiners.Men[i]);
    }
    SaveIn(1.);
}

void BattleService::FillPlatoons() noexcept
{
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    SquadService& squads = m_world.ctx().at<SquadService>();

    // Men without a commander who walk over to a player (31/12): where each player is and how many more they can lead
    m_war.ForgetChiefs();
    for (const Watcher& watcher : m_players)
    {
        if (watcher.Account.empty() || watcher.World != cTamriel || m_table.SideOf(watcher.Account) < 0)
            continue;
        const NotifySquad* pSquad = squads.GetSquads().Get(watcher.Id);
        const uint32_t cWith = static_cast<uint32_t>(pSquad ? pSquad->Men.size() : 0) + CountKinds(PlatoonComingOf(watcher.Account));
        m_war.SetChief(watcher.Account, watcher.At.X, watcher.At.Y, static_cast<uint32_t>(NotifySquad::kMostMen) - std::min<uint32_t>(cWith, NotifySquad::kMostMen));
    }
    for (const War::Joined& joined : m_war.TakeJoined())
    {
        const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.Account == joined.Account; });
        while (!m_lastJoin || m_joiners.count(m_lastJoin) || m_trails.count(m_lastJoin))
            m_lastJoin = (m_lastJoin + 1) % kPlatoonTag;
        Joiners come{m_lastJoin, cWatcher != m_players.end() ? cWatcher->Id : 0u, joined.Account, joined.Side, joined.Men, joined.From, Now(), false};
        come.HasSpot = true, come.SpotX = joined.X, come.SpotY = joined.Y; // where the group walked up to
        m_joiners[m_lastJoin] = come;
        m_lastJoin = (m_lastJoin + 1) % kPlatoonTag;
        for (size_t i = 0; i < joined.Men.size(); ++i)
        {
            for (uint32_t n = 0; n < joined.Men[i]; ++n)
                m_war.Lend(joined.Side, static_cast<uint8_t>(i));
        }
        SaveIn(1.);
    }

    // Whoever has come is theirs
    std::map<uint32_t, std::vector<uint32_t>> arrived; // by player
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || someone.IsDead || someone.IsOfPlatoon || !IsJoinTag(someone.Tag))
            continue;
        if (const auto cTrail = m_trails.find(someone.Tag.BaseId - kPlatoonTag); cTrail != m_trails.end())
        {
            Trail& trail = cTrail->second;
            const auto cMan = std::find_if(trail.Men.begin(), trail.Men.end(), [&](const Trailer& acOne) { return acOne.Base == someone.Base; });
            if (cMan == trail.Men.end())
                continue;
            m_platoon[someone.Id] = {cMan->Side, cMan->Kind, someone.At, false, cMan->Base, PlaceOf(someone.World, someone.Cell), cMan->Account, cMan->Step, 0, cMan->From, IsOnMap(someone.World), cMan->Out};
            for (const Watcher& watcher : m_players)
            {
                if (watcher.Id == trail.PlayerId)
                    squads.Rejoin(*watcher.pPlayer, someone.Id, cMan->Step);
            }
            trail.Men.erase(cMan);
            ++trail.Came;
            continue;
        }
        const auto it = m_joiners.find(someone.Tag.BaseId - kPlatoonTag);
        const int cKind = MixKindOf(someone.Kind);
        if (it == m_joiners.end() || cKind < 0 || !it->second.Men[cKind])
            continue;
        --it->second.Men[cKind];
        m_platoon[someone.Id] = {it->second.Side, static_cast<uint8_t>(cKind), someone.At, false};
        PlatoonMan& come = m_platoon[someone.Id];
        come.From = {Post::kPlace, static_cast<uint32_t>(it->second.From)};
        come.From.Full = StrengthOf(come.From, come.Side);
        arrived[it->second.PlayerId].push_back(someone.Id);
    }
    for (const auto& [player, men] : arrived)
    {
        for (const Watcher& watcher : m_players)
        {
            if (watcher.Id == player)
                squads.Take(*watcher.pPlayer, men);
        }
    }

    // Those on their way
    for (auto it = m_joiners.begin(); it != m_joiners.end();)
    {
        Joiners& joiners = it->second;
        const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.Id == joiners.PlayerId && acOne.Account == joiners.Account; });
        const bool cIsOver = !CountKinds(joiners.Men);
        const bool cIsGone = cWatcher == m_players.end() || (joiners.IsSent && Now() - joiners.At > kComesWithin);
        if (cIsOver || cIsGone)
        {
            SendBack(joiners);
            it = m_joiners.erase(it);
            continue;
        }
        ++it;
        // They're brought in behind the player, under the open sky and out of the way of a fight
        if (joiners.IsSent || Now() < joiners.At || cWatcher->World != cTamriel)
            continue;
        std::vector<std::pair<uint32_t, bool>> soldiers;
        for (size_t i = 0; i < joiners.Men.size(); ++i)
        {
            for (uint32_t n = 0; n < joiners.Men[i]; ++n)
                soldiers.emplace_back(BattleSide::IdOf(joiners.Side, BattleSide::kHolder, KindOfMix(i), m_war.GearOf(joiners.Side)), i == WarMix::kHorse); // a horse archer comes on his horse
        }
        float heading = 0.f;
        if (const auto* pMovement = cWatcher->pPlayer->GetCharacter() ? m_world.try_get<MovementComponent>(*cWatcher->pPlayer->GetCharacter()) : nullptr)
            heading = pMovement->Rotation.z;
        const BattleMuster* pFrom = BattleMuster::At(joiners.From);
        Battle::Spot from = cWatcher->At;
        if (pFrom)
            from = {static_cast<float>(pFrom->Middle.X), static_cast<float>(pFrom->Middle.Y), static_cast<float>(pFrom->Middle.Z)};
        // Out of the barracks itself when it's near but not on top of them, else from its side, far off
        const float cOff = Flat(from, cWatcher->At);
        const Battle::Spot at = joiners.HasSpot ? Battle::Spot{joiners.SpotX, joiners.SpotY, cWatcher->At.Z}
                                : pFrom && cOff > 2500.f && cOff < kAppears + 1500.f ? from : FarSpot(cWatcher->At, heading, m_walked[joiners.Account].Crumbs, from);
        BringIn(joiners.PlayerId, at, cTamriel, GameId(NotifySpawnEnemies::kBattleTag, kPlatoonTag + joiners.Number), soldiers);
        joiners.IsSent = true;
        joiners.At = Now();
    }

    // Who has room and wants more
    if (Now() < m_nextJoin)
        return;
    m_nextJoin = Now() + kAsksEvery;
    for (const Watcher& watcher : m_players)
    {
        const int cSide = watcher.Account.empty() ? -1 : m_table.SideOf(watcher.Account);
        if (cSide < 0 || watcher.World != cTamriel)
            continue;
        const War::JoinRule cRule = m_war.RuleOf(watcher.Account);
        if (!cRule.Join)
            continue;
        const War::Kinds cHave = PlatoonHaveOf(watcher.Account), cComing = PlatoonComingOf(watcher.Account);
        const NotifySquad* pSquad = squads.GetSquads().Get(watcher.Id);
        const uint32_t cWith = static_cast<uint32_t>(pSquad ? pSquad->Men.size() : 0) + CountKinds(cComing);
        const uint32_t cMost = std::min<uint32_t>(cRule.Most, NotifySquad::kMostMen);
        if (cWith >= cMost)
            continue;
        const bool cIsAnyKind = !CountKinds(cRule.Want);
        War::Kinds wanted{};
        for (size_t i = 0; i < wanted.size(); ++i)
        {
            const uint32_t cThere = cHave[i] + cComing[i];
            if (cRule.Accepts & (1u << i))
                wanted[i] = static_cast<uint16_t>(cIsAnyKind ? cMost - cWith : cRule.Want[i] > cThere ? cRule.Want[i] - cThere : 0u);
        }
        if (!CountKinds(wanted))
            continue;
        const War::Allotted cGot = m_war.Allot(static_cast<uint8_t>(cSide), wanted, cMost - cWith, watcher.At.X, watcher.At.Y);
        if (!cGot.Count)
            continue;
        const BattleMuster* pPost = BattleMuster::At(cGot.From);
        const double cAway = pPost ? Flat(watcher.At, {static_cast<float>(pPost->Middle.X), static_cast<float>(pPost->Middle.Y), 0.f}) : 0.;
        const double cTakes = std::clamp(cAway / kRuns, kWaitsLeast, kWaitsMost);
        while (!m_lastJoin || m_joiners.count(m_lastJoin) || m_trails.count(m_lastJoin))
            m_lastJoin = (m_lastJoin + 1) % kPlatoonTag;
        m_joiners[m_lastJoin] = {m_lastJoin, watcher.Id, watcher.Account, static_cast<uint8_t>(cSide), cGot.Men, cGot.From, Now() + cTakes, false};
        m_lastJoin = (m_lastJoin + 1) % kPlatoonTag;
        for (size_t i = 0; i < cGot.Men.size(); ++i)
        {
            for (uint32_t n = 0; n < cGot.Men[i]; ++n)
                m_war.Lend(static_cast<uint8_t>(cSide), static_cast<uint8_t>(i));
        }
        TellPlatoonOwner(watcher, fmt::format("{} {} set out from {} to join you, about {:.0f} {} away.", cGot.Count, cGot.Count == 1 ? "soldier" : "soldiers", War::NameOf(cGot.From), std::max(1., std::round(cTakes / 60.)),
                                              cTakes < 90. ? "minute" : "minutes"));
        spdlog::info("Platoon: {} soldiers set out from {} for {}, {:.0f} s", cGot.Count, War::NameOf(cGot.From), watcher.Account, cTakes);
        SaveIn(1.);
    }
}

// ---- They come after (31/12: "When I enter a house, I lose them all") ---------------------------------------------------

void BattleService::BringTrailers() noexcept
{
    SendHome();
    const auto cFind = [&](uint32_t aPlayer, const std::string& acAccount) {
        return std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.Id == aPlayer && acOne.Account == acAccount; });
    };
    // Those a game was asked for
    for (auto it = m_trails.begin(); it != m_trails.end();)
    {
        Trail& trail = it->second;
        const auto cWatcher = cFind(trail.PlayerId, trail.Account);
        const bool cIsThere = cWatcher != m_players.end() && PlaceOf(cWatcher->World, cWatcher->Cell) == trail.In;
        if (!trail.Men.empty() && cIsThere && Now() - trail.At <= kTrailComes)
        {
            ++it;
            continue;
        }
        // Some came and some didn't: the room is full, they wait until their player is somewhere else
        if (!trail.Men.empty() && cIsThere && (trail.Came || !cWatcher->World))
        {
            m_fullIn[trail.Account] = trail.In;
            const auto cWaits = std::count_if(m_trailers.begin(), m_trailers.end(), [&](const Trailer& acOne) { return acOne.Account == trail.Account && !acOne.Step; });
            TellPlatoonOwner(*cWatcher, fmt::format("{} of your men wait at the door.", trail.Men.size() + cWaits));
        }
        m_trailers.insert(m_trailers.end(), trail.Men.begin(), trail.Men.end());
        it = m_trails.erase(it);
    }

    // They walk after their player (31/12: "They actually have to travel")
    for (const Watcher& watcher : m_players)
    {
        if (watcher.Account.empty())
            continue;
        const GameId cIn = PlaceOf(watcher.World, watcher.Cell);
        const bool cOnMap = IsOnMap(watcher.World);
        float heading = 0.f;
        if (const auto* pMovement = watcher.pPlayer->GetCharacter() ? m_world.try_get<MovementComponent>(*watcher.pPlayer->GetCharacter()) : nullptr)
            heading = pMovement->Rotation.z;
        Walked& way = m_walked[watcher.Account];
        const float cRan = way.At > 0. ? static_cast<float>(std::min(Now() - way.At, 5.) * kRuns) : 0.f;
        way.At = Now();
        if (way.In != cIn)
        {
            if (way.In)
            {
                way.Hops.push_back({way.In, cIn, way.Last, watcher.Here, way.IsOutdoors, cOnMap, Now()});
                if (way.Hops.size() > 32)
                    way.Hops.erase(way.Hops.begin());
            }
            way.IsOutdoors = cOnMap;
            way.Was = way.In;
            way.Exit = way.Last;
            way.In = cIn;
            way.Door = watcher.Here;
            way.Crumbs.clear();
            way.IsTold = false;
        }
        else if (watcher.World && Flat(way.Last, watcher.Here) > 3000.f)
        {
            // Out of a door the place comes after the name of the land: that's where they came out
            if (!way.Hops.empty() && way.Hops.back().To == cIn && !way.Hops.back().FromOutdoors && Now() - way.Hops.back().Since < 5.)
                way.Hops.back().Entry = watcher.Here;
            way.Crumbs.clear();
            way.IsTold = false;
        }
        // A game names its new cell before its place in it: the door is taken again once that place comes
        if (!watcher.World && Flat(way.Door, watcher.Here) > 20000.f)
        {
            way.Door = watcher.Here;
            if (!way.Hops.empty() && way.Hops.back().To == cIn)
                way.Hops.back().Entry = watcher.Here;
        }
        way.Last = watcher.Here;
        if (watcher.World && (way.Crumbs.empty() || Flat(way.Crumbs.back(), watcher.Here) > 200.f))
        {
            way.Crumbs.push_back(watcher.Here);
            if (way.Crumbs.size() > 100)
                way.Crumbs.erase(way.Crumbs.begin());
        }

        // Each walks on: under the sky to near the player, to the door they took, and through it
        size_t walking = 0;
        float furthest = 0.f;
        for (Trailer& man : m_trailers)
        {
            if (man.Account != watcher.Account)
                continue;
            if (man.Step)
            {
                // Sent to a spot from the war table: they walk there, wherever their player is (31/12: "They actually have to travel")
                if (IsRally(man.Step))
                {
                    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
                    if (man.StoodIn != cTamriel) // out of a house first, by the door they went in at
                    {
                        if (!man.Outdoors)
                            man.Stood = man.Out.X != 0.f || man.Out.Y != 0.f ? man.Out : watcher.At;
                        man.StoodIn = cTamriel;
                        man.Outdoors = true;
                    }
                    const Battle::Spot cSpot{static_cast<float>(man.Step->X), static_cast<float>(man.Step->Y), man.Stood.Z};
                    const float cFar = Flat(man.Stood, cSpot);
                    if (cFar > 50.f)
                    {
                        const float cGoes = std::min(cRan, cFar);
                        man.Stood.X += (cSpot.X - man.Stood.X) / cFar * cGoes;
                        man.Stood.Y += (cSpot.Y - man.Stood.Y) / cFar * cGoes;
                    }
                    if (watcher.World == cTamriel && Flat(man.Stood, watcher.Here) < kBackNear + 1000.f)
                        man.Stood.Z = watcher.Here.Z; // the ground is about as high as where their player is
                    man.Out = man.Stood;
                }
                continue;
            }
            if (!man.StoodIn) // after a new start of the server nobody knows where he was
            {
                man.StoodIn = cIn;
                man.Outdoors = cOnMap;
                man.Stood = watcher.World ? FarSpot(watcher.Here, heading, way.Crumbs, watcher.Here) : way.Door;
                man.ByDoor = !watcher.World;
                man.Ready = Now() + 10.;
            }
            if (!watcher.World && man.StoodIn == cIn && Flat(man.Stood, way.Door) > 20000.f) // put at the outdoor door
                man.Stood = way.Door, man.ByDoor = true;
            const bool cIsHere = man.StoodIn == cIn;
            // The door their player last left this man's place by: that's the way he takes. He never turns up at a door he didn't walk to
            // (1/1/2027: "if they're in another city they should never be away from their commander")
            const Hop* pHop = nullptr;
            for (auto it = way.Hops.rbegin(); !cIsHere && !pHop && it != way.Hops.rend(); ++it)
            {
                if (it->From == man.StoodIn)
                    pHop = &*it;
            }
            // From land to land (a city has a land of its own, on the same map) he walks to where their player came in, into a room or out
            // of one to the door. Without a door to go by, both under the sky, he walks straight to their player
            const bool cIsAcross = !cIsHere && !pHop && man.Outdoors && cOnMap;
            const Battle::Spot cTo = cIsHere ? (watcher.World ? watcher.Here : way.Door) : pHop ? (pHop->FromOutdoors && pHop->ToOutdoors ? pHop->Entry : pHop->Exit) : cIsAcross ? watcher.Here : man.Stood;
            const float cFar = Flat(man.Stood, cTo), cStops = (cIsHere && watcher.World) || cIsAcross ? kAppears : kAtDoor;
            if (cFar > cStops)
            {
                const float cGoes = std::min(cRan, cFar - cStops + 1.f);
                man.Stood.X += (cTo.X - man.Stood.X) / cFar * cGoes;
                man.Stood.Y += (cTo.Y - man.Stood.Y) / cFar * cGoes;
                man.ByDoor = false;
                ++walking;
                furthest = std::max(furthest, cFar - cStops);
            }
            else if (pHop)
            {
                // Not before it's known where their player came out
                if (Now() - pHop->Since > 2.)
                {
                    man.StoodIn = pHop->To;
                    man.Stood = pHop->Entry;
                    man.Outdoors = pHop->ToOutdoors;
                    man.ByDoor = true;
                    man.Ready = Now() + kThroughDoor;
                }
            }
            else if (cIsAcross)
            {
                man.StoodIn = cIn;
                man.ByDoor = false;
            }
            else if (!cIsHere && !man.Outdoors && (man.Out.X != 0.f || man.Out.Y != 0.f)) // a room their player never left: out by his own door
            {
                man.StoodIn = IdOf(kSkyrim, kTamriel);
                man.Stood = man.Out;
                man.Outdoors = true;
                man.ByDoor = false;
            }
            else if (cIsHere && !watcher.World && !man.ByDoor)
            {
                man.Stood = way.Door;
                man.ByDoor = true;
                man.Ready = Now() + kThroughDoor;
            }
            if (man.Outdoors)
                man.Out = man.Stood;
        }
        if (!way.IsTold && walking && furthest / kRuns > 30.f)
        {
            way.IsTold = true;
            const double cTakes = furthest / kRuns;
            TellPlatoonOwner(watcher, fmt::format("{} of your men follow on foot, about {:.0f} {} behind.", walking, std::max(1., std::round(cTakes / 60.)), cTakes < 90. ? "minute" : "minutes"));
            spdlog::info("Platoon: {} men walk after {}, {:.0f} s", walking, watcher.Account, cTakes);
        }

        auto& there = m_wasIn[watcher.Account];
        if (there.first != cIn)
        {
            there = {cIn, Now()};
            m_fullIn.erase(watcher.Account);
            continue;
        }
        if (Now() - there.second < kSettles || Now() < way.Next || std::any_of(m_trails.begin(), m_trails.end(), [&](const auto& acOne) { return acOne.second.Account == watcher.Account; }))
            continue;
        const auto cArrived = [&](const Trailer& acMan) {
            return acMan.Account == watcher.Account && !acMan.Step && acMan.StoodIn == cIn && Now() >= acMan.Ready && (acMan.ByDoor || (watcher.World && Flat(acMan.Stood, watcher.Here) <= kAppears + 100.f));
        };
        const auto cFull = m_fullIn.find(watcher.Account);
        const bool cFollowers = (cFull == m_fullIn.end() || cFull->second != cIn) && std::any_of(m_trailers.begin(), m_trailers.end(), cArrived);
        // Those who follow, one or two at a time, or else those who held a spot the player is back at
        Trail trail{watcher.Id, watcher.Account, cIn};
        std::optional<Battle::Spot> spot, from;
        bool isByDoor = false;
        std::vector<Trailer> stay;
        for (Trailer& man : m_trailers)
        {
            bool isTaken = man.Account == watcher.Account && trail.Men.size() < NotifySquad::kMostMen;
            if (isTaken && cFollowers)
            {
                isTaken = trail.Men.size() < 2 && cArrived(man) && (!from || (man.ByDoor == isByDoor && Flat(man.Stood, *from) < 1000.f));
                if (isTaken && !from)
                    from = man.Stood, isByDoor = man.ByDoor;
            }
            else if (isTaken)
            {
                isTaken = man.Step && man.StoodIn == cIn && (!watcher.World || Flat(man.Stood, watcher.Here) < kBackNear) && (!spot || Flat(man.Stood, *spot) < 1000.f);
                if (isTaken && !spot)
                    spot = man.Stood;
            }
            (isTaken ? trail.Men : stay).push_back(std::move(man));
        }
        m_trailers = std::move(stay);
        if (trail.Men.empty())
            continue;
        const Battle::Spot at = spot ? *spot : isByDoor ? *from : FarSpot(watcher.Here, heading, way.Crumbs, from.value_or(watcher.Here));
        std::vector<std::pair<uint32_t, bool>> soldiers;
        for (const Trailer& man : trail.Men)
            soldiers.emplace_back(man.Base, man.Kind == WarMix::kHorse && watcher.World == IdOf(kSkyrim, kTamriel)); // no horses indoors
        while (!m_lastJoin || m_joiners.count(m_lastJoin) || m_trails.count(m_lastJoin))
            m_lastJoin = (m_lastJoin + 1) % kPlatoonTag;
        BringIn(watcher.Id, at, cIn, GameId(NotifySpawnEnemies::kBattleTag, kPlatoonTag + m_lastJoin), soldiers);
        spdlog::info("Platoon: {} of {}'s men come up {}, {:.0f} from them", trail.Men.size(), watcher.Account, spot ? "at their spot" : isByDoor ? "through the door" : "behind", Flat(at, watcher.Here));
        trail.At = Now();
        way.Next = Now() + 1.5;
        m_trails[m_lastJoin] = std::move(trail);
        m_lastJoin = (m_lastJoin + 1) % kPlatoonTag;
    }
}

// Who is out with which player, so that they are still theirs after the server was restarted
void BattleService::KeepPlatoons() noexcept
{
    if (!m_isLoaded)
        return;
    const auto cFile = m_world.GetWorldStoreService().WorldDir() / "platoons.txt";
    if (!std::exchange(m_hasReadPlatoons, true))
    {
        std::string saved;
        if (!WorldFiles::Read(cFile, saved))
            return;
        std::istringstream lines(saved);
        for (std::string line; std::getline(lines, line);)
        {
            std::istringstream fields(line);
            uint32_t side = 0, kind = 0, base = 0;
            std::string account;
            Post from;
            uint32_t is = 0;
            char colon = 0;
            const auto cReadPost = [&] {
                fields >> is >> colon >> from.Id >> colon >> from.Full >> std::ws;
                from.Is = static_cast<uint8_t>(is);
            };
            if (line.starts_with("gone ")) // was on his way
            {
                std::string word;
                Battle::Spot at{};
                fields >> word >> side >> kind;
                cReadPost();
                if (fields >> at.X >> at.Y && side < BattleSide::All().size())
                    m_leaving.push_back({static_cast<uint8_t>(side), static_cast<uint8_t>(kind), 0, from, {}, 0, at});
                continue;
            }
            fields >> side >> kind >> base >> std::ws;
            if (fields.peek() == '@')
                fields.get(), cReadPost();
            Battle::Spot out{};
            bool hasOut = false;
            if (fields && fields.peek() == '^') // "^x:y:z": where he was under the sky
            {
                char first = 0, second = 0, third = 0;
                fields >> first >> out.X >> second >> out.Y >> third >> out.Z >> std::ws;
                hasOut = static_cast<bool>(fields);
            }
            if (fields && std::getline(fields, account) && side < BattleSide::All().size() && base)
            {
                m_trailers.push_back({account, static_cast<uint8_t>(side), static_cast<uint8_t>(kind), base, {}, {}, {}, from});
                if (hasOut)
                {
                    Trailer& man = m_trailers.back();
                    man.Stood = man.Out = out;
                    man.StoodIn = IdOf(kSkyrim, kTamriel);
                    man.Outdoors = true;
                }
            }
        }
        m_platoonText = std::move(saved);
        spdlog::info("Platoon: {} men are still out with their players", m_trailers.size());
        return;
    }
    std::string text;
    const auto cAdd = [&](uint8_t aSide, uint8_t aKind, uint32_t aBase, const std::string& acAccount, const Post& acFrom, const Battle::Spot& acOut) {
        if (!aBase || acAccount.empty())
            return;
        text += fmt::format("{} {} {} @{}:{}:{:.0f} ", aSide, aKind, aBase, acFrom.Is, acFrom.Id, acFrom.Full);
        if (acOut.X != 0.f || acOut.Y != 0.f) // to the nearest 500, the file isn't written at every step
            text += fmt::format("^{:.0f}:{:.0f}:{:.0f} ", std::round(acOut.X / 500.f) * 500.f, std::round(acOut.Y / 500.f) * 500.f, std::round(acOut.Z / 100.f) * 100.f);
        text += acAccount + "\n";
    };
    for (const auto& [_, man] : m_platoon)
    {
        if (!man.IsBack)
            cAdd(man.Side, man.Kind, man.Base, man.Account, man.From, man.Outdoors ? man.At : man.Out);
    }
    for (const Trailer& man : m_trailers)
        cAdd(man.Side, man.Kind, man.Base, man.Account, man.From, man.Out);
    for (const auto& [_, trail] : m_trails)
    {
        for (const Trailer& man : trail.Men)
            cAdd(man.Side, man.Kind, man.Base, man.Account, man.From, man.Out);
    }
    for (const Leaving& man : m_leaving)
        text += fmt::format("gone {} {} {}:{}:{:.0f} {:.0f} {:.0f}\n", man.Side, man.Kind, man.From.Is, man.From.Id, man.From.Full, man.At.X, man.At.Y);
    if (text != m_platoonText && WorldFiles::Write(cFile, text))
        m_platoonText = std::move(text);
}

// ---- Where a man who is let go belongs (31/12 10:32 and 10:33) ----------------------------------------------------------

std::optional<double> BattleService::MenAt(const Post& acPost, uint8_t aSide) noexcept
{
    if (acPost.Is == Post::kPlace)
        return acPost.Id < BattleRoad::kPlaces && m_war.HolderOf(acPost.Id) == aSide ? std::optional<double>(m_war.ReadyAt(acPost.Id)) : std::nullopt;
    if (acPost.Is == Post::kPatrol)
    {
        const Patrols::Patrol* pPatrol = m_patrols.Find(acPost.Id);
        return pPatrol && pPatrol->Side == aSide && pPatrol->Walk.IsOn() ? std::optional<double>(pPatrol->Walk.GetAlive()) : std::nullopt;
    }
    if (acPost.Is == Post::kArmy)
    {
        const War::Army* pArmy = m_war.Find(acPost.Id);
        const bool cIsOut = pArmy && pArmy->Side == aSide && (pArmy->Is == War::State::kMarch || pArmy->Is == War::State::kSiege) && pArmy->Walk.IsOn();
        return cIsOut ? std::optional<double>(pArmy->Left.value_or(pArmy->Walk.GetAlive())) : std::nullopt;
    }
    return std::nullopt;
}

double BattleService::StrengthOf(const Post& acPost, uint8_t aSide) noexcept
{
    const auto cThere = MenAt(acPost, aSide);
    if (!cThere)
        return 0.;
    double strength = *cThere;
    const auto cCount = [&](const Post& acFrom) { strength += acFrom.Is == acPost.Is && acFrom.Id == acPost.Id ? 1. : 0.; };
    for (const auto& [_, man] : m_platoon)
    {
        if (!man.IsBack)
            cCount(man.From);
    }
    for (const Trailer& man : m_trailers)
        cCount(man.From);
    for (const auto& [_, trail] : m_trails)
    {
        for (const Trailer& man : trail.Men)
            cCount(man.From);
    }
    return strength;
}

BattleService::Post BattleService::PostOf(const Someone& acWho) noexcept
{
    Post post;
    if (IsPatrol(acWho.Tag))
        post = {Post::kPatrol, ArmyIdOf(acWho.Tag)};
    else if (const Musters::Crowd* pCrowd = IsWaiting(acWho.Tag) ? m_musters.Find(ArmyIdOf(acWho.Tag)) : nullptr)
        post = {Post::kPlace, static_cast<uint32_t>(BattleMuster::All()[pCrowd->Post].Hold)};
    else if (IsMarcher(acWho.Tag) && m_war.Find(ArmyIdOf(acWho.Tag)))
        post = {Post::kArmy, ArmyIdOf(acWho.Tag)};
    else if (const auto cCity = IsDefender(acWho.Tag) ? CityOf(acWho) : std::nullopt)
        post = {Post::kPlace, *cCity};
    post.Full = StrengthOf(post, acWho.Side);
    return post;
}

uint8_t BattleService::RankOf(const Leaving& acMan, const Post& acPost) noexcept
{
    const auto cThere = MenAt(acPost, acMan.Side);
    if (!cThere)
        return 0;
    // Two don't take the same place
    double men = *cThere;
    for (const Leaving& other : m_leaving)
        men += &other != &acMan && other.Rank > 1 && other.To.Is == acPost.Is && other.To.Id == acPost.Id ? 1. : 0.;
    if (acPost.Is == acMan.From.Is && acPost.Id == acMan.From.Id && men < std::max(acMan.From.Full, 1.))
        return 3;
    if (acPost.Is == Post::kPlace)
        return 1;
    if (acPost.Is == Post::kArmy)
        return men < m_war.Find(acPost.Id)->Sent ? 2 : 0;
    const Patrols::Patrol* pPatrol = m_patrols.Find(acPost.Id);
    return !pPatrol->IsBack && !pPatrol->IsOnErrand() && men < m_patrols.MenFor(m_war, acMan.Side) ? 2 : 0;
}

BattleService::Aim BattleService::AimFor(const Leaving& acMan) noexcept
{
    const auto cSpot = [&](const Post& acPost) -> Battle::Spot {
        if (acPost.Is == Post::kPatrol)
        {
            const auto cAt = m_patrols.Find(acPost.Id)->Walk.GetRoad().At(m_patrols.Find(acPost.Id)->Walk.GetWay());
            return {cAt.X, cAt.Y, cAt.Z};
        }
        if (acPost.Is == Post::kArmy)
        {
            const auto cAt = m_war.Find(acPost.Id)->Walk.GetRoad().At(m_war.Find(acPost.Id)->Walk.GetWay());
            return {cAt.X, cAt.Y, cAt.Z};
        }
        for (const BattleMuster& post : BattleMuster::All())
        {
            if (post.Hold == acPost.Id)
                return {static_cast<float>(post.Middle.X), static_cast<float>(post.Middle.Y), 0.f};
        }
        return acMan.At;
    };
    if (RankOf(acMan, acMan.From) == 3)
        return {acMan.From, 3, cSpot(acMan.From)};

    Aim aim;
    float nearest = 0.f;
    const auto cTry = [&](const Post& acPost, uint8_t aRank) {
        const Battle::Spot cAt = cSpot(acPost);
        const float cAway = Flat(acMan.At, cAt);
        if (!aim.Rank || cAway < nearest)
            aim = {acPost, aRank, cAt}, nearest = cAway;
    };
    // A patrol or a commander in the field who is short of men
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        const Post cPost{Post::kPatrol, patrol.Id};
        if (patrol.Side == acMan.Side && RankOf(acMan, cPost) == 2)
            cTry(cPost, 2);
    }
    for (const War::Army& army : m_war.GetArmies())
    {
        const Post cPost{Post::kArmy, army.Id};
        if (army.Side == acMan.Side && RankOf(acMan, cPost) == 2)
            cTry(cPost, 2);
    }
    // Nobody needs him: a barracks with room, first one where a commander already has men
    for (int pass = 0; !aim.Rank && pass < 2; ++pass)
    {
        for (const BattleMuster& post : BattleMuster::All())
        {
            const size_t cPlace = post.Hold;
            if (m_war.HolderOf(cPlace) != acMan.Side || (acMan.From.Is == Post::kPlace && cPlace == acMan.From.Id))
                continue;
            const double cReady = m_war.ReadyAt(cPlace);
            if ((pass || cReady >= 1.) && cReady + 1. <= m_war.MostMenAt(static_cast<uint8_t>(cPlace)))
                cTry({Post::kPlace, static_cast<uint32_t>(cPlace)}, 1);
        }
    }
    if (!aim.Rank) // full everywhere: the war moves him on by itself
    {
        if (const auto cPlace = BarracksNear(acMan.Side, acMan.At))
            cTry({Post::kPlace, static_cast<uint32_t>(*cPlace)}, 1);
    }
    return aim;
}

void BattleService::SendHome() noexcept
{
    const auto cName = [&](const Post& acPost) -> std::string {
        if (acPost.Is == Post::kPlace)
            return War::NameOf(acPost.Id);
        if (const Patrols::Patrol* pPatrol = acPost.Is == Post::kPatrol ? m_patrols.Find(acPost.Id) : nullptr)
            return std::string("the patrol from ") + War::NameOf(pPatrol->City) + " to " + War::NameOf(pPatrol->To);
        if (const War::Army* pArmy = acPost.Is == Post::kArmy ? m_war.Find(acPost.Id) : nullptr)
            return std::string("the army for ") + War::NameOf(pArmy->To);
        return "nowhere";
    };
    for (size_t i = 0; i < m_leaving.size();)
    {
        Leaving& man = m_leaving[i];
        // He looks again each second: something better may have come free, or what he was heading for may be gone
        const bool cIsLost = !man.Rank || RankOf(man, man.To) < man.Rank;
        const Aim cBest = AimFor(man);
        if (cIsLost || cBest.Rank > man.Rank)
        {
            man.To = cBest.To;
            man.Rank = cBest.Rank;
            man.Arrives = Now() + std::clamp(Flat(man.At, cBest.At) / kRuns, kWaitsLeast, kWaitsMost);
            if (man.Rank)
                spdlog::info("Platoon: {:X} heads {} {}", man.Man, man.Rank == 3 ? "back to" : man.Rank == 2 ? "to join" : "to the barracks of", cName(man.To));
            SaveIn(1.);
        }
        if (man.Rank && Now() < man.Arrives)
        {
            ++i;
            continue;
        }
        bool isThere = false;
        if (man.To.Is == Post::kPlace && man.Rank)
        {
            BattleSide::Mix mix{};
            mix[man.Kind] = 100;
            m_war.TakeIn(man.Side, man.To.Id, mix, 1.);
            isThere = true;
        }
        else if (man.To.Is == Post::kArmy && man.Rank)
            isThere = m_war.Rejoin(man.To.Id);
        else if (man.To.Is == Post::kPatrol && man.Rank)
        {
            Patrols::Patrol* pPatrol = m_patrols.Find(man.To.Id);
            isThere = pPatrol && pPatrol->Walk.Rejoin();
        }
        if (!isThere && man.Rank)
        {
            man.Rank = 0; // gone at the last moment, he picks again
            ++i;
            continue;
        }
        m_war.Unlend(man.Side, man.Kind);
        spdlog::info("Platoon: {:X} {} {}", man.Man, !man.Rank ? "has nowhere to go back to," : man.Rank == 3 ? "is back where he came from," : man.Rank == 2 ? "has joined" : "is in a barracks again,", cName(man.To));
        m_leaving.erase(m_leaving.begin() + static_cast<std::ptrdiff_t>(i));
        SaveIn(1.);
    }
}

// "Send them there" on the war table (31/12): a player's own platoon sets out from where each of them stands to one spot and
// waits there, still theirs. With a body they walk off, without one the server walks them on (FollowPlatoons)
void BattleService::CallPlatoon(const std::string& acAccount, double aX, double aY) noexcept
{
    if (acAccount.empty() || !std::isfinite(aX) || !std::isfinite(aY) || std::abs(aX) > 1e6 || std::abs(aY) > 1e6 || (aX == 0. && aY == 0.))
        return;
    SquadStep step{};
    step.What = SquadStep::kTake;
    step.X = static_cast<int32_t>(aX), step.Y = static_cast<int32_t>(aY);
    step.Name = kRallyName;
    // how high the ground is there, about: as at the closest barracks
    float nearest = -1.f;
    for (const BattleMuster& post : BattleMuster::All())
    {
        const float cAway = Flat({static_cast<float>(aX), static_cast<float>(aY), 0.f}, {static_cast<float>(post.Middle.X), static_cast<float>(post.Middle.Y), 0.f});
        if (nearest < 0.f || cAway < nearest)
            nearest = cAway, step.Z = static_cast<int32_t>(post.Middle.Z);
    }
    std::vector<uint32_t> bodies;
    for (auto& [id, man] : m_platoon)
    {
        if (!man.IsBack && man.Account == acAccount)
        {
            man.Step = step;
            bodies.push_back(id);
        }
    }
    size_t count = bodies.size();
    for (Trailer& man : m_trailers)
    {
        if (man.Account == acAccount)
            man.Step = step, ++count;
    }
    for (auto& [_, trail] : m_trails) // on their way into a game just now
    {
        for (Trailer& man : trail.Men)
        {
            if (man.Account == acAccount)
                man.Step = step, ++count;
        }
    }
    for (const Watcher& watcher : m_players)
    {
        if (watcher.Account == acAccount && !bodies.empty())
            m_world.ctx().at<SquadService>().Send(watcher.Id, bodies, step);
    }
    if (count)
        spdlog::info("Platoon: {} men of {} set out for {} {} from the war table", count, acAccount, step.X, step.Y);
}
