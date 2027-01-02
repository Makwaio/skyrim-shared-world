#include "War.h"

#include <Structs/CityGate.h>
#include <Structs/LookoutPlaces.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>

// Orders of the War Table that aren't an attack from one place to another: roads over several places, men without a commander who
// patrol, wait somewhere or watch a road, armies that meet before they storm, and everybody of a place to war (30/12 10:04 to 10:36).
// The leaders who play by themselves use the same ones, see KeepRoads and Raid
namespace
{
constexpr uint32_t kLeastMen = 5;       // nobody goes to war with fewer
constexpr double kUntilTold = 1e6;      // hours
constexpr float kOnTheWay = 2500.f;     // so close to a road it comes by there
constexpr float kNextTo = 6000.f;       // a spot on the map that nobody can walk to: the road this close is meant
constexpr double kMeetsBefore = 12000.; // from the end of the road, out of sight of the walls
constexpr float kSameSpot = 5000.f;     // two roads that are so close there meet at one spot
constexpr float kAtSpur = 900.f;       // a road that comes so close to the beginning of a footpath leads there
constexpr float kOtherRoad = 1500.f;    // two roads that aren't so close any more have parted
constexpr double kWatchAt = 7000.;      // on the road out of a place
constexpr size_t kMostSpots = 6;
constexpr double kCatchesUp = 3.2;      // times the pace of an army, of those who run after it
constexpr float kIsWith = 1200.f;
constexpr double kTalksItOver = 60.;    // seconds, once all of them are there
constexpr double kDecides = 300.;       // seconds until the commanders of a player's men think for themselves
constexpr double kLongest = 12.;        // hours of the game that anybody waits for the others
constexpr double kHopes = 0.35;         // the chance with which they try it then
constexpr double kShown = 90.;          // seconds that everybody still sees how a gathering ended
constexpr double kForgotten = 1200.;
constexpr uint32_t kIsMuster = 1u << 31; // a Rally::Id with that is the number of an army that still gathers at home
constexpr double kBored = 20.;          // so many who could leave a place, and some of them take a job by themselves

constexpr double kRaidHours = 0.25;     // that slavers wait at the walls, at most
constexpr double kShortOfWalls = 3500.; // where they stop, from the end of the road

float Apart(double aX, double aY, double aToX, double aToY) noexcept
{
    return static_cast<float>(std::hypot(aX - aToX, aY - aToY));
}

struct WayOut // a road that leaves a place, and nobody else's begins like it
{
    uint8_t Past{};
    double Way{}; // to the spot on it where somebody would watch it
    BattleRoad::Place At;
};

// Always the same, so it's looked up once
const std::vector<WayOut>& WaysOut(size_t aPlace) noexcept
{
    static std::map<size_t, std::vector<WayOut>> s_ways;
    const auto [it, isNew] = s_ways.try_emplace(aPlace);
    if (!isNew || aPlace >= BattleRoad::kPlaces)
        return it->second;
    // Where somebody has picked the spots by hand
    for (const BattleRoad::Watch& watch : BattleRoad::Watches(aPlace))
    {
        const BattleRoad* pRoad = watch.Past < BattleRoad::kPlaces && BattleRoad::Of(watch.Past, aPlace) ? BattleRoad::Of(aPlace, watch.Past) : nullptr;
        if (pRoad)
            it->second.push_back({watch.Past, pRoad->Find(static_cast<float>(watch.At.X), static_cast<float>(watch.At.Y), 0., pRoad->GetLength()), {static_cast<float>(watch.At.X), static_cast<float>(watch.At.Y), static_cast<float>(watch.At.Z)}});
    }
    if (!it->second.empty())
        return it->second;
    std::vector<std::pair<double, size_t>> roads;
    for (size_t other = 0; other < BattleRoad::kPlaces; ++other)
    {
        if (const BattleRoad* pRoad = other == aPlace ? nullptr : BattleRoad::Of(aPlace, other); pRoad && BattleRoad::Of(other, aPlace))
            roads.emplace_back(pRoad->GetLength(), other);
    }
    std::sort(roads.begin(), roads.end());
    for (const auto& [length, other] : roads)
    {
        const double cWay = std::min(kWatchAt, length / 2.);
        const BattleRoad::Place cAt = BattleRoad::Of(aPlace, other)->At(cWay);
        if (it->second.size() < kMostSpots && std::none_of(it->second.begin(), it->second.end(), [&](const WayOut& acOne) { return Apart(acOne.At.X, acOne.At.Y, cAt.X, cAt.Y) < kOtherRoad; }))
            it->second.push_back({static_cast<uint8_t>(other), cWay, cAt});
    }
    return it->second;
}

uint32_t Sum(const War::Kinds& acMen) noexcept
{
    return std::accumulate(acMen.begin(), acMen.end(), 0u);
}
} // namespace

// ---- Roads somebody draws on the map -------------------------------------------------------------------------------------------

bool War::CheckPath(uint8_t aSide, size_t aFrom, const std::vector<uint8_t>& acPath, std::string& aWhyNot) const noexcept
{
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    aWhyNot.clear();
    if (acPath.empty() || aSide >= BattleSide::All().size())
        return cNo("nobody said where to go");
    const bool cHasGate = acPath.size() > 1 && acPath[acPath.size() - 2] >= BattleRoad::kInto;
    if (acPath.size() > kMostVia + 1 + cHasGate)
        return cNo("a road goes over " + std::to_string(kMostVia) + " places at most");
    size_t at = aFrom; // kPlaces: they are on the road somewhere, and find the first one themselves
    for (size_t i = 0; i < acPath.size(); ++i)
    {
        const size_t cTo = acPath[i];
        if (cHasGate && i + 2 == acPath.size())
        {
            if (!BattleRoad::HasInto(acPath.back(), static_cast<uint8_t>(cTo - BattleRoad::kInto)))
                return cNo(std::string("no road goes to that gate of ") + NameOf(acPath.back()));
            continue;
        }
        if (cTo >= BattleRoad::kPlaces)
            return cNo("nobody knows that place");
        if (cTo == aFrom || std::count(acPath.begin(), acPath.end(), acPath[i]) > 1)
            return cNo(std::string("they can't come by ") + NameOf(cTo) + " twice");
        if (at < BattleRoad::kPlaces && !BattleRoad::Of(at, cTo))
            return cNo(std::string("there's no road from ") + NameOf(at) + " to " + NameOf(cTo));
        // Whom they have a truce with lets nobody through who goes to war. Without a word given they are only not asked
        if (const auto cHolder = HolderOf(cTo); i + 1 < acPath.size() && cHolder && *cHolder != aSide && HasSworn(aSide, *cHolder))
            return cNo(std::string("you have a truce with those who hold ") + NameOf(cTo) + ", they let no army through");
        at = cTo;
    }
    return true;
}

double War::PathSeconds(size_t aFrom, const std::vector<uint8_t>& acPath) const noexcept
{
    if (acPath.empty() || acPath.size() > kMostVia + 2 || aFrom >= BattleRoad::kPlaces)
        return -1.;
    const BattleRoad* pRoad = BattleRoad::Along(aFrom, std::span(acPath.data(), acPath.size() - 1), acPath.back());
    return pRoad ? std::max(0., pRoad->GetLength() - m_rules.Road.Doorstep) / std::max(m_rules.Road.Pace, 1.) : -1.;
}

std::vector<uint8_t> War::ViaLeft(const Army& acArmy) noexcept
{
    if (acArmy.Via.empty() || !acArmy.Walk.IsOn())
        return acArmy.Via;
    std::vector<uint8_t> left;
    const BattleRoad& road = acArmy.Walk.GetRoad();
    double way = 0.;
    for (const uint8_t cPlace : acArmy.Via)
    {
        if (cPlace >= BattleRoad::kInto)
        {
            left.push_back(cPlace); // the gate at the end of it
            continue;
        }
        if (const auto cMiddle = MiddleOf(cPlace))
            way = road.Find(static_cast<float>(cMiddle->X), static_cast<float>(cMiddle->Y), way, road.GetLength());
        if (way > acArmy.Walk.GetWay())
            left.push_back(cPlace);
    }
    return left;
}

uint32_t War::MoveTo(uint32_t aArmy, const std::vector<uint8_t>& acPath, const std::string& acPlayer, std::string& aWhyNot, std::optional<BattlePlan::On> aTakes) noexcept
{
    const Army* pArmy = Find(aArmy);
    if (!pArmy)
    {
        aWhyNot = "those men aren't out any more";
        return 0;
    }
    if (!CheckPath(pArmy->Side, BattleRoad::kPlaces, acPath, aWhyNot))
        return 0;
    BattlePlan plan = pArmy->Plan;
    plan.Via.assign(acPath.begin(), acPath.end() - 1);
    plan.Takes = aTakes.value_or(plan.Takes);
    return ChangePlan(aArmy, acPath.back(), plan, acPlayer, aWhyNot);
}

// ---- Who is where --------------------------------------------------------------------------------------------------------------

War::MenHere War::MenAt(uint8_t aSide, uint8_t aPlace) const noexcept
{
    MenHere here;
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return here;
    here.InBarracks = static_cast<uint32_t>(std::max(0., std::floor(ReadyAt(aPlace))));
    for (const auto& [_, walk] : m_walks)
        here.OnPatrol += walk.From == aPlace ? walk.Men - std::min(walk.Men, walk.Back) : 0u;
    for (const auto& [_, squad] : m_squads)
    {
        if (squad.Side == aSide && squad.Home == aPlace && squad.Squad::Order.Does == Duty::kCheckpoint && m_walks.count(squad.SquadOut::Order))
            here.AtCheckpoints += squad.Count;
    }
    here.OnPatrol -= std::min(here.OnPatrol, here.AtCheckpoints);
    // Of each kind as many as there are, and together no more than may go
    Kinds all{};
    all.fill(std::numeric_limits<uint16_t>::max());
    here.Free = PickMen(aSide, aPlace, all, WhoCanGo(aSide, aPlace));
    return here;
}

uint32_t War::LooseMenAt(uint8_t aSide, uint8_t aPlace) const noexcept
{
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
        return 0;
    // Whom none of them takes: they have enough, or don't want his kind
    Kinds loose{};
    SharesAt(aSide, aPlace, const_cast<War*>(this)->AtHome(aSide, aPlace), loose);
    return Sum(loose);
}

uint32_t War::AppointPrice(uint8_t aSide) const noexcept
{
    return aSide < BattleSide::All().size() && m_treasury.IsOn() ? static_cast<uint32_t>(std::lround(3. * m_treasury.PriceOf(aSide))) : 0u;
}

War::Kinds War::PickMen(uint8_t aSide, size_t aFrom, const Kinds& acWanted, double aMost) const noexcept
{
    Kinds men{};
    if (!Sum(acWanted) || aMost < 1. || aFrom >= BattleRoad::kPlaces || HolderOf(aFrom) != aSide)
        return men;
    // Whole men of each kind: what is left over belongs to the ones there are most of
    const double cReady = std::floor(ReadyAt(aFrom));
    const WarMix::Men cThere = WarMix::Of(StockAt(aFrom), cReady);
    Kinds has{};
    double left = cReady;
    for (size_t i = 0; i < WarMix::kKinds; ++i)
    {
        has[i] = static_cast<uint16_t>(std::min(std::floor(cThere[i] + 1e-6), 60000.));
        left -= has[i];
    }
    if (left >= 1.)
        has[std::max_element(cThere.begin(), cThere.end()) - cThere.begin()] += static_cast<uint16_t>(left);
    // One after the other, so a few of each go when not all of them can
    double most = std::floor(aMost);
    for (bool isMore = true; isMore && most >= 1.;)
    {
        isMore = false;
        for (size_t i = 0; i < WarMix::kKinds && most >= 1.; ++i)
        {
            if (men[i] >= acWanted[i] || men[i] >= has[i])
                continue;
            ++men[i];
            most -= 1.;
            isMore = true;
        }
    }
    return men;
}

