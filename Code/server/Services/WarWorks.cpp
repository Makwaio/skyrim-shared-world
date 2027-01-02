// A commander goes round and repairs what is broken, one place after the other (31/12/2026 14:31): "army repair <army> <spot.spot..>".
// Without him it's done by whoever sits in the barracks there and by the groups of auto patrol (KeepWorks). Members of War, like Strategy.cpp
#include <Services/War.h>

#include <Structs/BattleRoad.h>
#include <Structs/LookoutPlaces.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
constexpr float kOffRoad = 10000.f;     // so far from their road they can be when they turn to another one
constexpr float kAtFoot = 900.f;       // or to the beginning of the footpath up to it
constexpr double kAtTop = 60.;         // of a footpath
constexpr float kByTower = 3200.f;      // a road that comes this close to a tower leads there
constexpr double kStaysAtMost = 2400.;  // seconds at one of them, then what is left there has to wait
constexpr double kSurelyWhole = 6.;     // seconds nothing is broken there any more
constexpr double kFourPutUp = 240.;     // seconds four men need for a tower
constexpr size_t kClosest = 12, kLegs = 4;

double Off(double aX, double aY, double aOtherX, double aOtherY) noexcept
{
    return std::hypot(aX - aOtherX, aY - aOtherY);
}

// The road to that place which runs closest by where they stand
const BattleRoad* RoadTo(double aX, double aY, size_t aFirst, size_t aTo, size_t& aFrom) noexcept
{
    const BattleRoad* pBest = nullptr;
    float best = kOffRoad;
    for (size_t i = 0; i <= BattleRoad::kPlaces; ++i)
    {
        const size_t cFrom = i ? i - 1 : aFirst;
        const BattleRoad* pRoad = cFrom < BattleRoad::kPlaces && cFrom != aTo ? BattleRoad::Of(cFrom, aTo) : nullptr;
        if (!pRoad)
            continue;
        float off = 0.f;
        static_cast<void>(pRoad->Find(static_cast<float>(aX), static_cast<float>(aY), 0., pRoad->GetLength(), &off));
        if (off < best)
        {
            best = off, pBest = pRoad, aFrom = cFrom;
            if (!i || off < 300.f)
                break;
        }
    }
    return pBest;
}
} // namespace

const War::Outpost* War::TowerAt(const WorkSpot& acSpot) const noexcept
{
    const auto it = std::find_if(m_outposts.begin(), m_outposts.end(), [&](const Outpost& acOne) { return acSpot.IsTower() && acOne.Place == acSpot.Tower; });
    return it == m_outposts.end() ? nullptr : &*it;
}

bool War::IsBroken(uint8_t aSide, const WorkSpot& acSpot) const noexcept
{
    if (acSpot.Meet)
    {
        const Meeting* pMeeting = MeetingAt(acSpot);
        return pMeeting && pMeeting->Side == aSide;
    }
    if (!acSpot.IsTower())
        return acSpot.Place < BattleRoad::kPlaces && HolderOf(acSpot.Place) == aSide && DamageAt(acSpot.Place);
    const Outpost* pTower = TowerAt(acSpot);
    return pTower && pTower->Side == aSide && (pTower->IsWreck || !pTower->IsBuilt() || pTower->Health < 1. || pTower->Burns > 0.);
}

std::string War::NameOfSpot(const WorkSpot& acSpot) const noexcept
{
    if (const Meeting* pMeeting = MeetingAt(acSpot); acSpot.Meet)
        return (pMeeting && pMeeting->Alone ? std::string("the spot") : std::string("the meeting point")) + (pMeeting ? " by " + PlaceNearTo(pMeeting->X, pMeeting->Y) : std::string());
    const Outpost* pTower = TowerAt(acSpot);
    return acSpot.IsTower() ? pTower ? OutpostName(*pTower) : std::string("a watchtower") : std::string(acSpot.Place < BattleRoad::kPlaces ? NameOf(acSpot.Place) : "nowhere");
}

