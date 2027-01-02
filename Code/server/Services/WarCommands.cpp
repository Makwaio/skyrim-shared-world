// Orders like in Age of Empires for commanders who are out (31/12/2026 14:55), and what a commander does without any (15:01): "we still
// want commanders to have their own choices in matters and to create their own raiding routes when they have at least 15 guys. As soon as he's
// down to 5 men he retreats, unless the overlord who is playing selects him and forces him to go in, and after that he cannot control himself
// for 15 seconds, and will auto go after enemies within a certain range". Members of War, like Strategy.cpp
#include <Services/War.h>

#include <Structs/BattleMuster.h>
#include <Structs/BattleRoad.h>
#include <Structs/LookoutPlaces.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
constexpr double kNoChoice = 15.;               // seconds
constexpr uint32_t kFewLeft = 5, kRaidsFrom = 15, kRaidsWith = 60;
constexpr double kLooks = 3.;                   // seconds between two looks
constexpr double kSees[] = {5000., 8000., 3000., 0., 0.}; // by Drill::Mood
constexpr double kFromCave = 3500.; // whoever waits in a cave jumps out at those who come that close on the road
constexpr double kInContact = 3000., kMovedOn = 700., kByHim = 900.;
constexpr double kOffRoad = 10000.;
constexpr double kRaidLooks = 60., kRaidAgain = 3., kTiredOfWaiting = 3.; // seconds, and hours of the game
constexpr double kRaidWay = 600., kNextWay = 400.;                        // seconds on the road
constexpr double kGoodChance = 0.5;

double Off(double aX, double aY, double aOtherX, double aOtherY) noexcept
{
    return std::hypot(aX - aOtherX, aY - aOtherY);
}

double Way(size_t aFrom, size_t aTo) noexcept
{
    const BattleRoad* pRoad = aFrom == aTo ? nullptr : BattleRoad::Of(aFrom, aTo);
    return pRoad ? pRoad->GetLength() : 1e18;
}

const char* MenOf(uint8_t aSide) noexcept
{
    return BattleSide::All()[aSide].cpMen;
}

bool PostAt(size_t aPlace) noexcept // a barracks
{
    const auto posts = BattleMuster::All();
    return std::any_of(posts.begin(), posts.end(), [&](const auto& acPost) { return acPost.Hold == aPlace; });
}

using Drill = War::Drill;
constexpr const char* s_moods[] = {"usual", "aggressive", "defensive", "hold", "peaceful"};
constexpr const char* s_forms[] = {"", "line", "box", "staggered", "flank"};
constexpr const char* s_does[] = {"", "move", "amove", "patrol", "guard", "follow", "stop", "attack"};

template <size_t N> uint8_t Which(const char* const (&acWords)[N], const std::string& acWord) noexcept
{
    for (size_t i = 0; i < N; ++i)
    {
        if (acWord == acWords[i])
            return static_cast<uint8_t>(i);
    }
    return 0xFF;
}
} // namespace

const char* War::Drill::MoodName() const noexcept
{
    return s_moods[static_cast<size_t>(Is) % std::size(s_moods)];
}

const char* War::Drill::FormName() const noexcept
{
    return s_forms[Form % std::size(s_forms)];
}

const char* War::Drill::DoesName() const noexcept
{
    return s_does[static_cast<size_t>(Now) % std::size(s_does)];
}

std::string War::Drill::RoundOrder() const noexcept
{
    std::string line = "patrol";
    for (const auto& [x, y] : Round)
        line += " " + std::to_string(x) + " " + std::to_string(y);
    return line + (Loops ? " loop" : " back");
}

void War::NeverHide(const Army& acArmy) noexcept
{
    if (acArmy.Works.empty())
        return;
    if (const auto it = m_meetings.find(acArmy.Works.front().Meet); it != m_meetings.end() && it->second.Alone)
        it->second.Cave = Hideout::kNone;
}

// What was still on its way to them isn't true any more
void War::ForgetRiders(uint32_t aArmy) noexcept
{
    std::vector<uint32_t> old;
    for (const auto& [order, riding] : m_riding)
    {
        if (riding.Army == aArmy)
            old.push_back(order);
    }
    for (const uint32_t cOld : old)
    {
        std::vector<uint32_t> all = CarriedBy(cOld);
        all.push_back(cOld);
        for (const uint32_t cOrder : all)
        {
            m_changes.erase(cOrder);
            if (const auto it = m_issued.find(cOrder); it != m_issued.end())
                it->second.Status = Status::kChanged, it->second.Why = "a later order was faster";
        }
        m_carried.erase(cOld);
        m_riding.erase(cOld);
        std::erase_if(m_dispatches, [&](const auto& acDispatch) { return acDispatch.Order == cOld; });
    }
}

// No courier: the horn is heard at once
void War::HearNow(uint32_t aOrder) noexcept
{
    const auto it = m_changes.find(aOrder);
    if (it == m_changes.end())
        return;
    const Change cChange = std::move(it->second);
    m_changes.erase(it);
    m_riding.erase(aOrder);
    std::erase_if(m_dispatches, [&](const auto& acDispatch) { return acDispatch.Order == aOrder; });
    for (auto& [_, orders] : m_carried)
        std::erase(orders, aOrder);
    Tell(aOrder, cChange, true);
}

// Out of a fight on the road, those they fought let them go
void War::LeaveField(Army& aArmy) noexcept
{
    if (aArmy.Is != State::kField)
        return;
    aArmy.Passed.insert(aArmy.Field);
    for (Army& other : m_armies)
    {
        if (other.Id != aArmy.Id && other.Is == State::kField && other.Field == aArmy.Field)
        {
            aArmy.Passed.insert(other.Id);
            other.Passed.insert(aArmy.Id);
        }
    }
    aArmy.Is = State::kMarch;
    aArmy.Field = 0;
    Regroup(aArmy);
}

