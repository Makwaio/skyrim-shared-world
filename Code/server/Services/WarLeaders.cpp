#include "War.h"

#include <algorithm>
#include <random>

// Leaders are never killed by soldiers, they are brought down, tied up and taken to the prison of whoever has them: where that side has
// its headquarters. A side's men do it by themselves when one falls into their hands, they look for him when they were told to, and an
// army of a leader who is no player goes for him whenever somebody of theirs has seen him there. (31/12 11:06.) It's the same for
// players who command: whoever gave orders at the War Table in the last days, or holds a commander's rank.
// BattleHeads.cpp has their bodies, here is what happens where nobody looks
namespace
{
constexpr double kCaughtSought = 0.8; // of the leaders whose men are beaten, by somebody who came for him
constexpr double kCaughtElse = 0.4;   // and by everybody else. The others get away
constexpr double kStillThere = 48.;   // hours that a sighting is good enough to march for
constexpr double kOrdersCount = 168.; // hours that somebody is known for the orders he gave
constexpr double kWorthMarching = 1.3;
} // namespace

bool War::ArrestsHeads(uint8_t aBy, size_t aPlace) const noexcept
{
    return aBy < BattleSide::All().size() && m_rules.Prison.IsOn && (aPlace < BattleRoad::kPlaces ? MindAt(aPlace, aBy) : Settled(aBy, {}, ToldMind(aBy))).Heads != Mind::Head::kLeave;
}

bool War::KnowsHeadAt(uint8_t aBy, size_t aPlace) const noexcept
{
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    if (!cHolder || *cHolder == aBy)
        return false;
    if (const auto it = m_sightings.find({aBy, *cHolder}); it != m_sightings.end() && it->second.Place == aPlace && m_hours - it->second.Hours < kStillThere && !BattleSide::All()[*cHolder].Decides)
        return true;
    return std::any_of(m_headsSeen.begin(), m_headsSeen.end(), [&](const auto& acOne) {
        if (acOne.first.first != aBy || acOne.second.first != aPlace || m_hours - acOne.second.second >= kStillThere)
            return false;
        const auto cSide = SoughtAs(acOne.first.second);
        return cSide && GetRelation(aBy, *cSide) == Relation::kEnemy;
    });
}

bool War::SeeksHead(uint8_t aBy, size_t aPlace) const noexcept
{
    if (!ArrestsHeads(aBy, aPlace))
        return false;
    return Settled(aBy, {}, ToldMind(aBy)).Heads == Mind::Head::kArrest || (aPlace < BattleRoad::kPlaces && MindAt(aPlace, aBy).Heads == Mind::Head::kArrest) || KnowsHeadAt(aBy, aPlace);
}

double War::HeadDraws(uint8_t aSide, size_t aGoal) const noexcept
{
    return KnowsHeadAt(aSide, aGoal) && ArrestsHeads(aSide, BattleRoad::kPlaces) ? kWorthMarching : 1.;
}

// His men are beaten, or his seat has fallen with him in it. True: they have him
bool War::HeadFalls(uint8_t aSide, uint8_t aWinner, size_t aPlace) noexcept
{
    if (aSide >= BattleSide::All().size() || aWinner >= BattleSide::All().size() || aSide == aWinner || aPlace >= BattleRoad::kPlaces)
        return false;
    Lead& lead = m_leads[aSide];
    if (lead.Is == Seat::State::kDead || lead.Is == Seat::State::kHeld)
        return false;
    const bool cMayBeHeld = m_rules.LeaderKey && !BattleSide::All()[aSide].Decides && ArrestsHeads(aWinner, aPlace);
    if (!cMayBeHeld || std::uniform_real_distribution<double>(0., 1.)(m_random) >= (SeeksHead(aWinner, aPlace) ? kCaughtSought : kCaughtElse))
    {
        m_news.push_back(TitleOf(aSide) + " gets away from " + NameOf(aPlace));
        return false;
    }
    std::string why;
    return SeizeHead(aSide, aWinner, aPlace, why);
}