// What is broken of it. Empty, and why, when there's nothing to do for them
std::vector<War::WorkSpot> War::PickWorks(uint8_t aSide, const std::vector<WorkSpot>& acSpots, std::string& aWhyNot) const noexcept
{
    std::vector<WorkSpot> some;
    for (const WorkSpot& spot : acSpots)
    {
        if (IsBroken(aSide, spot) && std::none_of(some.begin(), some.end(), [&](const WorkSpot& acOne) { return acOne.Place == spot.Place && acOne.Tower == spot.Tower; }))
            some.push_back(spot);
    }
    if (some.empty())
        aWhyNot = acSpots.size() == 1 ? "nothing of yours is broken at " + NameOfSpot(acSpots[0]) : "nothing of yours is broken there";
    return some;
}

uint32_t War::RepairWith(uint32_t aArmy, const std::vector<WorkSpot>& acSpots, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const Army* pArmy = Find(aArmy);
    if (!pArmy || pArmy->Is > State::kSiege || !pArmy->Walk.IsOn())
    {
        aWhyNot = "those men aren't out any more";
        return 0;
    }
    Change change{};
    change.IsWorks = true;
    if (!acSpots.empty())
    {
        change.Works = PickWorks(pArmy->Side, acSpots, aWhyNot);
        if (change.Works.empty())
            return 0;
    }
    else if (pArmy->Works.empty())
    {
        aWhyNot = "they don't repair anything";
        return 0;
    }
    return RideAfter(aArmy, std::move(change), acPlayer, aWhyNot);
}

// Men from the barracks with a commander, only for that
uint32_t War::SendWorkers(uint8_t aSide, uint8_t aFrom, const Kinds& acMen, const std::vector<WorkSpot>& acSpots, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const std::vector<WorkSpot> cWorks = PickWorks(aSide, acSpots, aWhyNot);
    if (cWorks.empty())
        return 0;
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return 0u;
    };
    if (aFrom >= BattleRoad::kPlaces || HolderOf(aFrom) != aSide || IsStormed(aFrom))
        return cNo("nobody can leave there now");
    return SendOut(aSide, aFrom, acMen, cWorks, acPlayer, aWhyNot);
}

uint32_t War::SendOut(uint8_t aSide, uint8_t aFrom, const Kinds& acMen, const std::vector<WorkSpot>& acWorks, const std::string& acPlayer, std::string& aWhyNot, uint32_t aLeast) noexcept
{
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return 0u;
    };
    const Kinds cMen = PickMen(aSide, aFrom, acMen, WhoCanGo(aSide, aFrom));
    uint32_t count = 0;
    for (const uint16_t cOne : cMen)
        count += cOne;
    if (count < std::max(aLeast, 1u))
        return cNo("too few can leave, the others guard the place");
    // Any road that leads out of there. Where they really go is found right after that
    size_t to = BattleRoad::kPlaces;
    for (const WorkSpot& spot : acWorks)
    {
        if (to == BattleRoad::kPlaces && spot.Place < BattleRoad::kPlaces && spot.Place != aFrom && BattleRoad::Of(aFrom, spot.Place))
            to = spot.Place;
    }
    for (size_t place = 0; place < BattleRoad::kPlaces && to == BattleRoad::kPlaces; ++place)
    {
        if (place != aFrom && HolderOf(place) == aSide && BattleRoad::Of(aFrom, place))
            to = place;
    }
    Army* pArmy = to < BattleRoad::kPlaces ? Send(aSide, Purpose::kHome, aFrom, to, count, !acPlayer.empty()) : nullptr;
    if (!pArmy)
        return cNo("no road leads out of there");
    TakeMen(aSide, aFrom, count, cMen);
    WarMix::Men each{};
    std::copy(cMen.begin(), cMen.end(), each.begin());
    Dress(pArmy, WarMix::Parts(each));
    pArmy->Start = aFrom;
    pArmy->IsMet = true;
    pArmy->Works = acWorks;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    NextWork(*pArmy);
    return pArmy->Id;
}

