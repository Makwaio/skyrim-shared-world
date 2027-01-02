#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <vector>

// 1/1/2027: "at most 8 per target but the issue was that they couldn't be too close to each other ... military units to keep a bit of
// a border around them that they avoid entering from allies even to attack", after the test of 50 against 50: "the enemies aren't all
// crumpled into a ball clipping into allies and enemies", and "i want everyone to be fighting, not troops sitting back with swords walking
// and not knowing what to do. they should move around their own allies to get to an enemy they can hit".
//
// Two things, and nothing of them touches a blow or a number of anybody: who goes for whom (Targets), and that no body stands inside
// another one (Apart). The test showed that asking the game to keep a distance does nothing in a fight, so the bodies are pushed
struct MeleeTurns
{
    static constexpr size_t kAtOnce = 8;             // at most so many go for one and the same while there's somebody else
    static constexpr float kAllies = 72.f;           // middle to middle, about 1 meter
    static constexpr float kFoes = 70.f;             // close enough for every weapon, and not into one another
    static constexpr float kAtHim = 170.f;           // within this they're fighting the one they're out for
    static constexpr float kInTheWay = 105.f;        // an ally this close in front is walked around
    static constexpr float kAround = 14.f;           // so much to the side each time then
    static constexpr float kMostPush = 32.f;         // and so much at the most, ten times a second: faster than they walk in a fight
    static constexpr float kLooksFar = 3000.f;       // somebody with nobody to fight looks so far
    static constexpr float kLooksFor = 1200.f;       // and for a change of enemy so far
    static constexpr float kCrowd = 250.f;           // each who is on an enemy already makes him look so much further away
    static constexpr float kBehindThem = 175.f;      // where whoever is the ninth on one stays, right behind the eight
    static constexpr float kAsHigh = 200.f;          // higher or lower than this is out of reach
    static constexpr size_t kSwitchesAtOnce = 6;
    static constexpr size_t kOffAtOnce = 12; // one too many on somebody is put right faster: the game keeps pulling them back to him
    static constexpr size_t kAsked = 12; // of the likely ones, whether they're in sight

    struct Fighter // fights close up
    {
        uint32_t Id{};
        float X{}, Y{}, Z{};
        uint32_t Target{};  // 0: nobody
        bool IsMine{};      // this game runs them, so this game may tell them
        bool MayEngage{};   // has nobody and should: a soldier of a battle, or any who's in it
        bool MaySwitch{};   // not moved to somebody else a moment ago
        bool MayLeave{};    // one too many on somebody: may go again sooner
        bool IsBlocked{};   // hasn't got any closer for a while
        bool Stays{};       // holds the place: never sent for one they can't see, who is most likely on the other side of a wall
    };
    struct Foe // whoever can be fought
    {
        uint32_t Id{};
        float X{}, Y{}, Z{};
    };
    struct Order
    {
        uint32_t Id{};
        uint32_t Target{}; // go for this one
    };

