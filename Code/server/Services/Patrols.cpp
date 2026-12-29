#include "Patrols.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace
{
constexpr double kDoorstep = 4000.;   // of their city: they're home
constexpr float kMeets = 1800.f;      // two groups that fight
constexpr float kSpots = 7000.f;      // an army is seen from here
constexpr float kNearSpots = 1500.f;  // and can't be escaped from here
constexpr size_t kMostMessages = 60;
constexpr double kFarms = 9000.;      // of a city, those who are out for gold don't go further
constexpr uint32_t kMostGroups = 8;   // of a patrol or a wagon. They walk in one
constexpr double kReported = 120.;    // seconds that everybody can still ask what became of the taxes
constexpr uint32_t kLaps = 3;         // those who were told to patrol go there so often
constexpr double kApart = 75.;        // seconds between two groups of them
constexpr double kKeepsOff = 7000.;   // of a place that isn't theirs
constexpr uint32_t kLarge = 70, kSmall = 22; // people of a city. Fewer patrols for those with fewer people

float Flat(const BattleRoad::Place& acA, const BattleRoad::Place& acB) noexcept
{
    return std::hypot(acA.X - acB.X, acA.Y - acB.Y);
}
} // namespace

uint32_t Patrols::NewId() noexcept
{
    do
        m_lastId = (m_lastId + 1) % kMost;
    while (Find(kFirstId + m_lastId));
    return kFirstId + m_lastId;
}

Patrols::Patrol* Patrols::Find(uint32_t aId) noexcept
{
    const auto it = std::find_if(m_patrols.begin(), m_patrols.end(), [&](const Patrol& acPatrol) { return acPatrol.Id == aId; });
    return it == m_patrols.end() ? nullptr : &*it;
}

// Three for a large one are two for one of the others, and one for the smallest
size_t Patrols::CountFor(size_t aCity) const noexcept
{
    if (m_hasVillages)
        return m_rules.PerTown;
    const uint32_t cFolk = BattleGround::All()[aCity].Folk;
    return cFolk >= kLarge ? m_rules.PerCity : (m_rules.PerCity * (cFolk >= kSmall ? 2u : 1u) + 2u) / 3u;
}

uint32_t Patrols::MenFor(const War& acWar, uint8_t aSide) const noexcept
{
    if (!m_hasVillages || !m_rules.Men)
        return m_rules.Men;
    const auto cPlaces = static_cast<double>(acWar.CountCities(aSide) + acWar.CountVillages(aSide));
    return std::clamp(m_rules.Men + static_cast<uint32_t>(std::max(0., cPlaces - 1.) / std::max(m_rules.PlacesPerMan, 0.1)), m_rules.Men, std::max(m_rules.Men, m_rules.MostMen));
}

void Patrols::Load(size_t aFrom, size_t aTo, uint8_t aSide, double aGold, double aWay) noexcept
{
    const BattleRoad* pRoad = BattleRoad::Of(aFrom, aTo);
    if (!pRoad || !(aGold > 0.))
        return;
    Patrol& wagon = m_patrols.emplace_back();
    wagon.Id = NewId();
    wagon.Side = aSide;
    wagon.City = aTo;
    wagon.To = aFrom;
    wagon.IsBack = true;
    wagon.Gold = aGold;
    March::Rules rules = RulesOf(aSide, false);
    rules.PerGroup = std::clamp(m_rules.WagonMen + static_cast<uint32_t>(aGold / std::max(m_rules.GoldPerMan, 1.)), 1u, 12u);
    wagon.Walk.Start(*pRoad, rules, rules.PerGroup, aWay, static_cast<uint32_t>(m_random()));
    wagon.Last = pRoad->At(aWay);
}

void Patrols::LeadOff(uint8_t aSide, size_t aFrom, size_t aTo, std::vector<std::string> aKeys, uint32_t aGuards, double aWay) noexcept
{
    const BattleRoad* pRoad = BattleRoad::Of(aFrom, aTo);
    if (!pRoad || aKeys.empty() || !aGuards)
        return;
    Patrol& column = m_patrols.emplace_back();
    column.Id = NewId();
    column.Side = aSide;
    column.City = aTo;
    column.To = aFrom;
    column.IsBack = true;
    column.Captives = std::move(aKeys);
    column.Walk.Start(*pRoad, RulesOf(column), static_cast<uint32_t>(column.Captives.size()) + aGuards, aWay, static_cast<uint32_t>(m_random()));
    column.Last = pRoad->At(aWay);
}

std::string Patrols::LoseCaptive(Patrol& aPatrol) noexcept
{
    if (aPatrol.Captives.empty())
        return {};
    std::string key = std::move(aPatrol.Captives.back());
    aPatrol.Captives.pop_back();
    return key;
}

bool Patrols::Guard(War& aWar, Patrol& aPatrol) noexcept
{
    // Whoever died, was let go or has made peace with them in the meantime isn't one of them any more
    Captives& captives = aWar.GetCaptives();
    const auto cBefore = aPatrol.Captives.size();
    std::erase_if(aPatrol.Captives, [&](const std::string& acKey) { const auto* pCaptive = captives.Find(acKey); return !pCaptive || pCaptive->How != Captives::State::kLed; });
    if (const auto cLess = static_cast<uint32_t>(cBefore - aPatrol.Captives.size()); cLess && !aPatrol.Walk.CountBodies())
        aPatrol.Walk.SetAlive(aPatrol.Walk.GetAlive() - std::min(aPatrol.Walk.GetAlive(), cLess));
    const bool cIsThere = aPatrol.Walk.IsOn() && aPatrol.Walk.GetWay() >= aPatrol.Walk.GetRoad().GetLength() - kDoorstep;
    // Somebody else may have the place by now, or have beaten that side
    const auto cOwner = aWar.HolderOf(aPatrol.City);
    if (!aPatrol.CountGuards() || (cIsThere && cOwner != aPatrol.Side))
        Rob(aWar, aPatrol, std::nullopt);
    else if (cIsThere)
    {
        m_news.push_back(std::to_string(aPatrol.Captives.size()) + " captives of " + BattleSide::All()[aPatrol.Side].cpName + " are at " + War::NameOf(aPatrol.City));
        for (const std::string& key : aPatrol.Captives)
            captives.Arrive(key);
        aPatrol.Captives.clear();
    }
    else if (!aPatrol.Captives.empty())
        return true;
    aPatrol.Walk.Stop();
    aPatrol.Id = 0; // no city misses them
    return false;
}

