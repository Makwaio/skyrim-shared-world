#include "March.h"

#include <algorithm>
#include <map>
#include <cmath>
#include <limits>
#include <utility>

namespace
{
constexpr float kOutOfSight = 2700.f; // no game brings anybody in closer than 2500 to a player
constexpr float kCell = 4096.f;
constexpr float kFurthest = 13000.f;
constexpr float kTooDeep = 1750.f;   // so far below or above a player the game lets nobody walk
constexpr float kWaitsAt = 6000.f;   // from a player: nobody walks past as a mere number
constexpr float kStepsBack = 3300.f; // somebody travelled right into them: they're a little further away
constexpr float kPassed = 7000.f;    // from every player: others need the room more
constexpr double kArrives = 22.;     // seconds a game has to bring somebody in, it can be busy with a loading screen
constexpr double kFurtherOn = 1500.; // before a game is asked again that didn't bring them in: what it has loaded can be a column less than it should
constexpr double kAsksAgain = 30.;
constexpr double kLoses = 5.;        // no game has their place any more
constexpr double kStuck = 60.;       // not a step in this time
constexpr float kNobodyLooks = 3500.f;
constexpr double kHeldUp = 45.;      // whoever comes behind walks past them then
constexpr double kHurries = 1.5;     // to catch up
constexpr double kAStep = 150.;
constexpr float kOffTheRoad = 2500.f; // chasing somebody, that doesn't get the army on
constexpr double kRushFor = 8.;       // so long after somebody comes near those who wait appear without waiting for one another
constexpr uint32_t kRushAtOnce = 8;   // and so many in one step
constexpr double kFromTheDoor = 3.;   // seconds between two who come out although they're not new: nobody can appear where they wait
constexpr double kHorse = 220.;       // from one rider to the next. They keep to the road, it's the only even ground up there
constexpr double kAtMouth = 600.;     // so close to the end of a path to a cave they step inside

float Flat(const Battle::Spot& acA, const Battle::Spot& acB) noexcept
{
    return std::hypot(acA.X - acB.X, acA.Y - acB.Y);
}

// The game keeps two pieces of the map around the one a player is in
bool IsLoaded(const Battle::Player& acPlayer, const Battle::Spot& acAt) noexcept
{
    const auto cGrid = [](float aValue) { return static_cast<int>(std::floor(aValue / kCell)); };
    return acPlayer.IsOutdoors && std::abs(cGrid(acPlayer.At.X) - cGrid(acAt.X)) <= 2 && std::abs(cGrid(acPlayer.At.Y) - cGrid(acAt.Y)) <= 2 && Flat(acPlayer.At, acAt) < kFurthest;
}

// Loaded, and at a height where people can walk
bool HasPlace(const Battle::Player& acPlayer, const Battle::Spot& acAt) noexcept
{
    return IsLoaded(acPlayer, acAt) && std::abs(acPlayer.At.Z - acAt.Z) <= kTooDeep;
}

uint32_t Mixed(uint32_t aValue) noexcept
{
    aValue = (aValue ^ aValue >> 16) * 0x45D9F3Bu;
    aValue = (aValue ^ aValue >> 16) * 0x45D9F3Bu;
    return aValue ^ aValue >> 16;
}
} // namespace

void March::Start(const BattleRoad& acRoad, const Rules& acRules, uint32_t aSoldiers, double aWay, uint32_t aSeed) noexcept
{
    m_pRoad = &acRoad;
    m_rules = acRules;
    m_rules.PerGroup = std::max(m_rules.PerGroup, 1u);
    m_seed = aSeed;
    m_last = -1.;
    m_next = 0.;
    m_groups.clear();
    m_areLeaving = false;
    OffThePath();
    // They gather at the start one behind the other, the last ones leave when the first are well on their way
    for (double way = aWay; aSoldiers; way -= RoomOf(m_groups.size() - 1))
    {
        Group group;
        group.Way = std::clamp(way, 0., acRoad.GetLength());
        group.Alive = std::min(aSoldiers, m_rules.PerGroup);
        aSoldiers -= group.Alive;
        group.HasCaptain = LeadsPlatoon(m_groups.size());
        group.HasLord = m_rules.HasLord && group.HasCaptain && group.Alive > 1 && std::none_of(m_groups.begin(), m_groups.end(), [](const Group& acGroup) { return acGroup.HasLord; });
        m_groups.push_back(std::move(group));
    }
    m_areMounted = false;
    Mount();
    for (size_t i = 1; i < m_groups.size() && m_areMounted; ++i) // horses need more room
        m_groups[i].Way = std::clamp(m_groups[i - 1].Way - RoomOf(i - 1), 0., acRoad.GetLength());
}

void March::Mount() noexcept
{
    constexpr size_t kHorses = 1; // in BattleSide::Mix
    if (!m_pRoad || IsRound())
        return;
    const auto cShare = [](const BattleSide::Mix& acMix) {
        uint32_t all = 0;
        for (const uint8_t cOne : acMix)
            all += cOne;
        return all ? static_cast<double>(acMix[kHorses]) / all : -1.;
    };
    std::map<uint32_t, std::vector<size_t>> platoons;
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        if (i * m_rules.PerGroup >= m_rules.Riders)
            platoons[m_rules.Platoons.empty() ? 0 : PlatoonOf(i).value_or(0)].push_back(i);
    }
    double due = 0.;
    m_areMounted = false;
    for (const auto& [platoon, groups] : platoons)
    {
        double share = platoon < m_rules.Platoons.size() ? cShare(m_rules.Platoons[platoon].Mix) : -1.;
        if (share < 0.)
            share = cShare(m_rules.Mix);
        const auto cIsSeen = [&](const Group& acGroup) { return acGroup.Bodies || acGroup.Until > std::max(m_last, 0.); };
        for (const size_t cAt : groups)
            due += std::max(share, 0.) * m_groups[cAt].Alive - (m_groups[cAt].Rides && cIsSeen(m_groups[cAt]) ? m_groups[cAt].Alive : 0.);
        for (auto it = groups.rbegin(); it != groups.rend(); ++it)
        {
            Group& group = m_groups[*it];
            if (!cIsSeen(group))
            {
                group.Rides = share > 0. && group.Alive && !group.HasCaptain && !group.HasLord && due >= 0.5 * group.Alive;
                due -= group.Rides ? group.Alive : 0.;
            }
            m_areMounted = m_areMounted || group.Rides;
        }
    }
}

void March::Gather(const BattleRoad& acRound, const Rules& acRules, std::vector<Battle::Spot> aDoors, uint32_t aSeed) noexcept
{
    Rules rules = acRules;
    rules.PerGroup = 1;
    rules.Riders = 0;
    Start(acRound, rules, 0, 0., aSeed);
    m_doors = std::move(aDoors);
    m_stands.clear();
    m_inside.clear();
    m_range.clear();
    m_guards = 0;
    m_rushUntil = -1.;
    m_near.clear();
    m_waiting = m_fallen = 0;
}

