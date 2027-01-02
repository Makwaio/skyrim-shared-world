// Spies who go round whole territories until they're called back, thieves who hunt spies and couriers, and what becomes of whoever is
// found (31/12/2026 10:47 to 11:57). Members of War, like Strategy.cpp
#include <Services/War.h>

#include <Structs/BattleRoad.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace
{
constexpr double kFoot = 21.33;                              // units in one
constexpr double kNotices = 100. * kFoot;                    // so close a thief finds spies and couriers
constexpr double kKeepsOff = 6000.;                          // so far from the middle of what he watches
constexpr double kLooksAtCity = 240., kLooksAtTown = 90.;    // seconds he looks around there
constexpr double kScoutPace = 1.3, kThiefPace = 1.5, kRuns = 1.7; // of what men walk on a road
constexpr double kListed = 900.;                             // seconds a dead one stays on the list
constexpr double kSeen = 0.03, kSeenEach = 0.0005, kSeenMost = 0.25; // an hour: anyway, for every man who stands there, at most
constexpr double kHuntedFor = 45., kGetsAway = 0.2;          // seconds until it's clear whether they have him, and how many get away
constexpr double kSpyFights = 0.18, kSpyRuns = 0.27, kRiderRuns = 0.3; // a thief's bad luck: he's killed himself, or they are faster
constexpr double kKnowsHim = 600.;                           // seconds until he tries it again with the same one
constexpr double kHeavy = 8., kKeepsAway = 3500., kHidesFor = 40.; // so many soldiers are too many for a thief, so far, and seconds
constexpr double kHeldAgainst = -5.;                         // for both of them: who sent a spy, and who killed one
constexpr double kThinksAgain = 10.;                         // hours from one look of a leader at this to the next
constexpr double kScoutsFrom = 700., kHuntsFrom = 1600.;     // gold in the chest
constexpr size_t kNeighbors = 12;

struct Edge
{
    size_t To{};
    double Length{};
    std::vector<std::pair<uint8_t, double>> Land; // whose land that road goes over, by the place it belongs to
};

size_t LandAt(double aX, double aY) noexcept
{
    static const auto s_middles = [] {
        std::array<std::pair<double, double>, BattleRoad::kPlaces> all{};
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const auto cMiddle = War::MiddleOf(place);
            all[place] = cMiddle ? std::pair<double, double>{cMiddle->X, cMiddle->Y} : std::pair<double, double>{1e12, 1e12};
        }
        return all;
    }();
    size_t best = 0;
    double nearest = 1e30;
    for (size_t place = 0; place < s_middles.size(); ++place)
    {
        const double cX = s_middles[place].first - aX, cY = s_middles[place].second - aY;
        if (const double cAway = cX * cX + cY * cY; cAway < nearest)
            nearest = cAway, best = place;
    }
    return best;
}

const std::vector<Edge>& RoadsFrom(size_t aPlace) noexcept
{
    static const auto s_all = [] {
        constexpr double kStep = 1500.;
        std::array<std::vector<Edge>, BattleRoad::kPlaces> all{};
        for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
        {
            std::vector<Edge>& edges = all[from];
            for (size_t to = 0; to < BattleRoad::kPlaces; ++to)
            {
                if (const BattleRoad* pRoad = to != from ? BattleRoad::Of(from, to) : nullptr; pRoad && pRoad->GetLength() > 0. && BattleRoad::Of(to, from))
                    edges.push_back({to, pRoad->GetLength(), {}});
            }
            std::sort(edges.begin(), edges.end(), [](const Edge& acA, const Edge& acB) { return acA.Length < acB.Length; });
            if (edges.size() > kNeighbors)
                edges.resize(kNeighbors);
            for (Edge& edge : edges)
            {
                const BattleRoad& road = *BattleRoad::Of(from, edge.To);
                for (double way = 0.; way < edge.Length; way += kStep)
                {
                    const auto cAt = road.At(way);
                    const auto cLand = static_cast<uint8_t>(LandAt(cAt.X, cAt.Y));
                    const auto it = std::find_if(edge.Land.begin(), edge.Land.end(), [&](const auto& acOne) { return acOne.first == cLand; });
                    if (it == edge.Land.end())
                        edge.Land.emplace_back(cLand, kStep);
                    else
                        it->second += kStep;
                }
            }
        }
        return all;
    }();
    return s_all[aPlace];
}

std::string HoldName(size_t aHold)
{
    return std::string("the land of ") + War::NameOf(aHold);
}
} // namespace

size_t War::TerritoryOf(size_t aPlace) noexcept
{
    const size_t cCities = BattleGround::All().size();
    if (aPlace < cCities || aPlace >= BattleRoad::kPlaces)
        return aPlace < cCities ? aPlace : BattleRoad::kPlaces;
    // The camps and homes of the sides without a city belong to whichever is closest, nobody ever wrote theirs down
    static const std::array<size_t, BattleRoad::kPlaces> s_lands = [] {
        std::array<size_t, BattleRoad::kPlaces> all;
        for (size_t place = 0; place < all.size(); ++place)
        {
            const BattleMuster* const cpPost = BattleMuster::At(place);
            all[place] = place < BattleGround::All().size() ? place : cpPost && place >= BattleRoad::kVillages ? cpPost->City : BattleRoad::kPlaces;
            const auto cMiddle = MiddleOf(place);
            double nearest = 1e18;
            for (size_t city = 0; city < BattleGround::All().size() && all[place] == BattleRoad::kPlaces && cMiddle; ++city)
                nearest = std::min(nearest, std::hypot<double>(cMiddle->X - BattleGround::All()[city].Middle.X, cMiddle->Y - BattleGround::All()[city].Middle.Y));
            for (size_t city = 0; city < BattleGround::All().size() && nearest < 1e17; ++city)
                if (std::hypot<double>(cMiddle->X - BattleGround::All()[city].Middle.X, cMiddle->Y - BattleGround::All()[city].Middle.Y) <= nearest)
                    all[place] = city;
        }
        return all;
    }();
    return s_lands[aPlace];
}

