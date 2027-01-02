#pragma once

#include <Structs/BattleRoad.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <limits>
#include <queue>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

/**
 * @brief The way from any spot of the map to any other, over the game's own walkable surface (navmesh).
 *
 * The walkable surface of the whole land isn't in the game's memory, so tools/navways/build_ways.py reads it out of the game's
 * files once, as a coarse net: one point for each piece of it in a square of 1024, and which of them touch. Roads count as
 * shorter and water as longer. The file is navways.bin next to the programs. Without it, LongWay goes over the War Table's
 * roads as before.
 */
struct WorldWays
{
    using Place = BattleRoad::Place;

    static constexpr uint32_t kVersion = 1;
    static constexpr float kSquare = 2048.f;   // of the grid the points are found by
    static constexpr float kFarthest = 8000.f; // a spot further than this from every point has no way
    static constexpr float kCheapest = 0.7f;   // what a unit of road costs, nothing costs less
    static constexpr uint32_t kIsland = 20;    // fewer points than this that hang together: a roof or a rock, no start and no end

    // True when the file was there and sound
    bool Load(const std::filesystem::path& acFile) noexcept
    {
        std::ifstream file(acFile, std::ios::binary);
        if (!file)
            return false;
        char magic[4]{};
        uint32_t head[4]{}; // version, world, points, links
        file.read(magic, 4);
        file.read(reinterpret_cast<char*>(head), sizeof(head));
        if (!file || std::memcmp(magic, "TWAY", 4) != 0 || head[0] != kVersion || !head[2] || head[2] > 2000000 || head[3] > 8000000)
            return false;
        std::vector<Place> points(head[2]);
        struct Link
        {
            uint32_t A, B;
            float Cost;
        };
        static_assert(sizeof(Place) == 12 && sizeof(Link) == 12);
        std::vector<Link> links(head[3]);
        file.read(reinterpret_cast<char*>(points.data()), static_cast<std::streamsize>(points.size() * sizeof(Place)));
        file.read(reinterpret_cast<char*>(links.data()), static_cast<std::streamsize>(links.size() * sizeof(Link)));
        if (!file)
            return false;
        for (const Link& link : links)
        {
            if (link.A >= points.size() || link.B >= points.size() || !(link.Cost >= 0.f))
                return false;
        }
        // All links of a point one after the other
        m_first.assign(points.size() + 1, 0);
        for (const Link& link : links)
            ++m_first[link.A + 1], ++m_first[link.B + 1];
        for (size_t i = 1; i < m_first.size(); ++i)
            m_first[i] += m_first[i - 1];
        m_links.assign(links.size() * 2, {});
        std::vector<uint32_t> at(m_first.begin(), m_first.end() - 1);
        for (const Link& link : links)
        {
            m_links[at[link.A]++] = {link.B, link.Cost};
            m_links[at[link.B]++] = {link.A, link.Cost};
        }
        m_points = std::move(points);
        // Which of them hang together
        m_group.assign(m_points.size(), 0);
        m_groupSize.assign(1, 0);
        std::vector<uint32_t> open;
        for (uint32_t i = 0; i < m_points.size(); ++i)
        {
            if (m_group[i])
                continue;
            const uint32_t cGroup = static_cast<uint32_t>(m_groupSize.size());
            m_groupSize.push_back(0);
            open.assign(1, i);
            m_group[i] = cGroup;
            while (!open.empty())
            {
                const uint32_t cPoint = open.back();
                open.pop_back();
                ++m_groupSize[cGroup];
                for (uint32_t j = m_first[cPoint]; j < m_first[cPoint + 1]; ++j)
                {
                    if (!m_group[m_links[j].To])
                        m_group[m_links[j].To] = cGroup, open.push_back(m_links[j].To);
                }
            }
        }
        m_grid.clear();
        for (uint32_t i = 0; i < m_points.size(); ++i)
        {
            if (m_groupSize[m_group[i]] >= kIsland)
                m_grid[Square(m_points[i].X, m_points[i].Y)].push_back(i);
        }
        m_costs.assign(m_points.size(), 0.f);
        m_before.assign(m_points.size(), 0);
        m_seen.assign(m_points.size(), 0);
        m_search = 0;
        m_kept.clear();
        return true;
    }

    [[nodiscard]] bool IsLoaded() const noexcept { return !m_points.empty(); }
    [[nodiscard]] size_t CountPoints() const noexcept { return m_points.size(); }