// Everybody who is outside has a place: a commander and his group at the gates or as many as the town has guards, the others at the
// outposts. Whoever is too many for that rests in the barracks. A place only gets free when the one who had it is gone
void March::Post(uint32_t aCount) noexcept
{
    const uint32_t cInside = static_cast<uint32_t>(std::min<size_t>(m_inside.size(), std::max(std::min(m_guards, aCount), std::min<uint32_t>(BattleSide::kPlatoon, aCount / 2))));
    const uint32_t cShooting = static_cast<uint32_t>(std::min<size_t>(m_range.size(), aCount - cInside));
    const uint32_t cOutside = static_cast<uint32_t>(std::min<size_t>(m_stands.size(), aCount - cInside - cShooting));
    std::vector<const Battle::Spot*> places;
    for (uint32_t i = 0; i < cInside; ++i)
        places.push_back(&m_inside[i]);
    for (uint32_t i = 0; i < cShooting; ++i)
        places.push_back(&m_range[i]);
    for (uint32_t i = 0; i < cOutside; ++i)
        places.push_back(&m_stands[i]);
    m_waiting = static_cast<uint32_t>(places.size());
    uint32_t alive = GetAlive();
    for (size_t i = m_groups.size(); i-- > 0 && alive > m_waiting;)
    {
        if (m_groups[i].Alive && !m_groups[i].Bodies && m_groups[i].Until <= 0.)
        {
            m_groups[i].Alive = 0;
            --alive;
        }
    }
    const auto cIsFree = [&](const Battle::Spot& acAt) { return std::none_of(m_groups.begin(), m_groups.end(), [&](const Group& acGroup) { return acGroup.Alive && acGroup.Stand && Flat(*acGroup.Stand, acAt) < 1.f; }); };
    for (size_t i = 0; alive < m_waiting; ++i)
    {
        if (i == m_groups.size())
            m_groups.emplace_back();
        Group& group = m_groups[i];
        if (group.Alive || group.Bodies)
            continue;
        const auto cPlace = std::find_if(places.begin(), places.end(), [&](const Battle::Spot* apAt) { return cIsFree(*apAt); });
        if (cPlace == places.end())
            break;
        std::vector<uint32_t> dead = std::move(group.Dead);
        group = {};
        group.Dead = std::move(dead);
        group.Way = m_pRoad->GetWayOut();
        group.Alive = 1;
        group.HasCaptain = LeadsPlatoon(i);
        group.Stand = **cPlace;
        group.Shoots = std::any_of(m_range.begin(), m_range.end(), [&](const Battle::Spot& acSpot) { return &acSpot == *cPlace; });
        group.HasCaptain = group.HasCaptain && !group.Shoots;
        ++alive;
    }
}

void March::SetWaiting(uint32_t aCount) noexcept
{
    if (m_areIndoors)
        return Post(aCount);
    const bool cAreNew = !m_groups.empty();
    m_waiting = aCount;
    uint32_t alive = GetAlive();
    // Numbers go first, whoever has a body when nobody looks
    for (size_t i = m_groups.size(); i-- > 0 && alive > aCount;)
    {
        if (m_groups[i].Alive && !m_groups[i].Bodies && m_groups[i].Until <= 0.)
        {
            m_groups[i].Alive = 0;
            --alive;
        }
    }
    for (size_t i = 0; alive < aCount; ++i)
    {
        if (i == m_groups.size())
            m_groups.emplace_back();
        Group& group = m_groups[i];
        if (group.Alive || group.Bodies)
            continue;
        // Each of them has a place of his own in the circle
        const double cLap = m_pRoad->GetLap();
        std::vector<uint32_t> dead = std::move(group.Dead);
        group = {};
        group.Dead = std::move(dead);
        group.Way = m_pRoad->GetWayOut() + std::fmod(static_cast<double>(i) * 0.618034, 1.) * cLap;
        group.Alive = 1;
        group.HasCaptain = LeadsPlatoon(i);
        if (cAreNew && !m_doors.empty())
            group.Door = m_nextDoor++ % m_doors.size();
        ++alive;
    }
    // Half of them at the most, never their commander: he is with the others
    size_t second = 1;
    while (second < aCount && !LeadsPlatoon(second))
        ++second;
    const bool cGoesIn = second < aCount; // the second commander takes his group in
    const size_t cGuards = std::min<size_t>({m_inside.size(), m_guards, aCount / 4});
    const size_t cIn = cGoesIn ? std::max(cGuards, std::min<size_t>({m_inside.size(), BattleSide::kPlatoon, aCount - second})) : cGuards;
    const size_t cWatch = std::min<size_t>(m_stands.size(), aCount / 2 - (cGoesIn ? 0 : cGuards));
    const size_t cFirst = std::max(cGoesIn ? std::min<size_t>(second, aCount - cIn) : 0, cWatch + 1), cLast = cFirst + cIn;
    for (size_t i = 1; i < m_groups.size(); ++i)
    {
        Group& group = m_groups[i];
        if (group.Bodies || group.Until > 0.)
            continue;
        group.Stand = i <= cWatch ? std::optional(m_stands[i - 1]) : i >= cFirst && i < cLast ? std::optional(m_inside[i - cFirst]) : std::nullopt;
        if (group.Stand)
            group.Door.reset(); // he has been out there all along
    }
}

std::optional<Battle::Spot> March::Head() const noexcept
{
    const Group* pFirst = nullptr;
    for (const Group& group : m_groups)
    {
        if (group.Alive && (!pFirst || group.Way > pFirst->Way))
            pFirst = &group;
    }
    return pFirst && m_pRoad ? std::optional(SpotOf(*pFirst)) : std::nullopt;
}

std::vector<March::Lead> March::Leads() const noexcept
{
    std::vector<Lead> all;
    if (!m_pRoad)
        return all;
    uint32_t before = 0; // who walks in front of the first commander goes with him
    for (const Group& group : m_groups)
    {
        if (group.HasCaptain && group.Alive)
            all.push_back({SpotOf(group), std::exchange(before, 0u)});
        (all.empty() ? before : all.back().Men) += group.Alive;
    }
    if (const auto cHead = before ? Head() : std::nullopt)
        all.push_back({*cHead, before});
    return all;
}

std::vector<March::Lead> March::Unseen() const noexcept
{
    std::vector<Lead> all;
    for (const Group& group : m_groups)
    {
        if (m_pRoad && group.Alive > group.Bodies)
            all.push_back({SpotOf(group), group.Alive - group.Bodies});
    }
    return all;
}

void March::OffThePath() noexcept
{
    m_goesIn = m_comesOut = false;
    m_lookout = 0;
    m_short = static_cast<size_t>(-1);
    for (Group& group : m_groups)
        group.IsIn = false;
}

void March::Enter(const BattleRoad& acPath) noexcept
{
    Turn(acPath);
    m_goesIn = true;
    for (Group& group : m_groups)
        group.Rests = 0.;
}

void March::Emerge(const BattleRoad& acPath) noexcept
{
    const size_t cShort = m_lookout ? LookoutGroup() : static_cast<size_t>(-1);
    Turn(acPath);
    m_comesOut = true;
    m_short = cShort;
    for (Group& group : m_groups)
        group.Rests = 0.;
}