bool War::MayOrder(uint32_t aArmy, uint8_t aSide, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    Army* pArmy = Find(aArmy);
    if (!pArmy || pArmy->Side != aSide || pArmy->Is > State::kSiege || !pArmy->Walk.IsOn() || pArmy->Why == Purpose::kMeet)
        aWhyNot = "those men aren't out any more";
    else if (pArmy->Deal)
        aWhyNot = "they were hired for that place, nobody else tells them where to go";
    else if (pArmy->Follows)
        aWhyNot = "they run after a commander, he tells them what to do";
    else if (pArmy->Is == State::kSiege)
        aWhyNot = std::string("they are in the fight for ") + NameOf(pArmy->To) + ". Garrison calls them out of it";
    if (!aWhyNot.empty())
        return false;
    LeaveField(*pArmy);
    if (!pArmy->Walk.IsOn())
    {
        aWhyNot = "nobody is left of them";
        return false;
    }
    pArmy->Waits = 0.; // whoever still gathers goes as he is
    pArmy->Musters = false;
    return true;
}

// Along the road to the spot closest to there, and then they wait. Exactly: where they stand
bool War::SendToSpot(Army& aArmy, double aX, double aY, bool aIsExact) noexcept
{
    std::optional<BattleRoad::Place> spot;
    // At a lookout place: up there. Whoever is told to stop on the way up or down does it at the foot of it
    const auto& cLookouts = LookoutPlace::All();
    const auto cUp = std::find_if(cLookouts.begin(), cLookouts.end(), [&](const LookoutPlace& acOne) { return !aIsExact && std::hypot(acOne.X - aX, acOne.Y - aY) < 300. && BattleRoad::Spur(acOne.Id, false); });
    if (cUp != cLookouts.end())
        spot = BattleRoad::Spur(cUp->Id, false)->At(0.);
    else if (const BattleRoad* pClimb = aIsExact ? ClimbOf(aArmy) : nullptr)
        spot = pClimb->At(aArmy.IsDown ? pClimb->GetLength() : 0.);
    else if (const auto cHead = aArmy.Walk.Head(); aIsExact && cHead)
        spot = BattleRoad::Place{cHead->X, cHead->Y, cHead->Z};
    else
        spot = MeetingSpot(aX, aY);
    if (!spot)
        return false;
    if (const Meeting* pOld = aArmy.Works.empty() ? nullptr : MeetingAt(aArmy.Works.front()); pOld && pOld->Alone)
        m_meetings.erase(aArmy.Works.front().Meet);
    Meeting meeting{};
    meeting.Id = ++m_lastMeeting;
    meeting.Side = aArmy.Side;
    meeting.X = spot->X, meeting.Y = spot->Y, meeting.Z = spot->Z;
    meeting.Alone = true;
    meeting.Cave = aIsExact || aArmy.Own.Chases ? Hideout::kNone : Hideout::At(aX, aY); // running after somebody they hide nowhere
    const uint32_t cId = meeting.Id;
    m_meetings[cId] = std::move(meeting);
    aArmy.Works.clear();
    aArmy.Works.push_back({0xFF, 0xFF, cId});
    aArmy.IsWorking = aArmy.Lags = false;
    aArmy.WorkLegs = 0;
    aArmy.Rally = aArmy.Wants = 0;
    aArmy.Rests = 0.;
    aArmy.Why = Purpose::kHome;
    aArmy.IsMet = true;
    aArmy.Plan = {};
    NextWork(aArmy);
    return !aArmy.Works.empty() && aArmy.Works.front().Meet == cId;
}

void War::Force(Army& aArmy) noexcept
{
    aArmy.Own.IsForced = true;
    aArmy.Own.Free = -1.;
    aArmy.Own.IsOwnIdea = false;
    aArmy.Own.Chases = 0;
}

