// Included at the end of BattleService.cpp: which soldiers a player finds on the world map (31/12/2026). Their own platoon always. Of
// everybody else those who are near to them, to another player of their side or a friend's, or to men of theirs who march or hold a place, and
// whoever is around a place that a spy of theirs watches. Only soldiers of this war, no villagers and no animals.

namespace
{
constexpr float kPlayerSees = 10000.f, kMenSee = 7000.f; // land sees nothing by itself, only who stands on it does, spies, and an outpost (31/12 16:31)
constexpr float kSpySees = 25000.f; // as on the War Table
constexpr float kOnTheWay = 12000.f; // of one who is still on the road, and of a thief
constexpr float kOneSpot = 200.f;   // those of a kind who stand that close together are one mark
constexpr double kSightEvery = 0.8;  // seconds

uint8_t WhatIs(const Patrols::Patrol& acPatrol) noexcept
{
    using Unit = NotifySight::Unit;
    return acPatrol.Gold > 0. || !acPatrol.Captives.empty() ? Unit::kWagon : acPatrol.Brings || acPatrol.Message || acPatrol.Army ? Unit::kCourier : Unit::kPatrol;
}
} // namespace

// The place whose land that is, kPlaces: nobody's
size_t BattleService::TerritoryAt(double aX, double aY) const noexcept
{
    size_t place = BattleRoad::kPlaces;
    double nearest = kSpySees;
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
    {
        const auto cMiddle = War::MiddleOf(i);
        if (const double cAway = cMiddle && m_war.HolderOf(i) ? std::hypot(cMiddle->X - aX, cMiddle->Y - aY) : 1e30; cAway < nearest)
            nearest = cAway, place = i;
    }
    return place;
}