bool March::IsIn() const noexcept
{
    return m_goesIn && std::all_of(m_groups.begin(), m_groups.end(), [](const Group& acGroup) { return !acGroup.Alive || acGroup.IsIn; });
}

// The first one with a commander, else the first one
size_t March::LookoutGroup() const noexcept
{
    size_t first = m_groups.size();
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        if (!m_groups[i].Alive)
            continue;
        if (m_groups[i].HasCaptain)
            return i;
        first = std::min(first, i);
    }
    return first;
}

// At the mouth they step inside, one group after the other. One of them stays out
void March::WalkIn(double aNow, const View& acView, Step& aStep) noexcept
{
    const double cMouth = m_pRoad->GetLength() - kAtMouth;
    const size_t cTheirs = LookoutGroup();
    if (std::none_of(acView.Bodies.begin(), acView.Bodies.end(), [&](const Body& acBody) { return acBody.Id == m_lookout && !acBody.IsDead && !acBody.IsAway; }))
        m_lookout = 0;
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        Group& group = m_groups[i];
        if (!group.Alive || (!group.IsIn && group.Way < cMouth))
            continue;
        if (!std::exchange(group.IsIn, true))
            group.Until = 0.;
        if (i == cTheirs && !m_lookout)
        {
            for (const Body& body : acView.Bodies)
            {
                if (body.Group == i && !body.IsDead && !body.IsAway && (!m_lookout || BattleSide::IsCaptain(body.Kind)))
                {
                    m_lookout = body.Id;
                    if (BattleSide::IsCaptain(body.Kind))
                        break;
                }
            }
        }
        uint32_t left = 0;
        for (const Body& body : acView.Bodies)
        {
            if (body.Group != i || body.IsDead || body.IsAway)
                continue;
            if (body.Id == m_lookout)
                ++left;
            else
                aStep.Gone.push_back(body.Id);
        }
        group.Bodies = left;
        group.MovedAt = aNow;
    }
}

// Whoever comes there finds their commander by the mouth
void March::KeepLookout(double aNow, const View& acView, Step& aStep) noexcept
{
    const size_t cTheirs = LookoutGroup();
    if (m_lookout || cTheirs >= m_groups.size() || aNow < m_next)
        return;
    Group& group = m_groups[cTheirs];
    if (!group.IsIn || group.Bodies || group.Until > aNow || group.Rests > aNow)
        return;
    const Battle::Spot cAt = SpotOf(group);
    const Seen cSeen = Look(cAt, acView);
    if (cSeen.Hosts.empty() || cSeen.Nearest > kNobodyLooks || cSeen.Nearest <= OutOfSight(cTheirs))
        return;
    group.Until = aNow + kArrives;
    m_next = aNow + m_rules.Pause;
    aStep.Orders.push_back({cSeen.Hosts.front()->Id, static_cast<uint32_t>(cTheirs), cAt, {KindOf(cTheirs, 0)}});
}

void March::Turn(const BattleRoad& acRoad, double aUpTo) noexcept
{
    for (Group& group : m_groups)
    {
        const auto cAt = SpotOf(group);
        group.Stand.reset();
        group.Way = acRoad.Find(cAt.X, cAt.Y, 0., aUpTo > 0. ? std::min(aUpTo, acRoad.GetLength()) : acRoad.GetLength());
        group.MovedTo = group.Way;
        group.AskFrom = 0.;
        group.Until = 0.;
    }
    m_pRoad = &acRoad;
    OffThePath();
}

void March::Keep(uint32_t aCount) noexcept
{
    for (uint32_t alive = GetAlive(); alive > aCount; --alive)
        LoseOne();
    // Whoever is left over has a body: the last ones stay behind
    for (size_t i = m_groups.size(); i-- > 0;)
    {
        while (GetAlive() > aCount && Leave(static_cast<uint32_t>(i)))
            ;
    }
}

void March::SetOut(const BattleRoad& acRoad, uint32_t aMore) noexcept
{
    for (Group& group : m_groups)
    {
        const auto cAt = SpotOf(group);
        if (!group.Bodies)
            group.Alive = 0;
        group.Stand.reset();
        group.Way = acRoad.Find(cAt.X, cAt.Y, 0., acRoad.GetLength());
        group.Door.reset();
    }
    const uint32_t cHere = GetAlive();
    const size_t cHouses = m_doors.size();
    for (uint32_t i = cHere; i < aMore && cHouses; ++i)
    {
        Group& group = m_groups.emplace_back();
        group.Alive = 1;
        group.HasCaptain = LeadsPlatoon(m_groups.size() - 1);
        group.Door = i % cHouses;
        // Whoever shoots comes from the archery range
        if (!m_range.empty() && (KindOf(m_groups.size() - 1, 0) & ~BattleSide::kBetter) == BattleSide::kBow)
        {
            if (m_doors.size() == cHouses)
                m_doors.push_back(m_range.front());
            group.Door = cHouses;
        }
        group.Way = acRoad.Find(m_doors[*group.Door].X, m_doors[*group.Door].Y, 0., acRoad.GetLength());
    }
    m_pRoad = &acRoad;
    m_areLeaving = true;
    OffThePath();
}

// Two at a time and at every door, for whoever stands close enough to see it. The army has all of them as a number
void March::ComeOut(double aNow, const View& acView, Step& aStep) noexcept
{
    if (aNow < m_next)
        return;
    uint32_t given = 0;
    for (size_t i = 0; i < m_groups.size() && given < 2 * m_doors.size(); ++i)
    {
        Group& group = m_groups[i];
        if (!group.Alive || !group.Door || group.Bodies || group.Until > 0.)
            continue;
        const Battle::Spot& at = m_doors[*group.Door];
        const Seen cSeen = Look(at, acView);
        const Player* pHost = nullptr;
        auto least = std::numeric_limits<std::ptrdiff_t>::max();
        for (const Player* pPlayer : cSeen.Hosts)
        {
            const auto cAround = std::count_if(acView.Bodies.begin(), acView.Bodies.end(), [&](const Body& acBody) { return !acBody.IsDead && IsLoaded(*pPlayer, acBody.At); }) +
                                 std::count_if(m_groups.begin(), m_groups.end(), [&](const Group& acOther) { return !acOther.Bodies && acOther.Until > aNow; });
            const auto cOwns = std::count_if(acView.Bodies.begin(), acView.Bodies.end(), [&](const Body& acBody) { return !acBody.IsDead && acBody.OwnerId == pPlayer->Id; });
            if (cAround < m_rules.AtOnce && cAround + pPlayer->Others < m_rules.Movable && cOwns < least)
            {
                least = cOwns;
                pHost = pPlayer;
            }
        }
        if (cSeen.Hosts.empty())
        {
            group.Alive = 0;
            group.Door.reset();
            continue;
        }
        if (!pHost)
            break; // as soon as the first of them are down the road
        group.Until = aNow + kArrives;
        aStep.Orders.push_back({pHost->Id, static_cast<uint32_t>(i), at, {KindOf(i, 0)}});
        ++given;
    }
    if (given)
        m_next = aNow + std::max(m_rules.Pause, 1.5);
}