std::optional<War::Detour> War::Over(uint8_t aSide, double aX, double aY, double aToX, double aToY, double aReach, size_t aGoal) const noexcept
{
    constexpr size_t kFew = 14;
    constexpr double kOnRoad = 1200., kTheirs = 40000.; // so close to a road they are on it, and so much further somebody else's place seems
    const auto cClosest = [&](double aAtX, double aAtY) {
        std::vector<std::pair<double, size_t>> all;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (const auto cMiddle = MiddleOf(place))
                all.emplace_back(Off(cMiddle->X, cMiddle->Y, aAtX, aAtY), place);
        }
        std::sort(all.begin(), all.end());
        all.resize(std::min(all.size(), kFew));
        return all;
    };
    const auto cBy = cClosest(aX, aY), cThere = aGoal < BattleRoad::kPlaces ? std::vector<std::pair<double, size_t>>{{0., aGoal}} : cClosest(aToX, aToY);
    std::map<size_t, std::pair<double, size_t>> ins; // so far to that place, and on the road from where
    const auto cInto = [&](size_t aVia) {
        const auto [it, isNew] = ins.try_emplace(aVia, 1e18, BattleRoad::kPlaces);
        for (size_t i = 0; isNew && i < cBy.size(); ++i)
        {
            const BattleRoad* pRoad = cBy[i].second != aVia ? BattleRoad::Of(cBy[i].second, aVia) : nullptr;
            float off = 0.f;
            const double cAt = pRoad ? pRoad->Find(static_cast<float>(aX), static_cast<float>(aY), 0., pRoad->GetLength(), &off) : 0.;
            if (pRoad && off < kOnRoad && pRoad->GetLength() - cAt < it->second.first)
                it->second = {pRoad->GetLength() - cAt, cBy[i].second};
        }
        return it->second;
    };
    Detour best{};
    double least = 1e17;
    std::vector<size_t> vias;
    for (const auto& all : {cBy, cClosest(aToX, aToY)})
    {
        for (const auto& [_, via] : all)
        {
            if (std::find(vias.begin(), vias.end(), via) == vias.end())
                vias.push_back(via);
        }
    }
    for (const size_t cVia : vias)
    {
        const auto [in, from] = cInto(cVia);
        const double cSoFar = in + (HolderOf(cVia) == aSide ? 0. : kTheirs);
        for (size_t i = 0; from < BattleRoad::kPlaces && cSoFar < least && i < cThere.size(); ++i)
        {
            const size_t cTo = cThere[i].second;
            const BattleRoad* pRoad = cTo != cVia && cTo != from ? BattleRoad::Of(cVia, cTo) : nullptr;
            float off = 0.f;
            const double cAt = !pRoad ? 0. : aGoal < BattleRoad::kPlaces ? pRoad->GetLength() : pRoad->Find(static_cast<float>(aToX), static_cast<float>(aToY), 0., pRoad->GetLength(), &off);
            if (pRoad && off < aReach && cSoFar + cAt < least)
                least = cSoFar + cAt, best.From = from, best.Via = cVia, best.To = cTo, best.Way = pRoad->GetLength() - cAt;
        }
    }
    if (best.Via >= BattleRoad::kPlaces)
        return std::nullopt;
    const auto cOver = static_cast<uint8_t>(best.Via);
    best.pRoad = BattleRoad::Along(best.From, {&cOver, 1}, best.To);
    if (!best.pRoad)
        return std::nullopt;
    const double cEnd = std::max(best.pRoad->GetLength() - best.Way, 0.); // as far from the end of it
    best.Way = aGoal < BattleRoad::kPlaces ? best.pRoad->GetLength() : best.pRoad->Find(static_cast<float>(aToX), static_cast<float>(aToY), std::max(cEnd - 3000., 0.), std::min(cEnd + 3000., best.pRoad->GetLength()));
    return best;
}