void Patrols::SendOut(uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aMen) noexcept
{
    const BattleRoad* pRoad = BattleRoad::Of(aFrom, aTo);
    if (!pRoad || !BattleRoad::Of(aTo, aFrom))
        return;
    Patrol& patrol = m_patrols.emplace_back();
    patrol.Id = NewId();
    patrol.Side = aSide;
    patrol.City = aFrom;
    patrol.To = aTo;
    (aMen ? patrol.IsRaid : patrol.IsScout) = true;
    patrol.Walk.Start(*pRoad, RulesOf(patrol), std::max(aMen, 1u), 0., static_cast<uint32_t>(m_random()));
    m_news.push_back((aMen ? std::to_string(aMen) + " of " : std::string("a scout of ")) + BattleSide::All()[aSide].cpName + (aMen ? " are out for gold at " : " is on the way to ") + War::NameOf(aTo));
}

void Patrols::Rob(War& aWar, Patrol& aPatrol, std::optional<uint8_t> aSide) noexcept
{
    if (!aPatrol.Captives.empty())
    {
        m_news.push_back(std::to_string(aPatrol.Captives.size()) + " captives of " + BattleSide::All()[aPatrol.Side].cpName + " on the way to " + War::NameOf(aPatrol.City) + " are free, thanks to " + (aSide ? BattleSide::All()[*aSide].cpName : "somebody"));
        m_rescues.push_back({std::exchange(aPatrol.Captives, {}), aPatrol.Last, aSide});
        aPatrol.Id = 0;
        return;
    }
    if (!(aPatrol.Gold > 0.))
        return;
    m_wagons.push_back({aPatrol.Id, aPatrol.Side, aPatrol.To, aPatrol.City, aPatrol.Gold, aPatrol.Last, true, 0.});
    m_wagons.back().IsLoot = aPatrol.IsRaid;
    if (aSide)
        aWar.GetTreasury().Of(*aSide).Chest += aPatrol.Gold;
    else
        m_spoils.push_back(m_wagons.back());
    m_news.push_back(std::to_string(std::lround(aPatrol.Gold)) + " gold from " + War::NameOf(aPatrol.To) + " for " + BattleSide::All()[aPatrol.Side].cpName + " were robbed by " + (aSide ? BattleSide::All()[*aSide].cpName : "somebody"));
    aPatrol.Gold = 0.;
    aPatrol.Id = 0; // the city doesn't miss a patrol
}

March::Rules Patrols::RulesOf(uint8_t aSide, bool aIsCourier) const noexcept
{
    March::Rules rules = m_rules.Road;
    rules.PerGroup = std::max(m_rules.Men, 1u);
    rules.Riders = 0;
    rules.HasMages = BattleSide::All()[aSide].HasMages;
    rules.Doorstep = 1000.; // they walk to and fro, the end of the road is none for them
    rules.Pace *= aIsCourier ? m_rules.Courier : 1.;
    return rules;
}

March::Rules Patrols::RulesOf(const Patrol& acPatrol) const noexcept
{
    March::Rules rules = RulesOf(acPatrol.Side, false);
    if (acPatrol.IsScout)
        rules.Pace *= m_rules.Scout;
    if (acPatrol.IsRaid || acPatrol.Order)
        rules.PerGroup = 12;
    if (!acPatrol.Captives.empty())
        rules.PerGroup = 16; // all of them in one
    return rules;
}

// Somewhere else than the others of that city, if there's a choice. The nearer ones more often
void Patrols::SetOut(Patrol& aPatrol, bool aIsNew, uint32_t aMen) noexcept
{
    std::vector<size_t> places;
    std::vector<double> weights;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const BattleRoad* pRoad = BattleRoad::Of(aPatrol.City, place);
        if (!pRoad || !BattleRoad::Of(place, aPatrol.City))
            continue;
        const bool cIsTaken = std::any_of(m_patrols.begin(), m_patrols.end(), [&](const Patrol& acPatrol) { return &acPatrol != &aPatrol && acPatrol.City == aPatrol.City && acPatrol.To == place; });
        places.push_back(place);
        weights.push_back((cIsTaken ? 0.05 : 1.) / std::max(pRoad->GetLength(), 1.));
    }
    if (places.empty())
        return;
    aPatrol.To = places[std::discrete_distribution<size_t>(weights.begin(), weights.end())(m_random)];
    const BattleRoad& road = *BattleRoad::Of(aPatrol.City, aPatrol.To);
    aPatrol.Turns = std::min(aPatrol.City < BattleGround::All().size() ? m_rules.Furthest : m_rules.Around, road.GetLength() / 2.);
    aPatrol.IsBack = false;
    // On the first day they're all over the place, later they come out of the gate
    const uint32_t cMen = aPatrol.Walk.IsOn() && aPatrol.Walk.CountBodies() ? aPatrol.Walk.GetAlive() : aMen;
    const double cWay = aIsNew && !m_hasBegun ? std::uniform_real_distribution<double>(0., aPatrol.Turns)(m_random) : 0.;
    March::Rules rules = RulesOf(aPatrol.Side, false);
    rules.PerGroup = std::max({rules.PerGroup, cMen, 1u}); // all of them in one
    aPatrol.Walk.Start(road, rules, cMen, cWay, static_cast<uint32_t>(m_random()));
}