uint32_t March::GetAlive() const noexcept
{
    uint32_t alive = 0;
    for (const Group& group : m_groups)
        alive += group.Alive;
    return alive;
}

double March::Reach(double aWay) const noexcept
{
    constexpr double kStopsBefore = 700.;
    if (!m_pRoad || !CountBodies())
        return aWay;
    const double cLength = m_pRoad->GetLength();
    return std::min(aWay, std::max(cLength - kStopsBefore, std::min(aWay, cLength) * 0.5));
}

uint32_t March::CountBodies() const noexcept
{
    uint32_t bodies = 0;
    for (const Group& group : m_groups)
        bodies += group.Bodies;
    return bodies;
}

std::optional<uint32_t> March::PlaceOf(size_t aGroup, uint32_t aSoldier) const noexcept
{
    const size_t cRiders = (m_rules.Riders + m_rules.PerGroup - 1) / m_rules.PerGroup;
    return aGroup < cRiders ? std::nullopt : std::optional(static_cast<uint32_t>((aGroup - cRiders) * m_rules.PerGroup + aSoldier) % BattleSide::kBattalion);
}

// The group that walks first of every kPlatoon has their commander with it
bool March::LeadsPlatoon(size_t aGroup) const noexcept
{
    const auto cPlace = PlaceOf(aGroup, 0);
    if (const auto cPlatoon = m_rules.Platoons.empty() ? std::nullopt : PlatoonOf(aGroup))
        return *cPlatoon < m_rules.Platoons.size() && m_rules.Platoons[*cPlatoon].IsLed && (aGroup == 0 || PlatoonOf(aGroup - 1) != cPlatoon);
    if (!m_rules.HasCaptains || !cPlace)
        return false;
    const size_t cFoot = aGroup - (m_rules.Riders + m_rules.PerGroup - 1) / m_rules.PerGroup;
    return cFoot * m_rules.PerGroup % BattleSide::kPlatoon < m_rules.PerGroup;
}

// Whole groups, so the last one of a platoon can have fewer
std::optional<uint32_t> March::PlatoonOf(size_t aGroup) const noexcept
{
    const size_t cRiders = (m_rules.Riders + m_rules.PerGroup - 1) / m_rules.PerGroup;
    if (aGroup < cRiders)
        return std::nullopt;
    size_t before = aGroup - cRiders;
    for (uint32_t i = 0; i < m_rules.Platoons.size(); ++i)
    {
        const size_t cGroups = std::max<size_t>(1, (m_rules.Platoons[i].Size + m_rules.PerGroup - 1) / m_rules.PerGroup);
        if (before < cGroups)
            return i;
        before -= cGroups;
    }
    return static_cast<uint32_t>(m_rules.Platoons.size() + before * m_rules.PerGroup / BattleSide::kPlatoon);
}

void March::SetPlatoons(std::vector<Platoon> aPlatoons) noexcept
{
    m_rules.Platoons = std::move(aPlatoons);
    for (size_t i = 0; i < m_groups.size(); ++i)
        m_groups[i].HasCaptain = LeadsPlatoon(i);
    Mount();
}

void March::DressPlatoons(const std::vector<BattleSide::Mix>& acMixes) noexcept
{
    for (size_t i = 0; i < m_rules.Platoons.size() && i < acMixes.size(); ++i)
        m_rules.Platoons[i].Mix = acMixes[i];
    Mount();
}

std::vector<uint32_t> March::PlatoonMen() const noexcept
{
    std::vector<uint32_t> men(m_rules.Platoons.size());
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        if (const auto cPlatoon = PlatoonOf(i); cPlatoon && *cPlatoon < men.size())
            men[*cPlatoon] += m_groups[i].Alive;
    }
    return men;
}

bool March::IsPlatoonLed(uint32_t aPlatoon) const noexcept
{
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        if (m_groups[i].HasCaptain && m_groups[i].Alive && PlatoonOf(i) == aPlatoon)
            return true;
    }
    return false;
}

uint32_t March::CountOnFoot() const noexcept
{
    uint32_t men = 0;
    for (size_t i = 0; i < m_groups.size(); ++i)
        men += IsRiding(i) ? 0u : m_groups[i].Alive;
    return men;
}

uint32_t March::CountCaptains() const noexcept
{
    return static_cast<uint32_t>(std::count_if(m_groups.begin(), m_groups.end(), [](const Group& acGroup) { return acGroup.HasCaptain && acGroup.Alive; }));
}

bool March::HasLord() const noexcept
{
    return std::any_of(m_groups.begin(), m_groups.end(), [](const Group& acGroup) { return acGroup.HasLord && acGroup.Alive; });
}

bool March::AddLord() noexcept
{
    if (HasLord())
        return true;
    auto it = std::find_if(m_groups.begin(), m_groups.end(), [](const Group& acGroup) { return acGroup.HasCaptain && acGroup.Alive > 1; });
    if (it == m_groups.end())
        it = std::find_if(m_groups.begin(), m_groups.end(), [](const Group& acGroup) { return acGroup.Alive != 0; });
    if (it == m_groups.end())
        return false;
    it->HasLord = true;
    return true;
}

void March::LoseCaptain() noexcept
{
    const auto it = std::find_if(m_groups.begin(), m_groups.end(), [](const Group& acGroup) { return acGroup.HasCaptain && acGroup.Alive; });
    if (it != m_groups.end())
        it->HasCaptain = false;
}

void March::LoseLord() noexcept
{
    for (Group& group : m_groups)
        group.HasLord = false;
}

uint32_t March::CountUnseenRiders() const noexcept
{
    uint32_t riders = 0;
    for (size_t i = 0; i < m_groups.size(); ++i)
        riders += !IsRiding(i) ? 0 : m_groups[i].Alive - std::min(m_groups[i].Alive, m_groups[i].Bodies);
    return riders;
}

double March::RoomOf(size_t aGroup) const noexcept
{
    return m_rules.Spacing + (IsRiding(aGroup) ? kHorse * m_rules.PerGroup : 0.);
}

float March::OutOfSight(size_t aGroup) const noexcept
{
    return kOutOfSight + (IsRiding(aGroup) ? static_cast<float>(kHorse) * m_rules.PerGroup : 0.f);
}

double March::GetWay() const noexcept
{
    double way = 0.;
    for (const Group& group : m_groups)
        way = group.Alive ? std::max(way, group.Way) : way;
    return way;
}

float March::AwayFrom(const Battle::Spot& acAt) const noexcept
{
    float away = std::numeric_limits<float>::max();
    for (const Group& group : m_groups)
        away = group.Alive ? std::min(away, Flat(SpotOf(group), acAt)) : away;
    return away;
}

Battle::Spot March::SpotOf(const Group& acGroup) const noexcept
{
    if (acGroup.Stand)
        return *acGroup.Stand;
    const auto cPlace = m_pRoad->At(acGroup.Way);
    return {cPlace.X, cPlace.Y, cPlace.Z};
}

bool March::IsNear(const Battle::Spot& acAt, float aReach) const noexcept
{
    return std::any_of(m_groups.begin(), m_groups.end(), [&](const Group& acGroup) { return acGroup.Alive && Flat(SpotOf(acGroup), acAt) < aReach; });
}

