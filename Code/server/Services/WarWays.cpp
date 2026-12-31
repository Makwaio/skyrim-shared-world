#include "War.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

// Several ways to one place (30/12 22:19 Bangkok: "So that there are multiple attack routes that can be built to that location").
// Two of them are different when they come to different gates, or from different sides where there's no gate. Whoever leads weighs how
// long each one is, who sits beside it, whether they're seen in time, and how many wait where it comes in
namespace
{
constexpr double kLongest = 1.6;       // times the usual road, and kSpare more
constexpr double kSpare = 8000.;
constexpr double kLastPiece = 9000.;   // of a road, where it's looked at which gate it comes to
constexpr double kThroughIt = 20000.;  // and whether it goes through the place first
constexpr float kAtGate = 3000.f;
constexpr double kBeforeIt = 2600.;    // and from which side
constexpr float kBeside = 6500.f;      // whoever sits so close to a road comes out at them
constexpr float kSees = 3000.f;        // and a watch post sees them
constexpr double kStep = 2500.;
constexpr double kNew = 36.;           // hours until nobody expects them any more where somebody came in the last time

float Off(double aX, double aY, double aToX, double aToY) noexcept
{
    return static_cast<float>(std::hypot(aX - aToX, aY - aToY));
}

// The least distance of a road from a spot, on a part of it
float OffRoad(const BattleRoad& acRoad, double aX, double aY, double aFrom, double aTo) noexcept
{
    float best = 1e9f;
    for (double way = std::max(aFrom, 0.); way <= aTo; way += kStep)
    {
        const auto cAt = acRoad.At(way);
        best = std::min(best, Off(cAt.X, cAt.Y, aX, aY));
    }
    return best;
}
} // namespace

// Which gate a road comes to: its number, or kOpenSide and one of eight sides, or kNoSide
uint8_t War::EntranceOf(const BattleRoad& acRoad, size_t aGoal) noexcept
{
    const double cEnd = acRoad.GetLength();
    const CityGate* pBest = nullptr;
    // Where it ends counts, it may come by another gate before
    const auto cAt = acRoad.At(cEnd);
    float best = kAtGate;
    for (const CityGate& gate : CityGate::Of(aGoal))
    {
        const float cOff = Off(cAt.X, cAt.Y, gate.Outside.X, gate.Outside.Y);
        if (cOff < best)
            best = cOff, pBest = &gate;
    }
    // Not through another one before, there's a place that no road goes around
    constexpr double kThrough = 260., kPast = 450.;
    for (double way = std::max(0., cEnd - kThroughIt); way + kPast < cEnd; way += 150.)
    {
        const auto cHere = acRoad.At(way);
        for (const CityGate& gate : CityGate::Of(aGoal))
        {
            if (&gate == pBest || gate.IsWall || Off(cHere.X, cHere.Y, gate.At.X, gate.At.Y) > kThrough)
                continue;
            const auto cPast = acRoad.At(way + kPast);
            if (!gate.IsOutside(cPast.X, cPast.Y) && Off(cPast.X, cPast.Y, gate.Inside.X, gate.Inside.Y) < kPast * 1.5)
                return gate.Number;
        }
    }
    // Inside of it: the last gate it went through
    for (const CityGate& gate : pBest ? std::span<const CityGate>{} : CityGate::Of(aGoal))
    {
        float off = 1e9f;
        static_cast<void>(acRoad.Find(static_cast<float>(gate.Outside.X), static_cast<float>(gate.Outside.Y), std::max(0., cEnd - kLastPiece), cEnd, &off));
        if (off < best)
            best = off, pBest = &gate;
    }
    if (pBest)
        return pBest->Number;
    const auto cMiddle = MiddleOf(aGoal);
    if (!cMiddle)
        return kNoSide;
    const auto cBefore = acRoad.At(std::max(0., cEnd - kBeforeIt));
    const double cTurn = std::atan2(cBefore.X - cMiddle->X, cBefore.Y - cMiddle->Y); // 0 is north, on to the east
    return static_cast<uint8_t>(kOpenSide + (static_cast<int>(std::lround(cTurn / 0.7853981634)) + 8) % 8);
}

