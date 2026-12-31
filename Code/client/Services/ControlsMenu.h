#pragma once

// The mod's keys as rows of their own in Skyrim's Settings, Controls list (ModKeys)
namespace ControlsMenu
{
// Once a frame from anywhere: hooks the menus' input the first time it can
void Tick() noexcept;
// A row waits for its new key: nothing else of the mod takes keys then
[[nodiscard]] bool IsCapturing() noexcept;
} // namespace ControlsMenu
