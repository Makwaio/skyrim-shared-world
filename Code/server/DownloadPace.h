#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>

// How fast a download to a player goes. The networking library sends at its lowest rate (128 KB/s) to everybody over the
// internet and never tries more, which made 355 MB of mods take 45 minutes. So a download raises that rate step by step as
// long as everything arrives, and lowers it when the line can't take it: then less arrives than is sent, or the ping rises.
class DownloadPace
{
  public:
    static constexpr int kSlowest = 128 * 1024;

    // aSent: bytes handed to the connection so far. aWaiting: those that didn't arrive yet. aFastest: this one's share of the
    // server's line, which gets smaller when somebody else starts one. Returns the rate for now.
    int Update(const std::chrono::steady_clock::time_point aNow, const uint64_t aSent, const int64_t aWaiting, const int aPing, const int aFastest) noexcept
    {
        const int cFastest = std::max(aFastest, kSlowest);
        m_rate = std::min(m_rate, cFastest);
        const uint64_t cArrived = aSent - std::min<uint64_t>(aSent, static_cast<uint64_t>(std::max<int64_t>(aWaiting, 0)));
        if (aPing > 0)
            m_bestPing = std::min(m_bestPing, aPing);
        if (m_since == std::chrono::steady_clock::time_point{})
        {
            m_since = aNow;
            m_arrived = cArrived;
            return m_rate;
        }
        const double cSeconds = std::chrono::duration<double>(aNow - m_since).count();
        if (cSeconds < 2.0)
            return m_rate;

        const double cArriving = (cArrived > m_arrived ? cArrived - m_arrived : 0) / cSeconds;
        m_since = aNow;
        m_arrived = cArrived;
        const bool cIsLate = aPing > 0 && aPing > m_bestPing * 2 + 100;
        if (cIsLate || cArriving < m_rate * 0.7)
        {
            m_limit = m_rate; // too much for this line, don't go straight back
            m_calm = 0;
            m_rate = static_cast<int>(std::clamp(std::min(cArriving, m_rate * 0.8), double(kSlowest), double(cFastest)));
        }
        else
        {
            // Close to what was too much before: only try again after a while
            const int cNext = std::min(m_rate + m_rate / 2, cFastest);
            if (cNext < m_limit || ++m_calm >= 15)
            {
                if (cNext >= m_limit)
                    m_limit = (std::numeric_limits<int>::max)();
                m_calm = 0;
                m_rate = cNext;
            }
        }
        return m_rate;
    }

    [[nodiscard]] int GetRate() const noexcept { return m_rate; }

  private:
    int m_rate{kSlowest};
    int m_limit{(std::numeric_limits<int>::max)()};
    int m_calm{};
    int m_bestPing{(std::numeric_limits<int>::max)() / 4};
    uint64_t m_arrived{};
    std::chrono::steady_clock::time_point m_since{};
};
