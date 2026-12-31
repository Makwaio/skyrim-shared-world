#include "War.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

// 30/12 15:45: "towns should be targeted by the smaller factions and they should team up because they don't have a city even if they
// are enemies", and 15:46: "Whoever captured the most points gets the town/settlement and the allies get better pay."
// So one leader without a city picks a town of somebody who has one, and his couriers ride to the others who have none. Whoever comes is
// under a pact with all of them: nobody touches the other ones, until one of them has a city, or for seven days after the last time.
namespace
{
constexpr double kHurries = 0.4;          // they don't wait for the whole of the quiet time after a war
constexpr double kSparks = 0.3;           // how often in an hour one of them thinks of it then
constexpr double kPact = 168.;            // hours
constexpr double kBandDares = 0.6;        // how good it must look, with those who will likely come
constexpr double kComes = 0.65;           // of those who might come
constexpr double kOwnWay = 2700.;         // seconds on foot from their own places
constexpr double kLeastBand = 25.;        // free men, or he stays at home
constexpr size_t kAsksSmall = 4;          // how many couriers leave
constexpr double kBandMen = 90.;           // all of them together
constexpr double kPerFallen = 1.5, kPerPoint = 3., kPerMan = 0.25, kPayMost = 50.; // what helpers are paid, as many times as one of their soldiers costs
} // namespace

bool War::IsLandless(uint8_t aSide) const noexcept
{
    return aSide < m_camps.size() && !BattleSide::All()[aSide].Decides && !IsBeaten(aSide) && !HasCity(aSide);
}

// The town that a side without a city is after together with others
size_t War::BandGoal(uint8_t aSide) const noexcept
{
    for (const Campaign& campaign : m_campaigns)
    {
        if (campaign.Town < BattleRoad::kPlaces && CampIn(campaign, aSide) == std::optional<size_t>(0))
            return campaign.Town;
    }
    return BattleRoad::kPlaces;
}

double War::PactFor(uint8_t aOne, uint8_t aOther) const noexcept
{
    const auto it = m_pacts.find(std::minmax(aOne, aOther));
    return it == m_pacts.end() ? 0. : std::max(0., it->second - m_hours);
}

// Seconds on foot from the closest place of theirs where some of them could leave, and how many
std::pair<double, double> War::BandFrom(uint8_t aSide, size_t aTown) const noexcept
{
    std::pair<double, double> best{1e9, 0.};
    for (size_t from = 0; from < BattleRoad::kPlaces; ++from)
    {
        const BattleRoad* pRoad = from != aTown && HolderOf(from) == aSide ? BattleRoad::Of(from, aTown) : nullptr;
        const double cSeconds = pRoad ? pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) : 1e9;
        if (const double cMen = cSeconds < 1e8 ? WhoCanGo(aSide, from) : 0.; cMen >= kLeastBand && cSeconds < best.first)
            best = {cSeconds, cMen};
    }
    return best;
}

// Those without a city who could be there, the closest first
std::vector<uint8_t> War::BandOf(uint8_t aLead, uint8_t aAgainst, size_t aTown) const noexcept
{
    std::vector<std::pair<double, uint8_t>> all;
    for (uint8_t other = 0; other < m_camps.size(); ++other)
    {
        if (other == aLead || other == aAgainst || !IsLandless(other) || IsInCampaign(other) || HasSworn(other, aAgainst) || BondBetween(other, aAgainst).Is == Relation::kAlly)
            continue;
        if (const double cWay = BandFrom(other, aTown).first; cWay <= 2. * m_rules.Posts.PartnerWay)
            all.emplace_back(cWay, other);
    }
    std::sort(all.begin(), all.end());
    std::vector<uint8_t> band;
    for (size_t i = 0; i < all.size() && i < kAsksSmall; ++i)
        band.push_back(all[i].second);
    return band;
}

void War::MakePact(const std::set<uint8_t>& acWho) noexcept
{
    for (const uint8_t one : acWho)
    {
        for (const uint8_t other : acWho)
        {
            if (one < other)
                m_pacts[{one, other}] = m_hours + kPact;
        }
    }
}

// Whoever has a city now needs nobody for it any more
void War::WatchPacts() noexcept
{
    std::set<uint8_t> up;
    for (auto it = m_pacts.begin(); it != m_pacts.end();)
    {
        const auto [cOne, cOther] = it->first;
        const bool cHas = HasCity(cOne), cHave = HasCity(cOther);
        if (cHas)
            up.insert(cOne);
        if (cHave)
            up.insert(cOther);
        const bool cIsOver = (cHas || cHave) && !Shares(cOne, cOther, true); // not in the middle of it
        it = cIsOver || it->second <= m_hours || IsBeaten(cOne) || IsBeaten(cOther) ? m_pacts.erase(it) : std::next(it);
    }
    for (const uint8_t side : up)
    {
        if (std::none_of(m_pacts.begin(), m_pacts.end(), [&](const auto& acPact) { return acPact.first.first == side || acPact.first.second == side; }))
            m_news.push_back(CalledOf(side).Name + " have a city now, so the pact of those who have none is over for them");
    }
}

