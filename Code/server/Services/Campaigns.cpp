#include "War.h"

#include <algorithm>
#include <cmath>
#include <set>

// 30/12 11:23: "I don't want the war going 24/7. I want a war to happen, and other factions to be requested to join in to support in
// defense or attack by whoever's courier it is." So enemies leave each other alone until one of them begins a war. Then both leaders send
// their couriers out, and whoever is asked decides for himself: he attacks with one, defends the other, or keeps out of it. A courier who
// is stopped on the road never arrives, and they never hear of it. After the war there is a truce, and quiet for a while. A leader only
// begins one when no other war is on; players begin one whenever they like, by attacking.
namespace
{
constexpr double kGathersLeast = 5., kGathersMost = 11.; // hours until they set out: as long as couriers are on the way, not longer than this
constexpr double kAnswersIn = 8.;                        // hours a player has to answer a courier
constexpr double kTruceAfter = 96.;                      // hours between those who fought
constexpr double kTruceBand = 24.;                       // the same after those without a city went for a town together: they still need land
constexpr double kNobodyMarched = 16.;                   // hours without a single attack, then it's over
constexpr double kOver = 12.;                            // hours, longer nobody waits for the last fight to end
constexpr double kGrudge = 240.;                         // hours
constexpr double kSparks = 0.2;                          // how often in an hour somebody thinks of war when it has been quiet long enough
constexpr double kSeesChance = 0.35;                     // the best place of theirs must look that good with everybody who might come
constexpr double kPaysPart = 0.25;                       // of the chest, for each of those who are no friends
constexpr size_t kAsksFriends = 4, kAsksOthers = 2;      // how many couriers leave
constexpr double kReach = 7200.;                         // seconds on foot
constexpr uint32_t kFewestAhead = 8;
constexpr double kFarAway = 2400.;                       // seconds on foot, nobody begins a war for a place further away than his armies go
constexpr double kGuard = 6., kArmsWay = 2100., kCalledLeast = 5.;  // men who stay at a small place, seconds on foot to where the others gather, and nobody walks there with fewer
constexpr double kArmyLeast = 90., kArmyMost = 160.;               // free men without whom nobody with a city begins a war, and as many as gather at one place
constexpr size_t kSpared = 2;                            // places
constexpr double kArchDraws = 10., kArchTruce = 24., kArchHurries = 0.45; // how much rather the vampires go for the covenant, hours of truce between the two, and how much of the quiet time they skip

} // namespace

std::optional<size_t> War::CampIn(const Campaign& acCampaign, uint8_t aSide) noexcept
{
    for (size_t camp = 0; camp < 2; ++camp)
    {
        if (acCampaign.Lead[camp] == aSide || acCampaign.With[camp].count(aSide))
            return camp;
    }
    return std::nullopt;
}

// The war in which these two are, on the same half or on the other one
const War::Campaign* War::Shares(uint8_t aOne, uint8_t aOther, bool aIsTogether) const noexcept
{
    for (const Campaign& campaign : m_campaigns)
    {
        const auto cOne = CampIn(campaign, aOne), cOther = CampIn(campaign, aOther);
        if (cOne && cOther && (*cOne == *cOther) == aIsTogether)
            return &campaign;
    }
    return nullptr;
}

bool War::IsInCampaign(uint8_t aSide) const noexcept
{
    return std::any_of(m_campaigns.begin(), m_campaigns.end(), [&](const Campaign& acCampaign) { return CampIn(acCampaign, aSide).has_value(); });
}

std::optional<uint8_t> War::CauseOf(uint8_t aOne, uint8_t aOther) const noexcept
{
    if (m_campaigns.empty() || aOne == aOther)
        return std::nullopt;
    const Campaign* pCampaign = Shares(aOne, aOther, true);
    return pCampaign ? std::optional(pCampaign->Lead[1 - *CampIn(*pCampaign, aOne)]) : std::nullopt;
}

bool War::HasSworn(uint8_t aOne, uint8_t aOther) const noexcept
{
    return aOne != aOther && (BondBetween(aOne, aOther).TruceUntil > m_hours || IsSubdued(aOne, aOther) || TreatyWith(aOne, aOther) > 0. || PactFor(aOne, aOther) > 0.);
}

// No war between them, or not yet: they keep to their own land
bool War::IsCalm(uint8_t aOne, uint8_t aOther) const noexcept
{
    if (!m_rules.Diplomacy || aOne == aOther || (AreArchFoes(aOne, aOther) && GetRelation(aOne, aOther) == Relation::kEnemy))
        return false;
    const Campaign* pCampaign = Shares(aOne, aOther, false);
    return !pCampaign || !pCampaign->IsOn;
}

bool War::GoesAlong(uint8_t aWho, uint8_t aWith, uint8_t aAgainst) const noexcept
{
    if (HasTruce(aWho, aAgainst) || GetRelation(aWho, aAgainst) == Relation::kAlly)
        return false;
    if (m_rules.Diplomacy)
        return Shares(aWho, aWith, true) && Shares(aWho, aAgainst, false);
    return GetRelation(aWho, aWith) == Relation::kAlly && GetRelation(aWho, aAgainst) == Relation::kEnemy;
}

// Whether a leader may send out an attack of his own now. Everything together is a few big attacks and not many small ones
bool War::MaySetOut(uint8_t aSide) noexcept
{
    if (!m_rules.Diplomacy)
        return true;
    for (const Campaign& campaign : m_campaigns)
    {
        const auto cCamp = CampIn(campaign, aSide);
        if (!campaign.IsOn || campaign.IsOver || !cCamp)
            continue;
        // How many places he goes for is up to him: his men, his money and what he sees decide it (Raid, Launch).
        // Whoever only came along leaves it to the one whose war it is, half of the time
        if (campaign.World || campaign.Lead[*cCamp] == aSide || std::uniform_real_distribution<double>(0., 1.)(m_random) < 0.5)
            return true;
    }
    return false;
}

