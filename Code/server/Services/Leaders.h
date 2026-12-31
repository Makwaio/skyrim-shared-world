#pragma once

#include <Structs/BattleLeader.h>

#include <map>
#include <string>

// Who knows where the leader of a side is. 29/12: only whoever is close to him or has somebody close, his own people and their friends.
// Everybody else knows where he was seen last, and before that where he lives
struct Leaders
{
    static constexpr float kSees = 6400.f; // 300 feet

    struct Spot
    {
        float X{}, Y{};
        double At{}; // when that was
        bool IsKnown{};
    };
    // For a side, or a player without one. aKey is their name
    void Seen(const std::string& acKey, size_t aLeader, float aX, float aY, double aNow) noexcept
    {
        if (aLeader < BattleLeader::kCount)
            m_seen[acKey][aLeader] = {aX, aY, aNow, true};
    }
    [[nodiscard]] Spot LastOf(const std::string& acKey, size_t aLeader) const noexcept
    {
        const auto it = m_seen.find(acKey);
        return it == m_seen.end() || aLeader >= BattleLeader::kCount ? Spot{} : it->second[aLeader];
    }

  private:
    std::map<std::string, std::array<Spot, BattleLeader::kCount>> m_seen;
};
