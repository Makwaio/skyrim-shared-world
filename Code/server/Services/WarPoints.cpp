// Three things everybody knows from Age of Empires (31/12/2026 15:26): "point <place> <x> <y>", where whoever is trained in a
// barracks from now on goes and waits. "train cancel <place> [count]", who is paid but not trained yet is taken back, for all of the gold.
// And "army queue <army> <order>", up to ten orders a commander does one after the other. Members of War
#include <Services/War.h>

#include <Structs/BattleMuster.h>
#include <Structs/BattleRoad.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace
{
constexpr double kLeastGo = 5.;       // so many go to the gather point together
constexpr double kSlowest = 0.3;      // war hours: they don't wait longer for the fifth of them
constexpr size_t kMostNext = 10;
constexpr const char* s_lines[] = {"move", "amove", "patrol", "attack", "guard", "garrison"};

using Drill = War::Drill;

std::vector<std::string> Split(const std::string& acLine) noexcept
{
    std::vector<std::string> words;
    size_t at = 0;
    while (at < acLine.size())
    {
        const size_t cEnd = std::min(acLine.find(' ', at), acLine.size());
        if (cEnd > at)
            words.push_back(acLine.substr(at, cEnd - at));
        at = cEnd + 1;
    }
    return words;
}

size_t Numbered(const std::string& acWord) noexcept // "=12": a place
{
    const size_t cPlace = acWord.size() > 1 && acWord[0] == '=' ? std::strtoul(acWord.c_str() + 1, nullptr, 10) : BattleRoad::kPlaces;
    return std::min<size_t>(cPlace, BattleRoad::kPlaces);
}
} // namespace

// ---- Gather points -------------------------------------------------------------------------------------------------------------

const War::Meeting* War::PointOf(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto it = std::find_if(m_meetings.begin(), m_meetings.end(), [&](const auto& acOne) { return acOne.second.Of == aPlace && acOne.second.Side == aSide; });
    return it == m_meetings.end() ? nullptr : &it->second;
}

double War::NewAt(size_t aPlace) const noexcept
{
    double all = 0.;
    for (const auto& [_, meeting] : m_meetings)
        all += meeting.Of == aPlace ? WarMix::Count(meeting.New) : 0.;
    return all;
}

// Whoever stands there already stays: it's only their spot from now on
void War::DropPoint(uint8_t aSide, size_t aPlace) noexcept
{
    for (auto& [_, meeting] : m_meetings)
    {
        if (meeting.Of != aPlace || meeting.Side != aSide)
            continue;
        meeting.Of = 0xFF;
        meeting.Alone = true;
        meeting.New = {};
    }
}

bool War::SetPoint(uint8_t aSide, size_t aPlace, double aX, double aY, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    const auto posts = BattleMuster::All();
    if (aPlace >= BattleRoad::kPlaces || HolderOf(aPlace) != aSide || std::none_of(posts.begin(), posts.end(), [&](const auto& acPost) { return acPost.Hold == aPlace; }))
    {
        aWhyNot = "there is no barracks of yours";
        return false;
    }
    const auto cSpot = MeetingSpot(aX, aY);
    if (!cSpot)
    {
        aWhyNot = "no road comes by there";
        return false;
    }
    DropPoint(aSide, aPlace);
    Meeting meeting{};
    meeting.Id = ++m_lastMeeting;
    meeting.Side = aSide;
    meeting.X = cSpot->X, meeting.Y = cSpot->Y, meeting.Z = cSpot->Z;
    meeting.By = acPlayer;
    meeting.From = {static_cast<uint8_t>(aPlace)};
    meeting.Of = static_cast<uint8_t>(aPlace);
    m_meetings[meeting.Id] = std::move(meeting);
    if (!acPlayer.empty())
        m_played.insert(aSide);
    return true;
}

// No more than that many of the new ones are left to go to the gather point
void War::TakeNew(size_t aPlace, double aLeft) noexcept
{
    for (auto& [_, meeting] : m_meetings)
    {
        if (meeting.Of == aPlace && WarMix::Count(meeting.New) > aLeft)
            meeting.New = WarMix::Of(WarMix::Parts(meeting.New), std::max(aLeft, 0.));
    }
}

