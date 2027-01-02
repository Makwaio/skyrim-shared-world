// A meeting point for all units (31/12/2026 14:35): "meet <x> <y> [place.place..]". Everybody who can leave those barracks walks
// there and waits with his commander, and so does everybody who is trained there after that, until it's ended or a commander is told
// something else. It's a spot in Army::Works, see WarWorks.cpp. Members of War
#include <Services/War.h>

#include <Structs/BattleRoad.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
constexpr double kLooks = 5.;           // seconds between two looks at the barracks
constexpr double kLeast = 5., kEnough = 10.; // so many leave together: at the first call, and those trained later
constexpr double kNextCall = 0.75;      // war hours until they look for new ones at a place
constexpr double kInOne = 100.;         // under one commander
constexpr size_t kAtOnce = 3;           // places, at one look
constexpr double kClosestPlaces = 14;
constexpr double kOutside = 3600.;      // units: not in the middle of a town
constexpr double kOffRoad = 1e9;        // wherever somebody points they go to the closest road, a checkpoint can be anywhere (01/01/2027)
constexpr uint32_t kFewHere = 20;       // smaller groups go under the commander of another one
constexpr uint32_t kMostTogether = 200;

double Off(double aX, double aY, double aOtherX, double aOtherY) noexcept
{
    return std::hypot(aX - aOtherX, aY - aOtherY);
}
} // namespace

const War::Meeting* War::MeetingAt(const WorkSpot& acSpot) const noexcept
{
    const auto it = acSpot.Meet ? m_meetings.find(acSpot.Meet) : m_meetings.end();
    return it == m_meetings.end() ? nullptr : &it->second;
}

bool War::IsCalledTo(uint8_t aSide, size_t aPlace) const noexcept
{
    return std::any_of(m_meetings.begin(), m_meetings.end(), [&](const auto& acOne) { return acOne.second.Side == aSide && acOne.second.Takes(aPlace); });
}

// The spot of a road that is closest to where they pointed, but not in the streets of a place
std::optional<BattleRoad::Place> War::MeetingSpot(double aX, double aY) noexcept
{
    std::vector<std::pair<double, size_t>> places;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (const auto cMiddle = MiddleOf(place))
            places.emplace_back(Off(cMiddle->X, cMiddle->Y, aX, aY), place);
    }
    std::sort(places.begin(), places.end());
    places.resize(std::min(places.size(), static_cast<size_t>(kClosestPlaces)));
    std::optional<BattleRoad::Place> best;
    double least = kOffRoad;
    for (const auto& [_, from] : places)
    {
        for (const auto& [_2, to] : places)
        {
            const BattleRoad* pRoad = from < to ? BattleRoad::Of(from, to) : nullptr;
            if (!pRoad)
                continue;
            float off = 0.f;
            const double cWay = pRoad->Find(static_cast<float>(aX), static_cast<float>(aY), 0., pRoad->GetLength(), &off);
            if (off >= least)
                continue;
            // Out of the town along that road, to whichever side is closer
            const auto cIsOutside = [&](const BattleRoad::Place& acAt) { return std::none_of(places.begin(), places.end(), [&](const auto& acOne) { const auto cMiddle = MiddleOf(acOne.second); return Off(cMiddle->X, cMiddle->Y, acAt.X, acAt.Y) < kOutside; }); };
            for (double step = 0.; step < kOutside * 2.5; step += 200.)
            {
                std::optional<BattleRoad::Place> here;
                for (const double cAt : {cWay + step, cWay - step})
                {
                    const BattleRoad::Place cSpot = pRoad->At(std::clamp(cAt, 0., pRoad->GetLength()));
                    if (!here && cIsOutside(cSpot))
                        here = cSpot;
                }
                if (!here)
                    continue;
                if (const double cFar = Off(here->X, here->Y, aX, aY); cFar < least)
                    least = cFar, best = here;
                break;
            }
        }
    }
    return best;
}

