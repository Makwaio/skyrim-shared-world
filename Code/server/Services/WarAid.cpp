// Checkpoints that join a fight: new units can be waypointed straight to a city under attack and join the
// fight when they get there. If the raid ends, they stay outside the town and wait for their idle timer before
// returning to patrol or guard duty. Units can also hide in caves. Members of War
#include <Services/War.h>
#include <Services/WarMix.h>

#include <Structs/BattleMuster.h>
#include <Structs/BattleRoad.h>
#include <Structs/LookoutPlaces.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace
{
using Drill = War::Drill;

constexpr double kOutside = 3600., kStep = 200., kDoorstep = 5000.; // units: as in WarMeet.cpp, not in the middle of a town, and not where the road ends, there they'd walk in
constexpr float kOffRoad = 10000.f;
constexpr double kNextDoor = 50000.; // units: somebody in the land next to it hears of it too
constexpr double kStandsOut = 60.;   // seconds in front of the cave

const char* MenOf(uint8_t aSide) noexcept
{
    return BattleSide::All()[aSide].cpMen;
}
} // namespace

// Theirs, a friend's, or an enemy's: there they wait for somebody of theirs who storms it
bool War::MayAid(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    return cHolder && MiddleOf(aPlace) && (*cHolder == aSide || GetRelation(aSide, *cHolder) != Relation::kNeutral);
}

const Hideout* War::HidesIn(const Army& acArmy) const noexcept
{
    return acArmy.Own.Out > 0. ? nullptr : CaveOf(acArmy);
}

// 01/01/2027: "troops that wait in caves are set to "ambush" So when enemies walk by the road near that cave, they can pop out and
// attack". Who stands his ground or doesn't fight stays in there
bool War::Ambushes(const Army& acArmy) const noexcept
{
    return acArmy.Own.Is < Drill::Mood::kHold && Does(acArmy.Side, kAmbush) && CaveOf(acArmy);
}

bool War::MayAmbush(uint8_t aSide, uint8_t aWhom) const noexcept
{
    return aSide != aWhom && GetRelation(aSide, aWhom) == Relation::kEnemy && !HasSworn(aSide, aWhom);
}

void War::Spring(Army& aArmy) noexcept
{
    const Hideout* pCave = Ambushes(aArmy) ? CaveOf(aArmy) : nullptr;
    if (!pCave)
        return;
    if (aArmy.Own.Out <= 0.)
    {
        aArmy.Says = "Now! Out of the cave!";
        m_news.push_back(std::to_string(aArmy.Walk.GetAlive()) + " " + MenOf(aArmy.Side) + " jump out of " + pCave->cpName);
    }
    aArmy.Own.Out = kStandsOut;
    // In there they walk out and down to the road first: that time on top
    if (const BattleRoad* pUp = aArmy.Spur == kInCave && !aArmy.IsDown ? ClimbOf(aArmy) : nullptr)
    {
        aArmy.Own.Out += pUp->GetLength() / std::max(m_rules.Road.Pace, 1.);
        LeaveCave(aArmy);
    }
}

const char* War::NameOfStand(Stand::Kind aKind) noexcept
{
    constexpr const char* s_names[] = {"check", "guard", "patrol", "ambush"};
    return s_names[static_cast<size_t>(aKind) % std::size(s_names)];
}

