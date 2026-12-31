// The war's side of the chain gangs: where slaves and captured players dig, and what becomes of them when somebody takes the key.
// The army's commanders go for the guard who carries it (see Chains.h)
#include <Services/War.h>

#include "Chains.h"

#include <Structs/BattleRoad.h>

#include <algorithm>
#include <cmath>

std::vector<War::Gang> War::Gangs() const
{
    std::vector<Gang> all;
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        for (const Jailed& one : HeldOf(side))
        {
            if (!one.IsMine || one.IsLeader)
                continue;
            const auto it = std::find_if(all.begin(), all.end(), [&](const Gang& acOne) { return acOne.Place == one.Place && acOne.Holder == one.Holder; });
            if (it == all.end())
                all.push_back({one.Place, one.Holder, 1});
            else
                ++it->Count;
        }
    }
    return all;
}

uint32_t War::KeyTaken(size_t aPlace, uint8_t aBy, bool aTakes) noexcept
{
    if (aBy >= m_camps.size() || aPlace >= BattleRoad::kPlaces)
        return 0;
    uint32_t done = 0;
    const size_t cTheirs = SeatOf(aBy);
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        for (const Jailed& one : HeldOf(side))
        {
            if (!one.IsMine || one.IsLeader || one.Place != aPlace || one.Holder == aBy)
                continue;
            const bool cIsFriend = side == aBy || GetRelation(aBy, side) == Relation::kAlly;
            if (one.IsPlayer)
            {
                // Nobody makes a player theirs: whoever gets the key, they're out of this gang
                m_freed.push_back({one.Key.substr(1), false});
                m_freedAt[one.Key.substr(1)] = m_hours + 1.;
                ++done;
            }
            else if (aTakes && !cIsFriend && cTheirs < BattleRoad::kPlaces)
                done += m_captives.Hand(one.Key, aBy, cTheirs) ? 1 : 0;
            else
                done += m_captives.Free(one.Key, SeatOf(side) < BattleRoad::kPlaces ? HoursTo(one.Place, SeatOf(side)) : 24.) ? 1 : 0;
        }
    }
    return done;
}

bool War::KeepsSlaves(uint8_t aSide) const noexcept
{
    return aSide < m_camps.size() && Settled(aSide, {}, ToldMind(aSide)).People == Mind::Folk::kTake;
}

std::optional<size_t> War::KeyGoalOf(uint8_t aSide) const noexcept
{
    // People of their own or of a friend count much, for them they also go when all is quiet. Whoever keeps slaves goes for anybody's when there are some
    constexpr double kOwn = 3., kLeast = 3.;
    std::map<size_t, double> worth;
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        const bool cIsFriend = side == aSide || GetRelation(aSide, side) == Relation::kAlly;
        if (!cIsFriend && !KeepsSlaves(aSide))
            continue;
        for (const Jailed& one : HeldOf(side))
        {
            if (one.IsMine && !one.IsLeader && one.Holder != aSide && Chains::PatchOf(one.Place).IsSet() && GetRelation(aSide, one.Holder) == Relation::kEnemy && !(cIsFriend ? HasSworn(aSide, one.Holder) : HasTruce(aSide, one.Holder)))
                worth[one.Place] += cIsFriend ? kOwn : 1.;
        }
    }
    std::optional<size_t> best;
    double most = 0.;
    for (const auto& [place, count] : worth)
    {
        const auto cHomes = HomesOf(aSide, place);
        if (count < kLeast || cHomes.empty())
            continue;
        double hours = 1e9;
        for (const auto& home : cHomes)
            hours = std::min(hours, HoursTo(home.first, place));
        // They dig by day: whoever comes in the evening finds nobody
        const double cThere = std::fmod(m_clock + hours, 24.);
        if (cThere < Chains::kStarts + 0.5 || cThere > Chains::kStops - 2.)
            continue;
        if (const double cWorth = count / (hours + 6.); cWorth > most)
            most = cWorth, best = place;
    }
    return best;
}

// Slaves dig outside the walls, chained by the ankles, and one of the guards has the key
void War::GoForKey(uint8_t aSide) noexcept
{
    constexpr double kKeyEvery = 24.; // hours
    const Council& rulers = m_rules.Rulers;
    Camp& camp = m_camps[aSide];
    if (m_hours < camp.KeysAt || !rulers.Raiders || ReadyOf(aSide) < rulers.Raiders * 2.)
        return;
    const auto cGoal = KeyGoalOf(aSide);
    if (!cGoal)
        return;
    size_t from = BattleRoad::kPlaces;
    double hours = 1e9;
    for (const auto& home : HomesOf(aSide, *cGoal))
    {
        if (const double cHours = HoursTo(home.first, *cGoal); cHours < hours)
            hours = cHours, from = home.first;
    }
    if (from >= BattleRoad::kPlaces)
        return;
    camp.KeysAt = m_hours + kKeyEvery;
    Spend(aSide, rulers.Raiders, from);
    m_errands.push_back({aSide, from, *cGoal, rulers.Raiders, true});
}

bool War::SendForKey(uint8_t aSide, size_t aPlace, double aPast) noexcept
{
    const auto cHomes = HomesOf(aSide, aPlace);
    if (cHomes.empty())
        return false;
    const auto cFrom = std::min_element(cHomes.begin(), cHomes.end(), [&](const auto& acLeft, const auto& acRight) { return HoursTo(acLeft.first, aPlace) < HoursTo(acRight.first, aPlace); });
    m_errands.push_back({aSide, cFrom->first, aPlace, m_rules.Rulers.Raiders, true, std::clamp(aPast, 0., 0.99)});
    return true;
}