// ---- The way round ------------------------------------------------------------------------------------------------------------

bool War::KeepsOutOf(uint8_t aSide, size_t aPlace, uint8_t aAvoids) const noexcept
{
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    if (!cHolder || *cHolder == aSide || !aAvoids)
        return false;
    const Relation cIs = GetRelation(aSide, *cHolder);
    return (aAvoids & (cIs == Relation::kEnemy ? kOfEnemies : cIs == Relation::kAlly ? kOfAllies : kOfNeutrals)) != 0;
}

// The places on the way there, the goal last, over nobody's land who is to be kept out of. Empty: there is no such way
std::vector<size_t> War::WayFor(uint8_t aSide, size_t aFrom, size_t aTo, uint8_t aAvoids) const noexcept
{
    constexpr double kGrazes = 1600.; // of a road at the edge of such land
    std::array<double, BattleRoad::kPlaces> away;
    std::array<size_t, BattleRoad::kPlaces> by;
    std::array<bool, BattleRoad::kPlaces> done{};
    away.fill(1e18);
    by.fill(BattleRoad::kPlaces);
    if (aFrom >= BattleRoad::kPlaces || aTo >= BattleRoad::kPlaces || aFrom == aTo)
        return {};
    away[aFrom] = 0.;
    for (;;)
    {
        size_t at = BattleRoad::kPlaces;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (!done[place] && away[place] < 1e17 && (at == BattleRoad::kPlaces || away[place] < away[at]))
                at = place;
        }
        if (at == BattleRoad::kPlaces)
            return {};
        if (at == aTo)
            break;
        done[at] = true;
        for (const Edge& edge : RoadsFrom(at))
        {
            if (done[edge.To] || away[at] + edge.Length >= away[edge.To])
                continue;
            if (aAvoids && std::any_of(edge.Land.begin(), edge.Land.end(), [&](const auto& acLand) { return acLand.first != at && acLand.second > kGrazes && KeepsOutOf(aSide, acLand.first, aAvoids); }))
                continue;
            away[edge.To] = away[at] + edge.Length;
            by[edge.To] = at;
        }
    }
    std::vector<size_t> way;
    for (size_t at = aTo; at != aFrom; at = by[at])
        way.push_back(at);
    std::reverse(way.begin(), way.end());
    return way;
}

// Everything in these territories that belongs to somebody else, one territory after the other, and always on to the closest place.
// When several share it everybody has his part of each
bool War::PlanRoam(uint8_t aSide, size_t aFrom, Roam& aRoam) const noexcept
{
    aRoam.Places.clear();
    aRoam.Stays.clear();
    aRoam.Next = 0;
    size_t at = aFrom;
    if (aRoam.IsFree)
    {
        const size_t cGoal = FreeGoal(aSide, aRoam.Owner, aFrom, aRoam.Avoids);
        if (cGoal >= BattleRoad::kPlaces)
            return false;
        aRoam.Places = WayFor(aSide, aFrom, cGoal, aRoam.Avoids);
        aRoam.Stays.assign(aRoam.Places.size(), 0);
        if (!aRoam.Stays.empty())
            aRoam.Stays.back() = 1;
        return !aRoam.Places.empty();
    }
    const auto cLength = [](const std::vector<size_t>& acWay, size_t aStart) {
        double all = 0.;
        for (const size_t cNext : acWay)
        {
            const BattleRoad* pRoad = BattleRoad::Of(aStart, cNext);
            all += pRoad ? pRoad->GetLength() : 1e9;
            aStart = cNext;
        }
        return all;
    };
    for (const uint8_t cHold : aRoam.Holds)
    {
        std::vector<size_t> open;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const auto cHolder = TerritoryOf(place) == cHold ? HolderOf(place) : std::nullopt;
            const bool cIsFriend = cHolder && (*cHolder == aSide || GetRelation(aSide, *cHolder) == Relation::kAlly);
            if (cHolder && place != at && (aRoam.IsAnywhere || !cIsFriend) && !KeepsOutOf(aSide, place, aRoam.Avoids))
                open.push_back(place);
        }
        std::vector<size_t> order;
        size_t from = at;
        while (!open.empty())
        {
            auto best = open.end();
            double nearest = 1e17;
            for (auto it = open.begin(); it != open.end(); ++it)
            {
                const auto cWay = WayFor(aSide, from, *it, aRoam.Avoids);
                if (const double cAway = cWay.empty() ? 1e18 : cLength(cWay, from); cAway < nearest)
                    nearest = cAway, best = it;
            }
            if (best == open.end())
                break; // nobody gets to the rest of them
            order.push_back(from = *best);
            open.erase(best);
        }
        const size_t cParts = std::max<size_t>(aRoam.Parts, 1), cPart = std::min<size_t>(aRoam.Part, cParts - 1);
        if (order.size() > cParts)
            order = std::vector<size_t>(order.begin() + static_cast<std::ptrdiff_t>(cPart * order.size() / cParts), order.begin() + static_cast<std::ptrdiff_t>((cPart + 1) * order.size() / cParts));
        else if (order.size() > 1)
            std::rotate(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(cPart % order.size()), order.end());
        std::set<size_t> left(order.begin(), order.end());
        for (const size_t cGoal : order)
        {
            if (!left.count(cGoal))
                continue;
            for (const size_t cOn : WayFor(aSide, at, cGoal, aRoam.Avoids))
            {
                aRoam.Places.push_back(cOn);
                aRoam.Stays.push_back(left.erase(cOn) ? 1 : 0);
                at = cOn;
            }
        }
    }
    return std::find(aRoam.Stays.begin(), aRoam.Stays.end(), uint8_t{1}) != aRoam.Stays.end();
}