const BattleRoad* War::ClimbOf(const Army& acArmy) noexcept
{
    const BattleRoad* pClimb = !acArmy.Spur || !acArmy.Walk.IsOn() ? nullptr : acArmy.Spur == kInCave ? BattleRoad::Cave(acArmy.Cave, acArmy.CaveFoot, acArmy.IsDown) : BattleRoad::Spur(acArmy.Spur - 1, acArmy.IsDown);
    return pClimb && &acArmy.Walk.GetRoad() == pClimb ? pClimb : nullptr; // whoever was sent somewhere else since then isn't
}

bool War::IsByCaveFoot(const Army& acArmy, double aX, double aY, double aReach) noexcept
{
    return acArmy.Spur == kInCave && ClimbOf(acArmy) && Off(acArmy.CaveFoot.X, acArmy.CaveFoot.Y, aX, aY) < aReach;
}

// 01/01/2027: "Walk into the caves". From where they stand on the road, on foot up to its mouth and in
void War::EnterCave(Army& aArmy, uint8_t aCave) noexcept
{
    const auto cHead = aArmy.Walk.Head();
    if (!cHead)
        return;
    const BattleRoad::Place cFoot{std::round(cHead->X), std::round(cHead->Y), std::round(cHead->Z)};
    const BattleRoad* pUp = BattleRoad::Cave(aCave, cFoot, false);
    if (!pUp)
        return;
    aArmy.pFoot = &aArmy.Walk.GetRoad();
    aArmy.FootWay = aArmy.Walk.GetWay();
    aArmy.Spur = kInCave;
    aArmy.Cave = aCave;
    aArmy.CaveFoot = cFoot;
    aArmy.IsDown = false;
    aArmy.IsWorking = false;
    aArmy.WorkLegs = 0;
    aArmy.Says = std::string("Into ") + Hideout::Get(aCave)->cpName + ".";
    aArmy.Walk.Halt(false);
    aArmy.Walk.Enter(*pUp);
}

void War::LeaveCave(Army& aArmy) noexcept
{
    if (aArmy.Spur != kInCave || aArmy.IsDown || !ClimbOf(aArmy))
        return;
    const BattleRoad* pDown = BattleRoad::Cave(aArmy.Cave, aArmy.CaveFoot, true);
    if (!pDown)
        return;
    aArmy.IsDown = true;
    aArmy.IsWorking = false;
    aArmy.Walk.Halt(false);
    aArmy.Walk.Emerge(*pDown);
}

uint32_t War::SpurTo(const WorkSpot& acSpot) const noexcept
{
    if (acSpot.IsTower())
        return BattleRoad::Spur(acSpot.Tower, false) ? acSpot.Tower + 1u : 0u;
    const Meeting* pMeeting = MeetingAt(acSpot);
    if (!acSpot.Meet || !pMeeting || !pMeeting->Alone)
        return 0;
    for (const LookoutPlace& place : LookoutPlace::All())
    {
        const BattleRoad* pUp = BattleRoad::Spur(place.Id, false);
        if (const auto cFoot = pUp ? pUp->At(0.) : BattleRoad::Place{}; pUp && Off(cFoot.X, cFoot.Y, pMeeting->X, pMeeting->Y) < 2.)
            return place.Id + 1u;
    }
    return 0;
}

