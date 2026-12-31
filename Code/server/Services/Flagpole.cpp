#include "Flagpole.h"

#include <algorithm>
#include <utility>

double Flagpole::PaceOf(const Rules& acRules, uint32_t aMore) noexcept
{
    const double cAlone = std::max(acRules.Alone, 1.), cMost = std::max(cAlone / std::max(acRules.Fastest, 1.), 1.);
    return aMore ? std::min(1. + acRules.Each * (aMore - 1), cMost) / cAlone : 0.;
}

bool Flagpole::Stand(const Rules& acRules, std::span<const Crowd> acCrowds, double aSeconds) noexcept
{
    // The largest side against all others together
    Crowd first{kNobody, 0};
    uint32_t all = 0;
    for (const Crowd& crowd : acCrowds)
    {
        all += crowd.Men;
        if (crowd.Men > first.Men)
            first = crowd;
    }
    const uint32_t cOthers = all - first.Men;
    const auto cFalls = [&](double aBy) {
        Up = std::max(0., Up - aBy);
        if (Up <= 0.)
            Raises = kNobody;
    };
    if (!first.Men)
    {
        cFalls(aSeconds / std::max(acRules.Drops, 1.));
        return false;
    }
    if (first.Men < (first.Least ? first.Least : acRules.Least))
    {
        // Too few to raise one. But when there's nobody else, what others have done to their own comes to nothing
        if (first.Side == Side && !cOthers)
            cFalls(aSeconds / std::max(acRules.Drops, 1.));
        return false;
    }
    double done = PaceOf(acRules, first.Men > cOthers ? first.Men - cOthers : 0) * (Side == kNobody ? 2. : 1.) * aSeconds;
    if (Raises != kNobody && Raises != first.Side)
    {
        // What somebody else has done has to come down first
        const double cWas = Up;
        cFalls(done);
        done = Raises == kNobody ? done - cWas : 0.;
    }
    if (first.Side == Side || done <= 0.)
        return false;
    Raises = first.Side;
    Up += done;
    if (Up < 1.)
        return false;
    Side = std::exchange(Raises, kNobody);
    Up = 0.;
    return true;
}
