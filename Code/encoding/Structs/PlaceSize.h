#pragma once

#include <Structs/BattleGround.h>
#include <Structs/BattleRoad.h>
#include <Structs/CityGate.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>

/**
 * @brief How large a place counts on the world map, the territory map and the War Table, one answer for all three (31/12/2026):
 * whatever looks like a city and has a city's people is one. What the sides dare to attack is War::SizeOf, which this doesn't touch.
 */
enum class PlaceSize : uint8_t
{
    kSettlement, // villages, farms, mills
    kTown,       // large, with walls that take a ram
    kCity
};

// aPlace: a number on the map of BattleRoad
inline PlaceSize SizeOfPlace(size_t aPlace) noexcept
{
    // Built like a city and lived in like one, though the war takes them like a town
    static constexpr size_t kGrown[] = {57, 58, 61, 62, 64, 67, 73, 80, 114, 115, 116}; // Amol, Blackmoor, North Keep, Granite Hall, Vernim Wood, Lampstair, Emberward, Birchwater, Bromjunaar, Valdnhold, Stonecrest
    const auto cGates = CityGate::Of(aPlace);
    if (aPlace < BattleGround::All().size() || aPlace == BattleRoad::kSeat || std::find(std::begin(kGrown), std::end(kGrown), aPlace) != std::end(kGrown) || std::any_of(cGates.begin(), cGates.end(), [](const CityGate& acGate) { return acGate.IsCity; }))
        return PlaceSize::kCity;
    return CityGate::NeedsRam(aPlace) ? PlaceSize::kTown : PlaceSize::kSettlement;
}
