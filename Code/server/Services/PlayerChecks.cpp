#include "PlayerChecks.h"

#include <algorithm>
#include <cmath>

void PlayerChecks::Say(uint32_t aPlayer, uint8_t aSide, Word aWord) noexcept
{
    m_calls.push_back({++m_number, aPlayer, aSide, aWord, 5.});
}

void PlayerChecks::Tick(const std::vector<Guard>& acGuards, const std::vector<Walker>& acWalkers, const IsEnemy& acIsEnemy, double aSeconds, std::mt19937& aRandom) noexcept
{
    constexpr size_t kSteps = 3; // how fast somebody is goes by the last few looks, one alone can be a hiccup of the line
    for (Call& call : m_calls)
        call.Left -= aSeconds;
    std::erase_if(m_calls, [](const Call& acCall) { return acCall.Left <= 0.; });
    const auto cFind = [&](uint32_t aId) {
        const auto it = std::find_if(acWalkers.begin(), acWalkers.end(), [&](const Walker& acWalker) { return acWalker.Id == aId; });
        return it == acWalkers.end() ? nullptr : &*it;
    };
    for (Hunt& hunt : m_hunts)
    {
        const Walker* pPlayer = cFind(hunt.Player);
        hunt.Left = !pPlayer || std::hypot(pPlayer->X - hunt.X, pPlayer->Y - hunt.Y) > m_rules.Escapes ? 0. : hunt.Left - aSeconds;
    }
    std::erase_if(m_hunts, [](const Hunt& acHunt) { return acHunt.Left <= 0.; });
    std::erase_if(m_steps, [&](const auto& acEntry) { return !cFind(acEntry.first); });
    for (auto it = m_seen.begin(); it != m_seen.end();)
    {
        Seen& seen = it->second;
        seen.Rests -= aSeconds;
        it = seen.IsDone && seen.Rests <= 0. ? m_seen.erase(it) : std::next(it);
    }

    for (const Walker& walker : acWalkers)
    {
        auto& steps = m_steps[walker.Id];
        steps.emplace_back(walker.X, walker.Y);
        if (steps.size() > kSteps + 1)
            steps.erase(steps.begin());
        double way = 0.;
        for (size_t i = 1; i < steps.size(); ++i)
            way += std::hypot(steps[i].first - steps[i - 1].first, steps[i].second - steps[i - 1].second);
        const double cPace = steps.size() > kSteps && aSeconds > 0. ? way / (static_cast<double>(steps.size() - 1) * aSeconds) : 0.;
        const bool cIsFast = cPace > m_rules.Fast && cPace < 3000.; // somebody who's suddenly somewhere else didn't run there

        for (const Guard& guard : acGuards)
        {
            const double cAway = std::hypot(walker.X - guard.X, walker.Y - guard.Y);
            const auto cAt = m_seen.find({guard.Id, walker.Id});
            if (cAt == m_seen.end() && (cAway > m_rules.Reach || !acIsEnemy(guard.Side, walker.Id)))
                continue;
            Seen& seen = m_seen[{guard.Id, walker.Id}];
            if (seen.IsDone)
                continue;
            const auto cEnd = [&](Word aWord) {
                seen.IsDone = true;
                seen.Rests = m_rules.Again;
                Say(walker.Id, guard.Side, aWord);
                if (aWord == Word::kCaught)
                    m_hunts.push_back({walker.Id, guard.Side, walker.X, walker.Y, m_rules.Hunted});
            };
            if (seen.Nearest > 1e8)
                Say(walker.Id, guard.Side, Word::kHalt);
            else
                seen.Since += aSeconds;
            seen.Nearest = std::min(seen.Nearest, cAway);
            // Peace, or he left their side while he stood there
            if (!acIsEnemy(guard.Side, walker.Id))
            {
                seen.IsDone = true;
                seen.Rests = m_rules.Again;
                continue;
            }
            if (cAway > m_rules.Reach * 1.3 && seen.Nearest > m_rules.Looks) // turned back, or went around them
            {
                seen.IsDone = true;
                seen.Rests = 60.; // they don't call after him at every step
                continue;
            }
            if (seen.Since >= m_rules.Grace && cAway <= m_rules.Reach && (walker.IsArmed || cIsFast || seen.Since > m_rules.Lingers))
            {
                cEnd(Word::kCaught);
                continue;
            }
            if (seen.Nearest <= m_rules.Looks && (cAway > seen.Nearest + 200. || cAway > m_rules.Reach)) // past them
                cEnd(walker.IsArmed || cIsFast || std::uniform_real_distribution<double>(0., 1.)(aRandom) < guard.Catches * m_rules.Quiet ? Word::kCaught : Word::kPass);
        }
    }
    // Squads that went home, and players who left
    std::erase_if(m_seen, [&](const auto& acEntry) { return !cFind(acEntry.first.second) || (!acEntry.second.IsDone && std::none_of(acGuards.begin(), acGuards.end(), [&](const Guard& acGuard) { return acGuard.Id == acEntry.first.first; })); });
}