// The same people whenever somebody comes by. Whoever rides shoots from up there
uint8_t March::KindOf(size_t aGroup, uint32_t aSoldier) const noexcept
{
    const uint32_t cRoll = Mixed(m_seed + static_cast<uint32_t>(aGroup) * m_rules.PerGroup + aSoldier);
    const Group& group = m_groups[aGroup];
    if (group.Shoots)
        return static_cast<uint8_t>(BattleSide::kBow | (cRoll / 1000 % 100 < m_rules.Better * 100.f ? BattleSide::kBetter : 0));
    const uint8_t cCaptain = BattleSide::kCaptain | (m_seed % 2 ? BattleSide::kBetter : 0);
    if (aSoldier < static_cast<uint32_t>(group.HasCaptain + group.HasLord))
        return aSoldier || !group.HasCaptain ? static_cast<uint8_t>(BattleSide::kLord) : cCaptain;
    // What their leader had trained. Without anybody's word some of each, and the best in front
    const auto cPlatoon = m_rules.Platoons.empty() ? std::nullopt : PlatoonOf(aGroup);
    const bool cHasOwn = cPlatoon && *cPlatoon < m_rules.Platoons.size() && std::any_of(m_rules.Platoons[*cPlatoon].Mix.begin(), m_rules.Platoons[*cPlatoon].Mix.end(), [](uint8_t aOne) { return aOne != 0; });
    BattleSide::Mix mix = cHasOwn ? m_rules.Platoons[*cPlatoon].Mix : m_rules.Mix;
    if (m_areMounted && !group.Rides && std::any_of(mix.begin(), mix.end(), [&](const uint8_t& acOne) { return acOne && &acOne != &mix[1]; }))
        mix[1] = 0; // those of them who have a horse ride together
    const bool cIsMixed = std::any_of(mix.begin(), mix.end(), [](uint8_t aOne) { return aOne != 0; });
    if (const auto cPlace = PlaceOf(aGroup, aSoldier); !cIsMixed && cPlace && m_rules.HasCaptains && *cPlace <= BattleSide::kElites + m_rules.HasLord)
        return BattleSide::EliteOf(cRoll);
    const uint8_t cKind = cIsMixed ? BattleSide::KindOf(cRoll, mix, m_rules.Better) : BattleSide::KindOf(cRoll, m_rules.HasMages, m_rules.Better);
    if (group.Rides)
        return static_cast<uint8_t>(BattleSide::kSword | (cRoll / 1000 % 100 < m_rules.Better * 100.f ? BattleSide::kBetter : 0));
    return IsRiding(aGroup) ? static_cast<uint8_t>(BattleSide::kBow | (cKind & BattleSide::kBetter)) : cKind;
}

March::Seen March::Look(const Battle::Spot& acAt, const View& acView) const noexcept
{
    Seen seen{std::numeric_limits<float>::max(), {}, false};
    for (const Player& player : acView.Players)
    {
        if (!player.IsOutdoors)
            continue;
        seen.Nearest = std::min(seen.Nearest, Flat(player.At, acAt));
        if (!IsLoaded(player, acAt))
            continue;
        seen.IsLoaded = true;
        if (HasPlace(player, acAt))
            seen.Hosts.push_back(&player);
    }
    return seen;
}

float March::Nearest(size_t aGroup, const View& acView) const noexcept
{
    float nearest = std::numeric_limits<float>::max();
    for (const Body& body : acView.Bodies)
    {
        if (body.Group == aGroup && !body.IsDead)
            nearest = std::min(nearest, Look(body.At, acView).Nearest);
    }
    return nearest;
}

void March::OnDeath(uint32_t aId, uint32_t aGroup, uint8_t aKind) noexcept
{
    if (aGroup >= m_groups.size())
        return;
    Group& group = m_groups[aGroup];
    if (!group.Alive || std::find(group.Dead.begin(), group.Dead.end(), aId) != group.Dead.end())
        return;
    group.Dead.push_back(aId);
    --group.Alive;
    ++m_fallen;
    if (const auto cPlatoon = BattleSide::IsCaptain(aKind) ? PlatoonOf(aGroup) : std::nullopt)
        m_fallenLeads.push_back(*cPlatoon);
    group.HasCaptain = group.HasCaptain && !BattleSide::IsCaptain(aKind);
    group.HasLord = group.HasLord && aKind != BattleSide::kLord;
}

bool March::Leave(uint32_t aGroup) noexcept
{
    if (aGroup >= m_groups.size() || !m_groups[aGroup].Alive)
        return false;
    --m_groups[aGroup].Alive;
    m_groups[aGroup].Bodies -= std::min(m_groups[aGroup].Bodies, 1u);
    return true;
}

bool March::Rejoin() noexcept
{
    Group* pFewest = nullptr;
    for (Group& group : m_groups)
    {
        if (group.Alive && (!pFewest || group.Alive < pFewest->Alive))
            pFewest = &group;
    }
    if (pFewest)
        ++pFewest->Alive;
    return pFewest;
}

void March::LoseOne() noexcept
{
    const auto it = std::find_if(m_groups.rbegin(), m_groups.rend(), [](const Group& acGroup) { return acGroup.Alive > acGroup.Bodies; });
    if (it != m_groups.rend())
        --it->Alive;
}

void March::SetAlive(uint32_t aCount) noexcept
{
    if (!m_groups.empty())
        m_groups.front().Alive = aCount;
}

March::Step March::Tick(double aNow, const View& acView) noexcept
{
    Step step;
    if (!IsOn())
        return step;
    if (m_last < 0.)
    {
        m_last = aNow;
        for (Group& group : m_groups)
        {
            group.MovedAt = aNow;
            group.MovedTo = group.Way;
        }
    }
    const double cTime = std::clamp(aNow - std::exchange(m_last, aNow), 0., 3.);
    Count(aNow, acView);
    TakeDoubles(acView, step);
    if (m_goesIn)
    {
        WalkIn(aNow, acView, step);
        KeepLookout(aNow, acView, step);
    }
    // Still on their way in or out of a cave they walk, whatever hides them otherwise
    if (m_areHiding && !m_comesOut && (!m_goesIn || IsIn()))
    {
        for (size_t i = 0; i < m_groups.size(); ++i)
        {
            m_groups[i].MovedAt = aNow;
            if (m_groups[i].Bodies && (aNow - m_groups[i].UnseenAt > kLoses || std::min(Look(SpotOf(m_groups[i]), acView).Nearest, Nearest(i, acView)) > kNobodyLooks))
                TakeBack(i, aNow, acView, step);
        }
        return step;
    }
    if (m_areLeaving)
        Leave(aNow, acView, step);
    else if (IsRound())
        Wait(aNow, acView, step);
    else
    {
        for (Group& group : m_groups)
            group.MovedAt = m_isHalting ? aNow : group.MovedAt; // they aren't stuck
        Walk(aNow, m_isHalting ? 0. : cTime, acView, step);
    }
    if (!m_areLeaving)
        GiveBodies(aNow, acView, step);
    else
        ComeOut(aNow, acView, step);
    return step;
}