// Turns round where he is and goes home, by the way he may take
void War::HomeByRoam(uint8_t aSide, size_t aHome, Roam& aRoam) const noexcept
{
    if (aRoam.IsBack)
        return;
    aRoam.IsBack = true;
    aRoam.Looks = 0.;
    if (const BattleRoad *pThere = BattleRoad::Of(aRoam.Start, aRoam.Place), *pBack = BattleRoad::Of(aRoam.Place, aRoam.Start); pThere && pBack)
    {
        aRoam.Way = pBack->GetLength() * std::clamp(1. - aRoam.Way / std::max(pThere->GetLength(), 1.), 0., 1.);
        std::swap(aRoam.Start, aRoam.Place);
    }
    aRoam.Places = {aRoam.Place};
    if (aRoam.Place != aHome)
    {
        auto way = WayFor(aSide, aRoam.Place, aHome, aRoam.Avoids);
        if (way.empty())
            way = WayFor(aSide, aRoam.Place, aHome, 0);
        if (way.empty())
            way = {aHome};
        aRoam.Places.insert(aRoam.Places.end(), way.begin(), way.end());
    }
    aRoam.Stays.assign(aRoam.Places.size(), 0);
    aRoam.Next = 0;
}

War::Roam::Step War::GoRoam(uint8_t aSide, size_t aHome, Roam& aRoam, double aSpeed, double aSeconds) const noexcept
{
    using Step = Roam::Step;
    const auto cOn = [&]() -> bool { // to the next one
        if (aRoam.IsFree && !aRoam.IsBack && aRoam.Next + 1 >= aRoam.Places.size() && aRoam.Next < aRoam.Stays.size() && aRoam.Stays[aRoam.Next])
        {
            // Somebody is everywhere else already: he stays and goes on watching
            const auto cHolder = HolderOf(aRoam.Place);
            if (cHolder && *cHolder != aSide && GetRelation(aSide, *cHolder) == Relation::kEnemy && FreeGoal(aSide, aRoam.Owner, aRoam.Place, aRoam.Avoids) >= BattleRoad::kPlaces)
            {
                aRoam.Looks = kLooksAtCity;
                return true;
            }
        }
        aRoam.Way = aRoam.Next < aRoam.Stays.size() && aRoam.Stays[aRoam.Next] ? kKeepsOff : 0.;
        const size_t cAt = aRoam.Place;
        ++aRoam.Next;
        const bool cIsShut = aRoam.Next < aRoam.Places.size() && !aRoam.IsBack && WayFor(aSide, cAt, aRoam.Places[aRoam.Next], aRoam.Avoids).empty();
        if (aRoam.Next >= aRoam.Places.size() || cIsShut)
        {
            if (aRoam.IsBack)
                return false;
            aRoam.Start = cAt;
            if (!PlanRoam(aSide, cAt, aRoam)) // nothing left that isn't theirs, or a friend's
            {
                aRoam.Start = aRoam.Place = cAt;
                aRoam.Way = 0.;
                HomeByRoam(aSide, aHome, aRoam);
                if (cAt == aHome)
                    return false;
                aRoam.Next = 1;
            }
        }
        aRoam.Start = cAt;
        aRoam.Place = aRoam.Places[aRoam.Next];
        if (const BattleRoad* pRoad = BattleRoad::Of(aRoam.Start, aRoam.Place))
            aRoam.Way = std::min(aRoam.Way, pRoad->GetLength() / 2.);
        return true;
    };
    if (aRoam.Places.empty()) // fresh, or out of the save
    {
        aRoam.Place = aRoam.Start;
        if (aRoam.IsBack || !PlanRoam(aSide, aRoam.Start, aRoam))
        {
            aRoam.IsBack = false;
            HomeByRoam(aSide, aHome, aRoam);
            if (aRoam.Start == aHome)
                return Step::kHome;
            aRoam.Next = 1;
        }
        aRoam.Place = aRoam.Places[aRoam.Next];
        aRoam.Way = 0.;
    }
    if (aRoam.Looks > 0.)
    {
        aRoam.Looks -= aSeconds;
        if (aRoam.Looks > 0.)
            return Step::kLooks;
        if (!cOn())
            return Step::kHome;
        return Step::kGoes;
    }
    const BattleRoad* pRoad = BattleRoad::Of(aRoam.Start, aRoam.Place);
    const double cLength = pRoad ? pRoad->GetLength() : 0.;
    const bool cStays = !aRoam.IsBack && aRoam.Next < aRoam.Stays.size() && aRoam.Stays[aRoam.Next];
    const double cStops = cStays ? std::max(cLength - kKeepsOff, cLength / 2.) : cLength;
    aRoam.Way += aSpeed * aSeconds;
    if (aRoam.Way < cStops)
        return Step::kGoes;
    aRoam.Way = cStops;
    if (cStays)
    {
        aRoam.Looks = aRoam.Place < BattleGround::All().size() ? kLooksAtCity : kLooksAtTown;
        return Step::kLooks;
    }
    return cOn() ? Step::kGoes : Step::kHome;
}

std::string War::WordsFor(const Roam& acRoam) noexcept
{
    std::string all;
    for (const uint8_t cHold : acRoam.Holds)
        all += std::string(all.empty() ? "" : acRoam.Holds.size() > 1 && cHold == acRoam.Holds.back() ? " and " : ", ") + NameOf(cHold);
    return "the land of " + all;
}

// ---- Spies --------------------------------------------------------------------------------------------------------------------

