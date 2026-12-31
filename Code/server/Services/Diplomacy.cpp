#include "War.h"

#include <Structs/WarRanks.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

// 30/12: tribute from weaker sides, 10 to 30 of a hundred of what they earn. They rarely say yes: they call their allies and pay
// neutral ones for one attack on whoever asked. Whoever loses more and more and sees no hope sends somebody in the end, or comes
// himself. Sides win and lose respect with each other in many ways, gold can be sent, and those who are desperate stand together
// against somebody far stronger, even when they don't like each other. Leaders and players play by the same rules, and it should
// make fewer battles, not more. Plain rules decide all of it. Hours are hours of the game, twenty of them are one that is played.
namespace
{
constexpr double kWaitsFor = 24., kKeepsAnswer = 24.;   // hours an offer waits for a player, and how long everybody can read what became of it
constexpr double kAsksAgain = 120., kPresses = 6.;      // hours until the same side is asked again, and how soon when it has lost a place since
constexpr double kWeaker = 0.75;                        // nobody asks tribute of a side that has more than this part of his own strength
constexpr double kWoundsHeal = 96.;                     // hours until half of what somebody has lost is forgotten
constexpr double kNoHope = 0.72;                        // of 1, then a leader gives in
constexpr double kWarAfterNo = 0.6, kCallWaitsFor = 8.;   // how often a no between leaders is war, and hours a player has for a courier who asks for help
constexpr double kGivesInAfter = 48.;                   // hours without any hope before he does
constexpr double kEnvoyPace = 3., kEnvoyLate = 45.;     // as a courier: times as fast as an army, and the seconds he's given on top
constexpr int kLeastPart = 10, kMostPart = 30;
constexpr size_t kMostDeeds = 6;
constexpr double kDeedsLast = 720.;                     // hours
constexpr double kGiftWeek = 168., kGiftMost = 30.;     // points that gold can buy in a week
constexpr double kBig = 0.4;                            // whoever has this part of all places frightens the others
constexpr double kTiny = 1e-9;
constexpr double kArchFoes = -90., kArchSinks = -3.;     // what the covenant and the vampires feel, and how fast they come back to it in a day

double Clean(double aGold) noexcept
{
    return std::isfinite(aGold) ? std::max(0., aGold) : 0.;
}
} // namespace

// ---- What they know of each other --------------------------------------------------------------------------------------------

void War::Remember(uint8_t aOne, uint8_t aOther, const std::string& acWhy, double aBy) noexcept
{
    if (aOne == aOther || acWhy.empty())
        return;
    auto& deeds = m_deeds[std::minmax(aOne, aOther)];
    // The same thing again within a day is one line
    if (!deeds.empty() && deeds.front().Why == acWhy && m_hours - deeds.front().Hours < 24.)
    {
        deeds.front().By += aBy;
        deeds.front().Hours = m_hours;
        return;
    }
    deeds.insert(deeds.begin(), Deed{acWhy, aBy, m_hours});
    if (deeds.size() > kMostDeeds)
        deeds.resize(kMostDeeds);
}

bool War::AreArchFoes(uint8_t aOne, uint8_t aOther) noexcept
{
    static const size_t s_lamp = BattleSide::Find("dragonborn"), s_night = BattleSide::Find("vampires");
    return (aOne == s_lamp && aOther == s_night) || (aOne == s_night && aOther == s_lamp);
}

bool War::IsAtArchWar(uint8_t aSide) const noexcept
{
    return std::any_of(m_campaigns.begin(), m_campaigns.end(), [&](const Campaign& acCampaign) {
        const auto cCamp = CampIn(acCampaign, aSide);
        return cCamp && (AreArchFoes(aSide, acCampaign.Lead[1 - *cCamp]) || std::any_of(acCampaign.With[1 - *cCamp].begin(), acCampaign.With[1 - *cCamp].end(), [&](uint8_t aWho) { return AreArchFoes(aSide, aWho); }));
    });
}

double War::Relents(uint8_t aSide, uint8_t aOther) const noexcept
{
    if (!AreArchFoes(aSide, aOther))
        return 1.;
    if (Shares(aSide, aOther, true) || (DespairOf(aSide) >= kNoHope && DespairOf(aOther) >= kNoHope))
        return 0.5;
    return 0.06;
}

void War::Regard(uint8_t aOne, uint8_t aOther, double aBy, const std::string& acWhy) noexcept
{
    if (aOne == aOther || aOne >= m_camps.size() || aOther >= m_camps.size())
        return;
    if (aBy > 0. && AreArchFoes(aOne, aOther) && !Shares(aOne, aOther, true))
        aBy *= 0.25; // it means little to them
    const double cBefore = GetFeelings(aOne, aOther);
    ChangeFeelings(aOne, aOther, aBy);
    Remember(aOne, aOther, acWhy, GetFeelings(aOne, aOther) - cBefore);
}

// Who could fight for them: the men they have, wherever those are, and the ones they can pay in the next day
double War::PowerOf(uint8_t aSide) const noexcept
{
    double men = ReadyOf(aSide);
    for (const Army& army : m_armies)
    {
        if (army.Side == aSide && army.Is <= State::kSiege)
            men += army.Left.value_or(army.Walk.GetAlive());
    }
    const double cPrice = std::max(m_treasury.PriceOf(aSide), 1.);
    return men + (m_treasury.IsOn() ? 12. * EarnsOf(aSide) / 24. / cPrice : 0.) + 1.;
}

double War::EarnsOf(uint8_t aSide) const noexcept
{
    return 24. * std::max(TaxesOf(aSide), HomeGold(aSide));
}

size_t War::CountHeld(uint8_t aSide) const noexcept
{
    size_t held = 0;
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
        held += HolderOf(i) == aSide;
    return held;
}

double War::WoundsOf(uint8_t aSide, std::optional<uint8_t> aBy) const noexcept
{
    double all = 0.;
    for (const auto& [pair, wound] : m_wounds)
        all += pair.first == aSide && (!aBy || pair.second == *aBy) ? wound.Deep * std::exp2(-(m_hours - wound.At) / kWoundsHeal) : 0.;
    return all;
}

void War::Wound(uint8_t aSide, uint8_t aBy, double aHow, bool aIsPlace) noexcept
{
    if (aSide == aBy)
        return;
    auto& wound = m_wounds[{aSide, aBy}];
    wound.Deep = std::min(4., wound.Deep * std::exp2(-(m_hours - wound.At) / kWoundsHeal) + aHow);
    wound.At = m_hours;
    if (!aIsPlace)
        return;
    wound.Places += 1;
    wound.TookAt = m_hours;
    // Whoever they take a place from has a little hope again
    for (auto& [pair, other] : m_wounds)
    {
        if (pair.first == aBy)
            other.Deep *= 0.8;
    }
}