// On to the closest of what's left, home when nothing is
void War::NextWork(Army& aArmy) noexcept
{
    aArmy.IsWorking = false;
    aArmy.WorksFor = aArmy.WorksWhole = 0.;
    aArmy.WorkWay = -1.;
    if (ClimbOf(aArmy) && aArmy.Spur == kInCave)
    {
        // Told to the same cave again they are right already, anything else: out of it first, WatchWorks asks again on the road
        const Meeting* pNext = aArmy.Works.empty() || !aArmy.Works.front().Meet ? nullptr : MeetingAt(aArmy.Works.front());
        if (!aArmy.IsDown && (aArmy.Own.Chases || !pNext || pNext->Cave != aArmy.Cave))
        {
            LeaveCave(aArmy);
            aArmy.Says = "Out of the cave.";
        }
        return;
    }
    if (ClimbOf(aArmy))
    {
        // Down to the road first, WatchWorks asks again there. For the same tower they are right already
        if (!aArmy.IsDown && (aArmy.Works.empty() || SpurTo(aArmy.Works.front()) != aArmy.Spur))
        {
            aArmy.IsDown = true;
            aArmy.Walk.Halt(false);
            aArmy.Walk.Turn(*BattleRoad::Spur(aArmy.Spur - 1, true));
            aArmy.Says = "Down to the road again.";
        }
        return;
    }
    const auto cHead = aArmy.Walk.Head();
    while (cHead && !aArmy.Works.empty())
    {
        const auto cAt = [&](const WorkSpot& acSpot) {
            if (const Meeting* pMeeting = MeetingAt(acSpot); acSpot.Meet)
                return pMeeting ? std::optional(std::pair<double, double>(pMeeting->X, pMeeting->Y)) : std::nullopt;
            const Outpost* pTower = TowerAt(acSpot);
            if (const uint32_t cSpur = pTower ? SpurTo(acSpot) : 0u)
            {
                const auto cFoot = BattleRoad::Spur(cSpur - 1, false)->At(0.);
                return std::optional(std::pair<double, double>(cFoot.X, cFoot.Y));
            }
            const auto cMiddle = acSpot.IsTower() ? std::nullopt : MiddleOf(acSpot.Place);
            return pTower ? std::optional(std::pair<double, double>(pTower->X, pTower->Y)) : cMiddle ? std::optional(std::pair<double, double>(cMiddle->X, cMiddle->Y)) : std::nullopt;
        };
        std::erase_if(aArmy.Works, [&](const WorkSpot& acOne) { return !IsBroken(aArmy.Side, acOne) || !cAt(acOne); });
        if (aArmy.Works.empty())
            break;
        const auto cFar = [&](const WorkSpot& acSpot) { const auto cSpot = *cAt(acSpot); return Off(cSpot.first, cSpot.second, cHead->X, cHead->Y); };
        const auto next = std::min_element(aArmy.Works.begin(), aArmy.Works.end(), [&](const WorkSpot& acOne, const WorkSpot& acOther) { return cFar(acOne) < cFar(acOther); });
        std::iter_swap(aArmy.Works.begin(), next);
        const WorkSpot cSpot = aArmy.Works.front();
        const auto [x, y] = *cAt(cSpot);
        const float cReach = SpurTo(cSpot) ? kAtFoot : cSpot.Meet ? 400.f : kByTower;
        size_t from = aArmy.From, to = BattleRoad::kPlaces, via = BattleRoad::kPlaces;
        const BattleRoad* pRoad = nullptr;
        if (!cSpot.IsTower() && !cSpot.Meet)
        {
            if (Off(x, y, cHead->X, cHead->Y) < kOffRoad && aArmy.To == cSpot.Place && aArmy.Walk.IsThere())
            {
                aArmy.WorkWay = 0.; // they stand in front of it already
                return;
            }
            pRoad = RoadTo(cHead->X, cHead->Y, aArmy.From, cSpot.Place, from);
            to = cSpot.Place;
        }
        else if (Off(x, y, cHead->X, cHead->Y) < static_cast<double>(cReach))
        {
            aArmy.WorkWay = 0.;
            return;
        }
        else
        {
            // The road that comes by there with the shortest way to it. Without one first to the closest place of theirs
            std::vector<std::pair<double, size_t>> places;
            for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
            {
                if (const auto cMiddle = MiddleOf(place))
                    places.emplace_back(Off(cMiddle->X, cMiddle->Y, x, y), place);
            }
            std::sort(places.begin(), places.end());
            double shortest = 1e18;
            for (size_t i = 0; i < std::min(places.size(), kClosest); ++i)
            {
                size_t start = aArmy.From;
                const BattleRoad* pBy = RoadTo(cHead->X, cHead->Y, aArmy.From, places[i].second, start);
                if (!pBy)
                    continue;
                float off = 0.f;
                const double cHere = pBy->Find(cHead->X, cHead->Y, 0., pBy->GetLength()), cThere = pBy->Find(static_cast<float>(x), static_cast<float>(y), cHere, pBy->GetLength(), &off);
                if (off < cReach && cThere - cHere < shortest)
                    shortest = cThere - cHere, pRoad = pBy, from = start, to = places[i].second, aArmy.WorkWay = cThere;
            }
            const Meeting* const pMeeting = MeetingAt(cSpot); // a checkpoint can be anywhere, so it's worth two roads too
            const bool cIsPoint = pMeeting && (pMeeting->Alone || pMeeting->Of != 0xFF);
            if (const auto cOver = pRoad || (!SpurTo(cSpot) && !cIsPoint) ? std::nullopt : Over(aArmy.Side, cHead->X, cHead->Y, x, y, cReach))
                pRoad = cOver->pRoad, from = cOver->From, to = cOver->To, via = cOver->Via, aArmy.WorkWay = cOver->Way;
            for (size_t i = 0; i < places.size() && !pRoad && aArmy.WorkLegs < kLegs; ++i)
            {
                if (HolderOf(places[i].second) != aArmy.Side || (places[i].second == aArmy.To && aArmy.Walk.IsThere()))
                    continue;
                pRoad = RoadTo(cHead->X, cHead->Y, aArmy.From, places[i].second, from);
                to = places[i].second;
            }
            // Each commander with his men behind those who are there or on the way already
            if (cSpot.Meet && pRoad && aArmy.WorkWay >= 0. && !(pMeeting && Hideout::Get(pMeeting->Cave)))
            {
                double behind = 0.;
                for (const Army& other : m_armies)
                    behind += other.Id != aArmy.Id && other.Side == aArmy.Side && other.Is <= State::kField && !other.Works.empty() && (other.Works.front().Meet == cSpot.Meet || IsSameSpot(other.Works.front(), cSpot)) && other.Walk.IsOn() ? 250. + 12. * other.Walk.GetAlive() : 0.;
                aArmy.WorkWay = std::max(aArmy.WorkWay - std::min(behind, 4500.), 1.);
            }
            ++aArmy.WorkLegs;
        }
        if (!pRoad)
        {
            m_news.push_back(TitleOf(aArmy.Side) + ": no road leads to " + NameOfSpot(cSpot) + ", " + (cSpot.Meet ? std::string("they don't go there") : std::string("it isn't repaired")));
            aArmy.Works.erase(aArmy.Works.begin());
            continue;
        }
        aArmy.Why = Purpose::kHome;
        aArmy.To = to;
        aArmy.From = from;
        aArmy.Via.clear();
        if (via < BattleRoad::kPlaces)
            aArmy.Via.push_back(static_cast<uint8_t>(via));
        aArmy.Plan.Via.clear();
        aArmy.Then = BattleRoad::kPlaces;
        aArmy.IsMet = true;
        aArmy.Told.clear();
        aArmy.Rests = 0.;
        aArmy.Says = "To " + NameOfSpot(cSpot) + (cSpot.Meet ? MeetingAt(cSpot) && MeetingAt(cSpot)->Alone ? ". We wait there." : ". Everybody comes there." : ", there's something to repair.");
        aArmy.Walk.Halt(false);
        aArmy.Walk.Turn(*pRoad);
        return;
    }
    const bool cMet = !aArmy.Works.empty() || aArmy.IsAtMeeting;
    aArmy.Works.clear();
    aArmy.IsAtMeeting = false;
    TurnHome(aArmy, cMet ? "The meeting is over. We go home." : "Everything is whole again. We go home.");
}

