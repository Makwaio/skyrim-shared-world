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
// How much a leader looks at the price of his soldiers (WarMix::Best): with little gold, when somebody comes, and with a full chest
constexpr double kSaves = 2., kHurries = 1., kSpends = 0.6;

constexpr double kThinks = 45.;    // seconds until a leader looks again
constexpr double kSees = 1200.;    // so long before they arrive everybody knows of an army
constexpr double kFront = 900.;    // an enemy so many seconds on foot away makes a place a front
constexpr double kStillHelps = 400.; // whoever gets there this long after the enemy is still in time
constexpr double kSafe = 1.5;      // so much stronger than those who come, counting the walls
constexpr double kPoor = 6., kRich = 16.; // the war chest, in soldiers
constexpr uint32_t kLeast = 5;     // nobody sends fewer
constexpr double kWalksFrom = 16., kWalksMost = 24.; // of those who can leave a place at the border half patrol the road the enemy would come on
constexpr int kHelpersAtOnce = 3;
constexpr double kRouteFrom = 40., kRouteMost = 16.; // so many who can leave a city before some walk a route, and how many do
constexpr size_t kRouteStops = 4;                    // places on a leader's route
constexpr double kRaidEvery = 24.;                   // hours until a leader sends men for slaves again
constexpr uint32_t kRaidMen = 14, kRaidFolk = 4;     // so many go, for so many at least
constexpr uint32_t kRaidChance = 75;                 // in a hundred
constexpr double kRouteLeg = 700.;                   // seconds on foot from one stop to the next, at most

} // namespace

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
    // Whom they had against them the last time is whom they train against next, until a spy sees better
    for (const Army& army : m_armies)
    {
        if (const auto cHolder = army.Is == State::kSiege && army.To < BattleRoad::kPlaces ? HolderOf(army.To) : std::nullopt; cHolder && *cHolder != army.Side)
        {
            m_met[{*cHolder, army.Side}] = army.Mix;
            m_met[{army.Side, *cHolder}] = StockAt(army.To);
        }
        for (const Army& other : m_armies)
        {
            if (army.Is == State::kField && other.Is == State::kField && army.Field == other.Field && army.Half != other.Half && army.Side != other.Side)
                m_met[{army.Side, other.Side}] = other.Mix;
        }
    }
    for (uint8_t side = 0; side < m_camps.size(); ++side)
    {
        if (m_played.count(side) || BattleSide::All()[side].Decides || IsBeaten(side))
        {
            TakeBack(side, {}, m_aiHeld, m_held);
            TakeBack(side, {}, m_aiPaused, m_paused);
            continue;
        }
        PlanFor(side);
        RaidForSlaves(side);
    }
}

