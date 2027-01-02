#pragma once
#include <Services/NavPath.h>
#include <Structs/WorldWays.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

/**
 * @brief A long walk over the roads and the land between them (WorldWays.h). The game only has the walkable surface of the land around the player, so somebody who has to go
 * further gets one stretch of the road after the other, and NavPath finds the steps to it.
 */
struct RoadWalk
{
    static constexpr float kNear = 6000.f;    // closer than this the walkable surface alone finds the way
    static constexpr float kAhead = 2500.f;   // so far along the road they're sent
    static constexpr float kOffRoad = 5000.f; // further from it than this: the way is looked for again
    static constexpr float kMovedOn = 3000.f; // the target went elsewhere

    std::vector<BattleRoad::Place> Way;
    size_t At{}; // the piece of it they're on: from this point to the next
    NavPath::Point To{};
    bool IsNoWay{}; // no road leads to To: not looked for again before the target moves on

    // Where to head now on the way to acTo. False: it's close, or no road leads there, and they go straight
    bool Aim(const NavPath::Point& acHere, const NavPath::Point& acTo, NavPath::Point& aOut) noexcept
    {
        if (NavPath::Flat(acHere, acTo) < kNear)
        {
            Way.clear();
            IsNoWay = false;
            return false;
        }
        if (IsNoWay && NavPath::Flat(To, acTo) <= kMovedOn)
            return false;
        bool isNew = Way.size() < 2 || NavPath::Flat(To, acTo) > kMovedOn;
        for (int tries = 0; tries < 2; ++tries, isNew = true)
        {
            if (isNew)
            {
                Way = LongWay({acHere.X, acHere.Y, acHere.Z}, {acTo.X, acTo.Y, acTo.Z});
                At = 0;
                To = acTo;
                IsNoWay = Way.size() < 2;
            }
            if (Way.size() < 2)
                return false;
            // The closest piece from where they were, a fair stretch on: one who was carried past a corner isn't sent back
            float best = 1e30f, part = 0.f, seen = 0.f;
            size_t on = At;
            for (size_t i = At; i + 1 < Way.size() && seen < 2.f * kOffRoad; ++i)
            {
                const float cX = Way[i + 1].X - Way[i].X, cY = Way[i + 1].Y - Way[i].Y, cSquare = cX * cX + cY * cY;
                const float cPart = cSquare > 0.f ? std::clamp(((acHere.X - Way[i].X) * cX + (acHere.Y - Way[i].Y) * cY) / cSquare, 0.f, 1.f) : 0.f;
                const float cOff = std::hypot(acHere.X - Way[i].X - cPart * cX, acHere.Y - Way[i].Y - cPart * cY);
                if (cOff < best)
                    best = cOff, part = cPart, on = i;
                seen += std::sqrt(cSquare);
            }
            if (best > kOffRoad && !isNew)
                continue;
            At = on;
            float left = kAhead;
            for (size_t i = on; i + 1 < Way.size(); ++i, part = 0.f)
            {
                const float cX = Way[i + 1].X - Way[i].X, cY = Way[i + 1].Y - Way[i].Y, cLength = std::hypot(cX, cY);
                if (const float cRest = cLength * (1.f - part); cRest < left)
                {
                    left -= cRest;
                    continue;
                }
                const float cAt = cLength > 0.f ? part + left / cLength : 1.f;
                aOut = {Way[i].X + cX * cAt, Way[i].Y + cY * cAt, Way[i].Z + (Way[i + 1].Z - Way[i].Z) * cAt};
                return true;
            }
            aOut = acTo;
            return true;
        }
        return false;
    }
};
