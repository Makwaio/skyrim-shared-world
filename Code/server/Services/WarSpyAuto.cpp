// Many cheap spies who find their work by themselves (31/12/2026 16:31): one who was bought and has no order goes to a place of an enemy
// where no other spy of his side is, looks around and goes on to the next. Every leader has some out all the time. And whoever is seen
// training without a break gets an answer: that enemy gathers his own men close by and rather strikes there. Members of War, like WarSpies.cpp
#include <Services/War.h>
#include <Structs/BattleRoad.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace
{
constexpr double kLooks = 5.;            // seconds between two looks at all of this
constexpr double kBuysEach = 0.4;        // hours until a leader pays for the next one
constexpr double kPlacesEach = 5.;       // enemy places for every spy he wants
constexpr double kWantsMost = 8.;
constexpr double kKeepsGold = 60.;       // that he doesn't touch for them
constexpr double kOldNews = 8.;          // hours until a place is worth another look
constexpr double kNewsCosts = 90000., kSameLand = 30000.; // units of way
constexpr double kForgets = 6.;          // hours until a third is left of what was seen coming out of the barracks
constexpr double kBusy = 12.;            // men from the barracks of one territory, lately: they don't stop there
constexpr double kAnswersFor = 12.;      // hours
} // namespace

void War::SetSpyAuto(uint8_t aSide, bool aIsOn, uint8_t aAvoids) noexcept
{
    if (aSide >= BattleSide::All().size())
        return;
    m_spyAvoids[aSide] = aAvoids;
    if (aIsOn)
        m_spyByHand.erase(aSide);
    else
        m_spyByHand.insert(aSide);
    for (Spy& spy : m_spies)
    {
        if (spy.Side != aSide || !spy.IsScout || !spy.Goes.IsFree || spy.Is == Spy::State::kDead)
            continue;
        spy.Goes.Avoids = aAvoids;
        if (!aIsOn && !spy.Goes.IsBack && !spy.Goes.Places.empty())
            HomeByRoam(aSide, spy.From, spy.Goes);
    }
}

uint8_t War::SpyAvoids(uint8_t aSide) const noexcept
{
    const auto it = m_spyAvoids.find(aSide);
    return it == m_spyAvoids.end() ? kOfNeutrals : it->second; // who isn't at war with them kills spies too
}

// The next place for a spy who chooses himself: an enemy's, nobody else of his is there or on the way, not seen for the longest, and close by
size_t War::FreeGoal(uint8_t aSide, uint32_t aSpy, size_t aFrom, uint8_t aAvoids) const noexcept
{
    const auto cHere = MiddleOf(aFrom);
    if (!cHere)
        return BattleRoad::kPlaces;
    std::set<size_t> taken, lands;
    for (const Spy& spy : m_spies)
    {
        if (spy.Side != aSide || spy.Id == aSpy || spy.Is == Spy::State::kDead || spy.Is == Spy::State::kWaits || spy.Is == Spy::State::kFound || spy.IsBack)
            continue;
        const size_t cGoal = spy.IsScout && spy.Goes.IsFree && !spy.Goes.Places.empty() ? spy.Goes.Places.back() : spy.Place;
        taken.insert(cGoal);
        lands.insert(TerritoryOf(cGoal));
    }
    std::vector<std::pair<double, size_t>> goals;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = place == aFrom || taken.count(place) ? std::nullopt : HolderOf(place);
        const auto cMiddle = cHolder && *cHolder != aSide && GetRelation(aSide, *cHolder) == Relation::kEnemy ? MiddleOf(place) : std::nullopt;
        if (!cMiddle)
            continue;
        double costs = std::hypot(cMiddle->X - cHere->X, cMiddle->Y - cHere->Y) + (lands.count(TerritoryOf(place)) ? kSameLand : 0.);
        if (const auto it = m_camps[aSide].Known.find(place); it != m_camps[aSide].Known.end())
            costs += kNewsCosts * std::max(0., 1. - (m_hours - it->second.At) / kOldNews);
        goals.emplace_back(costs, place);
    }
    std::sort(goals.begin(), goals.end());
    for (size_t i = 0; i < goals.size() && i < 8; ++i)
    {
        if (!WayFor(aSide, aFrom, goals[i].second, aAvoids).empty())
            return goals[i].second;
    }
    return BattleRoad::kPlaces;
}