uint32_t War::CallMeeting(uint8_t aSide, double aX, double aY, const std::vector<uint8_t>& acFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto cSpot = MeetingSpot(aX, aY);
    if (!cSpot)
    {
        aWhyNot = "no road comes by there";
        return 0;
    }
    Meeting meeting{};
    meeting.Id = ++m_lastMeeting;
    meeting.Side = aSide;
    meeting.X = cSpot->X, meeting.Y = cSpot->Y, meeting.Z = cSpot->Z;
    meeting.By = acPlayer;
    meeting.From = acFrom;
    std::sort(meeting.From.begin(), meeting.From.end());
    // A barracks has one of them. Whoever was called to one that nobody is called to any more comes over here
    std::vector<uint32_t> old;
    for (auto& [id, other] : m_meetings)
    {
        if (other.Side != aSide || other.Alone)
            continue;
        if (other.Of != 0xFF) // a barracks' own gather point: there's another one now
        {
            if (!meeting.Takes(other.Of))
                continue;
            if (!acFrom.empty()) // whoever is out there stays, only the barracks was picked
                other.Of = 0xFF, other.Alone = true, other.New = {};
            else
                old.push_back(id);
            continue;
        }
        if (acFrom.empty())
            old.push_back(id);
        else if (!other.From.empty())
        {
            std::erase_if(other.From, [&](uint8_t aPlace) { return meeting.Takes(aPlace); });
            if (other.From.empty())
                old.push_back(id);
        }
    }
    const uint32_t cId = meeting.Id;
    m_meetings[cId] = std::move(meeting);
    for (const uint32_t cOld : old)
        m_meetings.erase(cOld);
    std::vector<uint32_t> move;
    for (const Army& army : m_armies)
    {
        if (army.Side == aSide && army.Is == State::kMarch && !army.Works.empty() && std::count(old.begin(), old.end(), army.Works.front().Meet))
            move.push_back(army.Id);
    }
    for (const uint32_t cArmy : move)
    {
        Army& army = *Find(cArmy);
        army.Works.clear(); // they stay where they are until the courier is there
        army.Works.push_back({0xFF, 0xFF, cId});
        NextWork(army);
    }
    if (!acPlayer.empty())
        m_played.insert(aSide);
    m_news.push_back(TitleOf(aSide) + " calls everybody" + (acFrom.empty() ? std::string() : " of " + std::to_string(acFrom.size()) + " places") + " to a meeting point by " + PlaceNearTo(cSpot->X, cSpot->Y));
    return cId;
}

uint32_t War::MoveToSpot(uint32_t aArmy, double aX, double aY, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const Army* pArmy = Find(aArmy);
    const auto cSpot = pArmy ? MeetingSpot(aX, aY) : std::nullopt;
    if (!cSpot)
    {
        aWhyNot = pArmy ? "no road comes by there" : "those men aren't out any more";
        return 0;
    }
    Meeting meeting{};
    meeting.Id = ++m_lastMeeting;
    meeting.Side = pArmy->Side;
    meeting.X = cSpot->X, meeting.Y = cSpot->Y, meeting.Z = cSpot->Z;
    meeting.By = acPlayer;
    meeting.Alone = true;
    meeting.Cave = Hideout::At(aX, aY);
    const uint32_t cId = meeting.Id;
    m_meetings[cId] = std::move(meeting);
    Change change{};
    change.IsWorks = true;
    change.Works.push_back({0xFF, 0xFF, cId});
    const uint32_t cOrder = RideAfter(aArmy, std::move(change), acPlayer, aWhyNot);
    if (!cOrder)
        m_meetings.erase(cId);
    return cOrder;
}

bool War::IsSameSpot(const WorkSpot& acOne, const WorkSpot& acOther) const noexcept
{
    const Meeting *pOne = MeetingAt(acOne), *pOther = MeetingAt(acOther);
    return pOne && pOther && Off(pOne->X, pOne->Y, pOther->X, pOther->Y) < 2500.;
}

std::optional<std::pair<double, double>> War::SpotOf(const WorkSpot& acSpot) const noexcept
{
    const Meeting* pMeeting = MeetingAt(acSpot);
    return pMeeting ? std::optional(std::pair(pMeeting->X, pMeeting->Y)) : std::nullopt;
}

bool War::EndMeeting(uint8_t aSide, uint32_t aId, std::string& aWhyNot) noexcept
{
    const auto it = m_meetings.find(aId);
    if (it == m_meetings.end() || it->second.Side != aSide || it->second.Alone || it->second.Of != 0xFF)
    {
        aWhyNot = "that meeting point is gone already";
        return false;
    }
    m_meetings.erase(it); // WatchWorks sends them home
    return true;
}

