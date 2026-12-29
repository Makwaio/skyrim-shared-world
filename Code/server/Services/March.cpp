#include "March.h"

#include <algorithm>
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
}

void March::Gather(const BattleRoad& acRound, const Rules& acRules, std::vector<Battle::Spot> aDoors, uint32_t aSeed) noexcept
{
    Rules rules = acRules;
    rules.PerGroup = 1;
    rules.Riders = 0;
    Start(acRound, rules, 0, 0., aSeed);
    m_doors = std::move(aDoors);
    m_rushUntil = -1.;
    m_near.clear();
    m_waiting = m_fallen = 0;
}

void March::SetWaiting(uint32_t aCount) noexcept
{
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

void March::Turn(const BattleRoad& acRoad) noexcept
{
    for (Group& group : m_groups)
    {
        const auto cAt = SpotOf(group);
        group.Way = acRoad.Find(cAt.X, cAt.Y, 0., acRoad.GetLength());
        group.MovedTo = group.Way;
        group.AskFrom = 0.;
        group.Until = 0.;
    }
    m_pRoad = &acRoad;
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

void March::SetOut(const BattleRoad& acRoad) noexcept
{
    for (Group& group : m_groups)
    {
        const auto cAt = SpotOf(group);
        if (!group.Bodies)
            group.Alive = 0;
        group.Way = acRoad.Find(cAt.X, cAt.Y, 0., acRoad.GetLength());
        group.Door.reset();
    }
    m_pRoad = &acRoad;
    m_areLeaving = true;
}

uint32_t March::GetAlive() const noexcept
{
    uint32_t alive = 0;
    for (const Group& group : m_groups)
        alive += group.Alive;
    return alive;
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
    if (!m_rules.HasCaptains || !cPlace)
        return false;
    const size_t cFoot = aGroup - (m_rules.Riders + m_rules.PerGroup - 1) / m_rules.PerGroup;
    return cFoot * m_rules.PerGroup % BattleSide::kPlatoon < m_rules.PerGroup;
}

uint32_t March::CountCaptains() const noexcept
{
    return static_cast<uint32_t>(std::count_if(m_groups.begin(), m_groups.end(), [](const Group& acGroup) { return acGroup.HasCaptain && acGroup.Alive; }));
}

bool March::HasLord() const noexcept
{
    return std::any_of(m_groups.begin(), m_groups.end(), [](const Group& acGroup) { return acGroup.HasLord && acGroup.Alive; });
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
    for (size_t i = 0; i < m_groups.size() && IsRiding(i); ++i)
        riders += m_groups[i].Alive - std::min(m_groups[i].Alive, m_groups[i].Bodies);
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

Battle::Spot March::SpotOf(const Group& acGroup) const noexcept
{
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
    const uint8_t cCaptain = BattleSide::kCaptain | (m_seed % 2 ? BattleSide::kBetter : 0);
    if (aSoldier < static_cast<uint32_t>(group.HasCaptain + group.HasLord))
        return aSoldier || !group.HasCaptain ? static_cast<uint8_t>(BattleSide::kLord) : cCaptain;
    if (const auto cPlace = PlaceOf(aGroup, aSoldier); cPlace && m_rules.HasCaptains && *cPlace <= BattleSide::kElites + m_rules.HasLord)
        return BattleSide::EliteOf(cRoll);
    uint8_t cKind = BattleSide::KindOf(cRoll, m_rules.HasMages, m_rules.Better);
    // What their leader wants of them, the better armor stays as it is
    static constexpr std::array<uint8_t, 6> kOf{BattleSide::kShield, BattleSide::kSword, BattleSide::kGreatsword, BattleSide::kBow, BattleSide::kMage, BattleSide::kElite};
    uint32_t wanted = 0;
    for (size_t i = 0; i < kOf.size(); ++i)
        wanted += i == 4 && !m_rules.HasMages ? 0u : m_rules.Mix[i];
    for (uint32_t i = 0, roll = wanted ? (cRoll / 7u) % wanted : 0u; wanted && i < kOf.size(); ++i)
    {
        const uint32_t cOfIt = i == 4 && !m_rules.HasMages ? 0u : m_rules.Mix[i];
        if (roll < cOfIt)
        {
            cKind = kOf[i] == BattleSide::kElite ? static_cast<uint8_t>(BattleSide::kElite) : static_cast<uint8_t>(kOf[i] | (cKind & BattleSide::kBetter));
            break;
        }
        roll -= cOfIt;
    }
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
    m_fallenCaptains += BattleSide::IsCaptain(aKind);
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
    if (m_areHiding)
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
        Walk(aNow, cTime, acView, step);
    if (!m_areLeaving)
        GiveBodies(aNow, acView, step);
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
        uint32_t Count{};
        bool IsLoaded{};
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
        sum.X += body.At.X;
        sum.Y += body.At.Y;
        ++sum.Count;
        sum.IsLoaded = sum.IsLoaded || std::any_of(acView.Players.begin(), acView.Players.end(), [&](const Player& acPlayer) { return IsLoaded(acPlayer, body.At); });
    }
    for (size_t i = 0; i < m_groups.size(); ++i)
    {
        Group& group = m_groups[i];
        const Sum& sum = sums[i];
        if (!sum.Count)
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
        group.Bodies = sum.Count;
        group.Until = 0.;
        group.AskFrom = 0.;
        if (sum.IsLoaded)
            group.UnseenAt = aNow;
        float off = 0.f;
        const double cWay = m_pRoad->Find(static_cast<float>(sum.X / sum.Count), static_cast<float>(sum.Y / sum.Count), std::max(0., group.Way - 1500.), group.Way + 3500., &off);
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
        if (body.IsDead || body.Group >= m_groups.size())
            continue;
        if (left[body.Group])
            --left[body.Group];
        else if (Look(body.At, acView).Nearest > kNobodyLooks)
            aStep.Gone.push_back(body.Id);
    }
}

void March::TakeBack(size_t aGroup, double aNow, const View& acView, Step& aStep) noexcept
{
    for (const Body& body : acView.Bodies)
    {
        if (body.Group == aGroup && !body.IsDead)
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
        if (!group.Alive)
            continue;
        if (group.Bodies)
        {
            if (group.Way > group.MovedTo + kAStep || group.Way >= cEnd - m_rules.Doorstep)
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
        if (!m_groups[i].Bodies || !IsLoaded(acPlayer, cAt))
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
        if (!group.Alive || group.Bodies || group.Until > aNow || group.Rests > aNow || (group.Way < group.AskFrom && aNow < group.AskAt))
            continue;
        if (isRush)
            m_groups[i].Door.reset();
        Battle::Spot at = group.Door ? m_doors[*group.Door] : SpotOf(group);
        Seen seen = Look(at, acView);
        if (group.Door && seen.Hosts.empty()) // nobody is close to the house, he has come out long ago
            m_groups[i].Door.reset();
        else if (!seen.Hosts.empty() && (group.Door || isRush || seen.Nearest > OutOfSight(i)))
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
                for (uint32_t i = 0; i < cCount; ++i)
                    aStep.Orders.push_back({pHost->Id, static_cast<uint32_t>(candidate.Group), spots[i], {KindOf(candidate.Group, i)}, true});
                return;
            }
            Order order{pHost->Id, static_cast<uint32_t>(candidate.Group), candidate.At, {}};
            for (uint32_t i = 0; i < cCount; ++i)
                order.Soldiers.push_back(KindOf(candidate.Group, i));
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
