#pragma once

#include <cstdint>
#include <span>

/**
 * @brief A point of a city or a village that can be captured: whose flag flies there, and whose goes up.
 *
 * It takes four of one side, and more of them than the others have there: one more needs five minutes, each further one makes it a fifth
 * faster, and it never takes less than a minute. As many on both sides and nothing moves (31/12). Players and soldiers count the
 * same. Once a flag is up it stays there until somebody else has raised his.
 */
struct Flagpole
{
    struct Rules
    {
        double Alone{300.};  // seconds for one man
        double Each{0.2};    // and how much faster it goes with each more of them
        double Fastest{60.}; // seconds, however many there are
        double Drops{300.};  // seconds until one that nobody holds has come down from the top
        uint32_t Least{4};   // with fewer of them there it doesn't move
    };
    struct Crowd // of one side at the pole, with everybody who fights for the same side
    {
        uint8_t Side{};
        uint32_t Men{};
        uint32_t Least{}; // so many of these are enough, 0: as the rules say
    };

    static constexpr uint8_t kNobody = 255;

    uint8_t Side{kNobody}, Raises{kNobody};
    double Up{}; // from 0 to 1, how far the one that's raised

    // Whether another one flies there now
    bool Stand(const Rules& acRules, std::span<const Crowd> acCrowds, double aSeconds) noexcept;
    // Of a whole one in a second, with so many more than the others have
    [[nodiscard]] static double PaceOf(const Rules& acRules, uint32_t aMore) noexcept;
};