// Somebody has come out of the barracks there
void War::CountNew(size_t aPlace, uint8_t aSide, const BattleSide::Mix& acAre, double aCount) noexcept
{
    m_busy[aPlace] += aCount;
    for (auto& [_, meeting] : m_meetings)
    {
        if (meeting.Of != aPlace || meeting.Side != aSide)
            continue;
        WarMix::Add(meeting.New, WarMix::Of(WarMix::IsEmpty(acAre) ? WarMix::Usual(aSide) : acAre, aCount));
        meeting.NewAt = m_hours;
    }
}

void War::WatchPoints() noexcept
{
    for (auto& [id, meeting] : m_meetings)
    {
        if (meeting.Of >= BattleRoad::kPlaces)
            continue;
        const size_t cPlace = meeting.Of;
        if (HolderOf(cPlace) != meeting.Side) // lost: whoever is out there stays there
        {
            meeting.Of = 0xFF;
            meeting.Alone = true;
            continue;
        }
        // Empty posts around come first: whoever is new there goes on patrol or to a checkpoint (WarAuto.cpp)
        if (const auto cAuto = m_autos.find(meeting.Side); IsAutoOn(meeting.Side) && cAuto != m_autos.end() && cAuto->second.Holes.count(cPlace))
            continue;
        const double cNew = std::floor(WarMix::Count(meeting.New) + 1e-6);
        const auto cLast = meeting.Next.find(static_cast<uint8_t>(cPlace));
        // Five go together, fewer only when nobody else has come for a while
        const double cLeast = m_hours - meeting.NewAt > kSlowest ? 1. : kLeastGo;
        if (cNew < cLeast || IsHeld(cPlace) || IsStormed(cPlace) || IsRung(cPlace) || IsThreatened(cPlace) || (cLast != meeting.Next.end() && m_hours < cLast->second))
            continue;
        // The very ones who were trained, as whole men
        Kinds men{};
        double most = 0., left = cNew;
        size_t many = 0;
        for (size_t i = 0; i < WarMix::kKinds; ++i)
        {
            men[i] = static_cast<uint16_t>(std::min(std::floor(meeting.New[i] + 1e-6), 1000.));
            left -= men[i];
            if (meeting.New[i] > most)
                most = meeting.New[i], many = i;
        }
        men[many] += static_cast<uint16_t>(std::max(0., left));
        const Kinds cGo = PickMen(meeting.Side, cPlace, men, WhoCanGo(meeting.Side, cPlace));
        uint32_t count = 0;
        for (const uint16_t cOne : cGo)
            count += cOne;
        std::string why;
        if (count < cLeast || !SendOut(meeting.Side, static_cast<uint8_t>(cPlace), cGo, {{0xFF, 0xFF, id}}, meeting.By, why, 1))
        {
            // The first ones fill the garrison. No more of them are waited for than stand there
            meeting.Next[static_cast<uint8_t>(cPlace)] = m_hours + (count < cLeast ? 0.05 : kSlowest);
            const double cThere = std::floor(ReadyAt(cPlace));
            if (cNew > cThere)
                meeting.New = WarMix::Of(WarMix::Parts(meeting.New), cThere);
            continue;
        }
        for (size_t i = 0; i < WarMix::kKinds; ++i)
            meeting.New[i] = std::max(0., meeting.New[i] - cGo[i]);
    }
}

// More men for a commander who stands at a spot: they walk there too and go under him, see WatchMeetings. The closest barracks first
uint32_t War::FeedAtSpot(uint8_t aSide, uint32_t aArmy, uint32_t aCount, size_t aFrom, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    constexpr size_t kPlacesAtOnce = 4;
    const Army* pLead = Find(aArmy);
    const auto cHead = pLead && pLead->Walk.IsOn() ? pLead->Walk.Head() : std::nullopt;
    if (!cHead || pLead->Works.empty())
        return 0;
    const WorkSpot cSpot = pLead->Works.front();
    std::vector<std::pair<double, size_t>> from;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cMiddle = (aFrom >= BattleRoad::kPlaces || place == aFrom) && HolderOf(place) == aSide && WhoCanGo(aSide, place) >= 1. ? MiddleOf(place) : std::nullopt;
        if (cMiddle)
            from.emplace_back(std::hypot(cMiddle->X - cHead->X, cMiddle->Y - cHead->Y), place);
    }
    std::sort(from.begin(), from.end());
    Kinds all{};
    all.fill(std::numeric_limits<uint16_t>::max());
    uint32_t left = aCount;
    for (size_t i = 0; i < from.size() && i < kPlacesAtOnce && left; ++i)
    {
        const size_t cPlace = from[i].second;
        const auto cGo = static_cast<uint32_t>(std::min(WhoCanGo(aSide, cPlace), static_cast<double>(left)));
        if (cGo && SendOut(aSide, static_cast<uint8_t>(cPlace), PickMen(aSide, cPlace, all, cGo), {cSpot}, acPlayer, aWhyNot, 1))
            left -= cGo;
    }
    if (left < aCount)
        aWhyNot.clear();
    else if (aWhyNot.empty())
        aWhyNot = "nobody in the barracks near him can leave";
    return aCount - left;
}

