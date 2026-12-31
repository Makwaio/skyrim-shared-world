#include <Services/Squads.h>

#include <algorithm>

namespace
{
NotifySquad::Man* ManOf(NotifySquad& aSquad, uint32_t aId) noexcept
{
    const auto it = std::find_if(aSquad.Men.begin(), aSquad.Men.end(), [&](const NotifySquad::Man& acMan) { return acMan.Id == aId; });
    return it == aSquad.Men.end() ? nullptr : &*it;
}

NotifySquad::Group* GroupOf(NotifySquad& aSquad, uint8_t aId) noexcept
{
    const auto it = std::find_if(aSquad.Groups.begin(), aSquad.Groups.end(), [&](const NotifySquad::Group& acGroup) { return acGroup.Id == aId; });
    return it == aSquad.Groups.end() ? nullptr : &*it;
}

// Those who are sent after the others to the same place or against the same one join them
bool IsSameJob(const SquadStep& acA, const SquadStep& acB) noexcept
{
    if (acA.What != acB.What || acA.Place != acB.Place || acA.Flag != acB.Flag || acA.Target != acB.Target || acA.Name != acB.Name)
        return false;
    const int64_t cX = acA.X - static_cast<int64_t>(acB.X), cY = acA.Y - static_cast<int64_t>(acB.Y);
    switch (acA.What)
    {
    case SquadStep::kHold: // wherever each of them stands
    case SquadStep::kLineUp: return false;
    case SquadStep::kAttack:
        if (acA.Target != SquadStep::kNobody)
            return true;
        break;
    }
    return cX * cX + cY * cY < 600 * 600;
}
} // namespace

const NotifySquad* Squads::Get(uint32_t aLeader) const noexcept
{
    const auto it = m_squads.find(aLeader);
    return it == m_squads.end() ? nullptr : &it->second;
}

size_t Squads::CountOf(uint32_t aLeader) const noexcept
{
    const NotifySquad* pSquad = Get(aLeader);
    return pSquad ? pSquad->Men.size() : 0;
}

bool Squads::IsLed(uint32_t aMan) const noexcept
{
    return std::any_of(m_squads.begin(), m_squads.end(), [&](const auto& acEntry) { return std::any_of(acEntry.second.Men.begin(), acEntry.second.Men.end(), [&](const NotifySquad::Man& acMan) { return acMan.Id == aMan; }); });
}

void Squads::SetLeader(uint32_t aLeader, uint32_t aBody, const TiltedPhoques::String& acName) noexcept
{
    if (const auto it = m_squads.find(aLeader); it != m_squads.end())
        it->second.Leader = aBody, it->second.Who = acName;
}

// Groups nobody is in any more
void Squads::Tidy(NotifySquad& aSquad) noexcept
{
    auto& groups = aSquad.Groups;
    groups.erase(std::remove_if(groups.begin(), groups.end(), [&](const NotifySquad::Group& acGroup) {
        return std::none_of(aSquad.Men.begin(), aSquad.Men.end(), [&](const NotifySquad::Man& acMan) { return acMan.Group == acGroup.Id; });
    }), groups.end());
}

bool Squads::Lose(uint32_t aMan) noexcept
{
    bool wasLed = false;
    for (auto& [_, squad] : m_squads)
    {
        const size_t cBefore = squad.Men.size();
        squad.Men.erase(std::remove_if(squad.Men.begin(), squad.Men.end(), [&](const NotifySquad::Man& acMan) { return acMan.Id == aMan; }), squad.Men.end());
        if (squad.Men.size() == cBefore)
            continue;
        wasLed = true;
        Tidy(squad);
    }
    return wasLed;
}