// How little hope a leader has, 0 to 1
double War::DespairOf(uint8_t aSide) const noexcept
{
    if (IsBeaten(aSide))
        return 1.;
    double strongest = 0., friends = 0.;
    for (uint8_t other = 0; other < m_camps.size(); ++other)
    {
        if (other == aSide || IsBeaten(other))
            continue;
        const Relation cIs = GetRelation(aSide, other);
        if (cIs == Relation::kEnemy && !HasSworn(aSide, other))
            strongest = std::max(strongest, PowerOf(other) * (WoundsOf(aSide, other) > 0.2 ? 1. : 0.5)); // who hasn't hurt them yet is less of a worry
        else if (cIs == Relation::kAlly)
            friends += PowerOf(other);
    }
    if (strongest <= 0.)
        return 0.;
    const double cRatio = strongest / (PowerOf(aSide) + 0.3 * friends);
    const double cOdds = std::clamp(0.16 * std::log2(std::max(cRatio, 1.)), 0., 0.5);
    const double cLost = std::clamp(0.5 * WoundsOf(aSide) / std::sqrt(static_cast<double>(std::max<size_t>(1, CountHeld(aSide)))), 0., 0.5);
    return cOdds + cLost + (SpeakerOf(aSide) == Voice::kSecond ? 0.05 : 0.);
}

// The leader speaks for them where he sits. While he is away, a prisoner or dead, the second in command decides
War::Voice War::SpeakerOf(uint8_t aSide) const noexcept
{
    if (IsBeaten(aSide))
        return Voice::kNobody;
    const bool cIsHeld = std::any_of(m_arrests.begin(), m_arrests.end(), [&](const Arrest& acArrest) { return acArrest.Side == aSide; });
    return LeaderAt(aSide).Is == Seat::State::kSits && !cIsHeld ? Voice::kLeader : Voice::kSecond;
}

std::string War::SpeakerName(uint8_t aSide) const noexcept
{
    if (SpeakerOf(aSide) == Voice::kLeader)
        return TitleOf(aSide);
    return std::string("the ") + WarRanks::Of(aSide, WarRanks::kGeneral) + " who speaks for " + CalledOf(aSide).Name;
}

// One of their commanders is a player who is here, or somebody gives them orders
std::optional<BattleRoad::Place> War::PlayerWhoLeads(uint8_t aSide) const noexcept
{
    for (const auto& [account, at] : m_present)
    {
        if (const auto it = m_commands.find(account); it != m_commands.end() && it->second == aSide)
            return at;
    }
    return std::nullopt;
}

bool War::IsLedByPlayer(uint8_t aSide) const noexcept
{
    return m_played.count(aSide) != 0 || PlayerWhoLeads(aSide).has_value();
}

// ---- Tribute and tax ---------------------------------------------------------------------------------------------------------

uint8_t War::PartOf(uint8_t aPayer, uint8_t aTo) const noexcept
{
    const auto it = m_levies.find({aPayer, aTo});
    return it == m_levies.end() ? uint8_t{0} : it->second.Percent;
}

bool War::IsSubdued(uint8_t aOne, uint8_t aOther) const noexcept
{
    const auto cPays = [&](uint8_t aPayer, uint8_t aTo) {
        const auto it = m_levies.find({aPayer, aTo});
        return it != m_levies.end() && it->second.IsForced;
    };
    return !m_levies.empty() && (cPays(aOne, aOther) || cPays(aOther, aOne));
}

// Of what has just come in
void War::PayLevies(uint8_t aSide, double aEarned) noexcept
{
    if (m_levies.empty() || !(aEarned > 0.))
        return;
    for (auto it = m_levies.lower_bound({aSide, uint8_t{0}}); it != m_levies.end() && it->first.first == aSide; ++it)
    {
        const double cGold = std::min(aEarned * it->second.Percent / 100., m_treasury.Of(aSide).Chest);
        if (cGold <= 0.)
            continue;
        m_treasury.Of(aSide).Chest -= cGold;
        m_treasury.Of(it->first.second).Chest += cGold;
        it->second.Paid += cGold;
        it->second.Today += cGold;
    }
}

void War::BeginTribute(uint8_t aPayer, uint8_t aTo, uint8_t aPercent) noexcept
{
    m_levies[{aPayer, aTo}] = Levy{aPercent, true, m_hours};
    for (const uint8_t side : {aPayer, aTo})
    {
        Camp& camp = m_camps[side];
        const uint8_t cOther = side == aPayer ? aTo : aPayer;
        if (camp.Target == cOther)
            camp.Target.reset();
        if (camp.Goal && HolderOf(*camp.Goal) == cOther)
            camp.Goal.reset();
        if (const auto it = m_operations.find(side); it != m_operations.end() && HolderOf(it->second.Goal) == cOther)
            m_operations.erase(it);
    }
    m_wounds.erase({aPayer, aTo});
    CallBack(aPayer, aTo);
    Regard(aPayer, aTo, 10., CalledOf(aPayer).Name + " agreed to pay tribute to " + CalledOf(aTo).Name);
    m_news.push_back(CalledOf(aPayer).Name + (BattleSide::All()[aPayer].IsMany ? " pay " : " pays ") + CalledOf(aTo).Name + " " + std::to_string(aPercent) + " of every hundred gold from now on, and there is peace between them");
}

void War::EndTribute(uint8_t aPayer, uint8_t aTo, bool aIsBroken) noexcept
{
    const auto it = m_levies.find({aPayer, aTo});
    if (it == m_levies.end())
        return;
    const bool cWasForced = it->second.IsForced;
    m_levies.erase(it);
    m_news.push_back(CalledOf(aPayer).Name + (BattleSide::All()[aPayer].IsMany ? " pay " : " pays ") + CalledOf(aTo).Name + " nothing any more");
    if (!cWasForced || !aIsBroken)
        return;
    Regard(aPayer, aTo, -25., CalledOf(aPayer).Name + " stopped paying the tribute");
    for (uint8_t other = 0; other < m_camps.size(); ++other)
    {
        if (other != aPayer && other != aTo && GetRelation(other, aTo) == Relation::kAlly)
            Regard(other, aPayer, -5., CalledOf(aPayer).Name + " broke their word to " + CalledOf(aTo).Name);
    }
    m_grudges[{aTo, aPayer}] = m_hours;
}