bool War::SendScouts(uint8_t aSide, size_t aFrom, const std::vector<size_t>& acPlaces, uint32_t aCount, uint8_t aAvoids, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || aFrom >= BattleRoad::kPlaces || HolderOf(aFrom) != aSide)
        return cNo("they have to come from one of your own places");
    Roam round;
    round.Start = aFrom;
    round.Avoids = aAvoids;
    for (const size_t cPlace : acPlaces)
    {
        if (const size_t cHold = TerritoryOf(cPlace); cHold < BattleGround::All().size() && std::find(round.Holds.begin(), round.Holds.end(), static_cast<uint8_t>(cHold)) == round.Holds.end())
            round.Holds.push_back(static_cast<uint8_t>(cHold));
    }
    if (round.Holds.empty())
        return cNo("nobody has told them which land to look at");
    HaveSpies(aSide, aFrom, aCount, acPlayer);
    std::vector<Spy*> ready;
    for (Spy& spy : m_spies)
    {
        if (ready.size() < std::max(aCount, 1u) && spy.Side == aSide && spy.Is == Spy::State::kWaits && spy.From == aFrom)
            ready.push_back(&spy);
    }
    if (ready.empty())
        return cNo(std::string("no spy waits at ") + NameOf(aFrom) + ", buy one first");
    Roam whole = round;
    if (!PlanRoam(aSide, aFrom, whole))
        return cNo(aAvoids ? "there's nothing in " + WordsFor(round) + " they can get to and stay out of the land you want them to keep out of" : "there's nothing in " + WordsFor(round) + " that isn't yours or a friend's");
    size_t looks = static_cast<size_t>(std::count(whole.Stays.begin(), whole.Stays.end(), uint8_t{1}));
    for (size_t i = 0; i < ready.size(); ++i)
    {
        Spy& spy = *ready[i];
        spy.Goes = round;
        spy.Goes.Part = static_cast<uint8_t>(i);
        spy.Goes.Parts = static_cast<uint8_t>(ready.size());
        spy.IsScout = true;
        spy.Seeks = 0xFF;
        spy.Places.clear();
        spy.Army = 0;
        spy.IsBack = false;
        spy.Start = spy.Place = aFrom;
        spy.Way = 0.;
        spy.Is = Spy::State::kTravels;
    }
    if (!acPlayer.empty())
        m_played.insert(aSide);
    m_news.push_back(std::to_string(ready.size()) + (ready.size() == 1 ? " spy of " : " spies of ") + BattleSide::All()[aSide].cpName + (ready.size() == 1 ? " goes" : " go") + " from " + NameOf(aFrom) + " to scout " + WordsFor(round) + ", " + std::to_string(looks) + (looks == 1 ? " place" : " places"));
    aWhyNot = std::to_string(ready.size()) + (ready.size() == 1 ? " goes" : " go") + " round " + WordsFor(round) + ", " + std::to_string(looks) + (looks == 1 ? " place" : " places") + ", again and again until you call them back";
    return true;
}

// Whoever orders one who isn't there pays for him with it
void War::HaveSpies(uint8_t aSide, size_t aFrom, uint32_t aCount, const std::string& acPlayer) noexcept
{
    if (acPlayer.empty())
        return;
    std::string why;
    for (auto left = static_cast<int>(std::max(aCount, 1u)) - static_cast<int>(std::count_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == aSide && acSpy.Is == Spy::State::kWaits && acSpy.From == aFrom; })); left > 0; --left)
    {
        if (!BuySpy(aFrom, acPlayer, why))
            return;
    }
}

void War::WalkScout(Spy& aSpy, double aSeconds) noexcept
{
    const double cSpeed = std::max(std::max(m_rules.Road.Pace, 1.) * (aSpy.Is == Spy::State::kFound ? kRuns : kScoutPace), kRunsAt);
    const auto cStep = GoRoam(aSpy.Side, aSpy.From, aSpy.Goes, cSpeed, aSeconds);
    aSpy.Start = aSpy.Goes.Start;
    aSpy.Place = aSpy.Goes.Place;
    aSpy.Way = aSpy.Goes.Way;
    aSpy.IsBack = aSpy.Goes.IsBack;
    if (cStep == Roam::Step::kHome)
    {
        aSpy.Goes = {};
        aSpy.IsScout = aSpy.IsBack = false;
        aSpy.Is = Spy::State::kWaits;
        aSpy.Start = aSpy.Place = aSpy.From;
        aSpy.Way = aSpy.Seconds = 0.;
        if (const auto cMiddle = MiddleOf(aSpy.From))
            aSpy.X = static_cast<float>(cMiddle->X), aSpy.Y = static_cast<float>(cMiddle->Y);
        return;
    }
    if (aSpy.Is != Spy::State::kFound)
        aSpy.Is = cStep == Roam::Step::kLooks ? Spy::State::kWatches : Spy::State::kTravels;
    if (aSpy.Is == Spy::State::kWatches)
        m_camps[aSpy.Side].Known[aSpy.Place] = {static_cast<double>(DefendersAt(aSpy.Place)), m_hours};
    if (const BattleRoad* pRoad = BattleRoad::Of(aSpy.Start, aSpy.Place))
    {
        const auto cAt = pRoad->At(std::clamp(aSpy.Way, 0., pRoad->GetLength()));
        aSpy.X = static_cast<float>(cAt.X), aSpy.Y = static_cast<float>(cAt.Y);
        aSpy.Seconds = aSpy.Is == Spy::State::kWatches ? std::max(aSpy.Goes.Looks, 0.) : std::max(0., pRoad->GetLength() - aSpy.Way) / cSpeed;
    }
}

// Enemies and those who are nobody's friend kill whoever spies on them, and neither side forgets it
void War::SpyFell(Spy& aSpy, uint8_t aBy, const std::string& acHow) noexcept
{
    aSpy.Is = Spy::State::kDead;
    aSpy.Seconds = kListed;
    aSpy.Hunted = 0.;
    m_shownSpies.erase(aSpy.Id);
    m_news.push_back(acHow);
    if (aBy >= BattleSide::All().size() || aBy == aSpy.Side)
        return;
    Regard(aBy, aSpy.Side, kHeldAgainst, CalledOf(aSpy.Side).Name + " sent a spy among them");
    Regard(aSpy.Side, aBy, kHeldAgainst, CalledOf(aBy).Name + " killed a spy of theirs");
}

