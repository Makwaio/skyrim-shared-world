#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * @brief The open microphone: finds the stretches in which somebody speaks close to it. Keys, breath, a fan and what comes
 * out of the player's own speakers aren't that. Only looks at the sound, nothing of it leaves the PC from here.
 *
 * 16000 samples a second, in frames of 20 ms, each with how loud the PC itself was playing at that time. No Windows in here,
 * so it can be tried with files.
 */
struct OpenEar
{
    static constexpr size_t kRate = 16000, kFrame = 320;

    struct Stretch
    {
        std::vector<int16_t> Samples;
        size_t Voiced{};  // frames
        float LikePlayed{}; // 0 to 1: how much its ups and downs are those of what the PC played
        bool IsPlayed{};    // came out of the speakers
    };

    // True while somebody speaks. A finished stretch lies in Done afterwards
    bool Feed(const int16_t* apFrame, float aPlayed) noexcept
    {
        double sum = 0;
        for (size_t i = 0; i < kFrame; ++i)
            sum += static_cast<double>(apFrame[i]) * apFrame[i];
        const float cLoud = static_cast<float>(std::sqrt(sum / kFrame));

        std::copy(m_window.begin() + kFrame, m_window.end(), m_window.begin());
        std::copy(apFrame, apFrame + kFrame, m_window.end() - kFrame);
        m_played.push_back(aPlayed);
        if (m_played.size() > 15) // what was played up to 300 ms ago can be in the room still
            m_played.erase(m_played.begin());
        const float cPlayed = *std::max_element(m_played.begin(), m_played.end());

        // The quietest there was lately, it only rises slowly
        m_floor = cLoud < m_floor ? m_floor * 0.7f + cLoud * 0.3f : std::min(m_floor * 1.004f + 0.02f, 1500.f);
        const float cLimit = std::max(110.f, m_floor * 2.8f);
        // How much of what is played the microphone hears: hardly anything with headphones
        if (cPlayed > kPlays)
        {
            m_ratios.push_back(cLoud / cPlayed);
            if (m_ratios.size() > 400)
                m_ratios.erase(m_ratios.begin());
            if (m_ratios.size() >= 25 && ++m_sinceRatio >= 10)
            {
                m_sinceRatio = 0;
                auto sorted = m_ratios;
                std::nth_element(sorted.begin(), sorted.begin() + sorted.size() * 3 / 10, sorted.end());
                m_echo = sorted[sorted.size() * 3 / 10];
            }
        }
        const bool cIsPlayed = cPlayed > kPlays && cLoud < cPlayed * m_echo * 3.2f;
        const bool cIsLoud = cLoud > cLimit && !cIsPlayed;
        const bool cIsVoiced = cIsLoud && HasPitch();

        m_recent = (m_recent << 1) | (cIsVoiced ? 1u : 0u);
        m_mic.push_back(cLoud);
        m_pc.push_back(aPlayed);

        if (!m_isSpeaking)
        {
            m_before.insert(m_before.end(), apFrame, apFrame + kFrame);
            if (m_before.size() > kBefore * kFrame)
                m_before.erase(m_before.begin(), m_before.begin() + kFrame);
            if (m_mic.size() > kBefore)
                m_mic.erase(m_mic.begin()), m_pc.erase(m_pc.begin());
            if (Count(m_recent & 0xFFFFF) < kBegins)
                return false;
            m_isSpeaking = true;
            m_now = {std::move(m_before), static_cast<size_t>(Count(m_recent & 0xFFFFF)), 0.f};
            m_before.clear();
            m_quiet = 0;
            return true;
        }

        m_now.Samples.insert(m_now.Samples.end(), apFrame, apFrame + kFrame);
        m_now.Voiced += cIsVoiced;
        // Ends of words have no pitch, a loud s goes on a little. Only the voice holds it open, a keyboard doesn't
        m_quiet = cIsVoiced ? 0 : m_quiet + 1;
        if (m_quiet >= kEnds || m_now.Samples.size() >= kLongest * kRate)
        {
            m_now.LikePlayed = Alike();
            m_now.IsPlayed = m_now.LikePlayed >= 0.6f && m_echo > 0.02f;
            if (m_now.Voiced >= kLeast)
                Done.push_back(std::move(m_now));
            Forget();
        }
        return m_isSpeaking;
    }

    // Whatever was being said is dropped: muted, a menu, another window
    void Forget() noexcept
    {
        m_now = {};
        m_before.clear();
        m_mic.clear();
        m_pc.clear();
        m_isSpeaking = false;
        m_recent = 0;
        m_quiet = 0;
    }

    [[nodiscard]] bool IsSpeaking() const noexcept { return m_isSpeaking; }

    std::vector<Stretch> Done;

  private:
    static constexpr size_t kBefore = 25, kEnds = 38, kLeast = 7, kLongest = 15; // frames, frames without a voice, frames with one, seconds
    static constexpr int kBegins = 6;                                             // of the last twenty
    static constexpr float kPlays = 60.f;

    static int Count(uint32_t aBits) noexcept
    {
        int n = 0;
        for (; aBits; aBits &= aBits - 1)
            ++n;
        return n;
    }

    // A voice repeats itself 70 to 400 times a second. At half the rate, over the last 40 ms
    [[nodiscard]] bool HasPitch() const noexcept
    {
        std::array<float, kFrame> x{};
        float mean = 0;
        for (size_t i = 0; i < kFrame; ++i)
            mean += x[i] = (m_window[2 * i] + m_window[2 * i + 1]) * 0.5f;
        mean /= kFrame;
        for (auto& v : x)
            v -= mean;
        float best = 0;
        for (size_t lag = 20; lag <= 114; ++lag)
        {
            float both = 0, one = 0, other = 0;
            for (size_t i = 0; i + lag < kFrame; ++i)
            {
                both += x[i] * x[i + lag];
                one += x[i] * x[i];
                other += x[i + lag] * x[i + lag];
            }
            if (one > 0 && other > 0)
                best = std::max(best, both / std::sqrt(one * other));
        }
        return best > 0.62f;
    }

    // The loudness of the microphone against that of the PC, at the delay where they fit best
    [[nodiscard]] float Alike() const noexcept
    {
        const size_t n = m_mic.size();
        size_t plays = 0;
        for (const float p : m_pc)
            plays += p > kPlays;
        if (n < 20 || plays * 3 < n)
            return 0.f;
        float best = 0;
        for (size_t delay = 0; delay <= 15 && delay + 15 < n; ++delay)
        {
            double a = 0, b = 0, aa = 0, bb = 0, ab = 0;
            const size_t m = n - delay;
            for (size_t i = 0; i < m; ++i)
            {
                const double p = std::log(m_mic[i + delay] + 20.), q = std::log(m_pc[i] + 20.);
                a += p, b += q, aa += p * p, bb += q * q, ab += p * q;
            }
            const double cBoth = ab - a * b / m, cOne = aa - a * a / m, cOther = bb - b * b / m;
            if (cOne > 1e-6 && cOther > 1e-6)
                best = std::max(best, static_cast<float>(cBoth / std::sqrt(cOne * cOther)));
        }
        return best;
    }

    std::array<int16_t, kFrame * 2> m_window{};
    std::vector<float> m_played, m_ratios, m_mic, m_pc;
    std::vector<int16_t> m_before;
    Stretch m_now;
    float m_floor{150.f}, m_echo{0.f};
    uint32_t m_recent{};
    size_t m_quiet{};
    int m_sinceRatio{};
    bool m_isSpeaking{};
};