std::optional<War::Stand> War::StandOf(const Army& acArmy) const noexcept
{
    const Drill& own = acArmy.Own;
    if (acArmy.Is > State::kField || !acArmy.Walk.IsOn() || acArmy.Follows || acArmy.Deal || acArmy.IsByHand)
        return std::nullopt;
    const Meeting* pMeeting = acArmy.Works.empty() ? nullptr : MeetingAt(acArmy.Works.front());
    const bool cIsThere = acArmy.Is == State::kMarch && acArmy.IsWorking && acArmy.IsAtMeeting && !own.Chases;
    if (const Hideout* pCave = own.Springs ? Hideout::Get(Hideout::At(own.X, own.Y)) : pMeeting ? Hideout::Get(pMeeting->Cave) : nullptr)
        return Stand{Stand::Kind::kAmbush, pCave->X, pCave->Y, 0., 0., cIsThere && own.Out <= 0.};
    if (own.Returns)
        return std::nullopt; // for a place, that is drawn there
    if (own.Now == Drill::Does::kRounds && own.Round.size() >= 2) // a route: its pin stays where the route begins
        return Stand{Stand::Kind::kPatrol, static_cast<double>(own.Round.front().first), static_cast<double>(own.Round.front().second), static_cast<double>(own.Round[own.Round.size() / 2].first), static_cast<double>(own.Round[own.Round.size() / 2].second), !own.Chases};
    if (own.Now == Drill::Does::kRounds)
        return Stand{Stand::Kind::kPatrol, own.OtherX, own.OtherY, own.X, own.Y, !own.Chases};
    if (own.Now == Drill::Does::kGuards)
        return Stand{Stand::Kind::kGuard, own.X, own.Y, 0., 0., cIsThere};
    if (own.Now != Drill::Does::kGoes)
        return std::nullopt;
    if (!own.Next.empty() && own.Next.front().starts_with("patrol ")) // on his way to where his rounds begin
    {
        if (const auto cOther = SpotsOf({own.Next.front()}); !cOther.empty())
            return Stand{Stand::Kind::kPatrol, own.X, own.Y, cOther.front().first, cOther.front().second, false};
    }
    return Stand{Stand::Kind::kCheckpoint, own.X, own.Y, 0., 0., cIsThere};
}

// "That's an icon i can literally place on the map for caves", and "icons for check points, custom guard, custom patrol, ambush"
uint32_t War::PlaceStand(uint8_t aSide, const Stand& acStand, uint32_t aMen, const std::vector<uint8_t>& acFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cNo = [&](std::string aWhy) {
        aWhyNot = std::move(aWhy);
        return 0u;
    };
    const Hideout* pCave = acStand.Is == Stand::Kind::kAmbush ? Hideout::Get(Hideout::At(acStand.X, acStand.Y)) : nullptr;
    if (acStand.Is == Stand::Kind::kAmbush && !pCave)
        return cNo("there is no cave");
    const auto cSpot = MeetingSpot(acStand.X, acStand.Y);
    if (!cSpot || (acStand.Is == Stand::Kind::kPatrol && !MeetingSpot(acStand.OtherX, acStand.OtherY)))
        return cNo("no road comes by there");
    std::vector<std::pair<double, uint8_t>> from;
    for (const uint8_t cPlace : acFrom)
    {
        const auto cMiddle = CanLeave(aSide, cPlace) >= 1. && !IsHeld(cPlace) && !IsStormed(cPlace) && !IsRung(cPlace) && !IsThreatened(cPlace) ? MiddleOf(cPlace) : std::nullopt;
        if (cMiddle) // whoever has all of them comes before somebody next door who has two
            from.emplace_back(std::hypot(cMiddle->X - cSpot->X, cMiddle->Y - cSpot->Y) + (CanLeave(aSide, cPlace) < std::min(aMen, 4u) ? 1e9 : 0.), cPlace);
    }
    if (from.empty())
        return cNo(acFrom.size() == 1 ? std::string("nobody at ") + NameOf(acFrom.front()) + " is ready to go" : "nobody in your barracks is ready to go");
    std::sort(from.begin(), from.end());
    Meeting meeting{};
    meeting.Id = ++m_lastMeeting;
    meeting.Side = aSide;
    meeting.X = cSpot->X, meeting.Y = cSpot->Y, meeting.Z = cSpot->Z;
    meeting.By = acPlayer;
    meeting.Alone = true;
    meeting.Cave = pCave ? Hideout::At(acStand.X, acStand.Y) : Hideout::kNone;
    const uint32_t cId = meeting.Id;
    m_meetings[cId] = std::move(meeting);
    Kinds all{};
    all.fill(std::numeric_limits<uint16_t>::max());
    for (const auto& [_, place] : from)
    {
        const uint32_t cArmy = SendOut(aSide, place, PickMen(aSide, place, all, std::min<double>(CanLeave(aSide, place), std::max(aMen, 1u))), {{0xFF, 0xFF, cId}}, acPlayer, aWhyNot, 1);
        Army* pArmy = cArmy ? Find(cArmy) : nullptr;
        if (!pArmy)
            continue;
        Drill& own = pArmy->Own;
        own.Now = acStand.Is == Stand::Kind::kGuard ? Drill::Does::kGuards : Drill::Does::kGoes;
        own.X = pCave ? pCave->X : cSpot->X, own.Y = pCave ? pCave->Y : cSpot->Y;
        own.Since = m_hours;
        if (acStand.Is == Stand::Kind::kPatrol)
            own.Next = {"patrol " + std::to_string(std::lround(acStand.OtherX)) + " " + std::to_string(std::lround(acStand.OtherY))};
        Force(*pArmy);
        aWhyNot.clear();
        return cArmy;
    }
    m_meetings.erase(cId);
    return 0;
}

