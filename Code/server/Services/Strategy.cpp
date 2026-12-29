#include "War.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

// 29/12: "the AI faction leaders have to be super good at strategizing on this. They have to know when to defend/attack/
// recruit more troops, pick the ones it wants for the battle to maximize damage or health or defenses". Every leader who plays by
// himself looks at the map once in a while: who is coming, who can help in time, what kind of soldiers each place should turn out,
// and where the gold is better spent. A side that a player gives orders to is left alone.
namespace
{
using Mix = std::array<uint8_t, 6>; // of shield, sword, greatsword, bow, mage and elite, as War::SetMix takes them

// What one of each is worth when he attacks, when he holds a place, and what he costs
constexpr std::array<double, 6> kHits{0.6, 1.0, 1.5, 1.1, 1.7, 2.0};
constexpr std::array<double, 6> kStands{1.7, 1.0, 0.7, 1.3, 0.9, 1.9};
constexpr std::array<double, 6> kCosts{1.0, 0.8, 1.15, 0.95, 1.7, 2.4};
// What comes out as long as nobody says anything, with and without mages
constexpr Mix kUsual{18, 12, 12, 18, 30, 10}, kUsualPlain{27, 18, 18, 27, 0, 10};
constexpr Mix kDefence{40, 5, 0, 35, 10, 10}, kDefencePlain{45, 10, 0, 35, 0, 10};
constexpr Mix kAssault{10, 0, 30, 10, 40, 10}, kAssaultPlain{10, 10, 60, 10, 0, 10};
constexpr Mix kCheap{30, 45, 0, 25, 0, 0}; // many for the money

constexpr double kThinks = 45.;    // seconds until a leader looks again
constexpr double kSees = 1200.;    // so long before they arrive everybody knows of an army
constexpr double kFront = 900.;    // an enemy so many seconds on foot away makes a place a front
constexpr double kStillHelps = 400.; // whoever gets there this long after the enemy is still in time
constexpr double kSafe = 1.5;      // so much stronger than those who come, counting the walls
constexpr double kPoor = 6., kRich = 16.; // the war chest, in soldiers
constexpr uint32_t kLeast = 5;     // nobody sends fewer
constexpr double kWalksFrom = 16., kWalksMost = 24.; // of those who can leave a place at the border half patrol the road the enemy would come on
constexpr int kHelpersAtOnce = 3;

double Weighted(const Mix& acMix, const std::array<double, 6>& acOf, bool aHasMages) noexcept
{
    double sum = 0., weight = 0.;
    for (size_t i = 0; i < acMix.size(); ++i)
    {
        if (i == 4 && !aHasMages)
            continue;
        sum += acMix[i] * acOf[i];
        weight += acMix[i];
    }
    return weight > 0. ? sum / weight : 0.;
}

// Compared with what comes out by itself, so that a side nobody has told anything stays as it was
double Compared(uint8_t aSide, const Mix& acMix, const std::array<double, 6>& acOf) noexcept
{
    const bool cHasMages = BattleSide::All()[aSide].HasMages;
    const double cOf = Weighted(acMix, acOf, cHasMages);
    return cOf > 0. ? cOf / Weighted(cHasMages ? kUsual : kUsualPlain, acOf, cHasMages) : 1.;
}
} // namespace

double War::AttackFactor(uint8_t aSide, const std::array<uint8_t, 6>& acMix) const noexcept
{
    return Compared(aSide, acMix, kHits);
}

double War::DefendFactor(uint8_t aSide, const std::array<uint8_t, 6>& acMix) const noexcept
{
    return Compared(aSide, acMix, kStands);
}

double War::PriceFactor(uint8_t aSide, const std::array<uint8_t, 6>& acMix) const noexcept
{
    return Compared(aSide, acMix, kCosts);
}

// What a leader had held back or stopped, when a player takes over or he has no more use for it
void War::TakeBack(uint8_t aSide, const std::function<bool(size_t)>& acStill, std::map<size_t, uint8_t>& aByLeader, std::map<size_t, uint8_t>& aSet) noexcept
{
    for (auto it = aByLeader.begin(); it != aByLeader.end();)
    {
        if (it->second != aSide || (acStill && acStill(it->first)))
        {
            ++it;
            continue;
        }
        if (const auto set = aSet.find(it->first); set != aSet.end() && set->second == aSide)
            aSet.erase(set);
        it = aByLeader.erase(it);
    }
}

void War::Plan() noexcept
{
    if (!m_rules.LeadersPlan || !m_rules.Posts.IsOn)
        return;
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (m_played.count(side) || BattleSide::All()[side].Decides || IsBeaten(side))
        {
            TakeBack(side, {}, m_aiHeld, m_held);
            TakeBack(side, {}, m_aiPaused, m_paused);
            continue;
        }
        PlanFor(side);
    }
}