    // acFoes: everybody who is there. acIsFoe(who, whom): an enemy. acMayBeHad(who, whom): not one to be left alone. acInSight(who, whom),
    // asked only for the likely ones, best first
    [[nodiscard]] static std::vector<Order> Targets(const std::vector<Fighter>& acFighters, const std::vector<Foe>& acFoes, const std::function<bool(uint32_t, uint32_t)>& acIsFoe,
                                                    const std::function<bool(uint32_t, uint32_t)>& acMayBeHad, const std::function<bool(uint32_t, uint32_t)>& acInSight) noexcept
    {
        std::map<uint32_t, const Foe*> foes;
        for (const Foe& foe : acFoes)
            foes[foe.Id] = &foe;
        const auto cAway = [](const Fighter& acWho, const Foe& acFoe) { return std::hypot(acWho.X - acFoe.X, acWho.Y - acFoe.Y); };

        std::map<uint32_t, size_t> on;
        std::vector<std::pair<float, const Fighter*>> line; // the closest to their own enemy keep him
        for (const Fighter& who : acFighters)
        {
            const auto it = foes.find(who.Target);
            if (it != foes.end())
            {
                ++on[who.Target];
                line.emplace_back(cAway(who, *it->second), &who);
            }
        }
        std::sort(line.begin(), line.end(), [](const auto& acA, const auto& acB) { return acA.first != acB.first ? acA.first < acB.first : acA.second->Id < acB.second->Id; });

        std::vector<Order> orders;
        // The nearest enemy that has room, where a crowded one counts as further off
        const auto cPick = [&](const Fighter& acWho, float aReach, size_t aMostOn, bool aMustSee) -> uint32_t {
            std::vector<std::pair<float, uint32_t>> likely;
            for (const Foe& foe : acFoes)
            {
                const float cIs = cAway(acWho, foe);
                const size_t cThere = on.count(foe.Id) ? on.at(foe.Id) : 0;
                if (foe.Id != acWho.Id && foe.Id != acWho.Target && cIs < aReach && cThere <= aMostOn && std::abs(foe.Z - acWho.Z) < kAsHigh && acIsFoe(acWho.Id, foe.Id))
                    likely.emplace_back(cIs + kCrowd * static_cast<float>(cThere), foe.Id);
            }
            std::sort(likely.begin(), likely.end());
            for (size_t i = 0; i < likely.size() && i < kAsked; ++i)
            {
                if (acMayBeHad(acWho.Id, likely[i].second) && (!aMustSee || acInSight(acWho.Id, likely[i].second)))
                    return likely[i].second;
            }
            return 0;
        };
        // Somebody with room: one in sight, or else one close by who is behind something or somebody. Never a full one for that
        // (test of 1/1 21:00: 25 on one, who was the only one they could see)
        const auto cRoom = [&](const Fighter& acWho, float aReach) -> uint32_t {
            if (const uint32_t cSeen = cPick(acWho, aReach, kAtOnce - 1, true))
                return cSeen;
            return acWho.Stays ? 0 : cPick(acWho, std::min(aReach, kLooksFor), kAtOnce - 1, false);
        };
        // Everybody is full: the one with the fewest on them, so that it stays even. aUnder: only with fewer than this
        const auto cLeast = [&](const Fighter& acWho, size_t aUnder) -> uint32_t {
            std::vector<std::pair<std::pair<size_t, float>, uint32_t>> likely;
            for (const Foe& foe : acFoes)
            {
                const float cIs = cAway(acWho, foe);
                const size_t cThere = on.count(foe.Id) ? on.at(foe.Id) : 0;
                if (foe.Id != acWho.Id && foe.Id != acWho.Target && cIs < kLooksFar && cThere < aUnder && std::abs(foe.Z - acWho.Z) < kAsHigh && acIsFoe(acWho.Id, foe.Id))
                    likely.push_back({{cThere, cIs}, foe.Id});
            }
            std::sort(likely.begin(), likely.end());
            for (const auto& [_, id] : likely)
            {
                if (acMayBeHad(acWho.Id, id) && (!acWho.Stays || acInSight(acWho.Id, id)))
                    return id;
            }
            return 0;
        };
        const auto cSend = [&](const Fighter& acWho, uint32_t aTarget) {
            if (on.count(acWho.Target))
                --on[acWho.Target];
            ++on[aTarget];
            orders.push_back({acWho.Id, aTarget});
        };

        // Nobody stands about: whoever has no enemy gets one, a full one only if all of them are
        for (const Fighter& who : acFighters)
        {
            if (orders.size() >= kSwitchesAtOnce)
                return orders;
            if (foes.count(who.Target) || !who.IsMine || !who.MayEngage)
                continue;
            uint32_t cTarget = cRoom(who, kLooksFar);
            if (!cTarget)
                cTarget = cLeast(who, SIZE_MAX);
            if (cTarget)
                cSend(who, cTarget);
        }
        // One too many on somebody: the furthest of them takes another. Where all are full, one with clearly fewer. Without that they stay
        // and find a way round to this one
        std::map<uint32_t, size_t> kept;
        for (const auto& [away, pWho] : line)
        {
            if (++kept[pWho->Target] <= kAtOnce || on[pWho->Target] <= kAtOnce || !pWho->IsMine || !pWho->MayLeave || orders.size() >= kOffAtOnce)
                continue;
            uint32_t cTarget = cRoom(*pWho, kLooksFar);
            if (!cTarget)
                cTarget = cLeast(*pWho, on[pWho->Target] - 2);
            if (cTarget)
                cSend(*pWho, cTarget);
        }
        // Held up on the way: somebody nearer, if there is one
        for (const auto& [away, pWho] : line)
        {
            if (!pWho->IsBlocked || !pWho->IsMine || !pWho->MaySwitch || away <= kAtHim || orders.size() >= kSwitchesAtOnce || std::any_of(orders.begin(), orders.end(), [&](const Order& acOne) { return acOne.Id == pWho->Id; }))
                continue;
            if (const uint32_t cTarget = cPick(*pWho, std::min(away - 100.f, kLooksFor), kAtOnce - 1, true))
                cSend(*pWho, cTarget);
        }
        // And spread over who is there, both players too: from one with many on them to one with few. Nobody who is at blows already
        for (auto it = line.rbegin(); it != line.rend() && orders.size() < kSwitchesAtOnce; ++it)
        {
            const Fighter& who = *it->second;
            const size_t cHere = on[who.Target];
            if (cHere <= 4 || it->first <= kAtHim || !who.IsMine || !who.MaySwitch || std::any_of(orders.begin(), orders.end(), [&](const Order& acOne) { return acOne.Id == who.Id; }))
                continue;
            if (const uint32_t cTarget = cPick(who, kLooksFor, std::min(cHere - 3, kAtOnce - 1), true))
            {
                cSend(who, cTarget);
                break; // one at a time
            }
        }
        return orders;
    }