void War::TakeMen(uint8_t aSide, size_t aFrom, uint32_t aCount, const Kinds& acMen) noexcept
{
    const double cReady = ReadyAt(aFrom);
    WarMix::Men men = WarMix::Of(StockAt(aFrom), cReady);
    Spend(aSide, aCount, aFrom);
    if (!Sum(acMen))
        return;
    for (size_t i = 0; i < WarMix::kKinds; ++i)
        men[i] = std::max(0., men[i] - acMen[i]);
    if (WarMix::Count(men) > 0.)
        m_stock[aFrom] = {aSide, men};
}

// ---- Men without a commander ---------------------------------------------------------------------------------------------------

std::vector<War::CheckSpot> War::CheckSpotsOf(size_t aPlace) const noexcept
{
    std::vector<CheckSpot> spots;
    if (aPlace >= BattleRoad::kPlaces)
        return spots;
    for (const WayOut& way : WaysOut(aPlace))
    {
        const bool cIsHeld = std::any_of(m_squads.begin(), m_squads.end(), [&](const auto& acOne) {
            const SquadOut& squad = acOne.second;
            const SquadOrder& order = squad.Squad::Order;
            return order.Does == Duty::kCheckpoint && order.Place == aPlace && order.Past == way.Past && squad.IsThere;
        });
        spots.push_back({static_cast<uint8_t>(aPlace), way.Past, way.At.X, way.At.Y, way.At.Z, cIsHeld});
    }
    return spots;
}

bool War::PlanSquad(uint8_t aSide, size_t aFrom, const SquadOrder& acOrder, Route& aRoute, std::string& aWhyNot, bool aIsOut) const noexcept
{
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    const size_t cPlace = acOrder.Does == Duty::kWait ? aFrom : acOrder.Place;
    if (cPlace >= BattleRoad::kPlaces)
        return cNo("nobody knows that place");
    aRoute.Side = aSide;
    aRoute.From = aFrom;
    aRoute.Stops.clear();
    aRoute.IsRound = false;
    if (const auto cHolder = HolderOf(cPlace); acOrder.Does != Duty::kRaid && cHolder && *cHolder != aSide && GetRelation(aSide, *cHolder) != Relation::kAlly)
        return cNo(std::string(NameOf(cPlace)) + " is held by others");
    if (acOrder.Does == Duty::kPatrol)
    {
        if (cPlace != aFrom)
            aRoute.Stops.push_back({cPlace, cPlace});
        if (BattleRoad::Around(cPlace))
            aRoute.Stops.push_back({cPlace, cPlace, 1.}); // once around it
        else
        {
            // Out on one road after the other
            constexpr size_t kMostRoads = 4;
            size_t roads = 0;
            for (const WayOut& way : WaysOut(cPlace))
            {
                if (roads++ >= kMostRoads)
                    break;
                if (roads > 1)
                    aRoute.Stops.push_back({cPlace, cPlace});
                aRoute.Stops.push_back({cPlace, way.Past, std::clamp(way.Way / BattleRoad::Of(cPlace, way.Past)->GetLength(), 0.05, 0.95)});
            }
            if (!roads)
                return cNo("no road leads out of there");
            if (cPlace != aFrom)
                aRoute.Stops.push_back({cPlace, cPlace});
        }
        aRoute.IsRound = true;
    }
    else if (acOrder.Does == Duty::kCheckpoint)
    {
        const auto& ways = WaysOut(cPlace);
        const auto it = std::find_if(ways.begin(), ways.end(), [&](const WayOut& acOne) { return acOne.Past == acOrder.Past; });
        if (it == ways.end())
            return cNo("there's no such road out of there");
        if (cPlace != aFrom && it->Past != aFrom)
            aRoute.Stops.push_back({cPlace, cPlace});
        aRoute.Stops.push_back({cPlace, it->Past, std::clamp(it->Way / BattleRoad::Of(cPlace, it->Past)->GetLength(), 0.05, 0.95), acOrder.Hours > 0. ? acOrder.Hours : kUntilTold});
    }
    else if (acOrder.Does == Duty::kRaid)
    {
        const BattleRoad* pRoad = cPlace != aFrom ? BattleRoad::Of(aFrom, cPlace) : nullptr;
        if (!pRoad || !BattleRoad::Of(cPlace, aFrom))
            return cNo(std::string("no road leads there from ") + NameOf(aFrom));
        aRoute.Stops.push_back({aFrom, cPlace, std::clamp((pRoad->GetLength() - kShortOfWalls) / pRoad->GetLength(), 0.5, 0.95), kRaidHours});
    }
    else
    {
        if (!std::isfinite(acOrder.X) || !std::isfinite(acOrder.Y))
            return cNo("nobody said where");
        // The road that comes closest to that spot, and of two that do the shorter one
        size_t to = BattleRoad::kPlaces;
        double way = 0.;
        float best = kNextTo;
        // To a lookout place: where the footpath leaves the road
        const auto cLookouts = LookoutPlace::All();
        const auto cUp = std::find_if(cLookouts.begin(), cLookouts.end(), [&](const LookoutPlace& acOne) { return std::hypot(acOne.X - acOrder.X, acOne.Y - acOrder.Y) < 300. && BattleRoad::Spur(acOne.Id, false); });
        const uint32_t cSpur = cUp == cLookouts.end() ? 0u : cUp->Id + 1;
        const BattleRoad::Place cSpot = cSpur ? BattleRoad::Spur(cSpur - 1, false)->At(0.) : BattleRoad::Place{static_cast<float>(acOrder.X), static_cast<float>(acOrder.Y), 0.f};
        for (size_t other = 0; other < BattleRoad::kPlaces; ++other)
        {
            const BattleRoad* pRoad = other == aFrom ? nullptr : BattleRoad::Of(aFrom, other);
            if (!pRoad || !BattleRoad::Of(other, aFrom))
                continue;
            float off = 0.f;
            const double cWay = pRoad->Find(cSpot.X, cSpot.Y, 0., pRoad->GetLength(), &off);
            if (off < best - 200.f || (off < best + 200.f && off < kNextTo && (to == BattleRoad::kPlaces || cWay < way)))
                best = std::min(best, off), to = other, way = cWay;
        }
        const double cStay = acOrder.Hours > 0. ? std::min(acOrder.Hours, 1e6) : kUntilTold;
        if (to == BattleRoad::kPlaces || (cSpur && best > kAtSpur))
        {
            // Over another place then, one of theirs if there is any
            std::vector<std::pair<double, size_t>> close;
            for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
            {
                if (const auto cMiddle = MiddleOf(place))
                    close.emplace_back(Apart(cMiddle->X, cMiddle->Y, cSpot.X, cSpot.Y), place);
            }
            std::sort(close.begin(), close.end());
            close.resize(std::min<size_t>(close.size(), 14));
            const float cAtMost = cSpur ? kAtSpur : kNextTo;
            double least = 1e18;
            Route::Stop first{}, second{};
            for (const auto& [_, via] : close)
            {
                const BattleRoad* pTo = via == aFrom ? nullptr : BattleRoad::Of(aFrom, via);
                const auto cHolder = HolderOf(via);
                if (!pTo || !BattleRoad::Of(via, aFrom))
                    continue;
                const double cRisk = cHolder && *cHolder != aSide && GetRelation(aSide, *cHolder) != Relation::kAlly ? 40000. : 0.; // past a place of others only when there is nothing else
                for (const auto& [_, other] : close)
                {
                    const BattleRoad* pOn = other == via ? nullptr : BattleRoad::Of(via, other);
                    if (!pOn || !BattleRoad::Of(other, via))
                        continue;
                    float off = 0.f;
                    const double cWay = pOn->Find(cSpot.X, cSpot.Y, 0., pOn->GetLength(), &off), cAll = pTo->GetLength() + cWay + 3. * off + cRisk;
                    if (off < cAtMost && cAll < least)
                        least = cAll, first = {via, via}, second = {via, other, std::clamp(cWay / pOn->GetLength(), 0.02, 0.98), cStay, cSpur};
                }
            }
            if (least < 1e18)
            {
                aRoute.Stops.push_back(first);
                aRoute.Stops.push_back(second);
            }
        }
        if (aRoute.Stops.empty() && to == BattleRoad::kPlaces)
        {
            // In the middle of a big city, or up a mountain: as close as a road gets
            float closest = kNextTo * 2.5f;
            for (size_t other = 0; other < BattleRoad::kPlaces; ++other)
            {
                const BattleRoad* pRoad = other == aFrom ? nullptr : BattleRoad::Of(aFrom, other);
                float off = 0.f;
                if (const double cWay = pRoad ? pRoad->Find(cSpot.X, cSpot.Y, 0., pRoad->GetLength(), &off) : 0.; pRoad && off < closest && BattleRoad::Of(other, aFrom))
                    closest = off, to = other, way = cWay;
            }
        }
        if (aRoute.Stops.empty() && to == BattleRoad::kPlaces)
            return cNo("no road comes by there");
        if (aRoute.Stops.empty())
            aRoute.Stops.push_back({aFrom, to, std::clamp(way / BattleRoad::Of(aFrom, to)->GetLength(), 0.02, 0.98), cStay, best <= kAtSpur ? cSpur : 0u});
    }
    std::vector<Route::Stop> plain = aRoute.Stops;
    for (Route::Stop& stop : plain)
        stop.Hours = 0.;
    if (acOrder.Does == Duty::kWait && HolderOf(aFrom) == aSide)
        return true; // found just now, and nobody stops at a place in between
    return aIsOut || CheckRoute(aSide, aFrom, plain, aRoute.IsRound, aWhyNot);
}

uint32_t War::SendSquad(uint8_t aSide, uint8_t aFrom, const Kinds& acMen, const SquadOrder& acOrder, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    return SendMen(aSide, aFrom, acMen, acOrder, acPlayer, {}, aWhyNot);
}

// acOwnIdea: nobody told them, and why they go. Then no courier rides
uint32_t War::SendMen(uint8_t aSide, uint8_t aFrom, const Kinds& acMen, const SquadOrder& acOrder, const std::string& acPlayer, const std::string& acOwnIdea, std::string& aWhyNot) noexcept
{
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return 0u;
    };
    aWhyNot.clear();
    if (aSide >= BattleSide::All().size() || aFrom >= BattleRoad::kPlaces || HolderOf(aFrom) != aSide)
        return cNo("that place isn't yours");
    const uint32_t cCount = Sum(acMen);
    if (!cCount)
        return cNo("nobody was picked");
    if (cCount > kMostInSquad)
        return cNo("that's too many without a commander, 100 at most");
    if (static_cast<size_t>(std::count_if(m_squads.begin(), m_squads.end(), [&](const auto& acOne) { return acOne.second.Side == aSide && !acOne.second.Squad::Order.IsAuto && !(acOne.second.Squad::Order.Builds && acOne.second.Sent == 1); })) >= kMostSquads && !acOrder.IsAuto)
        return cNo("too many groups are out already");
    if (acOrder.Builds && !acPlayer.empty() && std::none_of(m_outposts.begin(), m_outposts.end(), [&](const Outpost& acOne) { return acOne.Burns <= 0. && Apart(acOne.X, acOne.Y, acOrder.X, acOrder.Y) < 3000.f; }) &&
        Sum(PickMen(aSide, aFrom, acMen, WhoCanGo(aSide, aFrom))) < kLeastBuilders)
        return cNo("it takes five men to put up an outpost, and not so many can leave there");
    SquadOut squad{};
    squad.Id = m_lastSquad + 1;
    squad.Side = aSide;
    squad.Home = aFrom;
    squad.Squad::Order = acOrder;
    squad.Men = acMen;
    squad.Count = squad.Sent = cCount;
    squad.By = acPlayer;
    if (const auto cMiddle = MiddleOf(aFrom))
        squad.X = cMiddle->X, squad.Y = cMiddle->Y;
    Command command{};
    command.Side = aSide;
    command.Player = acPlayer;
    command.From = command.Target = aFrom;
    command.Count = static_cast<uint16_t>(cCount);
    command.Men = acMen;
    if (acOrder.Does == Duty::kJoin)
    {
        const Army* pLead = Find(acOrder.With);
        if (!pLead || pLead->Side != aSide || pLead->Is > State::kSiege || !pLead->Walk.IsOn())
            return cNo("that commander isn't out any more");
        command.What = Command::Kind::kReinforce;
        command.Target = static_cast<uint8_t>(pLead->To);
        command.Joins = pLead->Id;
    }
    else
    {
        Route route{};
        if (!PlanSquad(aSide, aFrom, acOrder, route, aWhyNot))
            return 0;
        route.Id = ++m_lastRoute;
        route.By = acPlayer;
        route.Most = cCount;
        route.Version = 1;
        route.Is = Route::State::kRests;
        route.X = static_cast<float>(squad.X), route.Y = static_cast<float>(squad.Y);
        route.Squad = squad.Id;
        route.Why = acOwnIdea;
        squad.Route = command.Route = route.Id;
        command.What = Command::Kind::kPatrol;
        m_routes[route.Id] = std::move(route);
    }
    const uint32_t cId = ++m_lastSquad, cRoute = squad.Route;
    m_squads[cId] = std::move(squad); // Carry looks for it
    const uint32_t cOrder = acOwnIdea.empty() ? Issue(command, aWhyNot) : Carry(command, aWhyNot, 0, false);
    if (!cOrder)
    {
        m_squads.erase(cId);
        m_routes.erase(cRoute);
        return 0;
    }
    m_squads[cId].SquadOut::Order = cOrder;
    PayOutpost(m_squads[cId]);
    if (cRoute)
        m_routeOrders[cRoute].push_back(cOrder);
    if (!acOrder.IsAuto && (acOrder.Does == Duty::kPatrol || acOrder.Does == Duty::kCheckpoint))
        SendLookout(aSide, aFrom, acOrder, acPlayer);
    return cId;
}