// So many have come out of the barracks of that land lately
double War::BusyIn(uint8_t aSide, size_t aLand, size_t* apMost) const noexcept
{
    double all = 0., most = 0.;
    for (const auto& [place, count] : m_busy)
    {
        if (TerritoryOf(place) != aLand || HolderOf(place) != aSide)
            continue;
        all += count;
        if (apMost && count > most)
            most = count, *apMost = place;
    }
    return all;
}

void War::PassBusy(double aHours) noexcept
{
    const double cLeft = std::exp(-aHours / kForgets);
    for (auto it = m_busy.begin(); it != m_busy.end();)
        it = (it->second *= cLeft) < 0.05 ? m_busy.erase(it) : std::next(it);
}

void War::AutoSpies(double aSeconds) noexcept
{
    if ((m_spiesLookIn -= aSeconds) > 0.)
        return;
    m_spiesLookIn = kLooks;
    for (Spy& spy : m_spies)
    {
        if (spy.Is != Spy::State::kWaits || spy.Army || !IsSpyAuto(spy.Side) || IsBeaten(spy.Side) || HolderOf(spy.From) != spy.Side || IsStormed(spy.From))
            continue;
        if (spy.Seconds > 0.)
        {
            spy.Seconds -= kLooks;
            continue;
        }
        const uint8_t cAvoids = SpyAvoids(spy.Side);
        size_t goal = FreeGoal(spy.Side, spy.Id, spy.From, cAvoids);
        uint8_t keeps = cAvoids;
        if (goal >= BattleRoad::kPlaces && !m_spyAvoids.count(spy.Side)) // nobody said so, and there's no other way
            goal = FreeGoal(spy.Side, spy.Id, spy.From, keeps = 0);
        if (goal >= BattleRoad::kPlaces)
        {
            spy.Seconds = 60.;
            continue;
        }
        spy.Goes = {};
        spy.Goes.IsFree = true;
        spy.Goes.Owner = spy.Id;
        spy.Goes.Avoids = keeps;
        spy.Goes.Start = spy.Start = spy.Place = spy.From;
        spy.IsScout = true;
        spy.Seeks = 0xFF;
        spy.Places.clear();
        spy.IsBack = false;
        spy.Way = 0.;
        spy.Is = Spy::State::kTravels;
    }
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (m_played.count(side) || BattleSide::All()[side].Decides || IsBeaten(side) || !m_treasury.IsOn())
            continue;
        const auto cNext = m_nextSpy.find(side);
        const size_t cSeat = SeatOf(side);
        if ((cNext == m_nextSpy.end() || m_hours >= cNext->second) && m_treasury.Of(side).Chest >= kKeepsGold + SpyGold() && cSeat < BattleRoad::kPlaces && HolderOf(cSeat) == side && !IsStormed(cSeat))
        {
            size_t foes = 0;
            for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
            {
                const auto cHolder = HolderOf(place);
                foes += cHolder && *cHolder != side && GetRelation(side, *cHolder) == Relation::kEnemy;
            }
            const auto cHas = std::count_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == side && acSpy.Is != Spy::State::kDead; });
            std::string why;
            if (static_cast<double>(cHas) < std::min(std::ceil(foes / kPlacesEach), kWantsMost))
                (void)BuySpy(cSeat, {}, why);
            m_nextSpy[side] = m_hours + kBuysEach;
        }
        // What their spies see of others who train and train
        if (const auto it = m_retorts.find(side); it != m_retorts.end() && m_hours < it->second.Until)
            continue;
        m_retorts.erase(side);
        for (const Spy& spy : m_spies)
        {
            if (spy.Side != side || (spy.Is != Spy::State::kWatches && spy.Is != Spy::State::kTravels) || spy.IsBack)
                continue;
            const size_t cLand = TerritoryOf(spy.Is == Spy::State::kWatches || spy.Start == spy.From ? spy.Place : spy.Start);
            const auto cHolder = HolderOf(spy.Place);
            if (cLand >= BattleRoad::kPlaces || !cHolder || *cHolder == side || GetRelation(side, *cHolder) != Relation::kEnemy || HasTruce(side, *cHolder))
                continue;
            size_t busiest = BattleRoad::kPlaces;
            if (BusyIn(*cHolder, cLand, &busiest) < kBusy || busiest >= BattleRoad::kPlaces)
                continue;
            // Their own barracks closest to there fill up first from now on
            size_t gathers = BattleRoad::kPlaces;
            double least = 1e17;
            const auto cPosts = BattleMuster::All();
            for (size_t i = 0; i < cPosts.size(); ++i)
            {
                const size_t cPlace = cPosts[i].Hold;
                const BattleRoad* const pRoad = HolderOf(cPlace) == side && OpenAt(i) && cPlace != busiest ? BattleRoad::Of(cPlace, busiest) : nullptr;
                if (pRoad && pRoad->GetLength() < least)
                    least = pRoad->GetLength(), gathers = cPlace;
            }
            if (gathers >= BattleRoad::kPlaces)
                continue;
            m_retorts[side] = {*cHolder, busiest, gathers, m_hours + kAnswersFor};
            m_camps[side].Front = gathers;
            m_camps[side].FrontUntil = m_hours + kAnswersFor;
            m_news.push_back("a spy of " + std::string(BattleSide::All()[side].cpName) + " has seen that " + BattleSide::TheMen(*cHolder) + " train without a break at " + NameOf(busiest) + ". Their own gather at " + NameOf(gathers));
            break;
        }
    }
}

