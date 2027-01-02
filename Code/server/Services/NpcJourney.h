#pragma once
#include <Structs/WorldWays.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

/**
 * @brief One person on a long way that somebody sent them on. While a game has them loaded it walks them (RoadWalk). While none has,
 * they're only a spot that moves along the road here, as armies do, and whoever comes by finds them there.
 *
 * Knows nothing of the server: it's told what is seen, and says what has to be done.
 */
struct NpcJourney
{
    using Place = BattleRoad::Place;

    static constexpr double kPace = 110.;       // units a second on the road, as an army walks
    static constexpr float kThere = 500.f;      // arrived
    static constexpr float kSamePlace = 3000.f; // a game that has them this close to the spot has them on the road
    static constexpr double kStands = 60.;      // watched and not moving so long: they've stopped for good (waits, stuck, busy)
    static constexpr double kWasWalking = 10.;  // gone from sight this soon after a step: they were on their way
    static constexpr double kSettles = 3.;      // after they appear again, before their game gets the order
    static constexpr double kAskAgain = 30.;    // a game is told where they are not more often than this
    static constexpr double kStaysThere = 1800.; // after arriving unseen
    static constexpr double kLongest = 4. * 3600.;

    enum class Act
    {
        kNothing,
        kPut,  // move them to Spot(), in the game of Who (0: every game)
        kWalk, // give the game of Who the order again
        kDone, // forget the journey
    };
    struct Do
    {
        Act What{Act::kNothing};
        uint32_t Who{};
    };
    struct Seen
    {
        bool IsLoaded{}; // some game has them
        bool IsGone{};   // dead, or they follow somebody now
        bool IsElsewhere{}; // loaded indoors or somewhere off Skyrim's map
        uint32_t OwnerId{};
        Place At{};
    };

    std::string Steps; // what is left of the order, "go:@x,y,z|wait:30"
    Place To{};
    Place Last{};      // where they were seen or are by now

    // aTold: the games that got the order with the talk it came from
    void Start(double aNow, const std::string& acSteps, const Place& acTo, const Place& acFrom, std::set<uint32_t> aTold) noexcept
    {
        Steps = acSteps;
        To = acTo;
        Last = acFrom;
        m_told = std::move(aTold);
        m_since = m_moved = aNow;
        m_resume = 0.;
        m_is = Is::kSeen;
        m_way.clear();
    }

    // Where they are on the road while nobody has them
    [[nodiscard]] Place Spot() const noexcept { return Last; }
    [[nodiscard]] bool IsUnseen() const noexcept { return m_is != Is::kSeen; }

    // aNear: the games that have the spot loaded. aPasses: seconds the world has gone on since last time, 0 while nobody is in it
    [[nodiscard]] Do Step(double aNow, double aPasses, const Seen& acSeen, const std::set<uint32_t>& acNear) noexcept
    {
        if (acSeen.IsGone || aNow - m_since > kLongest)
            return {Act::kDone};
        if (m_is == Is::kSeen)
            return acSeen.IsLoaded ? Watch(aNow, acSeen) : Leave(aNow, aPasses);

        if (m_is == Is::kWalking)
        {
            Walk(kPace * aPasses);
            if (m_along >= m_length)
            {
                m_is = Is::kArrived;
                m_arrived = aNow;
            }
        }
        else if (aNow - m_arrived > kStaysThere)
            return {Act::kDone};

        if (acSeen.IsLoaded)
        {
            if (!acSeen.IsElsewhere && Flat(acSeen.At, Last) < kSamePlace)
            {
                if (m_is == Is::kArrived)
                    return {Act::kDone};
                // Somebody came by: from here their game walks them
                m_is = Is::kSeen;
                m_told.clear();
                m_moved = aNow;
                m_resume = aNow + kSettles;
                Last = acSeen.At;
                return {};
            }
            return Put(aNow, 0); // loaded where they used to be: they aren't there any more
        }
        return acNear.empty() ? Do{} : Put(aNow, *acNear.begin());
    }

private:
    enum class Is
    {
        kSeen,
        kWalking, // unseen
        kArrived, // unseen, at the end
    };

    static float Flat(const Place& acOne, const Place& acOther) noexcept { return std::hypot(acOne.X - acOther.X, acOne.Y - acOther.Y); }

    Do Watch(double aNow, const Seen& acSeen) noexcept
    {
        if (Flat(acSeen.At, Last) > 60.f)
        {
            m_moved = aNow;
            Last = acSeen.At;
        }
        if (acSeen.IsElsewhere || Flat(acSeen.At, To) < kThere || aNow - m_moved > kStands) // went indoors: that's where this ends
            return {Act::kDone};
        // Another game runs them now and hasn't heard of it. Not when they stand still: somebody may have stopped them
        if (acSeen.OwnerId && !m_told.count(acSeen.OwnerId) && aNow >= m_resume && aNow - m_moved < kWasWalking)
        {
            m_told.insert(acSeen.OwnerId);
            m_moved = aNow;
            return {Act::kWalk, acSeen.OwnerId};
        }
        return {};
    }

    Do Leave(double aNow, double aPasses) noexcept
    {
        if (aNow - m_moved > kWasWalking + aPasses)
            return {Act::kDone};
        m_way = LongWay(Last, To);
        if (m_way.size() < 2)
            return {Act::kDone};
        m_along = m_length = 0.;
        for (size_t i = 1; i < m_way.size(); ++i)
            m_length += Flat(m_way[i - 1], m_way[i]);
        m_is = Is::kWalking;
        m_put.clear();
        return {};
    }

    void Walk(double aFar) noexcept
    {
        m_along = std::min(m_along + aFar, m_length);
        double left = m_along;
        for (size_t i = 1; i < m_way.size(); ++i)
        {
            const double cPiece = Flat(m_way[i - 1], m_way[i]);
            if (left <= cPiece || i + 1 == m_way.size())
            {
                const float cPart = cPiece > 0. ? static_cast<float>(std::min(left / cPiece, 1.)) : 1.f;
                const Place &cA = m_way[i - 1], &cB = m_way[i];
                Last = {cA.X + (cB.X - cA.X) * cPart, cA.Y + (cB.Y - cA.Y) * cPart, cA.Z + (cB.Z - cA.Z) * cPart};
                return;
            }
            left -= cPiece;
        }
    }

    Do Put(double aNow, uint32_t aWho) noexcept
    {
        for (const auto& [who, when] : m_put)
        {
            if (who == aWho && aNow - when < kAskAgain)
                return {};
        }
        std::erase_if(m_put, [&](const auto& acOne) { return acOne.first == aWho; });
        m_put.emplace_back(aWho, aNow);
        return {Act::kPut, aWho};
    }

    Is m_is{Is::kSeen};
    std::vector<Place> m_way;
    std::vector<std::pair<uint32_t, double>> m_put; // which game was told when
    std::set<uint32_t> m_told;
    double m_since{}, m_moved{}, m_resume{}, m_arrived{}, m_along{}, m_length{};
};
