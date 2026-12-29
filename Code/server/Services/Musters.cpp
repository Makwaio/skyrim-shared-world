#include "Musters.h"

#include <algorithm>
#include <cmath>

namespace
{
constexpr float kNear = 16000.f; // a player who can have some of them in their game soon
constexpr double kForgets = 60.;

float Flat(const Battle::Spot& acA, const BattleGround::Point& acB) noexcept
{
    return std::hypot(acA.X - static_cast<float>(acB.X), acA.Y - static_cast<float>(acB.Y));
}
} // namespace

Musters::Crowd* Musters::Find(uint32_t aId) noexcept
{
    const auto it = std::find_if(m_crowds.begin(), m_crowds.end(), [&](const Crowd& acCrowd) { return acCrowd.Id == aId; });
    return it == m_crowds.end() ? nullptr : &*it;
}

void Musters::Disband(size_t aPlace) noexcept
{
    std::erase_if(m_crowds, [&](const Crowd& acCrowd) { return BattleMuster::All()[acCrowd.Post].Hold == aPlace; });
}

void Musters::Tick(War& aWar, const std::vector<Battle::Spot>& acPlayers) noexcept
{
    const auto posts = BattleMuster::All();
    // Whoever was killed among those who wait is missing there, and in the army when they had left already
    for (Crowd& crowd : m_crowds)
    {
        const uint32_t cFallen = crowd.Walk.TakeFallen();
        if (const uint32_t cCommanders = crowd.Walk.TakeFallenCaptains(); cCommanders && !crowd.Goal)
            aWar.LoseCommanders(crowd.Post, cCommanders);
        if (cFallen && !crowd.Goal)
            aWar.LoseAt(crowd.Post, cFallen);
        for (uint32_t i = 0; crowd.Goal && i < cFallen; ++i)
        {
            const auto it = std::find_if(aWar.GetArmies().begin(), aWar.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.Side == crowd.Side && acArmy.From == posts[crowd.Post].Hold && acArmy.To == *crowd.Goal && acArmy.Is == War::State::kMarch; });
            if (it != aWar.GetArmies().end())
                it->Walk.LoseOne();
        }
    }
    // An army leaves the city itself, those in the villages just aren't there any more
    for (const War::SetOff& off : aWar.TakeSetOffs())
    {
        const BattleRoad* pRoad = BattleRoad::Of(off.From, off.To);
        const auto it = std::find_if(m_crowds.begin(), m_crowds.end(), [&](const Crowd& acCrowd) { return !acCrowd.Goal && posts[acCrowd.Post].Hold == off.From && posts[acCrowd.Post].Is != BattleMuster::Kind::kVillage; });
        if (!pRoad || it == m_crowds.end())
            continue;
        it->Walk.SetOut(*pRoad);
        it->Goal = off.To;
    }
    // An army that has turned somewhere else takes those who walked off with it along as a number
    std::erase_if(m_crowds, [&](const Crowd& acCrowd) {
        return acCrowd.Goal && std::none_of(aWar.GetArmies().begin(), aWar.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.Side == acCrowd.Side && acArmy.From == BattleMuster::All()[acCrowd.Post].Hold && acArmy.To == *acCrowd.Goal && acArmy.Is == War::State::kMarch; });
    });
    for (size_t i = 0; i < posts.size(); ++i)
    {
        const auto cSide = aWar.HolderOf(posts[i].Hold);
        // The guards of a town and whoever came to help stand there too, not only those from its barracks
        const auto cWaiting = cSide && aWar.GetRules().Posts.IsOn ? static_cast<uint32_t>(aWar.ReadyIn(i)) + aWar.ExtrasAt(i) : 0u;
        const auto cDoors = aWar.DoorsOf(i);
        const bool cIsSeen = std::any_of(acPlayers.begin(), acPlayers.end(), [&](const Battle::Spot& acAt) {
            return Flat(acAt, posts[i].Middle) < kNear || std::any_of(cDoors.begin(), cDoors.end(), [&](const BattleMuster::Door& acDoor) { return Flat(acAt, acDoor.At) < kNear; });
        });
        const auto it = std::find_if(m_crowds.begin(), m_crowds.end(), [&](const Crowd& acCrowd) { return acCrowd.Post == i && !acCrowd.Goal; });
        if (it != m_crowds.end())
        {
            it->Alone = cIsSeen || it->Walk.CountBodies() ? 0. : it->Alone + 1.;
            if (it->Side != cSide || it->Alone > kForgets)
                m_crowds.erase(it); // whoever had a body is swept away when nobody looks
            else
                it->Walk.SetWaiting(cWaiting);
            continue;
        }
        const BattleRoad* pRound = cIsSeen && cWaiting ? BattleRoad::Of(BattleRoad::kRounds + i, 0) : nullptr;
        if (!pRound)
            continue;
        Crowd& crowd = m_crowds.emplace_back();
        do
            m_lastId = (m_lastId + 1) % Patrols::kMost;
        while (Find(kFirstId + m_lastId));
        crowd.Id = kFirstId + m_lastId;
        crowd.Side = *cSide;
        crowd.Post = i;
        March::Rules rules = m_rules;
        rules.HasMages = BattleSide::All()[crowd.Side].HasMages;
        rules.Better = static_cast<float>(aWar.BetterOf(crowd.Side));
        rules.HasCaptains = true;
        rules.HasLord = false;
        rules.Mix = aWar.MixAt(crowd.Side, posts[i].Hold);
        std::vector<Battle::Spot> doors;
        for (const BattleMuster::Door& door : cDoors)
            doors.push_back({static_cast<float>(door.At.X), static_cast<float>(door.At.Y), static_cast<float>(door.At.Z)});
        crowd.Walk.Gather(*pRound, rules, std::move(doors), static_cast<uint32_t>(m_random()));
        crowd.Walk.SetWaiting(cWaiting);
    }
    std::erase_if(m_crowds, [](const Crowd& acCrowd) { return acCrowd.Goal && !acCrowd.Walk.IsOn(); });
}