// They walk around by themselves, whoever has a body. The others just are somewhere in the circle
void March::Wait(double aNow, const View& acView, Step& aStep) noexcept
{
    uint32_t alive = GetAlive();
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        Group& group = m_groups[i];
        if (group.Until > 0. && group.Until <= aNow) // that game didn't bring him in
        {
            group.Until = 0.;
            group.Door.reset();
            group.Rests = aNow + kLoses;
        }
        if (!group.Bodies || !group.Alive)
            continue;
        group.Door.reset();
        if (group.Way > m_pRoad->GetWayOut() + m_pRoad->GetLap())
        {
            group.Way -= m_pRoad->GetLap();
            group.MovedTo = group.Way;
            group.MovedAt = aNow;
        }
        if (group.Way > group.MovedTo + kAStep)
        {
            group.MovedTo = group.Way;
            group.MovedAt = aNow;
        }
        // Whoever stands where he's meant to isn't stuck: from afar they were seen to vanish and come back once a minute
        if (group.Stand || group.Way >= m_pRoad->GetWayOut())
            group.MovedAt = aNow;
        const bool cIsUnseen = std::min(Look(SpotOf(group), acView).Nearest, Nearest(i, acView)) > kNobodyLooks;
        const bool cIsTooMany = alive > m_waiting && cIsUnseen;
        if (cIsTooMany || aNow - group.UnseenAt > kLoses || (aNow - group.MovedAt > kStuck && cIsUnseen))
        {
            TakeBack(i, aNow, acView, aStep);
            group.Way = m_pRoad->GetWayOut() + std::fmod(static_cast<double>(i) * 0.618034, 1.) * m_pRoad->GetLap();
            group.MovedTo = group.Way;
            if (cIsTooMany)
            {
                group.Alive = 0;
                --alive;
            }
        }
    }
}

void March::Leave(double aNow, const View& acView, Step& aStep) noexcept
{
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        Group& group = m_groups[i];
        if (group.Bodies)
            group.Door.reset();
        else if (group.Alive && (group.Until > aNow || (group.Door && group.Until <= 0.)))
            continue; // still on his way out of the barracks
        if (group.Alive && (!group.Bodies || aNow - group.UnseenAt > kLoses || std::min(Look(SpotOf(group), acView).Nearest, Nearest(i, acView)) > kNobodyLooks))
        {
            TakeBack(i, aNow, acView, aStep);
            group.Alive = 0;
        }
    }
}

// Groups with bodies are where those are
void March::Count(double aNow, const View& acView) noexcept
{
    struct Sum
    {
        double X{}, Y{};
        uint32_t Count{}, Asleep{}, Away{};
        bool IsLoaded{};
        double Off{}, MidX{}, MidY{};
        uint32_t Mids{};
    };
    std::vector<Sum> sums(m_groups.size());
    for (const Body& body : acView.Bodies)
    {
        if (body.Group >= m_groups.size())
            continue;
        if (body.IsDead)
        {
            OnDeath(body.Id, body.Group, body.Kind);
            continue;
        }
        Sum& sum = sums[body.Group];
        if (body.IsAway)
        {
            ++sum.Away;
            continue;
        }
        sum.X += body.At.X;
        sum.Y += body.At.Y;
        ++sum.Count;
        sum.Asleep += body.IsAsleep;
        sum.IsLoaded = sum.IsLoaded || std::any_of(acView.Players.begin(), acView.Players.end(), [&](const Player& acPlayer) { return IsLoaded(acPlayer, body.At); });
    }
    // Who has fallen far behind doesn't count for where they are
    const auto cEach = [&](auto&& acDo) {
        for (const Body& body : acView.Bodies)
        {
            if (body.Group < sums.size() && !body.IsDead && !body.IsAway && sums[body.Group].Count > 1)
                acDo(sums[body.Group], body, std::hypot(body.At.X - sums[body.Group].X / sums[body.Group].Count, body.At.Y - sums[body.Group].Y / sums[body.Group].Count));
        }
    };
    cEach([](Sum& aSum, const Body&, double aOff) { aSum.Off += aOff; });
    cEach([](Sum& aSum, const Body& acBody, double aOff) {
        constexpr double kStraggles = 1200.;
        if (aOff > std::max(kStraggles, aSum.Off / aSum.Count * 1.25))
            return;
        aSum.MidX += acBody.At.X;
        aSum.MidY += acBody.At.Y;
        ++aSum.Mids;
    });
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        Group& group = m_groups[i];
        const Sum& sum = sums[i];
        group.Away = sum.Away;
        group.IsAsleep = sum.Asleep == sum.Count && !sum.IsLoaded && sum.Count + sum.Away; // or all of them are somewhere else
        if (!sum.Count && !sum.Away)
        {
            // The game that had them let go
            if (std::exchange(group.Bodies, 0u))
                group.Rests = aNow + kLoses;
            continue;
        }
        if (!group.Bodies)
        {
            group.UnseenAt = aNow;
            group.MovedAt = aNow;
        }
        group.Bodies = sum.Count + sum.Away;
        group.Until = 0.;
        group.AskFrom = 0.;
        if (sum.IsLoaded || sum.Asleep || sum.Away)
            group.UnseenAt = aNow;
        if (group.IsAsleep) // Walk takes them along
        {
            group.MovedAt = aNow;
            continue;
        }
        float off = 0.f;
        const bool cHasMiddle = sum.Mids * 2 >= sum.Count && sum.Mids;
        const double cX = cHasMiddle ? sum.MidX / sum.Mids : sum.X / sum.Count, cY = cHasMiddle ? sum.MidY / sum.Mids : sum.Y / sum.Count;
        const double cWay = m_pRoad->Find(static_cast<float>(cX), static_cast<float>(cY), std::max(0., group.Way - 1500.), group.Way + 3500., &off);
        if (off < kOffTheRoad)
            group.Way = std::max(group.Way, cWay);
    }
}

// A slow game can bring a group in after another one, or the same one, was asked again
void March::TakeDoubles(const View& acView, Step& aStep) noexcept
{
    std::vector<uint32_t> left(m_groups.size());
    for (size_t i = 0; i < m_groups.size(); ++i)
        left[i] = m_groups[i].Alive;
    for (const Body& body : acView.Bodies)
    {
        if (body.IsDead || body.IsAway || body.Group >= m_groups.size())
            continue;
        if (left[body.Group] > m_groups[body.Group].Away)
            --left[body.Group];
        else if (Look(body.At, acView).Nearest > kNobodyLooks)
            aStep.Gone.push_back(body.Id);
    }
}

void March::TakeBack(size_t aGroup, double aNow, const View& acView, Step& aStep) noexcept
{
    for (const Body& body : acView.Bodies)
    {
        if (body.Group == aGroup && !body.IsDead && !body.IsAway)
            aStep.Gone.push_back(body.Id);
    }
    m_groups[aGroup].Bodies = 0;
    m_groups[aGroup].Rests = aNow + kLoses;
    m_groups[aGroup].MovedAt = aNow;
}