    // From aFrom to aTo, both included. Empty when one of them is nowhere near the walkable land, or no way joins them
    [[nodiscard]] std::vector<Place> Way(const Place& acFrom, const Place& acTo) noexcept
    {
        if (!IsLoaded())
            return {};
        // A troop that sets out together asks for much the same way one after the other
        for (const Kept& kept : m_kept)
        {
            if (Flat(kept.From, acFrom) < 700.f && std::abs(kept.From.Z - acFrom.Z) < 300.f && Flat(kept.To, acTo) < 700.f && std::abs(kept.To.Z - acTo.Z) < 300.f)
            {
                std::vector<Place> way = kept.Way;
                way.front() = acFrom;
                way.back() = acTo;
                return way;
            }
        }
        const uint32_t cEnd = Closest(acTo, 0);
        if (cEnd == kNone)
            return {};
        const uint32_t cStart = Closest(acFrom, m_group[cEnd]); // one they can get there from
        if (cStart == kNone)
            return {};
        if (++m_search == 0)
        {
            std::fill(m_seen.begin(), m_seen.end(), 0);
            m_search = 1;
        }
        using Open = std::pair<float, uint32_t>;
        std::priority_queue<Open, std::vector<Open>, std::greater<>> open;
        const auto cLeft = [&](uint32_t aPoint) { return kCheapest * Apart(m_points[aPoint], m_points[cEnd]); };
        m_seen[cStart] = m_search;
        m_costs[cStart] = 0.f;
        m_before[cStart] = kNone;
        open.push({cLeft(cStart), cStart});
        bool isThere = false;
        while (!open.empty())
        {
            const auto [guess, point] = open.top();
            open.pop();
            if (point == cEnd)
            {
                isThere = true;
                break;
            }
            if (guess > m_costs[point] + cLeft(point) + 1.f)
                continue; // found a better way to it since
            for (uint32_t j = m_first[point]; j < m_first[point + 1]; ++j)
            {
                const uint32_t cNext = m_links[j].To;
                const float cCost = m_costs[point] + m_links[j].Cost;
                if (m_seen[cNext] == m_search && m_costs[cNext] <= cCost)
                    continue;
                m_seen[cNext] = m_search;
                m_costs[cNext] = cCost;
                m_before[cNext] = point;
                open.push({cCost + cLeft(cNext), cNext});
            }
        }
        if (!isThere)
            return {};
        std::vector<Place> way{acTo};
        for (uint32_t point = cEnd; point != kNone; point = m_before[point])
            way.push_back(m_points[point]);
        way.push_back(acFrom);
        std::reverse(way.begin(), way.end());
        m_kept.push_front({acFrom, acTo, way});
        if (m_kept.size() > 8)
            m_kept.pop_back();
        return way;
    }

    // Where the programs' files lie. Set it before the first LongWay. Without it, the folder the program runs in
    static void SetFolder(const std::filesystem::path& acFolder) noexcept { Folder() = acFolder; }

    static WorldWays& Shared() noexcept
    {
        static WorldWays s_ways;
        static bool s_hasLooked = false;
        if (!std::exchange(s_hasLooked, true))
            s_ways.Load(Folder() / "navways.bin");
        return s_ways;
    }

  private:
    static constexpr uint32_t kNone = 0xFFFFFFFF;

    struct Out
    {
        uint32_t To{};
        float Cost{};
    };
    struct Kept
    {
        Place From, To;
        std::vector<Place> Way;
    };

    static std::filesystem::path& Folder() noexcept
    {
        static std::filesystem::path s_folder;
        return s_folder;
    }

    static float Flat(const Place& acA, const Place& acB) noexcept { return std::hypot(acA.X - acB.X, acA.Y - acB.Y); }
    static float Apart(const Place& acA, const Place& acB) noexcept { return std::sqrt((acA.X - acB.X) * (acA.X - acB.X) + (acA.Y - acB.Y) * (acA.Y - acB.Y) + (acA.Z - acB.Z) * (acA.Z - acB.Z)); }
    static int64_t Key(int32_t aX, int32_t aY) noexcept { return (static_cast<int64_t>(aX) << 32) | static_cast<uint32_t>(aY); }
    static int64_t Square(float aX, float aY) noexcept { return Key(static_cast<int32_t>(std::floor(aX / kSquare)), static_cast<int32_t>(std::floor(aY / kSquare))); }

    // The closest point, of one group when it's named. A point far above or below counts as further
    uint32_t Closest(const Place& acAt, uint32_t aGroup) const noexcept
    {
        const int32_t cX = static_cast<int32_t>(std::floor(acAt.X / kSquare)), cY = static_cast<int32_t>(std::floor(acAt.Y / kSquare));
        const int32_t cRings = static_cast<int32_t>(kFarthest / kSquare) + 1;
        uint32_t best = kNone;
        float least = kFarthest;
        for (int32_t ring = 0; ring <= cRings; ++ring)
        {
            if (best != kNone && least < static_cast<float>(ring - 1) * kSquare)
                break;
            for (int32_t x = cX - ring; x <= cX + ring; ++x)
            {
                for (int32_t y = cY - ring; y <= cY + ring; ++y)
                {
                    if (std::max(std::abs(x - cX), std::abs(y - cY)) != ring)
                        continue;
                    const auto it = m_grid.find(Key(x, y));
                    if (it == m_grid.end())
                        continue;
                    for (const uint32_t cPoint : it->second)
                    {
                        const float cAway = Flat(m_points[cPoint], acAt) + 2.f * std::max(0.f, std::abs(m_points[cPoint].Z - acAt.Z) - 300.f);
                        if (cAway < least && (!aGroup || m_group[cPoint] == aGroup))
                            least = cAway, best = cPoint;
                    }
                }
            }
        }
        return best;
    }

    std::vector<Place> m_points;
    std::vector<uint32_t> m_first; // of each point's links
    std::vector<Out> m_links;
    std::vector<uint32_t> m_group, m_groupSize;
    std::unordered_map<int64_t, std::vector<uint32_t>> m_grid;
    std::vector<float> m_costs; // of the search under way
    std::vector<uint32_t> m_before, m_seen;
    uint32_t m_search{};
    std::deque<Kept> m_kept;
};

// The way for somebody on foot: over the whole walkable land where navways.bin is, else over the roads
[[nodiscard]] inline std::vector<BattleRoad::Place> LongWay(const BattleRoad::Place& acFrom, const BattleRoad::Place& acTo) noexcept
{
    std::vector<BattleRoad::Place> way = WorldWays::Shared().Way(acFrom, acTo);
    return way.empty() ? BattleRoad::Way(acFrom, acTo) : way;
}