uint32_t War::TakeOffPosts(uint8_t aSide, uint8_t aFrom, uint32_t aWants, const SquadOrder& acOrder, const std::string& acPlayer) noexcept
{
    // Not those in a tower, nor men on the way home
    const auto cMiddle = MiddleOf(acOrder.Does == Duty::kWait || acOrder.Place >= BattleRoad::kPlaces ? aFrom : acOrder.Place);
    const double cX = acOrder.Does == Duty::kWait || !cMiddle ? acOrder.X : cMiddle->X, cY = acOrder.Does == Duty::kWait || !cMiddle ? acOrder.Y : cMiddle->Y;
    std::vector<std::pair<double, uint32_t>> all;
    for (const auto& [id, squad] : m_squads)
    {
        const SquadOrder& order = squad.Squad::Order;
        const auto cRoute = m_routes.find(squad.Route);
        if (squad.Side == aSide && order.IsAuto && !order.Builds && squad.Count && !squad.Follower && !squad.Musters && cRoute != m_routes.end() && cRoute->second.Is != Route::State::kHome)
            all.emplace_back(Apart(squad.X, squad.Y, cX, cY) - (squad.Home == aFrom ? 8000. : 0.), id);
    }
    std::sort(all.begin(), all.end());
    uint32_t men = 0;
    for (const auto& [_, id] : all)
    {
        SquadOut& squad = m_squads[id];
        // Too few of them can't build one. The next group is bigger, or there is one already
        if (men >= aWants || (acOrder.Builds && squad.Count < kLeastBuilders))
            continue;
        SquadOrder order = acOrder;
        order.IsAuto = false;
        std::string why;
        if (!ChangeSquad(id, order, acPlayer, why))
            continue;
        men += squad.Count;
        squad.Sent = std::max(squad.Sent, squad.Count);
        PayOutpost(squad);
        if (acOrder.Builds)
            break; // one group is enough
    }
    return men;
}

bool War::Redirect(uint32_t aId, size_t aFrom, Route& aPlan) const noexcept
{
    const auto it = m_squads.find(aId);
    std::string why;
    return it != m_squads.end() && aFrom < BattleRoad::kPlaces && PlanSquad(it->second.Side, aFrom, it->second.Squad::Order, aPlan, why, true);
}

void War::SetStops(uint32_t aRoute, const std::vector<Route::Stop>& acStops, bool aIsRound) noexcept
{
    if (const auto it = m_routes.find(aRoute); it != m_routes.end())
        it->second.Stops = acStops, it->second.IsRound = aIsRound;
}

// On the way home they still do what a player tells them (01/01/2027: "highlighting and selecting them overrides what they were doing")
bool War::TurnsBack(const SquadOut& acSquad, Route& aRoute, const std::string& acPlayer) const noexcept
{
    if (aRoute.Is != Route::State::kHome)
        return true;
    if (acPlayer.empty() || acSquad.Then || !acSquad.Count || !m_walks.count(acSquad.SquadOut::Order) || HolderOf(acSquad.Home) != acSquad.Side)
        return false;
    aRoute.Is = Route::State::kWalks;
    ++aRoute.Version; // what they walk now is not it any more
    return true;
}

bool War::ChangeSquad(uint32_t aId, const SquadOrder& acOrder, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto it = m_squads.find(aId);
    if (it == m_squads.end() || it->second.Follower || it->second.Musters) // on their way to join somebody: a new order goes before that
    {
        aWhyNot = it == m_squads.end() ? "those men are home again" : "they run after a commander, he tells them what to do";
        return false;
    }
    SquadOut& squad = it->second;
    const auto cRoute = m_routes.find(squad.Route);
    if (cRoute == m_routes.end() || !TurnsBack(squad, cRoute->second, acPlayer))
    {
        aWhyNot = "they are on the way home";
        return false;
    }
    if (acOrder.Does == Duty::kJoin)
    {
        const Army* pLead = Find(acOrder.With);
        if (!pLead || pLead->Side != squad.Side || pLead->Is > State::kSiege || !pLead->Walk.IsOn())
        {
            aWhyNot = "that commander isn't out any more";
            return false;
        }
        squad.Then = acOrder;
        squad.ThenBy = acPlayer;
        cRoute->second.Is = Route::State::kHome;
    }
    else
    {
        Route plan{};
        if (!PlanSquad(squad.Side, squad.Home, acOrder, plan, aWhyNot))
            return false;
        cRoute->second.Stops = std::move(plan.Stops);
        cRoute->second.IsRound = plan.IsRound;
        cRoute->second.By = acPlayer;
        ++cRoute->second.Version;
        squad.Then.reset(); // what they were going to do once home is off
        squad.Squad::Order = acOrder;
        squad.IsThere = false;
    }
    squad.By = acPlayer;
    if (!acPlayer.empty())
        m_played.insert(squad.Side);
    return true;
}

bool War::EndSquad(uint32_t aId, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto it = m_squads.find(aId);
    if (it == m_squads.end())
    {
        aWhyNot = "those men are home again";
        return false;
    }
    if (!acPlayer.empty())
        m_played.insert(it->second.Side);
    it->second.Then.reset();
    if (const auto cRoute = m_routes.find(it->second.Route); cRoute != m_routes.end())
        cRoute->second.Is = Route::State::kHome;
    if (Army* pArmy = it->second.Follower ? Find(it->second.Follower) : nullptr; pArmy && pArmy->Is == State::kMarch && pArmy->Walk.IsOn())
        TurnHome(*pArmy, "We were called home.");
    return true;
}

std::vector<War::Squad> War::SquadsOf(uint8_t aSide) const noexcept
{
    std::vector<Squad> all;
    for (const auto& [_, squad] : m_squads)
    {
        if (squad.Side == aSide)
            all.push_back(squad);
    }
    return all;
}

void War::WatchSquads() noexcept
{
    FollowJoins();
    WatchJailbreaks();
    std::vector<SquadAgain> again = std::exchange(m_again, {});
    for (auto it = m_squads.begin(); it != m_squads.end();)
    {
        SquadOut& squad = it->second;
        const auto cRoute = squad.Route ? m_routes.find(squad.Route) : m_routes.end();
        const auto cOrder = m_issued.find(squad.SquadOut::Order);
        bool isOver = false;
        if (squad.Squad::Order.Does == Duty::kJoin)
        {
            if (!squad.Follower && cOrder != m_issued.end())
                squad.Follower = cOrder->second.Army;
            const Army* pArmy = squad.Follower ? Find(squad.Follower) : nullptr;
            isOver = squad.Follower ? !pArmy || pArmy->Is > State::kSiege || !pArmy->Follows : cOrder == m_issued.end() || cOrder->second.Status == Status::kLost || cOrder->second.Status == Status::kDone;
            if (const auto cHead = pArmy ? pArmy->Walk.Head() : std::nullopt)
            {
                squad.X = cHead->X, squad.Y = cHead->Y;
                squad.Count = pArmy->Walk.GetAlive();
            }
        }
        else if (cRoute == m_routes.end())
        {
            isOver = true;
            if (squad.Then && squad.Back)
            {
                // Back in the barracks, and off to the next thing
                Kinds men = squad.Men;
                for (size_t i = 0, all = Sum(men); all > squad.Back && i < 1000; ++i)
                {
                    if (men[i % men.size()])
                        --men[i % men.size()], --all;
                }
                again.push_back({squad.Side, squad.Home, men, *squad.Then, squad.ThenBy, 0.});
            }
        }
        else
        {
            Route& route = cRoute->second;
            const bool cIsOut = m_walks.count(squad.SquadOut::Order) != 0;
            if (cIsOut && route.Men)
            {
                squad.Count = route.Men;
                squad.X = route.X, squad.Y = route.Y;
            }
            const SquadOrder& order = squad.Squad::Order;
            const bool cWasThere = squad.IsThere;
            squad.IsThere = false;
            if (order.Does != Duty::kPatrol && !route.Stops.empty())
            {
                const Route::Stop& stop = route.Stops.back();
                const BattleRoad *pUp = stop.Spur ? BattleRoad::Spur(stop.Spur - 1, false) : nullptr, *pRoad = pUp ? pUp : BattleRoad::Of(stop.Place, stop.To);
                const auto cSpot = pRoad ? pRoad->At(pUp ? pUp->GetLength() : stop.Part * pRoad->GetLength()) : BattleRoad::Place{};
                squad.IsThere = cIsOut && route.Is == Route::State::kRests && pRoad && Apart(route.X, route.Y, cSpot.X, cSpot.Y) < kOtherRoad;
                // They have stood there as long as they were told
                if (cWasThere && !squad.IsThere && route.Is == Route::State::kWalks && order.Hours > 0.)
                    route.Is = Route::State::kHome;
            }
        }
        if (isOver)
            it = m_squads.erase(it);
        else
            ++it;
    }
    for (const SquadAgain& one : again)
    {
        if (one.Until > 0. && one.Until > m_hours && HolderOf(one.Home) == one.Side && Sum(MenAt(one.Side, one.Home).Free) < Sum(one.Men))
        {
            m_again.push_back(one); // not all of them are home yet
            continue;
        }
        std::string why;
        SendMen(one.Side, one.Home, one.Until > 0. ? PickMen(one.Side, one.Home, one.Men, Sum(one.Men)) : one.Men, one.Order, one.By, "they were told so on the road", why);
    }
}

// They leave their place and run, until they are with those they belong to
uint32_t War::FollowMen(const Command& acCommand, Issued& aIssued, std::string& aWhyNot, bool aIsDry) noexcept
{
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return 0u;
    };
    const Army* pLead = Find(acCommand.Joins);
    if (!pLead || pLead->Side != acCommand.Side || pLead->Is > State::kSiege || !pLead->Walk.IsOn() || pLead->Why == Purpose::kHome)
        return cNo("that commander isn't out any more");
    const size_t cFrom = acCommand.From;
    const double cCan = WhoCanGo(acCommand.Side, cFrom);
    const Kinds cMen = PickMen(acCommand.Side, cFrom, acCommand.Men, cCan);
    const uint32_t cPicked = Sum(cMen), cCount = Sum(acCommand.Men) ? cPicked : static_cast<uint32_t>(acCommand.Count ? std::min<double>(acCommand.Count, cCan) : cCan);
    if (!cCount)
    {
        aWhyNot = WhoStays(acCommand.Side, cFrom);
        return 0u;
    }
    const size_t cTo = pLead->To;
    if (cTo == cFrom || !BattleRoad::Of(cFrom, cTo))
        return cNo("there's no road to where they go");
    if (aIsDry)
        return ~0u;
    const uint32_t cLead = pLead->Id;
    const Purpose cWhy = pLead->Why;
    const uint8_t cFor = pLead->For;
    Army* pArmy = Send(acCommand.Side, cWhy, cFrom, cTo, cCount, !acCommand.Player.empty()); // Find's isn't good any more
    if (!pArmy)
        return cNo("there's no road to where they go");
    TakeMen(acCommand.Side, cFrom, cCount, cMen);
    if (cPicked)
    {
        WarMix::Men each{};
        std::copy(cMen.begin(), cMen.end(), each.begin());
        Dress(pArmy, WarMix::Parts(each));
    }
    pArmy->For = cFor;
    pArmy->Follows = cLead;
    pArmy->IsMet = true;
    pArmy->Says = "Run! Our commander is ahead of us.";
    pArmy->Walk.Hurry(static_cast<float>(kCatchesUp));
    aIssued.Army = pArmy->Id;
    if (acCommand.Count && cCount < acCommand.Count)
    {
        aIssued.Status = Status::kChanged;
        aIssued.Why = "only " + std::to_string(cCount) + " could go";
    }
    return pArmy->Id;
}