// Once a second: who of every side looks where. What a player finds on the map and on the War Table comes from here, see Sight
void BattleService::LookOut() noexcept
{
    const auto cSides = static_cast<uint8_t>(BattleSide::All().size());
    m_seeing.Clear();
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const BattleMuster* const pPost = BattleMuster::At(place);
        const auto cHolder = pPost ? m_war.HolderOf(place) : std::nullopt;
        if (cHolder && m_war.MenAt(place))
            m_seeing.Look(*cHolder, pPost->Middle.X, pPost->Middle.Y, kMenSee); // those who guard it
    }
    struct Finder
    {
        uint8_t Side{};
        double X{}, Y{};
        size_t Place{};
        uint8_t Territory{LookoutPlace::kNobody};
    };
    std::vector<Finder> spies, visitors;
    std::array<size_t, BattleLeader::kCount> seats{}; // the province every leader is in
    for (size_t i = 0; i < m_leadersAt.size(); ++i)
        seats[i] = m_leadersAt[i].IsDead ? BattleRoad::kPlaces : TerritoryAt(m_leadersAt[i].X, m_leadersAt[i].Y);
    // A spy or a thief knows the whole province he is in, as long as he lives, and finds the leader who is anywhere in that territory
    const auto cSpies = [&](uint8_t aSide, double aX, double aY) {
        m_seeing.Look(aSide, aX, aY, kOnTheWay);
        const size_t cPlace = TerritoryAt(aX, aY);
        spies.push_back({aSide, aX, aY, cPlace, LookoutPlace::TerritoryAt(aX, aY)});
        if (const auto cMiddle = cPlace < BattleRoad::kPlaces ? War::MiddleOf(cPlace) : std::nullopt)
        {
            m_seeing.Look(aSide, cMiddle->X, cMiddle->Y, kSpySees);
            m_seeing.Spy(aSide, cPlace);
        }
    };
    for (uint8_t side = 0; side < cSides; ++side)
    {
        for (const War::Spy& spy : m_war.SpiesOf(side))
        {
            if (spy.Is != War::Spy::State::kWaits && spy.Is != War::Spy::State::kDead)
                cSpies(side, spy.X, spy.Y);
        }
        for (const War::Thief& thief : m_war.ThievesOf(side))
        {
            if (thief.Is != War::Thief::State::kWaits && thief.Is != War::Thief::State::kDead)
                cSpies(side, thief.X, thief.Y);
        }
    }
    const std::vector<Lookout> posts = LookoutsOf(m_war);
    for (const Lookout& post : posts)
        post.pPlace ? m_seeing.LookOver(post.Side, *post.pPlace) : m_seeing.Look(post.Side, post.X, post.Y, post.Far);
    for (const Watcher& player : m_players)
    {
        const int cSide = m_table.SideOf(player.Account);
        if (cSide < 0)
            continue;
        const auto cHis = static_cast<uint8_t>(cSide);
        m_seeing.Look(cHis, player.At.X, player.At.Y, kPlayerSees);
        // Whoever goes to the city or the hideout of a leader finds everybody who is there (31/12 11:57)
        const size_t cPlace = TerritoryAt(player.At.X, player.At.Y);
        visitors.push_back({cHis, player.At.X, player.At.Y, cPlace});
        if (const auto cMiddle = cPlace < BattleRoad::kPlaces && std::find(seats.begin(), seats.end(), cPlace) != seats.end() ? War::MiddleOf(cPlace) : std::nullopt)
            m_seeing.Look(cHis, cMiddle->X, cMiddle->Y, kSpySees);
    }
    std::unordered_set<GameId> lands{IdOf(kSkyrim, kTamriel)};
    for (const BattleGround& ground : BattleGround::All())
        lands.insert(IdOf(kSkyrim, ground.WorldId));
    for (const Someone& someone : m_everybody)
    {
        if (someone.IsSoldier && !someone.IsDead && !someone.IsConjured && someone.Side < cSides && lands.contains(someone.World))
            m_seeing.Look(someone.Side, someone.At.X, someone.At.Y, kMenSee);
    }
    const auto cGroups = [&](uint8_t aSide, const March& acWalk) {
        for (const March::Lead& lead : acWalk.IsOn() && !acWalk.AreHiding() ? acWalk.Unseen() : std::vector<March::Lead>{})
            m_seeing.Look(aSide, lead.At.X, lead.At.Y, kMenSee);
    };
    for (const War::Army& army : m_war.GetArmies())
    {
        if (army.Is <= War::State::kSiege && army.Waits <= 0.)
            cGroups(army.Side, army.Walk);
    }
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        if (patrol.Waits <= 0.)
            cGroups(patrol.Side, patrol.Walk);
    }
    m_seeing.Share(cSides, [&](uint8_t aOne, uint8_t aOther) { return IsFriendly(aOne, aOther); });

    // Where every leader has walked, and who sees him: in the same territory as a spy, a thief or a player of theirs, or close to one
    static std::set<std::pair<uint8_t, uint8_t>> s_open;
    for (uint8_t leader = 0; leader < m_leadersAt.size(); ++leader)
    {
        const LeaderAt& at = m_leadersAt[leader];
        auto& trail = m_leaderTrails[leader];
        if (at.IsDead)
        {
            trail.clear();
            continue;
        }
        const float cMoved = trail.empty() ? 1e9f : std::hypot(trail.back().first - at.X, trail.back().second - at.Y);
        if (cMoved > 20000.f) // that was no walk
            trail.clear();
        if (cMoved > 300.f)
            trail.emplace_back(at.X, at.Y);
        if (trail.size() > NotifySight::kMostPath)
            trail.erase(trail.begin());
        const War::Seat::State cSeat = m_war.LeaderAt(leader).Is;
        const uint8_t cTerritory = LookoutPlace::TerritoryAt(at.X, at.Y);
        // From an outpost they see him too, but not what he's up to
        const auto cIsSeen = [&](uint8_t aSide) {
            return std::any_of(posts.begin(), posts.end(), [&](const Lookout& acPost) { return acPost.pPlace && (acPost.Side == aSide || IsFriendly(aSide, acPost.Side)) && LookoutPlace::Covers(acPost.pPlace->Id, at.X, at.Y); });
        };
        for (uint8_t side = 0; side < cSides; ++side)
        {
            const auto cFinds = [&](const std::vector<Finder>& acWho) {
                return std::any_of(acWho.begin(), acWho.end(), [&](const Finder& acOne) { return (acOne.Side == side || IsFriendly(side, acOne.Side)) && ((acOne.Place < BattleRoad::kPlaces && acOne.Place == seats[leader]) || (acOne.Territory != LookoutPlace::kNobody && acOne.Territory == cTerritory) || std::hypot(acOne.X - at.X, acOne.Y - at.Y) < kOnTheWay); });
            };
            const bool cIsTheirs = side == leader || IsFriendly(side, leader), cHasSpy = !cIsTheirs && cFinds(spies);
            // One who sits in somebody's jail plans nothing
            const bool cIsOpen = cHasSpy && cSeat != War::Seat::State::kDead && cSeat != War::Seat::State::kHeld;
            if (cIsOpen)
                m_seeing.Open(side, leader);
            if (cIsOpen != s_open.contains({side, leader}))
            {
                spdlog::info("Sight: {} {} all men and plans of {}", BattleSide::All()[side].cpKey, cIsOpen ? "see" : "no longer see", BattleSide::All()[leader].cpKey);
                cIsOpen ? static_cast<void>(s_open.insert({side, leader})) : static_cast<void>(s_open.erase({side, leader}));
            }
            if (!cIsTheirs && (cHasSpy || cFinds(visitors) || cIsSeen(side)))
            {
                m_seeing.Find(side, leader);
                m_leaders.Seen(fmt::format("/{}", side), leader, at.X, at.Y, Now());
            }
        }
    }
}

