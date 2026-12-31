// Votes of the leaders at the war table: treaties for a length of time, and the Skyrim world war in which everybody picks one of two or
// three sides (30/12 12:08). Players and leaders of the game vote alike, by plain rules. A treaty holds between all who voted for it.
#include "War.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace
{
constexpr double kVoteFor = 1440.;                        // seconds a vote is open: eight hours of the game
constexpr double kThinksLeast = 45., kThinksMost = 600.;  // seconds until a leader has made up his mind
constexpr uint32_t kMostDays = 14;                        // of a treaty
constexpr double kResultStays = 24.;                      // hours, on the war table
constexpr double kAsksAgain = 24.;                        // hours until the same leader may call for another treaty
constexpr double kWorldAgain = 480.;                      // hours from one world war to the next
constexpr double kLastFights = 12.; // hours, longer nobody waits for them to end
constexpr double kWorldLasts = 60., kWorldIdle = 24.;     // hours it goes on at most, and without a single attack
constexpr double kWorldTruce = 72.;                       // hours of peace after it
constexpr double kWorldMen = 100.;                        // troops everybody has to have the gold for
constexpr double kCallsTreaty = 0.003, kCallsWorld = 0.006; // how often in an hour somebody of the game calls for one, when he has a reason
constexpr double kDay = 24.;
constexpr double kCheapest = 100. / 24.;                  // the cheapest troop, for the price of a usual fighter in the rules: 60 gold for 14.4

double Clean(double aValue) noexcept
{
    return std::isfinite(aValue) ? aValue : 0.;
}
} // namespace

// ---- Treaties --------------------------------------------------------------------------------------------------------------------------

double War::TreatyWith(uint8_t aOne, uint8_t aOther) const noexcept
{
    double until = m_hours;
    for (const Treaty& treaty : m_treaties)
        until = aOne != aOther && treaty.Sides.count(aOne) && treaty.Sides.count(aOther) ? std::max(until, treaty.Until) : until;
    return until - m_hours;
}

uint32_t War::ProposeTreaty(uint8_t aSide, const std::vector<uint8_t>& acOthers, uint32_t aDays, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const auto cNo = [&](std::string aWhy) { return aWhyNot = std::move(aWhy), 0u; };
    if (!m_rules.Diplomacy || aSide >= m_camps.size() || IsBeaten(aSide))
        return cNo("you have no land left");
    if (!aDays || aDays > kMostDays)
        return cNo("a treaty is for 1 to " + std::to_string(kMostDays) + " days");
    if (std::any_of(m_polls.begin(), m_polls.end(), [&](const Poll& acPoll) { return !acPoll.IsOver && !acPoll.IsWorld && acPoll.By == aSide; }))
        return cNo("they still vote on your last treaty");
    if (const auto it = m_proposedAt.find(aSide); it != m_proposedAt.end() && m_hours - it->second < kAsksAgain)
        return cNo("you called for a vote today already, ask again in " + std::to_string(std::lround(std::ceil(kAsksAgain - m_hours + it->second))) + " hours");
    Poll poll{};
    poll.With.push_back(aSide);
    for (const uint8_t other : acOthers)
    {
        if (other >= m_camps.size() || IsBeaten(other) || std::find(poll.With.begin(), poll.With.end(), other) != poll.With.end())
            continue;
        poll.With.push_back(other);
    }
    if (poll.With.size() < 2)
        return cNo("with whom?");
    aWhyNot.clear();
    if (!acPlayer.empty())
        m_played.insert(aSide);
    m_proposedAt[aSide] = m_hours;
    poll.By = aSide;
    poll.Days = aDays;
    poll.Cast[aSide] = 1;
    std::string names;
    for (size_t i = 1; i < poll.With.size(); ++i)
        names += (i == 1 ? "" : i + 1 == poll.With.size() ? " and " : ", ") + CalledOf(poll.With[i]).Name;
    m_news.push_back((acPlayer.empty() ? TitleOf(aSide) : acPlayer + " of " + CalledOf(aSide).Name) + " calls a vote at the war table: a treaty for " + std::to_string(aDays) + (aDays == 1 ? " day" : " days") + " with " + names);
    return OpenPoll(std::move(poll));
}

// ---- The Skyrim world war --------------------------------------------------------------------------------------------------------------

// What a hundred of the cheapest troops cost
double War::WorldWarGold() const noexcept
{
    return kWorldMen * m_rules.Money.Fighter * kCheapest;
}

// Those they have, and those their gold pays for
double War::TroopsOf(uint8_t aSide) const noexcept
{
    double men = 0.;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        men += HolderOf(place) == aSide ? ReadyAt(place) : 0.;
    for (const Army& army : m_armies)
        men += army.Side == aSide && army.Is == State::kMarch ? army.Left.value_or(army.Walk.GetAlive()) : 0.;
    return std::floor(men) + std::floor(std::max(0., m_treasury.Of(aSide).Chest) / std::max(WorldWarGold() / kWorldMen, 0.01));
}