bool War::SpyKilled(uint32_t aId, std::optional<uint8_t> aBy) noexcept
{
    const auto it = std::find_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Id == aId; });
    if (it == m_spies.end() || it->Is == Spy::State::kDead)
        return false;
    const std::string cWhose = BattleSide::All()[it->Side].cpName, cWhere = NameOf(it->Place);
    SpyFell(*it, aBy.value_or(0xFF), (aBy ? BattleSide::TheMen(*aBy) + " have killed a spy of " : std::string("somebody has killed a spy of ")) + cWhose + " near " + cWhere);
    return true;
}

// He was noticed: whoever holds that place is after him. Where nobody watches it's clear in a moment how that ends
bool War::RunsForIt(Spy& aSpy, double aSeconds) noexcept
{
    if (aSpy.Hunted <= 0.)
        return false;
    aSpy.Hunted -= aSeconds;
    if (aSpy.Hunted > 0. || m_shownSpies.count(aSpy.Id) || aSpy.HuntedBy >= BattleSide::All().size())
        return false;
    if (std::uniform_real_distribution<double>(0., 1.)(m_random) < kGetsAway)
        return false;
    const uint8_t cBy = aSpy.HuntedBy;
    SpyFell(aSpy, cBy, BattleSide::TheMen(cBy) + " ran down a spy of " + BattleSide::All()[aSpy.Side].cpName + " near " + NameOf(aSpy.Goes.IsBack || aSpy.IsBack ? aSpy.Start : aSpy.Place) + ", he's dead");
    return true;
}

// Whoever watches a place is seen in time: sooner where many stand or a leader sits, twice as soon while its bell rings, hardly in the
// middle of a fight. Only friends let him be
void War::TrySpies(double aHours) noexcept
{
    std::uniform_real_distribution<double> chance(0., 1.);
    for (Spy& spy : m_spies)
    {
        if (spy.Is != Spy::State::kWatches)
            continue;
        const auto cOwner = HolderOf(spy.Place);
        if (!cOwner || *cOwner == spy.Side || GetRelation(spy.Side, *cOwner) == Relation::kAlly)
            continue; // nobody there minds him
        double hourly = kSeen + kSeenEach * DefendersAt(spy.Place);
        if (IsRung(spy.Place))
            hourly *= 2.;
        if (SeatOf(*cOwner) == spy.Place)
            hourly *= 1.5;
        if (IsStormed(spy.Place))
            hourly *= 0.3;
        hourly = std::min(hourly, kSeenMost);
        if (chance(m_random) >= 1. - std::pow(1. - hourly, std::max(aHours, 0.)))
            continue;
        const uint8_t cBy = *cOwner;
        const std::string cWhere = NameOf(spy.Place);
        SetHome(spy);
        spy.Is = Spy::State::kFound;
        spy.Hunted = kHuntedFor;
        spy.HuntedBy = cBy;
        m_news.push_back("a spy of " + std::string(BattleSide::All()[spy.Side].cpName) + " was seen at " + cWhere + ", he runs and " + BattleSide::TheMen(cBy) + " are after him");
    }
    PlanShadows();
}

void War::ShowSpy(uint32_t aId, bool aIsShown) noexcept
{
    if (aIsShown)
        m_shownSpies.insert(aId);
    else
        m_shownSpies.erase(aId);
}

// ---- For those who have a body (BattleShadows.inl) -------------------------------------------------------------------------------

std::optional<BattleRoad::Place> War::ShadowAt(size_t aStart, size_t aPlace, double aWay, double aBefore) const noexcept
{
    const BattleRoad* pRoad = aStart < BattleRoad::kPlaces && aPlace < BattleRoad::kPlaces ? BattleRoad::Of(aStart, aPlace) : nullptr;
    if (!pRoad)
        return std::nullopt;
    return pRoad->At(std::clamp(aWay - aBefore, 0., pRoad->GetLength()));
}

// Who has a body that can't follow so fast waits on the map as well
void War::HoldShadow(uint32_t aId, bool aIsThief, bool aIsHeld) noexcept
{
    const uint32_t cKey = aId | (aIsThief ? 0x80000000u : 0u);
    if (aIsHeld)
        m_heldShadows.insert(cKey);
    else
        m_heldShadows.erase(cKey);
}

void War::FollowShadow(uint32_t aId, bool aIsThief, float aX, float aY) noexcept
{
    // aIsDown: one who goes to a single place walks the same road backwards on the way home
    const auto cGoOn = [&](size_t aStart, size_t aPlace, double& aWay, float& aAtX, float& aAtY, double& aRoams, bool aIsDown) {
        const BattleRoad* pRoad = aStart < BattleRoad::kPlaces && aPlace < BattleRoad::kPlaces ? BattleRoad::Of(aStart, aPlace) : nullptr;
        if (!pRoad)
            return;
        float off = 0.f;
        const double cIs = pRoad->Find(aX, aY, std::max(0., aWay - 500.), std::min(pRoad->GetLength(), aWay + 2500.), &off);
        if ((aIsDown ? cIs >= aWay : cIs <= aWay) || off > 900.f) // behind, or not on this road
            return;
        aWay = aRoams = cIs;
        const auto cAt = pRoad->At(cIs);
        aAtX = static_cast<float>(cAt.X), aAtY = static_cast<float>(cAt.Y);
    };
    if (aIsThief)
    {
        for (Thief& thief : m_thieves)
        {
            if (thief.Id == aId && thief.Hunts)
                cGoOn(thief.Goes.Start, thief.Goes.Place, thief.Way, thief.X, thief.Y, thief.Goes.Way, false);
        }
        return;
    }
    for (Spy& spy : m_spies)
    {
        if (spy.Id == aId && (spy.Is == Spy::State::kTravels || spy.Is == Spy::State::kFound))
            cGoOn(spy.Start, spy.Place, spy.Way, spy.X, spy.Y, spy.Goes.Way, !spy.IsScout && spy.IsBack);
    }
}