bool War::DirectNow(uint8_t aSide, uint32_t aArmy, const std::string& acWhat, const std::vector<std::string>& acMore, const std::function<size_t(const std::string&)>& acPlaceOf, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const auto cWord = [&](size_t aAt) { return aAt < acMore.size() ? acMore[aAt] : std::string{}; };
    const auto cNumber = [&](size_t aAt) { return static_cast<uint32_t>(std::strtoul(cWord(aAt).c_str(), nullptr, 10)); };
    const auto cNo = [&](const std::string& acWhy) {
        aWhyNot = acWhy;
        return false;
    };
    aWhyNot.clear();
    Army* pArmy = Find(aArmy);
    if (!pArmy || pArmy->Side != aSide || pArmy->Is > State::kSiege || !pArmy->Walk.IsOn())
        return cNo("those men aren't out any more");
    Army& army = *pArmy;
    if (acWhat == "stance")
    {
        const uint8_t cMood = Which(s_moods, cWord(0));
        if (cMood == 0xFF)
            return cNo("nobody knows that stance");
        army.Own.Is = static_cast<Drill::Mood>(cMood);
        if (army.Own.Is >= Drill::Mood::kHold && army.Own.Chases) // back to where he was
            StopChase(army);
        return true;
    }
    if (acWhat == "form")
    {
        const uint8_t cForm = Which(s_forms, cWord(0));
        if (cForm == 0xFF)
            return cNo("nobody knows that formation");
        army.Own.Form = cForm;
        return true;
    }
    const auto cDone = [&](Drill::Does aDoes) {
        army.Own.Now = aDoes;
        army.Own.Since = m_hours;
        if (const auto cSpot = army.Works.empty() ? std::nullopt : SpotOf(army.Works.front()))
            army.Own.X = cSpot->first, army.Own.Y = cSpot->second;
        if (const Meeting* pMeeting = army.Works.empty() ? nullptr : MeetingAt(army.Works.front()))
        {
            if (const Hideout* pCave = Hideout::Get(pMeeting->Cave)) // where they go back to after a chase
                army.Own.X = pCave->X, army.Own.Y = pCave->Y;
        }
        Force(army);
        if (!acPlayer.empty())
            m_played.insert(aSide);
        return true;
    };
    army.Own.Returns = false; // that was the order before this one
    Run(army, false);
    army.Own.Quiet = 0.;
    if (acWhat == "garrison")
    {
        if (army.Deal)
            return cNo("they were hired for that place, nobody else tells them where to go");
        const auto cHead = army.Walk.Head();
        size_t to = cWord(0).empty() ? BattleRoad::kPlaces : acPlaceOf(cWord(0));
        if (!cWord(0).empty() && (to >= BattleRoad::kPlaces || HolderOf(to) != aSide))
            return cNo("that place isn't yours");
        double least = 1e18;
        for (size_t place = 0; cHead && cWord(0).empty() && place < BattleRoad::kPlaces; ++place)
        {
            const auto cMiddle = HolderOf(place) == aSide && PostAt(place) ? MiddleOf(place) : std::nullopt;
            if (const double cAway = cMiddle ? Off(cMiddle->X, cMiddle->Y, cHead->X, cHead->Y) : 1e18; cAway < least)
                least = cAway, to = place;
        }
        if (to >= BattleRoad::kPlaces)
            return cNo("there's no barracks they could go to");
        ForgetRiders(aArmy);
        if (!acPlayer.empty())
            m_played.insert(aSide);
        if (army.Is == State::kSiege)
        {
            LeaveFight(army, "they are called out of it");
            return true;
        }
        LeaveField(army);
        army.Works.clear();
        army.IsWorking = false;
        army.Waits = 0.;
        army.Musters = false;
        army.Own.Now = Drill::Does::kNothing;
        Force(army);
        army.Start = to;
        TurnHome(army, std::string("Into the barracks at ") + NameOf(to) + ".");
        return true;
    }
    if (army.Is == State::kSiege && !acPlayer.empty() && acWhat != "stop" && !(acWhat == "attack" && acPlaceOf(cWord(0)) == army.To)) // as in Age of Empires: whoever is told to go lets go of them
    {
        std::set<uint32_t> before;
        for (const Army& one : m_armies)
            before.insert(one.Id);
        const size_t cPlace = army.To;
        ForgetRiders(aArmy);
        LeaveFight(army, "they are sent somewhere else");
        const auto it = std::find_if(m_armies.begin(), m_armies.end(), [&](const Army& acOne) { return !before.count(acOne.Id) && acOne.Side == aSide && acOne.From == cPlace && acOne.Is == State::kMarch; });
        if (it == m_armies.end())
            return cNo("nobody gets out of that fight");
        it->Was = aArmy; // the same men go by another number from now on
        return DirectNow(aSide, it->Id, acWhat, acMore, acPlaceOf, acPlayer, aWhyNot);
    }
    if (acWhat == "attack" && acPlaceOf(cWord(0)) < BattleRoad::kPlaces)
    {
        const size_t cPlace = acPlaceOf(cWord(0));
        if (army.Is == State::kSiege && army.To == cPlace) // he's in it. No turning back for now
        {
            Force(army);
            return true;
        }
        if (!MayOrder(aArmy, aSide, aWhyNot))
            return false;
        if (army.Why == Purpose::kAttack && army.To == cPlace) // he stands outside and has his doubts, or goes there already
        {
            ForgetRiders(aArmy);
            army.Wants = 0;
            army.IsUrged = true;
            army.Rests = 0.;
            army.Plan.Takes = BattlePlan::On::kMarch;
            Force(army);
            return true;
        }
        ForgetRiders(aArmy);
        const uint32_t cOrder = MoveTo(aArmy, {static_cast<uint8_t>(cPlace)}, acPlayer, aWhyNot, BattlePlan::On::kMarch);
        if (!cOrder)
            return false;
        HearNow(cOrder);
        army.Own.Now = Drill::Does::kNothing;
        army.IsUrged = true;
        Force(army);
        return true;
    }
    if (!MayOrder(aArmy, aSide, aWhyNot))
        return false;
    ForgetRiders(aArmy);
    const double cX = std::atof(cWord(0).c_str()), cY = std::atof(cWord(1).c_str());
    const auto cHead = army.Walk.Head();
    army.Hunts = 0;
    army.Own.With = army.Own.Prey = 0;
    army.Own.Place = army.Own.Tower = 0xFF;
    army.Own.Round.clear();
    army.Own.At = 0, army.Own.Loops = false;
    if (acWhat == "move" || acWhat == "amove" || acWhat == "patrol")
    {
        if (acWhat == "patrol" && cHead)
            army.Own.OtherX = cHead->X, army.Own.OtherY = cHead->Y, army.Own.IsBack = false;
        if (!SendToSpot(army, cX, cY))
            return cNo("no road comes by there");
        // "patrol x y x y .. loop|back": a route of many points, the first of them first
        if (acWhat == "patrol" && acMore.size() >= 4)
        {
            for (size_t i = 0; i + 1 < acMore.size() && acMore[i] != "loop" && acMore[i] != "back" && army.Own.Round.size() < kMostRound; i += 2)
                army.Own.Round.emplace_back(static_cast<int32_t>(std::lround(std::atof(acMore[i].c_str()))), static_cast<int32_t>(std::lround(std::atof(acMore[i + 1].c_str()))));
            if (army.Own.Round.size() < 2)
                army.Own.Round.clear();
            army.Own.Loops = !army.Own.Round.empty() && acMore.back() == "loop";
            NeverHide(army);
        }
        return cDone(acWhat == "move" ? Drill::Does::kGoes : acWhat == "amove" ? Drill::Does::kStrikes : Drill::Does::kRounds);
    }
    if (acWhat == "help") // in there while somebody attacks it, outside of it after that, and back on duty when it stays quiet
    {
        const size_t cPlace = acPlaceOf(cWord(0));
        if (!MayAid(aSide, cPlace))
            return cNo("they help only you, your friends, and against enemies");
        if (!HelpFrom(army, cPlace))
            return cNo("no road comes by there");
        cDone(Drill::Does::kGuards);
        StartAid(army, cPlace);
        return true;
    }
    if (acWhat == "stop")
        return SendToSpot(army, 0., 0., true) ? cDone(Drill::Does::kStops) : cNo("they can't stop there");
    if (acWhat == "guard")
    {
        std::optional<std::pair<double, double>> at;
        if (!cWord(1).empty()) // "guard <x> <y>": anywhere on the map
            at = std::pair<double, double>(cX, cY);
        else if (cWord(0).starts_with('@'))
        {
            const auto cTower = std::strtoul(cWord(0).c_str() + 1, nullptr, 10);
            for (const Outpost& one : m_outposts)
            {
                if (one.Place == cTower && (one.Side == aSide || GetRelation(aSide, one.Side) == Relation::kAlly))
                    at = std::pair<double, double>(one.X, one.Y), army.Own.Tower = one.Place;
            }
        }
        else if (const size_t cPlace = acPlaceOf(cWord(0)); cPlace < BattleRoad::kPlaces)
        {
            const auto cHolder = HolderOf(cPlace);
            const auto cMiddle = cHolder && (*cHolder == aSide || GetRelation(aSide, *cHolder) == Relation::kAlly) ? MiddleOf(cPlace) : std::nullopt;
            if (cMiddle)
                at = std::pair<double, double>(cMiddle->X, cMiddle->Y), army.Own.Place = static_cast<uint8_t>(cPlace);
        }
        if (!at)
            return cNo("they guard only what is yours or your allies'");
        return SendToSpot(army, at->first, at->second) ? cDone(Drill::Does::kGuards) : cNo("no road comes by there");
    }
    if (acWhat == "follow" || acWhat == "attack")
    {
        const Army* pOther = acWhat == "follow" ? Find(cNumber(0)) : nullptr;
        if (pOther == &army)
            return cNo("they can't follow themselves");
        std::optional<Prey> prey;
        if (pOther && (pOther->Side == aSide || GetRelation(aSide, pOther->Side) == Relation::kAlly) && pOther->Is <= State::kSiege && pOther->Walk.IsOn())
        {
            if (const auto cAt = pOther->Walk.Head())
                prey = Prey{cAt->X, cAt->Y, pOther->Id, pOther->Side};
            army.Own.With = pOther->Id;
        }
        else if (FindPrey)
        {
            prey = FindPrey(cNumber(0));
            army.Own.Prey = cNumber(0);
        }
        if (!prey)
            return cNo("nobody is there any more");
        if (acWhat == "attack" && prey->Side < BattleSide::All().size() && (prey->Side == aSide || GetRelation(aSide, prey->Side) == Relation::kAlly))
            return cNo("that is one of yours");
        if (!SendToSpot(army, prey->X, prey->Y))
            return cNo("no road comes by there");
        if (acWhat == "attack" && Find(prey->Group))
            army.Hunts = prey->Group;
        return cDone(acWhat == "follow" ? Drill::Does::kFollows : Drill::Does::kHunts);
    }
    return cNo("nobody knows that order");
}