void Patrols::GoBack(Patrol& aPatrol) noexcept
{
    const BattleRoad& there = aPatrol.Walk.GetRoad();
    const BattleRoad* pBack = BattleRoad::Of(aPatrol.To, aPatrol.City);
    if (!pBack)
        return;
    const uint32_t cMen = aPatrol.Walk.GetAlive();
    const auto cHere = there.At(aPatrol.Walk.GetWay());
    aPatrol.IsBack = true;
    aPatrol.Walk.Start(*pBack, RulesOf(aPatrol), cMen, pBack->Find(cHere.X, cHere.Y, 0., pBack->GetLength()), aPatrol.Walk.GetSeed());
}

void Patrols::Pass(double aHours) noexcept
{
    for (auto& [city, missing] : m_missing)
    {
        for (double& hours : missing)
            hours -= aHours;
        std::erase_if(missing, [](double aLeft) { return aLeft <= 0.; });
    }
}

// Enemies fight it out where nobody sees them, in front of players their games do that
void Patrols::Meet(War& aWar) noexcept
{
    const auto cAt = [](const March& acWalk) { return acWalk.GetRoad().At(acWalk.GetWay()); };
    for (auto one = m_patrols.begin(); one != m_patrols.end(); ++one)
    {
        if (!one->Walk.IsOn() || one->Waits > 0. || one->IsScout || one->Brings || one->Walk.AreHiding()) // he keeps away from everybody
            continue;
        const auto cHere = cAt(one->Walk);
        for (auto other = std::next(one); other != m_patrols.end(); ++other)
        {
            if (!other->Walk.IsOn() || other->Waits > 0. || other->IsScout || other->Brings || other->Walk.AreHiding() || aWar.GetRelation(one->Side, other->Side) != War::Relation::kEnemy || aWar.HasTruce(one->Side, other->Side) || one->Walk.CountBodies() || other->Walk.CountBodies() || Flat(cHere, cAt(other->Walk)) > kMeets)
                continue;
            const uint32_t cOne = one->CountGuards(), cOther = other->CountGuards();
            // Nobody goes for guards who are more than they are themselves
            if ((!one->Captives.empty() && cOther < cOne) || (!other->Captives.empty() && cOne < cOther))
                continue;
            // Twelve have little to fear from four
            const bool cIsFirst = std::uniform_int_distribution<uint32_t>(1, cOne * cOne + cOther * cOther)(m_random) <= cOne * cOne;
            Patrol& winner = cIsFirst ? *one : *other;
            Patrol& loser = cIsFirst ? *other : *one;
            const uint32_t cWinners = winner.CountGuards(), cDead = std::uniform_int_distribution<uint32_t>(0, loser.CountGuards())(m_random);
            winner.Walk.SetAlive((cWinners > cDead ? cWinners - cDead : 1) + static_cast<uint32_t>(winner.Captives.size()));
            loser.Walk.Stop();
            Rob(aWar, loser, winner.Side);
            m_news.push_back(std::string("a patrol of ") + BattleSide::All()[loser.Side].cpName + " was killed by one of " + BattleSide::All()[winner.Side].cpName);
            if (!one->Walk.IsOn())
                break;
        }
        for (const War::Army& army : aWar.GetArmies())
        {
            if (!one->Walk.IsOn() || army.Is != War::State::kMarch || army.Waits > 0. || !army.Walk.IsOn() || army.Walk.AreHiding() || aWar.GetRelation(one->Side, army.Side) == War::Relation::kAlly || one->Side == army.Side)
                continue;
            const Battle::Spot cSpot{cHere.X, cHere.Y, cHere.Z};
            if (!army.Walk.IsNear(cSpot, kSpots))
                continue;
            // They know where that road leads
            const bool cIsForUs = army.Why == War::Purpose::kAttack && aWar.TownAt(army.To) && aWar.GetRelation(one->Side, aWar.TownAt(army.To)->Owner) != War::Relation::kEnemy;
            const bool cIsKnown = !cIsForUs || aWar.TownAt(army.To)->Warned >= 0. || std::any_of(m_patrols.begin(), m_patrols.end(), [&](const Patrol& acPatrol) { return acPatrol.Army == army.Id && acPatrol.Walk.IsOn(); });
            if (!cIsKnown && one->SeenArmies.emplace(std::to_string(army.Id), true).second)
            {
                m_news.push_back(std::string("a patrol of ") + BattleSide::All()[one->Side].cpName + " has seen the army on its way to " + War::NameOf(army.To));
                if (!m_rules.NewsTravels || !Tell(*one, army))
                    aWar.Warn(army.To);
            }
            // Whoever runs to tell of them goes around them
            if (one->Army != army.Id && aWar.GetRelation(one->Side, army.Side) == War::Relation::kEnemy && !one->Walk.CountBodies() && !army.Walk.CountBodies() && army.Walk.IsNear(cSpot, kNearSpots))
            {
                m_news.push_back(std::string("a patrol of ") + BattleSide::All()[one->Side].cpName + " ran into an army and was killed");
                one->Walk.Stop();
                Rob(aWar, *one, army.Side);
            }
        }
    }
}

