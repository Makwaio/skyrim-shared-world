#pragma once

#include <Structs/BattleGround.h>

#include <cstdint>
#include <span>

/**
 * @brief Where the captives of a city work by day, and where they're locked in. In the order of BattleGround::All, all forms are of Skyrim.esm.
 */
struct CaptiveGround
{
    struct Spot
    {
        uint32_t CellId{}; // of a room or a mine, 0 is outside in Tamriel
        BattleGround::Point At;
        uint16_t Turn{}; // degrees
    };

    const char* cpJail{};       // what people call it
    std::span<const Spot> Work; // for whoever is above that there's nothing to do outside
    std::span<const Spot> Beds; // the others sleep next to them

    [[nodiscard]] static std::span<const CaptiveGround> All() noexcept;
};
