#include "Battle.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
constexpr float kOutOfSight = 2700.f; // no game brings anybody in closer than 2500 to a player
constexpr float kDistant = 5500.f;    // better still
constexpr float kLoaded = 13000.f;
constexpr float kCell = 4096.f;
constexpr float kTooDeep = 1750.f; // so far below or above a player the game lets nobody walk
constexpr float kAtShelter = 700.f;
constexpr double kArrives = 15.;     // seconds a game has to bring somebody in
constexpr double kFirstLeave = 10., kLastLeave = 180.; // people, after the call
constexpr double kLost = 60.;        // no game knows this one
constexpr uint32_t kFew = 8;
constexpr double kFewFlee = 90.;     // the last ones run when nobody finds them
constexpr float kFirstShare = 0.6f, kLeastShare = 0.3f; // of the most at once
constexpr double kFit = 5., kFramesCount = 20.;
constexpr uint32_t kSmooth = 60;     // nobody needs more frames than that
constexpr float kAtTop = 1400.f, kSameHeight = 700.f;
constexpr double kLetsGo = 40.;      // to win back the top when the attackers are thrown out

float Flat(const Battle::Spot& acA, const Battle::Spot& acB) noexcept
{
    return std::hypot(acA.X - acB.X, acA.Y - acB.Y);
}

Battle::Spot ToSpot(const BattleGround::Point& acPoint) noexcept
{
    return {static_cast<float>(acPoint.X), static_cast<float>(acPoint.Y), static_cast<float>(acPoint.Z)};
}

// The game keeps two pieces of the map around the one a player is in
bool IsLoaded(const Battle::Player& acPlayer, const Battle::Spot& acAt) noexcept
{
    const auto cGrid = [](float aValue) { return static_cast<int>(std::floor(aValue / kCell)); };
    return std::abs(cGrid(acPlayer.At.X) - cGrid(acAt.X)) <= 2 && std::abs(cGrid(acPlayer.At.Y) - cGrid(acAt.Y)) <= 2 && Flat(acPlayer.At, acAt) < kLoaded;
}

// All of the way from there to the gate
bool IsWayLoaded(const Battle::Player& acPlayer, const BattleGround& acGround, size_t aField) noexcept
{
    if (aField >= acGround.FieldWays.size())
        return true;
    const auto& way = acGround.FieldWays[aField];
    const int cX = static_cast<int>(std::floor(acPlayer.At.X / kCell)), cY = static_cast<int>(std::floor(acPlayer.At.Y / kCell));
    return way.MinX >= cX - 2 && way.MaxX <= cX + 2 && way.MinY >= cY - 2 && way.MaxY <= cY + 2;
}
} // namespace

bool Battle::IsNear(const BattleGround& acGround, const Spot& acAt) noexcept
{
    return Flat(ToSpot(acGround.Middle), acAt) < acGround.Reach;
}

void Battle::Start(const BattleGround& acGround, const Rules& acRules, uint32_t aSeed, double aNow, const View& acView) noexcept
{
    m_pGround = &acGround;
    m_rules = acRules;
    m_random.seed(aSeed);
    m_sides[0] = m_sides[1] = {};
    m_sides[0].Total = acRules.Attackers;
    m_sides[1].Total = acRules.Defenders;
    m_lastPlayer = m_lastDeath = aNow;
    m_deaths = 0;
    m_isAwaited = acRules.AreWeAttacking;
    m_frames.clear();
    m_share = kFirstShare;
    m_nextFit = aNow + kFit;
    m_hold = 0.;
    m_watched = aNow;
    ChooseSide();
    Enter(State::kCalled, aNow);

    m_fates.assign(acGround.People.size(), Fate::kHome);
    m_leaves.clear();
    std::uniform_real_distribution<double> leaves(kFirstLeave, kLastLeave);
    for (size_t i = 0; i < m_fates.size(); ++i)
    {
        m_leaves.push_back(aNow + leaves(m_random));
        const Dweller* pDweller = i < acView.People.size() ? &acView.People[i] : nullptr;
        if (acRules.AreWeAttacking || (pDweller && pDweller->IsDead) || (pDweller && pDweller->IsHere && pDweller->IsOutdoors && !IsNear(acGround, pDweller->At)))
            m_fates[i] = Fate::kAway;
        else if (pDweller && pDweller->IsInside)
            m_fates[i] = Fate::kSaved;
    }
}