bool Patrols::Tell(Patrol& aPatrol, const War::Army& acArmy) noexcept
{
    // Somebody who is alone and on the way there anyway tells them too
    if (aPatrol.Message)
    {
        if (aPatrol.City != acArmy.To || aPatrol.Army)
            return false;
        aPatrol.Army = acArmy.Id;
        aPatrol.Warns = acArmy.To;
        return true;
    }
    if (aPatrol.Army || (!aPatrol.Captives.empty() && aPatrol.CountGuards() < 2) || (aPatrol.IsRaid && aPatrol.Walk.GetAlive() < 2) || (aPatrol.City >= BattleGround::All().size() && aPatrol.City < BattleRoad::kVillages))
        return false;
    // Along their own road, to the end that is closer to it: the city itself, or home, where the next road starts
    const bool cIsAhead = acArmy.To == aPatrol.To;
    const size_t cFrom = cIsAhead ? aPatrol.City : aPatrol.To, cTo = cIsAhead ? aPatrol.To : aPatrol.City;
    const BattleRoad* pRoad = BattleRoad::Of(cFrom, cTo);
    if (!pRoad || (cTo != acArmy.To && !BattleRoad::Of(cTo, acArmy.To)))
        return false;
    const auto cHere = aPatrol.Walk.GetRoad().At(aPatrol.Walk.GetWay());
    const uint32_t cSeen = aPatrol.Walk.CountBodies();
    uint32_t group = 0;
    while (group < kMostGroups && !aPatrol.Walk.Leave(group))
        ++group;
    if (group == kMostGroups)
        return false;
    const uint32_t cPatrol = aPatrol.Id;
    Patrol& runner = m_patrols.emplace_back();
    runner.Id = NewId();
    runner.Side = aPatrol.Side;
    runner.City = cTo;
    runner.To = cFrom;
    runner.IsBack = true;
    runner.Army = acArmy.Id;
    runner.Warns = acArmy.To;
    runner.SeenArmies.emplace(std::to_string(acArmy.Id), true);
    runner.Walk.Start(*pRoad, RulesOf(runner.Side, true), 1, pRoad->Find(cHere.X, cHere.Y, 0., pRoad->GetLength()), static_cast<uint32_t>(m_random()));
    if (cSeen)
        m_runners.push_back({cPatrol, group, runner.Id});
    m_news.push_back(std::string("one of ") + BattleSide::All()[runner.Side].cpName + " runs to " + War::NameOf(acArmy.To) + " to warn them");
    return true;
}

// He has seen them himself, that's enough for the walls
void Patrols::Warn(War& aWar, uint32_t aArmy, size_t aCity) noexcept
{
    const War::Army* pArmy = aWar.Find(aArmy);
    if (!pArmy || pArmy->Is != War::State::kMarch || pArmy->To != aCity || !aWar.TownAt(aCity) || aWar.TownAt(aCity)->Warned >= 0.)
        return;
    m_news.push_back(std::string(War::NameOf(aCity)) + " knows of the army now, somebody came running");
    aWar.Warn(aCity);
}

// Whoever their ruler has sent: there, a look or what's in the barns, and home with it
void Patrols::Errand(War& aWar, Patrol& aPatrol, double aWay, double aLength) noexcept
{
    const auto cRoll = [&] { return std::uniform_real_distribution<double>(0., 1.)(m_random); };
    if (!aPatrol.IsBack)
    {
        if (aWay < aLength - (aPatrol.IsRaid ? kFarms : kDoorstep))
            return;
        if (aPatrol.IsScout)
        {
            // In front of players nobody disappears, they can catch him themselves
            if (!aPatrol.Walk.CountBodies() && cRoll() < m_rules.ScoutLost)
            {
                aPatrol.Walk.Stop();
                return;
            }
            aPatrol.Seen = std::round(aWar.DefendersAt(aPatrol.To) * (1. + m_rules.ScoutWrong * (2. * cRoll() - 1.)));
        }
        else if (aWar.TownAt(aPatrol.To) && aWar.GetRelation(aPatrol.Side, aWar.TownAt(aPatrol.To)->Owner) == War::Relation::kEnemy)
        {
            const uint32_t cMen = aPatrol.Walk.GetAlive();
            const bool cIsStopped = !aPatrol.Walk.CountBodies() && cRoll() < m_rules.RaidStopped;
            if (cIsStopped)
                aPatrol.Walk.SetAlive(cMen - std::min(cMen, m_rules.RaidDies));
            else
                aPatrol.Gold = aWar.Loot(aPatrol.To);
            m_news.push_back(std::to_string(cMen) + " of " + BattleSide::All()[aPatrol.Side].cpName + (cIsStopped ? " were stopped at the farms of " : " have taken " + std::to_string(std::lround(aPatrol.Gold)) + " gold from the farms of ") + War::NameOf(aPatrol.To));
            if (!aPatrol.Walk.IsOn())
                return;
        }
        GoBack(aPatrol);
        return;
    }
    if (aWay < aLength - kDoorstep)
        return;
    if (aPatrol.Seen)
        aWar.Learn(aPatrol.Side, aPatrol.To, *aPatrol.Seen);
    if (aPatrol.IsRaid)
    {
        aWar.GoHome(aPatrol.Side, aPatrol.Walk.GetAlive());
        aWar.GetTreasury().Of(aPatrol.Side).Chest += std::exchange(aPatrol.Gold, 0.);
    }
    aPatrol.Walk.Stop();
    aPatrol.Id = 0; // it's done
}

bool Patrols::SetOut(Patrol& aPatrol, size_t aTo, uint32_t aMen, double aWay, bool aIsBack) noexcept
{
    const BattleRoad *pOut = BattleRoad::Of(aPatrol.City, aTo), *pHome = BattleRoad::Of(aTo, aPatrol.City);
    if (!pOut || !pHome || !aMen)
        return false;
    aPatrol.To = aTo;
    aPatrol.IsBack = aIsBack;
    March::Rules rules = RulesOf(aPatrol);
    rules.PerGroup = std::max({rules.PerGroup, aMen, 1u}); // all of them in one
    aPatrol.Walk.Start(aIsBack ? *pHome : *pOut, rules, aMen, aWay, static_cast<uint32_t>(m_random()));
    return true;
}