void War::WatchWorks(double aSeconds) noexcept
{
    for (Army& army : m_armies)
    {
        const BattleRoad* const pClimb = ClimbOf(army);
        if (!pClimb)
            army.Spur = 0;
        else if (army.IsDown && army.Is == State::kMarch)
        {
            if (army.Walk.GetWay() >= army.Walk.Reach(pClimb->GetLength() - kAtTop))
            {
                army.Spur = 0;
                if (army.pFoot)
                    army.Walk.Turn(*army.pFoot);
                NextWork(army);
            }
            continue;
        }
        if (pClimb && army.Spur == kInCave && army.Works.empty() && army.Is == State::kMarch)
        {
            LeaveCave(army);
            continue;
        }
        if (army.Works.empty() || army.Is != State::kMarch || army.Waits > 0. || !army.Walk.IsOn())
            continue;
        const WorkSpot cSpot = army.Works.front();
        const Meeting* const pAt = cSpot.Meet ? MeetingAt(cSpot) : nullptr;
        const uint8_t cCave = pAt && Hideout::Get(pAt->Cave) ? pAt->Cave : Hideout::kNone;
        if (pClimb && army.Spur == kInCave) // up to its mouth, and in there
        {
            if (cCave != army.Cave)
                NextWork(army);
            else if (!army.IsWorking && army.Walk.IsIn())
            {
                army.IsWorking = army.IsAtMeeting = true;
                army.WorksFor = army.WorksWhole = 0.;
                army.Says = "Inside. We wait for them here.";
                m_news.push_back(std::to_string(army.Walk.GetAlive()) + " " + BattleSide::All()[army.Side].cpMen + " are hidden in " + Hideout::Get(cCave)->cpName);
            }
            continue;
        }
        // Back on the road after they jumped out, and it has been quiet since: in again
        if (cCave != Hideout::kNone && army.IsWorking && army.IsAtMeeting && army.Own.Out <= 0. && !army.Own.Chases)
        {
            EnterCave(army, cCave);
            continue;
        }
        if (!army.IsWorking)
        {
            army.IsAtMeeting = cSpot.Meet;
            const bool cIsThere = pClimb ? army.Walk.GetWay() >= army.Walk.Reach(pClimb->GetLength() - kAtTop) : cSpot.IsTower() || cSpot.Meet ? army.WorkWay >= 0. && (army.WorkWay == 0. || army.Walk.GetWay() >= army.Walk.Reach(army.WorkWay - (!cSpot.Meet ? 150. : army.Walk.CountBodies() ? 900. : 20.))) : army.To == cSpot.Place && army.Walk.IsThere();
            if (cIsThere && !pClimb && cCave != Hideout::kNone && army.Own.Out <= 0. && !army.Own.Chases)
            {
                army.IsAtMeeting = true;
                EnterCave(army, cCave);
                continue;
            }
            if (const BattleRoad* pUp = cIsThere && !pClimb && SpurTo(cSpot) ? BattleRoad::Spur(SpurTo(cSpot) - 1, false) : nullptr)
            {
                army.pFoot = &army.Walk.GetRoad();
                army.FootWay = army.Walk.GetWay();
                army.Spur = SpurTo(cSpot);
                army.IsDown = false;
                army.WorkLegs = 0;
                army.Says = "Up there, to " + (cSpot.IsTower() ? NameOfSpot(cSpot) : std::string("the watchtower")) + "!";
                army.Walk.Turn(*pUp, 600.);
                continue;
            }
            if (cIsThere)
            {
                army.IsWorking = true;
                army.WorksFor = army.WorksWhole = 0.;
                army.WorkLegs = 0;
                army.Walk.Halt(true);
                army.Says = cSpot.Meet ? std::string(MeetingAt(cSpot) && MeetingAt(cSpot)->Alone ? "This is the spot" : "This is the meeting point") + ". We wait here until we're told where to go." : "To work! " + NameOfSpot(cSpot) + " has to be whole again.";
                if (cSpot.Meet)
                {
                    m_news.push_back(std::to_string(army.Walk.GetAlive()) + " " + BattleSide::All()[army.Side].cpMen + " are at " + NameOfSpot(cSpot));
                    continue;
                }
                m_news.push_back(std::to_string(army.Walk.GetAlive()) + " " + BattleSide::All()[army.Side].cpMen + " repair " + NameOfSpot(cSpot));
            }
            // It's whole, or gone, before they're there. Or this was only the way to the next road
            else if (!IsBroken(army.Side, cSpot) || (pClimb ? SpurTo(cSpot) != army.Spur : army.Walk.IsThere()) || (!pClimb && (cSpot.IsTower() || cSpot.Meet) && army.WorkWay < 0. && !army.WorkLegs))
                NextWork(army);
            continue;
        }
        if (cSpot.Meet) // until somebody ends it, or tells them something else
        {
            if (!IsBroken(army.Side, cSpot))
                NextWork(army);
            continue;
        }
        army.WorksFor += aSeconds;
        army.WorksWhole = IsBroken(army.Side, cSpot) ? 0. : army.WorksWhole + aSeconds;
        // In front of a player it goes by who is really at it (BattleOutposts.inl)
        if (const auto it = std::find_if(m_outposts.begin(), m_outposts.end(), [&](const Outpost& acOne) { return cSpot.IsTower() && acOne.Place == cSpot.Tower; }); it != m_outposts.end() && it->Watched <= 0. && it->Burns <= 0.)
        {
            const double cStep = aSeconds / kFourPutUp * std::clamp(army.Walk.GetAlive() / 4., 0.25, 4.);
            if (!it->IsBuilt())
                MendTower(*it, cStep);
            else
                it->Health = std::min(1., it->Health + cStep);
        }
        if (army.WorksWhole < kSurelyWhole && army.WorksFor < kStaysAtMost)
            continue;
        m_news.push_back(NameOfSpot(cSpot) + (army.WorksWhole >= kSurelyWhole ? " is whole again" : " can't be repaired now") + ", its " + std::to_string(army.Walk.GetAlive()) + " " + BattleSide::All()[army.Side].cpMen + " go on");
        army.Works.erase(army.Works.begin());
        NextWork(army);
    }
}