    // Somebody who can't get at anyone stands still (1/1: "since they cannot reach their enemies they should be standing still").
    // Whatever moves them to and fro (the game's own way-finding against a wall, a push, a new enemy every moment), it shows the same way:
    // their enemy is out of reach and they don't get away from the spot
    static constexpr float kOutOfReach = 260.f, kGetsSomewhere = 200.f, kNearer = 150.f;
    static constexpr double kTriesFor = 4., kTriesAgain = 45.; // seconds
    static constexpr float kNobody = 1e6f;                     // the distance to an enemy there is none of at the moment
    struct Stand
    {
        bool IsNew{true}, IsStill{};
        float X{}, Y{}; // where they were when they last got somewhere
        float Away{};   // how far their enemy was when they were held
        double Since{};
    };
    // Asked over and over. away: to their enemy. aIsFoeClose: any enemy within reach
    [[nodiscard]] static bool IsHeld(Stand& aStand, double aNow, float aX, float aY, float aAway, bool aIsFoeClose) noexcept
    {
        const auto cAnew = [&] {
            aStand.IsNew = aStand.IsStill = false;
            aStand.X = aX, aStand.Y = aY, aStand.Since = aNow;
            return false;
        };
        if (aStand.IsNew || aIsFoeClose || aAway <= kOutOfReach)
            return cAnew();
        if (aStand.IsStill && aStand.Away >= kNobody)
            aStand.Away = aAway; // the first enemy they get while they stand
        if (aStand.IsStill) // until their enemy comes nearer, and now and then another try: a gate may be down by now
            return aAway < aStand.Away - kNearer || aNow - aStand.Since > kTriesAgain ? cAnew() : true;
        if (std::hypot(aX - aStand.X, aY - aStand.Y) > kGetsSomewhere)
            return cAnew();
        if (aNow - aStand.Since < kTriesFor)
            return false;
        aStand.IsStill = true, aStand.Away = aAway, aStand.Since = aNow;
        return true;
    }

    struct Body // anybody in the fight, and the players
    {
        uint32_t Id{};
        float X{}, Y{}, Z{};
        bool IsMoved{};    // this game runs them and may push them
        bool HasTarget{};  // and on the way to, or at, somebody
        float ToX{}, ToY{};
        uint32_t Target{};
    };
    struct Push
    {
        uint32_t Id{};
        float X{}, Y{};
    };