void War::ShowHunter(uint32_t aId, bool aIsShown) noexcept
{
    if (aIsShown)
        m_shownHunters.insert(aId);
    else
        m_shownHunters.erase(aId);
}

void War::HideHunter(uint32_t aId) noexcept
{
    for (Thief& thief : m_thieves)
        if (thief.Id == aId && thief.Hunts && thief.Is != Thief::State::kDead)
            thief.Hides = kHidesFor;
}

void War::HunterKilled(uint32_t aId) noexcept
{
    for (Thief& thief : m_thieves)
        if (thief.Id == aId)
            ++thief.Kills;
}

// Somebody has seen through him, in front of a player: from here on the games say how it ends
void War::SpySeen(uint32_t aId, uint8_t aBy) noexcept
{
    const auto it = std::find_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Id == aId; });
    if (it == m_spies.end() || it->Is == Spy::State::kDead || it->Is == Spy::State::kWaits || aBy >= BattleSide::All().size())
        return;
    if (it->Hunted <= 0.)
        m_news.push_back("a spy of " + std::string(BattleSide::All()[it->Side].cpName) + " was seen near " + NameOf(it->Place) + ", he runs and " + BattleSide::TheMen(aBy) + " are after him");
    if (!it->IsBack)
        SetHome(*it);
    it->Is = Spy::State::kFound;
    it->Hunted = kHuntedFor;
    it->HuntedBy = aBy;
}

// ---- Thieves who hunt -----------------------------------------------------------------------------------------------------------

bool War::SendHunters(uint8_t aSide, size_t aFrom, const std::vector<size_t>& acPlaces, uint32_t aCount, uint8_t aAvoids, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    if (aSide >= BattleSide::All().size() || aFrom >= BattleRoad::kPlaces || HolderOf(aFrom) != aSide)
        return cNo("they have to come from one of your own places");
    Roam round;
    round.Start = aFrom;
    round.Avoids = aAvoids;
    round.IsAnywhere = true;
    for (const size_t cPlace : acPlaces)
    {
        if (const size_t cHold = TerritoryOf(cPlace); cHold < BattleGround::All().size() && std::find(round.Holds.begin(), round.Holds.end(), static_cast<uint8_t>(cHold)) == round.Holds.end())
            round.Holds.push_back(static_cast<uint8_t>(cHold));
    }
    if (round.Holds.empty())
        return cNo("nobody has told them where to hunt");
    std::vector<Thief*> ready;
    for (Thief& thief : m_thieves)
    {
        if (ready.size() < std::max(aCount, 1u) && thief.Side == aSide && thief.Is == Thief::State::kWaits && thief.From == aFrom)
            ready.push_back(&thief);
    }
    if (ready.empty())
        return cNo(std::string("no thief waits at ") + NameOf(aFrom) + ", buy one first");
    Roam whole = round;
    if (!PlanRoam(aSide, aFrom, whole))
        return cNo("there's no way for them round " + WordsFor(round));
    for (size_t i = 0; i < ready.size(); ++i)
    {
        Thief& thief = *ready[i];
        thief.Goes = round;
        thief.Goes.Part = static_cast<uint8_t>(i);
        thief.Goes.Parts = static_cast<uint8_t>(ready.size());
        thief.Hunts = true;
        thief.Is = Thief::State::kTravels;
        thief.Place = aFrom;
        thief.Way = 0.;
        thief.Squad = 0;
        thief.Knows.clear();
    }
    if (!acPlayer.empty())
        m_played.insert(aSide);
    m_news.push_back(std::to_string(ready.size()) + (ready.size() == 1 ? " thief of " : " thieves of ") + BattleSide::All()[aSide].cpName + (ready.size() == 1 ? " hunts" : " hunt") + " spies and couriers in " + WordsFor(round));
    aWhyNot = std::to_string(ready.size()) + (ready.size() == 1 ? " goes" : " go") + " after spies and couriers in " + WordsFor(round) + " until you call them back";
    return true;
}

// Whether he has been taken care of here
bool War::WalkHunter(Thief& aThief, double aSeconds) noexcept
{
    if (!aThief.Hunts || aThief.Is == Thief::State::kDead || aThief.Is == Thief::State::kWaits)
        return false;
    for (auto& [who, seconds] : aThief.Knows)
        seconds -= aSeconds;
    std::erase_if(aThief.Knows, [](const auto& acOne) { return acOne.second <= 0.; });
    if (aThief.Is == Thief::State::kLeaves && !aThief.Goes.IsBack)
        HomeByRoam(aThief.Side, aThief.From, aThief.Goes);
    if ((aThief.Hides -= aSeconds) > 0.) // off the road, until they're past
        return true;
    aThief.Hides = 0.;
    if (m_heldShadows.count(aThief.Id | 0x80000000u))
        return true;
    const double cSpeed = std::max(std::max(m_rules.Road.Pace, 1.) * kThiefPace, kRunsAt);
    const auto cStep = GoRoam(aThief.Side, aThief.From, aThief.Goes, cSpeed, aSeconds);
    aThief.Place = aThief.Goes.Place;
    aThief.Way = aThief.Goes.Way;
    aThief.Is = aThief.Goes.IsBack ? Thief::State::kLeaves : Thief::State::kTravels;
    if (cStep == Roam::Step::kHome)
    {
        aThief.Goes = {};
        aThief.Hunts = false;
        aThief.Is = Thief::State::kWaits;
        aThief.Place = aThief.From;
        aThief.Way = aThief.Seconds = 0.;
        aThief.Got.clear();
        if (const auto cMiddle = MiddleOf(aThief.From))
            aThief.X = static_cast<float>(cMiddle->X), aThief.Y = static_cast<float>(cMiddle->Y);
        return true;
    }
    const auto cHolder = HolderOf(aThief.Place);
    if (cStep == Roam::Step::kLooks && cHolder && *cHolder != aThief.Side) // they keep their eyes open too
        m_camps[aThief.Side].Known[aThief.Place] = {static_cast<double>(DefendersAt(aThief.Place)), m_hours};
    if (const BattleRoad* pRoad = BattleRoad::Of(aThief.Goes.Start, aThief.Goes.Place))
    {
        const auto cAt = pRoad->At(std::clamp(aThief.Way, 0., pRoad->GetLength()));
        aThief.X = static_cast<float>(cAt.X), aThief.Y = static_cast<float>(cAt.Y);
        aThief.Seconds = std::max(0., pRoad->GetLength() - aThief.Way) / cSpeed;
    }
    return true;
}