// ---- Envoys ------------------------------------------------------------------------------------------------------------------

// Where they find whoever decides: the ruler's place, or the place next to a player who leads them
size_t War::MeetingPlace(uint8_t aSide) const noexcept
{
    if (const auto cAt = PlayerWhoLeads(aSide))
        return PlaceNear(*cAt);
    return SeatOf(aSide);
}

// He rides like a courier, with a number of the same counter. Nobody may have seen him on the road: he's there by then all the same
uint32_t War::SendEnvoy(Demand aDemand) noexcept
{
    aDemand.Id = ++m_lastIssued;
    const size_t cFrom = SeatOf(aDemand.From), cTo = MeetingPlace(aDemand.To);
    const BattleRoad* pRoad = cFrom < BattleRoad::kPlaces && cTo < BattleRoad::kPlaces && cFrom != cTo ? BattleRoad::Of(cFrom, cTo) : nullptr;
    aDemand.Is = Demand::kRides;
    aDemand.Place = cTo;
    m_demands.push_back(aDemand);
    if (!pRoad)
    {
        EnvoyIsThere(aDemand.Id, true);
        return aDemand.Id;
    }
    m_dispatches.push_back({aDemand.Id, aDemand.From, cFrom, cTo});
    Riding riding{};
    riding.Latest = pRoad->GetLength() / (kEnvoyPace * std::max(m_rules.Road.Pace, 1.)) + kEnvoyLate;
    riding.To = cTo;
    riding.Side = aDemand.From;
    riding.From = cFrom;
    m_riding[aDemand.Id] = riding;
    return aDemand.Id;
}

bool War::IsEnvoy(uint32_t aOrder) const noexcept
{
    return std::any_of(m_demands.begin(), m_demands.end(), [&](const Demand& acDemand) { return acDemand.Id == aOrder && acDemand.Is == Demand::kRides; });
}

void War::EnvoyIsThere(uint32_t aOrder, bool aIsThere) noexcept
{
    const auto it = std::find_if(m_demands.begin(), m_demands.end(), [&](const Demand& acDemand) { return acDemand.Id == aOrder; });
    if (it == m_demands.end() || it->Is != Demand::kRides)
        return;
    if (!aIsThere)
    {
        CloseDemand(*it, Demand::kLost, it->IsCall ? "the courier never arrived" : "the envoy was killed on the road");
        m_news.push_back((it->IsCall ? "the courier of " : "the envoy of ") + CalledOf(it->From).Name + " to " + CalledOf(it->To).Name + " never got there" + (it->IsCall ? ", they don't hear of the war" : ""));
        return;
    }
    it->Is = Demand::kWaits;
    it->Seconds = (it->IsCall ? kCallWaitsFor : kWaitsFor) * 180.; // three minutes are an hour
    if (it->IsCall)
    {
        m_news.push_back("a courier of " + CalledOf(it->From).Name + " has come to " + CalledOf(it->To).Name + (it->Place < BattleRoad::kPlaces ? std::string(", at ") + NameOf(it->Place) : ""));
        return;
    }
    const std::string cWho = it->HasLeader ? TitleOf(it->From) + " himself" : "an envoy of " + CalledOf(it->From).Name;
    m_news.push_back(cWho + " has come to " + CalledOf(it->To).Name + (it->IsOffer ? " and offers " : " and demands ") + std::to_string(it->Percent) + " of every hundred gold " + (it->IsOffer ? "so that it ends" : "as tribute") + (it->Place < BattleRoad::kPlaces ? std::string(", at ") + NameOf(it->Place) : ""));
}

void War::CloseDemand(Demand& aDemand, Demand::State aHow, const std::string& acAnswer) noexcept
{
    aDemand.Is = aHow;
    aDemand.Answer = acAnswer;
    aDemand.Seconds = 0.;
    aDemand.OverAt = m_hours;
    if (!aDemand.IsCall)
        m_demandedAt[{aDemand.From, aDemand.To}] = m_hours;
}

// ---- Asking and answering ----------------------------------------------------------------------------------------------------

bool War::MayDemand(uint8_t aSide, uint8_t aOther, std::string& aWhyNot) const noexcept
{
    const auto cNo = [&](const std::string& acWhy) { return aWhyNot = acWhy, false; };
    if (aSide >= m_camps.size() || aOther >= m_camps.size() || aSide == aOther)
        return cNo("there is no such side");
    if (!m_treasury.IsOn())
        return cNo("nobody has any gold");
    if (IsBeaten(aSide))
        return cNo("you have no land left");
    if (IsBeaten(aOther))
        return cNo("nobody is left who could pay");
    if (GetRelation(aSide, aOther) == Relation::kAlly)
        return cNo("they stand with you");
    if (IsSubdued(aSide, aOther))
        return cNo(PartOf(aOther, aSide) ? "they pay you already" : "you pay them yourself");
    if (std::any_of(m_demands.begin(), m_demands.end(), [&](const Demand& acDemand) { return !acDemand.IsCall && acDemand.Is <= Demand::kWaits && std::minmax(acDemand.From, acDemand.To) == std::minmax(aSide, aOther); }))
        return cNo("an envoy is on the way between you already");
    if (PowerOf(aOther) > kWeaker * PowerOf(aSide))
        return cNo("they are too strong to pay anybody");
    if (const auto it = m_demandedAt.find({aSide, aOther}); it != m_demandedAt.end())
    {
        const auto cWound = m_wounds.find({aOther, aSide});
        const bool cHasTaken = cWound != m_wounds.end() && cWound->second.TookAt > it->second;
        if (const double cLeft = (cHasTaken ? kPresses : kAsksAgain) - (m_hours - it->second); cLeft > 0.)
            return cNo("they gave their answer. Take a place of theirs, or wait " + std::to_string(std::max(1l, std::lround(cLeft / 24.))) + " days");
    }
    aWhyNot.clear();
    return true;
}

uint32_t War::DemandTribute(uint8_t aSide, uint8_t aOther, uint8_t aPercent, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    if (aPercent < kLeastPart || aPercent > kMostPart)
        return aWhyNot = "tribute is 10 to 30 of every hundred gold", 0;
    if (!MayDemand(aSide, aOther, aWhyNot))
        return 0;
    if (!acPlayer.empty())
        m_played.insert(aSide);
    Demand demand{};
    demand.From = aSide;
    demand.To = aOther;
    demand.Percent = aPercent;
    m_news.push_back((acPlayer.empty() ? SpeakerName(aSide) : acPlayer + " for " + CalledOf(aSide).Name) + " demands tribute from " + CalledOf(aOther).Name + ", " + std::to_string(aPercent) + " of every hundred gold");
    return SendEnvoy(demand);
}