std::string War::EntranceName(size_t aPlace, uint8_t aEntrance)
{
    static constexpr const char* kSides[]{"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
    if (aEntrance >= kOpenSide && aEntrance < kOpenSide + 8)
        return std::string("the ") + kSides[aEntrance - kOpenSide];
    const auto cGates = CityGate::Of(aPlace);
    const auto cGate = std::find_if(cGates.begin(), cGates.end(), [&](const CityGate& acOne) { return acOne.Number == aEntrance; });
    if (cGate == cGates.end())
        return "the road";
    // "Riverwood south" is the south gate, "Harkfall West Gate" the West Gate, "Lampstair The Warm Gate" the Warm Gate
    std::string name = cGate->cpName ? cGate->cpName : "";
    const std::string cPlace = NameOf(aPlace);
    if (name.starts_with(cPlace))
        name.erase(0, std::min(name.size(), cPlace.size() + 1));
    if (name.starts_with("The ") || name.starts_with("the "))
        name.erase(0, 4);
    if (name.empty())
        return cGates.size() > 1 ? "the main gate" : "the gate";
    const bool cIsNamed = name.find("Gate") != std::string::npos || name.find("gate") != std::string::npos || name.find("Door") != std::string::npos || name.find("Arch") != std::string::npos;
    return "the " + name + (cIsNamed ? "" : " gate");
}

std::string War::OverText(const std::vector<uint8_t>& acVia, size_t aTo)
{
    std::vector<std::string> over;
    std::string gate;
    for (const uint8_t cPlace : acVia)
    {
        if (cPlace >= BattleRoad::kInto)
            gate = " to " + EntranceName(aTo, static_cast<uint8_t>(cPlace - BattleRoad::kInto));
        else
            over.push_back(NameOf(cPlace));
    }
    std::string text;
    for (size_t i = 0; i < over.size(); ++i)
        text += (i ? i + 1 < over.size() ? ", " : " and " : " over ") + over[i];
    return text + gate;
}

std::vector<War::Approach> War::WaysTo(uint8_t aSide, size_t aFrom, size_t aGoal, uint32_t aMen) const noexcept
{
    std::vector<Approach> all;
    const BattleRoad* pUsual = aFrom < BattleRoad::kPlaces && aGoal < BattleRoad::kPlaces && aFrom != aGoal ? BattleRoad::Of(aFrom, aGoal) : nullptr;
    if (!pUsual || aSide >= BattleSide::All().size())
        return all;
    const double cPace = std::max(m_rules.Road.Pace, 1.), cMost = pUsual->GetLength() * kLongest + kSpare, cMen = std::max(1., static_cast<double>(aMen));
    const auto cThinks = [&](size_t aPlace) { return IsKnown(aSide, aPlace) ? static_cast<double>(m_camps[aSide].Known.at(aPlace).Men) : TownAt(aPlace) ? static_cast<double>(MostGuards(aPlace)) + 8. : 10.; };
    // The enemies who sit somewhere on the map, once for all the roads
    struct Foe
    {
        double X{}, Y{}, Men{};
    };
    std::vector<Foe> foes;
    const auto cIsFoe = [&](size_t aPlace) {
        const auto cHolder = HolderOf(aPlace);
        return cHolder && *cHolder != aSide && GetRelation(aSide, *cHolder) == Relation::kEnemy;
    };
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cMiddle = place != aGoal && place != aFrom && cIsFoe(place) ? MiddleOf(place) : std::nullopt;
        if (cMiddle)
            foes.push_back({static_cast<double>(cMiddle->X), static_cast<double>(cMiddle->Y), cThinks(place)});
    }
    // First by length alone: the shortest one for every way in
    std::map<uint8_t, Approach> best;
    const auto cAdd = [&](std::vector<uint8_t> aVia, double aLength, uint8_t aEntrance) {
        const auto [it, isNew] = best.try_emplace(aEntrance);
        if (!isNew && (it->second.IsUsual || it->second.Length <= aLength)) // the usual one stays, also where another is a little shorter
            return;
        it->second.IsUsual = aVia.empty();
        it->second.Via = std::move(aVia);
        it->second.Length = aLength;
        it->second.Gate = aEntrance;
    };
    const uint8_t cUsual = EntranceOf(*pUsual, aGoal);
    cAdd({}, pUsual->GetLength(), cUsual);
    const auto cGates = CityGate::Of(aGoal);
    for (const CityGate& gate : cGates)
    {
        if (gate.Number == cUsual || !BattleRoad::HasInto(aGoal, gate.Number))
            continue;
        const std::vector<uint8_t> cVia{static_cast<uint8_t>(BattleRoad::kInto + gate.Number)};
        const BattleRoad* pRoad = BattleRoad::Along(aFrom, cVia, aGoal);
        if (pRoad && pRoad->GetLength() < cMost && EntranceOf(*pRoad, aGoal) == gate.Number)
            cAdd(cVia, pRoad->GetLength(), gate.Number);
    }
    for (size_t over = 0; over < BattleRoad::kPlaces; ++over)
    {
        if (over == aFrom || over == aGoal || cIsFoe(over))
            continue;
        const BattleRoad *pTo = BattleRoad::Of(aFrom, over), *pOn = pTo && pTo->GetLength() < cMost ? BattleRoad::Of(over, aGoal) : nullptr;
        if (pOn && pTo->GetLength() + pOn->GetLength() < cMost)
            cAdd({static_cast<uint8_t>(over)}, pTo->GetLength() + pOn->GetLength(), EntranceOf(*pOn, aGoal));
    }
    // What the garrison can put at each of them: most of them where they expect somebody, at the usual road and where it was the last time
    const double cThere = cThinks(aGoal), cParts = std::max<double>(1., static_cast<double>(std::max(cGates.size(), best.size())));
    const auto cLast = m_cameIn.find(static_cast<uint8_t>(aGoal));
    for (auto& [entrance, way] : best)
    {
        way.Seconds = way.Length / cPace;
        if (const BattleRoad* pRoad = BattleRoad::Along(aFrom, way.Via, aGoal))
        {
            // What lies around the goal is the same for all of them
            for (const Foe& foe : foes)
            {
                if (OffRoad(*pRoad, foe.X, foe.Y, 0., pRoad->GetLength() - kLastPiece) > kBeside)
                    continue;
                way.Danger += foe.Men / cMen;
                way.Seen += 0.2;
            }
            for (const BattleRoad::Watch& watch : BattleRoad::Watches(aGoal))
                way.Seen += OffRoad(*pRoad, watch.At.X, watch.At.Y, std::max(0., pRoad->GetLength() - 25000.), pRoad->GetLength()) < kSees ? 0.3 : 0.;
        }
        way.Danger = std::min(1., way.Danger);
        way.Seen = std::min(1., way.Seen);
        const auto cGate = std::find_if(cGates.begin(), cGates.end(), [&](const CityGate& acOne) { return acOne.Number == entrance; });
        if (cGate != cGates.end() && m_gates.Of(cGate->GetIndex()).IsThere)
        {
            way.IsShut = m_gates.Of(cGate->GetIndex()).Is == Gates::State::kShut;
            way.IsBroken = m_gates.Of(cGate->GetIndex()).Is == Gates::State::kBroken;
        }
        const bool cIsAgain = cLast != m_cameIn.end() && cLast->second.first == entrance && m_hours - cLast->second.second < kNew;
        way.Held = std::min(cThere, cThere / cParts * (way.IsUsual ? 1.6 : 0.7) * (cIsAgain ? 1.5 : 1.));
        way.Score = 1. - 0.42 * std::max(0., way.Length / pUsual->GetLength() - 1.) - 0.5 * way.Danger - 0.25 * way.Seen - 0.4 * std::min(1., way.Held / cMen) + (way.IsBroken ? 0.25 : 0.);
        all.push_back(way);
    }
    std::sort(all.begin(), all.end(), [](const Approach& acOne, const Approach& acOther) { return acOne.Score > acOther.Score; });
    if (all.size() > kMostWays)
    {
        // The usual one is always among them
        const auto it = std::find_if(all.begin() + kMostWays, all.end(), [](const Approach& acOne) { return acOne.IsUsual; });
        if (it != all.end())
            all[kMostWays - 1] = *it;
        all.resize(kMostWays);
    }
    return all;
}