void Patrols::Ride(War& aWar, const War::Dispatch& acDispatch) noexcept
{
    const BattleRoad* pRoad = BattleRoad::Of(acDispatch.From, acDispatch.To);
    if (!pRoad)
    {
        aWar.Deliver(acDispatch.Order, true);
        return;
    }
    Patrol& patrol = m_patrols.emplace_back();
    patrol.Id = NewId();
    patrol.Side = acDispatch.Side;
    patrol.City = acDispatch.From;
    patrol.To = acDispatch.To;
    patrol.Brings = acDispatch.Order;
    patrol.Walk.Start(*pRoad, RulesOf(acDispatch.Side, true), 1, 0., static_cast<uint32_t>(m_random()));
    m_news.push_back(std::string("a courier of ") + BattleSide::All()[acDispatch.Side].cpName + " rides from " + War::NameOf(acDispatch.From) + " to " + War::NameOf(acDispatch.To) + " with orders");
}

void Patrols::Round(War& aWar, Patrol& aPatrol, double aWay, double aLength, double aSeconds) noexcept
{
    if (aPatrol.Waits > 0.)
    {
        aPatrol.Waits -= aSeconds;
        return;
    }
    if (!aPatrol.IsBack)
    {
        if (aWay >= aPatrol.Turns)
            GoBack(aPatrol);
        return;
    }
    if (aWay < aLength - kDoorstep)
        return;
    const uint32_t cMen = aPatrol.Walk.GetAlive();
    aPatrol.SeenArmies.clear();
    if (++aPatrol.Laps < kLaps && aWar.HolderOf(aPatrol.City) == aPatrol.Side && SetOut(aPatrol, aPatrol.To, cMen, 0., false))
        return;
    aWar.EndRound(aPatrol.Order, aPatrol.Side, aPatrol.City, cMen);
    aPatrol.Walk.Stop();
    aPatrol.Id = 0; // they are soldiers of that place again
}