// Once an hour, when nobody is at war: one of those without a city wants a town, and calls the others
void War::ThinkOfBands() noexcept
{
    if (!m_campaigns.empty() || m_quietUntil < 0. || m_hours < m_quietUntil - (m_lastCampaign ? kHurries * m_rules.Quiet : 0.) || std::any_of(m_polls.begin(), m_polls.end(), [](const Poll& acPoll) { return acPoll.IsWorld && !acPoll.IsOver; }))
        return;
    if (std::uniform_real_distribution<double>(0., 1.)(m_random) >= kSparks)
        return;
    std::vector<std::pair<size_t, double>> choices;
    std::vector<std::pair<uint8_t, size_t>> aims;
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (!IsLandless(side) || !m_camps[side].IsAwake || IsLedByPlayer(side))
            continue;
        const Size cReach = ReachesFor(side);
        for (size_t town = 0; town < BattleRoad::kPlaces; ++town)
        {
            const auto cOwner = HolderOf(town);
            const Size cSize = SizeOf(town);
            if (!cOwner || *cOwner == side || !TownAt(town) || !IsAttackable(town) || cSize == Size::kSmall || (cSize == Size::kCity && cReach != Size::kCity))
                continue;
            if (!HasCity(*cOwner) || HasSworn(side, *cOwner) || BondBetween(side, *cOwner).Is == Relation::kAlly)
                continue; // they take it from those who have more
            const auto [cWay, cMen] = BandFrom(side, town);
            if (cWay > kOwnWay)
                continue;
            double men = cMen;
            for (const uint8_t other : BandOf(side, *cOwner, town))
                men += kComes * BandFrom(other, town).second;
            const double cSees = Believes(side, town, men);
            if (cSees < kBandDares || men < kBandMen)
                continue;
            const double cIs = AreArchFoes(side, *cOwner) ? 1.5 : BondBetween(side, *cOwner).Is == Relation::kEnemy ? 1. : 0.4;
            choices.emplace_back(aims.size(), std::pow(cSees * cIs * (PeopleOf(town) + 15.) / (cWay / 60. + 10.) * (cSize == Size::kCity ? 2. : 1.), 2.));
            aims.emplace_back(side, town);
        }
    }
    if (choices.empty())
        return;
    const auto [cSide, cTown] = aims[Pick(choices)];
    BeginCampaign(cSide, *HolderOf(cTown), std::string("those without a city go for ") + NameOf(cTown) + " together", false, cTown);
}

// ---- Who gets it, and what the others are paid ---------------------------------------------------------------------------------------------

// Everybody who stormed it so far, by their own side. Men who go because of a deal with a player do it for whoever they promised it to
std::map<uint8_t, uint32_t> War::WhoCame(size_t aPlace) const noexcept
{
    std::map<uint8_t, uint32_t> came;
    for (const Army& army : m_armies)
    {
        if (army.To == aPlace && army.Is == State::kSiege && !army.Deal)
            came[army.Side] += std::max(army.Sent, army.Left.value_or(army.Walk.GetAlive()));
    }
    return came;
}

// A flag of the attackers went up: which of them did it. In front of players that's who stands there, otherwise it goes by their numbers
void War::CountPoints(size_t aPlace, const std::vector<Flagpole>& acBefore, const std::vector<Flagpole>& acNow) noexcept
{
    if (acBefore.size() != acNow.size())
        return;
    const auto cHolder = HolderOf(aPlace);
    for (size_t i = 0; i < acNow.size(); ++i)
    {
        const uint8_t cFor = acNow[i].Side;
        if (cFor == acBefore[i].Side)
            continue;
        const std::pair<size_t, size_t> cPole{aPlace, i};
        m_points.erase(cPole);
        if (cFor >= m_camps.size() || cHolder == cFor)
            continue;
        std::map<uint8_t, double> men;
        for (const Army& army : m_armies)
        {
            if (army.To == aPlace && army.Is == State::kSiege && army.For == cFor && !army.Deal)
                men[army.Side] += army.Left.value_or(army.Walk.GetAlive());
        }
        if (men.empty())
            continue;
        if (const auto cSeen = m_raisers.find(cPole); cSeen != m_raisers.end() && men.count(cSeen->second))
        {
            m_points[cPole] = cSeen->second;
            continue;
        }
        const auto cHas = [&](uint8_t aSide) { return static_cast<double>(std::count_if(m_points.begin(), m_points.end(), [&](const auto& acPoint) { return acPoint.first.first == aPlace && acPoint.second == aSide; })); };
        m_points[cPole] = std::max_element(men.begin(), men.end(), [&](const auto& acOne, const auto& acOther) { return acOne.second / (cHas(acOne.first) + 1.) < acOther.second / (cHas(acOther.first) + 1.); })->first;
    }
}

void War::CountLastPoints(size_t aPlace, const std::vector<Flagpole>& acNow) noexcept
{
    const auto cWere = FlagsAt(aPlace);
    CountPoints(aPlace, {cWere.begin(), cWere.end()}, acNow);
}