// Only somebody with a commander hides in a cave and comes out again, guards a spot or walks from one to another
bool War::LeadSquad(uint32_t aSquad, const Stand& acStand, const std::string& acRound) noexcept
{
    const auto it = m_squads.find(aSquad);
    if (it == m_squads.end() || m_takenOver.count(aSquad) || it->second.Follower || it->second.Musters || !it->second.Count || !m_walks.count(it->second.SquadOut::Order))
        return false;
    SquadOut& squad = it->second;
    const auto cRoute = m_routes.find(squad.Route);
    if (cRoute == m_routes.end() || !TurnsBack(squad, cRoute->second, squad.By))
        return false;
    // The road between two places close by that comes closest to where they are
    std::vector<std::pair<double, size_t>> closest;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (const auto cMiddle = MiddleOf(place))
            closest.emplace_back(std::hypot(cMiddle->X - squad.X, cMiddle->Y - squad.Y), place);
    }
    std::sort(closest.begin(), closest.end());
    closest.resize(std::min<size_t>(closest.size(), 8));
    size_t from = BattleRoad::kPlaces, to = BattleRoad::kPlaces;
    double way = 0.;
    float best = 1e30f;
    const auto cTry = [&](size_t aFrom, size_t aTo) {
        const BattleRoad* pRoad = aFrom != aTo ? BattleRoad::Of(aFrom, aTo) : nullptr;
        if (!pRoad)
            return;
        float off = 0.f;
        const double cWay = pRoad->Find(static_cast<float>(squad.X), static_cast<float>(squad.Y), 0., pRoad->GetLength(), &off);
        if (off < best)
            best = off, way = cWay, from = aFrom, to = aTo;
    };
    for (const auto& one : closest)
    {
        cTry(squad.Home, one.second);
        for (const auto& other : closest)
            cTry(one.second, other.second);
    }
    const uint8_t cSide = squad.Side;
    const uint32_t cMen = squad.Count;
    WarMix::Men each{};
    std::copy(squad.Men.begin(), squad.Men.end(), each.begin());
    const BattleSide::Mix cMix = WarMix::Count(each) > 0. ? WarMix::Parts(each) : WarMix::Usual(cSide);
    const std::string cBy = squad.By;
    Army* pArmy = from < BattleRoad::kPlaces ? Send(cSide, Purpose::kHome, from, to, cMen, true, way) : nullptr;
    if (!pArmy)
        return false;
    Dress(pArmy, cMix);
    pArmy->Start = squad.Home;
    pArmy->IsMet = true;
    SendToSpot(*pArmy, acStand.X, acStand.Y); // if no road comes by there, they go home
    if (!acRound.empty())
        NeverHide(*pArmy);
    pArmy->Own.Now = acStand.Is == Stand::Kind::kGuard ? Drill::Does::kGuards : Drill::Does::kGoes;
    pArmy->Own.X = acStand.X, pArmy->Own.Y = acStand.Y;
    if (acStand.Is == Stand::Kind::kPatrol)
        pArmy->Own.Next = {!acRound.empty() ? acRound : "patrol " + std::to_string(std::lround(acStand.OtherX)) + " " + std::to_string(std::lround(acStand.OtherY))};
    pArmy->Own.Since = m_hours;
    Force(*pArmy);
    if (!cBy.empty())
        pArmy->Told.insert(cBy);
    m_takenOver.insert(aSquad);
    squad.Then.reset();
    squad.Squad::Order.With = 0;
    if (const Hideout* pCave = acStand.Is == Stand::Kind::kAmbush ? Hideout::Get(Hideout::At(acStand.X, acStand.Y)) : nullptr)
        m_news.push_back(std::to_string(cMen) + " " + MenOf(cSide) + " go and hide in " + pCave->cpName);
    return true;
}