void Patrols::Tick(War& aWar, double aSeconds) noexcept
{
    m_hasVillages = false; // patrols of the villages and by the size of a side come with the next step
    for (Wagon& wagon : m_wagons)
        wagon.Over += aSeconds;
    std::erase_if(m_wagons, [](const Wagon& acWagon) { return acWagon.Over > kReported; });
    for (const War::Load& load : aWar.TakeLoads())
        Load(load.From, load.To, load.Side, load.Gold, 0.);
    for (War::Column& column : aWar.TakeColumns())
    {
        const auto cGuards = m_rules.Guards + static_cast<uint32_t>(column.Keys.size() + 3) / 4;
        LeadOff(column.Side, column.From, column.To, std::move(column.Keys), cGuards, 0.);
    }
    // Of a saved world, without anybody around them: they are there
    if (!m_hasBegun)
    {
        for (const Captives::Captive& captive : aWar.GetCaptives().All())
        {
            if (captive.How == Captives::State::kLed && std::none_of(m_patrols.begin(), m_patrols.end(), [&](const Patrol& acPatrol) { return std::find(acPatrol.Captives.begin(), acPatrol.Captives.end(), captive.Key) != acPatrol.Captives.end(); }))
                aWar.GetCaptives().Arrive(captive.Key);
        }
    }
    for (const War::Errand& errand : aWar.TakeErrands())
        SendOut(errand.Side, errand.From, errand.To, errand.Men);
    std::map<uint32_t, uint32_t> groups; // of one order
    for (const War::Round& round : aWar.TakeRounds())
    {
        // Around a place: every group takes another road and turns after a while
        size_t to = round.To;
        const uint32_t cGroup = groups[round.Order]++;
        if (round.To == round.From)
        {
            std::vector<std::pair<double, size_t>> roads;
            for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
            {
                if (const BattleRoad* pRoad = place == round.From ? nullptr : BattleRoad::Of(round.From, place); pRoad && BattleRoad::Of(place, round.From))
                    roads.emplace_back(pRoad->GetLength(), place);
            }
            std::sort(roads.begin(), roads.end());
            to = roads.empty() ? round.To : roads[cGroup % std::min<size_t>(roads.size(), 4)].second;
        }
        Patrol& patrol = m_patrols.emplace_back();
        patrol.Id = NewId();
        patrol.Side = round.Side;
        patrol.City = round.From;
        patrol.Order = round.Order;
        if (!SetOut(patrol, to, round.Men, 0., false))
        {
            aWar.EndRound(round.Order, round.Side, round.From, round.Men);
            m_patrols.pop_back();
            continue;
        }
        const double cLength = BattleRoad::Of(round.From, to)->GetLength();
        patrol.Turns = round.To == round.From ? std::min(m_rules.Around, cLength / 2.) : round.StaysHome && aWar.HolderOf(to) != round.Side ? cLength / 2. : std::max(cLength - (aWar.HolderOf(to) == round.Side ? kDoorstep : kKeepsOff), cLength / 2.);
        patrol.Waits = round.To == round.From ? 0. : cGroup * kApart;
    }
    for (const War::Dispatch& dispatch : aWar.TakeDispatches())
        Ride(aWar, dispatch);
    Meet(aWar);
    for (Patrol& patrol : m_patrols)
    {
        if (!patrol.Walk.IsOn())
        {
            // Only somebody who saw him could kill him
            if (patrol.Brings)
            {
                aWar.Deliver(std::exchange(patrol.Brings, 0u), false);
                patrol.Id = 0;
            }
            Rob(aWar, patrol, std::nullopt);
            continue;
        }
        // Those who hide from the day don't walk the roads then, whatever they are out for (29/12 23:30: vampires attack
        // only at night). Only whoever has something to tell goes on
        if (BattleSide::All()[patrol.Side].IsNocturnal)
            patrol.Walk.Hide(!patrol.Brings && !patrol.Message && !patrol.Army && aWar.IsDaylight());
        const double cLength = patrol.Walk.GetRoad().GetLength(), cWay = patrol.Walk.GetWay();
        patrol.Last = patrol.Walk.GetRoad().At(cWay);
        if (patrol.Brings)
        {
            // Whoever isn't waited for any more can go home
            if (cWay >= cLength - kDoorstep || !aWar.IsRiding(patrol.Brings))
            {
                aWar.Deliver(std::exchange(patrol.Brings, 0u), true);
                patrol.Walk.Stop();
                patrol.Id = 0;
            }
            continue;
        }
        if (!patrol.Captives.empty())
        {
            Guard(aWar, patrol);
            continue;
        }
        if (patrol.Order)
        {
            Round(aWar, patrol, cWay, cLength, aSeconds);
            continue;
        }
        if (patrol.IsScout || patrol.IsRaid)
        {
            Errand(aWar, patrol, cWay, cLength);
            continue;
        }
        if (patrol.Gold > 0.)
        {
            if (cWay >= cLength - kDoorstep)
            {
                // It's for whoever has the city by now
                aWar.GetTreasury().Of(aWar.HolderOf(patrol.City).value_or(patrol.Side)).Chest += patrol.Gold;
                m_wagons.push_back({patrol.Id, patrol.Side, patrol.To, patrol.City, patrol.Gold, patrol.Last, false, 0.});
                patrol.Gold = 0.;
                patrol.Message = 0;
                patrol.Walk.Stop();
                patrol.Id = 0; // nobody misses them
            }
            continue;
        }
        if (patrol.Message)
        {
            if (cWay >= cLength - kDoorstep)
            {
                Message& message = m_messages[patrol.Message];
                // Somebody else may sit there by now
                message.Is = aWar.HolderOf(patrol.City) == patrol.Side ? Outcome::kThere : Outcome::kDead;
                m_news.push_back(std::string("the message number ") + std::to_string(patrol.Message) + " is in " + War::NameOf(patrol.City));
                if (patrol.Army)
                    Warn(aWar, std::exchange(patrol.Army, 0u), patrol.Warns);
                patrol.Walk.Stop();
            }
            continue;
        }
        if (patrol.Army)
        {
            if (cWay < cLength - kDoorstep)
                continue;
            if (const BattleRoad* pNext = patrol.City == patrol.Warns ? nullptr : BattleRoad::Of(patrol.City, patrol.Warns))
            {
                patrol.To = std::exchange(patrol.City, patrol.Warns);
                patrol.Walk.Start(*pNext, RulesOf(patrol.Side, true), 1, 0., patrol.Walk.GetSeed());
                continue;
            }
            Warn(aWar, patrol.Army, patrol.Warns);
            patrol.Army = 0;
            patrol.Walk.Stop();
            patrol.Id = 0; // nobody misses him
            continue;
        }
        if (patrol.Waits > 0.)
        {
            patrol.Waits -= aSeconds;
            if (patrol.Waits <= 0.)
                SetOut(patrol, false, MenFor(aWar, patrol.Side));
        }
        else if (!patrol.IsBack && cWay >= patrol.Turns)
            GoBack(patrol);
        else if (patrol.IsBack && cWay >= cLength - kDoorstep)
        {
            patrol.SeenArmies.clear();
            if (patrol.Walk.CountBodies()) // somebody watches: they turn around at the gate
                SetOut(patrol, false, MenFor(aWar, patrol.Side));
            else
                patrol.Waits = m_rules.Rests;
        }
    }
    // Those who fell are missing for a while. Whoever lost their city goes as soon as nobody sees it
    for (auto it = m_patrols.begin(); it != m_patrols.end();)
    {
        if (!it->Id)
        {
            it = m_patrols.erase(it);
            continue;
        }
        const bool cIsHomeless = !it->IsOnErrand() && (!aWar.TownAt(it->City) || aWar.TownAt(it->City)->Owner != it->Side);
        if (it->Walk.IsOn() && (!cIsHomeless || it->Walk.CountBodies()))
        {
            ++it;
            continue;
        }
        if (it->Order)
        {
            m_news.push_back(std::string("a patrol of ") + BattleSide::All()[it->Side].cpName + " from " + War::NameOf(it->City) + " doesn't come back");
            aWar.EndRound(it->Order, it->Side, it->City, 0);
        }
        else if (it->Message)
        {
            if (Message& message = m_messages[it->Message]; message.Is == Outcome::kRuns)
            {
                message.Is = Outcome::kDead;
                m_news.push_back("whoever had the message number " + std::to_string(it->Message) + " is dead");
            }
        }
        else if (it->IsScout || it->IsRaid)
            m_news.push_back((it->IsScout ? std::string("a scout of ") : std::string("those who were out for gold for ")) + BattleSide::All()[it->Side].cpName + (it->IsScout ? " doesn't come back from " : " don't come back from ") + War::NameOf(it->To));
        else if (it->Army)
            m_news.push_back(std::string("whoever ran to warn ") + War::NameOf(it->Warns) + " is dead");
        else if (!cIsHomeless)
            m_missing[it->City].push_back(m_rules.Back);
        it = m_patrols.erase(it);
    }
    std::vector<size_t> cTowns = aWar.Towns();
    std::erase_if(cTowns, [&](size_t aPlace) { return !m_hasVillages && aPlace >= aWar.GetCities().size(); });
    for (const size_t city : cTowns)
    {
        const uint8_t cOwner = aWar.TownAt(city)->Owner;
        const auto cCount = static_cast<size_t>(std::count_if(m_patrols.begin(), m_patrols.end(), [&](const Patrol& acPatrol) { return acPatrol.City == city && acPatrol.Side == cOwner && !acPatrol.IsOnErrand(); }));
        for (size_t i = cCount + m_missing[city].size(); i < CountFor(city) && m_rules.Men; ++i)
        {
            Patrol& patrol = m_patrols.emplace_back();
            patrol.Id = NewId();
            patrol.Side = cOwner;
            patrol.City = city;
            SetOut(patrol, true, MenFor(aWar, cOwner));
        }
    }
    m_hasBegun = true;
    // One a time, so nobody has to see how a whole group disappears
    for (const size_t city : cTowns)
    {
        const auto cIsTheirs = [&](const Patrol& acPatrol) { return acPatrol.City == city && !acPatrol.IsOnErrand(); };
        const auto it = static_cast<size_t>(std::count_if(m_patrols.begin(), m_patrols.end(), cIsTheirs)) > CountFor(city) ? std::find_if(m_patrols.begin(), m_patrols.end(), [&](const Patrol& acPatrol) { return cIsTheirs(acPatrol) && !acPatrol.Walk.CountBodies(); }) : m_patrols.end();
        if (it != m_patrols.end())
            m_patrols.erase(it);
    }
}