uint32_t War::DemandInPerson(uint8_t aSide, uint8_t aOther, uint8_t aPercent, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const uint32_t cId = DemandTribute(aSide, aOther, aPercent, acPlayer, aWhyNot);
    if (cId)
        StaysHome(cId);
    return cId;
}

// The envoy who would have gone stays at home, his leader says it himself
void War::StaysHome(uint32_t aDemand) noexcept
{
    std::erase_if(m_dispatches, [&](const auto& acDispatch) { return acDispatch.Order == aDemand; });
    m_riding.erase(aDemand);
    if (IsEnvoy(aDemand))
        EnvoyIsThere(aDemand, true);
}

bool War::AnswerDemand(uint32_t aId, bool aIsYes, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const auto it = std::find_if(m_demands.begin(), m_demands.end(), [&](const Demand& acDemand) { return acDemand.Id == aId; });
    if (it == m_demands.end() || it->Is > Demand::kWaits)
        return aWhyNot = "that was answered already", false;
    if (it->Is == Demand::kRides)
        return aWhyNot = "their envoy isn't here yet", false;
    aWhyNot.clear();
    Settled(*it, aIsYes, acPlayer.empty() ? SpeakerName(it->To) : acPlayer);
    return true;
}

void War::Settled(Demand& aDemand, bool aIsYes, const std::string& acWho) noexcept
{
    if (aDemand.IsCall)
        return SettleCall(aDemand, aIsYes, acWho);
    const uint8_t cFrom = aDemand.From, cTo = aDemand.To, cPercent = aDemand.Percent;
    const uint8_t cPayer = aDemand.IsOffer ? cFrom : cTo, cTaker = aDemand.IsOffer ? cTo : cFrom;
    if (aIsYes && (IsBeaten(cPayer) || IsBeaten(cTaker)))
    {
        CloseDemand(aDemand, Demand::kLost, "it is too late for that");
        return;
    }
    if (aIsYes)
    {
        CloseDemand(aDemand, Demand::kYes, aDemand.IsOffer ? "there is peace, and they pay" : "they will pay");
        m_news.push_back(acWho + " says yes to " + CalledOf(cFrom).Name);
        BeginTribute(cPayer, cTaker, cPercent);
        return;
    }
    CloseDemand(aDemand, Demand::kNo, aDemand.IsOffer ? "they want your land, not your gold" : "they would rather fight");
    m_news.push_back(acWho + " says no to " + CalledOf(cFrom).Name);
    if (aDemand.IsOffer)
    {
        Regard(cFrom, cTo, -5., CalledOf(cTo).Name + " turned down an offer of peace");
        return;
    }
    Regard(cFrom, cTo, -5. - cPercent / 3., CalledOf(cFrom).Name + " demanded tribute");
    m_grudges[{cTo, cFrom}] = m_hours;
    m_grudges[{cFrom, cTo}] = m_hours;
    // He calls others to attack whoever asked for it, when they see a chance together. Between leaders it isn't always war at once
    if (IsLedByPlayer(cTo) || BattleSide::All()[cTo].Decides || !m_campaigns.empty())
        return;
    const auto cDice = [&] { return std::uniform_real_distribution<double>(0., 1.)(m_random); };
    const bool cIsPlayer = IsLedByPlayer(cFrom);
    if (!cIsPlayer && (m_hours < m_quietUntil || cDice() >= kWarAfterNo))
        return;
    const std::string cHis = CalledOf(cTo).Name;
    if (!BattleSide::All()[cTo].IsPeaceful && (cIsPlayer || (CanMuster(cTo) && ChanceAgainst(cTo, cFrom) >= 0.25))) // whoever a player presses asks others right away, however weak he is alone
        BeginCampaign(cTo, cFrom, "they won't pay tribute", false);
    else if (!cIsPlayer && !BattleSide::All()[cFrom].IsPeaceful && CanMuster(cFrom))
        BeginCampaign(cFrom, cTo, cHis + " wouldn't pay tribute", false);
}

double War::BowsTo(uint8_t aSide, uint8_t aTo, uint8_t aPercent) const noexcept
{
    if (BattleSide::All()[aSide].Decides) // he bows to nobody
        return 0.;
    const auto it = m_wounds.find({aSide, aTo});
    const double cTaken = it == m_wounds.end() || m_hours - it->second.TookAt > 240. ? 0. : std::min(3u, it->second.Places);
    return Relents(aSide, aTo) * std::clamp(0.03 + 0.12 * cTaken + 0.9 * std::max(0., DespairOf(aSide) - 0.45) - 0.01 * (aPercent - kLeastPart), 0.01, 0.9);
}

bool War::SendGold(uint8_t aSide, uint8_t aOther, double aGold, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const double cGold = std::floor(Clean(aGold));
    if (aSide >= m_camps.size() || aOther >= m_camps.size() || aSide == aOther)
        return aWhyNot = "there is no such side", false;
    if (IsBeaten(aOther))
        return aWhyNot = "nobody is left who could take it", false;
    if (cGold < 1.)
        return aWhyNot = "that is no gift", false;
    if (!Give(aSide, aOther, cGold))
        return aWhyNot = "the war chest doesn't hold that much", false;
    // What it means to them goes by what they earn, and a week of gifts doesn't make a friend of everybody
    Gifts& gifts = m_gifts[{aSide, aOther}];
    if (m_hours - gifts.Since > kGiftWeek)
        gifts = {m_hours, 0.};
    const double cPoints = std::min(std::max(0., kGiftMost - gifts.Points), std::min(15., 40. * cGold / std::max(EarnsOf(aOther), 300.)));
    gifts.Points += cPoints;
    if (!acPlayer.empty()) // they know who sent it
        AddStanding(aOther, acPlayer, GiftPoints(aOther, acPlayer, cGold));
    m_news.push_back((acPlayer.empty() ? SpeakerName(aSide) : acPlayer) + " sends " + CalledOf(aOther).Name + " " + std::to_string(std::lround(cGold)) + " gold");
    Regard(aSide, aOther, cPoints, CalledOf(aSide).Name + " sent " + CalledOf(aOther).Name + " gold");
    aWhyNot.clear();
    return true;
}