std::string War::PlaceNearTo(double aX, double aY) noexcept
{
    double least = 1e18;
    size_t closest = 0;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cMiddle = MiddleOf(place);
        if (const double cAway = cMiddle ? Off(cMiddle->X, cMiddle->Y, aX, aY) : 1e18; cAway < least)
            least = cAway, closest = place;
    }
    return NameOf(closest);
}

std::vector<War::Meeting> War::MeetingsOf(uint8_t aSide) const noexcept
{
    std::vector<Meeting> all;
    for (const auto& [id, meeting] : m_meetings)
    {
        if (meeting.Side != aSide || meeting.Alone || meeting.Of != 0xFF)
            continue;
        Meeting one = meeting;
        for (const Army& army : m_armies)
        {
            if (army.Side != aSide || army.Is > State::kField || !army.Walk.IsOn() || army.Works.empty() || army.Works.front().Meet != id)
                continue;
            one.Armies.push_back(army.Id);
            (army.IsWorking ? one.Here : one.Coming) += army.Walk.GetAlive();
        }
        all.push_back(std::move(one));
    }
    return all;
}

void War::WatchMeetings(double aSeconds) noexcept
{
    // Small groups who are there go under the commander of another one
    for (Army& army : m_armies)
    {
        if (army.Works.empty() || !army.Works.front().Meet || !army.IsWorking || army.Is != State::kMarch || army.Walk.GetAlive() >= kFewHere)
            continue;
        Army* pOther = nullptr;
        for (Army& other : m_armies)
        {
            if (other.Id != army.Id && other.Side == army.Side && other.Is == State::kMarch && other.IsWorking && !other.Works.empty() && other.Works.front().Meet == army.Works.front().Meet && other.Walk.GetAlive() + army.Walk.GetAlive() <= kMostTogether &&
                (!pOther || other.Walk.GetAlive() < pOther->Walk.GetAlive()))
                pOther = &other;
        }
        if (!pOther)
            continue;
        const uint32_t cMen = army.Walk.GetAlive();
        AddMen(*pOther, cMen, army.Mix);
        army.Works.clear();
        army.IsWorking = false;
        army.Walk.Stop();
        army.Is = State::kHeld;
        army.Over = 0.;
        army.Why = Purpose::kHome;
    }
    m_nextMeeting -= aSeconds;
    if (m_nextMeeting > 0. || m_meetings.empty())
        return;
    m_nextMeeting = kLooks;
    // A spot of his own is forgotten when he has gone on, and no courier has it with him any more
    std::erase_if(m_meetings, [&](const auto& acOne) {
        const uint32_t cId = acOne.first;
        const auto cHas = [cId](const std::vector<WorkSpot>& acWorks) { return std::any_of(acWorks.begin(), acWorks.end(), [cId](const WorkSpot& acSpot) { return acSpot.Meet == cId; }); };
        return acOne.second.Alone && std::none_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.Is <= State::kSiege && cHas(acArmy.Works); }) && std::none_of(m_changes.begin(), m_changes.end(), [&](const auto& acChange) { return cHas(acChange.second.Works); });
    });
    WatchPoints();
    for (auto& [id, meeting] : m_meetings)
    {
        size_t sent = 0;
        for (size_t place = 0; place < BattleRoad::kPlaces && sent < kAtOnce; ++place)
        {
            if (!meeting.Takes(place) || HolderOf(place) != meeting.Side || IsHeld(place) || IsStormed(place) || IsRung(place) || IsThreatened(place))
                continue;
            const auto cLast = meeting.Next.find(static_cast<uint8_t>(place));
            if (cLast != meeting.Next.end() && m_hours < cLast->second)
                continue;
            const double cCan = WhoCanGo(meeting.Side, place);
            if (cCan < (cLast == meeting.Next.end() ? kLeast : kEnough))
            {
                meeting.Next[static_cast<uint8_t>(place)] = m_hours + kNextCall;
                continue;
            }
            Kinds all{};
            all.fill(std::numeric_limits<uint16_t>::max());
            std::string why;
            const uint32_t cArmy = SendOut(meeting.Side, static_cast<uint8_t>(place), PickMen(meeting.Side, place, all, std::min(cCan, kInOne)), {{0xFF, 0xFF, id}}, meeting.By, why);
            if (!cArmy || cCan <= kInOne)
                meeting.Next[static_cast<uint8_t>(place)] = m_hours + kNextCall;
            ++sent;
        }
    }
}