bool War::JoinUp(uint32_t aId, uint32_t aArmy, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return false;
    };
    const auto it = m_squads.find(aId);
    if (it == m_squads.end())
        return cNo("those men are home again");
    SquadOrder order{};
    order.Does = Duty::kWait;
    order.Place = it->second.Home;
    order.Past = static_cast<uint8_t>(BattleRoad::kPlaces);
    if (aArmy)
    {
        const Army* pLead = Find(aArmy);
        const auto cHead = pLead && pLead->Walk.IsOn() ? pLead->Walk.Head() : std::nullopt;
        if (!pLead || pLead->Side != it->second.Side || pLead->Is > State::kSiege || !cHead)
            return cNo("that commander isn't out any more");
        if (!FeedRoom(aArmy))
            return cNo("he can't lead any more, nobody has more than 50 men under him");
        order.X = cHead->X, order.Y = cHead->Y, order.With = aArmy;
    }
    else
    {
        const auto cChief = m_chiefs.find(acPlayer);
        if (cChief == m_chiefs.end())
            return cNo("nobody can see where you are, stand outside first");
        if (!cChief->second.Room)
            return cNo("you can't lead any more, 50 is the most");
        order.X = cChief->second.X, order.Y = cChief->second.Y, order.With = kToPlayer;
    }
    if (!ChangeSquad(aId, order, acPlayer, aWhyNot))
        return false;
    it->second.Then.reset();
    if (!aArmy)
        m_toPlayer[aId] = acPlayer;
    return true;
}

bool War::StormWithSquad(uint32_t aId, size_t aPlace, const std::string& acPlayer, std::string& aWhyNot, bool aIsHelp) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return false;
    };
    const auto it = m_squads.find(aId);
    if (it == m_squads.end() || m_takenOver.count(aId))
        return cNo("those men are gone");
    SquadOut& squad = it->second;
    if (squad.Follower || squad.Squad::Order.Does == Duty::kJoin || squad.Musters)
        return cNo("they run after a commander, he tells them what to do");
    const auto cRoute = m_routes.find(squad.Route);
    if (cRoute == m_routes.end() || !TurnsBack(squad, cRoute->second, acPlayer))
        return cNo("they are on the way home");
    if (!m_walks.count(squad.SquadOut::Order) || !squad.Count)
        return cNo("they haven't set out yet");
    const City* pTown = TownAt(aPlace);
    if (aIsHelp ? !MayAid(squad.Side, aPlace) : !pTown || !IsAttackable(aPlace) || pTown->Owner == squad.Side)
        return cNo(aIsHelp ? "it isn't yours or your friends'" : "nobody can take that place");
    const uint8_t cSide = squad.Side, cOwner = pTown ? pTown->Owner : cSide;
    if (!aIsHelp && GetRelation(cSide, cOwner) == Relation::kAlly)
        return cNo("it belongs to your allies");
    if (!aIsHelp && HasSworn(cSide, cOwner))
        return cNo(std::string("your side has sworn peace with ") + BattleSide::All()[cOwner].cpName);

    WarMix::Men each{};
    std::copy(squad.Men.begin(), squad.Men.end(), each.begin());
    const BattleSide::Mix cMix = WarMix::Count(each) > 0. ? WarMix::Parts(each) : WarMix::Usual(cSide);
    const uint32_t cMen = squad.Count;
    Army* pArmy = nullptr;
    for (Army& army : m_armies) // the groups picked with them go in the same one
    {
        const auto cHead = aIsHelp && army.Walk.IsOn() ? army.Walk.Head() : std::nullopt;
        if (aIsHelp ? cHead && army.Side == cSide && army.Is == State::kMarch && army.Own.Returns && army.Own.Place == aPlace && army.Waits <= 0. && std::hypot(cHead->X - squad.X, cHead->Y - squad.Y) < 2500.
                    : army.Side == cSide && army.To == aPlace && army.Why == Purpose::kAttack && army.IsFriend && !army.IsByHand && !army.Musters && army.Is <= State::kSiege && army.Walk.IsOn())
        {
            pArmy = &army;
            break;
        }
    }
    if (pArmy)
        AddMen(*pArmy, cMen, cMix);
    else
    {
        // Over the road to it that comes closest to where they stand, the one from home if it is about as close
        size_t from = BattleRoad::kPlaces;
        double way = 0.;
        float best = 1e30f;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const BattleRoad* pRoad = place != aPlace ? BattleRoad::Of(place, aPlace) : nullptr;
            if (!pRoad)
                continue;
            float off = 0.f;
            const double cWay = pRoad->Find(static_cast<float>(squad.X), static_cast<float>(squad.Y), 0., pRoad->GetLength(), &off);
            off += place == squad.Home ? 0.f : 1500.f;
            if (off < best)
                best = off, way = cWay, from = place;
        }
        pArmy = from < BattleRoad::kPlaces ? Send(cSide, aIsHelp ? Purpose::kHelp : Purpose::kAttack, from, aPlace, cMen, true, way) : nullptr;
        if (!pArmy)
            return cNo("no road leads there");
        Dress(pArmy, cMix);
        if (aIsHelp)
        {
            pArmy->Start = squad.Home;
            pArmy->IsMet = true;
            StartAid(*pArmy, aPlace);
        }
    }
    if (!acPlayer.empty())
        pArmy->Told.insert(acPlayer);
    if (!aIsHelp)
        BondOf(cSide, cOwner).TruceUntil = m_hours;
    if (!acPlayer.empty())
        m_played.insert(cSide);
    m_takenOver.insert(aId);
    if (const auto again = m_squads.find(aId); again != m_squads.end())
    {
        again->second.Then.reset();
        again->second.Squad::Order.With = 0;
        again->second.By = acPlayer;
    }
    if (!acPlayer.empty())
        m_news.push_back(acPlayer + " sends " + std::to_string(cMen) + " " + BattleSide::All()[cSide].cpMen + (aIsHelp ? " to help " : " to take ") + NameOf(aPlace));
    return true;
}

uint32_t War::GroupJoins(uint32_t aSquad, float aX, float aY, uint32_t aMen) noexcept
{
    constexpr float kReach = 1600.f;
    const auto it = m_squads.find(aSquad);
    if (it == m_squads.end() || !aMen)
        return 0;
    if (m_takenOver.count(aSquad)) // wherever these walk, they are with the army already (StormWithSquad)
    {
        it->second.Count -= std::min(it->second.Count, aMen);
        if (const auto cWalk = m_walks.find(it->second.SquadOut::Order); cWalk != m_walks.end())
            cWalk->second.Back += aMen; // they are not lost
        return aMen;
    }
    SquadOut& squad = it->second;
    SquadOrder& order = squad.Squad::Order;
    if (order.Does != Duty::kWait || !order.With)
        return 0;
    WarMix::Men each{};
    std::copy(squad.Men.begin(), squad.Men.end(), each.begin());
    const BattleSide::Mix cMix = WarMix::Count(each) > 0. ? WarMix::Parts(each) : BattleSide::Mix{};
    uint32_t take = 0;
    if (order.With == kToPlayer)
    {
        const auto cWho = m_toPlayer.find(aSquad);
        const auto cChief = cWho == m_toPlayer.end() ? m_chiefs.end() : m_chiefs.find(cWho->second);
        if (cChief == m_chiefs.end() || std::hypot(cChief->second.X - aX, cChief->second.Y - aY) > kReach)
            return 0;
        take = std::min(aMen, cChief->second.Room);
        if (!take)
        {
            order.With = 0;
            return 0;
        }
        cChief->second.Room -= take;
        // So many of each kind as the group has
        const WarMix::Men cEach = WarMix::Of(WarMix::IsEmpty(cMix) ? WarMix::Usual(squad.Side) : cMix, take);
        Joined joined{cWho->second, squad.Side, {}, squad.Home, aX, aY};
        for (uint32_t n = 0; n < take; ++n)
        {
            size_t best = 0;
            for (size_t i = 1; i < cEach.size(); ++i)
                best = cEach[i] - joined.Men[i] > cEach[best] - joined.Men[best] ? i : best;
            ++joined.Men[best];
        }
        m_joined.push_back(joined);
    }
    else
    {
        Army* pLead = Find(order.With);
        const auto cHead = pLead && pLead->Walk.IsOn() ? pLead->Walk.Head() : std::nullopt;
        // In a fight they wait next to it, until it's over
        if (!pLead || pLead->Side != squad.Side || pLead->Is != State::kMarch || !cHead || std::hypot(cHead->X - aX, cHead->Y - aY) > kReach)
            return 0;
        const uint32_t cArmy = order.With;
        take = std::min(aMen, FeedRoom(cArmy));
        if (!take)
        {
            order.With = 0;
            return 0;
        }
        AddMen(*pLead, take, cMix);
        pLead = Find(cArmy);
        if (const uint32_t cCaptains = pLead ? std::max(pLead->Walk.CountCaptains(), 1u) : 0u)
        {
            const uint32_t cHas = (kMostUnderOne * cCaptains - std::min(kMostUnderOne * cCaptains, FeedRoom(cArmy)) + cCaptains - 1) / cCaptains;
            for (Named& officer : m_officers)
            {
                if (officer.Army == cArmy && officer.Side == squad.Side && officer.Rule.Most < cHas)
                    officer.Rule.Most = static_cast<uint8_t>(std::min(kMostUnderOne, (cHas + 4) / 5 * 5));
            }
        }
        m_news.push_back(std::to_string(take) + " " + BattleSide::All()[squad.Side].cpMen + " have joined their commander");
    }
    squad.Count -= std::min(squad.Count, take);
    if (const auto cWalk = m_walks.find(squad.SquadOut::Order); cWalk != m_walks.end())
        cWalk->second.Back += take; // they're somebody's, not lost
    return take;
}

// Whom they walk to has moved on: their road goes there
void War::FollowJoins() noexcept
{
    struct Again
    {
        uint32_t Id;
        SquadOrder Order;
        std::string By;
    };
    std::vector<Again> again;
    for (auto& [id, squad] : m_squads)
    {
        SquadOrder& order = squad.Squad::Order;
        if (order.Does != Duty::kWait || !order.With)
            continue;
        double x = 0., y = 0.;
        if (order.With == kToPlayer)
        {
            const auto cWho = m_toPlayer.find(id);
            const auto cChief = cWho == m_toPlayer.end() ? m_chiefs.end() : m_chiefs.find(cWho->second);
            if (cChief == m_chiefs.end())
                continue;
            x = cChief->second.X, y = cChief->second.Y;
        }
        else
        {
            const Army* pLead = Find(order.With);
            const auto cHead = pLead && pLead->Walk.IsOn() ? pLead->Walk.Head() : std::nullopt;
            if (!pLead || pLead->Side != squad.Side || pLead->Is > State::kSiege || !cHead)
            {
                order.With = 0; // he is gone: they wait where they are sent to
                continue;
            }
            x = cHead->X, y = cHead->Y;
        }
        if (std::hypot(x - order.X, y - order.Y) > std::max(1500., 0.25 * std::hypot(x - squad.X, y - squad.Y)))
        {
            SquadOrder next = order;
            next.X = x, next.Y = y;
            again.push_back({id, next, squad.By});
        }
    }
    for (const Again& next : again)
    {
        std::string why;
        if (!ChangeSquad(next.Id, next.Order, next.By, why))
        {
            if (const auto it = m_squads.find(next.Id); it != m_squads.end())
                it->second.Squad::Order.X = next.Order.X, it->second.Squad::Order.Y = next.Order.Y;
        }
    }
    std::erase_if(m_toPlayer, [&](const auto& acOne) { return !m_squads.count(acOne.first); });
}