// All attackers come from there, so everybody knows where to look. When a player is too close or too far from it the next
// nearest place does. In a raid it's far out, an army of ours meets not far from the gate
void Battle::ChooseSide() noexcept
{
    const Spot cFrom = m_rules.AreWeAttacking && !m_pGround->Yard.empty() ? ToSpot(m_pGround->Yard.back()) : ToSpot(m_pGround->Middle);
    const float cLeast = m_rules.AreWeAttacking ? 4000.f : 8000.f;
    Player nobody{};
    nobody.At = cFrom;
    std::vector<Spot> spots;
    for (size_t i = 0; i < m_pGround->Fields.size(); ++i)
    {
        const Spot cAt = ToSpot(m_pGround->Fields[i]);
        if (IsLoaded(nobody, cAt) && IsWayLoaded(nobody, *m_pGround, i) && Flat(cFrom, cAt) > cLeast)
            spots.push_back(cAt);
    }
    if (spots.empty())
        spots.push_back(ToSpot(m_pGround->Fields.empty() ? m_pGround->Middle : m_pGround->Fields.front()));
    m_from = spots[m_random() % spots.size()];
}

void Battle::OnFrames(uint32_t aPlayerId, uint32_t aFrames, double aNow) noexcept
{
    if (!IsOn() || !aFrames)
        return;
    Frames& frames = m_frames[aPlayerId];
    frames.Last = std::min(aFrames, kSmooth);
    frames.Best = std::max(frames.Best, frames.Last);
    frames.At = aNow;
}

uint32_t Battle::Shared(uint32_t aMost) const noexcept
{
    return std::max(m_rules.PerGroup, static_cast<uint32_t>(static_cast<float>(aMost) * m_share));
}

// Every few seconds: fewer when somebody's game begins to stutter, more as long as all of them have room. Measured against
// what that game did at its best in this battle, not everybody has the same computer
void Battle::FitToFrames(double aNow) noexcept
{
    if (aNow < m_nextFit)
        return;
    m_nextFit = aNow + kFit;
    float worst = 1.f;
    for (const auto& [_, frames] : m_frames)
    {
        if (aNow - frames.At < kFramesCount && frames.Best)
            worst = std::min(worst, static_cast<float>(frames.Last) / static_cast<float>(frames.Best));
    }
    const bool cIsFull = std::exchange(m_sides[0].IsFull, false) | std::exchange(m_sides[1].IsFull, false);
    if (worst < 0.6f)
        m_share = std::max(kLeastShare, m_share - 0.1f);
    else if (worst > 0.75f && cIsFull)
        m_share = std::min(1.f, m_share + 0.05f);
}