// Whoever only came along and has hardly any land isn't driven out of it: the war is with the one who began it or was attacked
bool War::IsSpared(uint8_t aSide, uint8_t aOther) const noexcept
{
    const Campaign* pCampaign = m_rules.Diplomacy ? Shares(aSide, aOther, false) : nullptr;
    // Those who have no city and went for a town together aren't driven out of the only home they have either
    const bool cIsBand = pCampaign && pCampaign->Town < BattleRoad::kPlaces && pCampaign->Lead[0] == aOther;
    return pCampaign && !m_played.count(aSide) && (cIsBand || pCampaign->Lead[0] != aOther) && pCampaign->Lead[1] != aOther && CountHeld(aOther) <= kSpared;
}

// How good the best place of theirs looks, with those who would likely come along
double War::ChanceAgainst(uint8_t aSide, uint8_t aAgainst) const noexcept
{
    const auto cTime = [&](size_t aFrom, size_t aTo) {
        const BattleRoad* pRoad = aFrom == aTo ? nullptr : BattleRoad::Of(aFrom, aTo);
        return pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9;
    };
    double best = 0.;
    for (size_t goal = 0; goal < BattleRoad::kPlaces; ++goal)
    {
        if (HolderOf(goal) != aAgainst || !IsAttackable(goal))
            continue;
        std::vector<double> men;
        double friends = 0.;
        for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
        {
            const auto cHolder = HolderOf(from);
            if (!cHolder || cTime(from, goal) > (AreArchFoes(aSide, aAgainst) ? 1.5 : 1.) * kFarAway)
                continue;
            if (*cHolder == aSide)
                men.push_back(WhoCanGo(aSide, from));
            else if (BondBetween(aSide, *cHolder).Is == Relation::kAlly && BondBetween(aAgainst, *cHolder).Is != Relation::kAlly)
                friends = std::max(friends, WhoCanGo(*cHolder, from));
        }
        std::sort(men.rbegin(), men.rend());
        double all = friends * 0.6;
        for (size_t i = 0; i < men.size() && i < 3; ++i)
            all += men[i];
        if (!men.empty() && all >= 1.)
            best = std::max(best, Believes(aSide, goal, all));
    }
    return best;
}

// Men a place can give for a war of theirs: a small guard stays, the gate stays manned
double War::SpareAt(size_t aPlace) const noexcept
{
    const double cReady = ReadyAt(aPlace), cGuard = aPlace < m_cities.size() || SizeOf(aPlace) == Size::kCity ? m_rules.Posts.Garrison : kGuard;
    return std::max(0., std::floor(cReady - std::max(cGuard, cReady * m_rules.Posts.Stays)));
}

// An army they could bring together, or there is no point in beginning a war
bool War::CanMuster(uint8_t aSide) noexcept
{
    const size_t cFront = FrontOf(aSide);
    double men = 0., most = 0.;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (HolderOf(place) != aSide)
            continue;
        most = std::max(most, SpareAt(place));
        const BattleRoad* pRoad = place == cFront || cFront >= BattleRoad::kPlaces ? nullptr : BattleRoad::Of(place, cFront);
        if (place == cFront || (pRoad && pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) <= kArmsWay))
            men += SpareAt(place);
    }
    return std::max(men, most) >= (CountCities(aSide) ? kArmyLeast : MusterOf(aSide));
}

// Whoever is in a war calls his men from the places around to where he gathers them, and they come on foot
void War::CallToArms(uint8_t aSide) noexcept
{
    const size_t cFront = IsLedByPlayer(aSide) ? BattleRoad::kPlaces : FrontOf(aSide);
    if (cFront >= BattleRoad::kPlaces || IsThreatened(cFront) || IsHeld(cFront))
        return;
    std::vector<std::pair<double, size_t>> closest;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const BattleRoad* pRoad = place == cFront || HolderOf(place) != aSide || IsThreatened(place) || IsHeld(place) || SpareAt(place) < kCalledLeast ? nullptr : BattleRoad::Of(place, cFront);
        if (const double cSeconds = pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9; cSeconds <= kArmsWay)
            closest.emplace_back(cSeconds, place);
    }
    std::sort(closest.begin(), closest.end());
    double has = ReadyAt(cFront);
    for (const Army& army : m_armies)
        has += army.Side == aSide && army.To == cFront && army.Is == State::kMarch ? army.Sent : 0.;
    uint32_t all = 0, places = 0;
    for (const auto& [_, place] : closest)
    {
        if (has >= kArmyMost)
            break;
        const auto cMen = static_cast<uint32_t>(SpareAt(place));
        Army* pArmy = Send(aSide, Purpose::kHelp, place, cFront, cMen, false);
        if (!pArmy)
            continue;
        pArmy->IsMet = true;
        Spend(aSide, cMen, place);
        m_setOffs.push_back({place, cFront, aSide, pArmy->Id, cMen});
        has += cMen, all += cMen, ++places;
    }
    if (places)
        m_news.push_back(TitleOf(aSide) + " calls his men to war: " + std::to_string(all) + " from " + std::to_string(places) + (places == 1 ? " place" : " places") + " walk to " + NameOf(cFront));
}