const Hideout* War::CaveOf(const Army& acArmy) const noexcept
{
    const Meeting* pMeeting = acArmy.Is == State::kMarch && acArmy.IsWorking && acArmy.IsAtMeeting && acArmy.Walk.IsOn() && !acArmy.Works.empty() ? MeetingAt(acArmy.Works.front()) : nullptr;
    return pMeeting ? Hideout::Get(pMeeting->Cave) : nullptr;
}

bool War::IsAttacked(size_t aPlace) const noexcept
{
    return aPlace < BattleRoad::kPlaces && std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aPlace && (acArmy.Is == State::kSiege || (acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kField && TimeOf(acArmy) < kSoon)); });
}

std::optional<BattleRoad::Place> War::BorderOf(size_t aPlace, const BattleRoad& acRoad) noexcept
{
    const auto cMiddle = MiddleOf(aPlace);
    for (double way = acRoad.GetLength() - kDoorstep; cMiddle && way > 0.; way -= kStep)
    {
        if (const BattleRoad::Place cAt = acRoad.At(way); std::hypot(cAt.X - cMiddle->X, cAt.Y - cMiddle->Y) >= kOutside)
            return cAt;
    }
    return std::nullopt;
}

// On the road to it that comes closest to where they are, so that they don't walk through the town to wait on the other side of it
std::optional<BattleRoad::Place> War::BorderFor(const Army& acArmy, size_t aPlace) noexcept
{
    const auto cHead = acArmy.Walk.IsOn() ? acArmy.Walk.Head() : std::nullopt;
    const BattleRoad* pBest = nullptr;
    float best = kOffRoad;
    for (size_t place = 0; cHead && place < BattleRoad::kPlaces; ++place)
    {
        const BattleRoad* pRoad = place != aPlace ? BattleRoad::Of(place, aPlace) : nullptr;
        float off = 0.f;
        if (!pRoad)
            continue;
        static_cast<void>(pRoad->Find(cHead->X, cHead->Y, 0., pRoad->GetLength(), &off));
        if (off < best)
            best = off, pBest = pRoad;
    }
    return pBest ? BorderOf(aPlace, *pBest) : std::nullopt;
}

bool War::IsWantedAway(size_t aPlace) const noexcept
{
    return std::any_of(m_meetings.begin(), m_meetings.end(), [&](const auto& acOne) {
        const Meeting& point = acOne.second;
        if (point.Of != aPlace || aPlace >= BattleRoad::kPlaces || point.Aim >= BattleRoad::kPlaces || !Does(point.Side, kJoins))
            return false;
        const auto cHolder = HolderOf(point.Aim);
        if (!cHolder || GetRelation(point.Side, *cHolder) != Relation::kEnemy)
            return cHolder && IsAttacked(point.Aim);
        // Of an enemy: only when it's theirs who attack
        return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) {
            return acArmy.To == point.Aim && acArmy.Why == Purpose::kAttack && acArmy.Is == State::kSiege && (acArmy.Side == point.Side || GetRelation(point.Side, acArmy.Side) == Relation::kAlly);
        });
    });
}

void War::StartAid(Army& aArmy, size_t aPlace) noexcept
{
    aArmy.Own.Now = Drill::Does::kGuards; // WatchCommands takes them in when it's stormed, from wherever they are on their way
    aArmy.Own.Place = static_cast<uint8_t>(aPlace);
    aArmy.Own.Tower = 0xFF;
    aArmy.Own.Returns = true;
    aArmy.Own.Quiet = 0.;
}

// Into the attack of somebody else on that place
bool War::GoStorm(Army& aArmy, size_t aPlace) noexcept
{
    std::string why;
    const uint32_t cOrder = MoveTo(aArmy.Id, {static_cast<uint8_t>(aPlace)}, "", why, BattlePlan::On::kMarch);
    if (!cOrder)
        return false;
    HearNow(cOrder);
    aArmy.Own.Now = Drill::Does::kNothing;
    aArmy.Own.Returns = false;
    aArmy.IsUrged = true;
    return true;
}