// The city belongs to whoever has the top of it for a while and lets nobody in
void Battle::WatchTop(double aNow, const View& acView) noexcept
{
    const double cStep = std::clamp(aNow - std::exchange(m_watched, aNow), 0., 3.);
    if (m_state != State::kFight || m_pGround->Goals.empty())
        return;
    const Spot cTop = ToSpot(m_pGround->Goals.back());
    const auto cIsUpThere = [&](const Spot& acAt) { return Flat(acAt, cTop) < kAtTop && std::abs(acAt.Z - cTop.Z) < kSameHeight; };
    uint32_t attackers = 0, defenders = 0;
    for (const Fighter& fighter : acView.Fighters)
    {
        if (!fighter.IsDead && cIsUpThere(fighter.At))
            ++(fighter.Which == Side::kAttacker ? attackers : defenders);
    }
    const auto cPlayers = static_cast<uint32_t>(std::count_if(acView.Players.begin(), acView.Players.end(), [&](const Player& acPlayer) { return acPlayer.IsOutdoors && cIsUpThere(acPlayer.At); }));
    (m_rules.AreWeAttacking ? attackers : defenders) += cPlayers;

    // An army of ours has to beat most of the others first, or it would only have to run
    const bool cMayTake = !m_rules.AreWeAttacking || GetLeft(Side::kDefender) * 5 <= m_rules.Defenders * 2;
    const bool cIsTaking = cMayTake && (m_rules.AreWeAttacking && cPlayers ? attackers > 0 : attackers >= m_rules.Storm);
    if (cIsTaking && !defenders)
        m_hold = std::min(1., m_hold + cStep / m_rules.Hold);
    else if (!attackers)
        m_hold = std::max(0., m_hold - cStep / kLetsGo);
}

void Battle::Enter(State aState, double aNow) noexcept
{
    m_state = aState;
    m_since = aNow;
}

uint32_t Battle::Count(Fate aFate) const noexcept
{
    return static_cast<uint32_t>(std::count(m_fates.begin(), m_fates.end(), aFate));
}

uint32_t Battle::GetLeft(Side aSide) const noexcept
{
    const Army& army = m_sides[static_cast<size_t>(aSide)];
    return army.Total - std::min(army.Killed, army.Total);
}

uint32_t Battle::GetWaiting(Side aSide) const noexcept
{
    const Army& army = m_sides[static_cast<size_t>(aSide)];
    uint32_t busy = army.Standing;
    for (const Coming& coming : army.Waiting)
        busy += coming.Count;
    return GetLeft(aSide) - std::min(busy, GetLeft(aSide));
}

void Battle::OnDeath(uint32_t aFighterId, Side aSide) noexcept
{
    Army& army = m_sides[static_cast<size_t>(aSide)];
    if (!IsOn() || std::find(army.Dead.begin(), army.Dead.end(), aFighterId) != army.Dead.end())
        return;
    army.Dead.push_back(aFighterId);
    ++army.Killed;
}

void Battle::CountFighters(double aNow, const View& acView) noexcept
{
    for (const Fighter& fighter : acView.Fighters)
    {
        if (fighter.IsDead)
            OnDeath(fighter.Id, fighter.Which);
    }
    for (size_t side = 0; side < 2; ++side)
    {
        Army& army = m_sides[side];
        const auto cStanding = static_cast<uint32_t>(std::count_if(acView.Fighters.begin(), acView.Fighters.end(), [&](const Fighter& acFighter) { return static_cast<size_t>(acFighter.Which) == side && !acFighter.IsDead; }));
        // Whoever is new was on the way
        uint32_t came = cStanding > army.Standing ? cStanding - army.Standing : 0;
        for (Coming& coming : army.Waiting)
        {
            const uint32_t cTaken = std::min(came, coming.Count);
            coming.Count -= cTaken;
            came -= cTaken;
        }
        std::erase_if(army.Waiting, [&](const Coming& acComing) { return acComing.Count == 0 || acComing.Until < aNow; });
        army.Standing = cStanding;
    }
}

void Battle::WatchPeople(double aNow, const View& acView) noexcept
{
    const Spot cShelter = ToSpot(m_pGround->Shelter);
    for (size_t i = 0; i < m_fates.size() && i < acView.People.size(); ++i)
    {
        Fate& fate = m_fates[i];
        const Dweller& dweller = acView.People[i];
        if (fate == Fate::kDead || fate == Fate::kAway)
            continue;
        if (dweller.IsDead) // on the last steps to the door too
            fate = Fate::kDead;
        else if (fate == Fate::kSaved)
            continue;
        else if (dweller.IsInside || (dweller.IsHere && dweller.IsOutdoors && Flat(dweller.At, cShelter) < kAtShelter))
            fate = Fate::kSaved;
        else if (fate == Fate::kHome && aNow >= m_leaves[i])
        {
            fate = Fate::kRunning;
            m_leaves[i] = aNow;
        }
        else if (fate == Fate::kRunning && dweller.IsHere)
            m_leaves[i] = aNow;
        else if (fate == Fate::kRunning && aNow - m_leaves[i] > kLost)
            fate = Fate::kAway;
    }
}