uint32_t War::PointsOf(size_t aPlace, uint8_t aSide) const noexcept
{
    return static_cast<uint32_t>(std::count_if(m_points.begin(), m_points.end(), [&](const auto& acPoint) { return acPoint.first.first == aPlace && acPoint.second == aSide; }));
}

void War::ForgetPoints(size_t aPlace) noexcept
{
    std::erase_if(m_points, [&](const auto& acPoint) { return acPoint.first.first == aPlace; });
    std::erase_if(m_raisers, [&](const auto& acPoint) { return acPoint.first.first == aPlace; });
}

// The most points. When two have as many it's the one who called the others, then the one with more men there
uint8_t War::WhoGetsIt(size_t aPlace, uint8_t aLead, const std::map<uint8_t, uint32_t>& acCame, const std::map<uint8_t, double>& acLeft) const noexcept
{
    const auto cLeft = [&](uint8_t aSide) { const auto it = acLeft.find(aSide); return it == acLeft.end() ? 0. : it->second; };
    uint8_t best = aLead;
    if (!m_rules.Diplomacy || !acCame.count(aLead))
        return best;
    for (const auto& [side, _] : acCame)
    {
        if (side == aLead || cLeft(side) < 1. || GetRelation(side, aLead) != Relation::kAlly)
            continue;
        const uint32_t cHas = PointsOf(aPlace, side), cMost = PointsOf(aPlace, best);
        if (cHas > cMost || (cHas == cMost && best != aLead && cLeft(side) > cLeft(best)))
            best = side;
    }
    return best;
}

// Better than what their dead cost them: half of it comes from the one who has the place now, the rest is what they find there
void War::PayHelpers(size_t aPlace, uint8_t aTo, const std::map<uint8_t, uint32_t>& acCame, const std::map<uint8_t, double>& acLeft) noexcept
{
    if (!m_rules.Diplomacy || acCame.size() < 2 || !acCame.count(aTo))
        return ForgetPoints(aPlace);
    uint32_t all = 0;
    for (const auto& [side, _] : acCame)
        all += PointsOf(aPlace, side);
    if (all)
        m_news.push_back(CalledOf(aTo).Name + " get " + NameOf(aPlace) + ": they captured " + std::to_string(PointsOf(aPlace, aTo)) + " of its " + std::to_string(std::max(all, CountFlags(aPlace))) + " points");
    for (const auto& [side, sent] : acCame)
    {
        if (side == aTo || !m_treasury.IsOn() || GetRelation(side, aTo) != Relation::kAlly)
            continue;
        const auto it = acLeft.find(side);
        const double cFell = std::max(0., sent - (it == acLeft.end() ? 0. : it->second));
        const double cPay = std::floor(m_treasury.PriceOf(side) * std::min(kPayMost, kPerFallen * cFell + kPerPoint * PointsOf(aPlace, side) + kPerMan * sent));
        const double cFrom = std::min(cPay / 2., m_treasury.Of(aTo).Chest / 2.);
        m_treasury.Of(aTo).Chest -= cFrom;
        m_treasury.Of(side).Chest += cPay;
        m_news.push_back(CalledOf(side).Name + " are paid " + std::to_string(std::lround(cPay)) + " gold for their help at " + NameOf(aPlace));
        Regard(side, aTo, 4., CalledOf(aTo).Name + " paid them well for " + NameOf(aPlace));
    }
    ForgetPoints(aPlace);
}

// ---- Saved with the rest ------------------------------------------------------------------------------------------------------------------

std::string War::WriteBands() const noexcept
{
    const auto& sides = BattleSide::All();
    std::string text;
    for (const Campaign& campaign : m_campaigns)
        text += campaign.Town < BattleRoad::kPlaces ? "together " + std::to_string(campaign.Id) + " " + NameOf(campaign.Town) + "\n" : std::string();
    for (const auto& [pair, until] : m_pacts)
        text += until > m_hours ? std::string("pact ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + std::to_string(until) + "\n" : std::string();
    return text;
}

bool War::ReadBands(const std::vector<std::string>& acWords) noexcept
{
    const auto& word = acWords;
    if (word.size() > 3 && word[0] == "pact")
    {
        const size_t cOne = BattleSide::Find(word[1]), cOther = BattleSide::Find(word[2]), cSides = BattleSide::All().size();
        if (const double cUntil = std::strtod(word[3].c_str(), nullptr); cOne < cSides && cOther < cSides && cOne != cOther && std::isfinite(cUntil))
            m_pacts[std::minmax(static_cast<uint8_t>(cOne), static_cast<uint8_t>(cOther))] = cUntil;
        return true;
    }
    if (word.size() > 2 && word[0] == "together")
    {
        std::string name = word[2];
        for (size_t i = 3; i < word.size(); ++i)
            name += " " + word[i];
        const auto cId = std::strtoul(word[1].c_str(), nullptr, 10);
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (name != NameOf(place))
                continue;
            for (Campaign& campaign : m_campaigns)
                campaign.Town = campaign.Id == cId ? place : campaign.Town;
        }
        return true;
    }
    return !word.empty() && (word[0] == "pact" || word[0] == "together");
}