// The same for the War Table, see WarTable::State
std::string BattleService::SightFor(const std::string& acAccount, size_t aRoom) const noexcept
{
    constexpr size_t kMostUnits = 400, kMostCircles = 500;
    const auto cWho = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer && acOne.Account == acAccount; });
    if (cWho == m_players.end())
        return "null";
    NotifySight all{};
    LookAround(*cWho, all);
    const auto cAt = [](int16_t aValue) { return static_cast<int>(aValue * NotifySight::kStep); };
    std::string units, posts, leaders, open, plans;
    // The screen is small: those of a kind who stand together are one there
    std::map<std::tuple<uint8_t, uint8_t, uint8_t, int, int>, std::array<int64_t, 3>> groups;
    for (const NotifySight::Unit& unit : all.Units)
    {
        auto& group = groups[{unit.Is, unit.Side, unit.What, unit.X / 94, unit.Y / 94}]; // 1500 of the world
        group[0] += int64_t{unit.X} * unit.Men, group[1] += int64_t{unit.Y} * unit.Men, group[2] += unit.Men;
    }
    for (const NotifySight::Post& post : all.Posts)
    {
        posts += fmt::format("{}[\"{}\",{},{},0,{},{}]", posts.empty() ? "" : ",", BattleSide::All()[post.Side].cpKey, cAt(post.X), cAt(post.Y), post.IsEmpty() ? 0 : 1, post.GetPlace());
    }
    for (const NotifySight::Leader& leader : all.Leaders)
    {
        const auto cPoints = [&](const auto& acPoints) {
            std::string text;
            for (const NotifySight::Point& point : acPoints)
                text += fmt::format("{}[{},{}]", text.empty() ? "" : ",", cAt(point.X), cAt(point.Y));
            return text;
        };
        leaders += fmt::format("{}{{\"side\":\"{}\",\"x\":{},\"y\":{},\"men\":{},\"path\":[{}],\"been\":[{}]}}", leaders.empty() ? "" : ",", BattleSide::All()[leader.Side].cpKey, cAt(leader.X), cAt(leader.Y), leader.Men, cPoints(leader.Path), cPoints(leader.Been));
    }
    for (size_t side = 0; side < BattleSide::All().size() && side < 64; ++side)
    {
        if (all.Open >> side & 1)
            open += fmt::format("{}\"{}\"", open.empty() ? "" : ",", BattleSide::All()[side].cpKey);
    }
    for (const NotifySight::Plan& plan : all.Plans)
        plans += fmt::format("{}{{\"side\":\"{}\",\"is\":\"{}\",\"from\":[{},{}],\"to\":[{},{}],\"goal\":\"{}\",\"men\":{},\"min\":{}}}", plans.empty() ? "" : ",", BattleSide::All()[plan.Side].cpKey, plan.Is == NotifySight::Plan::kHelp ? "help" : "attack", cAt(plan.From.X), cAt(plan.From.Y), cAt(plan.To.X), cAt(plan.To.Y), plan.Goal, plan.Men,
                             plan.Minutes == NotifySight::Plan::kUnknown ? -1 : static_cast<int>(plan.Minutes));
    // Where they see at all, for the dark on the rest of that map: circles of the world, the largest first. Those of outposts are known there
    std::string seen;
    size_t circles = 0;
    if (const int cMine = m_table.SideOf(acAccount), cGuest = GuestOf(acAccount); cMine >= 0 || cGuest >= 0)
    {
        std::vector<Sight::Eye> eyes = m_seeing.EyesOf(static_cast<uint8_t>(cMine >= 0 ? cMine : cGuest)), kept;
        if (cMine >= 0 && cGuest >= 0 && cGuest != cMine)
        {
            const std::vector<Sight::Eye>& cTheirs = m_seeing.EyesOf(static_cast<uint8_t>(cGuest));
            eyes.insert(eyes.end(), cTheirs.begin(), cTheirs.end());
        }
        for (const Watcher& other : m_players)
        {
            const auto& cParty = cWho->pPlayer->GetParty().JoinedPartyId;
            if (other.pPlayer && (other.Id == cWho->Id || (cParty && other.pPlayer->GetParty().JoinedPartyId == cParty)))
                Sight::Add(eyes, other.At.X, other.At.Y, kPlayerSees);
        }
        std::erase_if(eyes, [](const Sight::Eye& acEye) { return acEye.Far <= 0.f; });
        std::stable_sort(eyes.begin(), eyes.end(), [](const Sight::Eye& acOne, const Sight::Eye& acOther) { return acOne.Far > acOther.Far; });
        const size_t cTaken = posts.size() + leaders.size() + open.size() + plans.size() + 200, cRoom = aRoom > cTaken ? (aRoom - cTaken) / 2 : 0; // the rest is for the men
        for (const Sight::Eye& eye : eyes)
        {
            if (kept.size() >= kMostCircles || seen.size() + 32 > cRoom)
                break;
            // All but a little of it is in another one already
            if (std::any_of(kept.begin(), kept.end(), [&](const Sight::Eye& acOne) { return std::hypot(acOne.X - eye.X, acOne.Y - eye.Y) + eye.Far <= acOne.Far + 1000.f; }))
                continue;
            kept.push_back(eye);
            seen += fmt::format("{}[{:.0f},{:.0f},{:.0f}]", seen.empty() ? "" : ",", eye.X, eye.Y, eye.Far);
        }
        circles = kept.size();
    }
    // Their own men and the enemies first
    size_t count = 0;
    for (const uint8_t cBond : {NotifySight::Unit::kMine, NotifySight::Unit::kEnemy, NotifySight::Unit::kOwn, NotifySight::Unit::kAlly, NotifySight::Unit::kOther})
    {
        for (const auto& [key, group] : groups)
        {
            if (std::get<0>(key) % 5 != cBond || count >= kMostUnits || units.size() + seen.size() + posts.size() + leaders.size() + open.size() + plans.size() + 200 > aRoom)
                continue;
            ++count;
            units += fmt::format("{}[{},\"{}\",{},{},{},{}]", units.empty() ? "" : ",", std::get<0>(key), BattleSide::All()[std::get<1>(key)].cpKey, cAt(static_cast<int16_t>(group[0] / group[2])), cAt(static_cast<int16_t>(group[1] / group[2])), group[2], std::get<2>(key));
        }
    }
    static std::map<std::string, double> s_told;
    if (double& told = s_told[acAccount]; told <= 0. || Now() - told > 60.)
    {
        told = Now();
        spdlog::info("Sight: the War Table of {} shows {} circles of sight, {} of {} groups, {} lookouts and outposts, {} leaders, in {} of {} letters", acAccount, circles, count, groups.size(), all.Posts.size(), all.Leaders.size(), units.size() + posts.size() + leaders.size(), aRoom);
    }
    return fmt::format("{{\"units\":[{}],\"posts\":[{}],\"leaders\":[{}],\"open\":[{}],\"plans\":[{}],\"eyes\":[{}]}}", units, posts, leaders, open, plans, seen);
}