// They let whoever they ran after go, and go on with what they did
void War::StopChase(Army& aArmy) noexcept
{
    aArmy.Own.Chases = 0;
    aArmy.Own.Springs = false;
    aArmy.Hunts = 0;
    if (aArmy.Is != State::kMarch || !aArmy.Walk.IsOn())
        return;
    if (aArmy.Own.Meet && m_meetings.count(aArmy.Own.Meet))
    {
        aArmy.Works.clear();
        aArmy.Works.push_back({0xFF, 0xFF, aArmy.Own.Meet});
        aArmy.IsWorking = false;
        aArmy.WorkLegs = 0;
        NextWork(aArmy);
    }
    else
    {
        SendToSpot(aArmy, aArmy.Own.X, aArmy.Own.Y);
        if (aArmy.Own.Now == Drill::Does::kRounds && aArmy.Own.Round.size() >= 2)
            NeverHide(aArmy);
    }
    aArmy.Own.Meet = 0;
}

// Whether they want a fight on the road, whatever others would do
bool War::IsKeen(const Army& acArmy) noexcept
{
    const Drill& own = acArmy.Own;
    return own.Chases || own.Is == Drill::Mood::kAggressive || own.Now == Drill::Does::kStrikes || own.Now == Drill::Does::kRounds || own.Now == Drill::Does::kGuards || own.Now == Drill::Does::kFollows || own.Now == Drill::Does::kHunts;
}