bool War::JoinStorm(Army& aArmy, size_t aPlace) noexcept
{
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    if (!cHolder || *cHolder == aArmy.Side || GetRelation(aArmy.Side, *cHolder) != Relation::kEnemy || HasTruce(aArmy.Side, *cHolder))
        return false;
    const bool cIsOurs = std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acOther) {
        return acOther.Id != aArmy.Id && acOther.To == aPlace && acOther.Why == Purpose::kAttack && acOther.Is == State::kSiege && (acOther.Side == aArmy.Side || GetRelation(aArmy.Side, acOther.Side) == Relation::kAlly);
    });
    return cIsOurs && GoStorm(aArmy, aPlace);
}

// To its border, and in from there as soon as it's stormed
bool War::HelpFrom(Army& aArmy, size_t aPlace) noexcept
{
    const auto cMiddle = MiddleOf(aPlace);
    const auto cBorder = BorderFor(aArmy, aPlace);
    if (!cMiddle || !SendToSpot(aArmy, cBorder ? cBorder->X : cMiddle->X, cBorder ? cBorder->Y : cMiddle->Y))
        return false;
    StartAid(aArmy, aPlace);
    if (const auto cSpot = aArmy.Works.empty() ? std::nullopt : SpotOf(aArmy.Works.front()))
        aArmy.Own.X = cSpot->first, aArmy.Own.Y = cSpot->second;
    return true;
}

void War::Run(Army& aArmy, bool aIsOn) noexcept
{
    if (std::exchange(aArmy.Own.Runs, aIsOn) != aIsOn)
        aArmy.Walk.Hurry(aIsOn ? 2.f : 0.5f);
}

void War::SetHabit(uint8_t aSide, uint8_t aHabits, bool aIsOn, const std::string& acPlayer) noexcept
{
    if (aSide >= BattleSide::All().size())
        return;
    uint8_t& off = m_habitsOff[aSide];
    off = static_cast<uint8_t>(aIsOn ? off & ~aHabits : off | aHabits);
    if (!acPlayer.empty())
        m_played.insert(aSide);
}

