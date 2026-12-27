#pragma once

#include <filesystem>
#include <string>

// What CrashHandler wrote down, made small enough to go to the server: where the game crashed, what was on the stack and
// the mod's last log lines. No memory contents, folder names or chat.
namespace CrashReport
{
// The mod's last lines before the game stood still the last time
[[nodiscard]] std::string LogBeforeHang() noexcept;
// The newest crash dump next to the game, or an empty path
[[nodiscard]] std::filesystem::path FindDump() noexcept;
// Takes a while on a big dump, so not on the game's own threads
[[nodiscard]] std::string Summarize(const std::filesystem::path& acDump) noexcept;
}