bool War::PayTax(uint8_t aSide, uint8_t aOther, uint8_t aPercent, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    if (aSide >= m_camps.size() || aOther >= m_camps.size() || aSide == aOther)
        return aWhyNot = "there is no such side", false;
    aWhyNot.clear();
    const auto it = m_levies.find({aSide, aOther});
    if (!aPercent)
    {
        if (it == m_levies.end())
            return aWhyNot = "you pay them nothing", false;
        EndTribute(aSide, aOther, true);
        return true;
    }
    if (aPercent < kLeastPart || aPercent > kMostPart)
        return aWhyNot = "tax is 10 to 30 of every hundred gold", false;
    if (IsBeaten(aOther))
        return aWhyNot = "nobody is left who could take it", false;
    if (it != m_levies.end())
    {
        if (it->second.IsForced && aPercent < it->second.Percent)
            return aWhyNot = "they demand " + std::to_string(it->second.Percent), false;
        it->second.Percent = aPercent;
        return true;
    }
    uint32_t all = aPercent;
    for (const auto& [pair, levy] : m_levies)
        all += pair.first == aSide ? levy.Percent : 0u;
    if (all > 90)
        return aWhyNot = "you'd have nothing left", false;
    m_levies[{aSide, aOther}] = Levy{aPercent, false, m_hours};
    m_news.push_back((acPlayer.empty() ? SpeakerName(aSide) : acPlayer) + " pays " + CalledOf(aOther).Name + " " + std::to_string(aPercent) + " of every hundred gold as tax");
    return true;
}

bool War::AskFor(uint8_t aSide, uint8_t aOther, Relation aWants, const std::string& acPlayer, std::string& aAnswer) noexcept
{
    if (aSide >= m_camps.size() || aOther >= m_camps.size() || aSide == aOther)
        return aAnswer = "there is no such side", false;
    if (!acPlayer.empty() && IsLedByPlayer(aOther) && aWants != Relation::kEnemy)
        return aAnswer = "somebody plays them, ask that player", false;
    // Peace asked of a friend would end the friendship, and of somebody who only stands with them for now it would come for nothing
    if (aWants != Relation::kEnemy && GetRelation(aSide, aOther) == Relation::kAlly)
        return aAnswer = "you stand together already", false;
    if (aWants == Relation::kNeutral && GetRelation(aSide, aOther) == Relation::kNeutral)
        return aAnswer = "there is no war between you", false;
    if (aWants == Relation::kEnemy)
    {
        EndTribute(aSide, aOther, true);
    }
    const uint32_t cNumber = 0xFFFFFFFF; // its own, nobody asks for it later
    m_replies.erase(cNumber);
    const Reply cReply = Propose(cNumber, aSide, aOther, aWants);
    m_replies.erase(cNumber);
    aAnswer = cReply.Why;
    if (cReply.IsYes && m_rules.Diplomacy && aWants == Relation::kEnemy)
        BeginCampaign(aSide, aOther, {}, !acPlayer.empty());
    else if (cReply.IsYes && aWants == Relation::kNeutral && Shares(aSide, aOther, false))
        BondOf(aSide, aOther).TruceUntil = m_hours + 96.;
    if (cReply.IsYes && aWants != Relation::kEnemy)
        Remember(aSide, aOther, aWants == Relation::kAlly ? "they agreed to stand together" : "they agreed on peace", 0.);
    return cReply.IsYes;
}

// Who came to help somebody else is thanked for what he really did there: for the men who fought, those who fell, and when it held
void War::Thank(uint8_t aHelper, uint8_t aSide, size_t aPlace, uint32_t aFought, uint32_t aFell, bool aHasHeld) noexcept
{
    if (aHelper >= m_camps.size() || aSide >= m_camps.size() || aHelper == aSide || aPlace >= BattleRoad::kPlaces || !aFought)
        return;
    Regard(aHelper, aSide, std::min(6., aFought / 10.) + std::min(5., aFell / 4.) + (aHasHeld ? 2. : 0.), std::to_string(aFought) + " men of " + CalledOf(aHelper).Name + " fought for " + NameOf(aPlace) + (aFell ? ", " + std::to_string(aFell) + " fell" : ""));
}

// What a side asks for the leader of another one who sits in its jail: the more they like each other the less
double War::RansomFor(uint8_t aLeaderOf, uint8_t aHolder, double aUsual) const noexcept
{
    return std::round(aUsual * std::clamp(1. - GetFeelings(aLeaderOf, aHolder) / 200., 0.6, 1.5) / 10.) * 10.;
}

// And whether whoever speaks for the holder takes it. A side that a player leads isn't asked here
bool War::TakesRansom(uint8_t aLeaderOf, uint8_t aHolder) noexcept
{
    if (aLeaderOf >= m_camps.size() || aHolder >= m_camps.size())
        return false;
    const double cIsPoor = m_treasury.Of(aHolder).Chest < 10. * m_treasury.PriceOf(aHolder) ? 0.25 : 0.;
    const bool cIsYes = std::uniform_real_distribution<double>(0., 1.)(m_random) < std::clamp(0.6 + GetFeelings(aLeaderOf, aHolder) / 200. + cIsPoor, 0.15, 0.95);
    m_news.push_back(SpeakerName(aHolder) + (cIsYes ? " takes" : " doesn't take") + " the ransom for the leader of " + CalledOf(aLeaderOf).Name);
    return cIsYes;
}

// ---- What leaders do by themselves -----------------------------------------------------------------------------------------------