void March::Walk(double aNow, double aTime, const View& acView, Step& aStep) noexcept
{
    const double cEnd = m_pRoad->GetLength();
    const Group* pAhead = nullptr;
    double room = 0.; // that one takes
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        Group& group = m_groups[i];
        if (!group.Alive || group.IsIn)
            continue;
        if (group.Bodies && group.IsAsleep)
        {
            double way = group.Way + m_rules.Pace * aTime;
            if (pAhead)
                way = std::min(way, pAhead->Way - room);
            way = std::clamp(way, group.Way, cEnd);
            const double cOn = way - group.Way;
            for (const Body& body : acView.Bodies)
            {
                if (cOn <= 0. || body.Group != i || body.IsDead || !body.IsAsleep || body.IsAway)
                    continue;
                // Beside the road as before, but no further than the ground there is even
                const double cIs = m_pRoad->Find(body.At.X, body.At.Y, std::max(0., group.Way - 1500.), group.Way + 1500.);
                const auto cFrom = m_pRoad->At(cIs);
                const auto cTo = m_pRoad->At(std::min(cEnd, cIs + cOn));
                const float cX = body.At.X - cFrom.X, cY = body.At.Y - cFrom.Y, cAside = std::max(std::hypot(cX, cY), 1.f), cKeeps = std::min(cAside, 110.f) / cAside;
                aStep.Moved.push_back({body.Id, {cTo.X + cX * cKeeps, cTo.Y + cY * cKeeps, cTo.Z + 10.f}});
            }
            group.Way = way;
            group.MovedTo = way;
            group.MovedAt = aNow;
        }
        else if (group.Bodies)
        {
            if (group.Way > group.MovedTo + kAStep || group.Way >= cEnd - (m_goesIn || m_comesOut ? 0. : m_rules.Doorstep))
            {
                group.MovedTo = group.Way;
                group.MovedAt = aNow;
            }
            // Out of everybody's sight, or somewhere they don't get on
            if (aNow - group.UnseenAt > kLoses)
                TakeBack(i, aNow, acView, aStep);
            else if (aNow - group.MovedAt > kStuck && std::min(Look(SpotOf(group), acView).Nearest, Nearest(i, acView)) > kNobodyLooks)
            {
                TakeBack(i, aNow, acView, aStep);
                group.Way = std::min(cEnd, group.Way + 600.);
                group.MovedTo = group.Way;
            }
        }
        else if (group.Until <= aNow)
        {
            if (std::exchange(group.Until, 0.) > 0.)
            {
                group.AskFrom = group.Way + kFurtherOn;
                group.AskAt = aNow + kAsksAgain;
            }
            const bool cIsHeldUp = pAhead && aNow - pAhead->MovedAt > kHeldUp;
            const double cGap = pAhead ? pAhead->Way - group.Way : 0.;
            double way = group.Way + m_rules.Pace * (cGap > room + m_rules.Spacing ? kHurries : 1.) * aTime;
            if (pAhead && !cIsHeldUp)
                way = std::min(way, pAhead->Way - room);
            way = std::clamp(way, group.Way, cEnd);

            // Where people can see the road they walk on it with their own feet, or they wait for their turn
            const auto cPlace = m_pRoad->At(way);
            const Seen cSeen = Look({cPlace.X, cPlace.Y, cPlace.Z}, acView);
            const Seen cHere = Look(SpotOf(group), acView);
            const float cOutOfSight = OutOfSight(i);
            if (m_comesOut && group.Way < kAtMouth && !cHere.Hosts.empty())
            {
                group.MovedAt = aNow; // they get their bodies at the mouth, in front of whoever is there
                pAhead = &group;
                room = RoomOf(i);
                continue;
            }
            const bool cCanWait = !cHere.Hosts.empty() && cHere.Nearest > cOutOfSight; // and get their bodies there
            if (cSeen.Hosts.empty() || cSeen.Nearest > kWaitsAt || (cSeen.Nearest > cOutOfSight && !cCanWait))
                group.Way = way;
            else if (cSeen.Nearest > cOutOfSight)
                group.MovedAt = aNow; // that's no reason to walk past them
            else
            {
                const auto cIsFree = [&](double aWay) {
                    const auto cAt = m_pRoad->At(aWay);
                    return Look({cAt.X, cAt.Y, cAt.Z}, acView).Nearest > kStepsBack - kOutOfSight + cOutOfSight;
                };
                // Coming up a slope below somebody, where nobody can walk, there's no way back to wait at
                double away = cHere.Hosts.empty() ? 12000. : 0.;
                while (away < 12000. && !(way >= away && cIsFree(way - away)))
                    away += 300.;
                if (away < 12000.)
                    group.Way = way - away;
                else // or right where they gather: ahead then
                {
                    for (away = 0.; away < 12000. && !cIsFree(way + away);)
                        away += 300.;
                    group.Way = std::min(cEnd, way + away);
                }
            }
            if (group.Way > group.MovedTo + kAStep || group.Way < group.MovedTo)
            {
                group.MovedTo = group.Way;
                group.MovedAt = aNow;
            }
        }
        pAhead = &group;
        room = RoomOf(i);
    }
}

// The one furthest from everybody goes on as a number
bool March::MakeRoom(const Player& acPlayer, float aBeyond, double aNow, const View& acView, Step& aStep) noexcept
{
    size_t farthest = m_groups.size();
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        const Battle::Spot cAt = SpotOf(m_groups[i]);
        if (!m_groups[i].Bodies || m_groups[i].Away || !IsLoaded(acPlayer, cAt))
            continue;
        if (const float cNearest = std::min(Look(cAt, acView).Nearest, Nearest(i, acView)); cNearest > aBeyond)
        {
            aBeyond = cNearest;
            farthest = i;
        }
    }
    if (farthest == m_groups.size())
        return false;
    TakeBack(farthest, aNow, acView, aStep);
    return true;
}