std::string War::WriteMeetings(const std::function<std::string(size_t)>& acWordOf) const noexcept
{
    std::string text;
    for (const auto& [id, meeting] : m_meetings)
    {
        text += (meeting.Alone ? "spot " : meeting.Of != 0xFF ? "point " : "meeting ") + std::to_string(id) + " " + BattleSide::All()[meeting.Side].cpKey + " " + std::to_string(static_cast<long>(meeting.X)) + " " + std::to_string(static_cast<long>(meeting.Y)) + " " + std::to_string(static_cast<long>(meeting.Z)) + " " + (meeting.By.empty() ? "-" : meeting.By);
        for (const uint8_t cPlace : meeting.From)
            text += " " + acWordOf(cPlace);
        text += "\n";
        // By themselves: an older server leaves these lines out
        if (meeting.Aim < BattleRoad::kPlaces)
            text += "aim " + std::to_string(id) + " " + acWordOf(meeting.Aim) + "\n";
        if (const Hideout* pCave = Hideout::Get(meeting.Cave))
            text += "cave " + std::to_string(id) + " " + std::to_string(std::lround(pCave->X)) + " " + std::to_string(std::lround(pCave->Y)) + "\n";
        for (const std::string& line : meeting.Then)
            text += "after " + std::to_string(id) + " " + line + "\n";
    }
    return text;
}

bool War::ReadMeetings(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlaceOf) noexcept
{
    if (acWord.size() >= 3 && (acWord[0] == "aim" || acWord[0] == "cave" || acWord[0] == "after"))
    {
        const auto it = m_meetings.find(static_cast<uint32_t>(std::strtoul(acWord[1].c_str(), nullptr, 10)));
        if (it == m_meetings.end())
            return true;
        if (acWord[0] == "aim")
            it->second.Aim = static_cast<uint8_t>(std::min<size_t>(acPlaceOf(acWord[2]), 0xFF));
        else if (acWord[0] == "cave")
            it->second.Cave = acWord.size() > 3 ? Hideout::At(std::atof(acWord[2].c_str()), std::atof(acWord[3].c_str())) : Hideout::kNone;
        else
        {
            std::string line = acWord[2];
            for (size_t i = 3; i < acWord.size(); ++i)
                line += " " + acWord[i];
            it->second.Then.push_back(std::move(line));
        }
        return true;
    }
    if (acWord.size() < 7 || (acWord[0] != "meeting" && acWord[0] != "spot" && acWord[0] != "point"))
        return false;
    const size_t cSide = BattleSide::Find(acWord[2]);
    Meeting meeting{};
    meeting.Id = static_cast<uint32_t>(std::strtoul(acWord[1].c_str(), nullptr, 10));
    if (cSide >= BattleSide::All().size() || !meeting.Id)
        return true;
    meeting.Side = static_cast<uint8_t>(cSide);
    meeting.X = std::atof(acWord[3].c_str()), meeting.Y = std::atof(acWord[4].c_str()), meeting.Z = std::atof(acWord[5].c_str());
    meeting.By = acWord[6] == "-" ? std::string() : acWord[6];
    meeting.Alone = acWord[0] == "spot";
    for (size_t i = 7; i < acWord.size(); ++i)
    {
        if (const size_t cPlace = acPlaceOf(acWord[i]); cPlace < BattleRoad::kPlaces)
            meeting.From.push_back(static_cast<uint8_t>(cPlace));
    }
    if (acWord.size() > 7 && meeting.From.empty())
        return true; // not everybody instead of nobody
    if (acWord[0] == "point")
    {
        if (meeting.From.size() != 1)
            return true;
        meeting.Of = meeting.From[0];
    }
    m_lastMeeting = std::max(m_lastMeeting, meeting.Id);
    m_meetings[meeting.Id] = std::move(meeting);
    return true;
}