std::vector<War::Feed> War::FeedsOf(uint32_t aArmy) const noexcept
{
    std::vector<Feed> all;
    const auto itLead = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acOne) { return acOne.Id == aArmy; });
    if (!aArmy || itLead == m_armies.end() || itLead->Is > State::kSiege || !itLead->Walk.IsOn())
        return all;
    const double cPace = std::max(m_rules.Road.Pace, 1.);
    const auto cLeft = [](const Army& acOne) { return std::max(0., acOne.Walk.GetRoad().GetLength() - acOne.Walk.GetWay()); };
    const double cTheirs = cLeft(*itLead);
    const auto cUntil = [&](double aWay) { // both go to the same place, one of them faster
        const double cThere = aWay / (cPace * kCatchesUp);
        return itLead->Is != State::kMarch || itLead->Waits > 0. || itLead->Rests > 0. ? std::max(0., aWay - cTheirs) / (cPace * kCatchesUp) : std::min(cThere, std::max(0., aWay - cTheirs) / (cPace * (kCatchesUp - 1.)));
    };
    for (const Army& army : m_armies)
    {
        if (army.Follows != aArmy || army.Is != State::kMarch || !army.Walk.IsOn())
            continue;
        Feed one{};
        one.Id = army.Id;
        one.Men = army.Walk.GetAlive();
        one.From = army.From;
        if (const auto cHead = army.Walk.Head())
            one.X = cHead->X, one.Y = cHead->Y;
        one.Seconds = std::max(army.Waits, 0.) + cUntil(cLeft(army));
        all.push_back(one);
    }
    for (const auto& [order, issued] : m_issued) // a courier has their orders
    {
        if (issued.Cmd.Joins != aArmy || issued.Army || (issued.Status != Status::kAccepted && issued.Status != Status::kChanged) || issued.Cmd.From >= BattleRoad::kPlaces)
            continue;
        const auto cRiding = m_riding.find(order);
        if (cRiding == m_riding.end() && std::none_of(m_carried.begin(), m_carried.end(), [&](const auto& acOne) { return std::count(acOne.second.begin(), acOne.second.end(), order); }))
            continue;
        Feed one{};
        one.Men = issued.Cmd.Count;
        one.From = issued.Cmd.From;
        if (const auto cMiddle = MiddleOf(one.From))
            one.X = cMiddle->X, one.Y = cMiddle->Y;
        const BattleRoad* pRoad = one.From != itLead->To ? BattleRoad::Of(one.From, itLead->To) : nullptr;
        one.Seconds = (cRiding == m_riding.end() ? 0. : std::max(0., cRiding->second.Latest)) + (pRoad ? cUntil(pRoad->GetLength()) : 0.);
        all.push_back(one);
    }
    return all;
}

uint32_t War::FeedRoom(uint32_t aArmy) const noexcept
{
    const auto it = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acOne) { return acOne.Id == aArmy; });
    if (!aArmy || it == m_armies.end() || it->Is > State::kSiege || !it->Walk.IsOn() || (it->Why == Purpose::kHome && !MeetingAt(it->Works.empty() ? WorkSpot{} : it->Works.front())) || it->Follows)
        return 0;
    const uint32_t cMen = it->Is == State::kMarch ? it->Walk.GetAlive() : it->Left.value_or(it->Walk.GetAlive());
    uint32_t has = cMen;
    for (const Feed& feed : FeedsOf(aArmy))
        has += feed.Men;
    const uint32_t cMost = kMostUnderOne * std::max(it->Walk.CountCaptains(), 1u);
    return cMost - std::min(cMost, has);
}

uint32_t War::FeedMen(uint8_t aSide, uint32_t aArmy, uint32_t aCount, size_t aFrom, const std::string& acPlayer, std::vector<uint32_t>& aOrders, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return 0u;
    };
    const Army* pLead = Find(aArmy);
    if (!pLead || pLead->Side != aSide || pLead->Is > State::kSiege || !pLead->Walk.IsOn())
        return cNo("that commander isn't out any more");
    if (pLead->Why == Purpose::kHome && (pLead->Works.empty() || !MeetingAt(pLead->Works.front())))
        return cNo("he is on his way home");
    if (!pLead->Follows && !pLead->Works.empty() && MeetingAt(pLead->Works.front()))
    {
        const uint32_t cFits = FeedRoom(aArmy);
        return cFits ? FeedAtSpot(aSide, aArmy, std::min(aCount ? aCount : cFits, cFits), aFrom, acPlayer, aWhyNot) : cNo("he can't lead any more, nobody has more than 50 men under him");
    }
    if (pLead->Follows)
        return cNo("those men run after somebody themselves");
    const uint32_t cRoom = FeedRoom(aArmy);
    if (!cRoom)
        return cNo("he can't lead any more, nobody has more than 50 men under him");
    uint32_t left = std::min(aCount ? aCount : cRoom, cRoom);
    const size_t cTo = pLead->To;
    const auto cHead = pLead->Walk.Head();
    std::vector<std::pair<double, size_t>> from;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if ((aFrom < BattleRoad::kPlaces && place != aFrom) || HolderOf(place) != aSide)
            continue;
        const auto cMiddle = MiddleOf(place);
        if (place == cTo || !BattleRoad::Of(place, cTo) || WhoCanGo(aSide, place) < 1.)
            continue;
        from.emplace_back(cHead && cMiddle ? Apart(static_cast<float>(cMiddle->X), static_cast<float>(cMiddle->Y), cHead->X, cHead->Y) : 0., place);
    }
    if (from.empty())
        return cNo(aFrom >= BattleRoad::kPlaces ? "nobody in your barracks can leave" : HolderOf(aFrom) != aSide ? "that place isn't yours" : aFrom == cTo ? "they are on their way there already" : "nobody there can leave");
    std::sort(from.begin(), from.end());
    uint32_t sent = 0;
    for (size_t i = 0; i < from.size() && i < kFeedsFrom && left; ++i)
    {
        const size_t cPlace = from[i].second;
        // Those who were told to go already and whom the courier hasn't reached are still in the barracks
        double told = 0.;
        for (const auto& [order, issued] : m_issued)
            told += issued.Cmd.Joins && !issued.Army && issued.Status == Status::kAccepted && issued.Cmd.From == cPlace && m_riding.count(order) ? issued.Cmd.Count : 0.;
        const auto cGo = static_cast<uint32_t>(std::clamp(std::floor(WhoCanGo(aSide, cPlace) - told), 0., static_cast<double>(left)));
        if (!cGo)
            continue;
        Command command{};
        command.What = Command::Kind::kReinforce;
        command.Side = aSide;
        command.Player = acPlayer;
        command.From = static_cast<uint8_t>(cPlace);
        command.Target = static_cast<uint8_t>(cTo);
        command.Count = static_cast<uint16_t>(cGo);
        command.Joins = aArmy;
        std::string why;
        const uint32_t cOrder = Issue(command, why);
        if (!cOrder)
        {
            aWhyNot = why;
            continue;
        }
        aOrders.push_back(cOrder);
        sent += cGo;
        left -= cGo;
    }
    if (!sent)
        return aWhyNot.empty() ? cNo("nobody in the barracks near him can leave") : 0u;
    aWhyNot.clear();
    // Whoever hands him men by name wants him to have them: his own number goes up with it
    pLead = Find(aArmy);
    if (const uint32_t cCaptains = pLead ? std::max(pLead->Walk.CountCaptains(), 1u) : 0u)
    {
        const uint32_t cHas = (kMostUnderOne * cCaptains - std::min(kMostUnderOne * cCaptains, FeedRoom(aArmy)) + cCaptains - 1) / cCaptains;
        for (Named& officer : m_officers)
        {
            if (officer.Army == aArmy && officer.Side == aSide && officer.Rule.Most < cHas)
                officer.Rule.Most = static_cast<uint8_t>(std::min(kMostUnderOne, (cHas + 4) / 5 * 5));
        }
    }
    return sent;
}

void War::Supply() noexcept
{
    m_owed.clear();
    std::erase_if(m_supplied, [&](const auto& acOne) { return acOne.second < m_asks.Now - 120.; });
    std::vector<std::pair<uint32_t, uint32_t>> lacking; // commander's army, and how many more he needs
    for (const Army& army : m_armies)
    {
        if (army.Is != State::kMarch || !army.Wants || !m_played.count(army.Side) || !IsEndless(army.Side))
            continue;
        uint32_t coming = 0;
        for (const Feed& feed : FeedsOf(army.Id)) // running to him already, or a courier has their orders
            coming += feed.Men;
        if (const uint32_t cLacks = std::min(army.Wants - std::min(army.Wants, coming), FeedRoom(army.Id)))
            lacking.emplace_back(army.Id, cLacks);
    }
    std::map<uint8_t, double> spare; // who stands ready in a side's barracks, not counted twice
    for (const auto& [id, lacks] : lacking)
    {
        const Army* pLead = Find(id);
        if (!pLead)
            continue;
        const uint8_t cSide = pLead->Side;
        const size_t cTo = pLead->To;
        auto [it, isNew] = spare.try_emplace(cSide, 0.);
        for (size_t place = 0; isNew && place < BattleRoad::kPlaces; ++place)
        {
            if (place != cTo && HolderOf(place) == cSide && BattleRoad::Of(place, cTo))
                it->second += std::floor(WhoCanGo(cSide, place));
        }
        const auto cReady = static_cast<uint32_t>(std::max(0., std::min<double>(it->second, lacks)));
        it->second -= cReady;
        if (cReady < lacks)
            m_owed[cSide] += lacks - cReady;
        // A handful at a time, so that not every single man gets his own courier
        if (cReady >= std::min(lacks, 5u) && m_asks.Now >= m_supplied[id])
        {
            std::vector<uint32_t> orders;
            std::string why;
            FeedMen(cSide, id, cReady, BattleRoad::kPlaces, {}, orders, why);
            m_supplied[id] = m_asks.Now + 15.;
        }
    }
}

void War::FeedHungry() noexcept
{
    constexpr double kInTime = 400., kWorthIt = 0.6; // seconds a commander waits for them, and what part of what he lacks has to be there for it
    const auto cHungry = std::exchange(m_hungry, {});
    for (const auto& [army, men] : cHungry)
    {
        const Army* pLead = Find(army);
        if (!pLead || pLead->Is != State::kMarch || pLead->IsFriend)
            continue;
        const auto cHead = pLead->Walk.Head();
        const size_t cTo = pLead->To;
        const uint8_t cSide = pLead->Side;
        if (!cHead)
            continue;
        // Only from where they can be with him in time
        double can = 0.;
        std::vector<std::pair<double, size_t>> from;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const BattleRoad* pRoad = place != cTo && HolderOf(place) == cSide ? BattleRoad::Of(place, cTo) : nullptr;
            if (!pRoad || WhoCanGo(cSide, place) < 5.)
                continue;
            const double cTime = std::max(0., pRoad->GetLength() - std::max(0., pLead->Walk.GetRoad().GetLength() - pLead->Walk.GetWay())) / (std::max(m_rules.Road.Pace, 1.) * kCatchesUp);
            if (cTime < kInTime)
                from.emplace_back(cTime, place), can += WhoCanGo(cSide, place);
        }
        if (can < kWorthIt * men)
            continue;
        std::sort(from.begin(), from.end());
        uint32_t left = men;
        std::vector<uint32_t> orders;
        std::string why, places;
        for (size_t i = 0; i < from.size() && i < kFeedsFrom && left; ++i)
        {
            const uint32_t cGo = FeedMen(cSide, army, left, from[i].second, {}, orders, why);
            left -= std::min(left, cGo);
            places += cGo ? (places.empty() ? "" : " and ") + std::string(NameOf(from[i].second)) : std::string();
        }
        if (left < men)
            m_news.push_back("a commander of " + std::string(BattleSide::All()[cSide].cpName) + " in front of " + NameOf(cTo) + " calls for more men: " + std::to_string(men - left) + " run to him from " + places);
    }
}