const War::Campaign* War::BeginCampaign(uint8_t aSide, uint8_t aAgainst, const std::string& acWhy, bool aIsNow, size_t aTown) noexcept
{
    if (aSide >= m_camps.size() || aAgainst >= m_camps.size() || aSide == aAgainst || Shares(aSide, aAgainst, true) || TreatyWith(aSide, aAgainst) > 0.)
        return nullptr;
    if (const Campaign* pIs = Shares(aSide, aAgainst, false))
    {
        m_campaigns[pIs - m_campaigns.data()].IsOn |= aIsNow;
        return pIs;
    }
    Campaign campaign{};
    campaign.Id = ++m_lastCampaign;
    campaign.Lead = {aSide, aAgainst};
    campaign.Since = m_hours;
    campaign.IsOn = aIsNow;
    campaign.OnSince = m_hours;
    campaign.FoughtAt = m_hours;
    campaign.Wants = static_cast<uint32_t>(std::clamp<size_t>(1 + CountHeld(aAgainst) / 8, 1, 3));
    campaign.Why = acWhy;
    campaign.Town = aTown;
    m_campaigns.push_back(campaign);
    m_pacts.erase(std::minmax(aSide, aAgainst));
    if (BondBetween(aSide, aAgainst).TruceUntil > m_hours)
        BondOf(aSide, aAgainst).TruceUntil = m_hours;
    m_grudges.erase({aSide, aAgainst});
    m_news.push_back("WAR: " + CalledOf(aSide).Name + " against " + CalledOf(aAgainst).Name + (acWhy.empty() ? "" : ", " + acWhy));
    if (GetFeelings(aSide, aAgainst) > -40.)
        SetRelation(aSide, aAgainst, Relation::kEnemy);
    Wake(aSide);
    Wake(aAgainst);
    m_camps[aSide].FrontUntil = m_camps[aAgainst].FrontUntil = m_hours; // the soldiers gather where this war is
    for (size_t camp = 0; camp < 2; ++camp)
        SendCalls(m_campaigns.back().Id, camp);
    return m_campaigns.empty() ? nullptr : &m_campaigns.back();
}

// An army leaves to attack somebody, whoever sent it: then it's war
void War::MakeWar(uint8_t aSide, size_t aPlace) noexcept
{
    const auto cOwner = WhoseIs(aPlace);
    if (!m_rules.Diplomacy || m_isReading || !cOwner || *cOwner == aSide)
        return;
    if (!HasCity(aSide) && SizeOf(aPlace) == Size::kSmall && !m_played.count(aSide))
        return; // a band that takes a farm is no war
    if (m_lost.count({aSide, aPlace}) && SizeOf(aPlace) == Size::kSmall && !m_played.count(aSide))
        return; // and neither is taking it back
    if (Shares(aSide, *cOwner, false) || !Shares(aSide, *cOwner, true))
        BeginCampaign(aSide, *cOwner, std::string("they march on ") + NameOf(aPlace), true, IsLandless(aSide) && SizeOf(aPlace) != Size::kSmall && HasCity(*cOwner) ? aPlace : BattleRoad::kPlaces);
}

// ---- Couriers who ask for help ----------------------------------------------------------------------------------------------------

bool War::MayAsk(const Campaign& acCampaign, size_t aCamp, uint8_t aOther, std::string& aWhyNot) const noexcept
{
    const auto cNo = [&](const char* acpWhy) { return aWhyNot = acpWhy, false; };
    const uint8_t cLead = acCampaign.Lead[aCamp], cFoe = acCampaign.Lead[1 - aCamp];
    if (aOther >= m_camps.size() || IsBeaten(aOther))
        return cNo("nobody is left there who could come");
    if (IsInCampaign(aOther))
        return cNo("they are in a war already");
    if (HasSworn(aOther, cFoe))
        return cNo("they have a truce with your enemy");
    if (BondBetween(aOther, cFoe).Is == Relation::kAlly)
        return cNo("they are friends of your enemy");
    if (std::any_of(m_demands.begin(), m_demands.end(), [&](const Demand& acDemand) { return acDemand.IsCall && acDemand.Is <= Demand::kWaits && acDemand.From == cLead && acDemand.To == aOther; }))
        return cNo("your courier is on the way to them already");
    if (acCampaign.Asked[aCamp].count(aOther))
        return cNo("they gave their answer for this war");
    aWhyNot.clear();
    return true;
}

uint32_t War::SendCall(Campaign& aCampaign, size_t aCamp, uint8_t aOther, double aGold) noexcept
{
    Demand call{};
    call.From = aCampaign.Lead[aCamp];
    call.To = aOther;
    call.IsCall = true;
    call.Against = aCampaign.Lead[1 - aCamp];
    call.ToDefend = aCamp == 1;
    call.Gold = std::floor(aGold);
    aCampaign.Asked[aCamp].insert(aOther);
    m_news.push_back("a courier of " + CalledOf(call.From).Name + " leaves for " + CalledOf(aOther).Name + ": he asks them to " + (call.ToDefend ? "help them against " : "march with them against ") + CalledOf(call.Against).Name + (call.Gold >= 1. ? ", for " + std::to_string(std::lround(call.Gold)) + " gold" : ""));
    return SendEnvoy(call);
}

