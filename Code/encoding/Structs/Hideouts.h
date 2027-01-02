#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

// The caves of the land where soldiers can hide (01/01/2027): "I should be able to check point anywhere on the map, including hiding my units
// in caves". Whoever is sent to one leaves the road there, has no body and is seen by nobody else until he is told to come out
struct Hideout
{
    static constexpr uint8_t kNone = 0xFF;
    static constexpr double kReach = 400.; // whoever points that close to one means it

    const char* cpName{};
    float X{}, Y{}, Z{}; // its way in

    [[nodiscard]] static std::span<const Hideout> All() noexcept;
    [[nodiscard]] static const Hideout* Get(uint8_t aNumber) noexcept { return aNumber < All().size() ? &All()[aNumber] : nullptr; }
    [[nodiscard]] static uint8_t At(double aX, double aY) noexcept
    {
        uint8_t best = kNone;
        double least = kReach;
        for (size_t i = 0; i < All().size(); ++i)
        {
            if (const double cAway = std::hypot(All()[i].X - aX, All()[i].Y - aY); cAway < least)
                least = cAway, best = static_cast<uint8_t>(i);
        }
        return best;
    }
};

inline constexpr Hideout kHideouts[] = {
#include "HideoutList.inl"
};
static_assert(std::size(kHideouts) < Hideout::kNone);

inline std::span<const Hideout> Hideout::All() noexcept
{
    return kHideouts;
}
