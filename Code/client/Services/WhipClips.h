#pragma once

// Animated Armoury's and SIGMA's whip moves without any script extender: while somebody holds a whip, the clips
// their body starts are taken from animations\TogetherWhip (the names are in the character files of the mod pack).
namespace WhipClips
{
void Update() noexcept; // once a frame, on the game's thread
}