std::vector<Battle::Order> Battle::Tick(double aNow, const View& acView) noexcept
{
    std::vector<Order> orders;
    if (!IsOn() || !m_pGround)
        return orders;

    const bool cIsAnyone = std::any_of(acView.Players.begin(), acView.Players.end(), [&](const Player& acPlayer) { return acPlayer.IsOutdoors && IsNear(*m_pGround, acPlayer.At); });
    if (cIsAnyone)
        m_lastPlayer = aNow;
    if (m_isAwaited)
    {
        // The army waits for the players at the other city, it's a long way
        if (cIsAnyone)
        {
            m_isAwaited = false;
            Enter(State::kCalled, aNow);
        }
        else if (aNow - m_since > m_rules.Travel)
            Enter(State::kLeft, aNow);
        return orders;
    }

    // Most of them were told already, by OnDeath
    CountFighters(aNow, acView);
    if (const uint32_t cDeaths = m_sides[static_cast<size_t>(m_rules.GetEnemy())].Killed; std::exchange(m_deaths, cDeaths) != cDeaths)
        m_lastDeath = aNow;
    if (!m_rules.AreWeAttacking)
        WatchPeople(aNow, acView);

    if (m_state == State::kCalled && aNow - m_since >= m_rules.Call)
    {
        Enter(State::kFight, aNow);
        m_lastDeath = aNow;
    }
    WatchTop(aNow, acView);
    FitToFrames(aNow);

    // Who is through first
    const uint32_t cAttackers = GetLeft(Side::kAttacker);
    const uint32_t cEnemies = GetLeft(m_rules.GetEnemy());
    if (cEnemies == 0 || (m_state == State::kFight && cEnemies <= kFew && aNow - m_lastDeath > kFewFlee))
        Enter(State::kWon, aNow);
    else if (m_hold >= 1.)
        Enter(m_rules.AreWeAttacking ? State::kWon : State::kLost, aNow);
    else if (m_rules.AreWeAttacking && cAttackers == 0)
        Enter(State::kLost, aNow);
    else if (!m_rules.AreWeAttacking && !m_fates.empty() && m_state == State::kFight && Count(Fate::kDead) > 0 && Count(Fate::kDead) + Count(Fate::kAway) == m_fates.size())
        Enter(State::kLost, aNow); // nobody left to save
    else if (aNow - m_lastPlayer > m_rules.Patience || aNow - m_since > m_rules.Longest)
        Enter(State::kLeft, aNow);

    if (IsOver())
    {
        for (Fate& fate : m_fates)
        {
            if (m_state == State::kWon && (fate == Fate::kHome || fate == Fate::kRunning))
                fate = Fate::kSaved;
        }
        return orders;
    }

    // The defenders take their posts while the others are still on the way
    for (const Side side : {Side::kDefender, Side::kAttacker})
    {
        if (side == Side::kAttacker && m_state != State::kFight)
            continue;
        if (auto order = Reinforce(side, aNow, acView))
            orders.push_back(std::move(*order));
    }
    return orders;
}

Battle::Kind Battle::PickKind(Side aSide, uint32_t aNumber) noexcept
{
    // One who leads them in every quarter of the army. The players' own side has neither those nor mages
    const bool cIsEnemy = aSide == m_rules.GetEnemy();
    if (cIsEnemy && aNumber % 60 == 45)
        return Kind::kCaptain;
    const uint32_t cRoll = m_random() % 100;
    if (cRoll < 25)
        return Kind::kArcher;
    return cIsEnemy && cRoll < 35 ? Kind::kMage : Kind::kSword;
}