Patrols::Patrol* Patrols::Send(uint32_t aPatrol, uint32_t aGroup, uint32_t aNumber) noexcept
{
    Patrol* pPatrol = Find(aPatrol);
    if (!pPatrol || pPatrol->IsOnErrand() || !pPatrol->Walk.IsOn() || !aNumber || m_messages.count(aNumber))
        return nullptr;
    const auto cHere = pPatrol->Walk.GetRoad().At(pPatrol->Walk.GetWay());
    const BattleRoad* pHome = BattleRoad::Of(pPatrol->To, pPatrol->City);
    if (!pHome || !pPatrol->Walk.Leave(aGroup))
        return nullptr;
    Patrol& courier = m_patrols.emplace_back();
    courier.Id = NewId();
    courier.Side = pPatrol->Side;
    courier.City = pPatrol->City;
    courier.To = pPatrol->To;
    courier.IsBack = true;
    courier.Message = aNumber;
    courier.Walk.Start(*pHome, RulesOf(courier.Side, true), 1, pHome->Find(cHere.X, cHere.Y, 0., pHome->GetLength()), static_cast<uint32_t>(m_random()));
    m_messages[aNumber] = {courier.City, courier.Side, Outcome::kRuns, courier.Id};
    while (m_messages.size() > kMostMessages)
    {
        const auto it = std::find_if(m_messages.begin(), m_messages.end(), [](const auto& acEntry) { return acEntry.second.Is != Outcome::kRuns; });
        if (it == m_messages.end())
            break;
        m_messages.erase(it);
    }
    m_news.push_back(std::string("one of ") + BattleSide::All()[courier.Side].cpName + " runs to " + War::NameOf(courier.City) + " with the message number " + std::to_string(aNumber));
    return &courier;
}

double Patrols::TimeOf(const Message& acMessage) const noexcept
{
    const Patrol* pCourier = acMessage.Is == Outcome::kRuns ? Find(acMessage.PatrolId) : nullptr;
    if (!pCourier || !pCourier->Walk.IsOn())
        return 0.;
    return std::max(0., pCourier->Walk.GetRoad().GetLength() - kDoorstep - pCourier->Walk.GetWay()) / std::max(m_rules.Road.Pace * m_rules.Courier, 1.);
}

double Patrols::TimeOf(const Patrol& acPatrol) const noexcept
{
    return acPatrol.Walk.IsOn() ? std::max(0., acPatrol.Walk.GetRoad().GetLength() - kDoorstep - acPatrol.Walk.GetWay()) / std::max(m_rules.Road.Pace, 1.) : 0.;
}

std::string Patrols::Write() const noexcept
{
    std::ostringstream text;
    text << "# message: its number, who has it, their city, where they were, and how it is (0 on the way, with how far they are, 1 there, 2 lost)\n";
    for (const auto& [number, message] : m_messages)
    {
        const Patrol* pCourier = Find(message.PatrolId);
        text << "message " << number << ' ' << BattleSide::All()[message.Side].cpKey << ' ' << message.City << ' ' << (pCourier ? pCourier->To : 0) << ' ' << static_cast<int>(message.Is) << ' ' << static_cast<int64_t>(pCourier && pCourier->Walk.IsOn() ? pCourier->Walk.GetWay() : 0.) << '\n';
    }
    text << "# runner: whoever runs to warn a city, which one, the ends of the road, how far they are, and the army\n";
    for (const Patrol& patrol : m_patrols)
    {
        if (patrol.Army && !patrol.Message && patrol.Walk.IsOn())
            text << "runner " << BattleSide::All()[patrol.Side].cpKey << ' ' << patrol.Warns << ' ' << patrol.To << ' ' << patrol.City << ' ' << std::llround(patrol.Walk.GetWay()) << ' ' << patrol.Army << '\n';
    }
    text << "# wagon: taxes on the road, whose they are, from which city, to which one, how much gold, how far they are\n";
    for (const Patrol& patrol : m_patrols)
    {
        if (patrol.Gold > 0. && !patrol.IsRaid && patrol.Walk.IsOn())
            text << "wagon " << BattleSide::All()[patrol.Side].cpKey << ' ' << patrol.To << ' ' << patrol.City << ' ' << std::llround(patrol.Gold) << ' ' << std::llround(patrol.Walk.GetWay()) << '\n';
    }
    text << "# led: captives on the road, whose guards, how many of those, from where, where to, how far they are, and who they are\n";
    for (const Patrol& patrol : m_patrols)
    {
        if (patrol.Captives.empty() || !patrol.Walk.IsOn())
            continue;
        text << "led " << BattleSide::All()[patrol.Side].cpKey << ' ' << patrol.CountGuards() << ' ' << patrol.To << ' ' << patrol.City << ' ' << std::llround(patrol.Walk.GetWay());
        for (const std::string& key : patrol.Captives)
            text << ' ' << key;
        text << '\n';
    }
    text << "# errand: whom their ruler has sent (0 a scout, or how many), whose they are, from where, where to, whether they're on the way home, how far, the gold they have, and what the scout has seen\n";
    for (const Patrol& patrol : m_patrols)
    {
        if ((patrol.IsScout || patrol.IsRaid) && patrol.Walk.IsOn())
            text << "errand " << (patrol.IsRaid ? patrol.Walk.GetAlive() : 0) << ' ' << BattleSide::All()[patrol.Side].cpKey << ' ' << patrol.City << ' ' << patrol.To << ' ' << (patrol.IsBack ? 1 : 0) << ' ' << std::llround(patrol.Walk.GetWay()) << ' ' << std::llround(patrol.Gold) << ' '
                 << std::llround(patrol.Seen.value_or(-1.)) << '\n';
    }
    text << "# round: those who were told to patrol, how many, whose they are, from where, where to, whether they're on the way home, how far, where they turn, how often they have been there\n";
    for (const Patrol& patrol : m_patrols)
    {
        if (patrol.Order && patrol.Walk.IsOn())
            text << "round " << patrol.Walk.GetAlive() << ' ' << BattleSide::All()[patrol.Side].cpKey << ' ' << patrol.City << ' ' << patrol.To << ' ' << (patrol.IsBack ? 1 : 0) << ' ' << std::llround(patrol.Walk.GetWay()) << ' ' << std::llround(patrol.Turns) << ' ' << patrol.Laps << '\n';
    }
    return text.str();
}