void War::WatchFollowers() noexcept
{
    for (Army& army : m_armies)
    {
        if (!army.Follows || army.Is != State::kMarch || !army.Walk.IsOn())
            continue;
        Army* pLead = Find(army.Follows);
        const auto cHead = army.Walk.Head();
        if (!pLead || pLead->Is > State::kSiege || !pLead->Walk.IsOn() || pLead->Why == Purpose::kHome || !cHead)
        {
            TurnHome(army, "The men we ran after are gone. Home."); // clears Follows
            continue;
        }
        if (pLead->Is != State::kMarch)
        {
            army.Lags = false; // in a fight already: straight to it
            continue;
        }
        const auto cTheirs = pLead->Walk.Head();
        if (cTheirs && Apart(cHead->X, cHead->Y, cTheirs->X, cTheirs->Y) < kIsWith)
        {
            const uint32_t cMen = army.Walk.GetAlive();
            for (auto& [_, issued] : m_issued)
            {
                if (issued.Army != army.Id)
                    continue;
                issued.Status = Status::kDone;
                issued.Why = "they are with their commander";
            }
            m_news.push_back(std::to_string(cMen) + " " + BattleSide::All()[army.Side].cpMen + " have caught up with the men on the way to " + NameOf(pLead->To));
            AddMen(*pLead, cMen, army.Mix);
            army.Walk.Stop();
            army.Is = State::kHeld;
            army.Why = Purpose::kHome; // nobody has to hear of these any more
            army.Follows = 0;
            army.Lags = false;
            continue;
        }
        const BattleRoad& road = pLead->Walk.GetRoad();
        // Those they run after have turned to another place
        if (army.To != pLead->To)
        {
            size_t from = army.From;
            const BattleRoad* pNew = nullptr;
            float best = std::numeric_limits<float>::max();
            for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
            {
                const BattleRoad* pRoad = place == pLead->To ? nullptr : BattleRoad::Of(place, pLead->To);
                float off = 0.f;
                if (!pRoad)
                    continue;
                static_cast<void>(pRoad->Find(cHead->X, cHead->Y, 0., pRoad->GetLength(), &off));
                if (off < best)
                    best = off, pNew = pRoad, from = place;
            }
            if (!pNew || best > kNextTo)
            {
                TurnHome(army, "They went another way. Home.");
                continue;
            }
            army.To = pLead->To;
            army.From = from;
            army.Via.clear();
            army.Why = pLead->Why;
            army.Walk.Turn(*pNew);
        }
        // Ahead of them on the same road: they wait there
        float off = 0.f;
        const double cAt = road.Find(cHead->X, cHead->Y, 0., road.GetLength(), &off);
        army.Lags = off < kOnTheWay && cAt > pLead->Walk.GetWay();
    }
}

// ---- Armies that meet before they storm a place ----------------------------------------------------------------------------------

const std::vector<War::RallySpot>& War::RallySpotsOf(size_t aTarget) noexcept
{
    static std::map<size_t, std::vector<RallySpot>> s_spots;
    const auto [it, isNew] = s_spots.try_emplace(aTarget);
    if (!isNew || aTarget >= BattleRoad::kPlaces)
        return it->second;
    std::vector<std::pair<double, size_t>> roads;
    for (size_t other = 0; other < BattleRoad::kPlaces; ++other)
    {
        if (const BattleRoad* pRoad = other == aTarget ? nullptr : BattleRoad::Of(other, aTarget))
            roads.emplace_back(pRoad->GetLength(), other);
    }
    std::sort(roads.begin(), roads.end());
    for (const auto& [length, other] : roads)
    {
        const auto cAt = BattleRoad::Of(other, aTarget)->At(std::max(length / 2., length - kMeetsBefore));
        if (it->second.size() >= kMostSpots || CityGate::IsWalledIn(cAt.X, cAt.Y) || std::any_of(it->second.begin(), it->second.end(), [&](const RallySpot& acOne) { return Apart(acOne.X, acOne.Y, cAt.X, cAt.Y) < kSameSpot; }))
            continue;
        it->second.push_back({static_cast<uint8_t>(other), cAt.X, cAt.Y, cAt.Z});
    }
    return it->second;
}

uint32_t War::GatherAt(uint8_t aSide, size_t aTarget, const RallySpot& acSpot, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const auto cNo = [&](const char* acpWhy) {
        aWhyNot = acpWhy;
        return 0u;
    };
    aWhyNot.clear();
    const auto cHolder = aTarget < BattleRoad::kPlaces ? HolderOf(aTarget) : std::nullopt;
    if (aSide >= BattleSide::All().size() || !cHolder)
        return cNo("there's nobody to go to");
    if (*cHolder == aSide)
        return cNo("that place is yours");
    if (GetRelation(aSide, *cHolder) == Relation::kAlly)
        return cNo("they're allies");
    if (HasTruce(aSide, *cHolder))
        return cNo("you have a truce with them");
    if (!IsAttackable(aTarget))
        return cNo("nobody can take that place now");
    // One of the spots there, the closest to what somebody pointed at
    const auto& spots = RallySpotsOf(aTarget);
    const auto it = std::min_element(spots.begin(), spots.end(), [&](const RallySpot& acOne, const RallySpot& acOther) { return Apart(acOne.X, acOne.Y, acSpot.X, acSpot.Y) < Apart(acOther.X, acOther.Y, acSpot.X, acSpot.Y); });
    if (it == spots.end())
        return cNo("no road leads there");
    RallyOf rally{};
    rally.Id = ++m_lastRally;
    rally.Side = aSide;
    rally.Target = aTarget;
    rally.Spot = *it;
    rally.By = acPlayer;
    rally.Until = m_hours + kLongest;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    m_rallies[rally.Id] = std::move(rally);
    m_news.push_back(std::string(BattleSide::All()[aSide].cpName) + " gathers men in front of " + NameOf(aTarget));
    return m_lastRally;
}

bool War::MeetsOthers(Army& aArmy) noexcept
{
    const auto it = m_rallies.find(aArmy.Rally);
    if (it == m_rallies.end() || !aArmy.Walk.IsOn())
        return false;
    const RallySpot& spot = it->second.Spot;
    const auto cBy = [&](const BattleRoad& acRoad) {
        float off = 0.f;
        const double cWay = acRoad.Find(static_cast<float>(spot.X), static_cast<float>(spot.Y), 0., acRoad.GetLength(), &off);
        return off < kOnTheWay ? cWay : -1.;
    };
    const BattleRoad& road = aArmy.Walk.GetRoad();
    aArmy.MeetsAt = it->second.IsFromBothSides ? -1. : cBy(road);
    if (aArmy.MeetsAt < 0. && !it->second.IsFromBothSides && aArmy.Via.empty() && spot.Past != aArmy.From && spot.Past != aArmy.To)
    {
        // Around, so that they come by there, unless that's a whole journey
        constexpr double kAround = 2.;
        const std::vector<uint8_t> cVia{spot.Past};
        if (const BattleRoad* pOver = BattleRoad::Along(aArmy.From, cVia, aArmy.To); pOver && pOver->GetLength() < road.GetLength() * kAround && cBy(*pOver) >= 0.)
        {
            aArmy.Via = cVia;
            aArmy.Walk.Turn(*pOver);
            aArmy.MeetsAt = cBy(*pOver);
        }
    }
    // On their own road then, as far from the place as the others: they come at it from another side
    if (aArmy.MeetsAt < 0.)
        aArmy.MeetsAt = std::max(aArmy.Walk.GetRoad().GetLength() / 2., aArmy.Walk.GetRoad().GetLength() - kMeetsBefore);
    aArmy.Says = std::string("We meet the others in front of ") + NameOf(aArmy.To) + ".";
    return true;
}

bool War::CallAlly(uint32_t aRally, uint8_t aAlly, uint32_t aMen, std::string& aAnswer) noexcept
{
    const auto cNo = [&](std::string aWhy) {
        aAnswer = std::move(aWhy);
        return false;
    };
    const auto it = m_rallies.find(aRally);
    if (it == m_rallies.end() || it->second.Is != Rally::State::kGathers)
        return cNo("nobody gathers there any more");
    const RallyOf& rally = it->second;
    if (aAlly >= BattleSide::All().size() || aAlly == rally.Side || GetRelation(rally.Side, aAlly) != Relation::kAlly)
        return cNo("they aren't your allies");
    const auto cHolder = HolderOf(rally.Target);
    if (!cHolder || *cHolder == aAlly || GetRelation(aAlly, *cHolder) == Relation::kAlly || HasTruce(aAlly, *cHolder))
        return cNo("we have no quarrel with them");
    if (IsUnderAttack(aAlly))
        return cNo("we are under attack ourselves");
    // From where most of them have nothing to do, and it isn't far
    size_t from = BattleRoad::kPlaces;
    double best = 0.;
    uint32_t idle = 0;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const BattleRoad* pRoad = HolderOf(place) == aAlly && place != rally.Target ? BattleRoad::Of(place, rally.Target) : nullptr;
        if (!pRoad)
            continue;
        const uint32_t cIdle = ReserveAt(static_cast<uint8_t>(place)).Idle;
        const double cWorth = std::min<double>(cIdle, aMen ? aMen : cIdle) / (1. + pRoad->GetLength() / 60000.);
        if (cWorth > best)
            best = cWorth, from = place, idle = cIdle;
    }
    if (from == BattleRoad::kPlaces || idle < kLeastMen)
        return cNo("we have nobody to spare");
    Command command{};
    command.What = Command::Kind::kAttack;
    command.Side = aAlly;
    command.Player = rally.By;
    command.From = static_cast<uint8_t>(from);
    command.Target = static_cast<uint8_t>(rally.Target);
    command.Count = static_cast<uint16_t>(std::max(kLeastMen, std::min(idle, aMen ? aMen : idle)));
    command.IsRecruit = true;
    command.Rally = aRally;
    std::string why;
    if (!Issue(command, why))
        return cNo(why.empty() ? std::string("we can't") : why);
    aAnswer = std::to_string(command.Count) + " " + BattleSide::All()[aAlly].cpMen + " come from " + NameOf(from);
    return true;
}

std::vector<War::Rally> War::RalliesOf(uint8_t aSide) const noexcept
{
    std::vector<Rally> all;
    for (const auto& [_, rally] : m_rallies)
    {
        if (rally.Side == aSide || std::any_of(rally.Parts.begin(), rally.Parts.end(), [&](const Part& acPart) { return acPart.Side == aSide; }))
            all.push_back(rally);
    }
    for (const Army& army : m_armies)
    {
        if (army.Side != aSide || !army.Musters || army.Is != State::kMarch || army.Waits <= 0. || !army.Walk.IsOn())
            continue;
        Rally rally{};
        rally.Id = kIsMuster | army.Id;
        rally.Side = aSide;
        rally.Target = army.To;
        rally.Spot.Past = static_cast<uint8_t>(army.From);
        if (const auto cMiddle = MiddleOf(army.From))
            rally.Spot.X = cMiddle->X, rally.Spot.Y = cMiddle->Y, rally.Spot.Z = cMiddle->Z;
        rally.Here = army.Walk.GetAlive();
        for (const auto& [_, squad] : m_squads)
            rally.Coming += squad.Musters == army.Id ? squad.Count : 0u;
        rally.Parts.push_back({army.Id, army.Side, army.From, rally.Here, true, 0.});
        rally.Why = "they wait until their road guards are back";
        all.push_back(std::move(rally));
    }
    return all;
}

uint32_t War::StartAssault(uint32_t aRally, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    if (aRally & kIsMuster)
    {
        Army* pArmy = Find(aRally & ~kIsMuster);
        if (!pArmy || !pArmy->Musters || pArmy->Is != State::kMarch)
        {
            aWhyNot = "they have left already";
            return 0;
        }
        pArmy->Waits = std::min(pArmy->Waits, 0.5); // whoever comes in later stays at home
        return aRally;
    }
    const auto it = m_rallies.find(aRally);
    if (it == m_rallies.end() || it->second.Is != Rally::State::kGathers)
    {
        aWhyNot = "nobody gathers there any more";
        return 0;
    }
    // Whoever commands the most of those who are there gets it, and tells the others
    const Part* pMost = nullptr;
    for (const Part& part : it->second.Parts)
    {
        if (part.IsHere && part.Army && (!pMost || std::pair(part.Side == it->second.Side, part.Men) > std::pair(pMost->Side == it->second.Side, pMost->Men)))
            pMost = &part;
    }
    if (!pMost)
    {
        aWhyNot = "nobody is there yet";
        return 0;
    }
    Change change{};
    change.Storms = true;
    return RideAfter(pMost->Army, std::move(change), acPlayer, aWhyNot);
}

