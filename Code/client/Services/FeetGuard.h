#pragma once

// Nobody glides over the ground in a pose that stands still, and nobody walks on the spot. Only how it looks in this game:
// where people are stays as it was
namespace FeetGuard
{
// Once in every frame, after the others' people were moved. Main thread
void Update() noexcept;
// Only measures as well: before HitFeel::Draw
void Before() noexcept;
// Right before a picture is drawn, after HitFeel::Draw. Only measures, for tests
void Drawn() noexcept;
// For tests: 0 off, 1 on, 2 on and every case and the sums in the log, 3 off and the sums in the log
void Set(int aHow) noexcept;
} // namespace FeetGuard