bool War::IsWorldWar() const noexcept
{
    return std::any_of(m_campaigns.begin(), m_campaigns.end(), [](const Campaign& acCampaign) { return acCampaign.World != 0; });
}

bool War::MayCallWorldWar(uint8_t aSide, std::string& aWhyNot) const noexcept
{
    const auto cNo = [&](std::string aWhy) { return aWhyNot = std::move(aWhy), false; };
    if (!m_rules.Diplomacy || !m_treasury.IsOn() || aSide >= m_camps.size() || IsBeaten(aSide))
        return cNo("you have no land left");
    if (IsWorldWar())
        return cNo("all of Skyrim is at war already");
    if (std::any_of(m_polls.begin(), m_polls.end(), [](const Poll& acPoll) { return acPoll.IsWorld && !acPoll.IsOver; }))
        return cNo("they vote on it already");
    if (m_hours - m_worldAt < kWorldAgain)
        return cNo("Skyrim rests from the last one for " + std::to_string(std::lround(std::ceil((kWorldAgain - m_hours + m_worldAt) / kDay))) + " more days");
    std::string names;
    size_t poor = 0, all = 0;
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (IsBeaten(side))
            continue;
        ++all;
        if (const double cHas = TroopsOf(side); cHas < kWorldMen)
            names += (poor++ ? ", " : "") + CalledOf(side).Name + " " + std::to_string(std::lround(cHas));
    }
    if (all < 3)
        return cNo("too few are left in Skyrim");
    // The small ones never have it all at the same time, so how many of them must is a rule. They pick a side all the same
    if (static_cast<double>(all - poor) < std::ceil(static_cast<double>(all) * std::clamp(m_rules.WorldShare, 0., 1.) - 0.001))
        return cNo((m_rules.WorldShare < 1. ? "only " + std::to_string(all - poor) + " of " + std::to_string(all) + " have men and gold for " : std::string("everybody needs men and gold for ")) + std::to_string(std::lround(kWorldMen)) + " troops, too few have " + names);
    aWhyNot.clear();
    return true;
}

uint32_t War::CallWorldWar(uint8_t aSide, uint8_t aCamps, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    if (aCamps < 2 || aCamps > 3)
        return aWhyNot = "a world war has two or three sides", 0;
    if (!MayCallWorldWar(aSide, aWhyNot))
        return 0;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    Poll poll{};
    poll.IsWorld = true;
    poll.By = aSide;
    poll.Camps = aCamps;
    poll.Cast[aSide] = 1;
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (!IsBeaten(side))
            poll.With.push_back(side);
    }
    m_news.push_back((acPlayer.empty() ? TitleOf(aSide) : acPlayer + " of " + CalledOf(aSide).Name) + " calls a vote at the war table: a Skyrim world war with " + (aCamps == 2 ? "two" : "three") + " sides. Everybody has to pick one");
    return OpenPoll(std::move(poll));
}

// ---- How they vote -------------------------------------------------------------------------------------------------------------------

uint32_t War::OpenPoll(Poll aPoll) noexcept
{
    aPoll.Id = ++m_lastPoll;
    aPoll.Seconds = kVoteFor;
    for (const uint8_t who : aPoll.With)
        aPoll.Thinks[who] = std::uniform_real_distribution<double>(kThinksLeast, kThinksMost)(m_random);
    m_polls.push_back(std::move(aPoll));
    return m_polls.back().Id;
}

std::vector<War::Poll> War::PollsOf(uint8_t aSide) const noexcept
{
    std::vector<Poll> polls;
    for (const Poll& poll : m_polls)
    {
        if (std::find(poll.With.begin(), poll.With.end(), aSide) != poll.With.end())
            polls.push_back(poll);
    }
    return polls;
}

bool War::CastVote(uint32_t aId, uint8_t aSide, uint8_t aChoice, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const auto cNo = [&](const char* acpWhy) { return aWhyNot = acpWhy, false; };
    const auto it = std::find_if(m_polls.begin(), m_polls.end(), [&](const Poll& acPoll) { return acPoll.Id == aId; });
    if (it == m_polls.end() || it->IsOver)
        return cNo("that vote is over");
    if (std::find(it->With.begin(), it->With.end(), aSide) == it->With.end())
        return cNo("nobody asked you");
    if (it->IsWorld ? !aChoice || aChoice > it->Camps : aChoice > 1)
        return cNo("there is no such choice");
    if (it->IsWorld && it->By == aSide && aChoice != 1)
        return cNo("you called for it, you lead the first side");
    aWhyNot.clear();
    if (!acPlayer.empty())
        m_played.insert(aSide);
    const auto cBefore = it->Cast.find(aSide);
    if (cBefore != it->Cast.end() && cBefore->second == aChoice)
        return true;
    it->Cast[aSide] = aChoice;
    m_news.push_back((acPlayer.empty() ? SpeakerName(aSide) : acPlayer) + (it->IsWorld ? " picks side " + std::to_string(aChoice) + " for " + CalledOf(aSide).Name : std::string(aChoice ? " votes for" : " votes against") + " the treaty of " + CalledOf(it->By).Name));
    return true;
}