void War::SendCalls(uint32_t aCampaign, size_t aCamp) noexcept
{
    const auto cFind = [&]() -> Campaign* {
        const auto it = std::find_if(m_campaigns.begin(), m_campaigns.end(), [&](const Campaign& acOne) { return acOne.Id == aCampaign; });
        return it == m_campaigns.end() ? nullptr : &*it;
    };
    Campaign* pCampaign = cFind();
    const uint8_t cLead = pCampaign->Lead[aCamp], cFoe = pCampaign->Lead[1 - aCamp];
    std::string why;
    if (BattleSide::All()[cLead].Decides) // he asks whom he wants himself
    {
        // But when the vampires come for him his people call everybody who hates them, and nobody wants gold for that
        for (uint8_t other = 0; AreArchFoes(cLead, cFoe) && other < m_camps.size(); ++other)
        {
            if ((pCampaign = cFind()) && MayAsk(*pCampaign, aCamp, other, why) && (BondBetween(other, cFoe).Is == Relation::kEnemy || BondBetween(other, cLead).Is == Relation::kAlly))
                SendCall(*pCampaign, aCamp, other, 0.);
        }
        return;
    }
    std::vector<std::pair<double, uint8_t>> friends, others;
    // Those without a city call each other, whatever else is between them, and nobody pays for it: the town goes to whoever does the most
    if (!aCamp && pCampaign->Town < BattleRoad::kPlaces)
    {
        for (const uint8_t other : BandOf(cLead, cFoe, pCampaign->Town))
        {
            if ((pCampaign = cFind()) && MayAsk(*pCampaign, aCamp, other, why))
                SendCall(*pCampaign, aCamp, other, 0.);
        }
        return;
    }
    for (uint8_t other = 0; other < m_camps.size(); ++other)
    {
        if (BattleSide::All()[other].Decides || !MayAsk(*pCampaign, aCamp, other, why))
            continue;
        if (BondBetween(cLead, other).Is == Relation::kAlly)
            friends.emplace_back(PowerOf(other), other);
        else if (const double cLikes = GetFeelings(cLead, other) - GetFeelings(cFoe, other); cLikes > -10. && (!BattleSide::All()[other].IsPeaceful || AreArchFoes(other, cFoe)) && m_camps[other].IsAwake)
            others.emplace_back(cLikes + 20. * std::min(1., PowerOf(other) / std::max(PowerOf(cLead), 1.)), other);
    }
    std::sort(friends.rbegin(), friends.rend());
    std::sort(others.rbegin(), others.rend());
    for (size_t i = 0; i < friends.size() && i < kAsksFriends; ++i)
    {
        if ((pCampaign = cFind()))
            SendCall(*pCampaign, aCamp, friends[i].second, 0.);
    }
    // A player says himself whom else he wants to pay for it
    for (size_t i = 0; i < others.size() && i < kAsksOthers && !IsLedByPlayer(cLead); ++i)
    {
        if ((pCampaign = cFind()))
            SendCall(*pCampaign, aCamp, others[i].second, m_treasury.IsOn() ? m_treasury.Of(cLead).Chest * kPaysPart : 0.);
    }
}

// A player asks one more side, for gold or for nothing
uint32_t War::AskToJoin(uint8_t aSide, uint8_t aOther, double aGold, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    for (Campaign& campaign : m_campaigns)
    {
        const auto cCamp = CampIn(campaign, aSide);
        if (!cCamp || campaign.Lead[*cCamp] != aSide)
            continue;
        const double cGold = std::isfinite(aGold) ? std::max(0., aGold) : 0.;
        if (!MayAsk(campaign, *cCamp, aOther, aWhyNot))
            return 0;
        if (cGold > m_treasury.Of(aSide).Chest)
            return aWhyNot = "the war chest doesn't hold that much", 0;
        if (!acPlayer.empty())
            m_played.insert(aSide);
        return SendCall(campaign, *cCamp, aOther, cGold);
    }
    aWhyNot = "you are in no war of your own";
    return 0;
}

// He stands before their leader and says it himself. A courier who is on the way to them with it already isn't waited for
uint32_t War::AskInPerson(uint8_t aSide, uint8_t aOther, double aGold, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const auto it = std::find_if(m_demands.begin(), m_demands.end(), [&](const Demand& acDemand) { return acDemand.IsCall && acDemand.Is == Demand::kRides && acDemand.From == aSide && acDemand.To == aOther; });
    uint32_t id = 0;
    if (it == m_demands.end())
        id = AskToJoin(aSide, aOther, aGold, acPlayer, aWhyNot);
    else
    {
        if (std::isfinite(aGold) && aGold > it->Gold)
        {
            if (aGold > m_treasury.Of(aSide).Chest)
                return aWhyNot = "the war chest doesn't hold that much", 0;
            it->Gold = std::floor(aGold);
        }
        aWhyNot.clear();
        id = it->Id;
    }
    if (id)
        StaysHome(id);
    return id;
}

// By plain rules: friendship, gold, whom they hate more, and whether the other one is a danger for them too
double War::JoinChance(const Demand& acCall) const noexcept
{
    const uint8_t cWho = acCall.To, cLead = acCall.From, cFoe = acCall.Against;
    if (!acCall.ToDefend && IsLandless(cWho) && std::any_of(m_campaigns.begin(), m_campaigns.end(), [&](const Campaign& acOne) { return acOne.Town < BattleRoad::kPlaces && acOne.Lead[0] == cLead && acOne.Lead[1] == cFoe; }))
        return std::clamp(0.75 + (GetFeelings(cWho, cLead) - GetFeelings(cWho, cFoe)) / 400. - (DespairOf(cWho) > 0.8 ? 0.15 : 0.), 0.4, 0.95); // none of them has a city, alone they'd never get one
    const Relation cIs = BondBetween(cWho, cLead).Is;
    double chance = cIs == Relation::kAlly ? 0.65 : cIs == Relation::kNeutral ? 0.12 : -0.05;
    chance += (GetFeelings(cWho, cLead) - GetFeelings(cWho, cFoe)) / 250.;
    chance += acCall.ToDefend ? 0.12 : 0.;
    chance += cIs == Relation::kAlly ? 0. : std::min(0.35, acCall.Gold / (std::max(m_treasury.PriceOf(cWho), 1.) * 25.));
    if (BondBetween(cWho, cFoe).Is == Relation::kEnemy)
        chance += PowerOf(cFoe) > 2. * PowerOf(cWho) ? 0.3 : 0.15; // alone they could never do it, and who is next?
    if (DespairOf(cWho) > 0.8 && !acCall.ToDefend)
        chance -= 0.2; // they need everybody at home
    if (AreArchFoes(cWho, cLead))
        return cIs == Relation::kAlly ? 0.4 : 0.5 * Relents(cWho, cLead);
    if (AreArchFoes(cWho, cFoe))
        chance += 0.35; // for that they need no gold
    if (cIs == Relation::kEnemy && GetFeelings(cWho, cFoe) > GetFeelings(cWho, cLead) - 5.)
        chance = 0.; // enemies help only against somebody they hate more
    return std::clamp(chance, 0., 0.95);
}