void War::WatchCommands(double aSeconds) noexcept
{
    for (Army& army : m_armies)
    {
        Drill& own = army.Own;
        own.Out = std::max(own.Out - aSeconds, 0.);
        if (!own.IsForced || own.Free < 0.)
            continue;
        if ((own.Free -= aSeconds) <= 0.)
            own.IsForced = false, own.Free = -1.;
    }
    if ((m_raidsIn -= aSeconds) <= 0.)
    {
        m_raidsIn = kRaidLooks;
        RaidByThemselves();
    }
    if ((m_commandsIn -= aSeconds) > 0.)
        return;
    m_commandsIn = kLooks;
    struct One
    {
        Army* pArmy;
        Battle::Spot At;
    };
    std::vector<One> all;
    for (Army& army : m_armies)
    {
        if (army.Is == State::kMarch && army.Waits <= 0. && army.Walk.IsOn() && !army.Walk.AreHiding())
        {
            if (const auto cHead = army.Walk.Head())
                all.push_back({&army, *cHead});
        }
    }
    std::vector<Army*> armies;
    for (Army& army : m_armies)
    {
        if (army.Is <= State::kSiege && army.Walk.IsOn() && army.Waits <= 0. && army.Why != Purpose::kMeet && !army.Follows && !army.Deal && !army.IsByHand)
            armies.push_back(&army);
    }
    for (Army* pArmy : armies)
    {
        Army& army = *pArmy;
        Drill& own = army.Own;
        const auto cHead = army.Is == State::kMarch ? army.Walk.Head() : std::nullopt;
        if (army.Is > State::kSiege)
            continue;
        const Hideout* pCave = HidesIn(army);
        const bool cIsAmbush = pCave && Ambushes(army);
        // The enemy closest to them
        Army* pFoe = nullptr;
        Battle::Spot foe{};
        double away = 1e18;
        for (const One& one : all)
        {
            if (!cHead || one.pArmy == &army || one.pArmy->Is != State::kMarch || one.pArmy->Side == army.Side || army.Passed.count(one.pArmy->Id) ||
                (one.pArmy->Id != army.Hunts && (cIsAmbush ? !MayAmbush(army.Side, one.pArmy->Side) : GetRelation(army.Side, one.pArmy->Side) != Relation::kEnemy || HasTruce(army.Side, one.pArmy->Side))))
                continue;
            double is = Off(one.At.X, one.At.Y, cHead->X, cHead->Y);
            if (army.Spur == kInCave && ClimbOf(army)) // whoever passes on the road below passes their ambush
                is = std::min(is, Off(one.At.X, one.At.Y, army.CaveFoot.X, army.CaveFoot.Y));
            if (is < away)
                away = is, pFoe = one.pArmy, foe = one.At;
        }
        const bool cIsFight = army.Is != State::kMarch, cWaits = army.IsWorking && army.IsAtMeeting;
        if (own.IsForced && own.Free < 0. && (cIsFight || away < kInContact || cWaits))
            own.Free = kNoChoice;
        // Down to five: he saves those who are left, unless they are more than the others by now
        const uint32_t cMen = army.Left.value_or(army.Walk.GetAlive());
        if (cMen <= kFewLeft && army.Sent > kFewLeft && !own.IsForced && !(army.Why == Purpose::kHome && army.Works.empty()) && (cIsFight || away < kInContact) && !(cIsFight && army.Is == State::kSiege && IsByHand(static_cast<uint8_t>(army.To))))
        {
            uint32_t others = pFoe ? pFoe->Walk.GetAlive() : 0;
            if (army.Is == State::kField)
            {
                const auto it = std::find_if(m_fields.begin(), m_fields.end(), [&](const Field& acOne) { return acOne.Id == army.Field; });
                others = it != m_fields.end() ? CountIn(*it, 1 - army.Half) : 0;
            }
            else if (army.Is == State::kSiege)
                others = static_cast<uint32_t>(DefendersAt(army.To));
            if (others >= cMen)
            {
                m_news.push_back("only " + std::to_string(cMen) + " " + MenOf(army.Side) + " are left of " + std::to_string(army.Sent) + ", their commander takes them home");
                own = {};
                if (army.Is == State::kSiege)
                    LeaveFight(army, "only " + std::to_string(cMen) + " of them are left");
                else
                {
                    LeaveField(army);
                    army.Works.clear();
                    army.IsWorking = false;
                    TurnHome(army, "There are only " + std::to_string(cMen) + " of us left. Back home!");
                }
                continue;
            }
        }
        if (cIsFight || !cHead)
            continue;
        const auto cSpot = army.Works.empty() ? std::nullopt : SpotOf(army.Works.front());
        const bool cIsTold = own.Now != Drill::Does::kNothing || cWaits;
        // What he sees he goes for: when he was sent to look for them, or once he may think for himself again
        const bool cIsOnLook = own.Now == Drill::Does::kStrikes || own.Now == Drill::Does::kRounds || own.Now == Drill::Does::kGuards;
        const double cSeesSo = std::max(cIsOnLook ? kSees[0] : 0., kSees[static_cast<size_t>(own.Is) % std::size(kSees)]);
        const double cReach = own.Is >= Drill::Mood::kHold || (pCave && !cIsAmbush) ? 0. : cIsAmbush && own.Is != Drill::Mood::kAggressive ? kFromCave : cSeesSo;
        const bool cMayChoose = cIsAmbush || (!own.IsForced || cIsOnLook) && (cIsTold || own.Springs || (own.Is == Drill::Mood::kAggressive && !army.Works.empty())) && own.Now != Drill::Does::kHunts && (own.Now != Drill::Does::kFollows || own.Is == Drill::Mood::kAggressive);
        const bool cDares = pFoe && (own.Is == Drill::Mood::kAggressive || own.Chases == pFoe->Id || ForceOf(*pFoe) <= 2. * ForceOf(army));
        if (cMayChoose && pFoe && cDares && away < cReach * (own.Chases == pFoe->Id ? 1.5 : 1.) && !pFoe->IsByHand)
        {
            if (own.Chases != pFoe->Id)
            {
                const Meeting* pMeeting = army.Works.empty() ? nullptr : MeetingAt(army.Works.front());
                if (!own.Chases && pMeeting && !pMeeting->Alone)
                    own.Meet = pMeeting->Id;
                if (own.Now == Drill::Does::kNothing && !own.Meet && cSpot)
                    own.X = cSpot->first, own.Y = cSpot->second;
                if (own.Now == Drill::Does::kNothing && !own.Meet && !cSpot)
                    own.X = cHead->X, own.Y = cHead->Y;
                if (cIsAmbush) // and back in there after that
                {
                    own.X = pCave->X, own.Y = pCave->Y;
                    own.Springs = true;
                    own.IsForced = false, own.Free = -1.;
                    m_tidings.push_back({army.Side, "Orders", "Ambush! " + std::to_string(cMen) + " of your men jump out of " + pCave->cpName + " at " + std::to_string(pFoe->Walk.GetAlive()) + " " + MenOf(pFoe->Side) + "."});
                }
                own.Chases = pFoe->Id;
                army.Hunts = pFoe->Id;
                if (SendToSpot(army, foe.X, foe.Y))
                    army.Says = cIsAmbush ? "Now! Out of the cave, at them!" : "There they are! After them!";
                m_news.push_back(std::to_string(cMen) + " " + MenOf(army.Side) + (cIsAmbush ? std::string(" jump out of ") + pCave->cpName + " at " : " go for ") + std::to_string(pFoe->Walk.GetAlive()) + " " + MenOf(pFoe->Side) + " they have seen");
            }
            else if (!cSpot || (army.IsWorking && Off(cSpot->first, cSpot->second, foe.X, foe.Y) > kMovedOn))
                SendToSpot(army, foe.X, foe.Y);
            continue;
        }
        if (own.Chases)
        {
            StopChase(army);
            continue;
        }
        if (!own.Next.empty() && IsThrough(army))
        {
            TakeNext(army.Id);
            continue;
        }
        switch (own.Now)
        {
        case Drill::Does::kRounds:
            if (cWaits && own.Round.size() >= 2)
            {
                const auto cPoints = static_cast<uint32_t>(own.Round.size());
                if (own.Loops) // round and round. IsBack: he has been round once
                {
                    own.At = (own.At + 1) % cPoints;
                    own.IsBack = own.IsBack || !own.At;
                }
                else // there and back
                {
                    if (own.At >= cPoints - 1)
                        own.IsBack = true;
                    else if (!own.At)
                        own.IsBack = false;
                    own.At = own.IsBack ? std::min(own.At, cPoints - 1) - 1 : own.At + 1;
                }
                own.X = own.Round[own.At].first, own.Y = own.Round[own.At].second;
                if (SendToSpot(army, own.X, own.Y))
                {
                    NeverHide(army);
                    army.Says = "On we go, and keep your eyes open.";
                }
            }
            else if (cWaits)
            {
                own.IsBack = !own.IsBack;
                const double cToX = own.IsBack ? own.OtherX : own.X, cToY = own.IsBack ? own.OtherY : own.Y;
                if (SendToSpot(army, cToX, cToY))
                    army.Says = "Back again, and keep your eyes open.";
            }
            break;
        case Drill::Does::kGuards:
            if (own.Returns && JoinStorm(army, own.Place))
                break;
            if (own.Place < BattleRoad::kPlaces && std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acOther) {
                    return acOther.To == own.Place && acOther.Why == Purpose::kAttack && acOther.Is == State::kSiege && acOther.Side != army.Side && GetRelation(army.Side, acOther.Side) != Relation::kAlly;
                }))
                GoIn(army, own.Place);
            break;
        case Drill::Does::kFollows:
        case Drill::Does::kHunts:
        {
            std::optional<Prey> prey;
            if (const Army* pOther = own.With ? Find(own.With) : nullptr; pOther && pOther->Is <= State::kSiege && pOther->Walk.IsOn())
            {
                const auto cAt = pOther->Walk.Head();
                if (pOther->Is == State::kSiege && pOther->Why == Purpose::kAttack && GetRelation(army.Side, HolderOf(pOther->To).value_or(army.Side)) == Relation::kEnemy) // into the fight with them
                {
                    GoStorm(army, pOther->To);
                    break;
                }
                if (cAt)
                    prey = Prey{cAt->X, cAt->Y, pOther->Id, pOther->Side};
            }
            else if (own.Prey && FindPrey)
                prey = FindPrey(own.Prey);
            if (!prey)
            {
                army.Hunts = 0;
                own.Now = Drill::Does::kStops;
                if (SendToSpot(army, 0., 0., true))
                    army.Says = own.With ? "We have lost the others. We wait here." : "Nobody is there any more. We wait here.";
                own.With = own.Prey = 0;
                break;
            }
            if (Off(prey->X, prey->Y, cHead->X, cHead->Y) > kByHim && (!cSpot || Off(cSpot->first, cSpot->second, prey->X, prey->Y) > kMovedOn) && ((cWaits && Off(own.X, own.Y, prey->X, prey->Y) > 500.) || !cSpot || Off(own.X, own.Y, prey->X, prey->Y) > kMovedOn * 2.))
            {
                own.X = prey->X, own.Y = prey->Y;
                SendToSpot(army, prey->X, prey->Y);
            }
            break;
        }
        default: break;
        }
    }
}