// ---- Training taken back -------------------------------------------------------------------------------------------------------

uint32_t War::CancelTraining(uint8_t aSide, size_t aPlace, uint32_t aCount, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    uint32_t back = 0;
    const auto posts = BattleMuster::All();
    for (size_t i = 0; i < posts.size() && back < aCount; ++i)
    {
        Post& post = m_posts[i];
        if (posts[i].Hold != aPlace || HolderOf(aPlace) != aSide || post.MoreFor != aSide || !post.More)
            continue;
        const uint32_t cHere = std::min(post.More, aCount - back);
        if (m_treasury.IsOn())
            m_treasury.Of(aSide).Chest += m_treasury.PriceOf(aSide, post.MoreAre) * cHere;
        post.More -= cHere;
        if (!post.More)
            post.MoreDue = 0.;
        back += cHere;
    }
    if (!back)
        aWhyNot = "nobody waits there for his training";
    return back;
}

// ---- One order after the other ---------------------------------------------------------------------------------------------------

bool War::Direct(uint8_t aSide, uint32_t aArmy, const std::string& acWhat, const std::vector<std::string>& acMore, const std::function<size_t(const std::string&)>& acPlaceOf, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot.clear();
    Army* pArmy = Find(aArmy);
    if (!pArmy || pArmy->Side != aSide || pArmy->Is > State::kSiege || !pArmy->Walk.IsOn())
    {
        aWhyNot = "those men aren't out any more";
        return false;
    }
    if (acWhat != "queue")
    {
        // Every other order is instead of what they still had to do
        auto next = std::exchange(pArmy->Own.Next, {});
        const bool cIsDone = DirectNow(aSide, aArmy, acWhat, acMore, acPlaceOf, acPlayer, aWhyNot);
        pArmy = Find(aArmy);
        if (pArmy && (!cIsDone || acWhat == "stance" || acWhat == "form"))
            pArmy->Own.Next = std::move(next);
        return cIsDone;
    }
    const std::string cWhat = acMore.empty() ? std::string{} : acMore[0];
    std::vector<std::string> more(acMore.begin() + std::min<size_t>(1, acMore.size()), acMore.end());
    if (std::none_of(std::begin(s_lines), std::end(s_lines), [&](const char* acpOne) { return cWhat == acpOne; }))
    {
        aWhyNot = "nobody knows that order";
        return false;
    }
    auto& next = pArmy->Own.Next;
    if (next.size() >= kMostNext)
    {
        aWhyNot = "he remembers no more than ten orders";
        return false;
    }
    if (!next.empty() && next.back().starts_with("garrison"))
    {
        aWhyNot = "they go into the barracks after that";
        return false;
    }
    if (next.empty() && IsThrough(*pArmy))
        return DirectNow(aSide, aArmy, cWhat, more, acPlaceOf, acPlayer, aWhyNot);
    if (!more.empty() && cWhat != "move" && cWhat != "amove" && cWhat != "patrol")
    {
        if (const size_t cPlace = acPlaceOf(more[0]); cPlace < BattleRoad::kPlaces)
            more[0] = "=" + std::to_string(cPlace);
    }
    std::string line = cWhat;
    for (const std::string& word : more)
        line += " " + word;
    next.push_back(std::move(line));
    if (!acPlayer.empty())
        m_played.insert(aSide);
    return true;
}

// Whether they have done what they were told, as far as that can be done
bool War::IsThrough(const Army& acArmy) noexcept
{
    const Drill& own = acArmy.Own;
    if (acArmy.Is != State::kMarch || acArmy.Waits > 0. || !acArmy.Walk.IsOn() || own.Chases || acArmy.Follows || acArmy.Deal || acArmy.Then < BattleRoad::kPlaces)
        return false;
    if (acArmy.Works.empty())
        return acArmy.Why == Purpose::kHome; // on the way home, after a place is taken
    if (!acArmy.IsWorking || !acArmy.IsAtMeeting)
        return false;
    return own.Now != Drill::Does::kHunts && own.Now != Drill::Does::kFollows && (own.Now != Drill::Does::kRounds || own.IsBack);
}