void War::SettleCall(Demand& aCall, bool aIsYes, const std::string& acWho) noexcept
{
    const uint8_t cWho = aCall.To, cLead = aCall.From, cFoe = aCall.Against;
    const auto it = std::find_if(m_campaigns.begin(), m_campaigns.end(), [&](const Campaign& acOne) { return !acOne.IsOver && acOne.Lead[aCall.ToDefend ? 1 : 0] == cLead && acOne.Lead[aCall.ToDefend ? 0 : 1] == cFoe; });
    if (it == m_campaigns.end())
        return CloseDemand(aCall, Demand::kLost, "the war is over already");
    if (aIsYes && (IsBeaten(cWho) || IsInCampaign(cWho) || HasSworn(cWho, cFoe)))
        return CloseDemand(aCall, Demand::kNo, "they can't come now");
    if (!aIsYes)
    {
        CloseDemand(aCall, Demand::kNo, "they keep out of it");
        m_news.push_back(acWho + " says no to " + CalledOf(cLead).Name + ", they keep out of this war");
        if (BondBetween(cWho, cLead).Is == Relation::kAlly)
            Regard(cWho, cLead, -8., CalledOf(cWho).Name + " didn't come when they were called");
        return;
    }
    const size_t cCamp = aCall.ToDefend ? 1 : 0;
    it->With[cCamp].insert(cWho);
    if (!cCamp && it->Town < BattleRoad::kPlaces)
    {
        std::set<uint8_t> all = it->With[0];
        all.insert(cLead);
        std::erase_if(all, [&](uint8_t aWho) { return !IsLandless(aWho); });
        MakePact(all);
    }
    const bool cIsPaid = aCall.Gold >= 1. && Give(cLead, cWho, std::min(aCall.Gold, std::floor(m_treasury.Of(cLead).Chest)));
    CloseDemand(aCall, Demand::kYes, aCall.ToDefend ? "they help to defend" : "they march with you");
    m_news.push_back(acWho + " says yes to " + CalledOf(cLead).Name + ": " + CalledOf(cWho).Name + (aCall.ToDefend ? " will help them against " : " will march with them against ") + CalledOf(cFoe).Name + (cIsPaid ? ", for " + std::to_string(std::lround(aCall.Gold)) + " gold" : ""));
    Regard(cWho, cLead, cIsPaid ? 5. : 8., CalledOf(cWho).Name + " answered their call against " + CalledOf(cFoe).Name);
    Regard(cWho, cFoe, -10., CalledOf(cWho).Name + " joined the war against " + CalledOf(cFoe).Name);
    Wake(cWho);
    CallBack(cWho, cLead);
    if (aCall.ToDefend && !IsLedByPlayer(cWho))
        SendAhead(cWho, cLead, cFoe);
}

// Whoever helps to defend doesn't wait for the bell: some of them walk to the place that the enemy is closest to, and stay there
void War::SendAhead(uint8_t aSide, uint8_t aTo, uint8_t aAgainst) noexcept
{
    const auto cTime = [&](size_t aFrom, size_t aPlace) {
        const BattleRoad* pRoad = aFrom == aPlace ? nullptr : BattleRoad::Of(aFrom, aPlace);
        return pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9;
    };
    size_t from = BattleRoad::kPlaces, to = BattleRoad::kPlaces;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (HolderOf(place) == aSide && !IsThreatened(place) && !IsHeld(place) && (from >= BattleRoad::kPlaces || WhoCanGo(aSide, place) > WhoCanGo(aSide, from)))
            from = place;
    }
    if (from >= BattleRoad::kPlaces)
        return;
    double best = kReach;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (HolderOf(place) != aTo || !TownAt(place))
            continue;
        double foe = 1e9;
        for (size_t theirs = 0; theirs < BattleRoad::kPlaces; ++theirs)
            foe = HolderOf(theirs) == aAgainst ? std::min(foe, cTime(theirs, place)) : foe;
        if (const double cWay = cTime(from, place) + foe / 2.; cWay < best)
            best = cWay, to = place;
    }
    const auto cMen = static_cast<uint32_t>(std::floor(WhoCanGo(aSide, from) * 0.6));
    Army* pArmy = to < BattleRoad::kPlaces && cMen >= kFewestAhead ? Send(aSide, Purpose::kHelp, from, to, cMen, false) : nullptr;
    if (!pArmy)
        return;
    pArmy->IsMet = true;
    Spend(aSide, cMen, from);
    m_setOffs.push_back({from, to, aSide, pArmy->Id, cMen});
}

// ---- How it goes and how it ends ------------------------------------------------------------------------------------------------------

void War::CountPlace(uint8_t aBy, uint8_t aFrom) noexcept
{
    if (const Campaign* pCampaign = Shares(aBy, aFrom, false))
        ++m_campaigns[pCampaign - m_campaigns.data()].Taken[*CampIn(*pCampaign, aBy)];
}

void War::CountHeldOff(uint8_t aAttacker, uint8_t aBy, size_t aPlace) noexcept
{
    const Campaign* pCampaign = Shares(aAttacker, aBy, false);
    if (!pCampaign)
        return;
    Campaign& campaign = m_campaigns[pCampaign - m_campaigns.data()];
    if (campaign.LastHeld == aPlace && m_hours - campaign.LastHeldAt < 2.) // several of them lost the same fight
        return;
    campaign.LastHeld = aPlace;
    campaign.LastHeldAt = m_hours;
    ++campaign.HeldOff[*CampIn(campaign, aAttacker)];
}

void War::GuestsLeave(size_t aPlace) noexcept
{
    const City& town = *TownAt(aPlace);
    std::set<uint8_t> go;
    for (const Guest& guest : town.Guests)
    {
        if (!Shares(guest.Side, town.Owner, true))
            go.insert(guest.Side);
    }
    for (const uint8_t side : go)
        SendGuestsHome(aPlace, side);
}

