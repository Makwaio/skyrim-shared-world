// Included at the end of BattleService.cpp: what each side knows of the places of the others (31/12/2026: a click on a territory shows what
// one knows from troops or couriers who were there, spies unlock the rest, and the more places of a hold they've been to, the more one knows of it).
// Everybody who comes by sees about how many stand there. A spy or a thief finds out everything. Friends share what they know.

namespace
{
constexpr double kNotesEvery = 3., kKeepsEvery = 60.; // seconds
constexpr double kPassedBy = 12000., kSpiedFrom = 25000.;
constexpr double kStillKnown = 72.; // hours of the game: then a place isn't counted among those they've looked at in a hold
constexpr const char* kIntelFile = "intel.txt";

std::string AgoOf(double aSeconds)
{
    const auto cMinutes = static_cast<uint32_t>(std::max(0., aSeconds) / 60.);
    return cMinutes < 1 ? "just now" : cMinutes < 60 ? fmt::format("{} min ago", cMinutes) : cMinutes < 2880 ? fmt::format("{} h ago", cMinutes / 60) : fmt::format("{} days ago", cMinutes / 1440);
}

// "20 swords, 12 archers, 4 mages and 3 more"
std::string KindsOf(const War::Heads& acMen)
{
    static constexpr const char* s_names[] = {"shields", "horse archers", "two-handers", "archers", "mages", "elites", "healers", "specials", "specials"};
    std::vector<std::pair<uint32_t, std::string>> kinds;
    for (size_t i = 0; i < acMen.size(); ++i)
    {
        const std::string cName = s_names[std::min(i, std::size(s_names) - 1)];
        if (const auto it = std::find_if(kinds.begin(), kinds.end(), [&](const auto& acOne) { return acOne.second == cName; }); it != kinds.end())
            it->first += acMen[i];
        else if (acMen[i])
            kinds.emplace_back(acMen[i], cName);
    }
    std::stable_sort(kinds.begin(), kinds.end(), [](const auto& acOne, const auto& acOther) { return acOne.first > acOther.first; });
    std::string text;
    uint32_t more = 0;
    for (size_t i = 0; i < kinds.size(); ++i)
    {
        if (i < 3)
            text += fmt::format("{}{} {}", text.empty() ? "" : ", ", kinds[i].first, kinds[i].second);
        else
            more += kinds[i].first;
    }
    return more ? fmt::format("{} +{}", text, more) : text;
}

size_t HoldOf(size_t aPlace) noexcept
{
    const BattleMuster* const cpPost = BattleMuster::At(aPlace);
    return aPlace < BattleGround::All().size() ? aPlace : cpPost ? cpPost->City : BattleRoad::kPlaces;
}
} // namespace

bool BattleService::IsFriendly(uint8_t aSide, uint8_t aOther) const noexcept
{
    return aSide == aOther || m_war.GetRelation(aSide, aOther) == War::Relation::kAlly;
}