bool War::EndRally(uint32_t aRally, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    if (aRally & kIsMuster)
    {
        Army* pArmy = Find(aRally & ~kIsMuster);
        if (!pArmy || !pArmy->Musters || pArmy->Is != State::kMarch)
        {
            aWhyNot = "they have left already";
            return false;
        }
        TurnHome(*pArmy, "We stay at home.");
        return true;
    }
    const auto it = m_rallies.find(aRally);
    if (it == m_rallies.end() || it->second.Is != Rally::State::kGathers)
    {
        aWhyNot = "nobody gathers there any more";
        return false;
    }
    it->second.Is = Rally::State::kOff;
    it->second.Why = "they were called home";
    it->second.Since = 0.;
    std::vector<std::pair<uint32_t, bool>> armies;
    for (const Army& army : m_armies)
    {
        if (army.Rally == aRally && army.Is == State::kMarch)
            armies.emplace_back(army.Id, army.Side == it->second.Side);
    }
    for (const auto& [id, isOurs] : armies)
    {
        std::string why;
        if (CallHome(id, isOurs ? acPlayer : std::string{}, why))
            continue;
        if (Army* pArmy = Find(id)) // nobody can ride to them: they hear it from the others
            TurnHome(*pArmy, "It's called off. Home.");
    }
    return true;
}

void War::WatchRallies(double aSeconds) noexcept
{
    const double cPace = std::max(m_rules.Road.Pace, 1.);
    for (auto it = m_rallies.begin(); it != m_rallies.end();)
    {
        RallyOf& rally = it->second;
        rally.Since += aSeconds;
        rally.Here = rally.Coming = 0;
        rally.Parts.clear();
        for (const Army& army : m_armies)
        {
            if (army.Rally != rally.Id || army.Is > State::kSiege || !army.Walk.IsOn())
                continue;
            const bool cIsHere = army.Is != State::kMarch || army.Walk.GetWay() >= army.MeetsAt - 200.;
            const uint32_t cMen = army.Walk.GetAlive();
            (cIsHere ? rally.Here : rally.Coming) += cMen;
            rally.Parts.push_back({army.Id, army.Side, army.Start, cMen, cIsHere, cIsHere ? 0. : army.Waits + (army.MeetsAt - army.Walk.GetWay()) / cPace});
        }
        // Whoever hasn't heard of it yet
        for (const auto& [order, riding] : m_riding)
        {
            const auto cIssued = m_issued.find(order);
            if (cIssued == m_issued.end() || cIssued->second.Cmd.Rally != rally.Id)
                continue;
            const Command& command = cIssued->second.Cmd;
            const uint32_t cMen = command.Count ? command.Count : static_cast<uint32_t>(WhoCanGo(command.Side, command.From));
            const double cWalk = std::max(0., PathSeconds(command.From, {command.Target}) - kMeetsBefore / cPace);
            rally.Coming += cMen;
            rally.Parts.push_back({0, command.Side, command.From, cMen, false, std::max(0., riding.Latest) + cWalk});
        }
        const auto cRelease = [&](const std::string& acSays, bool aGoHome) {
            for (Army& army : m_armies)
            {
                if (army.Rally != rally.Id)
                    continue;
                if (aGoHome && army.Is == State::kMarch && army.Walk.IsOn())
                    TurnHome(army, acSays);
                else if (!aGoHome)
                    army.Says = acSays;
            }
        };
        if (rally.Is != Rally::State::kGathers)
        {
            if (rally.Since > (rally.Is == Rally::State::kStorms ? kShown : rally.Parts.empty() ? kShown : kForgotten))
            {
                for (Army& army : m_armies)
                    army.Rally = army.Rally == rally.Id ? 0u : army.Rally;
                it = m_rallies.erase(it);
            }
            else
                ++it;
            continue;
        }
        const auto cHolder = HolderOf(rally.Target);
        const std::string cName = NameOf(rally.Target);
        const auto cEnds = [&](Rally::State aHow, std::string aWhy) {
            rally.Is = aHow;
            rally.Why = std::move(aWhy);
            rally.Since = 0.;
        };
        if (!cHolder || *cHolder == rally.Side || GetRelation(rally.Side, *cHolder) == Relation::kAlly || IsBarred(rally.Side, *cHolder, rally.Target))
        {
            cRelease("There's nothing left to storm here. Home.", true);
            cEnds(Rally::State::kOff, cName + " isn't an enemy's any more");
            ++it;
            continue;
        }
        if (rally.Parts.empty() && rally.Since > kDecides)
        {
            cEnds(Rally::State::kOff, "nobody came");
            ++it;
            continue;
        }
        rally.Together = rally.Here && !rally.Coming ? rally.Together + aSeconds : 0.;
        const bool cIsLate = m_hours > rally.Until && rally.Here;
        if (!rally.Here || (!cIsLate && rally.Together < (rally.By.empty() ? kTalksItOver : kDecides)))
        {
            ++it;
            continue;
        }
        // They look over at the walls and count. A leader's own men know what he wants. A player's do it against his word only when every
        // one of their commanders is for it, and some of them are more careful than others
        const double cChance = Believes(rally.Side, rally.Target, rally.Here), cDares = Dares(rally.Side);
        const bool cAgree = std::all_of(rally.Parts.begin(), rally.Parts.end(), [&](const Part& acPart) { return !acPart.IsHere || cChance >= cDares + 0.1 + static_cast<double>(acPart.Army * 2654435761u >> 24) / 2560.; });
        if (rally.By.empty() ? cChance >= (cIsLate ? std::min(cDares, kHopes) : cDares) : cAgree || (cIsLate && cChance >= kHopes))
        {
            rally.ByThemselves = !rally.By.empty();
            const std::string cWhy = std::to_string(rally.Here) + " men are here, their commanders " + (rally.By.empty() || cAgree ? "all agree that it's time" : "don't want to wait any longer");
            cRelease(std::string("Now! We storm ") + cName + "!", false);
            m_news.push_back(cWhy + ": they storm " + cName);
            // And whoever told them to wait hears it from a bird
            if (rally.ByThemselves)
            {
                for (Army& army : m_armies)
                {
                    if (army.Rally != rally.Id || army.Side != rally.Side || army.BirdIn > 0.)
                        continue;
                    Missive report = Sight(army);
                    report.What = Missive::Ask::kNothing;
                    report.Text = "We are " + std::to_string(rally.Here) + " in front of " + cName + " and all of us agree: we storm it now.";
                    Fly(std::move(report), army.BirdIn);
                    break;
                }
            }
            cEnds(Rally::State::kStorms, cWhy);
        }
        else if (cIsLate)
        {
            cRelease("Not enough came. Home.", true);
            m_news.push_back(std::string("not enough came to storm ") + cName + ", they go home");
            cEnds(Rally::State::kOff, "not enough came");
        }
        ++it;
    }
}

// ---- Everybody of a place to war -------------------------------------------------------------------------------------------------

uint32_t War::Muster(uint8_t aSide, uint8_t aPlace, bool aRoadGuardsToo, const std::vector<uint8_t>& acPath, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide)
    {
        aWhyNot = "that place isn't yours";
        return 0;
    }
    if (!CheckPath(aSide, aPlace, acPath, aWhyNot))
        return 0;
    const auto cHolder = HolderOf(acPath.back());
    Command command{};
    command.What = cHolder && (*cHolder == aSide || GetRelation(aSide, *cHolder) == Relation::kAlly) ? Command::Kind::kReinforce : Command::Kind::kAttack;
    command.Side = aSide;
    command.Player = acPlayer;
    command.From = aPlace;
    command.Target = acPath.back();
    command.Plan.Via.assign(acPath.begin(), acPath.end() - 1);
    command.IsMuster = true;
    command.RoadGuards = aRoadGuardsToo;
    return Issue(command, aWhyNot);
}

// ---- What a leader goes for ------------------------------------------------------------------------------------------------------

War::Size War::SizeOf(size_t aPlace) noexcept
{
    if (aPlace >= BattleRoad::kNewCities)
        return aPlace == BattleRoad::kNewCities + 3 ? Size::kTown : Size::kCity; // Granite Hill has no walls
    const auto gates = CityGate::Of(aPlace);
    if (aPlace < BattleGround::All().size() || std::any_of(gates.begin(), gates.end(), [](const CityGate& acGate) { return acGate.IsCity; }))
        return Size::kCity;
    return CityGate::NeedsRam(aPlace) || aPlace == BattleRoad::kSeat || (aPlace >= BattleGround::All().size() && aPlace < BattleRoad::kVillages) ? Size::kTown : Size::kSmall;
}

bool War::HasCity(uint8_t aSide) const noexcept
{
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (SizeOf(place) == Size::kCity && HolderOf(place) == aSide)
            return true;
    }
    return false;
}

War::Size War::ReachesFor(uint8_t aSide) const noexcept
{
    constexpr size_t kPlacesFirst = 3, kTownsFirst = 2, kEnough = 12; // and with so many places it's time for a city
    std::array<size_t, 3> has{};
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        has[static_cast<size_t>(SizeOf(place))] += TownAt(place) && HolderOf(place) == aSide;
    const Size cIs = has[2] || has[1] >= kTownsFirst || has[0] + has[1] >= kEnough ? Size::kCity : has[1] || has[0] >= kPlacesFirst ? Size::kTown : Size::kSmall;
    const size_t cTogether = BandGoal(aSide); // with others they reach further
    return cTogether < BattleRoad::kPlaces ? std::max(cIs, SizeOf(cTogether)) : cIs;
}

bool War::IsCalm(uint8_t aSide) const noexcept
{
    return BattleSide::All()[aSide].IsPeaceful && (BattleSide::All()[aSide].Decides || HasCity(aSide)) && !IsAtArchWar(aSide);
}

bool War::IsBarred(uint8_t aSide, uint8_t aOwner, size_t aPlace) const noexcept
{
    if (m_rules.Diplomacy && AreArchFoes(aSide, aOwner) && !m_played.count(aSide) && (HasCity(aSide) || SizeOf(aPlace) != Size::kSmall))
    {
        // It takes a war all the same. The Dragonborn's own town stays his, and the last place of the vampires stays theirs
        if (const Campaign* pWar = Shares(aSide, aOwner, false); !pWar || !pWar->IsOn || aPlace == BattleRoad::kTown || CountHeld(aOwner) <= 1)
            return true;
    }
    if (!m_rules.Diplomacy || HasCity(aSide) || m_played.count(aSide))
        return HasTruce(aSide, aOwner);
    if (SizeOf(aPlace) == Size::kSmall)
        return HasSworn(aSide, aOwner);
    // The town they go for together is for the one who called them to storm, the others come along
    const Campaign* pBand = Shares(aSide, aOwner, false);
    return HasTruce(aSide, aOwner) || (pBand && pBand->Town == aPlace && pBand->Lead[0] != aSide);
}

War::Operation* War::OperationAt(uint8_t aSide, size_t aGoal) noexcept
{
    for (auto [it, end] = m_operations.equal_range(aSide); it != end; ++it)
    {
        if (it->second.Goal == aGoal)
            return &it->second;
    }
    return nullptr;
}

