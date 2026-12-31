#pragma once

#include <cstdint>
#include <map>
#include <vector>

// The sides a player gives orders. Their own leader keeps his hands off for a day after the last one, then he goes on by himself: nobody's
// people sit still for ever because somebody once sent an order. Used like a set
class PlayedSides
{
  public:
    static constexpr double kHandsOff = 24.; // hours of the game

    void insert(uint8_t aSide) noexcept { m_last[aSide] = m_now; }
    void insert(uint8_t aSide, double aHours) noexcept { m_last[aSide] = aHours; }
    void erase(uint8_t aSide) noexcept { m_last.erase(aSide); }
    [[nodiscard]] size_t count(uint8_t aSide) const noexcept { return m_last.count(aSide); }
    [[nodiscard]] const std::map<uint8_t, double>& All() const noexcept { return m_last; } // and when the last order was
    // Those who have heard nothing for too long, once
    std::vector<uint8_t> Pass(double aNow) noexcept
    {
        m_now = aNow;
        std::vector<uint8_t> gone;
        for (auto it = m_last.begin(); it != m_last.end();)
        {
            if (it->second <= aNow + 1. && aNow - it->second < kHandsOff)
            {
                ++it;
                continue;
            }
            gone.push_back(it->first);
            it = m_last.erase(it);
        }
        return gone;
    }

  private:
    std::map<uint8_t, double> m_last;
    double m_now{};
};