// Once a second, with everybody who is on the roads. The numbers of the couriers they've killed, and whose thief it was
std::vector<std::pair<uint32_t, uint8_t>> War::HuntOnRoads(const std::vector<Traveller>& acCouriers, const std::vector<Traveller>& acSoldiers) noexcept
{
    std::vector<std::pair<uint32_t, uint8_t>> killed;
    std::uniform_real_distribution<double> chance(0., 1.);
    for (Thief& thief : m_thieves)
    {
        if (!thief.Hunts || thief.Is != Thief::State::kTravels || thief.Hides > 0.)
            continue;
        const auto cIsFriend = [&](uint8_t aSide) { return aSide == thief.Side || GetRelation(thief.Side, aSide) == Relation::kAlly; };
        const auto cAway = [&](double aX, double aY) { return std::hypot(aX - thief.X, aY - thief.Y); };
        double soldiers = 0.;
        for (const Traveller& one : acSoldiers)
            soldiers += !cIsFriend(one.Side) && cAway(one.X, one.Y) < kKeepsAway ? one.Men : 0;
        for (const Army& army : m_armies)
        {
            const auto cHead = army.Is <= State::kSiege && army.Waits <= 0. && army.Walk.IsOn() && !cIsFriend(army.Side) ? army.Walk.Head() : std::nullopt;
            soldiers += cHead && cAway(cHead->X, cHead->Y) < kKeepsAway ? army.Walk.GetAlive() : 0;
        }
        if (soldiers >= kHeavy)
        {
            thief.Hides = kHidesFor;
            continue;
        }
        const bool cIsShown = m_shownHunters.count(thief.Id) != 0;
        for (Spy& spy : m_spies)
        {
            const uint32_t cKey = spy.Id | 0x80000000u;
            if (spy.Is == Spy::State::kDead || spy.Is == Spy::State::kWaits || cIsFriend(spy.Side) || cAway(spy.X, spy.Y) > kNotices || (cIsShown && m_shownSpies.count(spy.Id)) || !thief.Knows.emplace(cKey, kKnowsHim).second)
                continue;
            const std::string cWhose = BattleSide::All()[thief.Side].cpName, cHis = BattleSide::All()[spy.Side].cpName, cWhere = NameOf(PlaceNear(BattleRoad::Place{thief.X, thief.Y, 0.f}));
            const double cLuck = chance(m_random);
            if (cLuck < kSpyFights)
            {
                ThiefFell(thief.Id);
                m_news.push_back("a spy of " + cHis + " has killed a thief of " + cWhose + " who was after him near " + cWhere);
                Regard(spy.Side, thief.Side, kHeldAgainst, CalledOf(thief.Side).Name + " sent a thief after their spy");
                break;
            }
            if (cLuck < kSpyFights + kSpyRuns)
            {
                m_news.push_back("a spy of " + cHis + " ran from a thief of " + cWhose + " near " + cWhere);
                continue;
            }
            const uint8_t cBy = thief.Side;
            SpyFell(spy, cBy, "a thief of " + cWhose + " has killed a spy of " + cHis + " near " + cWhere);
            ++thief.Kills;
        }
        if (thief.Is != Thief::State::kTravels)
            continue;
        for (const Traveller& one : acCouriers)
        {
            if (cIsFriend(one.Side) || cAway(one.X, one.Y) > kNotices || one.IsSeen || std::any_of(killed.begin(), killed.end(), [&](const auto& acOne) { return acOne.first == one.Id; }) || !thief.Knows.emplace(one.Id & 0x7FFFFFFFu, kKnowsHim).second)
                continue;
            if (chance(m_random) < kRiderRuns)
                continue;
            const std::string cWhere = NameOf(PlaceNear(BattleRoad::Place{thief.X, thief.Y, 0.f}));
            killed.emplace_back(one.Id, thief.Side);
            ++thief.Kills;
            m_news.push_back(std::string("a thief of ") + BattleSide::All()[thief.Side].cpName + " has killed a courier of " + BattleSide::All()[one.Side].cpName + " near " + cWhere);
            CourierFell(one.Side, thief.Side);
        }
    }
    return killed;
}

void War::CourierFell(uint8_t aSide, uint8_t aBy) noexcept
{
    if (aSide >= BattleSide::All().size() || aBy >= BattleSide::All().size() || aSide == aBy)
        return;
    Regard(aSide, aBy, kHeldAgainst, CalledOf(aBy).Name + " killed a courier of theirs");
    Regard(aBy, aSide, kHeldAgainst, CalledOf(aSide).Name + " rode over their land with secret orders");
}

// ---- What the leaders do whom nobody plays ------------------------------------------------------------------------------------

