#pragma once

#include <cmath>
#include <istream>
#include <sstream>
#include <string>

/**
 * @brief Sitting on a cart, and getting up onto it. Nothing of the game in here, so it can be tried on its own.
 *
 * cartseats.txt beside the client's program changes it without a build, a line each, # starts a note:
 *   seat <0 to 5> <right> <ahead> <up> <degrees>          the same numbers as @cartseat
 *   hop <seconds> <height> [<event to start> <event to end>]   0 seconds: they're put there as before
 */
namespace CartSeats
{
constexpr int kPlaces = 6;

struct Hop
{
    float Seconds{0.9f};
    float Height{70.f};
    std::string Start{"JumpStandingStart"};
    std::string End{"JumpLand"};
};

// Lines that make no sense are skipped. TPlace: Right, Ahead, Up in the game's units, Turn in radians
template <class TPlace> inline void Read(std::istream& aIn, TPlace (&aPlaces)[kPlaces], Hop& aHop)
{
    std::string line;
    while (std::getline(aIn, line))
    {
        std::istringstream words(line.substr(0, line.find('#')));
        std::string what;
        if (!(words >> what))
            continue;
        if (what == "seat")
        {
            int seat = -1;
            float right{}, ahead{}, up{}, degrees{};
            if (words >> seat >> right >> ahead >> up >> degrees && seat >= 0 && seat < kPlaces && std::abs(right) < 500.f && std::abs(ahead) < 500.f && std::abs(up) < 500.f)
                aPlaces[seat] = {right, ahead, up, degrees * 3.14159265f / 180.f};
        }
        else if (what == "hop")
        {
            float seconds{}, height{};
            if (!(words >> seconds >> height) || seconds < 0.f || seconds > 5.f || std::abs(height) > 300.f)
                continue;
            aHop.Seconds = seconds;
            aHop.Height = height;
            std::string start, end;
            if (words >> start >> end)
            {
                aHop.Start = start;
                aHop.End = end;
            }
        }
    }
}

// Only who walked up to it gets on. Whoever already sits there (seen late, back from a save) doesn't jump on the spot
inline bool Hops(const Hop& acHop, float aAlong, float aHigher) noexcept
{
    return acHop.Seconds > 0.f && aAlong > 60.f && aAlong < 600.f && std::abs(aHigher) < 200.f;
}

// aShare from 0 (where they stand) to 1 (on the seat): how far along, and how high above the straight line
inline float Along(float aShare) noexcept
{
    return aShare <= 0.f ? 0.f : aShare >= 1.f ? 1.f : aShare * aShare * (3.f - 2.f * aShare);
}

inline float Lift(float aShare, float aHeight) noexcept
{
    return aShare <= 0.f || aShare >= 1.f ? 0.f : 4.f * aHeight * aShare * (1.f - aShare);
}
} // namespace CartSeats