// 01/01/2027: "when a point is being captured in a factions territory, that all of their patrolling and guarding officers leave their posts
// in that nearby territory and that territory being taken, to try and prevent losing all of their capture points". Once in a battle, like the
// alarm for those who wait in the barracks. Whoever was sent somewhere else by hand stays there, and so does who keeps watch in an outpost
void War::CallPosts(size_t aPlace) noexcept
{
    const auto cOwner = HolderOf(aPlace);
    const auto cMiddle = cOwner && Does(*cOwner, kDefends) ? MiddleOf(aPlace) : std::nullopt;
    if (!cMiddle || !IsStormed(aPlace))
        return;
    const uint8_t cSide = *cOwner, cTerritory = LookoutPlace::TerritoryAt(cMiddle->X, cMiddle->Y);
    const auto cIsNear = [&](double aX, double aY) { return std::hypot(aX - cMiddle->X, aY - cMiddle->Y) < kNextDoor || (cTerritory != LookoutPlace::kNobody && LookoutPlace::TerritoryAt(aX, aY) == cTerritory); };
    const auto cIsFree = [&](size_t aGuards) { return aGuards == aPlace || aGuards >= BattleRoad::kPlaces || !IsAttacked(aGuards); }; // nobody leaves another place that is attacked
    uint32_t men = 0;
    std::vector<uint32_t> squads;
    for (const auto& [id, squad] : m_squads)
    {
        const SquadOrder& order = squad.Squad::Order;
        if (squad.Side == cSide && squad.Count && !m_takenOver.count(id) && (order.Does == Duty::kPatrol || order.Does == Duty::kCheckpoint) && !order.Builds && !order.Mends && !order.Razes && cIsFree(order.Place) && cIsNear(squad.X, squad.Y))
            squads.push_back(id);
    }
    for (const uint32_t cId : squads)
    {
        const SquadOut cWas = m_squads.at(cId);
        std::string why;
        if (!StormWithSquad(cId, aPlace, {}, why, true))
            continue;
        men += cWas.Count;
        if (!cWas.Squad::Order.IsAuto && !cWas.By.empty())
            m_leftPosts.push_back({aPlace, {cWas.Side, cWas.Home, cWas.Men, cWas.Squad::Order, cWas.By, 0.}});
    }
    for (Army& army : m_armies)
    {
        Drill& own = army.Own;
        const auto cHead = army.Side == cSide && army.Is == State::kMarch && army.Waits <= 0. && army.Walk.IsOn() && !army.Follows && !army.Deal && !army.IsByHand && !ClimbOf(army) ? army.Walk.Head() : std::nullopt;
        if (!cHead)
            continue;
        if (!own.Returns)
        {
            if ((own.Now != Drill::Does::kRounds && own.Now != Drill::Does::kGuards) || own.Place == aPlace || !cIsFree(own.Place) || !cIsNear(cHead->X, cHead->Y))
                continue;
            // And back to it after that
            const auto cAt = [](const char* acpWhat, double aX, double aY) { return std::string(acpWhat) + " " + std::to_string(std::lround(aX)) + " " + std::to_string(std::lround(aY)); };
            const bool cIsRound = own.Now == Drill::Does::kRounds;
            const bool cHasRoute = cIsRound && own.Round.size() >= 2;
            const std::string cStart = cIsRound && !cHasRoute && (own.OtherX || own.OtherY) ? cAt("move", own.OtherX, own.OtherY) : std::string{};
            const std::string cPost = cHasRoute ? own.RoundOrder() : cIsRound ? cAt("patrol", own.X, own.Y) : own.Tower != 0xFF ? "guard @" + std::to_string(own.Tower) : own.Place < BattleRoad::kPlaces ? "guard =" + std::to_string(own.Place) : cAt("guard", own.X, own.Y);
            if (!HelpFrom(army, aPlace))
                continue;
            own.Next.insert(own.Next.begin(), cPost);
            if (!cStart.empty())
                own.Next.insert(own.Next.begin(), cStart);
            men += army.Walk.GetAlive();
        }
        else if (own.Place != aPlace || own.Runs)
            continue;
        Run(army, true); // groups without a commander are armies by now
        army.Says = std::string("They take ") + NameOf(aPlace) + " from us! Everybody there!";
    }
    if (!men)
        return;
    m_news.push_back(std::string("a flag at ") + NameOf(aPlace) + " is being taken: " + std::to_string(men) + " " + MenOf(cSide) + " leave their posts around it to defend it");
    m_tidings.push_back({cSide, "Orders", std::string("A flag at ") + NameOf(aPlace) + " is being taken. " + std::to_string(men) + " of your men on patrol and on guard run there."});
}

// The fight is over before they're in: to a spot on the road outside, and there they wait
bool War::StayOutside(Army& aArmy) noexcept
{
    const size_t cPlace = aArmy.Own.Place;
    Run(aArmy, false);
    if (!HelpFrom(aArmy, cPlace))
        return false;
    aArmy.Says = std::string("The fight for ") + NameOf(cPlace) + " is over. We stay outside and keep watch for a while.";
    return true;
}

// The barracks with empty posts around it that is closest, else the closest one with room for them: from there they go on patrol and on guard
size_t War::DutyFor(uint8_t aSide, double aX, double aY, uint32_t aMen) const noexcept
{
    const auto cAuto = m_autos.find(aSide);
    size_t best = BattleRoad::kPlaces;
    double least = 1e18;
    for (const BattleMuster& post : BattleMuster::All())
    {
        const size_t cPlace = post.Hold;
        const auto cMiddle = HolderOf(cPlace) == aSide && !IsHeld(cPlace) && !IsAttacked(cPlace) && !IsRung(cPlace) ? MiddleOf(cPlace) : std::nullopt;
        if (!cMiddle || ReadyAt(cPlace) + aMen > m_rules.Posts.Most)
            continue;
        const bool cHasPosts = IsAutoOn(aSide) && cAuto != m_autos.end() && cAuto->second.Holes.count(cPlace);
        const double cAway = std::hypot(cMiddle->X - aX, cMiddle->Y - aY) + (cHasPosts ? 0. : 1e9);
        if (cAway < least)
            least = cAway, best = cPlace;
    }
    return best;
}

