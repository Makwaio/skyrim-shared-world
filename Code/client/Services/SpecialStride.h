#pragma once

// The Armadyl godsword's special attack doesn't hold whoever goes forward: it carries them on, as fast as its feet allow
namespace SpecialStride
{
// The walking keys or the stick as they are now, right and ahead, -1 to 1. Any thread
void Keys(float aSide, float aAhead) noexcept;
// On any thread: it carries the player, the keys aren't the game's
[[nodiscard]] bool Takes() noexcept;
} // namespace SpecialStride