void BattleService::OnSight(const PacketEvent<RequestSight>& acMessage) noexcept
{
    const auto cWho = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == acMessage.pPlayer; });
    if (cWho == m_players.end() || !m_isLoaded)
        return;
    double& last = m_sightAt[cWho->Id];
    // Whoever clicks on a place gets its lines at once
    const bool cIsClick = acMessage.Packet.Place != 255 && m_sightPlace[cWho->Id] != acMessage.Packet.Place;
    if (last > 0. && Now() - last < (cIsClick ? 0.1 : kSightEvery))
        return;
    last = Now();
    m_sightPlace[cWho->Id] = acMessage.Packet.Place;
    NotifySight notify{};
    if (acMessage.Packet.Place != 255)
        TellIntel(*cWho, acMessage.Packet.Place, notify);
    LookAround(*cWho, notify);
    cWho->pPlayer->Send(notify);
    std::erase_if(m_sightAt, [&](const auto& acEntry) { return Now() - acEntry.second > 600.; });
    std::erase_if(m_sightPlace, [&](const auto& acEntry) { return !m_sightAt.contains(acEntry.first); });
}

void BattleService::LookAround(const Watcher& acPlayer, NotifySight& aTo) const noexcept
{
    using Unit = NotifySight::Unit;
    const int cMine = m_table.SideOf(acPlayer.Account);
    const int cGuest = GuestOf(acPlayer.Account); // for now, then they see what that side sees, too
    const int cView = cMine < 0 ? cGuest : cMine;
    const auto cBond = [&](uint8_t aSide) -> uint8_t {
        if (cView < 0)
            return Unit::kOther;
        if (aSide == cMine)
            return Unit::kOwn;
        if (aSide == cGuest)
            return Unit::kAlly;
        const War::Relation cIs = m_war.GetRelation(static_cast<uint8_t>(cView), aSide);
        return cIs == War::Relation::kAlly ? Unit::kAlly : cIs == War::Relation::kEnemy ? Unit::kEnemy : Unit::kOther;
    };
    const auto cIsOurs = [&](uint8_t aSide) { return aSide < BattleSide::All().size() && cBond(aSide) <= Unit::kAlly; };
    // A spy is with their leader: seen as an ally is
    const auto cIsOpen = [&](uint8_t aSide) { return cMine >= 0 && m_seeing.IsOpen(static_cast<uint8_t>(cMine), aSide); };
    aTo.Open = cMine >= 0 ? m_seeing.OpenTo(static_cast<uint8_t>(cMine)) : 0;

    std::unordered_set<GameId> lands{IdOf(kSkyrim, kTamriel)};
    for (const BattleGround& ground : BattleGround::All())
        lands.insert(IdOf(kSkyrim, ground.WorldId));

    // Who looks: everybody of their side and its friends, the player, and who is in one party with them
    std::vector<Sight::Eye> eyes = cMine < 0 ? std::vector<Sight::Eye>{} : m_seeing.EyesOf(static_cast<uint8_t>(cMine));
    if (cGuest >= 0 && cGuest != cMine)
    {
        const std::vector<Sight::Eye>& cTheirs = m_seeing.EyesOf(static_cast<uint8_t>(cGuest));
        eyes.insert(eyes.end(), cTheirs.begin(), cTheirs.end());
    }
    for (const Watcher& other : m_players)
    {
        const auto& cParty = acPlayer.pPlayer->GetParty().JoinedPartyId;
        if (other.Id == acPlayer.Id || (cParty && other.pPlayer->GetParty().JoinedPartyId == cParty))
            Sight::Add(eyes, other.At.X, other.At.Y, kPlayerSees);
    }
    for (const Watchtower& tower : cView >= 0 ? WatchtowersOf(m_war) : std::vector<Watchtower>{})
    {
        if ((cIsOurs(tower.Holder) || cIsOpen(tower.Holder) || Sight::Sees(eyes, tower.pPlace->X, tower.pPlace->Y)) && aTo.Posts.size() < NotifySight::kMostPosts)
            aTo.Posts.push_back({tower.Holder, static_cast<int16_t>(tower.pPlace->X / NotifySight::kStep), static_cast<int16_t>(tower.pPlace->Y / NotifySight::kStep), static_cast<uint8_t>(tower.pPlace->Id | (tower.IsManned ? 0 : NotifySight::Post::kEmpty))});
    }

    const auto cGroups = [&](const March& acWalk) { return acWalk.IsOn() && !acWalk.AreHiding() ? acWalk.Unseen() : std::vector<March::Lead>{}; };

    // Whom they see
    std::vector<Unit> all;
    std::map<std::tuple<uint8_t, uint8_t, uint8_t, int, int>, size_t> spots;
    const auto cAdd = [&](uint8_t aIs, uint8_t aSide, double aX, double aY, uint32_t aMen, uint8_t aWhat) {
        if (!aMen || std::abs(aX) > 500000. || std::abs(aY) > 500000.)
            return;
        if (aIs % 5 > Unit::kAlly && !cIsOpen(aSide) && !Sight::Sees(eyes, aX, aY)) // their own and their friends' they always know
            return;
        const auto [it, isNew] = spots.try_emplace({aIs, aSide, aWhat, static_cast<int>(std::floor(aX / kOneSpot)), static_cast<int>(std::floor(aY / kOneSpot))}, all.size());
        if (!isNew)
            all[it->second].Men = static_cast<uint16_t>(std::min<uint32_t>(all[it->second].Men + aMen, 60000));
        else
            all.push_back({aIs, aSide, static_cast<int16_t>(aX / NotifySight::kStep), static_cast<int16_t>(aY / NotifySight::kStep), static_cast<uint16_t>(std::min<uint32_t>(aMen, 60000)), aWhat});
    };
    // One who looks around for the enemy, or rides with a message, keeps off the roads: only a spy in that province finds him, or somebody up in an outpost
    const auto cIsSecret = [&](const Patrols::Patrol& acPatrol, double aX, double aY) { return (acPatrol.IsScout || acPatrol.Brings) && !cIsOurs(acPatrol.Side) && !cIsOpen(acPatrol.Side) && !(cMine >= 0 && m_seeing.IsSpied(static_cast<uint8_t>(cMine), TerritoryAt(aX, aY))) && !Sight::Overlooks(eyes, aX, aY); };
    std::map<uint32_t, uint32_t> bodies; // by army
    std::map<std::pair<uint8_t, size_t>, uint32_t> posted;
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || someone.IsDead || someone.IsConjured || someone.Side >= BattleSide::All().size())
            continue;
        const auto cMan = m_platoon.find(someone.Id);
        if (cMan != m_platoon.end() && !cMan->second.IsBack && cMan->second.Account == acPlayer.Account)
        {
            // In a house or a cave: at its door, where the player went in
            const bool cIsOutside = lands.contains(someone.World);
            cAdd(Unit::kMine, someone.Side, cIsOutside ? someone.At.X : acPlayer.At.X, cIsOutside ? someone.At.Y : acPlayer.At.Y, 1, Unit::kSoldiers);
            continue;
        }
        if (!lands.contains(someone.World))
            continue;
        const Patrols::Patrol* const pPatrol = IsMarcher(someone.Tag) ? m_patrols.Find(ArmyIdOf(someone.Tag)) : nullptr;
        if (!pPatrol || !cIsSecret(*pPatrol, someone.At.X, someone.At.Y))
            cAdd(cBond(someone.Side), someone.Side, someone.At.X, someone.At.Y, 1, pPatrol ? WhatIs(*pPatrol) : BattleSide::IsCaptain(someone.Kind) ? Unit::kCommander : Unit::kSoldiers);
        if (someone.IsOfPlatoon)
            continue;
        const Musters::Crowd* const pCrowd = IsWaiting(someone.Tag) ? m_musters.Find(ArmyIdOf(someone.Tag)) : nullptr;
        if (pCrowd && !pCrowd->Goal)
            ++posted[{someone.Side, BattleMuster::All()[pCrowd->Post].Hold}];
        else if (!pCrowd && IsMarcher(someone.Tag))
            ++bodies[ArmyIdOf(someone.Tag)];
        else if (const auto cPlace = pCrowd ? std::nullopt : CityOf(someone))
            ++posted[{someone.Side, *cPlace}];
    }
    for (const Trailer& trailer : m_trailers) // they wait where they couldn't come along
    {
        if (trailer.Account != acPlayer.Account)
            continue;
        const bool cIsOutside = lands.contains(trailer.StoodIn);
        cAdd(Unit::kMine, trailer.Side, cIsOutside ? trailer.Stood.X : acPlayer.At.X, cIsOutside ? trailer.Stood.Y : acPlayer.At.Y, 1, Unit::kSoldiers);
    }
    for (const War::Army& army : m_war.GetArmies())
    {
        if (army.Is > War::State::kSiege || army.Waits > 0.)
            continue;
        if (const auto cAt = army.Engines[0] + army.Engines[1] ? m_war.SpotOf(army) : std::nullopt)
        {
            cAdd(cBond(army.Side), army.Side, cAt->X, cAt->Y, army.Engines[0], Unit::kRam);
            cAdd(cBond(army.Side), army.Side, cAt->X, cAt->Y, army.Engines[1], Unit::kTrebuchet);
        }
        if (const Hideout* const pCave = m_war.HidesIn(army)) // only their own and their friends know of them
        {
            if (cBond(army.Side) % 5 <= Unit::kAlly)
                cAdd(cBond(army.Side), army.Side, pCave->X, pCave->Y, army.Walk.GetAlive(), Unit::kAmbush);
            continue;
        }
        // The icon of what they keep to, for their own side: on the way there it is empty, and they are still somewhere else
        if (const auto cStand = cBond(army.Side) % 5 <= Unit::kOwn ? m_war.StandOf(army) : std::nullopt)
        {
            constexpr uint8_t s_icons[] = {Unit::kCheckpoint, Unit::kGuard, Unit::kRounds, Unit::kAmbush};
            const uint8_t cIcon = s_icons[static_cast<size_t>(cStand->Is)];
            cAdd(cBond(army.Side), army.Side, cStand->X, cStand->Y, army.Walk.GetAlive(), cIcon);
            if (cStand->Is == War::Stand::Kind::kPatrol)
                cAdd(cBond(army.Side), army.Side, cStand->OtherX, cStand->OtherY, army.Walk.GetAlive(), cIcon);
        }
        if (army.Is == War::State::kMarch)
        {
            for (const March::Lead& lead : cGroups(army.Walk))
                cAdd(cBond(army.Side), army.Side, lead.At.X, lead.At.Y, lead.Men, Unit::kCommander);
            continue;
        }
        // In a fight that only counts them: all of them at once
        const uint32_t cLeft = army.Left.value_or(army.Walk.GetAlive()), cSeen = bodies.contains(army.Id) ? bodies.at(army.Id) : 0;
        if (const auto cWhere = cLeft > cSeen ? m_war.WhereIs(army.Id) : std::nullopt)
            cAdd(cBond(army.Side), army.Side, cWhere->X, cWhere->Y, cLeft - cSeen, Unit::kSoldiers);
    }
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        if (patrol.Waits > 0.)
            continue;
        for (const March::Lead& lead : cGroups(patrol.Walk))
        {
            if (!cIsSecret(patrol, lead.At.X, lead.At.Y))
                cAdd(cBond(patrol.Side), patrol.Side, lead.At.X, lead.At.Y, lead.Men, WhatIs(patrol));
        }
    }
    // Prison carriages on the road, found by spies or men like everybody else
    {
        const auto& shackles = m_world.ctx().at<ShackleService>();
        for (const auto& [id, trip] : shackles.GetTrips())
        {
            if (const auto cAt = trip.Is.Now != CartCall::Stage::kIsHome ? shackles.TripAt(id) : std::nullopt)
                cAdd(cBond(trip.Side), trip.Side, cAt->x, cAt->y, 1, Unit::kWagon);
        }
    }
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const BattleMuster* const pPost = BattleMuster::At(place);
        const auto cHolder = pPost ? m_war.HolderOf(place) : std::nullopt;
        if (!cHolder)
            continue;
        const auto cThere = posted.find({*cHolder, place});
        const uint32_t cMen = m_war.MenAt(place), cSeen = cThere == posted.end() ? 0 : cThere->second;
        if (cMen > cSeen)
            cAdd(static_cast<uint8_t>(cBond(*cHolder) + Unit::kPost), *cHolder, pPost->Middle.X, pPost->Middle.Y, cMen - cSeen, Unit::kSoldiers);
    }
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (!cIsOurs(side) && !cIsOpen(side))
            continue;
        for (const War::Spy& spy : m_war.SpiesOf(side))
        {
            if (spy.Is != War::Spy::State::kWaits && spy.Is != War::Spy::State::kDead)
                cAdd(cBond(side), side, spy.X, spy.Y, 1, Unit::kSpy);
        }
        for (const War::Thief& thief : m_war.ThievesOf(side))
        {
            if (thief.Is != War::Thief::State::kWaits && thief.Is != War::Thief::State::kDead)
                cAdd(cBond(side), side, thief.X, thief.Y, 1, Unit::kThief);
        }
    }

    // The leaders, and the way they go: of their own and their friends, and of every other one they have found
    const auto cStep = [](double aValue) { return static_cast<int16_t>(std::clamp(aValue / NotifySight::kStep, -32000., 32000.)); };
    for (uint8_t side = 0; side < m_leadersAt.size(); ++side)
    {
        const LeaderAt& at = m_leadersAt[side];
        const War::Seat cSeat = m_war.LeaderAt(side);
        if (at.IsDead || cSeat.Is == War::Seat::State::kDead || cSeat.Is == War::Seat::State::kHeld || !(cIsOurs(side) || (cMine >= 0 && m_seeing.Finds(static_cast<uint8_t>(cMine), side))))
            continue;
        NotifySight::Leader& leader = aTo.Leaders.emplace_back();
        leader.Side = side, leader.X = cStep(at.X), leader.Y = cStep(at.Y);
        if (const War::Army* const pArmy = cSeat.Is == War::Seat::State::kWithArmy ? m_war.Find(cSeat.Army) : nullptr)
            leader.Men = static_cast<uint16_t>(std::min<uint32_t>(pArmy->Left.value_or(pArmy->Walk.GetAlive()), 60000));
        if (const auto [pRoad, cWay] = m_war.LeaderWay(side); pRoad)
        {
            const double cLeft = std::max(0., pRoad->GetLength() - cWay);
            const auto cCount = static_cast<int>(std::clamp(std::ceil(cLeft / 3000.), 0., static_cast<double>(NotifySight::kMostPath)));
            for (int i = 1; i <= cCount; ++i)
            {
                const auto cAt = pRoad->At(cWay + cLeft * i / cCount);
                leader.Path.push_back({cStep(cAt.X), cStep(cAt.Y)});
            }
        }
        for (const auto& [x, y] : m_leaderTrails[side])
            leader.Been.push_back({cStep(x), cStep(y)});
    }

    // What the found leaders are up to: the attacks they still get ready, and whom they send to help. Whoever is under way has a trail on the map
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (!cIsOpen(side))
            continue;
        const auto cPlan = [&](uint8_t aIs, size_t aFrom, size_t aGoal, uint32_t aMen, double aSeconds) {
            const auto cFrom = aFrom < BattleRoad::kPlaces ? War::MiddleOf(aFrom) : std::nullopt, cTo = aGoal < BattleRoad::kPlaces ? War::MiddleOf(aGoal) : std::nullopt;
            const NotifySight::Point cGoal = cTo ? NotifySight::Point{cStep(cTo->X), cStep(cTo->Y)} : NotifySight::Point{};
            if (!cFrom || !cTo || aFrom == aGoal || aTo.Plans.size() >= NotifySight::kMostPlans || std::any_of(aTo.Plans.begin(), aTo.Plans.end(), [&](const NotifySight::Plan& acOne) { return acOne.Side == side && acOne.To == cGoal; }))
                return;
            NotifySight::Plan& plan = aTo.Plans.emplace_back();
            plan.Side = side, plan.Is = aIs, plan.From = {cStep(cFrom->X), cStep(cFrom->Y)}, plan.To = cGoal;
            plan.Goal = War::NameOf(aGoal);
            plan.Men = static_cast<uint16_t>(std::min<uint32_t>(aMen, 60000));
            plan.Minutes = aSeconds < 0. ? NotifySight::Plan::kUnknown : static_cast<uint16_t>(std::min(std::ceil(aSeconds / 60.), 60000.));
        };
        for (const War::Attack& attack : m_war.PlansOf(side))
        {
            if (attack.State == 0)
                cPlan(NotifySight::Plan::kAttack, attack.From, attack.Target, attack.Men, attack.Seconds);
        }
        for (const War::Decision& decision : m_war.GetDecisions())
        {
            const std::string_view cWhat = decision.cpWhat ? decision.cpWhat : "";
            const bool cIsUnderWay = std::any_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.Side == side && acArmy.To == decision.Target && acArmy.Is <= War::State::kSiege && acArmy.Waits <= 0.; });
            if (decision.Side == side && (cWhat == "reinforce" || (cWhat == "attack" && !cIsUnderWay)))
                cPlan(cWhat == "reinforce" ? NotifySight::Plan::kHelp : NotifySight::Plan::kAttack, decision.From, decision.Target, decision.Men, decision.Seconds);
        }
    }

    // When it's more than a message holds: their own first, then the enemies, then who is close
    if (all.size() > NotifySight::kMost)
    {
        const auto cCloseness = [&](const Unit& acUnit) {
            const float cAway = std::hypot(acUnit.X * NotifySight::kStep - acPlayer.At.X, acUnit.Y * NotifySight::kStep - acPlayer.At.Y);
            return acUnit.Bond() == Unit::kMine ? 0.f : acUnit.Bond() == Unit::kEnemy ? cAway : cAway + 30000.f;
        };
        std::partial_sort(all.begin(), all.begin() + NotifySight::kMost, all.end(), [&](const Unit& acOne, const Unit& acOther) { return cCloseness(acOne) < cCloseness(acOther); });
        all.resize(NotifySight::kMost);
    }
    aTo.Units.assign(all.begin(), all.end());
}