// Those who fear or like the others want it, those who have a score to settle or see an easy war don't
double War::WantsTreaty(uint8_t aSide, const Poll& acPoll) const noexcept
{
    double feels = 0., most = 0.;
    bool hasGrudge = false, isWar = false;
    for (const uint8_t other : acPoll.With)
    {
        if (other == aSide)
            continue;
        feels += GetFeelings(aSide, other) / static_cast<double>(acPoll.With.size() - 1);
        most = std::max(most, PowerOf(other) / std::max(PowerOf(aSide), 1.));
        const auto cGrudge = m_grudges.find({aSide, other});
        hasGrudge |= cGrudge != m_grudges.end();
        isWar |= Shares(aSide, other, false) != nullptr;
    }
    double chance = 0.45 + feels / 150. + 0.4 * DespairOf(aSide) + (most > 2. ? 0.2 : most < 0.5 ? -0.15 : 0.) - (hasGrudge ? 0.2 : 0.) - acPoll.Days * 0.015;
    if (BattleSide::All()[aSide].IsPeaceful || BattleSide::All()[aSide].Decides)
        chance += 0.3;
    if (isWar && DespairOf(aSide) < 0.3)
        chance -= 0.2; // it goes well enough
    chance = std::clamp(chance, 0.02, 0.97);
    for (const uint8_t other : acPoll.With)
        chance *= other == aSide ? 1. : Relents(aSide, other);
    return chance;
}

// With friends, against whom they hate, never against somebody they have a treaty with, and rather where fewer stand
uint8_t War::PicksCamp(uint8_t aSide, const Poll& acPoll) noexcept
{
    if (aSide == acPoll.By)
        return 1;
    std::array<double, 4> power{}, likes{};
    std::array<uint32_t, 4> count{};
    double all = 0.;
    for (const auto& [who, camp] : acPoll.Cast)
    {
        if (who == aSide || camp >= power.size())
            continue;
        const Relation cIs = BondBetween(aSide, who).Is;
        double like = GetFeelings(aSide, who) / 100. + (cIs == Relation::kAlly ? 0.8 : cIs == Relation::kEnemy ? -0.6 : 0.);
        like += HasSworn(aSide, who) ? 0.5 : 0.;
        like += IsSubdued(aSide, who) ? 2. : 0.;
        like -= AreArchFoes(aSide, who) ? 1.5 : 0.;
        likes[camp] += like;
        power[camp] += PowerOf(who);
        ++count[camp];
        all += PowerOf(who);
    }
    double best = -1e9;
    uint8_t pick = 1;
    for (uint8_t camp = 1; camp <= acPoll.Camps; ++camp)
    {
        // An empty side is one more way, for whoever likes none of the others
        const double cIs = (count[camp] ? likes[camp] / count[camp] : 0.1) + 0.7 * (1. / acPoll.Camps - (all > 0. ? power[camp] / all : 0.)) + std::uniform_real_distribution<double>(-0.15, 0.15)(m_random);
        if (cIs > best)
            best = cIs, pick = camp;
    }
    return pick;
}

void War::WatchPolls(double aSeconds) noexcept
{
    std::string why;
    for (size_t i = 0; i < m_polls.size(); ++i)
    {
        if (m_polls[i].IsOver)
            continue;
        m_polls[i].Seconds -= aSeconds;
        const std::vector<uint8_t> cWith = m_polls[i].With;
        for (const uint8_t who : cWith)
        {
            Poll& poll = m_polls[i];
            if (poll.Cast.count(who) || (poll.Thinks[who] -= aSeconds) > 0.)
                continue;
            // Players have until the end. For a world war their second in command picks then, a treaty nobody answered is no
            if (IsLedByPlayer(who) && (poll.Seconds > 0. || !poll.IsWorld))
                continue;
            const uint8_t cChoice = poll.IsWorld ? PicksCamp(who, poll) : std::uniform_real_distribution<double>(0., 1.)(m_random) < WantsTreaty(who, poll) ? 1 : 0;
            CastVote(poll.Id, who, cChoice, {}, why);
        }
        if (m_polls[i].Seconds <= 0. || m_polls[i].Cast.size() >= m_polls[i].With.size())
            ClosePoll(i);
    }
}

