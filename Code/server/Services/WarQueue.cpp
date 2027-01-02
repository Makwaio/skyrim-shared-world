// Barracks that keep going (31/12/2026 16:27: "like aoe2 but where you can auto q units to keep coming out"): what somebody picked at the
// War Table is trained over and over, one after the other, until the barracks are full, the gold is gone or somebody says otherwise. A
// place nobody told anything trains the usual mix of its side. "Off" is the older word "pause": then only what is paid for comes out
#include "War.h"
#include <algorithm>
#include <numeric>

const War::AutoQueue* War::QueueOf(uint8_t aSide, size_t aPlace) const noexcept
{
    const auto it = m_queues.find(aPlace);
    return it == m_queues.end() || it->second.Side != aSide || HolderOf(aPlace) != aSide ? nullptr : &it->second;
}

// Of the rare ones a place has only so many in a hundred, and archers need a range
bool War::MayQueue(uint8_t aSide, size_t aPlace, size_t aKind) const noexcept
{
    if (aKind >= WarMix::kKinds || !WarBalance::CanTrain(aSide, static_cast<int>(aKind)))
        return false;
    return (aKind != WarMix::kHorse && aKind != WarMix::kBow) || HasRange(aPlace);
}

// The one of them who is the furthest behind, or -1 if nobody can come now
int War::NextInQueue(uint8_t aSide, size_t aPlace) const noexcept
{
    const AutoQueue* const pQueue = QueueOf(aSide, aPlace);
    if (!pQueue)
        return -1;
    const Heads cThere = MenByKind(aSide, static_cast<uint8_t>(aPlace));
    int next = -1;
    double least = 0.;
    for (size_t i = 0; i < pQueue->Men.size(); ++i)
    {
        if (!pQueue->Men[i] || !MayQueue(aSide, aPlace, i))
            continue;
        if (const int cRare = WarBalance::kMost[aSide][i]; cRare < 100 && cThere[i] >= std::max(1., std::floor(MostMenAt(static_cast<uint8_t>(aPlace)) * cRare / 100.)))
            continue;
        const double cDone = (pQueue->Done[i] + 0.5) / pQueue->Men[i];
        if (next < 0 || cDone < least)
            next = static_cast<int>(i), least = cDone;
    }
    return next;
}

void War::CountQueued(size_t aPlace, int aKind) noexcept
{
    const auto it = m_queues.find(aPlace);
    if (it == m_queues.end() || aKind < 0 || aKind >= static_cast<int>(it->second.Done.size()))
        return;
    AutoQueue& queue = it->second;
    ++queue.Done[static_cast<size_t>(aKind)];
    // Once round, and from the start
    for (size_t i = 0; i < queue.Men.size(); ++i)
    {
        if (queue.Done[i] < queue.Men[i] && MayQueue(queue.Side, aPlace, i))
            return;
    }
    queue.Done = {};
}

// At how many of those places it is so now
uint32_t War::SetQueue(uint8_t aSide, const std::vector<size_t>& acPlaces, const Kinds& acMen, bool aIsUsual, const std::string& acPlayer, std::string& aWhyNot) noexcept
{
    aWhyNot = "none of those barracks are yours";
    const bool cIsOff = !aIsUsual && std::none_of(acMen.begin(), acMen.end(), [](uint16_t aOne) { return aOne; });
    uint32_t count = 0;
    for (const size_t cPlace : acPlaces)
    {
        if (cPlace >= BattleRoad::kPlaces || HolderOf(cPlace) != aSide || !MostMenAt(static_cast<uint8_t>(cPlace)))
            continue;
        if (aIsUsual || cIsOff)
        {
            m_queues.erase(cPlace);
            SetPaused(aSide, static_cast<uint8_t>(cPlace), cIsOff);
            ++count;
            continue;
        }
        AutoQueue queue{aSide};
        for (size_t i = 0; i < acMen.size(); ++i)
            queue.Men[i] = MayQueue(aSide, cPlace, i) ? std::min<uint16_t>(acMen[i], 50) : uint16_t{};
        if (std::none_of(queue.Men.begin(), queue.Men.end(), [](uint16_t aOne) { return aOne; }))
        {
            aWhyNot = (acMen[WarMix::kBow] || acMen[WarMix::kHorse]) && !HasRange(cPlace) ? std::string("archers come out of an archery range, and ") + NameOf(cPlace) + " has none" : "that kind of soldier can't be trained there";
            continue;
        }
        m_queues[cPlace] = queue;
        SetPaused(aSide, static_cast<uint8_t>(cPlace), false);
        ++count;
    }
    if (count && !acPlayer.empty())
        m_played.insert(aSide);
    return count;
}

std::string War::WriteQueues(const std::function<std::string(size_t)>& acWord) const noexcept
{
    std::string text;
    for (const auto& [place, queue] : m_queues)
    {
        text += "autoq " + acWord(place) + " " + BattleSide::All()[queue.Side].cpKey + " ";
        for (size_t i = 0; i < queue.Men.size(); ++i)
            text += (i ? "," : "") + std::to_string(queue.Men[i]);
        text += "\n";
    }
    for (const uint8_t cSide : m_endless)
        text += std::string("endless ") + BattleSide::All()[cSide].cpKey + "\n";
    return text;
}

bool War::ReadQueues(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlace) noexcept
{
    if (acWord.size() >= 2 && acWord[0] == "endless")
    {
        const auto cAll = BattleSide::All();
        const auto found = std::find_if(cAll.begin(), cAll.end(), [&](const auto& acOne) { return acWord[1] == acOne.cpKey; });
        if (found != cAll.end())
            m_endless.insert(static_cast<uint8_t>(found - cAll.begin()));
        return true;
    }
    if (acWord.size() < 4 || acWord[0] != "autoq")
        return false;
    const size_t cPlace = acPlace(acWord[1]);
    const auto cSides = BattleSide::All();
    const auto it = std::find_if(cSides.begin(), cSides.end(), [&](const auto& acOne) { return acWord[2] == acOne.cpKey; });
    if (cPlace >= BattleRoad::kPlaces || it == cSides.end())
        return true;
    AutoQueue queue{static_cast<uint8_t>(it - cSides.begin())};
    size_t at = 0;
    for (uint16_t& count : queue.Men)
    {
        count = static_cast<uint16_t>(std::clamp(std::atoi(acWord[3].c_str() + std::min(at, acWord[3].size())), 0, 50));
        const size_t cNext = acWord[3].find(',', at);
        at = cNext == std::string::npos ? acWord[3].size() : cNext + 1;
    }
    if (std::any_of(queue.Men.begin(), queue.Men.end(), [](uint16_t aOne) { return aOne; }))
        m_queues[cPlace] = queue;
    return true;
}