void War::EndCampaign(size_t aIndex, int aWinner, const std::string& acHow) noexcept
{
    const Campaign cWas = m_campaigns[aIndex];
    const uint8_t cOne = cWas.Lead[0], cOther = cWas.Lead[1];
    std::array<std::set<uint8_t>, 2> camps = cWas.With;
    camps[0].insert(cOne);
    camps[1].insert(cOther);
    const double cTruce = AreArchFoes(cOne, cOther) ? kArchTruce : cWas.Town < BattleRoad::kPlaces ? kTruceBand : kTruceAfter;
    for (const uint8_t one : camps[0])
    {
        for (const uint8_t other : camps[1])
        {
            CallBack(one, other);
            Bond& bond = BondOf(one, other);
            bond.TruceUntil = std::max(bond.TruceUntil, m_hours + (AreArchFoes(one, other) ? std::min(cTruce, kArchTruce) : cTruce));
        }
    }
    m_campaigns.erase(m_campaigns.begin() + aIndex);
    if (cWas.Town < BattleRoad::kPlaces) // they leave each other alone for seven days more
    {
        std::set<uint8_t> all = camps[0];
        std::erase_if(all, [&](uint8_t aWho) { return !IsLandless(aWho); });
        MakePact(all);
    }
    // Who came to help goes home, from the road too
    for (Army& army : m_armies)
    {
        const auto cOwner = WhoseIs(army.To);
        if (army.Is != State::kMarch || army.Why != Purpose::kHelp || army.Joins || !cOwner || *cOwner == army.Side || !(camps[0].count(army.Side) || camps[1].count(army.Side)) || GetRelation(army.Side, *cOwner) == Relation::kAlly)
            continue;
        GoHome(army.Side, army.Left.value_or(army.Walk.GetAlive()), BattleRoad::kPlaces, army.Mix);
        army.Walk.Stop();
        army.Is = State::kHeld;
    }
    for (Demand& demand : m_demands)
    {
        if (demand.IsCall && demand.Is <= Demand::kWaits && (demand.From == cOne || demand.From == cOther) && (demand.Against == cOne || demand.Against == cOther))
            CloseDemand(demand, Demand::kLost, "the war is over already");
    }
    const auto cCount = [](uint32_t aPlaces) { return std::to_string(aPlaces) + (aPlaces == 1 ? " place" : " places"); };
    m_news.push_back("PEACE: the war of " + CalledOf(cOne).Name + " against " + CalledOf(cOther).Name + " is over after " + std::to_string(std::max(1l, std::lround(m_hours - cWas.Since))) + " hours, " + acHow + ". " + CalledOf(cOne).Name + " took " + cCount(cWas.Taken[0]) + ", " + CalledOf(cOther).Name + " " + cCount(cWas.Taken[1]) + ". There is a truce for " + (cTruce > 24. ? std::to_string(std::lround(cTruce / 24.)) + " days" : std::string("a day")));
    for (size_t camp = 0; camp < 2; ++camp)
    {
        for (const uint8_t who : cWas.With[camp])
            Regard(cWas.Lead[camp], who, aWinner == static_cast<int>(camp) ? 8. : 5., "they stood together against " + CalledOf(cWas.Lead[1 - camp]).Name);
    }
    m_quietUntil = m_hours + m_rules.Quiet * std::uniform_real_distribution<double>(0.7, 1.4)(m_random);
    // Whoever won asks a much weaker one to pay for it
    std::string why;
    if (aWinner >= 0 && cWas.Town >= BattleRoad::kPlaces && !IsLedByPlayer(cWas.Lead[aWinner]) && !BattleSide::All()[cWas.Lead[aWinner]].Decides && !BattleSide::All()[cWas.Lead[1 - aWinner]].Decides)
        DemandTribute(cWas.Lead[aWinner], cWas.Lead[1 - aWinner], 20, {}, why);
}

