#pragma once

#include <cstdint>
#include <span>

/**
 * @brief A point of a city or a village that can be captured: whose flag flies there, and whose goes up.
 *
 * One man alone needs five minutes, everybody more of his people makes it a fifth faster, and it never takes less than a minute. When
 * there are more of the others it goes backwards just as fast. Players and soldiers count the same. Once a flag is up it stays there
 * until somebody else has raised his.
 */
struct Flagpole
{
    struct Rules
    {
        double Alone{300.};  // seconds for one man
        double Each{0.2};    // and how much faster it goes with each more of them
        double Fastest{60.}; // seconds, however many there are
        double Drops{300.};  // seconds until one that nobody holds has come down from the top
    };
    struct Crowd // of one side at the pole, with everybody who fights for the same side
    {
        uint8_t Side{};
        uint32_t Men{};
    };

    static constexpr uint8_t kNobody = 255;

    uint8_t Side{kNobody}, Raises{kNobody};
    double Up{}; // from 0 to 1, how far the one that's raised

    // Whether another one flies there now
    bool Stand(const Rules& acRules, std::span<const Crowd> acCrowds, double aSeconds) noexcept;
    // Of a whole one in a second, with so many more than the others have
    [[nodiscard]] static double PaceOf(const Rules& acRules, uint32_t aMore) noexcept;
};