void War::PlanShadows() noexcept
{
    if (!m_treasury.IsOn())
        return;
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (m_played.count(side) || BattleSide::All()[side].Decides || IsBeaten(side))
            continue;
        if (const auto it = m_shadowsAsked.find(side); it != m_shadowsAsked.end() && m_hours < it->second)
            continue;
        const size_t cSeat = SeatOf(side);
        if (cSeat >= BattleRoad::kPlaces || HolderOf(cSeat) != side || IsStormed(cSeat))
            continue;
        const double cChest = m_treasury.Of(side).Chest;
        std::string why;
        // The land next to theirs where most belongs to somebody they fight: one man goes round it, and keeps out of what is none of his business
        const bool cHasScout = std::any_of(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == side && acSpy.IsScout && acSpy.Is != Spy::State::kDead; });
        if (!cHasScout && cChest >= kScoutsFrom)
        {
            size_t best = BattleRoad::kPlaces;
            double nearest = 1e17;
            for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
            {
                const auto cHolder = HolderOf(place);
                const BattleRoad* pRoad = cHolder && *cHolder != side && GetRelation(side, *cHolder) == Relation::kEnemy ? BattleRoad::Of(cSeat, place) : nullptr;
                if (pRoad && pRoad->GetLength() * (m_camps[side].Goal == place ? 0.3 : 1.) < nearest)
                    nearest = pRoad->GetLength() * (m_camps[side].Goal == place ? 0.3 : 1.), best = place;
            }
            const bool cWaits = std::any_of(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == side && acSpy.From == cSeat && acSpy.Is == Spy::State::kWaits; });
            if (best < BattleRoad::kPlaces && (cWaits || BuySpy(cSeat, {}, why)) && !SendScouts(side, cSeat, {best}, 1, kOfNeutrals, {}, why))
                SendScouts(side, cSeat, {best}, 1, 0, {}, why);
            m_shadowsAsked[side] = m_hours + kThinksAgain;
        }
        // And with much more gold a thief watches the roads around home
        const bool cHasHunter = std::any_of(m_thieves.begin(), m_thieves.end(), [&](const Thief& acThief) { return acThief.Side == side && acThief.Hunts && acThief.Is != Thief::State::kDead; });
        if (!cHasHunter && cChest >= kHuntsFrom)
        {
            const bool cWaits = std::any_of(m_thieves.begin(), m_thieves.end(), [&](const Thief& acThief) { return acThief.Side == side && acThief.From == cSeat && acThief.Is == Thief::State::kWaits; });
            if (cWaits || BuyThief(cSeat, {}, why))
                SendHunters(side, cSeat, {cSeat}, 1, kOfEnemies, {}, why);
            m_shadowsAsked[side] = m_hours + kThinksAgain;
        }
    }
}

// ---- The save -----------------------------------------------------------------------------------------------------------------

// Behind the lines of all spies and thieves: "round spy|thief <id> <keeps out of> <part> <parts> <home> <where he set out last> <holds>"
std::string War::WriteRoams(const std::function<std::string(size_t)>& acWordOf) const noexcept
{
    std::string text;
    const auto cLine = [&](const char* acpWho, uint32_t aId, const Roam& acRoam) {
        text += std::string("round ") + acpWho + " " + std::to_string(aId) + " " + std::to_string(acRoam.Avoids) + " " + std::to_string(acRoam.Part) + " " + std::to_string(acRoam.Parts) + " " + (acRoam.IsBack ? "1 " : "0 ") + acWordOf(acRoam.Start);
        for (const uint8_t cHold : acRoam.Holds)
            text += " " + std::to_string(cHold);
        text += "\n";
    };
    for (const Spy& spy : m_spies)
    {
        if (spy.IsScout && spy.Is != Spy::State::kDead)
            cLine("spy", spy.Id, spy.Goes);
    }
    for (const Thief& thief : m_thieves)
    {
        if (thief.Hunts && thief.Is != Thief::State::kDead)
            cLine("thief", thief.Id, thief.Goes);
    }
    return text;
}

bool War::ReadRoam(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlaceOf) noexcept
{
    if (acWord.size() < 2 || acWord[0] != "round")
        return false;
    if (acWord.size() < 9)
        return true;
    const auto cNumber = [&](size_t aAt) { return static_cast<uint32_t>(std::strtoul(acWord[aAt].c_str(), nullptr, 10)); };
    Roam round;
    round.Avoids = static_cast<uint8_t>(cNumber(3) & 7u);
    round.Part = static_cast<uint8_t>(std::min(cNumber(4), 5u));
    round.Parts = static_cast<uint8_t>(std::clamp(cNumber(5), 1u, 6u));
    round.IsBack = cNumber(6) != 0;
    round.Start = round.Place = acPlaceOf(acWord[7]);
    for (size_t i = 8; i < acWord.size(); ++i)
    {
        if (cNumber(i) < BattleGround::All().size())
            round.Holds.push_back(static_cast<uint8_t>(cNumber(i)));
    }
    if (round.Start >= BattleRoad::kPlaces || round.Holds.empty())
        return true;
    if (acWord[1] == "spy")
    {
        const auto it = std::find_if(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Id == cNumber(2); });
        if (it == m_spies.end())
            return true;
        it->IsScout = true;
        it->Goes = std::move(round);
        it->Start = it->Place = it->Goes.Start;
        it->Is = Spy::State::kTravels;
    }
    else
    {
        const auto it = std::find_if(m_thieves.begin(), m_thieves.end(), [&](const Thief& acThief) { return acThief.Id == cNumber(2); });
        if (it == m_thieves.end())
            return true;
        round.IsAnywhere = true;
        it->Hunts = true;
        it->Goes = std::move(round);
        it->Place = it->Goes.Start;
        it->Is = it->Goes.IsBack ? Thief::State::kLeaves : Thief::State::kTravels;
    }
    return true;
}