void March::GiveBodies(double aNow, const View& acView, Step& aStep) noexcept
{
    // With their own feet more can come together around somebody than the server would bring there
    for (const Player& player : acView.Players)
    {
        if (IsRound())
            break;
        const auto cAround = std::count_if(acView.Bodies.begin(), acView.Bodies.end(), [&](const Body& acBody) { return !acBody.IsDead && IsLoaded(player, acBody.At); });
        if (cAround > m_rules.AtOnce + m_rules.AtOnce / 5 && MakeRoom(player, kWaitsAt, aNow, acView, aStep))
            return;
    }
    // Those who wait were there all along. Whoever comes near (out of a house, back into the game) finds them standing,
    // not filing out of the doors one after the other
    bool isRush = false;
    if (IsRound())
    {
        std::vector<uint32_t> here;
        for (const Player& player : acView.Players)
        {
            if (std::any_of(m_groups.begin(), m_groups.end(), [&](const Group& acGroup) { return acGroup.Alive && IsLoaded(player, SpotOf(acGroup)); }))
                here.push_back(player.Id);
        }
        for (const uint32_t cId : here)
        {
            if (std::find(m_near.begin(), m_near.end(), cId) == m_near.end())
                m_rushUntil = aNow + kRushFor;
        }
        m_near = std::move(here);
        isRush = aNow < m_rushUntil;
    }
    if (aNow < m_next && !isRush)
        return;
    struct Candidate
    {
        size_t Group;
        Battle::Spot At;
        Seen Is;
    };
    std::vector<Candidate> candidates;
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        const Group& group = m_groups[i];
        if (!group.Alive || group.IsIn || (group.Bodies && i != m_short) || group.Until > aNow || group.Rests > aNow || (group.Way < group.AskFrom && aNow < group.AskAt))
            continue;
        if (isRush)
            m_groups[i].Door.reset();
        Battle::Spot at = group.Door ? m_doors[*group.Door] : SpotOf(group);
        Seen seen = Look(at, acView);
        if (group.Door && seen.Hosts.empty()) // nobody is close to the house, he has come out long ago
            m_groups[i].Door.reset();
        else if (!seen.Hosts.empty() && (group.Door || isRush || seen.Nearest > OutOfSight(i) || (m_comesOut && group.Way < kAtMouth)))
            candidates.push_back({i, at, std::move(seen)});
    }
    // Somebody stands in the middle of where they wait: the others come out of the houses, one now and then
    if (candidates.empty() && IsRound() && !m_doors.empty() && aNow >= m_next + kFromTheDoor)
    {
        const size_t cDoor = m_nextDoor++ % m_doors.size();
        Seen seen = Look(m_doors[cDoor], acView);
        const auto it = std::find_if(m_groups.begin(), m_groups.end(), [&](const Group& acGroup) { return acGroup.Alive && !acGroup.Bodies && acGroup.Until <= aNow && acGroup.Rests <= aNow; });
        if (it != m_groups.end() && !seen.Hosts.empty())
        {
            it->Door = cDoor;
            candidates.push_back({static_cast<size_t>(it - m_groups.begin()), m_doors[cDoor], std::move(seen)});
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& acA, const Candidate& acB) { return acA.Is.Nearest < acB.Is.Nearest; });

    uint32_t given = 0;
    for (const Candidate& candidate : candidates)
    {
        const uint32_t cCount = m_groups[candidate.Group].Alive;
        // Their commander may be out of the cave already: the others come to him
        const uint32_t cFirst = candidate.Group == m_short ? std::min(m_groups[candidate.Group].Bodies, cCount) : 0u;
        const uint32_t cHorses = IsRiding(candidate.Group) ? cCount : 0;
        // Every game that would show them needs the room
        const Player* pFull = nullptr;
        const Player* pHost = nullptr;
        auto least = std::numeric_limits<std::ptrdiff_t>::max();
        for (const Player* pPlayer : candidate.Is.Hosts)
        {
            auto around = static_cast<uint32_t>(std::count_if(acView.Bodies.begin(), acView.Bodies.end(), [&](const Body& acBody) { return !acBody.IsDead && IsLoaded(*pPlayer, acBody.At); }));
            uint32_t horses = cHorses; // those who are here already are among the others
            for (size_t i = 0; i < m_groups.size(); ++i)
            {
                const Group& group = m_groups[i];
                if (group.Bodies || group.Until <= aNow || !IsLoaded(*pPlayer, SpotOf(group)))
                    continue;
                around += group.Alive;
                horses += IsRiding(i) ? group.Alive : 0;
            }
            const auto cFallen = static_cast<uint32_t>(std::count_if(acView.Bodies.begin(), acView.Bodies.end(), [&](const Body& acBody) { return acBody.IsDead && IsLoaded(*pPlayer, acBody.At); }));
            if (around + cCount > m_rules.AtOnce || around + cCount + horses + cFallen + pPlayer->Others > m_rules.Movable)
                pFull = pPlayer;
            const auto cOwns = std::count_if(acView.Bodies.begin(), acView.Bodies.end(), [&](const Body& acBody) { return !acBody.IsDead && acBody.OwnerId == pPlayer->Id; });
            if (cOwns < least)
            {
                least = cOwns;
                pHost = pPlayer;
            }
        }
        if (!pFull)
        {
            Group& group = m_groups[candidate.Group];
            group.Until = aNow + kArrives;
            group.MovedAt = aNow;
            if (group.Door)
                group.MovedTo = group.Way = m_pRoad->Find(candidate.At.X, candidate.At.Y, 0., m_pRoad->GetWayOut() + m_pRoad->GetLap());
            m_next = aNow + m_rules.Pause;
            if (cHorses)
            {
                m_next += m_rules.Pause;
                // The last ones can be where nothing is loaded yet, then all of them begin a little further on
                std::vector<Battle::Spot> spots;
                for (uint32_t ahead = 0; ahead <= m_rules.PerGroup && spots.size() < cCount; ++ahead)
                {
                    spots.clear();
                    for (uint32_t i = 0; i < cCount; ++i)
                    {
                        const auto cPlace = m_pRoad->At(std::clamp(group.Way + kHorse * ahead, kHorse * cCount, m_pRoad->GetLength()) - kHorse * i);
                        if (const Battle::Spot cSpot{cPlace.X, cPlace.Y, cPlace.Z}; HasPlace(*pHost, cSpot))
                            spots.push_back(cSpot);
                    }
                }
                spots.resize(cCount, candidate.At);
                for (uint32_t i = cFirst; i < cCount; ++i)
                    aStep.Orders.push_back({pHost->Id, static_cast<uint32_t>(candidate.Group), spots[i], {KindOf(candidate.Group, i)}, true});
                m_short = candidate.Group == m_short ? static_cast<size_t>(-1) : m_short;
                return;
            }
            Order order{pHost->Id, static_cast<uint32_t>(candidate.Group), candidate.At, {}};
            for (uint32_t i = cFirst; i < cCount; ++i)
                order.Soldiers.push_back(KindOf(candidate.Group, i));
            m_short = candidate.Group == m_short ? static_cast<size_t>(-1) : m_short;
            if (!order.Soldiers.empty())
                aStep.Orders.push_back(std::move(order));
            if (isRush && ++given < kRushAtOnce)
                continue;
            return;
        }
        if (IsRound()) // there are enough of them to see already
        {
            m_groups[candidate.Group].Door.reset();
            continue;
        }
        // Whoever has walked past makes room
        if (MakeRoom(*pFull, std::max(kPassed, candidate.Is.Nearest + 1000.f), aNow, acView, aStep))
            return;
    }
}

// The walls count for more than the men on them. A big army still takes the city more often than not
March::Outcome March::Decide(uint32_t aAttackers, uint32_t aDefenders, uint32_t aSeed, double aWalls) noexcept
{
    std::mt19937 random(aSeed);
    std::uniform_real_distribution<double> part(0., 1.);
    const double cAttackers = aAttackers, cDefenders = aDefenders * aWalls + 1.;
    Outcome outcome;
    outcome.HasFallen = part(random) < cAttackers / (cAttackers + cDefenders);
    outcome.AttackersLeft = outcome.HasFallen ? std::max(1u, static_cast<uint32_t>(cAttackers * (0.35 + 0.35 * part(random)))) : 0u;
    outcome.DefendersLeft = outcome.HasFallen ? 0u : static_cast<uint32_t>(aDefenders * (0.3 + 0.4 * part(random)));
    return outcome;
}