void War::TakeNext(uint32_t aArmy) noexcept
{
    Army* pArmy = Find(aArmy);
    if (!pArmy)
        return;
    const uint8_t cSide = pArmy->Side;
    std::vector<std::string> next = std::exchange(pArmy->Own.Next, {});
    while (!next.empty())
    {
        std::vector<std::string> words = Split(next.front());
        next.erase(next.begin());
        if (words.empty())
            continue;
        const std::string cWhat = words[0];
        words.erase(words.begin());
        std::string why;
        const bool cIsDone = DirectNow(cSide, aArmy, cWhat, words, [](const std::string& acWord) { return Numbered(acWord); }, "", why);
        pArmy = Find(aArmy);
        if (!pArmy)
            return;
        if (cIsDone)
        {
            pArmy->Own.Next = std::move(next);
            return;
        }
        m_tidings.push_back({cSide, "Refused", "Your commander leaves out one of his orders: " + why + "."});
    }
}

// They have taken a place and have more to do: not home for good, only on the way there until they hear the next word
void War::GoOnAfter(Army& aArmy, size_t aPlace) noexcept
{
    if (aArmy.Own.Next.empty() || aArmy.Then < BattleRoad::kPlaces)
        return;
    const auto cWords = Split(aArmy.Own.Next.front());
    size_t to = cWords.size() > 1 && cWords[0] == "attack" ? Numbered(cWords[1]) : BattleRoad::kPlaces;
    if (to >= BattleRoad::kPlaces || to == aPlace || !BattleRoad::Of(aPlace, to))
    {
        double least = 1e18;
        to = BattleRoad::kPlaces;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const BattleRoad* pRoad = place != aPlace && HolderOf(place) == aArmy.Side ? BattleRoad::Of(aPlace, place) : nullptr;
            if (pRoad && pRoad->GetLength() < least)
                least = pRoad->GetLength(), to = place;
        }
    }
    if (to >= BattleRoad::kPlaces)
        return;
    aArmy.Then = to;
    aArmy.ThenWhy = Purpose::kHome; // the order itself comes a moment later
    aArmy.ThenVia.clear();
}

std::vector<std::pair<double, double>> War::NextSpots(const Army& acArmy) const noexcept
{
    std::vector<std::pair<double, double>> spots;
    for (const std::string& line : acArmy.Own.Next)
    {
        const auto cWords = Split(line);
        if (cWords.size() > 1 && cWords[1][0] == '=')
        {
            if (const auto cMiddle = Numbered(cWords[1]) < BattleRoad::kPlaces ? MiddleOf(Numbered(cWords[1])) : std::nullopt)
                spots.emplace_back(cMiddle->X, cMiddle->Y);
        }
        else if (cWords.size() > 2)
            spots.emplace_back(std::atof(cWords[1].c_str()), std::atof(cWords[2].c_str()));
        else if (cWords.size() > 1 && cWords[1][0] == '@')
        {
            for (const Outpost& one : m_outposts)
            {
                if ("@" + std::to_string(one.Place) == cWords[1])
                    spots.emplace_back(one.X, one.Y);
            }
        }
    }
    return spots;
}

std::string War::WriteNext() const noexcept
{
    std::string text;
    for (const Army& army : m_armies)
    {
        for (const std::string& line : army.Own.Next)
        {
            // The number of a body is another one after a start
            const auto cWords = Split(line);
            if (army.Is <= State::kSiege && !(cWords[0] == "attack" && cWords.size() > 1 && cWords[1][0] != '='))
                text += "next " + std::to_string(army.Id) + " " + line + "\n";
        }
    }
    return text;
}

bool War::ReadNext(const std::vector<std::string>& acWord) noexcept
{
    if (acWord.size() < 3 || acWord[0] != "next")
        return false;
    Army* pArmy = Find(static_cast<uint32_t>(std::strtoul(acWord[1].c_str(), nullptr, 10)));
    if (!pArmy || pArmy->Own.Next.size() >= kMostNext)
        return true;
    std::string line = acWord[2];
    for (size_t i = 3; i < acWord.size(); ++i)
        line += " " + acWord[i];
    pArmy->Own.Next.push_back(std::move(line));
    return true;
}