void War::ClosePoll(size_t aIndex) noexcept
{
    Poll& poll = m_polls[aIndex];
    poll.IsOver = true;
    poll.Seconds = 0.;
    poll.OverAt = m_hours;
    std::erase_if(poll.Cast, [&](const auto& acVote) { return IsBeaten(acVote.first); });
    if (poll.IsWorld)
        return BeginWorldWar(aIndex);
    Treaty treaty{};
    for (const auto& [who, choice] : poll.Cast)
    {
        if (choice == 1)
            treaty.Sides.insert(who);
    }
    // Nobody is bound by what the others want
    poll.Passed = treaty.Sides.size() >= 2 && treaty.Sides.size() * 2 > poll.With.size() && treaty.Sides.count(poll.By);
    const std::string cCount = std::to_string(treaty.Sides.size()) + " of " + std::to_string(poll.With.size()) + " voted for it";
    if (!poll.Passed)
    {
        poll.How = "no treaty, only " + cCount;
        m_news.push_back("the treaty of " + CalledOf(poll.By).Name + " failed, " + cCount);
        return;
    }
    treaty.Until = m_hours + poll.Days * kDay;
    std::string names;
    for (const uint8_t who : treaty.Sides)
        names += (names.empty() ? "" : who == *treaty.Sides.rbegin() ? " and " : ", ") + CalledOf(who).Name;
    poll.How = "a treaty for " + std::to_string(poll.Days) + (poll.Days == 1 ? " day" : " days") + " between " + names;
    m_news.push_back("TREATY: peace between " + names + " for " + std::to_string(poll.Days) + (poll.Days == 1 ? " day, " : " days, ") + cCount);
    m_treaties.push_back(treaty);
    const std::set<uint8_t> cSides = treaty.Sides;
    for (const uint8_t one : cSides)
    {
        for (const uint8_t other : cSides)
        {
            if (one >= other)
                continue;
            m_grudges.erase({one, other});
            m_grudges.erase({other, one});
            CallBack(one, other);
            Regard(one, other, 5., "they signed a treaty");
        }
    }
}

// ---- When everybody has picked --------------------------------------------------------------------------------------------------------

void War::BeginWorldWar(size_t aIndex) noexcept
{
    std::array<std::vector<uint8_t>, 3> camps;
    for (const auto& [who, choice] : m_polls[aIndex].Cast)
    {
        if (choice >= 1 && choice <= camps.size())
            camps[choice - 1].push_back(who);
    }
    // The strongest leads his side
    for (auto& camp : camps)
        std::stable_sort(camp.begin(), camp.end(), [&](uint8_t aA, uint8_t aB) { return PowerOf(aA) > PowerOf(aB); });
    std::vector<size_t> filled;
    for (size_t camp = 0; camp < camps.size(); ++camp)
    {
        if (!camps[camp].empty())
            filled.push_back(camp);
    }
    if (filled.size() < 2)
    {
        m_polls[aIndex].How = "everybody stands on the same side, there is nobody to fight";
        m_news.push_back("no world war: " + m_polls[aIndex].How);
        return;
    }
    // It takes the wars that run now with it
    while (!m_campaigns.empty())
        EndCampaign(m_campaigns.size() - 1, -1, "all of Skyrim goes to war");
    std::string all;
    for (const size_t camp : filled)
    {
        std::string names;
        for (const uint8_t who : camps[camp])
            names += (names.empty() ? "" : who == camps[camp].back() ? " and " : ", ") + CalledOf(who).Name;
        all += (all.empty() ? "" : " against ") + names;
        for (const uint8_t who : camps[camp])
            Wake(who);
    }
    m_polls[aIndex].Passed = true;
    m_polls[aIndex].How = all;
    m_worldAt = m_hours;
    const uint32_t cWorld = ++m_lastCampaign;
    for (size_t a = 0; a < filled.size(); ++a)
    {
        for (size_t b = a + 1; b < filled.size(); ++b)
        {
            const auto &one = camps[filled[a]], &other = camps[filled[b]];
            Campaign campaign{};
            campaign.Id = ++m_lastCampaign;
            campaign.World = cWorld;
            campaign.Lead = {one.front(), other.front()};
            campaign.With[0].insert(one.begin() + 1, one.end());
            campaign.With[1].insert(other.begin() + 1, other.end());
            campaign.Since = campaign.OnSince = campaign.FoughtAt = m_hours;
            campaign.Why = "the Skyrim world war";
            m_campaigns.push_back(campaign);
            // The short truces after a war end with it. A treaty holds, and so does the peace of whoever pays tribute
            for (const uint8_t who : one)
            {
                for (const uint8_t foe : other)
                {
                    if (BondBetween(who, foe).TruceUntil > m_hours)
                        BondOf(who, foe).TruceUntil = m_hours;
                }
            }
        }
    }
    for (Demand& demand : m_demands)
    {
        if (demand.IsCall && demand.Is <= Demand::kWaits)
            CloseDemand(demand, Demand::kLost, "all of Skyrim is at war");
    }
    for (Camp& camp : m_camps)
        camp.FrontUntil = m_hours;
    m_news.push_back("THE SKYRIM WORLD WAR: " + all + ". They gather their men, then it begins");
}