// How much rather a leader strikes there because of what his spies saw
double War::AnswersAt(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto it = m_retorts.find(aSide);
    if (it == m_retorts.end() || m_hours >= it->second.Until || HolderOf(aPlace) != it->second.Whose)
        return 1.;
    return aPlace == it->second.Place ? 2. : TerritoryOf(aPlace) == TerritoryOf(it->second.Place) ? 1.4 : 1.;
}

std::string War::WriteSpyAuto() const noexcept
{
    std::string text;
    for (const auto& [side, avoids] : m_spyAvoids)
        text += std::string("spyauto ") + BattleSide::All()[side].cpKey + " " + (m_spyByHand.count(side) ? "0" : "1") + " " + std::to_string(avoids) + "\n";
    for (const Spy& spy : m_spies)
    {
        if (spy.IsScout && spy.Goes.IsFree && spy.Is != Spy::State::kDead)
            text += "freespy " + std::to_string(spy.Id) + "\n";
    }
    return text;
}

bool War::ReadSpyAuto(const std::vector<std::string>& acWord) noexcept
{
    if (acWord.size() >= 4 && acWord[0] == "spyauto")
    {
        const auto cSides = BattleSide::All();
        const auto it = std::find_if(cSides.begin(), cSides.end(), [&](const auto& acOne) { return acWord[1] == acOne.cpKey; });
        if (it != cSides.end())
            SetSpyAuto(static_cast<uint8_t>(it - cSides.begin()), acWord[2] == "1", static_cast<uint8_t>(std::atoi(acWord[3].c_str()) & 7));
        return true;
    }
    if (acWord.size() < 2 || acWord[0] != "freespy")
        return false;
    for (Spy& spy : m_spies)
    {
        if (spy.Id != static_cast<uint32_t>(std::strtoul(acWord[1].c_str(), nullptr, 10)) || spy.Is == Spy::State::kDead)
            continue;
        spy.IsScout = true;
        spy.Goes = {};
        spy.Goes.IsFree = true;
        spy.Goes.Owner = spy.Id;
        spy.Goes.Avoids = SpyAvoids(spy.Side);
        spy.Goes.Start = spy.Start = spy.Place;
        spy.Way = 0.;
        spy.IsBack = false;
        spy.Is = Spy::State::kTravels;
    }
    return true;
}