// The place they guard is attacked: in there, with those who hold it
void War::GoIn(Army& aArmy, size_t aPlace) noexcept
{
    const auto cHead = aArmy.Walk.Head();
    const BattleRoad* pBest = nullptr;
    double best = kOffRoad;
    size_t from = aArmy.From;
    for (size_t place = 0; cHead && place < BattleRoad::kPlaces; ++place)
    {
        const BattleRoad* pRoad = place != aPlace ? BattleRoad::Of(place, aPlace) : nullptr;
        float off = 0.f;
        if (!pRoad)
            continue;
        static_cast<void>(pRoad->Find(cHead->X, cHead->Y, 0., pRoad->GetLength(), &off));
        if (off < best)
            best = off, pBest = pRoad, from = place;
    }
    if (!pBest)
        return;
    aArmy.Works.clear();
    aArmy.IsWorking = false;
    aArmy.Own.Now = Drill::Does::kNothing;
    aArmy.Own.Place = aArmy.Own.Returns ? static_cast<uint8_t>(aPlace) : 0xFF;
    aArmy.Own.Quiet = 0.;
    aArmy.Why = Purpose::kHelp;
    aArmy.To = aPlace;
    aArmy.From = from;
    aArmy.Via.clear();
    aArmy.Then = BattleRoad::kPlaces;
    aArmy.Says = std::string("They attack ") + NameOf(aPlace) + "! In there with us!";
    aArmy.Walk.Halt(false);
    aArmy.Walk.Turn(*pBest);
    m_news.push_back(std::to_string(aArmy.Walk.GetAlive()) + " " + MenOf(aArmy.Side) + " who guard " + NameOf(aPlace) + " go in to help");
}