std::optional<Battle::Order> Battle::Reinforce(Side aSide, double aNow, const View& acView) noexcept
{
    Army& army = m_sides[static_cast<size_t>(aSide)];
    const uint32_t cLeft = GetLeft(aSide), cWaiting = GetWaiting(aSide), cBusy = cLeft - cWaiting;
    if (aNow < army.Next || !cWaiting)
        return std::nullopt;

    // The defenders are few and come first, whatever room is left is for the others
    const uint32_t cDefenders = m_rules.AreWeAttacking ? Shared(m_rules.DefendersAtOnce) : m_rules.DefendersAtOnce;
    uint32_t most = cDefenders;
    if (aSide == Side::kAttacker)
    {
        const uint32_t cTaken = acView.Others + std::max(GetStanding(Side::kDefender), std::min(cDefenders, GetLeft(Side::kDefender)));
        most = std::min(Shared(m_rules.AttackersAtOnce), m_rules.Movable - std::min(cTaken, m_rules.Movable));
    }
    const uint32_t cGroup = aSide == Side::kAttacker && army.Ordered < m_rules.SmallGroups ? std::min(m_rules.PerGroup, 3u) : m_rules.PerGroup;
    const uint32_t cCount = std::min(cGroup, cWaiting);
    if (cBusy + cCount > most)
    {
        army.IsFull = true;
        return std::nullopt;
    }

    auto order = FindPlace(aSide, acView);
    if (!order)
        return std::nullopt;
    for (uint32_t i = 0; i < cCount; ++i)
        order->Fighters.push_back(PickKind(aSide, army.Ordered++));
    army.Waiting.push_back({aNow + kArrives, cCount});
    army.Next = aNow + m_rules.Pause;
    return order;
}

std::optional<Battle::Order> Battle::Garrison(const BattleGround& acGround, uint32_t aMost, double aNow, const View& acView) noexcept
{
    if (IsOn())
        return std::nullopt;
    if (!m_pGround)
        m_random.seed(static_cast<uint32_t>(aNow * 1000.) + 1u);
    m_pGround = &acGround;
    m_rules.AreWeAttacking = true; // so they're the enemy, with everybody an enemy has
    CountFighters(aNow, acView);
    Army& army = m_sides[static_cast<size_t>(Side::kDefender)];
    // The dead count as well: nobody takes their place while a player is still there
    uint32_t busy = static_cast<uint32_t>(std::count_if(acView.Fighters.begin(), acView.Fighters.end(), [](const Fighter& acFighter) { return acFighter.Which == Side::kDefender; }));
    for (const Coming& coming : army.Waiting)
        busy += coming.Count;
    constexpr uint32_t cPair = 2;
    if (aNow < army.Next || busy + cPair > aMost)
        return std::nullopt;
    auto order = FindPlace(Side::kDefender, acView);
    if (!order)
        return std::nullopt;
    for (uint32_t i = 0; i < cPair; ++i)
        order->Fighters.push_back(PickKind(Side::kDefender, army.Ordered++));
    army.Waiting.push_back({aNow + kArrives, cPair});
    army.Next = aNow + m_rules.Pause;
    return order;
}