void War::BackToDuty(Army& aArmy) noexcept
{
    const auto cHead = aArmy.Walk.Head();
    Run(aArmy, false);
    const size_t cWas = aArmy.Own.Place, cTo = cHead ? DutyFor(aArmy.Side, cHead->X, cHead->Y, aArmy.Walk.GetAlive()) : BattleRoad::kPlaces;
    aArmy.Own.Quiet = 0.;
    if (cTo >= BattleRoad::kPlaces)
        return; // nowhere has room for them: they look again after a while
    const std::string cMen = std::to_string(aArmy.Walk.GetAlive());
    aArmy.Own.Returns = false;
    aArmy.Own.Now = Drill::Does::kNothing;
    aArmy.Own.Place = 0xFF;
    aArmy.Works.clear();
    aArmy.IsWorking = aArmy.IsAtMeeting = false;
    aArmy.Start = cTo;
    TurnHome(aArmy, std::string("Nobody comes any more. Back on duty at ") + NameOf(cTo) + ".");
    m_news.push_back(cMen + " " + MenOf(aArmy.Side) + " outside " + NameOf(cWas) + " go back on duty at " + NameOf(cTo));
}

void War::WatchAid(double aSeconds) noexcept
{
    // Who left a post a player had given them: back to it, as soon as so many are in their barracks
    std::erase_if(m_leftPosts, [&](const LeftPost& acOne) {
        if (IsAttacked(acOne.For))
            return false;
        m_again.push_back(acOne.Again);
        m_again.back().Until = m_hours + 72.;
        return true;
    });
    std::vector<std::pair<uint32_t, uint8_t>> leave; // who came out of a barracks for it
    std::vector<std::pair<uint32_t, const Hideout*>> hide;
    for (auto& [id, squad] : m_squads)
    {
        uint8_t& aids = squad.Squad::Order.Aids;
        if (aids == 0xFF || m_takenOver.count(id) || !squad.Count || !m_walks.count(squad.SquadOut::Order))
            continue;
        leave.emplace_back(id, aids);
        aids = 0xFF;
    }
    for (const auto& [id, squad] : m_squads)
    {
        const SquadOrder& order = squad.Squad::Order;
        if (const Hideout* pCave = order.Does == Duty::kWait && !order.IsAuto && !order.Builds && !order.Mends && !order.Razes && !order.With ? Hideout::Get(Hideout::At(order.X, order.Y)) : nullptr)
            hide.emplace_back(id, pCave);
    }
    for (const auto& [id, pCave] : hide)
        LeadSquad(id, {Stand::Kind::kAmbush, pCave->X, pCave->Y});
    for (const auto& [id, place] : leave)
    {
        std::string why, by = m_squads[id].By;
        StormWithSquad(id, place, by, why, true); // if they can't, they wait outside of it as they were told
    }
    for (Army& army : m_armies)
    {
        Drill& own = army.Own;
        if (!own.Returns)
        {
            Run(army, false);
            continue;
        }
        if (army.Is > State::kField || !army.Walk.IsOn() || own.Place >= BattleRoad::kPlaces)
        {
            own.Returns = false;
            continue;
        }
        if (army.Is == State::kField || army.Waits > 0. || own.Chases)
        {
            own.Quiet = 0.;
            continue;
        }
        if (army.Why == Purpose::kHelp && army.Works.empty()) // on the way in
        {
            if (!IsAttacked(own.Place) && !StayOutside(army)) // no road: at least not in there
                BackToDuty(army);
            continue;
        }
        if (army.Works.empty() || own.Now != Drill::Does::kGuards) // they were told something else since then
        {
            own.Returns = false;
            continue;
        }
        if (!army.IsWorking || !army.IsAtMeeting || IsAttacked(own.Place) || !own.Next.empty())
            own.Quiet = 0.;
        else if (Does(army.Side, kReturns) && (own.Quiet += aSeconds) >= kQuietFor)
            BackToDuty(army);
    }
}
