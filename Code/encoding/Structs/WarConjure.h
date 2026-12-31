#pragma once
// Who gets the dead up, who calls a creature and who sends them back (balance thread, for the update after 53). Rules only: no game, no server.
// The server calls Update about once a second for one battle and does what comes back, so both players see the same raised man.
//  - kRaise: spawn a new soldier of the caller's side where the body lies, with the same actor id as the body, give him spell
//    WarBalance::kRaisedSpell and half his health, remove the body, then call Made(caller, his id). He is not counted as a living soldier or as a loss.
//  - kSummon: spawn the creature WarBalance::kSummoned[Creature] beside the caller, then Made(caller, its id). Not counted either.
//  - kCrumble: the actor turns to ash and is removed (time is up, or an exorcist stands near).
//  Somebody raised or called who dies the usual way: Died(id).
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <vector>
namespace WarConjure
{
enum class Power : std::uint8_t { kNone, kRaisesAnybody, kRaisesOwnSide, kCallsAtronach, kCallsGhost, kBanishes };
inline constexpr float kRaisedSeconds = 60.f, kRaisedHealth = .5f, kRaiseGap = 8.f, kReach = 1200.f, kBanishReach = 800.f, kBanishGap = 3.f;
inline constexpr float kLiesAtLeast = 3.f, kLiesAtMost = 60.f; // a body: the cut of a deadly blow is known by then
struct Living { std::uint32_t Id; std::uint8_t Side, Army; Power Can; float X, Y; bool SeesEnemy; };
// IsSoldier: a soldier of the war, never a named person, villager, child, commander or creature. WasCut: CharacterComponent::Cuts != 0
struct Fallen { std::uint32_t Id; std::uint8_t Side; float X, Y, SecondsDead; bool IsSoldier, WasCut; };
struct Order
{
    enum What : std::uint8_t { kRaise, kSummon, kCrumble } Do;
    std::uint32_t Caller, Target; // who does it (0 when the time is up), the body to raise or the actor to crumble
    int Creature;                 // kSummon: 0 storm atronach, 1 ancestor's ghost
};
class Battle
{
    struct Its { std::uint32_t Caller; float Until; std::uint8_t Army; };
    std::map<std::uint32_t, Its> m_made;          // raised and called who are still there
    std::map<std::uint32_t, std::uint32_t> m_has; // caller -> his one (0 = ordered, not made yet)
    std::map<std::uint32_t, float> m_next;        // caller -> earliest next time
    std::map<std::uint32_t, float> m_until;       // caller -> how long the ordered one lasts
    std::set<std::uint32_t> m_used;               // bodies that got up once, and whoever was made by this: never again
    void Gone(std::uint32_t aId)
    {
        const auto it = m_made.find(aId);
        if (it == m_made.end()) return;
        const auto has = m_has.find(it->second.Caller);
        if (has != m_has.end() && has->second == aId) m_has.erase(has);
        m_made.erase(it);
    }
public:
    bool IsMade(std::uint32_t aId) const { return m_made.count(aId) != 0; } // not a living soldier, not a loss
    void Made(std::uint32_t aCaller, std::uint32_t aId, std::uint8_t aArmy, float aNow)
    {
        m_has[aCaller] = aId;
        m_used.insert(aId);
        m_made[aId] = {aCaller, aNow + (m_until.count(aCaller) ? m_until[aCaller] : kRaisedSeconds), aArmy};
    }
    void Failed(std::uint32_t aCaller) { m_has.erase(aCaller); } // the spawn didn't work
    void Died(std::uint32_t aId) { Gone(aId); }
    std::vector<Order> Update(float aNow, const std::vector<Living>& acLiving, const std::vector<Fallen>& acFallen)
    {
        std::vector<Order> orders;
        const auto cNear = [](float ax, float ay, float bx, float by, float reach) { return (ax - bx) * (ax - bx) + (ay - by) * (ay - by) < reach * reach; };
        std::vector<std::uint32_t> over;
        for (const auto& [id, its] : m_made)
            if (aNow >= its.Until) over.push_back(id);
        for (const auto id : over) { orders.push_back({Order::kCrumble, 0, id, 0}); Gone(id); }
        for (const Living& one : acLiving) // exorcists
        {
            if (one.Can != Power::kBanishes || aNow < m_next[one.Id]) continue;
            for (const Living& other : acLiving)
                if (other.Army != one.Army && m_made.count(other.Id) && cNear(one.X, one.Y, other.X, other.Y, kBanishReach))
                {
                    orders.push_back({Order::kCrumble, one.Id, other.Id, 0});
                    Gone(other.Id);
                    m_next[one.Id] = aNow + kBanishGap;
                    break;
                }
        }
        std::set<std::uint32_t> taken;
        for (const Living& one : acLiving)
        {
            if (one.Can == Power::kNone || one.Can == Power::kBanishes || !one.SeesEnemy || m_made.count(one.Id) || m_has.count(one.Id) || aNow < m_next[one.Id]) continue;
            if (one.Can == Power::kCallsAtronach || one.Can == Power::kCallsGhost)
            {
                const bool ghost = one.Can == Power::kCallsGhost;
                orders.push_back({Order::kSummon, one.Id, 0, ghost ? 1 : 0});
                m_has[one.Id] = 0; m_until[one.Id] = ghost ? 60.f : 45.f; m_next[one.Id] = aNow + (ghost ? 60.f : 75.f);
                continue;
            }
            const Fallen* pBest = nullptr; float best = kReach * kReach;
            for (const Fallen& body : acFallen)
            {
                if (!body.IsSoldier || body.WasCut || body.SecondsDead < kLiesAtLeast || body.SecondsDead > kLiesAtMost || m_used.count(body.Id) || taken.count(body.Id)) continue;
                if (one.Can == Power::kRaisesOwnSide && body.Side != one.Side) continue;
                const float q = (one.X - body.X) * (one.X - body.X) + (one.Y - body.Y) * (one.Y - body.Y);
                if (q < best) { best = q; pBest = &body; }
            }
            if (!pBest) continue;
            orders.push_back({Order::kRaise, one.Id, pBest->Id, 0});
            taken.insert(pBest->Id); m_used.insert(pBest->Id);
            m_has[one.Id] = 0; m_until[one.Id] = kRaisedSeconds; m_next[one.Id] = aNow + kRaiseGap;
        }
        return orders;
    }
};
}
