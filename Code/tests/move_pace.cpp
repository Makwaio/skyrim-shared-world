#include <catch2/catch.hpp>

#include "../client/Systems/MovePace.h"

#include <algorithm>
#include <map>

namespace
{
struct Crowd
{
    uint32_t Close = 0, Fighting = 0, Calm = 0;
};

struct Sent
{
    float Average = 0.f;    // characters in a snapshot
    uint32_t Most = 0;      // in one of them
    uint32_t LongestGap = 0; // snapshots between two of the same character
};

Sent Send(MovePace& aPace, const Crowd& acCrowd, const uint32_t aSnapshots)
{
    Sent result;
    std::map<uint32_t, uint32_t> last;
    uint32_t all = 0;
    for (uint32_t i = 0; i < aSnapshots; ++i)
    {
        uint32_t now = 0, id = 0;
        const auto cAsk = [&](const MovePace::Kind aKind, const uint32_t aCount)
        {
            for (uint32_t k = 0; k < aCount; ++k)
            {
                const uint32_t cId = id++;
                if (!aPace.IsDue(aKind, cId))
                    continue;
                ++now;
                if (last.count(cId))
                    result.LongestGap = std::max(result.LongestGap, i - last[cId]);
                last[cId] = i;
            }
        };
        cAsk(MovePace::kAlways, 1);
        cAsk(MovePace::kClose, acCrowd.Close);
        cAsk(MovePace::kFighting, acCrowd.Fighting);
        cAsk(MovePace::kCalm, acCrowd.Calm);
        aPace.Next();
        all += now;
        result.Most = std::max(result.Most, now);
    }
    result.Average = static_cast<float>(all) / static_cast<float>(aSnapshots);
    return result;
}
} // namespace

TEST_CASE("A few characters are sent as often as ever", "[move_pace]")
{
    MovePace pace;
    const Sent cSent = Send(pace, {5, 10, 30}, 300);
    REQUIRE(pace.GetStep() == 0);
    REQUIRE(cSent.Average == Approx(1 + 5 + 10 + 30 / 3.f).epsilon(0.02));
}

TEST_CASE("A crowd fits through the line", "[move_pace]")
{
    for (const Crowd& crowd : {Crowd{0, 60, 0}, Crowd{20, 40, 0}, Crowd{10, 50, 60}, Crowd{16, 104, 0}, Crowd{0, 120, 10}, Crowd{30, 90, 10}})
    {
        MovePace pace;
        Send(pace, crowd, 10); // the first snapshot doesn't know yet
        const Sent cSent = Send(pace, crowd, 300);
        REQUIRE(cSent.Average <= MovePace::kRoom);
        REQUIRE(cSent.Most <= MovePace::kRoom * 1.3f); // evenly, not everybody at once
        REQUIRE(cSent.LongestGap * 30 <= 210);        // or playback can't move them evenly
    }
}

TEST_CASE("Whoever fights next to another player goes first", "[move_pace]")
{
    MovePace pace;
    Send(pace, {10, 50, 0}, 10);
    REQUIRE(MovePace::kGaps[pace.GetStep()][MovePace::kClose] < MovePace::kGaps[pace.GetStep()][MovePace::kFighting]);
}

TEST_CASE("The pace doesn't go back and forth with the crowd", "[move_pace]")
{
    MovePace pace;
    Send(pace, {0, 60, 0}, 10);
    const size_t cStep = pace.GetStep();
    REQUIRE(cStep > 0);
    Send(pace, {0, 20, 0}, MovePace::kSteady / 2);
    REQUIRE(pace.GetStep() == cStep);
    Send(pace, {0, 60, 0}, 1);
    Send(pace, {0, 20, 0}, MovePace::kSteady - 1);
    REQUIRE(pace.GetStep() == cStep);
    Send(pace, {0, 20, 0}, 2);
    REQUIRE(pace.GetStep() == 0);
}
