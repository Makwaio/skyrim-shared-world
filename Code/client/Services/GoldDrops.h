#pragma once

// Shared loot: the server can multiply the gold that bodies, chests, urns and coin purses get (Gameplay:uGoldDropMultiplier),
// since several players split it. Loot that was already generated keeps its amount.
namespace GoldDrops
{
void SetMultiplier(uint32_t aMultiplier) noexcept;
}