size_t War::PlaceNearArmy(uint32_t aArmy, size_t aNot) const noexcept
{
    const auto cHead = WhereIs(aArmy);
    size_t best = BattleRoad::kPlaces;
    double least = 1e18;
    for (size_t place = 0; place < BattleRoad::kPlaces && cHead; ++place)
    {
        const auto cMiddle = place != aNot && (aNot >= BattleRoad::kPlaces || BattleRoad::Of(place, aNot)) ? MiddleOf(place) : std::nullopt;
        if (const double cAway = cMiddle ? Off(cMiddle->X, cMiddle->Y, cHead->X, cHead->Y) : 1e18; cAway < least)
            least = cAway, best = place;
    }
    return best;
}

// ---- Called by a player who stands there, see BattleVoice.inl ----------------------------------------------------------------------

double War::CanLeave(uint8_t aSide, size_t aFrom) const noexcept
{
    return aFrom < BattleRoad::kPlaces && HolderOf(aFrom) == aSide ? std::min(WhoCanGo(aSide, aFrom), kInOne) : 0.;
}

bool War::MayBeAttacked(size_t aPlace) const noexcept
{
    return aPlace < BattleRoad::kPlaces && IsAttackable(aPlace);
}

uint32_t War::BringOut(uint8_t aSide, uint8_t aFrom, double aX, double aY, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    if (aFrom >= BattleRoad::kPlaces || HolderOf(aFrom) != aSide)
        aWhyNot = "that place isn't ours any more";
    else if (IsHeld(aFrom) || IsStormed(aFrom) || IsRung(aFrom) || IsThreatened(aFrom))
        aWhyNot = std::string(NameOf(aFrom)) + " is in danger, nobody leaves it now";
    const auto cSpot = aWhyNot.empty() ? MeetingSpot(aX, aY) : std::nullopt;
    if (!cSpot)
    {
        if (aWhyNot.empty())
            aWhyNot = "no road comes by here";
        return 0;
    }
    Meeting meeting{};
    meeting.Id = ++m_lastMeeting;
    meeting.Side = aSide;
    meeting.X = cSpot->X, meeting.Y = cSpot->Y, meeting.Z = cSpot->Z;
    meeting.By = acPlayer;
    meeting.Alone = true;
    const uint32_t cId = meeting.Id;
    m_meetings[cId] = std::move(meeting);
    Kinds all{};
    all.fill(std::numeric_limits<uint16_t>::max());
    const uint32_t cArmy = SendOut(aSide, aFrom, PickMen(aSide, aFrom, all, std::min(WhoCanGo(aSide, aFrom), kInOne)), {{0xFF, 0xFF, cId}}, acPlayer, aWhyNot);
    if (!cArmy)
        m_meetings.erase(cId);
    return cArmy;
}

bool War::StormAt(uint8_t aSide, uint32_t aArmy, size_t aPlace, int aGate, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    const auto cPlaceOf = [aPlace](const std::string&) { return aPlace; };
    const Army* pArmy = Find(aArmy);
    // Already there, or no other gate to go for: as from the War Table
    if (aGate < 0 || !pArmy || pArmy->Is == State::kSiege || aPlace >= BattleRoad::kPlaces || !BattleRoad::HasInto(aPlace, static_cast<uint8_t>(aGate)))
        return Direct(aSide, aArmy, "attack", {"-"}, cPlaceOf, acPlayer, aWhyNot);
    if (!MayOrder(aArmy, aSide, aWhyNot))
        return false;
    ForgetRiders(aArmy);
    const uint32_t cOrder = MoveTo(aArmy, {static_cast<uint8_t>(BattleRoad::kInto + aGate), static_cast<uint8_t>(aPlace)}, acPlayer, aWhyNot, BattlePlan::On::kMarch);
    if (!cOrder)
        return Direct(aSide, aArmy, "attack", {"-"}, cPlaceOf, acPlayer, aWhyNot);
    HearNow(cOrder);
    if (Army* pNow = Find(aArmy))
    {
        pNow->Own.Next.clear();
        pNow->Own.Now = Drill::Does::kNothing;
        pNow->IsUrged = true;
        Force(*pNow);
    }
    return true;
}