void War::ThinkOfTribute(uint8_t aSide) noexcept
{
    const BattleSide& side = BattleSide::All()[aSide];
    if (!m_camps[aSide].IsAwake || side.Decides || IsBeaten(aSide) || IsLedByPlayer(aSide))
        return;
    const auto cDice = [&] { return std::uniform_real_distribution<double>(0., 1.)(m_random); };
    const double cDespair = DespairOf(aSide);
    std::string why;
    if (cDespair < kNoHope)
        m_gloom.erase(aSide);
    else
        m_gloom.emplace(aSide, m_hours);
    // No hope for days: he offers to pay whoever hurts them most
    if (const auto cGloom = m_gloom.find(aSide); cGloom != m_gloom.end() && m_hours - cGloom->second >= kGivesInAfter)
    {
        std::optional<uint8_t> worst;
        for (uint8_t other = 0; other < m_camps.size(); ++other)
        {
            if (other == aSide || BattleSide::All()[other].Decides || IsBeaten(other) || GetRelation(aSide, other) != Relation::kEnemy || HasSworn(aSide, other) || PowerOf(other) < 1.5 * PowerOf(aSide) || WoundsOf(aSide, other) < 0.2)
                continue;
            if (const auto it = m_demandedAt.find({aSide, other}); it != m_demandedAt.end() && m_hours - it->second < kAsksAgain)
                continue;
            if (std::any_of(m_demands.begin(), m_demands.end(), [&](const Demand& acDemand) { return !acDemand.IsCall && acDemand.Is <= Demand::kWaits && std::minmax(acDemand.From, acDemand.To) == std::minmax(aSide, other); }))
                continue;
            if (!worst || WoundsOf(aSide, other) > WoundsOf(aSide, *worst))
                worst = other;
        }
        if (worst)
        {
            Demand offer{};
            offer.From = aSide;
            offer.To = *worst;
            offer.IsOffer = true;
            offer.Percent = static_cast<uint8_t>(cDespair > 0.9 ? 30 : cDespair > 0.8 ? 20 : 10);
            offer.HasLeader = SpeakerOf(aSide) == Voice::kLeader && cDice() < 0.4;
            m_news.push_back((offer.HasLeader ? TitleOf(aSide) + " sees no hope any more and goes to " : SpeakerName(aSide) + " sees no hope any more and sends somebody to ") + CalledOf(*worst).Name);
            SendEnvoy(offer);
            return;
        }
    }
    // Whoever is strong asks one of the weak ones, not every day
    if (!side.IsPeaceful && cDespair < 0.4 && m_campaigns.empty() && m_hours >= m_quietUntil && m_quietUntil >= 0. && cDice() < 0.25)
    {
        std::vector<std::pair<double, uint8_t>> weak;
        for (uint8_t other = 0; other < m_camps.size(); ++other)
        {
            if (other == aSide || BattleSide::All()[other].Decides || !m_camps[other].IsAwake || !MayDemand(aSide, other, why))
                continue;
            const auto cWound = m_wounds.find({other, aSide});
            const bool cHasBled = cWound != m_wounds.end() && m_hours - cWound->second.TookAt < 240.;
            if (GetRelation(aSide, other) != Relation::kEnemy && !cHasBled) // nobody who did them no harm
                continue;
            weak.emplace_back((cHasBled ? 2. : 1.) * PowerOf(aSide) / PowerOf(other), other);
        }
        if (!weak.empty())
        {
            const auto [cTimes, cWho] = *std::max_element(weak.begin(), weak.end());
            DemandTribute(aSide, cWho, static_cast<uint8_t>(std::clamp(10 + 5 * static_cast<int>(cTimes / 3.), kLeastPart, kMostPart)), {}, why);
        }
    }
    // Whoever has paid for long and has hope again stops
    std::vector<uint8_t> stops;
    for (const auto& [pair, levy] : m_levies)
    {
        if (pair.first == aSide && levy.IsForced && ((m_hours - levy.Since > 240. && cDice() < 0.06 * (1. - cDespair)) || (m_hours - levy.Since > 72. && PowerOf(aSide) > 0.8 * PowerOf(pair.second) && cDice() < 0.3)))
            stops.push_back(pair.second);
    }
    for (const uint8_t to : stops)
        EndTribute(aSide, to, true);
    // And somebody rich helps a friend who is in trouble
    if (const double cPrice = m_treasury.PriceOf(aSide); m_treasury.Of(aSide).Chest > 16. * cPrice && cDice() < 0.3)
    {
        for (uint8_t other = 0; other < m_camps.size(); ++other)
        {
            if (other == aSide || IsBeaten(other) || GetRelation(aSide, other) != Relation::kAlly || m_treasury.Of(other).Chest > 6. * m_treasury.PriceOf(other) || DespairOf(other) < 0.4)
                continue;
            SendGold(aSide, other, m_treasury.Of(aSide).Chest * 0.2, {}, why);
            break;
        }
    }
}

// Once in a day of the game: what time does to it, taxes that somebody pays of his own will, trade
void War::DayOfTalks() noexcept
{
    const auto& sides = BattleSide::All();
    for (auto& [pair, levy] : m_levies)
    {
        if (levy.Today >= 1.)
            m_news.push_back(CalledOf(pair.first).Name + " paid " + CalledOf(pair.second).Name + " " + std::to_string(std::lround(levy.Today)) + " gold today");
        levy.Today = 0.;
    }
    for (const auto& [pair, levy] : std::map(m_levies))
    {
        if (!levy.IsForced && GetFeelings(pair.first, pair.second) < 80.)
            Regard(pair.first, pair.second, levy.Percent / 10., CalledOf(pair.first).Name + " pays them tax");
    }
    std::vector<std::vector<size_t>> held(sides.size());
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
    {
        if (const auto cHolder = HolderOf(i))
            held[*cHolder].push_back(i);
    }
    const auto cAreNeighbours = [&](uint8_t aOne, uint8_t aOther) {
        for (const size_t cFrom : held[aOne])
        {
            for (const size_t cTo : held[aOther])
            {
                if (const BattleRoad* pRoad = BattleRoad::Of(cFrom, cTo); pRoad && pRoad->GetLength() / std::max(m_rules.Road.Pace, 1.) < 900.)
                    return true;
            }
        }
        return false;
    };
    for (uint8_t one = 0; one < sides.size(); ++one)
    {
        for (uint8_t other = one + 1; other < sides.size(); ++other)
        {
            if (IsBeaten(one) || IsBeaten(other))
                continue;
            if (AreArchFoes(one, other)) // whatever happened between them, it doesn't last
            {
                if (const double cIs = GetFeelings(one, other); cIs > kArchFoes && !Shares(one, other, true))
                    ChangeFeelings(one, other, std::max(kArchSinks, kArchFoes - cIs));
                continue;
            }
            const auto cStruck = [&](uint8_t aBy, uint8_t aWhom) {
                const auto it = m_struck.find({aBy, aWhom});
                return it != m_struck.end() && m_hours - it->second < 96.;
            };
            const double cIs = GetFeelings(one, other);
            const bool cIsQuiet = !cStruck(one, other) && !cStruck(other, one);
            const bool cWereBorn = (sides[one].Enemies & 1u << other) || (sides[other].Enemies & 1u << one); // it's in their blood
            if (cIsQuiet && cIs < (cWereBorn ? -45. : 0.))
                ChangeFeelings(one, other, 1.);
            else if (cIsQuiet && BondBetween(one, other).Is == Relation::kNeutral && cIs < 25. && cIs >= 0. && cAreNeighbours(one, other))
                Regard(one, other, 1., "they trade with each other");
        }
    }
}