// Up to three places of enemies, one after the other, that so many men can take
std::vector<uint8_t> War::RaidRoute(uint8_t aSide, size_t aFrom, double aMen) noexcept
{
    std::vector<uint8_t> route;
    size_t from = aFrom;
    double men = aMen, most = kRaidWay;
    while (route.size() < 3)
    {
        size_t best = BattleRoad::kPlaces;
        double weight = 0.;
        for (size_t goal = 0; goal < BattleRoad::kPlaces; ++goal)
        {
            const auto cOwner = HolderOf(goal);
            if (!cOwner || *cOwner == aSide || !IsAttackable(goal) || std::count(route.begin(), route.end(), goal) || GetRelation(aSide, *cOwner) != Relation::kEnemy || HasTruce(aSide, *cOwner) || IsBarred(aSide, *cOwner, goal) || IsSpared(aSide, *cOwner))
                continue;
            const double cTime = Way(from, goal) / std::max(m_rules.Road.Pace, 1.);
            if (cTime > most || LacksRam(aSide, from, goal))
                continue;
            if (std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Side == aSide && acArmy.To == goal && acArmy.Why == Purpose::kAttack && acArmy.Is <= State::kSiege; }))
                continue;
            if (!IsKnown(aSide, goal)) // what the beggars tell
                m_camps[aSide].Known[goal] = {std::round(DefendersAt(goal) * std::uniform_real_distribution<double>(1. - m_rules.Posts.Hearsay, 1. + m_rules.Posts.Hearsay)(m_random)), m_hours};
            const double cChance = Believes(aSide, goal, men);
            const double cWorth = cChance < kGoodChance ? 0. : cChance * ((TownAt(goal) ? PeopleOf(goal) : 10.) + 15.) / (cTime / 60. + 5.);
            if (cWorth > weight)
                weight = cWorth, best = goal;
        }
        if (best == BattleRoad::kPlaces)
            break;
        route.push_back(static_cast<uint8_t>(best));
        from = best;
        men *= 0.7; // some fall, some stay there
        most = kNextWay;
    }
    return route;
}

// A commander with fifteen men or more and nothing to do doesn't wait forever. Only at whom their side is at war with, and
// only while its player leaves the men without orders to their officers (auto)
void War::RaidByThemselves() noexcept
{
    if (!m_rules.Posts.IsOn || !m_rules.Battles.IsOn)
        return;
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        if (!m_played.count(side) || !IsAutoOn(side) || IsBeaten(side) || (BattleSide::All()[side].IsNocturnal && IsDaylight()))
            continue;
        if (const auto it = m_raidedAt.find(side); it != m_raidedAt.end() && m_hours - it->second < kRaidAgain)
            continue;
        const auto cPath = [&](const std::vector<uint8_t>& acRoute) {
            std::string text;
            for (size_t i = 0; i < acRoute.size(); ++i)
                text += (i ? i + 1 == acRoute.size() ? " and then " : ", " : "") + std::string(NameOf(acRoute[i]));
            return text;
        };
        // Who stands around out there first
        bool isDone = false;
        for (Army& army : m_armies)
        {
            const Drill& own = army.Own;
            if (isDone || army.Side != side || army.Is != State::kMarch || army.Deal || !army.IsWorking || !army.IsAtMeeting || own.Now != Drill::Does::kGoes || HidesIn(army) || own.IsForced || own.Chases || own.Is >= Drill::Mood::kDefensive ||
                m_hours - own.Since < kTiredOfWaiting || army.Walk.GetAlive() < kRaidsFrom || !army.Walk.CountCaptains())
                continue;
            const auto cHead = army.Walk.Head();
            const size_t cNear = cHead ? PlaceNear(BattleRoad::Place{cHead->X, cHead->Y, cHead->Z}) : BattleRoad::kPlaces;
            const auto cRoute = cNear < BattleRoad::kPlaces ? RaidRoute(side, cNear, army.Walk.GetAlive()) : std::vector<uint8_t>{};
            std::string why;
            const uint32_t cMen = army.Walk.GetAlive(), cOrder = cRoute.empty() ? 0u : MoveTo(army.Id, cRoute, "", why, BattlePlan::On::kInvade);
            if (!cOrder)
                continue;
            HearNow(cOrder);
            army.Own.Now = Drill::Does::kNothing;
            army.Own.IsOwnIdea = isDone = true;
            army.Says = "We have waited long enough. " + cPath(cRoute) + ", they are ours!";
            m_tidings.push_back({side, "Orders", "A commander of yours has waited long enough. He goes on a raid with " + std::to_string(cMen) + " men: " + cPath(cRoute) + "."});
            m_news.push_back(std::to_string(cMen) + " " + MenOf(side) + " go on a raid of their own: " + cPath(cRoute));
        }
        // Then the barracks with the most men who may leave
        size_t from = BattleRoad::kPlaces;
        std::vector<uint8_t> route;
        double most = kRaidsFrom;
        for (size_t place = 0; !isDone && place < BattleRoad::kPlaces; ++place)
        {
            if (HolderOf(place) != side || IsThreatened(place) || IsCalledTo(side, place) || !CommandersAt(side, static_cast<uint8_t>(place)))
                continue;
            const double cCan = WhoCanGo(side, place) - NewAt(place);
            if (cCan < most)
                continue;
            if (auto its = RaidRoute(side, place, std::min<double>(cCan, kRaidsWith)); !its.empty())
                most = cCan, from = place, route = std::move(its);
        }
        if (from < BattleRoad::kPlaces)
        {
            const size_t cGoal = route.back();
            std::vector<uint8_t> via(route.begin(), std::prev(route.end()));
            if (!via.empty() && !BattleRoad::Along(from, via, cGoal))
                via.clear();
            const size_t cTo = via.empty() ? route.front() : cGoal;
            const uint32_t cMen = static_cast<uint32_t>(std::min<double>(std::floor(most), kRaidsWith));
            if (Army* pArmy = Send(side, Purpose::kAttack, from, cTo, cMen, false, 0., 20., 0, via))
            {
                const uint32_t cId = pArmy->Id;
                pArmy->Plan.Via = via;
                pArmy->Plan.Takes = via.empty() ? BattlePlan::On::kUsual : BattlePlan::On::kInvade;
                pArmy->Own.IsOwnIdea = isDone = true;
                Spend(side, cMen, from);
                m_setOffs.push_back({from, cTo, side, cId, cMen});
                m_tidings.push_back({side, "Orders", std::string("A commander from ") + NameOf(from) + " goes on a raid of his own with " + std::to_string(cMen) + " men: " + cPath(via.empty() ? std::vector<uint8_t>{route.front()} : route) + "."});
            }
        }
        if (isDone)
            m_raidedAt[side] = m_hours;
    }
}

