#pragma once

#include <Structs/BattleGround.h>
#include <Structs/BattleRoad.h>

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
    const char* cpMod{};        // whose room the Beds are in, nullptr: the game's own

    [[nodiscard]] const char* Plugin() const noexcept { return cpMod ? cpMod : "Skyrim.esm"; }
    // The jail of a place of BattleRoad: the nine cities of the holds, and the four new cities. nullptr anywhere else
    [[nodiscard]] static const CaptiveGround* Of(size_t aPlace) noexcept;
    [[nodiscard]] static bool Has(size_t aPlace) noexcept { return Of(aPlace) != nullptr; }

    [[nodiscard]] static std::span<const CaptiveGround> All() noexcept;
};