void War::Negotiate(double aHours) noexcept
{
    if (!m_rules.Diplomacy || !m_treasury.IsOn())
        return;
    // What was answered long ago nobody needs any more
    std::erase_if(m_demands, [&](const Demand& acDemand) { return acDemand.Is > Demand::kWaits && m_hours - acDemand.OverAt > kKeepsAnswer; });
    std::erase_if(m_grudges, [&](const auto& acGrudge) { return m_hours - acGrudge.second > 240.; });
    std::erase_if(m_wounds, [&](const auto& acWound) { return m_hours - acWound.second.At > 6. * kWoundsHeal; });
    for (auto it = m_levies.begin(); it != m_levies.end();)
    {
        const auto [cPayer, cTo] = (it++)->first;
        if (IsBeaten(cPayer) || IsBeaten(cTo))
            EndTribute(cPayer, cTo, false);
    }
    const double cBefore = std::exchange(m_talksAt, m_talksAt < 0. ? m_hours : m_talksAt + aHours);
    if (cBefore < 0.)
        return;
    // One leader after the other, so they don't all think of it in the same minute
    for (double hour = std::floor(cBefore) + 1.; hour <= m_talksAt + kTiny && hour <= std::floor(cBefore) + 48.; hour += 1.)
    {
        const auto cHour = static_cast<uint64_t>(hour) % 24;
        if (cHour == 0)
            DayOfTalks();
        WatchCampaigns();
        WatchPacts();
        ThinkOfBands();
        ThinkOfWar();
        ThinkOfVotes();
        for (uint8_t side = 0; side < m_camps.size(); ++side)
        {
            if ((side * 5u + 1u) % 24 == cHour)
                ThinkOfTribute(side);
        }
    }
}

// Every second somebody plays
void War::WatchEnvoys(double aSeconds) noexcept
{
    WatchPolls(aSeconds);
    std::vector<uint32_t> late;
    for (Demand& demand : m_demands)
    {
        if (demand.Is == Demand::kWaits && ((demand.Seconds -= aSeconds) <= 0. || !IsLedByPlayer(demand.To)))
            late.push_back(demand.Id);
    }
    for (const uint32_t id : late)
    {
        const auto it = std::find_if(m_demands.begin(), m_demands.end(), [&](const Demand& acDemand) { return acDemand.Id == id; });
        if (it == m_demands.end() || it->Is != Demand::kWaits)
            continue;
        // Nobody said anything. Gold that is offered the second in command takes by himself while no commander is there
        if (IsLedByPlayer(it->To) && (!it->IsOffer || PlayerWhoLeads(it->To)))
        {
            Settled(*it, false, CalledOf(it->To).Name);
            continue;
        }
        // An offer of gold is seldom turned down, a demand often
        const double cYes = it->IsCall ? JoinChance(*it) : it->IsOffer ? (BattleSide::All()[it->To].Decides ? 0.5 : 0.8) * Relents(it->To, it->From) : BowsTo(it->To, it->From, it->Percent);
        Settled(*it, std::uniform_real_distribution<double>(0., 1.)(m_random) < cYes, SpeakerName(it->To));
    }
}

// ---- For the War Table ------------------------------------------------------------------------------------------------------------

std::vector<War::Tie> War::TiesOf(uint8_t aSide) const noexcept
{
    std::vector<Tie> ties;
    if (aSide >= m_camps.size())
        return ties;
    const double cOurs = PowerOf(aSide);
    for (uint8_t other = 0; other < m_camps.size(); ++other)
    {
        if (other == aSide || IsBeaten(other))
            continue;
        Tie tie{};
        tie.Other = other;
        tie.Points = GetFeelings(aSide, other);
        tie.Is = GetRelation(aSide, other);
        if (const auto it = m_deeds.find(std::minmax(aSide, other)); it != m_deeds.end())
        {
            tie.Why = it->second;
            for (Deed& deed : tie.Why)
                deed.Hours = m_hours - deed.Hours;
        }
        if (AreArchFoes(aSide, other))
            tie.Why.push_back({"sworn enemies from the very start", kArchFoes, m_hours});
        // Friends tell, and so does whoever pays. Of the others only what a spy has seen
        const bool cIsKnown = tie.Is == Relation::kAlly || IsSubdued(aSide, other) || (SeatOf(other) < BattleRoad::kPlaces && Watches(aSide, SeatOf(other)));
        tie.Earns = cIsKnown ? EarnsOf(other) : -1.;
        tie.Might = PowerOf(other) / cOurs;
        tie.TheyPay = PartOf(other, aSide);
        tie.WePay = PartOf(aSide, other);
        const auto cMust = [&](uint8_t aPayer, uint8_t aTo) {
            const auto it = m_levies.find({aPayer, aTo});
            return it != m_levies.end() && it->second.IsForced;
        };
        tie.TheyMust = cMust(other, aSide);
        tie.WeMust = cMust(aSide, other);
        tie.Truce = std::max({0., BondBetween(aSide, other).TruceUntil - m_hours, TreatyWith(aSide, other), PactFor(aSide, other)});
        tie.Against = CauseOf(aSide, other) ? static_cast<int>(*CauseOf(aSide, other)) : -1;
        tie.CanDemand = MayDemand(aSide, other, tie.WhyNot);
        ties.push_back(std::move(tie));
    }
    return ties;
}

std::vector<War::Demand> War::DemandsOf(uint8_t aSide) const noexcept
{
    std::vector<Demand> all;
    for (const Demand& demand : m_demands)
    {
        if (demand.From == aSide || (demand.To == aSide && demand.Is != Demand::kRides)) // nobody knows of him before he's there
        {
            all.push_back(demand);
            if (const auto it = m_riding.find(demand.Id); demand.Is == Demand::kRides && it != m_riding.end())
                all.back().Seconds = std::max(0., it->second.Latest);
        }
    }
    return all;
}

// ---- The saved world -----------------------------------------------------------------------------------------------------------------