    // Which way each one is to be moved now. acAllies(a, b): the two are on one side
    [[nodiscard]] static std::vector<Push> Apart(const std::vector<Body>& acBodies, const std::function<bool(uint32_t, uint32_t)>& acAllies) noexcept
    {
        std::vector<Push> pushes(acBodies.size());
        std::vector<bool> isInTheWay(acBodies.size());
        std::vector<std::pair<float, float>> at; // where each one will be
        for (const Body& who : acBodies)
            at.emplace_back(who.X, who.Y);
        // At most eight are right at one: whoever is more than that stays a row behind, and steps in when there's room
        std::map<uint32_t, std::vector<std::pair<float, size_t>>> at1;
        for (size_t i = 0; i < acBodies.size(); ++i)
        {
            const Body& who = acBodies[i];
            if (!who.HasTarget || !who.Target)
                continue;
            if (const float cIs = std::hypot(who.X - who.ToX, who.Y - who.ToY); cIs < kBehindThem + 30.f)
                at1[who.Target].emplace_back(cIs, i);
        }
        for (auto& [_, men] : at1)
        {
            std::sort(men.begin(), men.end());
            for (size_t n = kAtOnce; n < men.size(); ++n)
            {
                const auto [cIs, i] = men[n];
                const Body& who = acBodies[i];
                if (!who.IsMoved || cIs >= kBehindThem)
                    continue;
                const float cAway = static_cast<float>(who.Id % 628) / 100.f;
                const float cWayX = cIs > 1.f ? (who.X - who.ToX) / cIs : std::sin(cAway), cWayY = cIs > 1.f ? (who.Y - who.ToY) / cIs : std::cos(cAway);
                pushes[i].X += cWayX * (kBehindThem - cIs), pushes[i].Y += cWayY * (kBehindThem - cIs);
                at[i].first += cWayX * (kBehindThem - cIs), at[i].second += cWayY * (kBehindThem - cIs);
            }
        }
        // A few times over: in a crowd whoever is moved out of one ally moves into the next
        for (int turn = 0; turn < 4; ++turn)
        for (size_t i = 0; i < acBodies.size(); ++i)
        {
            for (size_t j = i + 1; j < acBodies.size(); ++j)
            {
                const Body &one = acBodies[i], &other = acBodies[j];
                const float cX = at[i].first - at[j].first, cY = at[i].second - at[j].second;
                if (std::abs(cX) >= kInTheWay || std::abs(cY) >= kInTheWay || std::abs(one.Z - other.Z) >= 100.f || (!one.IsMoved && !other.IsMoved))
                    continue;
                const float cIs = std::hypot(cX, cY);
                if (cIs >= kInTheWay)
                    continue;
                const bool cAre = acAllies(one.Id, other.Id);
                // An ally right in front of somebody who isn't at their enemy yet: they go round
                if (cAre && !turn)
                {
                    const auto cIsBehindThem = [&](const Body& acWho, const Body& acAlly) {
                        if (!acWho.HasTarget || std::hypot(acWho.ToX - acWho.X, acWho.ToY - acWho.Y) <= kAtHim)
                            return false;
                        const float cTurn = std::remainder(std::atan2(acAlly.X - acWho.X, acAlly.Y - acWho.Y) - std::atan2(acWho.ToX - acWho.X, acWho.ToY - acWho.Y), 6.2831853f);
                        return std::abs(cTurn) < 0.8f;
                    };
                    isInTheWay[i] = isInTheWay[i] || cIsBehindThem(one, other);
                    isInTheWay[j] = isInTheWay[j] || cIsBehindThem(other, one);
                }
                const float cLeast = cAre ? kAllies : kFoes;
                if (cIs >= cLeast - 3.f)
                    continue;
                // Right on top of each other: any direction, the same one every time
                const float cAt = static_cast<float>((one.Id * 31 + other.Id) % 628) / 100.f;
                const float cWayX = cIs > 1.f ? cX / cIs : std::sin(cAt), cWayY = cIs > 1.f ? cY / cIs : std::cos(cAt);
                const float cOver = (cLeast - cIs) * (one.IsMoved && other.IsMoved ? 0.6f : 1.f);
                if (one.IsMoved)
                    pushes[i].X += cWayX * cOver, pushes[i].Y += cWayY * cOver, at[i].first += cWayX * cOver, at[i].second += cWayY * cOver;
                if (other.IsMoved)
                    pushes[j].X -= cWayX * cOver, pushes[j].Y -= cWayY * cOver, at[j].first -= cWayX * cOver, at[j].second -= cWayY * cOver;
            }
        }

        std::vector<Push> result;
        for (size_t i = 0; i < acBodies.size(); ++i)
        {
            const Body& who = acBodies[i];
            if (!who.IsMoved)
                continue;
            float x = pushes[i].X, y = pushes[i].Y;
            if (who.HasTarget)
            {
                const float cToX = who.ToX - who.X, cToY = who.ToY - who.Y, cLong = std::max(1.f, std::hypot(cToX, cToY));
                const float cAheadX = cToX / cLong, cAheadY = cToY / cLong;
                const float cBack = -(x * cAheadX + y * cAheadY);
                float side = x * cAheadY - y * cAheadX; // to their right
                // Pushed straight back they'd only walk into the same spot again: half of it goes to the side
                if (cBack > std::abs(side))
                {
                    const float cRight = side > 0.5f ? 1.f : side < -0.5f ? -1.f : (who.Id % 2 ? 1.f : -1.f);
                    x += cBack * 0.5f * cAheadX + cRight * cBack * 0.5f * cAheadY;
                    y += cBack * 0.5f * cAheadY - cRight * cBack * 0.5f * cAheadX;
                }
                if (isInTheWay[i])
                {
                    // To the side with fewer people on it
                    int right = 0, left = 0;
                    for (const Body& other : acBodies)
                    {
                        const float cX = other.X - who.X, cY = other.Y - who.Y;
                        if (&other == &who || std::abs(cX) > 160.f || std::abs(cY) > 160.f || cX * cAheadX + cY * cAheadY < 0.f)
                            continue;
                        (cX * cAheadY - cY * cAheadX > 0.f ? right : left)++;
                    }
                    // Always the same side unless the other is clearly emptier, or they step to and fro as the count changes
                    const float cRight = right + 2 < left ? 1.f : left + 2 < right ? -1.f : (who.Id % 2 ? 1.f : -1.f);
                    x += cRight * kAround * cAheadY;
                    y -= cRight * kAround * cAheadX;
                }
            }
            const float cFar = std::hypot(x, y);
            if (cFar < 3.f)
                continue;
            if (cFar > kMostPush)
                x *= kMostPush / cFar, y *= kMostPush / cFar;
            result.push_back({who.Id, x, y});
        }
        return result;
    }
};
