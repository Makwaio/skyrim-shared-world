#pragma once

#include "Flagpole.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <vector>

/**
 * @brief A battle that nobody is there to see, in steps of 20 seconds: how many fall, and whose flag goes up where.
 *
 * Only so many can reach somebody at the same time, so what makes it long is who comes later: the next wave, whoever steps out of the
 * barracks, and help. Everybody who fights for the same side is one force, two forces who aren't friends fight each other over the city
 * too. Whoever is stronger than each of the others gets to the next flag and raises his own, the one of the castle last. The numbers are
 * from npc-ideas-chatgpt/next/war-barracks.md.
 */
struct Struggle
{
    struct Rules
    {
        bool IsOn{};                                  // off: how it ends is decided when it begins
        double Fells{0.065};                          // of the others in a minute, everybody who can reach somebody
        double Wide{110.}, Stands{85.};               // so many attackers of a city and so many others can at the same time
        std::array<double, 4> Walls{1.15, 1., 0.9, 1.1}; // for how many attackers a defender counts: at the gate, after one, after two flags, in the castle
        double Push{1.05};                            // so much stronger they have to be to get to the next flag
        uint32_t Hands{12};                           // soldiers of one side who stand there, the others fight around it
        double Breaks{0.22};                          // of everybody who came: with fewer they go home
        uint32_t Fewest{5};
        double GetsAway{0.7};                         // of those who are left then
        double Soon{480.};                            // unless somebody comes to help within so many seconds
        double Quiet{1200.};                          // seconds until the next army may come
        double Arms{0.5};                             // gold for the arms of everybody who fell, for the winner
        double Luck{0.16};
        Flagpole::Rules Flags;
    };

    struct Force
    {
        uint8_t Side{};    // that gets the city
        uint32_t Men{};
        double Strength{1.}; // of one
        bool IsHome{};
    };

    static constexpr double kStep = 20.;

    double Due{};
    std::map<uint8_t, double> Luck, Owes; // by side

    // One step: how many fall of each. The flags are those of the place, the castle's last, none in the open
    [[nodiscard]] std::vector<uint32_t> Step(const Rules& acRules, std::span<const Force> acForces, std::span<Flagpole> aFlags, std::mt19937& aRandom) noexcept;
    // With so many left of those who came it's over for them
    [[nodiscard]] static bool IsBroken(const Rules& acRules, uint32_t aLeft, uint32_t aCame) noexcept;
    // Where that side goes next: the first flag that isn't theirs, or that somebody is about to take from them. The castle's only when
    // they have all the others
    [[nodiscard]] static std::optional<size_t> NextFlag(uint8_t aSide, std::span<const Flagpole> acFlags) noexcept;
    // Whoever's flag flies everywhere
    [[nodiscard]] static std::optional<uint8_t> OwnerOf(std::span<const Flagpole> acFlags) noexcept;
};