// True when it was the end of it, for every side at once
bool War::WatchWorldWar() noexcept
{
    const auto it = std::find_if(m_campaigns.begin(), m_campaigns.end(), [](const Campaign& acCampaign) { return acCampaign.World != 0; });
    if (it == m_campaigns.end() || !it->IsOn)
        return false;
    const uint32_t cWorld = it->World;
    double fought = 0., since = m_hours;
    std::map<uint8_t, int> won; // the leader of a side, and places more than they lost
    std::map<uint8_t, std::set<uint8_t>> with;
    for (const Campaign& campaign : m_campaigns)
    {
        if (campaign.World != cWorld)
            continue;
        fought = std::max(fought, campaign.FoughtAt);
        since = std::min(since, campaign.OnSince);
        for (size_t camp = 0; camp < 2; ++camp)
        {
            won[campaign.Lead[camp]] += static_cast<int>(campaign.Taken[camp]) - static_cast<int>(campaign.Taken[1 - camp]);
            with[campaign.Lead[camp]] = campaign.With[camp];
        }
    }
    if (m_hours - since < kWorldLasts && m_hours - fought < kWorldIdle)
        return false;
    const bool cIsSiege = std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) {
        return acArmy.Why == Purpose::kAttack && acArmy.Is == State::kSiege && std::any_of(m_campaigns.begin(), m_campaigns.end(), [&](const Campaign& acOne) { return acOne.World == cWorld && CampIn(acOne, acArmy.For); });
    });
    if (cIsSiege && m_hours - since < kWorldLasts + kLastFights) // nobody sets out any more, the last fights are fought to their end
    {
        for (Campaign& campaign : m_campaigns)
            campaign.IsOver = campaign.IsOver || campaign.World == cWorld;
        return false;
    }
    const auto cBest = std::max_element(won.begin(), won.end(), [](const auto& acA, const auto& acB) { return acA.second < acB.second; });
    const bool cIsEven = std::count_if(won.begin(), won.end(), [&](const auto& acOne) { return acOne.second == cBest->second; }) > 1;
    const uint8_t cWinner = cBest->first;
    std::string names = CalledOf(cWinner).Name;
    for (const uint8_t who : with[cWinner])
        names += (who == *with[cWinner].rbegin() ? " and " : ", ") + CalledOf(who).Name;
    m_news.push_back("THE SKYRIM WORLD WAR IS OVER: " + (cIsEven ? std::string("nobody has won it") : names + " have won it, " + std::to_string(cBest->second) + (cBest->second == 1 ? " place" : " places") + " more than they lost") + ". All of Skyrim has peace for " + std::to_string(std::lround(kWorldTruce / kDay)) + " days");
    std::set<uint8_t> all;
    for (size_t i = m_campaigns.size(); i-- > 0;)
    {
        if (m_campaigns[i].World != cWorld)
            continue;
        for (size_t camp = 0; camp < 2; ++camp)
        {
            all.insert(m_campaigns[i].Lead[camp]);
            all.insert(m_campaigns[i].With[camp].begin(), m_campaigns[i].With[camp].end());
        }
        const int cHalf = cIsEven ? -1 : m_campaigns[i].Lead[0] == cWinner ? 0 : m_campaigns[i].Lead[1] == cWinner ? 1 : -1;
        EndCampaign(i, cHalf, "the world war is over");
    }
    for (const uint8_t one : all)
    {
        for (const uint8_t other : all)
        {
            if (one < other && BondBetween(one, other).Is != Relation::kAlly)
                BondOf(one, other).TruceUntil = std::max(BondBetween(one, other).TruceUntil, m_hours + kWorldTruce);
        }
    }
    m_worldAt = m_hours;
    m_quietUntil = std::max(m_quietUntil, m_hours + kWorldTruce);
    return true;
}

void War::WellSaid(std::string& aText) noexcept
{
    constexpr std::string_view kMen = "Whiterun's men";
    for (size_t at = aText.find(kMen); at != std::string::npos; at = aText.find(kMen, at + kMen.size()))
    {
        if (at < 2 || aText[at - 1] != ' ' || aText[at - 2] < '0' || aText[at - 2] > '9')
            continue;
        aText.insert(at, "of ");
        at += 3;
    }
}

// ---- What leaders of the game call for ------------------------------------------------------------------------------------------------