bool War::SeizeHead(uint8_t aSide, uint8_t aBy, size_t aPlace, std::string& aWhyNot) noexcept
{
    if (aSide >= BattleSide::All().size() || aBy >= BattleSide::All().size() || !m_rules.LeaderKey)
        return false;
    // Their headquarters. Whoever has none left keeps him where they are
    size_t jail = SeatOf(aBy);
    if (jail >= BattleRoad::kPlaces || HolderOf(jail) != aBy)
        jail = aPlace;
    return CaptureLeader(aSide, aBy, jail, m_rules.LeaderKey(aSide), aWhyNot);
}

// ---- Players who command -----------------------------------------------------------------------------------------------------

void War::Ordered(const std::string& acAccount, uint8_t aSide) noexcept
{
    if (!acAccount.empty() && aSide < BattleSide::All().size())
        m_ordered[acAccount] = {aSide, m_hours};
}

std::optional<uint8_t> War::SoughtAs(const std::string& acAccount) const noexcept
{
    if (const auto it = m_commands.find(acAccount); it != m_commands.end())
        return it->second;
    const auto it = m_ordered.find(acAccount);
    return it != m_ordered.end() && m_hours - it->second.second < kOrdersCount ? std::optional<uint8_t>{it->second.first} : std::nullopt;
}

void War::SeeHead(uint8_t aBy, const std::string& acAccount, size_t aPlace) noexcept
{
    const auto cSide = SoughtAs(acAccount);
    if (aBy >= BattleSide::All().size() || aPlace >= BattleRoad::kPlaces || !cSide || *cSide == aBy)
        return;
    m_headsSeen[{aBy, acAccount}] = {aPlace, m_hours};
}

void War::ForgetHeads() noexcept
{
    std::erase_if(m_headsSeen, [&](const auto& acOne) { return m_hours - acOne.second.second >= kStillThere || m_hours < acOne.second.second; });
    std::erase_if(m_ordered, [&](const auto& acOne) { return m_hours - acOne.second.second >= kOrdersCount || m_hours < acOne.second.second; });
}

// Where men go who are sent for somebody: where he was seen last. Not on the road, there his seat is where he comes back to
std::optional<size_t> War::WhereToSeek(uint8_t aBy, const std::string& acWhom, std::string& aWhyNot) const noexcept
{
    aWhyNot.clear();
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (acWhom != BattleSide::All()[side].cpKey)
            continue;
        if (side == aBy)
            aWhyNot = "that's your own leader";
        else if (BattleSide::All()[side].Decides)
            aWhyNot = "nobody ties him up";
        else if (LeaderAt(side).Is == Seat::State::kHeld)
            aWhyNot = "he's a prisoner already";
        else if (LeaderAt(side).Is == Seat::State::kDead)
            aWhyNot = "they have no leader right now";
        else if (const auto it = m_sightings.find({aBy, side}); it == m_sightings.end())
            aWhyNot = "nobody of yours knows where he is, send a spy";
        else
        {
            const size_t cPlace = it->second.Place < BattleRoad::kPlaces && HolderOf(it->second.Place) == side ? it->second.Place : SeatOf(side);
            if (cPlace < BattleRoad::kPlaces && HolderOf(cPlace) == side)
                return cPlace;
            aWhyNot = "he has no place left where you could look";
        }
        return std::nullopt;
    }
    const std::string cAccount = acWhom.starts_with("@") ? acWhom.substr(1) : acWhom;
    if (const auto it = m_headsSeen.find({aBy, cAccount}); it != m_headsSeen.end())
        return it->second.first;
    aWhyNot = "nobody of yours has seen them";
    return std::nullopt;
}

std::string War::WriteHeads(const std::function<std::string(size_t)>& acWordOf) const noexcept
{
    std::string text;
    for (const auto& [account, last] : m_ordered)
        text += std::string("ordered ") + BattleSide::All()[last.first].cpKey + " " + std::to_string(last.second) + " " + account + "\n";
    for (const auto& [who, seen] : m_headsSeen)
        text += std::string("headseen ") + BattleSide::All()[who.first].cpKey + " " + acWordOf(seen.first) + " " + std::to_string(seen.second) + " " + who.second + "\n";
    return text;
}
