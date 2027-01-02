#include "Patrols.h"
#include "WarMix.h"
#include "Chains.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace
{
constexpr double kDoorstep = 4000.;   // of their city: they're home
constexpr double kFinds = 900.;       // so close to men who are out a courier has them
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

void Patrols::SendOut(uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aMen, bool aIsForKey, double aPast) noexcept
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
    patrol.IsForKey = aMen && aIsForKey;
    patrol.Walk.Start(*pRoad, RulesOf(patrol), std::max(aMen, 1u), aPast * pRoad->GetLength(), static_cast<uint32_t>(m_random()));
    m_news.push_back((aMen ? std::to_string(aMen) + " of " : std::string("a scout of ")) + BattleSide::All()[aSide].cpName + (patrol.IsForKey ? " are after the guard with the key of the slaves at " : aMen ? " are out for gold at " : " is on the way to ") + War::NameOf(aTo));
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

March::Rules Patrols::RulesOf(uint8_t aSide, bool aIsCourier, bool aRides) const noexcept
{
    March::Rules rules = m_rules.Road;
    rules.PerGroup = std::max(m_rules.Men, 1u);
    rules.Riders = aRides ? rules.PerGroup : 0;
    rules.HasMages = BattleSide::All()[aSide].HasMages;
    rules.Mix = WarMix::Usual(aSide);
    rules.Doorstep = 1000.; // they walk to and fro, the end of the road is none for them
    rules.Pace *= aIsCourier ? m_rules.Courier : 1.;
    return rules;
}

March::Rules Patrols::RulesOf(const Patrol& acPatrol) const noexcept
{
    March::Rules rules = RulesOf(acPatrol.Side, false);
    if (!WarMix::IsEmpty(acPatrol.Mix))
        rules.Mix = acPatrol.Mix;
    if (acPatrol.IsScout)
        rules.Pace = std::max(rules.Pace * m_rules.Scout, War::kRunsAt); // a spy runs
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

// The men at a checkpoint look at everybody who comes by, who only says that he's a trader. Couriers they leave be (31/12/2026). The more
// of them stand there the fewer get past, and more do in the dark. Everybody gets one look from each of them, and rides on when they
// found nothing. In front of players their games do that
void Patrols::CheckPassers(War& aWar) noexcept
{
    constexpr double kLooks = 900.; // so close he goes past them
    std::vector<War::Check> checks;
    for (const Patrol& guard : m_patrols)
    {
        if (!guard.Walk.IsOn() || !guard.Squad || !guard.Stands || guard.Walk.AreHiding())
            continue;
        const auto cHere = guard.Walk.GetRoad().At(guard.Walk.GetWay());
        checks.push_back({guard.Id, guard.Side, cHere.X, cHere.Y, War::CatchesAt(guard.CountGuards(), !aWar.IsDaylight()), guard.Walk.CountBodies() != 0});
    }
    if (checks.empty())
        return;
    aWar.CheckSpies(checks, kLooks);
}

// Thieves look for couriers and spies on the roads, and keep away from many soldiers
void Patrols::HuntRiders(War& aWar) noexcept
{
    const auto& thieves = aWar.GetThieves();
    if (std::none_of(thieves.begin(), thieves.end(), [](const War::Thief& acThief) { return acThief.Hunts; }))
        return;
    std::vector<War::Traveller> couriers, soldiers;
    for (const Patrol& patrol : m_patrols)
    {
        if (!patrol.Walk.IsOn() || patrol.Walk.AreHiding() || (patrol.Waits > 0. && !patrol.Stands))
            continue;
        const auto cHere = patrol.Walk.GetRoad().At(patrol.Walk.GetWay());
        (IsCourier(patrol) ? couriers : soldiers).push_back({patrol.Id, patrol.CountGuards(), patrol.Side, cHere.X, cHere.Y, patrol.Walk.CountBodies() != 0});
    }
    for (const auto& [id, side] : aWar.HuntOnRoads(couriers, soldiers))
        CourierKilled(aWar, id, side);
}

bool Patrols::CourierKilled(War& aWar, uint32_t aId, std::optional<uint8_t> aBy) noexcept
{
    Patrol* pRider = Find(aId);
    if (!pRider || !IsCourier(*pRider) || !pRider->Walk.IsOn())
        return false;
    pRider->Last = pRider->Walk.GetRoad().At(pRider->Walk.GetWay());
    if (aBy)
        CaughtBy(pRider->Message, *aBy);
    if (pRider->Brings)
    {
        if (aBy)
            aWar.Intercept(pRider->Brings, *aBy);
        aWar.Deliver(std::exchange(pRider->Brings, 0u), false);
        pRider->Id = 0;
    }
    pRider->Walk.Stop();
    return true;
}

// Enemies fight it out where nobody sees them, in front of players their games do that
void Patrols::Meet(War& aWar) noexcept
{
    const auto cAt = [](const March& acWalk) { return acWalk.GetRoad().At(acWalk.GetWay()); };
    // Somebody on a horse gets away more often than not. He tries it once with each of them
    const auto cEscapes = [&](Patrol& aRider, const std::string& acFrom) {
        if (aRider.Message < kRiders)
            return false;
        const auto [it, isNew] = aRider.SeenArmies.emplace("fled " + acFrom, false);
        if (isNew)
            it->second = std::uniform_real_distribution<double>(0., 1.)(m_random) < m_rules.Escapes;
        return it->second;
    };
    for (auto one = m_patrols.begin(); one != m_patrols.end(); ++one)
    {
        if (!one->Walk.IsOn() || one->Waits > 0. || one->IsScout || one->Brings || one->Walk.AreHiding()) // he keeps away from everybody
            continue;
        const auto cHere = cAt(one->Walk);
        for (auto other = std::next(one); other != m_patrols.end(); ++other)
        {
            if (!other->Walk.IsOn() || other->Waits > 0. || other->IsScout || other->Brings || other->Walk.AreHiding() || aWar.GetRelation(one->Side, other->Side) != War::Relation::kEnemy || aWar.HasTruce(one->Side, other->Side) || one->Walk.CountBodies() || other->Walk.CountBodies() || (Flat(cHere, cAt(other->Walk)) > kMeets && !aWar.AreAtOneOutpost(one->Squad, other->Squad)))
                continue;
            const auto cHasPaid = [&](const Patrol& acCart, uint8_t aSeller) {
                const auto* pCaptive = acCart.Captives.empty() ? nullptr : aWar.GetCaptives().Find(acCart.Captives.front());
                return pCaptive && pCaptive->Before == aSeller && pCaptive->Paid > 0.;
            };
            if (cHasPaid(*one, other->Side) || cHasPaid(*other, one->Side))
                continue;
            if (IsCourier(*one) || IsCourier(*other) || cEscapes(*one, std::to_string(other->Id)) || cEscapes(*other, std::to_string(one->Id)))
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
            CaughtBy(loser.Message, winner.Side);
            loser.Walk.Stop();
            Rob(aWar, loser, winner.Side);
            m_news.push_back(std::string("a patrol of ") + BattleSide::All()[loser.Side].cpName + " was killed by one of " + BattleSide::All()[winner.Side].cpName);
            if (!one->Walk.IsOn())
                break;
        }
        for (const War::Army& army : aWar.GetArmies())
        {
            if (!one->Walk.IsOn() || army.Is != War::State::kMarch || army.Waits > 0. || !army.Walk.IsOn() || aWar.GetRelation(one->Side, army.Side) == War::Relation::kAlly || one->Side == army.Side)
                continue;
            const Battle::Spot cSpot{cHere.X, cHere.Y, cHere.Z};
            if (army.Walk.AreHiding()) // nobody knows of them, until they jump out of their cave at somebody who walks by
            {
                if (one->Army == army.Id || IsCourier(*one) || !aWar.Ambushes(army) || !aWar.MayAmbush(army.Side, one->Side) || (!army.Walk.IsNear(cSpot, kNearSpots) && !War::IsByCaveFoot(army, cSpot.X, cSpot.Y, kNearSpots)) ||
                    one->CountGuards() > 2 * army.Walk.GetAlive() || cEscapes(*one, std::to_string(army.Id)))
                    continue;
                if (one->Walk.CountBodies()) // somebody sees them: they fight it out there
                {
                    if (War::Army* pArmy = aWar.Find(army.Id))
                        aWar.Spring(*pArmy);
                    continue;
                }
                CaughtBy(one->Message, army.Side);
                m_news.push_back(std::string("a patrol of ") + BattleSide::All()[one->Side].cpName + " ran into an ambush at " + aWar.CaveOf(army)->cpName + " and was killed");
                one->Walk.Stop();
                Rob(aWar, *one, army.Side);
                continue;
            }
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
            if (one->Army != army.Id && !IsCourier(*one) && aWar.GetRelation(one->Side, army.Side) == War::Relation::kEnemy && !one->Walk.CountBodies() && !army.Walk.CountBodies() && army.Walk.IsNear(cSpot, kNearSpots) && !cEscapes(*one, std::to_string(army.Id)))
            {
                CaughtBy(one->Message, army.Side);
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

std::vector<uint32_t> Patrols::AtKeys() const noexcept
{
    std::vector<uint32_t> all;
    for (const Patrol& patrol : m_patrols)
    {
        if (patrol.IsForKey && !patrol.IsBack && patrol.KeyFor >= 0. && patrol.Walk.IsOn())
            all.push_back(patrol.Id);
    }
    return all;
}

void Patrols::SetKeyGuard(uint32_t aId, std::optional<bool> aIsAlive) noexcept
{
    for (Patrol& patrol : m_patrols)
    {
        if (patrol.Id == aId)
            patrol.KeyGuard = aIsAlive;
    }
}

// The slaves of a city dig outside its walls, one of their guards has the key. Where nobody looks the dice say how it ends.
// In front of players they have to kill him, and he doesn't stand there alone
bool Patrols::GoForKey(War& aWar, Patrol& aPatrol, double aWay, double aLength, double aSeconds) noexcept
{
    constexpr double kGoesFor = 180.;   // seconds, then the guards of the city are there
    constexpr float kFromRoad = 4500.f; // so far they leave their road
    const Chains::Patch& patch = Chains::PatchOf(aPatrol.To);
    float off = 0.f;
    const double cPost = aPatrol.Walk.GetRoad().Find(patch.GuardX, patch.GuardY, 0., aLength, &off);
    if (aWay < (off < kFromRoad ? std::min(cPost - 200., aLength - kDoorstep / 4.) : aLength - kFarms))
        return false;
    const std::string cWho = std::to_string(aPatrol.Walk.GetAlive()) + " of " + BattleSide::All()[aPatrol.Side].cpName;
    const auto cEnds = [&](const std::string& acNews) {
        m_news.push_back(cWho + acNews + War::NameOf(aPatrol.To));
        aPatrol.Walk.Halt(false);
        aPatrol.KeyFor = -1.;
        return true;
    };
    const auto cHolder = aWar.HolderOf(aPatrol.To);
    if (!patch.IsSet() || !cHolder || *cHolder == aPatrol.Side || aWar.GetRelation(aPatrol.Side, *cHolder) != War::Relation::kEnemy)
        return cEnds(" don't need the key any more at ");
    if (aWar.GetClock() < Chains::kStarts && aWar.GetClock() > Chains::kStarts - 3.) // early in the morning they wait for them
    {
        aPatrol.Walk.Halt(true);
        return false;
    }
    if (!Chains::IsWorkHour(static_cast<float>(aWar.GetClock())))
        return cEnds(" came too late, the slaves are back in the jail of ");
    if (aPatrol.KeyFor < 0.)
    {
        aPatrol.KeyFor = kGoesFor;
        aPatrol.KeyGuard.reset();
        aPatrol.Walk.Halt(true);
        return false;
    }
    aPatrol.KeyFor -= aSeconds;
    const bool cIsSeen = off < kFromRoad && aPatrol.Walk.CountBodies() && aPatrol.KeyGuard;
    if (cIsSeen && *aPatrol.KeyGuard)
        return aPatrol.KeyFor > 0. ? false : cEnds(" had to go without the key of ");
    // A body needs a moment until it's there
    if (!cIsSeen && aPatrol.KeyFor > kGoesFor - (aPatrol.Walk.CountBodies() ? 30. : 3.))
        return false;
    if (!cIsSeen && std::uniform_real_distribution<double>(0., 1.)(m_random) < m_rules.RaidStopped)
    {
        const uint32_t cMen = aPatrol.Walk.GetAlive();
        if (!aPatrol.Walk.CountBodies())
            aPatrol.Walk.SetAlive(cMen - std::min(cMen, m_rules.RaidDies));
        return cEnds(" were beaten off by the guards of the slaves at ");
    }
    const bool cKeeps = aWar.KeepsSlaves(aPatrol.Side);
    const uint32_t cCount = aWar.KeyTaken(aPatrol.To, aPatrol.Side, cKeeps);
    return cEnds(cCount ? " have the key: " + std::to_string(cCount) + (cKeeps ? " slaves go with them from " : cCount == 1 ? " slave is free at " : " slaves are free at ") : std::string(" found nobody in chains at "));
}

// Whoever their ruler has sent: there, a look or what's in the barns, and home with it
void Patrols::Errand(War& aWar, Patrol& aPatrol, double aWay, double aLength, double aSeconds) noexcept
{
    const auto cRoll = [&] { return std::uniform_real_distribution<double>(0., 1.)(m_random); };
    if (!aPatrol.IsBack)
    {
        if (!aPatrol.IsForKey && aWay < aLength - (aPatrol.IsRaid ? kFarms : kDoorstep))
            return;
        if (aPatrol.IsForKey)
        {
            if (GoForKey(aWar, aPatrol, aWay, aLength, aSeconds) && aPatrol.Walk.IsOn())
                GoBack(aPatrol);
            return;
        }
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
    patrol.Seeks = acDispatch.Army;
    patrol.Walk.Start(*pRoad, RulesOf(acDispatch.Side, true, true), 1, acDispatch.Way, static_cast<uint32_t>(m_random()));
    m_news.push_back(std::string("a courier of ") + BattleSide::All()[acDispatch.Side].cpName + " rides from " + War::NameOf(acDispatch.From) + (acDispatch.Army ? " after their men on the road to " : " to ") + War::NameOf(acDispatch.To) + " with orders");
}

void Patrols::Round(War& aWar, Patrol& aPatrol, double aWay, double aLength, double aSeconds) noexcept
{
    if (aPatrol.Waits > 0.)
    {
        aPatrol.Waits -= aSeconds;
        return;
    }
    const bool cIsRung = aWar.IsRung(aPatrol.City); // the bell of their place: home, and no more rounds
    if (!aPatrol.IsBack)
    {
        if (aWay >= aPatrol.Turns || cIsRung)
            GoBack(aPatrol);
        return;
    }
    if (aWay < aLength - kDoorstep)
        return;
    const uint32_t cMen = aPatrol.Walk.GetAlive();
    aPatrol.SeenArmies.clear();
    if (!cIsRung && ++aPatrol.Laps < kLaps && aWar.HolderOf(aPatrol.City) == aPatrol.Side && SetOut(aPatrol, aPatrol.To, cMen, 0., false))
        return;
    aWar.EndRound(aPatrol.Order, aPatrol.Side, aPatrol.City, cMen);
    aPatrol.Walk.Stop();
    aPatrol.Id = 0; // they are soldiers of that place again
}

// What they walk to, one after the other, until they are home again
static std::vector<War::Route::Stop> CycleOf(const Patrols::Patrol& acPatrol) noexcept
{
    std::vector<War::Route::Stop> all = acPatrol.Path;
    if (!acPatrol.IsLoop)
    {
        for (size_t i = acPatrol.Path.size(); i-- > 1;)
            all.push_back(acPatrol.Path[i - 1]);
    }
    all.push_back({acPatrol.Home, acPatrol.Home, 0.});
    return all;
}

bool Patrols::Head(War& aWar, Patrol& aPatrol, uint32_t aMen) noexcept
{
    constexpr double kStopRests = 20.; // seconds at every stop
    if (const BattleRoad* pDown = aPatrol.Spur && !aPatrol.IsDown ? BattleRoad::Spur(aPatrol.Spur - 1, true) : nullptr)
    {
        // First down to the road again
        aPatrol.IsDown = true;
        aPatrol.Walk.Start(*pDown, RulesOf(aPatrol), aMen, 0., aPatrol.Walk.GetSeed());
        aPatrol.Turns = pDown->GetLength() - 40.;
        aPatrol.Waits = kStopRests;
        return true;
    }
    const auto cycle = CycleOf(aPatrol);
    // Stops they're at already don't take a step
    for (size_t tries = 0; tries < cycle.size() + 2; ++tries)
    {
        if (!aPatrol.Reverse && aPatrol.Step >= cycle.size())
            return false; // home
        const War::Route::Stop cStop = aPatrol.Reverse ? (aPatrol.Step == 0 ? cycle.back() : cycle[aPatrol.Step - 1]) : cycle[aPatrol.Step];
        const bool cIsPlace = cStop.Place == cStop.To;
        aPatrol.Detours = aPatrol.GoesMid = false;
        if (aPatrol.MidRoad)
        {
            // Between City and To, with To ahead of them, or City when they were on the way back
            const size_t cAhead = aPatrol.IsBack ? aPatrol.City : aPatrol.To, cBehind = aPatrol.IsBack ? aPatrol.To : aPatrol.City;
            const BattleRoad& road = aPatrol.Walk.GetRoad();
            aPatrol.MidRoad = false;
            if (cIsPlace && cStop.Place == cBehind && cAhead != cBehind)
            {
                const BattleRoad* pBack = BattleRoad::Of(cAhead, cBehind);
                if (!pBack)
                    return false;
                const auto cHere = road.At(aPatrol.Walk.GetWay());
                aPatrol.IsBack = !aPatrol.IsBack;
                aPatrol.Walk.Start(*pBack, RulesOf(aPatrol), aMen, pBack->Find(cHere.X, cHere.Y, 0., pBack->GetLength()), aPatrol.Walk.GetSeed());
                aPatrol.Turns = pBack->GetLength() - (aWar.HolderOf(cBehind) == aPatrol.Side ? kDoorstep : kKeepsOff);
            }
            else
            {
                // On to the end of this road, whatever comes then
                aPatrol.Turns = road.GetLength() - (aWar.HolderOf(cAhead) == aPatrol.Side ? kDoorstep : kKeepsOff);
                aPatrol.Detours = !(cIsPlace && cStop.Place == cAhead);
            }
            aPatrol.Waits = kStopRests;
            return true;
        }
        const size_t cHere = aPatrol.City;
        size_t to = cStop.Place;
        double part = 1.;
        if (!cIsPlace)
        {
            if (cHere == cStop.Place)
                to = cStop.To, part = cStop.Part;
            else if (cHere == cStop.To)
                to = cStop.Place, part = 1. - cStop.Part;
            else
                aPatrol.Detours = true; // to one end of that road first
        }
        // Once around it, whatever comes first of its two ends
        if (const BattleRoad* pAround = cIsPlace && cStop.Part >= 1. && to == cHere && !aPatrol.Reverse ? BattleRoad::Around(cHere) : nullptr)
        {
            aPatrol.Walk.Start(*pAround, RulesOf(aPatrol), aMen, 0., static_cast<uint32_t>(m_random()));
            aPatrol.To = aPatrol.City;
            aPatrol.IsBack = false;
            aPatrol.Turns = pAround->GetLength() - 100.;
            aPatrol.Waits = kStopRests;
            return true;
        }
        if (to == cHere)
        {
            // They stand there
            if (aPatrol.Reverse)
            {
                if (aPatrol.Step == 0)
                    return false;
                --aPatrol.Step;
            }
            else
                ++aPatrol.Step;
            continue;
        }
        // Those who are out already go on where the two roads part, and not from the middle of the place
        double from = 0.;
        if (const BattleRoad* pNext = aPatrol.Squad && aPatrol.Walk.IsOn() ? BattleRoad::Of(cHere, to) : nullptr)
        {
            const auto cAt = aPatrol.Walk.GetRoad().At(aPatrol.Walk.GetWay());
            from = pNext->Find(cAt.X, cAt.Y, 0., std::min(pNext->GetLength() / 2., 9000.));
        }
        if (!SetOut(aPatrol, to, aMen, from, false))
            return false;
        const double cLength = aPatrol.Walk.GetRoad().GetLength();
        aPatrol.GoesMid = !cIsPlace && !aPatrol.Detours;
        aPatrol.Turns = aPatrol.GoesMid ? part * cLength : std::max(cLength - (aWar.HolderOf(to) == aPatrol.Side ? kDoorstep : kKeepsOff), cLength / 2.);
        aPatrol.Waits = kStopRests;
        return true;
    }
    return false;
}

bool Patrols::Obey(War& aWar, Patrol& aPatrol, uint32_t aMen, double aWay, bool aIsHome) noexcept
{
    const War::Route* pRoute = aWar.RouteOf(aPatrol.Route);
    if ((!pRoute && !aIsHome) || !aMen || (aIsHome && aPatrol.City == aPatrol.To) || aPatrol.City >= BattleRoad::kPlaces || aPatrol.To >= BattleRoad::kPlaces)
        return false;
    const BattleRoad& road = aPatrol.Walk.GetRoad();
    const auto cHere = road.At(aWay);
    const bool cIsOnRoad = aPatrol.City != aPatrol.To;
    const size_t cAhead = aPatrol.IsBack ? aPatrol.City : aPatrol.To, cBehind = aPatrol.IsBack ? aPatrol.To : aPatrol.City;
    const BattleRoad* pBack = cIsOnRoad ? BattleRoad::Of(cAhead, cBehind) : nullptr;
    const double cBack = pBack ? pBack->Find(cHere.X, cHere.Y, 0., pBack->GetLength()) : 0.;
    // On to the end of this road and from there, or back
    War::Route best{};
    double least = 1e18;
    bool turns = false;
    for (const bool cTurns : {false, true})
    {
        War::Route plan{};
        if (aIsHome)
            plan.Stops.push_back({aPatrol.Home, aPatrol.Home});
        else if (cTurns ? !pBack || !aWar.Redirect(aPatrol.Squad, cBehind, plan) : !aWar.Redirect(aPatrol.Squad, cAhead, plan))
            continue;
        if ((cTurns && !pBack) || plan.Stops.empty() || (aIsHome && (cTurns ? cBehind : cAhead) != aPatrol.Home && !BattleRoad::Of(cTurns ? cBehind : cAhead, aPatrol.Home)))
            continue;
        double way = cTurns ? pBack->GetLength() - cBack : cIsOnRoad ? road.GetLength() - aWay : 0.;
        size_t at = cTurns ? cBehind : cAhead;
        // Where they want to is on this very road: no need to go to its end first
        const War::Route::Stop& first = plan.Stops.front();
        const BattleRoad* pFirst = first.Place == first.To ? nullptr : BattleRoad::Of(first.Place, first.To);
        const BattleRoad* pThis = cTurns ? pBack : &road;
        if (pFirst && cIsOnRoad)
        {
            const auto cSpot = pFirst->At(first.Part * pFirst->GetLength());
            float off = 0.f;
            const double cThere = pThis->Find(cSpot.X, cSpot.Y, cTurns ? cBack : aWay, pThis->GetLength(), &off);
            if (off < 250.f && cThere - (cTurns ? cBack : aWay) < least)
            {
                // The stop as this road has it
                War::Route::Stop stop = first;
                const BattleRoad* pOut = BattleRoad::Of(aPatrol.City, aPatrol.To);
                stop.Place = aPatrol.City, stop.To = aPatrol.To;
                stop.Part = pOut ? pOut->Find(cSpot.X, cSpot.Y, 0., pOut->GetLength()) / pOut->GetLength() : 0.5;
                plan.Stops.front() = stop;
                least = cThere - (cTurns ? cBack : aWay), turns = cTurns;
                best = std::move(plan);
                best.Seconds = cThere; // so far along the road they are on then
                continue;
            }
        }
        for (const War::Route::Stop& stop : plan.Stops)
        {
            const BattleRoad* pOn = BattleRoad::Of(stop.Place, stop.To);
            const BattleRoad* pTo = at == stop.Place ? nullptr : BattleRoad::Of(at, stop.Place);
            way += (pTo ? pTo->GetLength() : 0.) + (stop.Place == stop.To || !pOn ? 0. : stop.Part * pOn->GetLength());
            at = stop.Place;
        }
        if (way < least)
            least = way, turns = cTurns, best = std::move(plan), best.Seconds = -1.;
    }
    if (least >= 1e18)
        return false;
    if (!aIsHome)
        aWar.SetStops(aPatrol.Route, best.Stops, best.IsRound);
    aPatrol.Path = best.Stops;
    aPatrol.IsLoop = best.IsRound;
    aPatrol.Version = pRoute ? pRoute->Version : aPatrol.Version;
    aPatrol.Step = 0;
    aPatrol.Reverse = aPatrol.MidRoad = false;
    aPatrol.Stands = false;
    aPatrol.Waits = 0.;
    aPatrol.Walk.Halt(false);
    if (!cIsOnRoad)
    {
        // At a place, or on the way around it: so long until they are where their road begins
        if (!Head(aWar, aPatrol, aMen))
            return false;
        const auto cStart = aPatrol.Walk.GetRoad().At(aPatrol.Walk.GetWay());
        aPatrol.Waits = std::min<double>(std::hypot(cStart.X - cHere.X, cStart.Y - cHere.Y), 20000.) / std::max(RulesOf(aPatrol).Pace, 1.);
        return true;
    }
    if (turns)
    {
        aPatrol.IsBack = !aPatrol.IsBack;
        aPatrol.Walk.Start(*pBack, RulesOf(aPatrol), aMen, cBack, aPatrol.Walk.GetSeed());
    }
    const size_t cEnd = turns ? cBehind : cAhead;
    aPatrol.GoesMid = best.Seconds >= 0.;
    aPatrol.Detours = !aPatrol.GoesMid && !(best.Stops.front().Place == cEnd && best.Stops.front().To == cEnd);
    aPatrol.Turns = aPatrol.GoesMid ? best.Seconds : aPatrol.Walk.GetRoad().GetLength() - (aWar.HolderOf(cEnd) == aPatrol.Side ? kDoorstep : kKeepsOff);
    return true;
}

void Patrols::Routed(War& aWar, Patrol& aPatrol, double aWay, double aSeconds) noexcept
{
    const War::Route* pRoute = aWar.RouteOf(aPatrol.Route);
    const uint32_t cMen = aPatrol.Walk.GetAlive();
    const bool cIsOver = !pRoute || pRoute->Is == War::Route::State::kHome || aWar.HolderOf(aPatrol.Home) != aPatrol.Side;
    // A group that walks over to a commander or a player is with them now (31/12)
    if (aPatrol.Squad && cMen && pRoute && pRoute->Is != War::Route::State::kHome && !aPatrol.Spur)
    {
        const auto cAt = aPatrol.Walk.GetRoad().At(aWay);
        if (const uint32_t cIn = aWar.GroupJoins(aPatrol.Squad, static_cast<float>(cAt.X), static_cast<float>(cAt.Y), cMen))
        {
            if (cIn >= cMen)
            {
                aWar.EndRound(aPatrol.Order, aPatrol.Side, aPatrol.Home, 0, aPatrol.Squad);
                aPatrol.Walk.Stop();
                aPatrol.Id = 0;
            }
            else
                aPatrol.Walk.Start(aPatrol.Walk.GetRoad(), RulesOf(aPatrol), cMen - cIn, aWay, aPatrol.Walk.GetSeed());
            return;
        }
    }
    const size_t cStops = aPatrol.Path.size();
    // Which of the route's stops they walk to
    const auto cNext = [&] {
        const size_t cAll = aPatrol.IsLoop ? cStops + 1 : 2 * cStops;
        size_t step = aPatrol.Reverse ? (aPatrol.Step == 0 ? cAll - 1 : aPatrol.Step - 1) : aPatrol.Step;
        return step >= cAll - 1 ? cStops : step < cStops ? step : 2 * cStops - 2 - step;
    };
    if (pRoute)
    {
        const auto cHere = aPatrol.Walk.GetRoad().At(aWay);
        const size_t cTo = cNext();
        const BattleRoad* pUp = !aPatrol.Spur && cTo < cStops && aPatrol.Path[cTo].Spur ? BattleRoad::Spur(aPatrol.Path[cTo].Spur - 1, false) : nullptr;
        aWar.SetRouteAt(aPatrol.Route, cMen, cHere.X, cHere.Y, cTo, (std::max(0., aPatrol.Turns - aWay) + (pUp ? pUp->GetLength() : 0.)) / std::max(RulesOf(aPatrol).Pace, 1.) + std::max(0., aPatrol.Waits), aPatrol.Laps,
                        aPatrol.Waits > 0. ? War::Route::State::kRests : War::Route::State::kWalks, m_routesSeen.insert(aPatrol.Route).second);
    }
    // Something else to do: at once, only from a footpath they come down first
    const bool cHeadsHome = cStops == 1 && !aPatrol.Reverse && aPatrol.Path.front().Place == aPatrol.Home && aPatrol.Path.front().To == aPatrol.Home;
    if (aPatrol.Squad && cMen && !aPatrol.Spur && (cIsOver ? !cHeadsHome : pRoute->Version != aPatrol.Version) && Obey(aWar, aPatrol, cMen, aWay, cIsOver))
        return;
    if (const BattleRoad* pDown = aPatrol.Spur && !aPatrol.IsDown && aPatrol.Waits <= 0. && (cIsOver || pRoute->Version != aPatrol.Version) ? BattleRoad::Spur(aPatrol.Spur - 1, true) : nullptr)
    {
        // Halfway up: they turn there, and the stop up there is behind them
        const auto cHere = aPatrol.Walk.GetRoad().At(aWay);
        aPatrol.IsDown = aPatrol.MidRoad = true;
        aPatrol.GoesMid = false;
        aPatrol.Step += aPatrol.Reverse ? 0 : 1;
        aPatrol.Walk.Start(*pDown, RulesOf(aPatrol), cMen, pDown->Find(cHere.X, cHere.Y, 0., pDown->GetLength()), aPatrol.Walk.GetSeed());
        aPatrol.Turns = pDown->GetLength() - 40.;
        return;
    }
    if (aPatrol.Waits > 0.)
    {
        // Told to come home, they don't wait for the end of it
        const bool cIsTold = cIsOver || (aPatrol.Squad && pRoute->Version != aPatrol.Version);
        aPatrol.Waits = cIsTold && aPatrol.Stands ? std::min(aPatrol.Waits, 5.) - aSeconds : aPatrol.Waits - aSeconds;
        aPatrol.Walk.Hide(false);
        aPatrol.Stands = aPatrol.Stands && aPatrol.Waits > 0.;
        aPatrol.Walk.Halt(aPatrol.Stands);
        return;
    }
    if (aWay < aPatrol.Walk.Reach(aPatrol.Turns))
        return;
    if (aPatrol.Spur && aPatrol.IsDown)
    {
        // Back on the road, where they left it
        const BattleRoad* pRoad = BattleRoad::Of(aPatrol.IsBack ? aPatrol.To : aPatrol.City, aPatrol.IsBack ? aPatrol.City : aPatrol.To);
        aPatrol.Spur = 0;
        aPatrol.IsDown = false;
        aPatrol.MidRoad = true;
        if (pRoad)
            aPatrol.Walk.Start(*pRoad, RulesOf(aPatrol), cMen, aPatrol.LeftAt, aPatrol.Walk.GetSeed());
        if (pRoute && !cIsOver && pRoute->Version != aPatrol.Version && Obey(aWar, aPatrol, cMen, aPatrol.LeftAt, false))
            return;
        if (!pRoad || !Head(aWar, aPatrol, cMen))
        {
            aWar.EndRound(aPatrol.Order, aPatrol.Side, aPatrol.Home, cMen, aPatrol.Squad);
            aPatrol.Walk.Stop();
            aPatrol.Id = 0;
        }
        return;
    }
    if (aPatrol.GoesMid && !aPatrol.Spur && !cIsOver)
    {
        // Where the footpath to a lookout place begins: up there
        const size_t cTo = cNext();
        if (const BattleRoad* pUp = cTo < cStops && aPatrol.Path[cTo].Spur ? BattleRoad::Spur(aPatrol.Path[cTo].Spur - 1, false) : nullptr)
        {
            aPatrol.Spur = aPatrol.Path[cTo].Spur;
            aPatrol.IsDown = false;
            aPatrol.LeftAt = aWay;
            aPatrol.Walk.Start(*pUp, RulesOf(aPatrol), cMen, 0., aPatrol.Walk.GetSeed());
            aPatrol.Turns = pUp->GetLength() - 40.;
            return;
        }
    }
    double stays = 0.;
    if (!aPatrol.Detours && !cIsOver)
    {
        const auto cycle = CycleOf(aPatrol);
        const size_t cThere = aPatrol.Reverse ? (aPatrol.Step == 0 ? cycle.size() - 1 : aPatrol.Step - 1) : aPatrol.Step;
        stays = cThere < cycle.size() ? aWar.SecondsFor(cycle[cThere].Hours) : 0.;
    }
    // At a stop, or at the end of a road on the way to one
    const auto cEnd = [&] {
        aWar.EndRound(aPatrol.Order, aPatrol.Side, aPatrol.Home, cMen, aPatrol.Squad);
        aPatrol.Walk.Stop();
        aPatrol.Id = 0; // they are soldiers of that place again
    };
    aPatrol.SeenArmies.clear();
    if (aPatrol.GoesMid)
        aPatrol.MidRoad = true;
    else if (!aPatrol.IsBack)
        aPatrol.City = aPatrol.To;
    aPatrol.GoesMid = false;
    aPatrol.IsBack = aPatrol.MidRoad ? aPatrol.IsBack : false;
    if (!aPatrol.MidRoad)
        aPatrol.To = aPatrol.City;
    const size_t cAll = aPatrol.IsLoop ? cStops + 1 : 2 * cStops;
    if (!aPatrol.Detours)
    {
        if (aPatrol.Reverse)
        {
            if (aPatrol.Step == 0)
                aPatrol.Step = cAll; // home
            else
                --aPatrol.Step;
        }
        else
            ++aPatrol.Step;
    }
    const bool cIsHome = !aPatrol.MidRoad && aPatrol.City == aPatrol.Home && (aPatrol.Step + (aPatrol.Reverse ? 0 : 1) >= cAll || (aPatrol.Reverse && aPatrol.Step == 0));
    const bool cIsNew = pRoute && pRoute->Version != aPatrol.Version;
    if (cIsHome)
    {
        if (cIsOver || !cMen)
            return cEnd();
        if (!aPatrol.Reverse)
            ++aPatrol.Laps;
        aPatrol.Path = pRoute->Stops;
        aPatrol.IsLoop = pRoute->IsRound;
        aPatrol.Version = pRoute->Version;
        aPatrol.Step = 0;
        aPatrol.Reverse = false;
    }
    else if ((cIsOver || cIsNew) && !aPatrol.Reverse)
    {
        // Home the shortest way along what they walked: back, unless the rest of the lap leads there anyway
        if (aPatrol.Step <= (aPatrol.IsLoop ? cStops / 2 : cStops))
        {
            aPatrol.Reverse = true;
            // They stand at the stop before that step
            if (aPatrol.Step > 0)
                --aPatrol.Step;
        }
    }
    if (!Head(aWar, aPatrol, cMen))
        cEnd();
    else if (stays > aPatrol.Waits)
    {
        aPatrol.Waits = stays;
        aPatrol.Stands = true;
        aPatrol.Walk.Halt(true);
    }
}

void Patrols::Tick(War& aWar, double aSeconds) noexcept
{
    m_routesSeen.clear();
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
        SendOut(errand.Side, errand.From, errand.To, errand.Men, errand.IsForKey, errand.Past);
    std::map<uint32_t, uint32_t> groups; // of one order
    for (const War::Round& round : aWar.TakeRounds())
    {
        // Around a place: every group takes another road and turns after a while
        size_t to = round.To;
        const uint32_t cGroup = groups[round.Order]++;
        if (round.Route)
        {
            // A squad can belong to another place than the one it comes from: the one it watches
            const War::Route* pRoute = aWar.RouteOf(round.Route);
            Patrol& walker = m_patrols.emplace_back();
            walker.Id = NewId();
            walker.Side = round.Side;
            walker.City = walker.To = round.From;
            walker.Home = pRoute ? pRoute->From : round.From;
            walker.Squad = round.Squad;
            walker.Mix = round.Mix;
            walker.Order = round.Order;
            walker.Route = round.Route;
            if (pRoute)
            {
                walker.Path = pRoute->Stops;
                walker.IsLoop = pRoute->IsRound;
                walker.Version = pRoute->Version;
            }
            if (!pRoute || !Head(aWar, walker, round.Men))
            {
                aWar.EndRound(round.Order, round.Side, round.From, round.Men, round.Squad);
                m_patrols.pop_back();
                continue;
            }
            walker.Waits = cGroup * kApart;
            continue;
        }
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
    CheckPassers(aWar);
    HuntRiders(aWar);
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
            aWar.SetRiderAt(patrol.Brings, patrol.Last.X, patrol.Last.Y);
            // He has them when he's close to men who are out, wherever on the road that is. Nobody left of them: he sees that too
            bool hasThem = false;
            if (patrol.Seeks && aWar.IsRiding(patrol.Brings))
            {
                const auto cWhere = aWar.WhereIs(patrol.Seeks);
                hasThem = !cWhere || std::hypot(cWhere->X - patrol.Last.X, cWhere->Y - patrol.Last.Y) < kFinds;
            }
            // Whoever isn't waited for any more can go home
            if (hasThem || cWay >= cLength - kDoorstep || !aWar.IsRiding(patrol.Brings))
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
        if (patrol.Route)
        {
            Routed(aWar, patrol, cWay, aSeconds);
            continue;
        }
        if (patrol.Order)
        {
            Round(aWar, patrol, cWay, cLength, aSeconds);
            continue;
        }
        if (patrol.IsScout || patrol.IsRaid)
        {
            Errand(aWar, patrol, cWay, cLength, aSeconds);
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
                message.Is = patrol.Message >= kRiders || aWar.HolderOf(patrol.City) == patrol.Side ? Outcome::kThere : Outcome::kDead;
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
        const bool cIsRung = aWar.IsRung(patrol.City); // the bell of their place: they come in and stay in
        if (patrol.Waits > 0.)
        {
            patrol.Waits = cIsRung ? std::max(patrol.Waits, 1.) : patrol.Waits - aSeconds;
            if (patrol.Waits <= 0.)
                SetOut(patrol, false, MenFor(aWar, patrol.Side));
        }
        else if (!patrol.IsBack && (cWay >= patrol.Turns || cIsRung))
            GoBack(patrol);
        else if (patrol.IsBack && cWay >= cLength - kDoorstep)
        {
            patrol.SeenArmies.clear();
            if (patrol.Walk.CountBodies() && !cIsRung) // somebody watches: they turn around at the gate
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
            aWar.EndRound(it->Order, it->Side, it->City, 0, it->Squad);
        }
        else if (it->Message)
        {
            if (Message& message = m_messages[it->Message]; message.Is == Outcome::kRuns)
            {
                message.Is = Outcome::kDead;
                message.Last = it->Last;
                m_news.push_back("whoever had the message number " + std::to_string(it->Message) + " is dead");
            }
        }
        else if (it->IsScout || it->IsRaid)
            m_news.push_back((it->IsScout ? std::string("a scout of ") : it->IsForKey ? std::string("those who went for the key of the slaves for ") : std::string("those who were out for gold for ")) + BattleSide::All()[it->Side].cpName + (it->IsScout ? " doesn't come back from " : " don't come back from ") + War::NameOf(it->To));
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

double Patrols::Ride(uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aNumber, bool aIsAround) noexcept
{
    const BattleRoad* pRoad = aFrom < BattleRoad::kPlaces && aTo < BattleRoad::kPlaces && aFrom != aTo ? BattleRoad::Of(aFrom, aTo, aIsAround) : nullptr;
    if (!pRoad || aSide >= BattleSide::All().size() || aNumber < kRiders || m_messages.count(aNumber))
        return -1.;
    Patrol& courier = m_patrols.emplace_back();
    courier.Id = NewId();
    courier.Side = aSide;
    courier.City = aTo;
    courier.To = aFrom;
    courier.IsBack = true;
    courier.IsAround = aIsAround;
    courier.Message = aNumber;
    courier.Walk.Start(*pRoad, RulesOf(aSide, true, true), 1, 0., static_cast<uint32_t>(m_random()));
    courier.Last = pRoad->At(0.);
    const Message& message = m_messages[aNumber] = {aTo, aSide, Outcome::kRuns, courier.Id};
    m_news.push_back(std::string("a courier of ") + BattleSide::All()[aSide].cpName + " rides from " + War::NameOf(aFrom) + " to " + War::NameOf(aTo) + (aIsAround ? " by the other road" : "") + ", number " + std::to_string(aNumber));
    return TimeOf(message);
}

double Patrols::TimeOf(size_t aFrom, size_t aTo) const noexcept
{
    const BattleRoad* pRoad = aFrom < BattleRoad::kPlaces && aTo < BattleRoad::kPlaces && aFrom != aTo ? BattleRoad::Of(aFrom, aTo) : nullptr;
    return pRoad ? std::max(0., pRoad->GetLength() - kDoorstep) / std::max(m_rules.Road.Pace * m_rules.Courier, 1.) : -1.;
}

double Patrols::RideOf(const Patrol& acPatrol) const noexcept
{
    return acPatrol.Walk.IsOn() ? std::max(0., acPatrol.Walk.GetRoad().GetLength() - kDoorstep - acPatrol.Walk.GetWay()) / std::max(m_rules.Road.Pace * m_rules.Courier, 1.) : 0.;
}

void Patrols::Forget(uint32_t aNumber) noexcept
{
    const auto it = m_messages.find(aNumber);
    if (it == m_messages.end())
        return;
    if (Patrol* pCourier = it->second.Is == Outcome::kRuns ? Find(it->second.PatrolId) : nullptr)
    {
        pCourier->Walk.Stop();
        pCourier->Message = 0;
        pCourier->Id = 0;
    }
    m_messages.erase(it);
}

void Patrols::CaughtBy(uint32_t aNumber, uint8_t aSide) noexcept
{
    if (const auto it = aNumber >= kRiders ? m_messages.find(aNumber) : m_messages.end(); it != m_messages.end() && it->second.Is == Outcome::kRuns)
        it->second.Killer = aSide;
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
        text << "message " << number << ' ' << BattleSide::All()[message.Side].cpKey << ' ' << message.City << ' ' << (pCourier ? pCourier->To : 0) << ' ' << static_cast<int>(message.Is) << ' ' << static_cast<int64_t>(pCourier && pCourier->Walk.IsOn() ? pCourier->Walk.GetWay() : 0.);
        if (number >= kRiders)
            text << ' ' << (pCourier && pCourier->IsAround ? 1 : 0) << ' ' << static_cast<int>(message.Killer) << ' ' << std::lround(message.Last.X) << ' ' << std::lround(message.Last.Y);
        text << '\n';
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
                 << std::llround(patrol.Seen.value_or(-1.)) << (patrol.IsForKey ? " key" : "") << '\n';
    }
    text << "# round: those who were told to patrol, how many, whose they are, from where, where to, whether they're on the way home, how far, where they turn, how often they have been there\n";
    for (const Patrol& patrol : m_patrols)
    {
        if (patrol.Order && !patrol.Squad && patrol.Walk.IsOn()) // War sends its squads out again itself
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
                std::string key;
                fields >> key;
                SendOut(static_cast<uint8_t>(BattleSide::Find(side)), city, to, number, key == "key");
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
        const bool cRides = number >= kRiders;
        int around = 0, killer = 255;
        float x = 0.f, y = 0.f;
        if (cRides)
            fields >> around >> killer >> x >> y;
        const BattleRoad* pRoad = city < BattleRoad::kPlaces && to < BattleRoad::kPlaces ? BattleRoad::Of(to, city, around == 1) : nullptr;
        if (cSide >= BattleSide::All().size() || city >= (cRides ? BattleRoad::kPlaces : BattleGround::All().size()) || is < 0 || is > 2)
            continue;
        Message& message = m_messages[number] = {city, static_cast<uint8_t>(cSide), static_cast<Outcome>(is), 0, {x, y, 0.f}, static_cast<uint8_t>(killer)};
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
        courier.IsAround = around == 1;
        courier.Walk.Start(*pRoad, RulesOf(courier.Side, true, cRides), 1, way, static_cast<uint32_t>(m_random()));
        courier.Last = pRoad->At(way);
    }
}