// A job for these men of the squad
void Squads::Give(NotifySquad& aSquad, const std::vector<uint32_t>& acMen, const RequestSquad& acRequest, Outcome& aOutcome) noexcept
{
    const SquadStep& step = acRequest.Step;
    if (acRequest.What == RequestSquad::kThen)
    {
        // For every group that is in it as a whole, or for those of it who are meant
        std::map<uint8_t, std::vector<uint32_t>> byGroup;
        for (const uint32_t cId : acMen)
            byGroup[ManOf(aSquad, cId)->Group].push_back(cId);
        for (const auto& [id, men] : byGroup)
        {
            NotifySquad::Group* pGroup = GroupOf(aSquad, id);
            const auto cAll = static_cast<size_t>(std::count_if(aSquad.Men.begin(), aSquad.Men.end(), [&, cId = id](const NotifySquad::Man& acMan) { return acMan.Group == cId; }));
            if (pGroup && men.size() == cAll)
            {
                if (pGroup->Steps.size() < NotifySquad::kMostSteps)
                    pGroup->Steps.push_back(step), aOutcome.HasChanged = true;
                else
                    aOutcome.Why = "They can't keep more than " + std::to_string(NotifySquad::kMostSteps) + " things in mind.";
                continue;
            }
            RequestSquad now = acRequest;
            now.What = RequestSquad::kOrder;
            Give(aSquad, men, now, aOutcome);
        }
        return;
    }
    // Back to their player: no group, unless the way there is without a fight
    if (step.What == SquadStep::kFollow)
    {
        for (const uint32_t cId : acMen)
            ManOf(aSquad, cId)->Group = 0;
        aOutcome.HasChanged = true;
        return Tidy(aSquad);
    }
    // The same men as a group already are, all of them: that one keeps its number. Otherwise whoever has this job
    const uint8_t cFirst = ManOf(aSquad, acMen.front())->Group;
    const bool cIsWhole = cFirst && std::all_of(acMen.begin(), acMen.end(), [&](uint32_t aId) { return ManOf(aSquad, aId)->Group == cFirst; }) &&
                          static_cast<size_t>(std::count_if(aSquad.Men.begin(), aSquad.Men.end(), [&](const NotifySquad::Man& acMan) { return acMan.Group == cFirst; })) == acMen.size();
    const auto cSame = std::find_if(aSquad.Groups.begin(), aSquad.Groups.end(), [&](const NotifySquad::Group& acGroup) { return acGroup.Steps.size() == 1 && IsSameJob(acGroup.Steps.front(), step); });
    uint8_t to = 0;
    if (cSame != aSquad.Groups.end())
        to = cSame->Id; // told again, the newest place counts
    else if (cIsWhole)
        to = cFirst;
    else
    {
        // Those who leave their groups empty make room
        std::map<uint8_t, size_t> stays;
        for (const NotifySquad::Man& man : aSquad.Men)
            stays[man.Group] += std::find(acMen.begin(), acMen.end(), man.Id) == acMen.end();
        for (uint8_t id = 1; id <= NotifySquad::kMostGroups && !to; ++id)
        {
            if (!stays.count(id) || !stays[id])
                to = id;
        }
    }
    if (!to)
    {
        aOutcome.Why = "You have " + std::to_string(NotifySquad::kMostGroups) + " groups out already. Call one back first.";
        return;
    }
    for (const uint32_t cId : acMen)
    {
        NotifySquad::Man& man = *ManOf(aSquad, cId);
        man.Group = to;
        if (step.What == SquadStep::kAttack || step.What == SquadStep::kTake || step.What == SquadStep::kDefend)
            man.IsCalm = false; // nobody does that with the weapon put away
    }
    Tidy(aSquad);
    NotifySquad::Group* pGroup = GroupOf(aSquad, to);
    if (!pGroup)
    {
        NotifySquad::Group group;
        group.Id = to;
        aSquad.Groups.push_back(std::move(group));
        std::sort(aSquad.Groups.begin(), aSquad.Groups.end(), [](const auto& acA, const auto& acB) { return acA.Id < acB.Id; });
        pGroup = GroupOf(aSquad, to);
    }
    pGroup->Serial = ++m_serial;
    pGroup->Steps.clear();
    pGroup->Steps.push_back(step);
    aOutcome.HasChanged = true;
}

Squads::Outcome Squads::Apply(uint32_t aLeader, const RequestSquad& acRequest) noexcept
{
    Outcome outcome;
    if (acRequest.What == RequestSquad::kRecruit)
    {
        NotifySquad& squad = m_squads[aLeader];
        for (const uint32_t cId : acRequest.Men)
        {
            if (IsLed(cId))
                continue;
            if (squad.Men.size() >= NotifySquad::kMostMen)
            {
                outcome.Why = "You can't lead more than " + std::to_string(NotifySquad::kMostMen) + " men.";
                break;
            }
            squad.Men.push_back({cId, 0, false});
            outcome.HasChanged = true;
        }
        if (squad.Men.empty())
            m_squads.erase(aLeader);
        return outcome;
    }
    const auto it = m_squads.find(aLeader);
    if (it == m_squads.end())
        return outcome;
    NotifySquad& squad = it->second;
    if (acRequest.What == RequestSquad::kIsDone)
    {
        NotifySquad::Group* pGroup = GroupOf(squad, acRequest.Group);
        if (!acRequest.Group || !pGroup || pGroup->Serial != acRequest.Serial)
            return outcome; // they have been told something else since
        outcome.HasChanged = true;
        if (pGroup->Steps.size() > 1) // on to what they were told to do after that
        {
            pGroup->Steps.erase(pGroup->Steps.begin());
            pGroup->Serial = ++m_serial;
            return outcome;
        }
        for (NotifySquad::Man& man : squad.Men)
        {
            if (man.Group == acRequest.Group)
                man.Group = 0;
        }
        Tidy(squad);
        return outcome;
    }
    std::vector<uint32_t> men; // only their own, each once
    for (const uint32_t cId : acRequest.Men)
    {
        if (ManOf(squad, cId) && std::find(men.begin(), men.end(), cId) == men.end())
            men.push_back(cId);
    }
    if (men.empty())
        return outcome;
    switch (acRequest.What)
    {
    case RequestSquad::kDismiss:
    case RequestSquad::kIsLost:
        for (const uint32_t cId : men)
            Lose(cId);
        outcome.HasChanged = true;
        break;
    case RequestSquad::kOrder:
    case RequestSquad::kThen:
        if (acRequest.Step.What < SquadStep::kKinds)
            Give(squad, men, acRequest, outcome);
        break;
    case RequestSquad::kCalm:
    case RequestSquad::kDraw:
        for (const uint32_t cId : men)
        {
            NotifySquad::Man& man = *ManOf(squad, cId);
            outcome.HasChanged = outcome.HasChanged || man.IsCalm != (acRequest.What == RequestSquad::kCalm);
            man.IsCalm = acRequest.What == RequestSquad::kCalm;
        }
        break;
    }
    return outcome;
}
