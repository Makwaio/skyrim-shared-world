#pragma once

#include <Games/Skyrim/Interface/IMenu.h>

#include <optional>

/**
 * @brief Numbers of a menu's movie, read and written by their path. As far as we need it, from powerof3's CommonLibSSE (RE/G/GFxMovieView.h).
 * Only where the game itself is busy with that menu: in its PostDisplay, or on the main thread while nothing is drawn.
 */
namespace MovieView
{
template <class TReturn, class... TArgs> TReturn Ask(void* apMovie, size_t aSlot, TArgs... aArgs) noexcept
{
    using TFunction = TReturn (*)(void*, TArgs...);
    return reinterpret_cast<TFunction>((*static_cast<void***>(apMovie))[aSlot])(apMovie, aArgs...);
}

// A yes counts as 1
inline std::optional<double> Read(void* apMovie, const char* acpPath) noexcept
{
    GFxValue value{};
    if (!apMovie || !Ask<bool, GFxValue*, const char*>(apMovie, 0x11, &value, acpPath))
        return std::nullopt;
    if (value.GetType() == GFxValue::kNumber)
        return value.value.number;
    return value.GetType() == GFxValue::kBoolean ? std::optional(value.value.boolean ? 1. : 0.) : std::nullopt;
}

inline bool Write(void* apMovie, const char* acpPath, double aNumber) noexcept
{
    GFxValue value{};
    value.type = GFxValue::kNumber;
    value.value.number = aNumber;
    return apMovie && Ask<bool, const char*, const GFxValue*, uint32_t>(apMovie, 0x10, acpPath, &value, 0);
}

struct Point
{
    float X{}, Y{};
};
// Where a point of one of its clips is on the screen, in pixels
inline std::optional<Point> OnScreen(void* apMovie, const char* acpPath, Point aAt) noexcept
{
    // The game multiplies with the last one without looking whether there is one
    static constexpr float s_plain[2][3] = {{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}};
    Point there{};
    if (!apMovie || !Ask<bool, const char*, const Point*, Point*, const void*>(apMovie, 0x41, acpPath, &aAt, &there, &s_plain))
        return std::nullopt;
    return there;
}
} // namespace MovieView