void War::WatchCampaigns() noexcept
{
    if (WatchWorldWar())
        return;
    for (size_t i = 0; i < m_campaigns.size();)
    {
        Campaign& campaign = m_campaigns[i];
        const bool cIsFight = std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) {
            const auto cOwner = WhoseIs(acArmy.To);
            return acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege && cOwner && CampIn(campaign, acArmy.For) && CampIn(campaign, *cOwner);
        });
        const bool cIsSiege = cIsFight && std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Is == State::kSiege && CampIn(campaign, acArmy.For); });
        if (cIsFight)
            campaign.FoughtAt = m_hours;
        // In a world war the next one leads, as long as there is one
        for (size_t camp = 0; campaign.World && camp < 2; ++camp)
        {
            auto& with = campaign.With[camp];
            std::erase_if(with, [&](uint8_t aWho) { return IsBeaten(aWho); });
            if (IsBeaten(campaign.Lead[camp]) && !with.empty())
            {
                const uint8_t cNext = *std::max_element(with.begin(), with.end(), [&](uint8_t aA, uint8_t aB) { return PowerOf(aA) < PowerOf(aB); });
                with.erase(cNext);
                campaign.Lead[camp] = cNext;
            }
        }
        const uint8_t cOne = campaign.Lead[0], cOther = campaign.Lead[1];
        // Whoever was driven out and comes back for his home out of the woods isn't beaten yet
        const auto cIsOut = [&](uint8_t aSide) { return IsBeaten(aSide) && std::none_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Side == aSide && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; }); };
        if (cIsOut(cOne) || cIsOut(cOther))
        {
            const int cWinner = cIsOut(cOne) ? 1 : 0;
            EndCampaign(i, cWinner, CalledOf(cWinner ? cOne : cOther).Name + " have nothing left");
            continue;
        }
        if (!campaign.World && HasSworn(cOne, cOther))
        {
            EndCampaign(i, -1, "they made peace");
            continue;
        }
        // They gather while the couriers ride, and new men follow as long as it lasts
        for (uint8_t side = 0; side < m_camps.size(); ++side)
        {
            if (const auto cCamp = CampIn(m_campaigns[i], side); cCamp && !m_campaigns[i].IsOver)
                CallToArms(side);
        }
        if (!campaign.IsOn)
        {
            const bool cAreAsking = std::any_of(m_demands.begin(), m_demands.end(), [&](const Demand& acDemand) { return acDemand.IsCall && acDemand.Is <= Demand::kWaits && (acDemand.From == cOne || acDemand.From == cOther); });
            const double cSince = m_hours - campaign.Since;
            if (cSince >= kGathersMost || (cSince >= kGathersLeast && !cAreAsking))
            {
                const auto cWith = [&](size_t aCamp) {
                    std::string names;
                    for (const uint8_t who : campaign.With[aCamp])
                        names += " and " + CalledOf(who).Name;
                    return names;
                };
                campaign.IsOn = true;
                campaign.OnSince = m_hours;
                campaign.FoughtAt = m_hours;
                m_news.push_back("the war begins: " + CalledOf(cOne).Name + cWith(0) + " against " + CalledOf(cOther).Name + cWith(1));
                m_camps[cOne].ThinksAt = m_hours;
            }
            ++i;
            continue;
        }
        if (campaign.World) // it ends for everybody at once (WatchWorldWar)
        {
            ++i;
            continue;
        }
        // Whoever has what he came for, or has run into the walls twice, has enough
        const int cAhead = static_cast<int>(campaign.Taken[0]) - static_cast<int>(campaign.Taken[1]);
        std::string how;
        int winner = -1;
        const auto cHasTown = campaign.Town < BattleRoad::kPlaces ? HolderOf(campaign.Town) : std::nullopt;
        if (cHasTown && CampIn(campaign, *cHasTown) == std::optional<size_t>(0))
            winner = 0, how = NameOf(campaign.Town) + std::string(" belongs to ") + CalledOf(*cHasTown).Name + " now";
        else if (campaign.Town >= BattleRoad::kPlaces && cAhead >= static_cast<int>(campaign.Wants) && !m_played.count(cOne))
            winner = 0, how = CalledOf(cOne).Name + " have what they came for";
        else if (cAhead <= -2 && !m_played.count(cOther))
            winner = 1, how = CalledOf(cOther).Name + " have struck back";
        else if (campaign.HeldOff[0] >= 2 + campaign.Taken[0] && cAhead <= 0)
            winner = 1, how = CalledOf(cOne).Name + " were beaten back";
        else if (m_hours - campaign.OnSince >= m_rules.WarLasts)
            winner = cAhead > 0 ? 0 : cAhead < 0 ? 1 : -1, how = "both have enough of it";
        else if (!cIsFight && m_hours - campaign.FoughtAt >= kNobodyMarched)
            winner = cAhead > 0 ? 0 : cAhead < 0 ? 1 : -1, how = "nobody marches any more";
        if (how.empty())
        {
            campaign.IsOver = false;
            campaign.OverSince = m_hours;
        }
        else if (!cIsSiege || m_hours - campaign.OverSince >= kOver)
        {
            EndCampaign(i, winner, how);
            continue;
        }
        else
            campaign.IsOver = true; // nobody sets out any more, the last fight is fought to its end
        ++i;
    }
}

// Once an hour, when it has been quiet long enough: who has a reason, and sees a chance
void War::ThinkOfWar() noexcept
{
    if (m_quietUntil < 0.)
        m_quietUntil = m_hours + m_rules.Quiet * 0.3;
    const bool cIsQuiet = m_hours < m_quietUntil;
    if (!m_campaigns.empty() || m_hours < m_quietUntil - (m_lastCampaign ? kArchHurries * m_rules.Quiet : 0.) || std::any_of(m_polls.begin(), m_polls.end(), [](const Poll& acPoll) { return acPoll.IsWorld && !acPoll.IsOver; }))
        return;
    // The longer it stays quiet the less they need
    const double cBored = std::clamp((m_hours - m_quietUntil) / 48., 0., 1.);
    if (std::uniform_real_distribution<double>(0., 1.)(m_random) >= kSparks + 0.5 * cBored)
        return;
    std::vector<std::pair<size_t, double>> choices;
    std::vector<std::pair<uint8_t, uint8_t>> pairs;
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        const BattleSide& who = BattleSide::All()[side];
        const bool cStays = IsCalm(side); // only for one reason he gets up then
        // The Dragonborn begins none, but when the vampires sit on his farm his people want it back
        if (!m_camps[side].IsAwake || (who.Decides && !(HolderOf(BattleRoad::kSeat) && AreArchFoes(side, *HolderOf(BattleRoad::kSeat)))) || IsBeaten(side) || IsLedByPlayer(side) || !CanMuster(side))
            continue;
        const size_t cHeld = CountHeld(side);
        for (uint8_t other = 0; other < m_camps.size(); ++other)
        {
            const auto cGrudge = m_grudges.find({side, other});
            const bool cHasGrudge = cGrudge != m_grudges.end() && m_hours - cGrudge->second < kGrudge;
            const bool cIsArch = AreArchFoes(side, other);
            if (other == side || ((cStays || cIsQuiet) && !cIsArch) || (cIsQuiet && m_lastWar == std::optional(std::pair(std::min(side, other), std::max(side, other)))) || IsBeaten(other) || HasSworn(side, other) || (BattleSide::All()[other].IsPeaceful && !cIsArch) || (!cHasGrudge && BondBetween(side, other).Is != Relation::kEnemy) || BondBetween(side, other).Is == Relation::kAlly || (!cHasGrudge && !cIsArch && cHeld <= kSpared))
                continue; // whoever has one place doesn't go to war for land
            const double cChance = ChanceAgainst(side, other);
            if (cChance < kSeesChance * (1. - 0.6 * cBored) * (cIsArch ? 0.8 : 1.))
                continue;
            choices.emplace_back(pairs.size(), cChance * (cHasGrudge ? 3. : 1.) * (cIsArch ? 1. : std::min(1., CountHeld(other) / 4.)) * (1. + 2. * std::min(1., WoundsOf(side, other))) * (1. - std::min(0., GetFeelings(side, other)) / 100.) * (m_lastWar == std::optional(std::pair(std::min(side, other), std::max(side, other))) ? 0.3 : 1.) * (cIsArch ? kArchDraws : 1.));
            pairs.emplace_back(side, other);
        }
    }
    if (choices.empty())
        return;
    const auto [cSide, cOther] = pairs[Pick(choices)];
    const auto cWound = m_wounds.find({cSide, cOther});
    const bool cHasGrudge = m_grudges.count({cSide, cOther}) != 0;
    m_lastWar = std::minmax(cSide, cOther);
    BeginCampaign(cSide, cOther, AreArchFoes(cSide, cOther) ? "they are sworn enemies" : cHasGrudge ? "they haven't forgotten the tribute" : cWound != m_wounds.end() && cWound->second.Places ? "they want their land back" : "over land", false);
}

