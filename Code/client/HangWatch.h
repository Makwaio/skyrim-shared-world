#pragma once

#include <string>

// A game that stands still leaves nothing behind: no crash, no dump, only a black screen (Whiterun's gate, 26/12). This looks
// on from a thread of its own and writes down where every thread is when the game hasn't moved for a while. The report goes to
// the server like a crash report, right away when the game gets going again, or else at the next login.
namespace HangWatch
{
void Start() noexcept;
// Every frame, from the main thread
void Tick() noexcept;
// The report of the last time it stood still, and forgets it. Empty when there is none.
[[nodiscard]] std::string TakeReport() noexcept;

// Buttons still held down and a locked pointer stay behind when a game goes away badly, and then nothing on the PC reacts
void LetGoOfInput() noexcept;
} // namespace HangWatch