std::string War::WriteCommands() const noexcept
{
    std::string text;
    for (const Army& army : m_armies)
    {
        const Drill& own = army.Own;
        if (army.Is > State::kField || own == Drill{})
            continue;
        text += "drill " + std::to_string(army.Id);
        for (const long cOne : {static_cast<long>(own.Is), static_cast<long>(own.Now), static_cast<long>(own.Form), static_cast<long>(own.Place), static_cast<long>(own.Tower), static_cast<long>(own.With), std::lround(own.X), std::lround(own.Y),
                                std::lround(own.OtherX), std::lround(own.OtherY), static_cast<long>(own.IsBack), static_cast<long>(own.IsOwnIdea), std::lround(own.Since), static_cast<long>(own.Returns), std::lround(own.Quiet)})
            text += " " + std::to_string(cOne);
        if (own.Now == Drill::Does::kRounds && own.Round.size() >= 2) // a route: "round <loops> <at> x y x y .."
        {
            text += " round " + std::to_string(static_cast<int>(own.Loops)) + " " + std::to_string(own.At);
            for (const auto& [x, y] : own.Round)
                text += " " + std::to_string(x) + " " + std::to_string(y);
        }
        text += "\n";
    }
    return text;
}

bool War::ReadCommands(const std::vector<std::string>& acWord) noexcept
{
    if (acWord.size() < 15 || acWord[0] != "drill")
        return false;
    const auto cNumber = [&](size_t aAt) { return std::atol(acWord[aAt].c_str()); };
    if (Army* pArmy = Find(static_cast<uint32_t>(std::strtoul(acWord[1].c_str(), nullptr, 10))))
    {
        Drill& own = pArmy->Own;
        own.Is = static_cast<Drill::Mood>(std::clamp(cNumber(2), 0l, 4l));
        own.Now = static_cast<Drill::Does>(std::clamp(cNumber(3), 0l, 7l));
        own.Form = static_cast<uint8_t>(std::clamp(cNumber(4), 0l, 4l));
        own.Place = static_cast<uint8_t>(cNumber(5)), own.Tower = static_cast<uint8_t>(cNumber(6));
        own.With = static_cast<uint32_t>(std::strtoul(acWord[7].c_str(), nullptr, 10));
        own.X = static_cast<double>(cNumber(8)), own.Y = static_cast<double>(cNumber(9)), own.OtherX = static_cast<double>(cNumber(10)), own.OtherY = static_cast<double>(cNumber(11));
        own.IsBack = cNumber(12) != 0, own.IsOwnIdea = cNumber(13) != 0;
        own.Since = static_cast<double>(cNumber(14));
        if (acWord.size() > 16)
            own.Returns = cNumber(15) != 0 && own.Place < BattleRoad::kPlaces, own.Quiet = static_cast<double>(cNumber(16));
        own.Round.clear();
        if (acWord.size() > 23 && acWord[17] == "round")
        {
            for (size_t i = 20; i + 1 < acWord.size() && own.Round.size() < kMostRound; i += 2)
                own.Round.emplace_back(static_cast<int32_t>(cNumber(i)), static_cast<int32_t>(cNumber(i + 1)));
            own.Loops = cNumber(18) != 0;
            own.At = std::min<uint32_t>(static_cast<uint32_t>(std::max(cNumber(19), 0l)), static_cast<uint32_t>(own.Round.size()) - 1);
        }
        if (own.Now == Drill::Does::kHunts) // numbers of bodies are others after a start
            own.Now = Drill::Does::kGoes;
    }
    return true;
}
