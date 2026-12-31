#include "ArcheryRange.h"
#include "WarMix.h"
#include "Musters.h"

#include <algorithm>
#include <cmath>

#include <Structs/CityGate.h>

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

bool Musters::WalksFor(const War::Army& acArmy) const noexcept
{
    return std::any_of(m_crowds.begin(), m_crowds.end(), [&](const Crowd& acCrowd) { return acCrowd.Goal && acCrowd.Side == acArmy.Side && *acCrowd.Goal == acArmy.To && BattleMuster::All()[acCrowd.Post].Hold == acArmy.From && acCrowd.Walk.IsOn(); });
}

void Musters::Tick(War& aWar, const std::vector<Battle::Spot>& acPlayers) noexcept
{
    const auto posts = BattleMuster::All();
    // Whoever was killed among those who wait is missing there, and in the army when they had left already
    for (Crowd& crowd : m_crowds)
    {
        const uint32_t cFallen = crowd.Walk.TakeFallen();
        if (const std::vector<uint32_t> cCommanders = crowd.Walk.TakeFallenLeads(); !cCommanders.empty() && !crowd.Goal)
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
        const War::Army* pArmy = aWar.Find(off.Army);
        const std::vector<uint8_t> cVia = pArmy && pArmy->From == off.From && pArmy->To == off.To ? pArmy->Via : std::vector<uint8_t>{};
        const BattleRoad* pRoad = BattleRoad::Along(off.From, cVia, off.To);
        const auto it = std::find_if(m_crowds.begin(), m_crowds.end(), [&](const Crowd& acCrowd) { return !acCrowd.Goal && posts[acCrowd.Post].Hold == off.From && posts[acCrowd.Post].Is != BattleMuster::Kind::kVillage; });
        if (!pRoad || it == m_crowds.end())
            continue;
        it->Walk.SetOut(*pRoad, pArmy ? pArmy->Walk.GetAlive() : 0u);
        it->Goal = off.To;
        it->Via = cVia;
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
            {
                it->Walk.SetGuards(aWar.GuardsIn(i));
                it->Walk.SetWaiting(cWaiting);
            }
            continue;
        }
        // Nobody walks up and down while the place is stormed: they have joined in, and the battle brings the others
        const BattleRoad* pRound = cIsSeen && cWaiting && !aWar.IsStormed(posts[i].Hold) ? BattleRoad::Of(BattleRoad::kRounds + i, 0) : nullptr;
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
        rules.Mix = aWar.StockAt(posts[i].Hold);
        std::vector<Battle::Spot> doors;
        for (const BattleMuster::Door& door : cDoors)
            doors.push_back({static_cast<float>(door.At.X), static_cast<float>(door.At.Y), static_cast<float>(door.At.Z)});
        crowd.Walk.Gather(*pRound, rules, std::move(doors), static_cast<uint32_t>(m_random()));
        // One at each of the outposts first, then the others out there. The posts of the place itself are for its own guards
        // or for the group that watches the gates: two right behind each gate, one on either side of the way
        std::vector<Battle::Spot> stands, inside;
        for (const float side : {1.f, -1.f})
        {
            for (const CityGate& gate : CityGate::Of(posts[i].Hold))
            {
                const float cX = static_cast<float>(gate.Inside.X - gate.At.X), cY = static_cast<float>(gate.Inside.Y - gate.At.Y), cLong = std::max(std::hypot(cX, cY), 1.f);
                inside.push_back({static_cast<float>(gate.Inside.X) - cY / cLong * 130.f * side, static_cast<float>(gate.Inside.Y) + cX / cLong * 130.f * side, static_cast<float>(gate.Inside.Z)});
            }
        }
        for (const BattleMuster::Door& guard : BattleMuster::GuardsOf(posts[i].Hold))
            inside.push_back({static_cast<float>(guard.At.X), static_cast<float>(guard.At.Y), static_cast<float>(guard.At.Z)});
        const auto cStand = [&](const BattleGround::Point& acAt) { (CityGate::IsWalledIn(posts[i].Hold, acAt.X, acAt.Y) ? inside : stands).push_back({static_cast<float>(acAt.X), static_cast<float>(acAt.Y), static_cast<float>(acAt.Z)}); };
        for (size_t man = 0; man < 4; ++man)
        {
            for (const BattleMuster::Outpost& post : BattleMuster::OutpostsOf(posts[i].Hold))
            {
                if (man < post.Count)
                    cStand(post.Men[man]);
            }
        }
        crowd.Walk.SetWatch(std::move(stands), std::move(inside));
        // Two archers practice at the range of the place, as long as it has archers
        const BattleSide::Mix& cHas = rules.Mix;
        if (const ArcheryRange* pRange = ArcheryRangeAt(posts[i].Hold); pRange && aWar.HasRange(posts[i].Hold) && (WarMix::IsEmpty(cHas) || cHas[WarMix::kBow] || cHas[WarMix::kHorse]))
        {
            const float cTurn = static_cast<float>(pRange->Turn) * 3.14159265f / 180.f;
            std::vector<Battle::Spot> row;
            for (const float side : {-70.f, 70.f})
                row.push_back({static_cast<float>(pRange->At.X) + std::cos(cTurn) * side, static_cast<float>(pRange->At.Y) - std::sin(cTurn) * side, static_cast<float>(pRange->At.Z)});
            crowd.Walk.SetRange(std::move(row));
        }
        // A camp is where soldiers live. Everywhere else they rest in the barracks
        crowd.Walk.SetIndoors(posts[i].Is != BattleMuster::Kind::kCamp && posts[i].Is != BattleMuster::Kind::kHome);
        crowd.Walk.SetGuards(aWar.GuardsIn(i));
        crowd.Walk.SetWaiting(cWaiting);
    }
    std::erase_if(m_crowds, [](const Crowd& acCrowd) { return acCrowd.Goal && !acCrowd.Walk.IsOn(); });
}