void War::PlanFor(uint8_t aSide) noexcept
{
    const double cPace = std::max(m_rules.Road.Pace, 1.);
    const auto cWalk = [&](size_t aFrom, size_t aTo) {
        const BattleRoad* pRoad = aFrom == aTo ? nullptr : BattleRoad::Of(aFrom, aTo);
        return pRoad ? pRoad->GetLength() / cPace : 1e9;
    };
    std::vector<size_t> own, foes;
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
    {
        const auto cHolder = HolderOf(i);
        if (!cHolder)
            continue;
        if (*cHolder == aSide)
            own.push_back(i);
        else if (GetRelation(aSide, *cHolder) == Relation::kEnemy && !HasTruce(aSide, *cHolder))
            foes.push_back(i);
    }
    if (own.empty())
        return;

    // ---- Who is coming, and who is on the way to help
    struct Threat
    {
        double Strength{}, In{1e9};
    };
    std::map<size_t, Threat> threats;
    std::map<size_t, double> coming;
    for (const Army& army : m_armies)
    {
        if (army.Is > State::kSiege || army.To >= BattleRoad::kPlaces || HolderOf(army.To) != aSide)
            continue;
        const double cMen = army.Left.value_or(army.Walk.GetAlive()), cGear = m_rules.Money.Steps[m_treasury.IsOn() ? army.Gear : 0].Strength;
        if (army.Why == Purpose::kHelp)
        {
            coming[army.To] += cMen * cGear * DefendFactor(army.Side, army.Mix);
            continue;
        }
        if (army.Why != Purpose::kAttack || army.For == aSide || GetRelation(aSide, army.For) == Relation::kAlly)
            continue;
        const double cIn = army.Is == State::kSiege ? 0. : TimeOf(army);
        if (cIn > kSees)
            continue;
        Threat& threat = threats[army.To];
        threat.Strength += cMen * cGear * AttackFactor(army.Side, army.Mix);
        threat.In = std::min(threat.In, cIn);
        // They have left it thin where they came from, and that's where to strike
        if (army.From < BattleRoad::kPlaces && army.From != army.To && HolderOf(army.From) == army.Side)
            m_camps[aSide].Known[army.From] = {static_cast<double>(DefendersAt(army.From)), m_hours};
    }

    // What a courier is on the way with counts already: those men are as good as gone from where they are
    std::map<size_t, double> promised;
    std::set<size_t> walks;
    for (const auto& [order, riding] : m_riding)
    {
        const auto it = m_issued.find(order);
        if (it == m_issued.end() || it->second.Cmd.Side != aSide)
            continue;
        const Command& told = it->second.Cmd;
        const double cMen = told.Count ? told.Count : WhoCanGo(aSide, told.From);
        promised[told.From] += cMen;
        if (told.What == Command::Kind::kPatrol)
            walks.insert(told.From);
        else if (told.What == Command::Kind::kReinforce || told.What == Command::Kind::kDefend)
            coming[told.Target] += cMen * m_treasury.StrengthOf(aSide) * DefendFactor(aSide, MixAt(aSide, told.From));
    }
    const auto cCanGo = [&](size_t aPlace) { return std::max(0., WhoCanGo(aSide, aPlace) - promised[aPlace]); };

    // ---- Defend: nobody leaves a place that somebody comes for, and whoever can be there in time goes to help, the most valuable first
    std::vector<std::pair<double, size_t>> worst;
    for (const auto& [place, threat] : threats)
        worst.emplace_back(TownAt(place) ? PeopleOf(place) + 15. : 40., place);
    std::sort(worst.rbegin(), worst.rend());
    const double cUnit = m_treasury.StrengthOf(aSide);
    for (const auto& [_, place] : worst)
    {
        const Threat& threat = threats[place];
        if (!IsHeld(place))
        {
            m_held[place] = aSide;
            m_aiHeld[place] = aSide;
        }
        double need = kSafe * threat.Strength / std::max(m_rules.Walls, 1.) - CountDefenders(place) * cUnit * DefendFactor(aSide, MixAt(aSide, place)) - coming[place];
        if (need <= 0.)
            continue;
        std::vector<std::pair<double, size_t>> helpers;
        for (const size_t cFrom : own)
        {
            const double cSeconds = cWalk(cFrom, place);
            if (cFrom != place && !threats.count(cFrom) && !IsHeld(cFrom) && cSeconds <= threat.In + kStillHelps && cCanGo(cFrom) >= kLeast)
                helpers.emplace_back(cSeconds, cFrom);
        }
        std::sort(helpers.begin(), helpers.end());
        // A handful against an army only gets killed on the way: they go when together they make a difference
        double there = 0.;
        for (const auto& [__, cFrom] : helpers)
            there += cCanGo(cFrom) * cUnit * DefendFactor(aSide, MixAt(aSide, cFrom));
        if (there < need * 0.4)
            continue;
        int sent = 0;
        for (const auto& [__, cFrom] : helpers)
        {
            if (need <= 0. || sent == kHelpersAtOnce)
                break;
            const double cEach = std::max(cUnit * DefendFactor(aSide, MixAt(aSide, cFrom)), 0.1);
            Command command{};
            command.What = Command::Kind::kReinforce;
            command.Side = aSide;
            command.Target = static_cast<uint8_t>(place);
            command.From = static_cast<uint8_t>(cFrom);
            command.Count = static_cast<uint16_t>(std::clamp<double>(std::ceil(need / cEach), kLeast, std::floor(cCanGo(cFrom))));
            std::string why;
            if (!Issue(command, why))
                continue;
            promised[cFrom] += command.Count;
            need -= command.Count * cEach;
            ++sent;
            m_news.push_back(std::string("the leader of ") + BattleSide::All()[aSide].cpName + " sends " + std::to_string(command.Count) + " from " + NameOf(cFrom) + " to hold " + NameOf(place));
        }
    }
    TakeBack(aSide, [&](size_t aPlace) { return threats.count(aPlace) != 0; }, m_aiHeld, m_held);

    // ---- Who to train, and where the gold is better spent
    const double cPrice = std::max(m_treasury.PriceOf(aSide), 0.01), cChest = m_treasury.Of(aSide).Chest;
    const bool cIsPoor = m_treasury.IsOn() && cChest < kPoor * cPrice, cIsRich = !m_treasury.IsOn() || cChest > kRich * cPrice;
    const bool cHasMages = BattleSide::All()[aSide].HasMages;
    for (const size_t cPlace : own)
    {
        double closest = 1e9;
        size_t next = BattleRoad::kPlaces;
        bool isCity = false;
        for (const size_t cFoe : foes)
        {
            if (const double cSeconds = cWalk(cPlace, cFoe); cSeconds < closest)
                closest = cSeconds, isCity = cFoe < m_cities.size(), next = cFoe;
        }
        const bool cIsThreatened = threats.count(cPlace) != 0, cIsFront = closest <= kFront;
        Mix mix{};
        if (cIsThreatened)
            mix = cHasMages ? kDefence : kDefencePlain;
        else if (cIsPoor)
            mix = kCheap;
        else if (cIsFront && cIsRich && isCity)
            mix = cHasMages ? kAssault : kAssaultPlain;
        SetMix(aSide, static_cast<uint8_t>(cPlace), mix);
        // Far from everybody nothing is trained while the chest is nearly empty, the front needs it more. The garrisons stay full
        if (cIsPoor && !cIsThreatened && !cIsFront && ReadyAt(cPlace) >= m_rules.Posts.Garrison)
        {
            if (!IsPaused(cPlace))
            {
                m_paused[cPlace] = aSide;
                m_aiPaused[cPlace] = aSide;
            }
        }
        else if (const auto it = m_aiPaused.find(cPlace); it != m_aiPaused.end() && it->second == aSide)
        {
            m_paused.erase(cPlace);
            m_aiPaused.erase(it);
        }
        // One patrol from a place at a time, and they stay on their own land
        if (const double cCan = cCanGo(cPlace); cIsFront && !cIsThreatened && !IsHeld(cPlace) && cCan >= kWalksFrom && !walks.count(cPlace) && std::none_of(m_walks.begin(), m_walks.end(), [&](const auto& acWalk) { return acWalk.second.From == cPlace; }))
        {
            Command command{};
            command.What = Command::Kind::kPatrol;
            command.Side = aSide;
            command.From = static_cast<uint8_t>(cPlace);
            command.Target = static_cast<uint8_t>(next);
            command.Count = static_cast<uint16_t>(std::min(kWalksMost, std::floor(cCan / 2.)));
            std::string why;
            Issue(command, why);
        }
    }
}