// Small places of an enemy that lie almost on the road there: one after the other they take a whole piece of land
std::vector<uint8_t> War::OnTheWay(uint8_t aSide, size_t aFrom, size_t aGoal, uint32_t aMen) const noexcept
{
    constexpr double kDetour = 1.35, kSurely = 0.7;
    constexpr size_t kAtMost = 3;
    std::vector<uint8_t> via;
    const BattleRoad* pRoad = aFrom < BattleRoad::kPlaces && aGoal < BattleRoad::kPlaces && aFrom != aGoal ? BattleRoad::Of(aFrom, aGoal) : nullptr;
    if (!pRoad || !m_rules.LeadersPlan)
        return via;
    std::vector<std::pair<double, size_t>> closest;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = HolderOf(place);
        if (place == aFrom || place == aGoal || !TownAt(place) || SizeOf(place) != Size::kSmall || !cHolder || GetRelation(aSide, *cHolder) != Relation::kEnemy || IsBarred(aSide, *cHolder, place) || !IsAttackable(place))
            continue;
        const BattleRoad *pTo = BattleRoad::Of(aFrom, place), *pOn = BattleRoad::Of(place, aGoal);
        if (!pTo || !pOn || pTo->GetLength() + pOn->GetLength() > pRoad->GetLength() * kDetour + kNextTo || Believes(aSide, place, aMen) < kSurely)
            continue;
        closest.emplace_back(pTo->GetLength(), place);
    }
    std::sort(closest.begin(), closest.end());
    // As long as the whole way stays short
    for (const auto& [_, place] : closest)
    {
        if (via.size() >= kAtMost)
            break;
        via.push_back(static_cast<uint8_t>(place));
        const BattleRoad* pOver = BattleRoad::Along(aFrom, via, aGoal);
        if (!pOver || pOver->GetLength() > pRoad->GetLength() * kDetour + kNextTo * 2.)
            via.pop_back();
    }
    return via;
}

// Two armies, each strong enough to be taken seriously, on two roads that come from different sides. They meet nobody, wait within reach
// of the walls until the other one is as far, and storm it together (30/12 11:32)
bool War::FromBothSides(uint8_t aSide, size_t aGoal, uint32_t aMen, const std::vector<size_t>& acReady) noexcept
{
    constexpr double kEach = 50., kMore = 1.3, kFarOff = 2400.;
    constexpr double kLonger = 1.6;
    struct One
    {
        double Seconds{};
        size_t From{};
        double Men{};
        std::vector<uint8_t> Via;
        BattleRoad::Place Waits;
        uint8_t Gate{}; // where it comes in
    };
    std::vector<One> all;
    if (SizeOf(aGoal) == Size::kSmall)
        return false;
    const double cPace = std::max(m_rules.Road.Pace, 1.);
    const auto cAdd = [&](size_t aFrom, double aMen, const BattleRoad* apRoad, std::vector<uint8_t> aVia) {
        if (apRoad && apRoad->GetLength() / cPace < kFarOff)
            all.push_back({apRoad->GetLength() / cPace, aFrom, aMen, std::move(aVia), apRoad->At(std::max(apRoad->GetLength() / 2., apRoad->GetLength() - kMeetsBefore)), EntranceOf(*apRoad, aGoal)});
    };
    for (const size_t cFrom : acReady)
    {
        const BattleRoad* pRoad = cFrom == aGoal ? nullptr : BattleRoad::Of(cFrom, aGoal);
        const double cMen = pRoad && !OperationFrom(aSide, cFrom) ? WhoCanGo(aSide, cFrom) : 0.;
        if (cMen < kEach)
            continue;
        cAdd(cFrom, cMen, pRoad, {});
        // To each of its gates
        for (const CityGate& gate : CityGate::Of(aGoal))
        {
            const std::vector<uint8_t> cVia{static_cast<uint8_t>(BattleRoad::kInto + gate.Number)};
            const BattleRoad* pInto = BattleRoad::HasInto(aGoal, gate.Number) ? BattleRoad::Along(cFrom, cVia, aGoal) : nullptr;
            if (pInto && pInto->GetLength() < pRoad->GetLength() * kLonger + kNextTo && EntranceOf(*pRoad, aGoal) != gate.Number && EntranceOf(*pInto, aGoal) == gate.Number)
                cAdd(cFrom, cMen, pInto, cVia);
        }
        // Enough for two at one place: the other half goes around, over a place where nobody stops them
        for (size_t over = 0; cMen >= kEach * 2. && over < BattleRoad::kPlaces; ++over)
        {
            const auto cHolder = HolderOf(over);
            const BattleRoad *pTo = over == cFrom || over == aGoal ? nullptr : BattleRoad::Of(cFrom, over), *pOn = pTo ? BattleRoad::Of(over, aGoal) : nullptr;
            if (!pOn || pTo->GetLength() + pOn->GetLength() > pRoad->GetLength() * kLonger + kNextTo || (cHolder && *cHolder != aSide && GetRelation(aSide, *cHolder) == Relation::kEnemy))
                continue;
            const std::vector<uint8_t> cVia{static_cast<uint8_t>(over)};
            cAdd(cFrom, cMen, BattleRoad::Along(cFrom, cVia, aGoal), cVia);
        }
    }
    std::sort(all.begin(), all.end(), [](const One& acOne, const One& acOther) { return acOne.Seconds < acOther.Seconds; });
    if (all.size() < 2)
        return false;
    const auto cApart = [&](const One& acOne) { return Apart(acOne.Waits.X, acOne.Waits.Y, all.front().Waits.X, all.front().Waits.Y); };
    // To another gate, or from somewhere else where there's none. From another place if there is one, then whoever is there soonest
    const bool cHasGates = CityGate::Of(aGoal).size() > 1;
    const auto cFits = [&](const One& acOne, bool aIsStrict) { return acOne.Gate != all.front().Gate ? !aIsStrict || cApart(acOne) > kSameSpot : !cHasGates && cApart(acOne) > kSameSpot; };
    auto other = all.end();
    for (const bool cIsStrict : {true, false})
    {
        if (other == all.end())
            other = std::find_if(all.begin() + 1, all.end(), [&](const One& acOne) { return acOne.From != all.front().From && cFits(acOne, cIsStrict); });
        if (other == all.end())
            other = std::find_if(all.begin() + 1, all.end(), [&](const One& acOne) { return acOne.From == all.front().From && all.front().Men >= kEach * 2. && cFits(acOne, cIsStrict); });
    }
    if (other == all.end())
        return false;
    const bool cIsOne = other->From == all.front().From;
    const double cAll = cIsOne ? all.front().Men : all.front().Men + other->Men, cNeeds = std::max<double>(aMen, kEach * 2.);
    if (cAll < cNeeds || Believes(aSide, aGoal, cAll) < Dares(aSide) || LacksRam(aSide, all.front().From, aGoal))
        return false;
    if (cIsOne)
        all.front().Men = other->Men = cAll / 2.;
    RallyOf rally{};
    rally.Id = ++m_lastRally;
    rally.Side = aSide;
    rally.Target = aGoal;
    rally.Spot = {static_cast<uint8_t>(all.front().From), all.front().Waits.X, all.front().Waits.Y, all.front().Waits.Z};
    rally.Until = m_hours + kLongest;
    rally.IsFromBothSides = true;
    const uint32_t cRally = rally.Id;
    m_rallies[cRally] = std::move(rally);
    size_t gone = 0;
    // Each takes its part of what is needed, and a little more
    const double cPart = std::min(1., cNeeds * kMore / cAll);
    for (const One* pOne : {&all.front(), &*other})
    {
        const auto cMen = static_cast<uint32_t>(std::max(kEach, std::floor(pOne->Men * cPart)));
        Army* pArmy = Send(aSide, Purpose::kAttack, pOne->From, aGoal, cMen, TownAt(aGoal) && aSide == FirstOwnerOf(aGoal), 0., 0., 0, pOne->Via);
        if (!pArmy)
            continue;
        ++gone;
        pArmy->Rally = cRally;
        MeetsOthers(*pArmy);
        TakeAlong(*pArmy, {});
        Spend(aSide, cMen, pOne->From);
        pArmy->Plan.Via = pArmy->Via;
        m_setOffs.push_back({pOne->From, aGoal, aSide, pArmy->Id, cMen});
    }
    if (!gone)
    {
        m_rallies.erase(cRally);
        return false;
    }
    const auto cWay = [&](const One& acOne) { return std::string(" from ") + NameOf(acOne.From) + (acOne.Via.empty() && acOne.Gate != kNoSide ? " to " + EntranceName(aGoal, acOne.Gate) : OverText(acOne.Via, aGoal)); };
    m_news.push_back(TitleOf(aSide) + " sends two armies against " + NameOf(aGoal) + ": one" + cWay(all.front()) + ", the other" + cWay(*other) + ". They storm it at the same time");
    return true;
}

bool War::OperationFrom(uint8_t aSide, size_t aStage) const noexcept
{
    return std::any_of(m_operations.begin(), m_operations.end(), [&](const auto& acOne) { return acOne.first == aSide && acOne.second.Stage == aStage; });
}

// ---- Checkpoints -----------------------------------------------------------------------------------------------------------

double War::CatchesAt(uint32_t aMen, bool aIsDark) noexcept
{
    // Five men find out every third one, ten every second one, and nobody ever gets all of them
    return std::clamp(1. - std::pow(0.93, static_cast<double>(aMen)), 0.2, 0.6) * (aIsDark ? 0.7 : 1.);
}

std::vector<War::Check> War::ComesBy(const BattleRoad& acRoad, double aFrom, double aTo, const std::vector<Check>& acChecks, double aReach) noexcept
{
    std::vector<Check> by;
    const double cStep = std::max(aReach * 0.7, 1.);
    for (const Check& check : acChecks)
    {
        for (double way = aTo;; way -= cStep)
        {
            const auto cAt = acRoad.At(std::max(way, aFrom));
            if (std::hypot(cAt.X - check.X, cAt.Y - check.Y) < aReach)
            {
                by.push_back(check);
                break;
            }
            if (way <= aFrom)
                break;
        }
    }
    return by;
}

void War::CheckSpies(const std::vector<Check>& acChecks, double aReach) noexcept
{
    constexpr double kTrader = 0.75; // he has nothing with him that gives him away
    for (Spy& spy : m_spies)
    {
        const BattleRoad* pRoad = spy.Is == Spy::State::kTravels || spy.Is == Spy::State::kFound ? BattleRoad::Of(spy.Start, spy.Place) : nullptr;
        const double cWas = std::exchange(spy.Looked, pRoad ? spy.Way : -1.);
        if (!pRoad)
        {
            spy.Passed.clear();
            continue;
        }
        const double cFrom = cWas < 0. ? spy.Way : cWas;
        for (const Check& check : ComesBy(*pRoad, std::min(cFrom, spy.Way), std::max(cFrom, spy.Way), acChecks, aReach))
        {
            if (check.Side == spy.Side || GetRelation(check.Side, spy.Side) == Relation::kAlly || m_shownSpies.count(spy.Id) || !spy.Passed.insert(check.Id).second)
                continue;
            if (std::uniform_real_distribution<double>(0., 1.)(m_random) >= check.Catches * (spy.Is == Spy::State::kFound ? 1. : kTrader))
                continue;
            CaughtOnRoad(spy, check.Side);
            break;
        }
    }
}

void War::CaughtOnRoad(Spy& aSpy, uint8_t aBy) noexcept
{
    SpyFell(aSpy, aBy, std::string("a checkpoint of ") + BattleSide::All()[aBy].cpName + " has caught and killed a spy of " + BattleSide::All()[aSpy.Side].cpName + " on the road to " + NameOf(aSpy.IsBack ? aSpy.Start : aSpy.Place));
}

void War::Intercept(uint32_t aOrder, uint8_t aBy) noexcept
{
    std::vector<uint32_t> all{aOrder};
    if (const auto cMore = m_carried.find(aOrder); cMore != m_carried.end())
        all.insert(all.end(), cMore->second.begin(), cMore->second.end());
    for (const uint32_t cOrder : all)
    {
        const auto it = m_issued.find(cOrder);
        if (it == m_issued.end() || it->second.Cmd.What != Command::Kind::kAttack || it->second.Cmd.Target >= BattleRoad::kPlaces || HolderOf(it->second.Cmd.Target) != aBy)
            continue;
        const size_t cTarget = it->second.Cmd.Target;
        m_news.push_back(std::string("he had the order with him to attack ") + NameOf(cTarget) + ", " + BattleSide::All()[aBy].cpName + " know of it now");
        if (TownAt(cTarget) && std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == cTarget && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; }))
            Warn(cTarget);
    }
}
