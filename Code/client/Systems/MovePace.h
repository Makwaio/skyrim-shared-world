#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>

/**
 * @brief How often each character this game runs is sent to the others.
 *
 * Usually whoever fights goes into every snapshot and everybody else into every third. One character is about 120 bytes, there are 33
 * snapshots a second, and over the internet the network library sends 128 KB a second and never more. So 32 fighters fill the line, and
 * in a battle for a city one game runs up to 120. What doesn't fit waits in a queue, and everything is shown later and later.
 *
 * With a crowd, the ones far from the other players go into fewer snapshots, then all of them. PlaybackClock moves them evenly in
 * between, as long as the gap stays well below its longest delay (250 ms, a snapshot is 30).
 */
struct MovePace
{
    enum Kind : uint8_t
    {
        kAlways,   // the player and what they ride
        kClose,    // fights near another player
        kFighting, // fights somewhere else
        kCalm,
        kKinds
    };

    // Characters in one snapshot. About 100 KB a second, the rest of the line is for everything else
    static constexpr float kRoom = 26.f;
    // Snapshots it has to fit with more before more is sent again, about 3 s. Otherwise it goes back and forth
    static constexpr uint32_t kSteady = 100;
    // Every how many snapshots, from no crowd at all to the worst one
    static constexpr uint32_t kGaps[][kKinds] = {{1, 1, 1, 3}, {1, 1, 2, 3}, {1, 1, 3, 4}, {1, 2, 4, 5}, {1, 2, 6, 6}, {1, 3, 6, 6}, {1, 6, 6, 6}, {1, 7, 7, 7}};

    // Whether this one goes into the snapshot. Ask once for everybody, then call Next
    [[nodiscard]] bool IsDue(const Kind aKind, const uint32_t aId) noexcept
    {
        ++m_counts[aKind];
        return (m_snapshot + aId) % kGaps[m_step][aKind] == 0;
    }

    void Next() noexcept
    {
        size_t step = 0;
        while (step + 1 < std::size(kGaps) && Load(step) > kRoom)
            ++step;
        m_waited = step < m_step ? m_waited + 1 : 0;
        if (step > m_step || m_waited >= kSteady)
        {
            m_step = step;
            m_waited = 0;
        }
        m_counts = {};
        ++m_snapshot;
    }

    [[nodiscard]] size_t GetStep() const noexcept { return m_step; }

  private:
    [[nodiscard]] float Load(const size_t aStep) const noexcept
    {
        float load = 0.f;
        for (size_t i = 0; i < kKinds; ++i)
            load += static_cast<float>(m_counts[i]) / static_cast<float>(kGaps[aStep][i]);
        return load;
    }

    std::array<uint32_t, kKinds> m_counts{};
    uint32_t m_snapshot = 0;
    uint32_t m_waited = 0;
    size_t m_step = 0;
};