// Everything there is to know of a place now
BattleService::Intel BattleService::WhatStandsAt(size_t aPlace) const noexcept
{
    Intel all;
    const auto cHolder = m_war.HolderOf(aPlace);
    const auto cMiddle = War::MiddleOf(aPlace);
    if (!cHolder || !cMiddle)
        return all;
    all.Holder = *cHolder;
    all.Men = m_war.MenAt(aPlace);
    all.Kinds = m_war.MenByKind(*cHolder, static_cast<uint8_t>(aPlace));
    for (const BattleMuster& post : BattleMuster::All())
    {
        if (post.Hold == aPlace)
            all.Barracks += m_war.BarracksOf(static_cast<size_t>(&post - BattleMuster::All().data()));
    }
    const auto cIsHere = [&](const March& acWalk) {
        const auto cHead = acWalk.IsOn() ? acWalk.Head() : std::nullopt;
        return cHead && std::hypot(cHead->X - cMiddle->X, cHead->Y - cMiddle->Y) < kPassedBy;
    };
    for (const War::Army& army : m_war.GetArmies())
        all.Around += army.Is <= War::State::kSiege && army.Waits <= 0. && army.Side == *cHolder && cIsHere(army.Walk) ? army.Walk.GetAlive() : 0;
    for (const Patrols::Patrol& patrol : m_patrols.All())
        all.Around += patrol.Waits <= 0. && patrol.Side == *cHolder && cIsHere(patrol.Walk) ? patrol.CountGuards() : 0;
    for (const Captives::Captive& captive : m_war.GetCaptives().All())
    {
        if (captive.City != aPlace || captive.How != Captives::State::kHeld)
            continue;
        all.Slaves += captive.As == Captives::Fate::kSlave;
        all.Jailed += captive.As == Captives::Fate::kNew || captive.As == Captives::Fate::kJail;
    }
    for (const War::Jailed& jailed : m_war.JailedByUs(*cHolder)) // the ones worth a name
    {
        if (jailed.Place == aPlace && (jailed.IsLeader || jailed.IsPlayer) && std::count(all.Held.begin(), all.Held.end(), ',') < 2)
            all.Held += (all.Held.empty() ? "" : ", ") + (!jailed.Name.empty() && jailed.Name.front() == '@' ? jailed.Name.substr(1) : jailed.Name);
    }
    const War::Seat cSeat = m_war.LeaderAt(*cHolder);
    all.HasLeader = (cSeat.Is == War::Seat::State::kSits && cSeat.Place == aPlace) ||
                    ((cSeat.Is == War::Seat::State::kTravels || cSeat.Is == War::Seat::State::kWithArmy) && std::hypot(cSeat.X - cMiddle->X, cSeat.Y - cMiddle->Y) < kPassedBy);
    return all;
}