void War::ThinkOfVotes() noexcept
{
    std::erase_if(m_polls, [&](const Poll& acPoll) { return acPoll.IsOver && m_hours - acPoll.OverAt > kResultStays; });
    std::erase_if(m_treaties, [&](const Treaty& acTreaty) { return acTreaty.Until <= m_hours; });
    if (IsWorldWar() || std::any_of(m_polls.begin(), m_polls.end(), [](const Poll& acPoll) { return !acPoll.IsOver; }))
        return;
    const auto cDice = [&] { return std::uniform_real_distribution<double>(0., 1.)(m_random); };
    const auto cCalls = [&](uint8_t aSide) { return m_camps[aSide].IsAwake && !IsBeaten(aSide) && !IsLedByPlayer(aSide) && !BattleSide::All()[aSide].Decides; };
    std::string why;
    const auto cFirst = static_cast<uint8_t>(m_random() % m_camps.size());
    for (size_t i = 0; i < m_camps.size(); ++i)
    {
        const auto cSide = static_cast<uint8_t>((cFirst + i) % m_camps.size());
        if (!cCalls(cSide))
            continue;
        // Whoever has it hard, or has seen enough war for now, wants peace with those he can reach
        const double cDespair = DespairOf(cSide);
        if (cDice() < kCallsTreaty * (0.3 + 2. * cDespair))
        {
            std::vector<std::pair<double, uint8_t>> others;
            for (uint8_t other = 0; other < m_camps.size(); ++other)
            {
                if (other != cSide && !IsBeaten(other) && m_camps[other].IsAwake && TreatyWith(cSide, other) <= 0. && !m_grudges.count({cSide, other}) && !IsSubdued(cSide, other))
                    others.emplace_back(PowerOf(other) * (GetRelation(cSide, other) == Relation::kEnemy ? 2. : 1.), other);
            }
            std::sort(others.rbegin(), others.rend());
            std::vector<uint8_t> with;
            const size_t cMany = 1 + m_random() % 4;
            for (size_t k = 0; k < others.size() && k < cMany; ++k)
            {
                // Nobody asks both of them to the same table, that never comes to anything
                if (const uint8_t cWho = others[k].second; Relents(cSide, cWho) > 0.2 && std::none_of(with.begin(), with.end(), [&](uint8_t aIn) { return AreArchFoes(aIn, cWho); }))
                    with.push_back(cWho);
            }
            if (!with.empty() && ProposeTreaty(cSide, with, static_cast<uint32_t>(2 + m_random() % 6), {}, why))
                return;
        }
    }
    // Somebody who has a strong enemy and wouldn't stand alone against him
    if (m_campaigns.empty() && MayCallWorldWar(cFirst, why) && cDice() < kCallsWorld)
    {
        for (size_t i = 0; i < m_camps.size(); ++i)
        {
            const auto cSide = static_cast<uint8_t>((cFirst + i) % m_camps.size());
            if (!cCalls(cSide) || BattleSide::All()[cSide].IsPeaceful)
                continue;
            for (uint8_t other = 0; other < m_camps.size(); ++other)
            {
                if (other != cSide && !IsBeaten(other) && BondBetween(cSide, other).Is == Relation::kEnemy && PowerOf(other) >= PowerOf(cSide) && CallWorldWar(cSide, m_random() % 3 ? 2 : 3, {}, why))
                    return;
            }
        }
    }
}

// ---- The saved world ------------------------------------------------------------------------------------------------------------------

std::string War::WriteVotes() const noexcept
{
    const auto& sides = BattleSide::All();
    const auto cNumber = [](double aValue) { return std::to_string(std::llround(aValue * 100.) / 100.); };
    std::string text = "world " + cNumber(m_worldAt) + " " + std::to_string(m_lastPoll) + "\n";
    for (const Poll& poll : m_polls)
    {
        text += "poll " + std::to_string(poll.Id) + (poll.IsWorld ? " 1 " : " 0 ") + sides[poll.By].cpKey + " " + std::to_string(poll.Days) + " " + std::to_string(poll.Camps) + " " + cNumber(poll.Seconds) + (poll.IsOver ? " 1" : " 0") + (poll.Passed ? " 1 " : " 0 ") + cNumber(poll.OverAt) + " " + poll.How + "\n";
        for (const uint8_t who : poll.With)
        {
            const auto cVote = poll.Cast.find(who);
            text += "vote " + std::to_string(poll.Id) + " " + sides[who].cpKey + " " + (cVote == poll.Cast.end() ? std::string("-") : std::to_string(cVote->second)) + "\n";
        }
    }
    for (const Treaty& treaty : m_treaties)
    {
        text += "treaty " + cNumber(treaty.Until);
        for (const uint8_t who : treaty.Sides)
            text += std::string(" ") + sides[who].cpKey;
        text += "\n";
    }
    for (const auto& [side, at] : m_proposedAt)
        text += m_hours - at < kAsksAgain ? std::string("proposed ") + sides[side].cpKey + " " + cNumber(at) + "\n" : std::string();
    return text;
}