std::string War::WriteTalks() const noexcept
{
    const auto& sides = BattleSide::All();
    const auto cNumber = [](double aValue) { return std::to_string(std::llround(aValue * 100.) / 100.); };
    std::string text = "talks " + cNumber(m_talksAt) + "\narchfoes 1\n";
    for (const auto& [pair, levy] : m_levies)
        text += std::string("levy ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + std::to_string(levy.Percent) + (levy.IsForced ? " 1 " : " 0 ") + cNumber(levy.Since) + " " + cNumber(levy.Paid) + " " + cNumber(levy.Today) + "\n";
    for (const Demand& demand : m_demands)
        text += "demand " + std::to_string(demand.Id) + " " + sides[demand.From].cpKey + " " + sides[demand.To].cpKey + " " + std::to_string(demand.Percent) + (demand.IsCall ? " 2" : demand.IsOffer ? " 1" : " 0") + (demand.HasLeader ? " 1 " : " 0 ") + std::to_string(static_cast<int>(demand.Is)) + " " + cNumber(demand.Seconds) + " " + cNumber(demand.OverAt) + " " + std::to_string(demand.Place) + " " + sides[demand.IsCall ? demand.Against : demand.To].cpKey + (demand.ToDefend ? " 1 " : " 0 ") + cNumber(demand.Gold) + " " + demand.Answer + "\n";
    for (const auto& [pair, at] : m_demandedAt)
        text += m_hours - at < kAsksAgain ? std::string("demanded ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + cNumber(at) + "\n" : std::string();
    for (const auto& [pair, wound] : m_wounds)
        text += std::string("wound ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + cNumber(wound.Deep) + " " + cNumber(wound.At) + " " + std::to_string(wound.Places) + " " + cNumber(wound.TookAt) + "\n";
    for (const auto& [side, since] : m_gloom)
        text += std::string("gloom ") + sides[side].cpKey + " " + cNumber(since) + "\n";
    for (const auto& [pair, gifts] : m_gifts)
        text += m_hours - gifts.Since < kGiftWeek ? std::string("gifts ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + cNumber(gifts.Since) + " " + cNumber(gifts.Points) + "\n" : std::string();
    for (const auto& [pair, deeds] : m_deeds)
    {
        for (const Deed& deed : deeds)
            text += m_hours - deed.Hours < kDeedsLast ? std::string("deed ") + sides[pair.first].cpKey + " " + sides[pair.second].cpKey + " " + cNumber(deed.By) + " " + cNumber(deed.Hours) + " " + deed.Why + "\n" : std::string();
    }
    return text + WriteCampaigns() + WriteBands() + WriteVotes();
}

bool War::ReadTalks(const std::vector<std::string>& acWords) noexcept
{
    const auto& word = acWords;
    if (word.empty())
        return false;
    const std::string& what = word[0];
    if (what == "archfoes")
        return m_hasArchFoes = true;
    const auto cSide = [&](size_t aAt) { return aAt < word.size() ? BattleSide::Find(word[aAt]) : BattleSide::All().size(); };
    const auto cNumber = [&](size_t aAt) {
        const double cValue = aAt < word.size() ? std::strtod(word[aAt].c_str(), nullptr) : 0.;
        return std::isfinite(cValue) ? cValue : 0.;
    };
    const auto cRest = [&](size_t aFrom) {
        std::string text;
        for (size_t i = aFrom; i < word.size(); ++i)
            text += (text.empty() ? "" : " ") + word[i];
        return text;
    };
    if (what == "talks")
    {
        m_talksAt = cNumber(1);
        return true;
    }
    if (what == "gloom")
    {
        if (cSide(1) < BattleSide::All().size())
            m_gloom[static_cast<uint8_t>(cSide(1))] = cNumber(2);
        return true;
    }
    if (ReadCampaigns(word) || ReadBands(word) || ReadVotes(word))
        return true;
    const size_t cNone = BattleSide::All().size(), cFirst = what == "demand" ? 2 : 1, cOne = cSide(cFirst), cOther = cSide(cFirst + 1);
    const bool cIsOurs = what == "levy" || what == "demand" || what == "demanded" || what == "wound" || what == "gifts" || what == "deed";
    if (!cIsOurs)
        return false;
    if (cOne == cNone || cOther == cNone || cOne == cOther)
        return true;
    const std::pair<uint8_t, uint8_t> cPair{static_cast<uint8_t>(cOne), static_cast<uint8_t>(cOther)};
    if (what == "levy" && word.size() >= 8)
        m_levies[cPair] = Levy{static_cast<uint8_t>(std::clamp(cNumber(3), 10., 30.)), word[4] == "1", cNumber(5), Clean(cNumber(6)), Clean(cNumber(7))};
    else if (what == "demand" && word.size() >= 14)
    {
        Demand demand{};
        demand.Id = static_cast<uint32_t>(std::strtoul(word[1].c_str(), nullptr, 10));
        demand.From = cPair.first;
        demand.To = cPair.second;
        demand.Percent = static_cast<uint8_t>(std::clamp(cNumber(4), 10., 30.));
        demand.IsOffer = word[5] == "1";
        demand.IsCall = word[5] == "2";
        demand.HasLeader = word[6] == "1";
        demand.Is = static_cast<Demand::State>(std::clamp(static_cast<int>(cNumber(7)), 0, static_cast<int>(Demand::kLost)));
        demand.Seconds = Clean(cNumber(8));
        demand.OverAt = cNumber(9);
        demand.Place = std::min<size_t>(static_cast<size_t>(Clean(cNumber(10))), BattleRoad::kPlaces);
        demand.Against = cSide(11) < cNone ? static_cast<uint8_t>(cSide(11)) : uint8_t{0};
        demand.ToDefend = word[12] == "1";
        demand.Gold = Clean(cNumber(13));
        demand.Answer = cRest(14);
        // Whoever was on the road when the server stopped needs one more minute, and nobody else gets his number
        m_lastIssued = std::max(m_lastIssued, demand.Id);
        if (demand.Is == Demand::kRides)
            m_riding[demand.Id] = Riding{60., demand.Place, 0, demand.From, SeatOf(demand.From), std::nullopt};
        m_demands.push_back(demand);
    }
    else if (what == "demanded")
        m_demandedAt[cPair] = cNumber(3);
    else if (what == "wound" && word.size() >= 7)
        m_wounds[cPair] = {std::clamp(cNumber(3), 0., 4.), cNumber(4), static_cast<uint32_t>(Clean(cNumber(5))), cNumber(6)};
    else if (what == "gifts")
        m_gifts[cPair] = {cNumber(3), std::clamp(cNumber(4), 0., kGiftMost)};
    else if (what == "deed" && word.size() >= 6)
    {
        auto& deeds = m_deeds[std::minmax(cPair.first, cPair.second)];
        if (deeds.size() < kMostDeeds)
            deeds.push_back({cRest(5), cNumber(3), cNumber(4)});
    }
    return true;
}