std::string War::WriteWorks(const std::function<std::string(size_t)>& acWordOf) const noexcept
{
    std::string text;
    for (const Army& army : m_armies)
    {
        if (army.Works.empty() || army.Is > State::kField)
            continue;
        text += "works " + std::to_string(army.Id);
        for (const WorkSpot& spot : army.Works)
            text += " " + (spot.Meet ? "%" + std::to_string(spot.Meet) : spot.IsTower() ? "@" + std::to_string(spot.Tower) : acWordOf(spot.Place));
        text += "\n";
    }
    return text;
}

bool War::ReadWorks(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlaceOf) noexcept
{
    if (acWord.size() < 3 || acWord[0] != "works")
        return false;
    if (Army* pArmy = Find(static_cast<uint32_t>(std::strtoul(acWord[1].c_str(), nullptr, 10))))
    {
        pArmy->Works.clear();
        for (size_t i = 2; i < acWord.size(); ++i)
        {
            WorkSpot spot{};
            if (acWord[i].starts_with('%'))
                spot.Meet = static_cast<uint32_t>(std::strtoul(acWord[i].c_str() + 1, nullptr, 10));
            else if (acWord[i].starts_with('@'))
                spot.Tower = static_cast<uint8_t>(std::min(std::strtoul(acWord[i].c_str() + 1, nullptr, 10), 255ul));
            else if (const size_t cPlace = acPlaceOf(acWord[i]); cPlace < BattleRoad::kPlaces)
                spot.Place = static_cast<uint8_t>(cPlace);
            else
                continue;
            pArmy->Works.push_back(spot);
        }
        pArmy->IsWorking = false;
        pArmy->WorkWay = -1.;
        pArmy->WorkLegs = 0;
    }
    return true;
}