// Men for slaves: where the most can be had for the least walking, and the guards are few
void War::RaidForSlaves(uint8_t aSide) noexcept
{
    const auto cHas = m_nextRaid.find(aSide);
    if (cHas == m_nextRaid.end())
    {
        m_nextRaid[aSide] = m_hours + 6. + aSide * 1.5; // not all on the same day
        return;
    }
    if (m_hours < cHas->second || !KeepsSlaves(aSide))
        return;
    cHas->second = m_hours + 1.; // nothing to be had now: again in an hour
    size_t best = BattleRoad::kPlaces;
    double most = 0.;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const SlaveOdds cOdds = SlavePreview(aSide, place, kRaidMen);
        if (!cOdds.WhyNot.empty() || cOdds.Chance < kRaidChance || cOdds.Slaves < kRaidFolk)
            continue;
        const BattleRoad* pRoad = BattleRoad::Of(cOdds.From, place);
        if (const double cWorth = cOdds.Slaves * cOdds.Chance / (20'000. + (pRoad ? pRoad->GetLength() : 1e6)); cWorth > most)
            most = cWorth, best = place;
    }
    std::string why;
    if (best < BattleRoad::kPlaces && SendRaid(aSide, best, kRaidMen, "", why))
        cHas->second = m_hours + kRaidEvery;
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
        else if (GetRelation(aSide, *cHolder) == Relation::kEnemy && !HasSworn(aSide, *cHolder))
            foes.push_back(i);
    }
    if (own.empty())
        return;

    // ---- Who is coming, and who is on the way to help
    struct Threat
    {
        double Strength{}, In{1e9};
        WarMix::Men Men{};
        uint8_t Side{}, Gear{}; // of most of them
        double Most{};
    };
    std::map<size_t, Threat> threats;
    std::map<size_t, double> coming;
    for (const Army& army : m_armies)
    {
        if (army.Is > State::kSiege || army.To >= BattleRoad::kPlaces || HolderOf(army.To) != aSide)
            continue;
        const double cMen = army.Left.value_or(army.Walk.GetAlive());
        if (army.Why == Purpose::kHelp)
        {
            coming[army.To] += cMen * WorthOf(army, false);
            continue;
        }
        if (army.Why != Purpose::kAttack || army.For == aSide || GetRelation(aSide, army.For) == Relation::kAlly)
            continue;
        const double cIn = army.Is == State::kSiege ? 0. : TimeOf(army);
        if (cIn > kSees && !IsSeenFromOutpost(aSide, army))
            continue;
        Threat& threat = threats[army.To];
        threat.Strength += cMen * WorthOf(army, true, WarMix::Of(StockAt(army.To), 100.));
        WarMix::Add(threat.Men, WarMix::Of(army.Mix, cMen));
        if (cMen > threat.Most)
            threat.Most = cMen, threat.Side = army.Side, threat.Gear = m_treasury.IsOn() ? army.Gear : uint8_t{0};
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
            coming[told.Target] += cMen * WorthAt(told.From);
    }
    const auto cCanGo = [&](size_t aPlace) { return std::max(0., WhoCanGo(aSide, aPlace) - promised[aPlace]); };

    // ---- Defend: nobody leaves a place that somebody comes for, and whoever can be there in time goes to help, the most valuable first
    std::vector<std::pair<double, size_t>> worst;
    for (const auto& [place, threat] : threats)
        worst.emplace_back(TownAt(place) ? PeopleOf(place) + 15. : 40., place);
    std::sort(worst.rbegin(), worst.rend());
    for (const auto& [_, place] : worst)
    {
        const Threat& threat = threats[place];
        if (!IsHeld(place))
        {
            m_held[place] = aSide;
            m_aiHeld[place] = aSide;
        }
        const Heart* pHeart = HeartOf(aSide); // whoever is afraid sends more, and to a place where the people are against them too
        const double cSafe = kSafe * (pHeart ? 1. + 0.3 * pHeart->Fear / 100. + (pHeart->Weak == place ? 0.2 : 0.) : 1.);
        double need = cSafe * threat.Strength / std::max(m_rules.Walls, 1.) - CountDefenders(place) * WorthAt(place, false, threat.Men) - coming[place];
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
            there += cCanGo(cFrom) * WorthAt(cFrom, false, threat.Men);
        if (there < need * 0.4)
            continue;
        int sent = 0;
        for (const auto& [__, cFrom] : helpers)
        {
            if (need <= 0. || sent == kHelpersAtOnce)
                break;
            const double cEach = std::max(WorthAt(cFrom, false, threat.Men), 0.1);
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
            m_news.push_back(TitleOf(aSide) + " sends " + std::to_string(command.Count) + " from " + NameOf(cFrom) + " to hold " + NameOf(place));
        }
    }
    TakeBack(aSide, [&](size_t aPlace) { return threats.count(aPlace) != 0; }, m_aiHeld, m_held);

    // ---- Who to train, and where the gold is better spent
    const double cPrice = std::max(m_treasury.PriceOf(aSide), 0.01), cChest = m_treasury.Of(aSide).Chest;
    const bool cIsPoor = m_treasury.IsOn() && cChest < kPoor * cPrice, cIsRich = !m_treasury.IsOn() || cChest > kRich * cPrice;
    const uint8_t cGear = m_treasury.GearOf(aSide);
    for (const size_t cPlace : own)
    {
        double closest = 1e9;
        size_t next = BattleRoad::kPlaces;
        for (const size_t cFoe : foes)
        {
            if (const double cSeconds = cWalk(cPlace, cFoe); cSeconds < closest)
                closest = cSeconds, next = cFoe;
        }
        const bool cIsThreatened = threats.count(cPlace) != 0, cIsFront = closest <= kFront;
        // Whoever beats the ones who come, or the ones they'll go for next. What stands there exactly only a spy tells
        BattleSide::Mix mix{};
        if (cIsThreatened)
        {
            const Threat& threat = threats[cPlace];
            mix = WarMix::Best(aSide, cGear, threat.Side, threat.Gear, WarMix::Parts(threat.Men), false, cIsPoor ? kSaves : kHurries);
        }
        else if (cIsPoor)
            mix = WarMix::kPoor;
        else if (cIsFront && next < BattleRoad::kPlaces)
        {
            const uint8_t cFoe = *HolderOf(next);
            const auto cMet = m_met.find({aSide, cFoe});
            mix = WarMix::Best(aSide, cGear, cFoe, m_treasury.GearOf(cFoe), Watches(aSide, next) ? StockAt(next) : cMet != m_met.end() ? cMet->second : BattleSide::Mix{}, !BattleSide::All()[aSide].IsPeaceful, cIsRich ? kSpends : kSaves);
        }
        // Somebody has talked the leader into another kind of men for this place
        if (const auto it = m_wishedMix.find(cPlace); it != m_wishedMix.end())
        {
            if (it->second.Side != aSide || it->second.Until < m_hours)
                m_wishedMix.erase(it);
            else if (!cIsThreatened)
                mix = it->second.Mix;
        }
        SetMix(aSide, static_cast<uint8_t>(cPlace), mix);
        // Far from everybody nothing is trained while the chest is nearly empty, the front needs it more. The garrisons stay full
        if (cIsPoor && !cIsThreatened && !cIsFront && ReadyAt(cPlace) >= m_rules.Posts.Garrison && !(HeartOf(aSide) && HeartOf(aSide)->Weak == cPlace))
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

    // ---- Routes: what comes along the roads between their places meets somebody. Those of a route come home when a stop of it is
    // lost or somebody comes for their city, and the next look lays a new one
    for (auto& [id, route] : m_routes)
    {
        if (route.Side != aSide || !route.By.empty() || route.Is == Route::State::kHome)
            continue;
        const bool cIsLost = std::any_of(route.Stops.begin(), route.Stops.end(), [&](const Route::Stop& acStop) {
            const auto cHolder = HolderOf(acStop.Place);
            return acStop.Place == acStop.To && cHolder && *cHolder != aSide && GetRelation(aSide, *cHolder) != Relation::kAlly;
        });
        if (cIsLost || threats.count(route.From))
            route.Is = Route::State::kHome;
    }
    if (Lead& lead = m_leads[aSide]; m_rules.LeadersTravel && lead.Is == Seat::State::kSits)
    {
        const size_t cSeat = SeatOf(aSide);
        std::string why;
        // Before a storm they can't stop he leaves for the place of his with the most men
        if (const auto cThreat = threats.find(cSeat); cThreat != threats.end() && cThreat->second.Strength > 2. * (CountDefenders(cSeat) * WorthAt(cSeat, false, cThreat->second.Men) + coming[cSeat]))
        {
            size_t best = BattleRoad::kPlaces;
            for (const size_t cPlace : own)
            {
                // A city before anything else
                const bool cIsCity = cPlace < m_cities.size(), cHasCity = best < m_cities.size();
                if (cPlace != cSeat && !threats.count(cPlace) && BattleRoad::Of(cSeat, cPlace) && (best >= BattleRoad::kPlaces || (cIsCity != cHasCity ? cIsCity : ReadyAt(cPlace) > ReadyAt(best))))
                    best = cPlace;
            }
            if (best < BattleRoad::kPlaces && MoveLeader(aSide, best, {}, why))
                m_news.push_back(TitleOf(aSide) + " gets away from " + NameOf(cSeat));
        }
        else if (m_hours - lead.JoinedAt > 24. && !BattleSide::All()[aSide].IsPeaceful)
        {
            const auto cLeaves = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) {
                return acArmy.Side == aSide && acArmy.For == aSide && acArmy.Is == State::kMarch && acArmy.Why == Purpose::kAttack && acArmy.From == cSeat && acArmy.Walk.GetWay() < 12000. && acArmy.Walk.GetAlive() >= 25 && acArmy.Id > lead.Asked;
            });
            if (cLeaves != m_armies.end())
            {
                lead.Asked = cLeaves->Id;
                if (std::uniform_real_distribution<double>(0., 1.)(m_random) < 0.7)
                    LeaderJoins(aSide, cLeaves->Id, {}, why);
            }
        }
    }
    // The place they would like next (WishesOf), or the one somebody talked them into
    std::optional<size_t> cGoal = m_camps[aSide].Goal;
    for (const Wish& wish : WishesOf(aSide))
    {
        if (!cGoal && wish.What == Wish::Kind::kTake)
            cGoal = wish.Place;
    }
    if (cGoal && *cGoal < BattleRoad::kPlaces && HolderOf(*cGoal) != aSide && !cIsPoor)
    {
        const size_t cSeat = SeatOf(aSide);
        const bool cHasOne = std::any_of(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == aSide && acSpy.Place == *cGoal && acSpy.Is != Spy::State::kDead && acSpy.Is != Spy::State::kWaits; });
        if (!cHasOne && cSeat < BattleRoad::kPlaces && HolderOf(cSeat) == aSide && cSeat != *cGoal && BattleRoad::Of(cSeat, *cGoal) && BattleRoad::Of(*cGoal, cSeat))
        {
            std::string why;
            const bool cWaits = std::any_of(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == aSide && acSpy.From == cSeat && acSpy.Is == Spy::State::kWaits; });
            if (cWaits || BuySpy(cSeat, {}, why))
                SendSpies(aSide, cSeat, *cGoal, 1, {}, why);
        }
        // With gold to spare another one looks for the leader of whoever holds it
        const auto cFoe = HolderOf(*cGoal);
        if (cIsRich && cFoe && GetRelation(aSide, *cFoe) == Relation::kEnemy && !m_sightings.count({aSide, *cFoe}) && cSeat < BattleRoad::kPlaces && HolderOf(cSeat) == aSide &&
            std::none_of(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == aSide && acSpy.Seeks < BattleSide::All().size() && acSpy.Is != Spy::State::kDead; }))
        {
            std::string why;
            const bool cWaits = std::any_of(m_spies.begin(), m_spies.end(), [&](const Spy& acSpy) { return acSpy.Side == aSide && acSpy.From == cSeat && acSpy.Is == Spy::State::kWaits; });
            if (cWaits || BuySpy(cSeat, {}, why))
                SeekLeader(aSide, cSeat, *cFoe, {}, 1, {}, why);
        }
    }
    for (const size_t cCity : own)
    {
        if (cCity >= m_cities.size() || threats.count(cCity) || IsHeld(cCity) || walks.count(cCity))
            continue;
        if (std::any_of(m_routes.begin(), m_routes.end(), [&](const auto& acRoute) { return acRoute.second.Side == aSide && acRoute.second.From == cCity && !acRoute.second.Squad; }))
            continue;
        const double cCan = cCanGo(cCity);
        if (cCan < kRouteFrom)
            continue;
        // Always on to the nearest of theirs that a road leads to and where they haven't been
        Route route{};
        route.Side = aSide;
        route.From = cCity;
        std::set<size_t> seen{cCity};
        std::string names;
        size_t at = cCity;
        while (route.Stops.size() < kRouteStops)
        {
            size_t next = BattleRoad::kPlaces;
            double best = kRouteLeg;
            for (const size_t cTo : own)
            {
                if (seen.count(cTo) || threats.count(cTo) || !BattleRoad::Of(cTo, at))
                    continue;
                if (const double cSeconds = cWalk(at, cTo); cSeconds < best)
                    best = cSeconds, next = cTo;
            }
            if (next == BattleRoad::kPlaces)
                break;
            names += (route.Stops.empty() ? "" : ", ") + std::string(NameOf(next));
            route.Stops.push_back({next, next, 0.});
            seen.insert(next);
            at = next;
        }
        if (route.Stops.empty())
            continue;
        route.IsRound = route.Stops.size() > 1 && BattleRoad::Of(at, cCity) && BattleRoad::Of(cCity, at) && cWalk(at, cCity) <= 2. * kRouteLeg;
        route.Most = static_cast<uint32_t>(std::min(kRouteMost, std::floor(cCan / 3.)));
        route.Why = "keeps the roads from " + std::string(NameOf(cCity)) + " to " + names + " safe";
        std::string why;
        if (SendRoute(route, {}, why))
        {
            walks.insert(cCity);
            promised[cCity] += route.Most;
            m_news.push_back(TitleOf(aSide) + " has " + std::to_string(route.Most) + " men walk the roads from " + NameOf(cCity) + " to " + names);
        }
    }
    std::set<size_t> threatened;
    for (const auto& [place, _] : threats)
        threatened.insert(place);
    WantOutposts(aSide);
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
        else if (GetRelation(aSide, *cHolder) == Relation::kEnemy && !HasSworn(aSide, *cHolder) && IsAttackable(i))
        {
            const auto cWay = WayTo(aSide, i);
            others.emplace_back(cPeople / ((cWay ? *cWay : 1e9) / std::max(m_rules.Road.Pace, 1.) / 60. + 10.) * (Borders(aSide, i) ? 1. : 0.3) * Longs(aSide, i), i);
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