void BattleService::KeepIntel() noexcept
{
    if (!m_isLoaded || Now() < m_nextIntel)
        return;
    m_nextIntel = Now() + kNotesEvery;
    const auto cFile = m_world.GetWorldStoreService().WorldDir() / kIntelFile;
    if (!std::exchange(m_hasReadIntel, true))
    {
        WorldFiles::Read(cFile, m_intelText);
        std::istringstream lines(m_intelText);
        for (std::string line; std::getline(lines, line);)
        {
            std::istringstream fields(line);
            uint32_t side = 0, place = 0, holder = 0, passedBy = 0, spiedBy = 0, leader = 0;
            Intel known;
            fields >> side >> place >> holder >> known.PassedAt >> passedBy >> known.About >> known.SpiedAt >> spiedBy >> known.Men >> known.Around >> known.Barracks >> known.Slaves >> known.Jailed >> leader;
            for (uint16_t& count : known.Kinds)
                fields >> count;
            if (!fields || side >= BattleSide::All().size() || place >= BattleRoad::kPlaces)
                continue;
            std::getline(fields >> std::ws, known.Held);
            known.Holder = static_cast<uint8_t>(holder), known.PassedBy = static_cast<uint8_t>(passedBy), known.SpiedBy = static_cast<uint8_t>(spiedBy), known.HasLeader = leader != 0;
            m_intel[{static_cast<uint8_t>(side), place}] = std::move(known);
        }
        spdlog::info("Intel: {} places of others are known", m_intel.size());
    }

    const double cHours = m_war.GetHours();
    std::map<size_t, Intel> looked; // once for everybody who is there now
    const auto cSees = [&](uint8_t aSide, double aX, double aY, Who aWho) {
        const bool cIsSpy = aWho == Who::kSpy || aWho == Who::kThief;
        size_t place = BattleRoad::kPlaces;
        double nearest = cIsSpy ? kSpiedFrom : kPassedBy;
        for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        {
            const auto cMiddle = War::MiddleOf(i);
            if (const double cAway = cMiddle && m_war.HolderOf(i) ? std::hypot(cMiddle->X - aX, cMiddle->Y - aY) : 1e30; cAway < nearest)
                nearest = cAway, place = i;
        }
        const auto cHolder = place < BattleRoad::kPlaces ? m_war.HolderOf(place) : std::nullopt;
        if (!cHolder || aSide >= BattleSide::All().size() || IsFriendly(aSide, *cHolder))
            return;
        if (!looked.contains(place))
            looked[place] = WhatStandsAt(place);
        const Intel& cNow = looked[place];
        Intel& known = m_intel[{aSide, place}];
        if (known.Holder != *cHolder)
            known = {};
        known.Holder = *cHolder;
        if (cIsSpy)
        {
            if (known.SpiedAt < 0.)
                spdlog::info("Intel: {} of {} looks at {}", aWho == Who::kSpy ? "a spy" : "a thief", BattleSide::All()[aSide].cpKey, War::NameOf(place));
            Intel news = cNow;
            news.PassedAt = known.PassedAt, news.PassedBy = known.PassedBy, news.About = known.About;
            news.SpiedAt = cHours, news.SpiedBy = static_cast<uint8_t>(aWho);
            known = std::move(news);
        }
        else
        {
            known.PassedAt = cHours, known.PassedBy = static_cast<uint8_t>(aWho);
            known.About = cNow.Men < 5 || aWho == Who::kOutpost ? cNow.Men : (cNow.Men + 5) / 10 * 10; // nobody counts them in passing
        }
    };
    for (const War::Army& army : m_war.GetArmies())
    {
        if (const auto cHead = army.Is <= War::State::kSiege && army.Waits <= 0. && army.Walk.IsOn() ? army.Walk.Head() : std::nullopt)
            cSees(army.Side, cHead->X, cHead->Y, Who::kSoldiers);
    }
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        if (const auto cHead = patrol.Waits <= 0. && patrol.Walk.IsOn() ? patrol.Walk.Head() : std::nullopt)
            cSees(patrol.Side, cHead->X, cHead->Y, patrol.IsScout ? Who::kSpy : patrol.Message || patrol.Brings || patrol.Army ? Who::kCourier : Who::kSoldiers);
    }
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        for (const War::Spy& spy : m_war.SpiesOf(side))
        {
            if (spy.Is == War::Spy::State::kTravels || spy.Is == War::Spy::State::kWatches)
                cSees(side, spy.X, spy.Y, Who::kSpy);
        }
        for (const War::Thief& thief : m_war.ThievesOf(side))
        {
            if (thief.Is == War::Thief::State::kTravels || thief.Is == War::Thief::State::kSneaks || thief.Is == War::Thief::State::kLeaves)
                cSees(side, thief.X, thief.Y, Who::kThief);
        }
    }
    // A spy with a leader reads all his papers: every place of that side
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        for (size_t place = 0; m_seeing.OpenTo(side) && place < BattleRoad::kPlaces; ++place)
        {
            const auto cHolder = m_war.HolderOf(place);
            const auto cMiddle = War::MiddleOf(place);
            if (cHolder && cMiddle && m_seeing.IsOpen(side, *cHolder))
                cSees(side, cMiddle->X, cMiddle->Y, Who::kSpy);
        }
    }
    // From an outpost one sees everybody who stands in the places two provinces around it
    for (const Lookout& post : LookoutsOf(m_war))
    {
        for (size_t place = 0; post.pPlace && place < BattleRoad::kPlaces; ++place)
        {
            if (const auto cMiddle = War::MiddleOf(place); cMiddle && LookoutPlace::Covers(post.pPlace->Id, cMiddle->X, cMiddle->Y))
                cSees(post.Side, cMiddle->X, cMiddle->Y, Who::kOutpost);
        }
    }
    for (const Watcher& player : m_players)
    {
        if (const int cSide = m_table.SideOf(player.Account); cSide >= 0)
            cSees(static_cast<uint8_t>(cSide), player.At.X, player.At.Y, Who::kPlayer);
    }

    if (Now() < m_keepIntelAt)
        return;
    m_keepIntelAt = Now() + kKeepsEvery;
    std::string text;
    for (const auto& [key, known] : m_intel)
    {
        text += fmt::format("{} {} {} {:.2f} {} {} {:.2f} {} {} {} {} {} {} {}", key.first, key.second, known.Holder, known.PassedAt, known.PassedBy, known.About, known.SpiedAt, known.SpiedBy, known.Men, known.Around, known.Barracks, known.Slaves, known.Jailed, known.HasLeader ? 1 : 0);
        for (const uint16_t cCount : known.Kinds)
            text += fmt::format(" {}", cCount);
        text += fmt::format(" {}\n", known.Held);
    }
    if (text != m_intelText && WorldFiles::Write(cFile, text))
        m_intelText = std::move(text);
}