std::vector<War::Wish> War::WishesOf(uint8_t aSide) const noexcept
{
    std::vector<Wish> wishes;
    if (aSide >= m_camps.size() || IsBeaten(aSide))
        return wishes;
    std::vector<std::pair<double, size_t>> theirs, others;
    for (size_t i = 0; i < BattleRoad::kPlaces; ++i)
    {
        const auto cHolder = HolderOf(i);
        if (!cHolder)
            continue;
        const double cPeople = TownAt(i) ? PeopleOf(i) + 15. : 40.;
        if (*cHolder == aSide)
        {
            if (IsThreatened(i))
                theirs.emplace_back(cPeople, i);
        }
        else if (GetRelation(aSide, *cHolder) == Relation::kEnemy && !HasTruce(aSide, *cHolder) && IsAttackable(i))
        {
            const auto cWay = WayTo(aSide, i);
            others.emplace_back(cPeople / ((cWay ? *cWay : 1e9) / std::max(m_rules.Road.Pace, 1.) / 60. + 10.) * (Borders(aSide, i) ? 1. : 0.3), i);
        }
    }
    std::sort(theirs.rbegin(), theirs.rend());
    std::sort(others.rbegin(), others.rend());
    for (const auto& [_, place] : theirs)
        wishes.push_back({Wish::Kind::kHold, place});
    // Somewhere they are on their way to already comes before anything else they would like
    const auto cSent = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.For == aSide && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; });
    if (cSent != m_armies.end())
        wishes.push_back({Wish::Kind::kTake, cSent->To});
    else if (!others.empty() && !BattleSide::All()[aSide].IsPeaceful)
        wishes.push_back({Wish::Kind::kTake, others.front().second});
    if (m_treasury.IsOn() && m_treasury.Of(aSide).Chest < kPoor * m_treasury.PriceOf(aSide))
        wishes.push_back({Wish::Kind::kGold});
    return wishes;
}