bool War::ReadVotes(const std::vector<std::string>& acWords) noexcept
{
    const auto& word = acWords;
    const auto cNumber = [&](size_t aAt) { return aAt < word.size() ? std::clamp(Clean(std::strtod(word[aAt].c_str(), nullptr)), -1e9, 1e9) : 0.; };
    const auto cCount = [&](size_t aAt) { return static_cast<uint32_t>(std::clamp(cNumber(aAt), 0., 4e8)); };
    const auto cSide = [&](size_t aAt) { return aAt < word.size() ? BattleSide::Find(word[aAt]) : BattleSide::All().size(); };
    const size_t cNone = BattleSide::All().size();
    if (word.empty())
        return false;
    if (word[0] == "world")
    {
        m_worldAt = cNumber(1);
        m_lastPoll = std::max(m_lastPoll, cCount(2));
    }
    else if (word[0] == "poll")
    {
        if (cSide(3) >= cNone || word.size() < 10)
            return true;
        Poll poll{};
        poll.Id = cCount(1);
        poll.IsWorld = word[2] == "1";
        poll.By = static_cast<uint8_t>(cSide(3));
        poll.Days = std::clamp(cCount(4), 0u, kMostDays);
        poll.Camps = static_cast<uint8_t>(poll.IsWorld ? std::clamp(cCount(5), 2u, 3u) : 0u);
        poll.Seconds = std::clamp(cNumber(6), 0., kVoteFor);
        poll.IsOver = word[7] == "1";
        poll.Passed = word[8] == "1";
        poll.OverAt = std::min(cNumber(9), 1e9);
        for (size_t i = 10; i < word.size(); ++i)
            poll.How += (poll.How.empty() ? "" : " ") + word[i];
        m_lastPoll = std::max(m_lastPoll, poll.Id);
        m_polls.push_back(std::move(poll));
    }
    else if (word[0] == "vote")
    {
        const auto it = std::find_if(m_polls.begin(), m_polls.end(), [&](const Poll& acPoll) { return acPoll.Id == cCount(1); });
        if (it == m_polls.end() || cSide(2) >= cNone || word.size() < 4 || std::find(it->With.begin(), it->With.end(), cSide(2)) != it->With.end())
            return true;
        const auto cWho = static_cast<uint8_t>(cSide(2));
        it->With.push_back(cWho);
        it->Thinks[cWho] = std::uniform_real_distribution<double>(kThinksLeast, kThinksMost)(m_random);
        if (const uint32_t cChoice = cCount(3); word[3] != "-" && (it->IsWorld ? cChoice >= 1 && cChoice <= it->Camps : cChoice <= 1))
            it->Cast[cWho] = static_cast<uint8_t>(cChoice);
    }
    else if (word[0] == "treaty")
    {
        Treaty treaty{cNumber(1), {}};
        for (size_t i = 2; i < word.size(); ++i)
        {
            if (cSide(i) < cNone)
                treaty.Sides.insert(static_cast<uint8_t>(cSide(i)));
        }
        if (treaty.Sides.size() > 1)
            m_treaties.push_back(std::move(treaty));
    }
    else if (word[0] == "proposed")
    {
        if (cSide(1) < cNone)
            m_proposedAt[static_cast<uint8_t>(cSide(1))] = cNumber(2);
    }
    else
        return false;
    return true;
}

// ---- The server window: what leaders do at the table, to try it out ---------------------------------------------------------------------
// tribute <side> <side> <percent>, tax <side> <side> <percent>, gold <side> <side> <gold>, treaty <side> <side> [...] <days>,
// worldwar <side> <2 or 3>, vote <number> <side> <choice>, answer <number> <yes or no>, talks [side]