void Patrols::Read(const std::string& acText) noexcept
{
    std::istringstream lines(acText);
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream fields(line);
        std::string word, side;
        uint32_t number = 0;
        size_t city = 0, to = 0;
        int is = 0;
        double way = 0., gold = 0.;
        if (line.starts_with("wagon ") && fields >> word >> side >> city >> to >> gold >> way && BattleSide::Find(side) < BattleSide::All().size() && city < BattleGround::All().size() && to < BattleGround::All().size() && way >= 0. && gold < 1e7)
        {
            Load(city, to, static_cast<uint8_t>(BattleSide::Find(side)), gold, way);
            continue;
        }
        if (line.starts_with("led "))
        {
            std::vector<std::string> keys;
            if (fields >> word >> side >> number >> city >> to >> way && BattleSide::Find(side) < BattleSide::All().size() && city < BattleRoad::kPlaces && to < BattleRoad::kPlaces && number <= 20 && way >= 0.)
            {
                for (std::string key; keys.size() < 12 && fields >> key;)
                    keys.push_back(key);
                LeadOff(static_cast<uint8_t>(BattleSide::Find(side)), city, to, std::move(keys), number, way);
            }
            continue;
        }
        if (size_t warns = 0; line.starts_with("runner ") && fields >> word >> side >> warns >> to >> city >> way >> number && BattleSide::Find(side) < BattleSide::All().size() && warns < BattleRoad::kPlaces && city < BattleRoad::kPlaces && to < BattleRoad::kPlaces && way >= 0.)
        {
            if (const BattleRoad* pRoad = BattleRoad::Of(to, city))
            {
                Patrol& runner = m_patrols.emplace_back();
                runner.Id = NewId();
                runner.Side = static_cast<uint8_t>(BattleSide::Find(side));
                runner.City = city;
                runner.To = to;
                runner.IsBack = true;
                runner.Army = number;
                runner.Warns = warns;
                runner.Walk.Start(*pRoad, RulesOf(runner.Side, true), 1, way, static_cast<uint32_t>(m_random()));
            }
            continue;
        }
        if (line.starts_with("runner "))
            continue;
        if (double seen = -1.; line.starts_with("errand "))
        {
            if (fields >> word >> number >> side >> city >> to >> is >> way >> gold >> seen && BattleSide::Find(side) < BattleSide::All().size() && city < BattleRoad::kPlaces && to < BattleRoad::kPlaces && number <= 100 && way >= 0. && gold >= 0. && gold < 1e7)
            {
                const size_t cBefore = m_patrols.size();
                SendOut(static_cast<uint8_t>(BattleSide::Find(side)), city, to, number);
                m_news.clear();
                if (m_patrols.size() == cBefore)
                    continue;
                Patrol& patrol = m_patrols.back();
                patrol.IsBack = is != 0;
                patrol.Gold = gold;
                if (seen >= 0.)
                    patrol.Seen = seen;
                patrol.Walk.Start(patrol.IsBack ? *BattleRoad::Of(to, city) : *BattleRoad::Of(city, to), RulesOf(patrol), std::max(number, 1u), way, static_cast<uint32_t>(m_random()));
            }
            continue;
        }
        if (line.starts_with("round "))
        {
            double turns = 0.;
            uint32_t laps = 0;
            if (fields >> word >> number >> side >> city >> to >> is >> way >> turns >> laps && BattleSide::Find(side) < BattleSide::All().size() && city < BattleRoad::kPlaces && to < BattleRoad::kPlaces && number && number <= 100 && way >= 0.)
            {
                Patrol& patrol = m_patrols.emplace_back();
                patrol.Id = NewId();
                patrol.Side = static_cast<uint8_t>(BattleSide::Find(side));
                patrol.City = city;
                patrol.Order = ~0u; // nobody remembers who said so
                patrol.Laps = laps;
                patrol.Turns = turns;
                if (!SetOut(patrol, to, number, way, is != 0))
                    m_patrols.pop_back();
            }
            continue;
        }
        if (!(fields >> word) || word != "message" || !(fields >> number >> side >> city >> to >> is >> way))
            continue;
        const size_t cSide = BattleSide::Find(side);
        const BattleRoad* pRoad = city < BattleGround::All().size() && to < BattleRoad::kPlaces ? BattleRoad::Of(to, city) : nullptr;
        if (cSide >= BattleSide::All().size() || city >= BattleGround::All().size() || is < 0 || is > 2)
            continue;
        Message& message = m_messages[number] = {city, static_cast<uint8_t>(cSide), static_cast<Outcome>(is), 0};
        if (message.Is != Outcome::kRuns)
            continue;
        if (!pRoad)
        {
            message.Is = Outcome::kDead;
            continue;
        }
        Patrol& courier = m_patrols.emplace_back();
        courier.Id = message.PatrolId = NewId();
        courier.Side = message.Side;
        courier.City = city;
        courier.To = to;
        courier.IsBack = true;
        courier.Message = number;
        courier.Walk.Start(*pRoad, RulesOf(courier.Side, true), 1, way, static_cast<uint32_t>(m_random()));
    }
}