std::string War::WriteCampaigns() const noexcept
{
    const auto& sides = BattleSide::All();
    const auto cNumber = [](double aValue) { return std::to_string(std::llround(aValue * 100.) / 100.); };
    std::string text = "quiet " + cNumber(m_quietUntil) + " " + std::to_string(m_lastCampaign) + "\n";
    for (const Campaign& one : m_campaigns)
    {
        text += "campaign " + std::to_string(one.Id) + " " + sides[one.Lead[0]].cpKey + " " + sides[one.Lead[1]].cpKey + " " + cNumber(one.Since) + " " + cNumber(one.OnSince) + " " + cNumber(one.FoughtAt) + (one.IsOn ? " 1 " : " 0 ") + std::to_string(one.Wants) + " " + std::to_string(one.Taken[0]) + " " + std::to_string(one.Taken[1]) + " " + std::to_string(one.HeldOff[0]) + " " + std::to_string(one.HeldOff[1]) + " " + std::to_string(one.World) + " " + one.Why + "\n";
        for (size_t camp = 0; camp < 2; ++camp)
        {
            for (const uint8_t who : one.With[camp])
                text += "joined " + std::to_string(one.Id) + " " + sides[who].cpKey + " " + std::to_string(camp) + "\n";
            for (const uint8_t who : one.Asked[camp])
                text += "asked " + std::to_string(one.Id) + " " + sides[who].cpKey + " " + std::to_string(camp) + "\n";
        }
    }
    for (const auto& [pair, at] : m_grudges)
        text += m_hours - at < kGrudge ? std::string("grudge ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + cNumber(at) + "\n" : std::string();
    return text;
}

bool War::ReadCampaigns(const std::vector<std::string>& acWords) noexcept
{
    const auto& word = acWords;
    const auto cNumber = [&](size_t aAt) {
        const double cValue = aAt < word.size() ? std::strtod(word[aAt].c_str(), nullptr) : 0.;
        return std::isfinite(cValue) ? std::clamp(cValue, -1e9, 1e9) : 0.;
    };
    const auto cCount = [&](size_t aAt) { return static_cast<uint32_t>(std::clamp(cNumber(aAt), 0., 1e6)); };
    const auto cSide = [&](size_t aAt) { return aAt < word.size() ? BattleSide::Find(word[aAt]) : BattleSide::All().size(); };
    const size_t cNone = BattleSide::All().size();
    if (word.empty())
        return false;
    if (word[0] == "quiet")
    {
        m_quietUntil = cNumber(1);
        m_lastCampaign = std::max(m_lastCampaign, cCount(2));
        return true;
    }
    if (word[0] == "grudge")
    {
        if (cSide(1) < cNone && cSide(2) < cNone && cSide(1) != cSide(2))
            m_grudges[{static_cast<uint8_t>(cSide(1)), static_cast<uint8_t>(cSide(2))}] = cNumber(3);
        return true;
    }
    if (word[0] == "campaign")
    {
        if (cSide(2) >= cNone || cSide(3) >= cNone || cSide(2) == cSide(3) || word.size() < 14)
            return true;
        Campaign one{};
        one.Id = cCount(1);
        one.Lead = {static_cast<uint8_t>(cSide(2)), static_cast<uint8_t>(cSide(3))};
        one.Since = cNumber(4);
        one.OnSince = cNumber(5);
        one.FoughtAt = cNumber(6);
        one.IsOn = word[7] == "1";
        one.Wants = std::clamp(cCount(8), 1u, 9u);
        one.Taken = {cCount(9), cCount(10)};
        one.HeldOff = {cCount(11), cCount(12)};
        one.World = cCount(13);
        for (size_t i = 14; i < word.size(); ++i)
            one.Why += (one.Why.empty() ? "" : " ") + word[i];
        m_lastCampaign = std::max({m_lastCampaign, one.Id, one.World});
        m_campaigns.push_back(one);
        return true;
    }
    if (word[0] == "joined" || word[0] == "asked")
    {
        const auto it = std::find_if(m_campaigns.begin(), m_campaigns.end(), [&](const Campaign& acOne) { return acOne.Id == cCount(1); });
        if (it != m_campaigns.end() && cSide(2) < cNone && word.size() > 3 && it->Lead[0] != cSide(2) && it->Lead[1] != cSide(2))
            (word[0] == "joined" ? it->With : it->Asked)[word[3] == "1" ? 1 : 0].insert(static_cast<uint8_t>(cSide(2)));
        return true;
    }
    return false;
}