std::vector<std::string> War::Talk(const std::string& acWish, const std::vector<std::string>& acWords) noexcept
{
    const auto& sides = BattleSide::All();
    std::vector<uint8_t> who;
    std::vector<uint32_t> numbers;
    bool isYes = false;
    for (const std::string& word : acWords)
    {
        isYes |= word == "yes";
        if (const size_t cSide = BattleSide::Find(word); cSide < sides.size())
            who.push_back(static_cast<uint8_t>(cSide));
        else if (!word.empty() && word.size() < 8 && std::all_of(word.begin(), word.end(), [](char aLetter) { return aLetter >= '0' && aLetter <= '9'; }))
            numbers.push_back(static_cast<uint32_t>(std::strtoul(word.c_str(), nullptr, 10)));
    }
    const uint32_t cNumber = numbers.empty() ? 0 : numbers.back();
    const auto cPercent = static_cast<uint8_t>(std::min(cNumber, 100u));
    std::string why;
    const auto cSays = [&](uint32_t aDone) { return std::vector<std::string>{aDone ? "done, number " + std::to_string(aDone) : "no: " + why}; };
    if (acWish == "tribute" && who.size() > 1)
        return cSays(DemandTribute(who[0], who[1], cPercent, {}, why));
    if (acWish == "tax" && who.size() > 1)
        return cSays(PayTax(who[0], who[1], cPercent, {}, why));
    if (acWish == "gold" && who.size() > 1)
        return cSays(SendGold(who[0], who[1], cNumber, {}, why));
    if (acWish == "treaty" && who.size() > 1)
        return cSays(ProposeTreaty(who[0], std::vector<uint8_t>(who.begin() + 1, who.end()), cNumber, {}, why));
    if (acWish == "worldwar" && !who.empty())
        return cSays(CallWorldWar(who[0], static_cast<uint8_t>(std::min(cNumber, 9u)), {}, why));
    if (acWish == "vote" && !who.empty() && numbers.size() > 1)
        return cSays(CastVote(numbers[0], who[0], static_cast<uint8_t>(std::min(numbers[1], 9u)), {}, why));
    if (acWish == "together" && !who.empty()) // /battle together <side> <place>, those without a city go for it
    {
        for (size_t town = 0; town < BattleRoad::kPlaces; ++town)
        {
            const auto cOwner = HolderOf(town);
            const bool cIsIt = std::any_of(acWords.begin(), acWords.end(), [&](const std::string& acWord) { return FindPlace(acWord) == town && BattleSide::Find(acWord) >= sides.size(); });
            if (cIsIt && cOwner && *cOwner != who[0])
                return BeginCampaign(who[0], *cOwner, std::string("those without a city go for ") + NameOf(town) + " together", false, town) ? std::vector<std::string>{"done"} : std::vector<std::string>{"no: they stand together or have a treaty"};
        }
        return {"no: which place?"};
    }
    if (acWish == "answer" && !numbers.empty())
        return cSays(AnswerDemand(numbers[0], isYes, {}, why));
    if (acWish != "talks")
        return {"who, and how much?"};
    // Everything that runs between them
    constexpr const char* kStates[] = {"rides", "waits", "yes", "no", "lost"};
    std::vector<std::string> lines;
    const auto cIsAsked = [&](uint8_t aOne, uint8_t aOther) { return who.empty() || aOne == who[0] || aOther == who[0]; };
    for (const Demand& demand : m_demands)
    {
        if (cIsAsked(demand.From, demand.To))
            lines.push_back(std::string(demand.IsCall ? "call " : demand.IsOffer ? "offer " : "demand ") + std::to_string(demand.Id) + ": " + sides[demand.From].cpKey + " to " + sides[demand.To].cpKey + ", " +
                            (demand.IsCall ? std::to_string(std::lround(demand.Gold)) + " gold" : std::to_string(demand.Percent) + " percent") + ", " + kStates[std::min<size_t>(demand.Is, 4)] + ", " + std::to_string(std::lround(demand.Seconds)) + " s, " + demand.Answer);
    }
    for (uint8_t one = 0; one < sides.size(); ++one)
    {
        for (uint8_t other = 0; other < sides.size(); ++other)
        {
            if (const uint8_t cPart = one != other && cIsAsked(one, other) ? PartOf(one, other) : uint8_t{})
                lines.push_back(std::string(sides[one].cpKey) + " pays " + sides[other].cpKey + " " + std::to_string(cPart) + " percent");
            if (one < other && cIsAsked(one, other) && PactFor(one, other) > 0.)
                lines.push_back(std::string("pact ") + sides[one].cpKey + " and " + sides[other].cpKey + ", " + std::to_string(std::lround(PactFor(one, other))) + " hours");
            if (one < other && cIsAsked(one, other) && TreatyWith(one, other) > 0.)
                lines.push_back(std::string("treaty ") + sides[one].cpKey + " and " + sides[other].cpKey + ", " + std::to_string(std::lround(TreatyWith(one, other))) + " hours");
        }
    }
    for (const Poll& poll : m_polls)
    {
        std::string votes;
        for (const uint8_t side : poll.With)
        {
            const auto cVote = poll.Cast.find(side);
            votes += std::string(" ") + sides[side].cpKey + ":" + (cVote == poll.Cast.end() ? std::string("-") : std::to_string(cVote->second));
        }
        lines.push_back(std::string("vote ") + std::to_string(poll.Id) + (poll.IsWorld ? " world war of " : " treaty of ") + sides[poll.By].cpKey + (poll.IsOver ? ", over: " + poll.How : ", " + std::to_string(std::lround(poll.Seconds)) + " s left") + "," + votes);
    }
    for (const Campaign& campaign : m_campaigns)
    {
        if (cIsAsked(campaign.Lead[0], campaign.Lead[1]))
            lines.push_back(std::string("war of ") + sides[campaign.Lead[0]].cpKey + " against " + sides[campaign.Lead[1]].cpKey + (campaign.IsOn ? ", fighting, " : ", gathering, ") + campaign.Why);
    }
    lines.push_back("quiet for " + std::to_string(std::lround(QuietFor())) + " hours, " + std::to_string(std::lround(WorldWarGold())) + " gold for a hundred troops");
    return lines;
}