std::optional<Battle::Order> Battle::FindPlace(Side aSide, const View& acView) noexcept
{
    // The one whose game has the least to do
    std::vector<std::pair<uint32_t, const Player*>> hosts;
    for (const Player& player : acView.Players)
    {
        if (!player.IsOutdoors || !IsNear(*m_pGround, player.At))
            continue;
        const auto cOwns = std::count_if(acView.Fighters.begin(), acView.Fighters.end(), [&](const Fighter& acFighter) { return !acFighter.IsDead && acFighter.OwnerId == player.Id; });
        hosts.emplace_back(static_cast<uint32_t>(cOwns), &player);
    }
    std::stable_sort(hosts.begin(), hosts.end(), [](const auto& acA, const auto& acB) { return acA.first < acB.first; });

    for (const auto& [owns, pHost] : hosts)
    {
        const auto cFits = [&](const Spot& acAt) {
            return IsLoaded(*pHost, acAt) && std::none_of(acView.Players.begin(), acView.Players.end(), [&](const Player& acPlayer) { return acPlayer.IsOutdoors && Flat(acPlayer.At, acAt) < kOutOfSight; });
        };
        const bool cIsInCity = pHost->IsInCity;
        std::vector<Spot> spots;
        const auto cAdd = [&](std::span<const BattleGround::Point> aPoints) {
            for (const auto& point : aPoints)
            {
                if (cFits(ToSpot(point)))
                    spots.push_back(ToSpot(point));
            }
        };

        if (aSide == Side::kAttacker && !cIsInCity)
        {
            for (size_t i = 0; i < m_pGround->Fields.size(); ++i)
            {
                if (IsWayLoaded(*pHost, *m_pGround, i))
                    cAdd(m_pGround->Fields.subspan(i, 1));
            }
        }
        else if (aSide == Side::kDefender && (cIsInCity || acView.IsCityOpen))
        {
            cAdd(m_pGround->Posts);
            if (spots.empty())
                cAdd({&m_pGround->Shelter, 1});
        }
        else if (aSide == Side::kDefender)
            cAdd(m_pGround->Yard); // the city is another world for this player
        // A closed city is a world of its own: over the walls
        if (spots.empty() && aSide == Side::kAttacker && (cIsInCity || acView.IsCityOpen))
        {
            cAdd(m_pGround->Goals.first(1));
            cAdd(m_pGround->Walls);
        }
        if (spots.empty() && aSide == Side::kAttacker && !cIsInCity)
            cAdd(m_pGround->Fields); // better than nobody
        if (spots.empty())
            continue;
        const auto cIsTooDeep = [&](const Spot& acAt) { return std::abs(acAt.Z - pHost->At.Z) > kTooDeep; };
        if (!std::all_of(spots.begin(), spots.end(), cIsTooDeep))
            std::erase_if(spots, cIsTooDeep);

        // From far away if there is such a place. All of them from one side, or from another one every time
        const auto cIsDistant = [&](const Spot& acAt) { return std::none_of(acView.Players.begin(), acView.Players.end(), [&](const Player& acPlayer) { return acPlayer.IsOutdoors && Flat(acPlayer.At, acAt) < kDistant; }); };
        if (std::any_of(spots.begin(), spots.end(), cIsDistant))
            std::erase_if(spots, [&](const Spot& acAt) { return !cIsDistant(acAt); });
        std::shuffle(spots.begin(), spots.end(), m_random);
        if (aSide == Side::kAttacker && !m_rules.IsFromAllAround)
        {
            const Spot cFrom = cIsInCity ? ToSpot(m_pGround->Goals.front()) : m_from; // through the gate
            const Spot cNearest = *std::min_element(spots.begin(), spots.end(), [&](const Spot& acA, const Spot& acB) { return Flat(acA, cFrom) < Flat(acB, cFrom); });
            spots.assign(1, cNearest);
        }
        auto& used = m_sides[static_cast<size_t>(aSide)].Used;
        const auto cUsedAt = [&](const Spot& acAt) { return std::find(used.rbegin(), used.rend(), std::pair(acAt.X, acAt.Y)) - used.rbegin(); }; // how many ago
        const Spot cSpot = *std::max_element(spots.begin(), spots.end(), [&](const Spot& acA, const Spot& acB) { return cUsedAt(acA) < cUsedAt(acB); });
        used.emplace_back(cSpot.X, cSpot.Y);

        Order order{};
        order.PlayerId = pHost->Id;
        order.Which = aSide;
        order.At = cSpot;
        order.IsInCity = cIsInCity;
        return order;
    }
    return std::nullopt;
}