// What the panel of that place says to this player
void BattleService::TellIntel(const Watcher& acPlayer, uint8_t aPlace, NotifySight& aTo) const noexcept
{
    const auto cHolder = aPlace < BattleRoad::kPlaces ? m_war.HolderOf(aPlace) : std::nullopt;
    const int cSide = m_table.SideOf(acPlayer.Account);
    if (!cHolder)
        return;
    aTo.Place = aPlace;
    using Line = NotifySight::Line;
    const auto cAdd = [&](std::string aWhat, std::string aSays, uint8_t aTone = Line::kWhite) { aTo.Lines.push_back({TiltedPhoques::String(aWhat.c_str()), TiltedPhoques::String(aSays.c_str()), aTone}); };
    const double cHours = m_war.GetHours();
    const std::string cLeader = *cHolder < BattleLeader::All().size() ? BattleLeader::All()[*cHolder].cpName : "Their leader";
    const auto cDetails = [&](const Intel& acKnown) {
        if (const std::string cKinds = KindsOf(acKnown.Kinds); !cKinds.empty())
            cAdd("Of them", cKinds);
        if (acKnown.Barracks)
            cAdd("Barracks", std::to_string(acKnown.Barracks));
        cAdd("Soldiers on its land", acKnown.Around ? std::to_string(acKnown.Around) : "none");
        if (acKnown.Slaves)
            cAdd("Slaves at work", std::to_string(acKnown.Slaves));
        cAdd("In jail", acKnown.Held.empty() ? acKnown.Jailed ? std::to_string(acKnown.Jailed) : "nobody" : acKnown.Held, acKnown.Held.empty() ? Line::kWhite : Line::kGold);
        cAdd(cLeader, acKnown.HasLeader ? "is here" : "isn't here", acKnown.HasLeader ? Line::kGold : Line::kGrey);
    };
    if (cSide < 0)
    {
        aTo.Soldiers = "?";
        cAdd("Serve a side, and its people tell you what they see", "", Line::kGrey);
        return;
    }
    const auto cMine = static_cast<uint8_t>(cSide);
    if (IsFriendly(cMine, *cHolder))
    {
        const Intel cNow = WhatStandsAt(aPlace);
        aTo.Soldiers = fmt::format("{}/{}", cNow.Men, m_war.MostMenAt(aPlace)).c_str();
        cDetails(cNow);
        return;
    }

    // The newest that somebody of them or their friends has seen
    const auto cFind = [&](size_t aAt) {
        std::pair<const Intel*, const Intel*> found{}; // spied, passed
        const auto cHolds = m_war.HolderOf(aAt);
        for (uint8_t side = 0; cHolds && side < BattleSide::All().size(); ++side)
        {
            const auto it = IsFriendly(cMine, side) ? m_intel.find({side, aAt}) : m_intel.end();
            if (it == m_intel.end() || it->second.Holder != *cHolds)
                continue;
            if (it->second.SpiedAt >= 0. && (!found.first || it->second.SpiedAt > found.first->SpiedAt))
                found.first = &it->second;
            if (it->second.PassedAt >= 0. && (!found.second || it->second.PassedAt > found.second->PassedAt))
                found.second = &it->second;
        }
        return found;
    };
    // Nobody counts them in passing, but from up in an outpost
    const auto cAbout = [](const Intel& acKnown) { return fmt::format("{}{}", acKnown.PassedBy == static_cast<uint8_t>(Who::kOutpost) ? "" : "~", acKnown.About); };
    static constexpr const char* s_who[] = {"soldiers", "a courier", "you or a friend", "a spy", "a thief", "a scout", "an outpost"};
    const auto cBy = [&](uint8_t aWho, double aAt) { return fmt::format("{}, {}", s_who[std::min<size_t>(aWho, std::size(s_who) - 1)], AgoOf(m_war.SecondsOf(std::max(0., cHours - aAt)))); };
    auto [pSpied, pPassed] = cFind(aPlace);
    // The War Table has its own word of it. The panel never knows less than that
    Intel report;
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        const auto cSeen = IsFriendly(cMine, side) ? m_war.LastSeen(side, aPlace) : std::nullopt;
        if (const double cAt = cSeen ? cHours - cSeen->Seconds / std::max(m_war.SecondsOf(1.), 1e-6) : -1.; cSeen && cAt > report.PassedAt)
            report.PassedAt = std::max(cAt, 0.), report.PassedBy = static_cast<uint8_t>(Who::kReport), report.About = cSeen->Men;
    }
    if (report.PassedAt >= 0. && (!pPassed || report.PassedAt > pPassed->PassedAt))
        pPassed = &report;
    if (pSpied)
    {
        const bool cIsNewer = pPassed && pPassed->PassedAt > pSpied->SpiedAt + 0.5;
        aTo.Soldiers = (cIsNewer ? cAbout(*pPassed) : std::to_string(pSpied->Men)).c_str();
        cDetails(*pSpied);
        cAdd("Seen by", cBy(pSpied->SpiedBy, pSpied->SpiedAt), Line::kGrey);
        if (cIsNewer)
            cAdd("Since then", cBy(pPassed->PassedBy, pPassed->PassedAt), Line::kGrey);
    }
    else if (pPassed)
    {
        aTo.Soldiers = cAbout(*pPassed).c_str();
        cAdd("Seen by", cBy(pPassed->PassedBy, pPassed->PassedAt), Line::kGrey);
        cAdd("Leader, jail, captives", "send a spy", Line::kGrey);
    }
    else
    {
        aTo.Soldiers = "?";
        cAdd("Nobody of yours was here yet", "send a spy", Line::kGrey);
    }

    // The hold as a whole: the more of its places they've looked at, the more they know of all of it
    const size_t cHold = HoldOf(aPlace);
    uint32_t places = 0, spied = 0, men = 0, slaves = 0, jailed = 0;
    std::string held, leaders;
    for (size_t place = 0; cHold < BattleRoad::kPlaces && place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolds = m_war.HolderOf(place);
        if (!cHolds || HoldOf(place) != cHold || IsFriendly(cMine, *cHolds))
            continue;
        ++places;
        if (const Intel* const pOne = cFind(place).first; pOne && cHours - pOne->SpiedAt < kStillKnown)
            ++spied, men += pOne->Men + pOne->Around;
        const Intel cReally = WhatStandsAt(place);
        slaves += cReally.Slaves, jailed += cReally.Jailed;
        if (!cReally.Held.empty())
            held += fmt::format("{}{} at {}", held.empty() ? "" : ", ", cReally.Held, War::NameOf(place));
        if (cReally.HasLeader && *cHolds < BattleLeader::All().size() && leaders.empty())
            leaders = fmt::format("{} at {}", BattleLeader::All()[*cHolds].cpName, War::NameOf(place));
    }
    if (places > 1)
    {
        cAdd(fmt::format("{} TERRITORY", LookoutPlace::NameOf(static_cast<uint8_t>(cHold))), fmt::format("{} of {} provinces spied on", spied, places), spied ? Line::kHead : Line::kHeadGrey);
        if (spied)
            cAdd("Soldiers you know of", std::to_string(men));
        if (spied * 3 >= places)
            cAdd("Slaves, in jail", fmt::format("{}, {}", slaves, jailed));
        if (spied * 3 >= places && !held.empty())
            cAdd("Held", held, Line::kGold);
        if (spied * 2 >= places)
            cAdd("Leader", leaders.empty() ? "none in this territory" : leaders, leaders.empty() ? Line::kGrey : Line::kGold);
    }
    for (const War::Sighting& seen : m_war.LeadersSeen(cMine))
    {
        if (seen.Target != *cHolder)
            continue;
        cAdd(cLeader, fmt::format("seen {}, {}", seen.Place < BattleRoad::kPlaces ? "at " + std::string(War::NameOf(seen.Place)) : "on the road", AgoOf(m_war.SecondsOf(seen.Hours))), Line::kGold);
        break;
    }
}