// The way they go when nobody has told them: the best one, now and then the second, or everybody would know it
std::optional<War::Approach> War::PickWay(uint8_t aSide, size_t aFrom, size_t aGoal, uint32_t aMen) noexcept
{
    if (!m_rules.LeadersPlan)
        return std::nullopt;
    auto ways = WaysTo(aSide, aFrom, aGoal, aMen);
    if (ways.empty())
        return std::nullopt;
    if (ways.size() > 1 && ways[0].Score - ways[1].Score < 0.2 && std::uniform_real_distribution<double>(0., 1.)(m_random) < 0.5)
        std::swap(ways[0], ways[1]);
    return ways.front();
}

void War::ComeIn(const Army& acArmy) noexcept
{
    if (acArmy.Walk.IsOn() && acArmy.To < BattleRoad::kPlaces)
        m_cameIn[static_cast<uint8_t>(acArmy.To)] = {EntranceOf(acArmy.Walk.GetRoad(), acArmy.To), m_hours};
}

const CityGate* War::GateBefore(const Army& acArmy) const noexcept
{
    if (acArmy.To >= BattleRoad::kPlaces || !acArmy.Walk.IsOn())
        return nullptr;
    const uint8_t cNumber = EntranceOf(acArmy.Walk.GetRoad(), acArmy.To);
    for (const CityGate& gate : CityGate::Of(acArmy.To))
    {
        if (gate.Number == cNumber && m_gates.Of(gate.GetIndex()).IsThere)
            return &gate;
    }
    return nullptr;
}

// Who holds a place stands at every way in, most of them at the usual one. When two come at the same time, or somebody comes where nobody
// has thought of it, fewer of them stand in the right spot
double War::GuardedAt(size_t aPlace) const noexcept
{
    constexpr double kTwoGates = 0.82, kUnexpected = 0.9, kPart = 0.25;
    std::map<uint8_t, double> came;
    double all = 0.;
    bool isExpected = false;
    for (const Army& army : m_armies)
    {
        if (army.To != aPlace || army.Is != State::kSiege || !army.Walk.IsOn())
            continue;
        const double cMen = army.Walk.GetAlive();
        came[EntranceOf(army.Walk.GetRoad(), aPlace)] += cMen;
        all += cMen;
        isExpected = isExpected || army.Via.empty();
    }
    const auto cMany = std::count_if(came.begin(), came.end(), [&](const auto& acOne) { return acOne.second >= all * kPart; });
    return all <= 0. ? 1. : cMany > 1 ? kTwoGates : isExpected ? 1. : kUnexpected;
}
