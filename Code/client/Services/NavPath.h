#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <queue>
#include <unordered_map>
#include <vector>

/**
 * @brief Finds the way over the game's walkable surface (navmesh), for NPCs that are steered by hand.
 *
 * Knows nothing of the game: it gets the triangles as they lie in memory. Everything runs in one go, on the thread that asks.
 */
namespace NavPath
{
struct Point
{
    float X{}, Y{}, Z{};
};
struct Triangle // as the game has it
{
    enum : uint16_t
    {
        kLink = 1, // for edge 0, the next bits are edge 1 and 2: the neighbour is in Links
        kDeleted = 1 << 3
    };
    uint16_t Corners[3];
    uint16_t Next[3]; // over the edge 0-1, 1-2, 2-0
    uint16_t Flags;
    uint16_t Cover;
};
static_assert(sizeof(Triangle) == 0x10);
struct Link
{
    uint32_t Type; // 0 is a neighbour in another mesh, the rest are ledges to jump
    uint32_t MeshId;
    uint16_t Triangle;
    int8_t Edge;
    uint8_t Pad;
};
static_assert(sizeof(Link) == 0xC);
struct Mesh
{
    uint32_t Id{};
    const Point* Corners{};
    const Triangle* Triangles{};
    const Link* Links{};
    uint32_t CornerCount{}, TriangleCount{}, LinkCount{};
};
struct BadSpot // they got stuck here before
{
    Point At{};
    float Radius{70.f};
};

constexpr float kBody = 28.f;          // keeps this far from walls and corners, where there's room
constexpr float kOffMesh = 350.f;      // someone on a chair or a chest at the wall
constexpr uint32_t kMostSteps = 60000; // looked at, then there's no way

inline float Flat(const Point& acA, const Point& acB) noexcept
{
    return std::hypot(acA.X - acB.X, acA.Y - acB.Y);
}

class Finder
{
public:
    explicit Finder(std::vector<Mesh> aMeshes) noexcept
        : m_meshes(std::move(aMeshes))
    {
        for (uint32_t i = 0; i < m_meshes.size(); ++i)
            m_byId[m_meshes[i].Id] = i;
        // Away from the wall, for every corner that lies on one
        m_away.resize(m_meshes.size());
        for (uint32_t i = 0; i < m_meshes.size(); ++i)
        {
            const Mesh& cMesh = m_meshes[i];
            auto& away = m_away[i];
            away.resize(cMesh.CornerCount);
            for (uint32_t j = 0; j < cMesh.TriangleCount; ++j)
            {
                const Triangle& cTriangle = cMesh.Triangles[j];
                if (cTriangle.Flags & Triangle::kDeleted)
                    continue;
                for (int edge = 0; edge < 3; ++edge)
                {
                    if (Over((static_cast<uint64_t>(i) << 16) | j, edge) != kNone)
                        continue;
                    const uint16_t cOne = cTriangle.Corners[edge], cTwo = cTriangle.Corners[(edge + 1) % 3];
                    const Point &cA = cMesh.Corners[cOne], &cB = cMesh.Corners[cTwo];
                    const float cLength = std::max(Flat(cA, cB), 0.1f), cSide = Cross(cA, cB, Middle(cMesh, cTriangle)) < 0.f ? -1.f : 1.f;
                    const float cX = -(cB.Y - cA.Y) / cLength * cSide, cY = (cB.X - cA.X) / cLength * cSide;
                    for (const uint16_t cCorner : {cOne, cTwo})
                    {
                        away[cCorner].X += cX;
                        away[cCorner].Y += cY;
                    }
                }
            }
            for (Point& point : away)
            {
                const float cLength = std::hypot(point.X, point.Y);
                point = cLength > 0.05f ? Point{point.X / cLength, point.Y / cLength, 0.f} : Point{};
            }
        }
    }

    // The corners to walk by, the last one is the end or the closest place to it. Empty when there's no way.
    std::vector<Point> Find(const Point& acFrom, const Point& acTo, const std::vector<BadSpot>& acBad = {}) const noexcept
    {
        Point from, to;
        const uint64_t cStart = Locate(acFrom, from), cEnd = Locate(acTo, to);
        if (cStart == kNone || cEnd == kNone)
            return {};
        struct Node
        {
            float Cost{};
            uint64_t Before{kNone};
            Point At{}, Left{}, Right{}; // where it was entered, and the edge
            bool IsDone{};
        };
        struct Open
        {
            float Guess;
            uint64_t Key;
            bool operator<(const Open& acOther) const noexcept { return Guess > acOther.Guess; }
        };
        std::unordered_map<uint64_t, Node> nodes;
        std::priority_queue<Open> open;
        nodes[cStart] = {0.f, kNone, from, from, from, false};
        open.push({Apart(from, to), cStart});
        uint32_t steps = 0;
        bool isThere = false;
        while (!open.empty() && ++steps < kMostSteps)
        {
            const uint64_t cKey = open.top().Key;
            open.pop();
            Node& entry = nodes[cKey];
            if (entry.IsDone)
                continue;
            entry.IsDone = true;
            if (cKey == cEnd)
            {
                isThere = true;
                break;
            }
            const Node cHere = entry; // the map may move
            const Mesh& cMesh = MeshOf(cKey);
            const Triangle& cTriangle = TriangleOf(cKey);
            for (int edge = 0; edge < 3; ++edge)
            {
                const uint64_t cNext = Over(cKey, edge);
                if (cNext == kNone)
                    continue;
                const Point &cA = cMesh.Corners[cTriangle.Corners[edge]], &cB = cMesh.Corners[cTriangle.Corners[(edge + 1) % 3]];
                const Point cAt = Crossing(cHere.At, to, cA, cB);
                float cost = cHere.Cost + Apart(cHere.At, cAt);
                if (Flat(cA, cB) < 2.f * kBody) // a gap
                    cost += 60.f;
                for (const BadSpot& cSpot : acBad)
                    cost += Flat(cSpot.At, cAt) < cSpot.Radius && std::abs(cSpot.At.Z - cAt.Z) < 100.f ? 600.f : 0.f;
                const auto it = nodes.find(cNext);
                if (it != nodes.end() && (it->second.IsDone || it->second.Cost <= cost))
                    continue;
                // The corners of a triangle go counter-clockwise seen from above, the second one is on the right on the way out
                const bool cIsTurned = Cross(cA, cB, Middle(cMesh, cTriangle)) < 0.f;
                const auto [cInA, cInB] = Gate(cKey, cTriangle.Corners[edge], cTriangle.Corners[(edge + 1) % 3]);
                nodes[cNext] = {cost, cKey, cAt, cIsTurned ? cInA : cInB, cIsTurned ? cInB : cInA, false};
                open.push({cost + Apart(cAt, to), cNext});
            }
        }
        if (!isThere)
            return {};
        std::vector<std::pair<Point, Point>> gates; // left, right
        for (uint64_t key = cEnd; key != cStart; key = nodes[key].Before)
        {
            const Node& cNode = nodes[key];
            gates.emplace_back(cNode.Left, cNode.Right);
        }
        std::reverse(gates.begin(), gates.end());
        gates.emplace_back(to, to);
        std::vector<Point> way = Pull(from, gates);
        for (Point& point : way) // pushed into the wall on the other side
        {
            if (Point on; Locate(point, on) != kNone)
                point = on;
        }
        return way;
    }

    // The walkable place closest to it
    bool Nearest(const Point& acAt, Point& aOut) const noexcept { return Locate(acAt, aOut) != kNone; }

    // Checks what comes from the game's memory before anything uses it
    static bool IsSane(const Mesh& acMesh) noexcept
    {
        if (!acMesh.Corners || !acMesh.Triangles || !acMesh.CornerCount || !acMesh.TriangleCount || acMesh.CornerCount > 0xFFFF || acMesh.TriangleCount > 0xFFFF || acMesh.LinkCount > 0xFFFF || (acMesh.LinkCount && !acMesh.Links))
            return false;
        for (uint32_t i = 0; i < acMesh.TriangleCount; ++i)
        {
            for (const uint16_t cCorner : acMesh.Triangles[i].Corners)
            {
                if (cCorner >= acMesh.CornerCount)
                    return false;
            }
        }
        for (uint32_t i = 0; i < acMesh.CornerCount; ++i)
        {
            const Point& cAt = acMesh.Corners[i];
            if (!(std::abs(cAt.X) < 1e6f && std::abs(cAt.Y) < 1e6f && std::abs(cAt.Z) < 1e6f))
                return false;
        }
        return true;
    }

private:
    static constexpr uint64_t kNone = ~0ull;

    const Mesh& MeshOf(uint64_t aKey) const noexcept { return m_meshes[aKey >> 16]; }
    const Triangle& TriangleOf(uint64_t aKey) const noexcept { return MeshOf(aKey).Triangles[aKey & 0xFFFF]; }

    static float Apart(const Point& acA, const Point& acB) noexcept { return std::sqrt((acA.X - acB.X) * (acA.X - acB.X) + (acA.Y - acB.Y) * (acA.Y - acB.Y) + (acA.Z - acB.Z) * (acA.Z - acB.Z)); }
    static float Cross(const Point& acA, const Point& acB, const Point& acC) noexcept { return (acB.X - acA.X) * (acC.Y - acA.Y) - (acB.Y - acA.Y) * (acC.X - acA.X); }
    static Point Between(const Point& acA, const Point& acB, float aPart) noexcept { return {acA.X + (acB.X - acA.X) * aPart, acA.Y + (acB.Y - acA.Y) * aPart, acA.Z + (acB.Z - acA.Z) * aPart}; }
    static Point Middle(const Mesh& acMesh, const Triangle& acTriangle) noexcept
    {
        const Point &cA = acMesh.Corners[acTriangle.Corners[0]], &cB = acMesh.Corners[acTriangle.Corners[1]], &cC = acMesh.Corners[acTriangle.Corners[2]];
        return {(cA.X + cB.X + cC.X) / 3.f, (cA.Y + cB.Y + cC.Y) / 3.f, (cA.Z + cB.Z + cC.Z) / 3.f};
    }

    // Where the straight line to the end goes over this edge, or the end of the edge closest to that
    static Point Crossing(const Point& acFrom, const Point& acTo, const Point& acA, const Point& acB) noexcept
    {
        const float cA = Cross(acFrom, acTo, acA), cB = Cross(acFrom, acTo, acB);
        const float cPart = cA * cB < 0.f ? cA / (cA - cB) : std::abs(cA) < std::abs(cB) ? 0.f : 1.f;
        const float cEdge = std::min(0.5f, kBody / std::max(Flat(acA, acB), 1.f));
        return Between(acA, acB, std::clamp(cPart, cEdge, 1.f - cEdge));
    }

    // The edge to go over, without the parts where a body would hang on the wall
    std::pair<Point, Point> Gate(uint64_t aKey, uint16_t aOne, uint16_t aTwo) const noexcept
    {
        const Mesh& cMesh = MeshOf(aKey);
        const Point &cA = cMesh.Corners[aOne], &cB = cMesh.Corners[aTwo];
        const auto& cAway = m_away[aKey >> 16];
        const Point cInA{cA.X + cAway[aOne].X * kBody, cA.Y + cAway[aOne].Y * kBody, cA.Z}, cInB{cB.X + cAway[aTwo].X * kBody, cB.Y + cAway[aTwo].Y * kBody, cB.Z};
        if ((cInB.X - cInA.X) * (cB.X - cA.X) + (cInB.Y - cInA.Y) * (cB.Y - cA.Y) > 0.f)
            return {cInA, cInB};
        return {Between(cA, cB, 0.45f), Between(cA, cB, 0.55f)}; // narrow: through the middle
    }

    uint64_t Over(uint64_t aKey, int aEdge) const noexcept
    {
        const Mesh& cMesh = MeshOf(aKey);
        const Triangle& cTriangle = TriangleOf(aKey);
        const uint16_t cNext = cTriangle.Next[aEdge];
        if (cNext == 0xFFFF)
            return kNone;
        if (!(cTriangle.Flags & (Triangle::kLink << aEdge)))
            return cNext < cMesh.TriangleCount && !(cMesh.Triangles[cNext].Flags & Triangle::kDeleted) ? (aKey & ~0xFFFFull) | cNext : kNone;
        if (cNext >= cMesh.LinkCount || cMesh.Links[cNext].Type != 0)
            return kNone;
        const auto it = m_byId.find(cMesh.Links[cNext].MeshId);
        const uint16_t cOther = cMesh.Links[cNext].Triangle;
        return it != m_byId.end() && cOther < m_meshes[it->second].TriangleCount ? (static_cast<uint64_t>(it->second) << 16) | cOther : kNone;
    }

    static Point ClosestOn(const Point& acAt, const Point& acA, const Point& acB, const Point& acC) noexcept
    {
        const float cArea = Cross(acA, acB, acC);
        if (std::abs(cArea) > 0.01f)
        {
            const float cU = Cross(acB, acC, acAt) / cArea, cV = Cross(acC, acA, acAt) / cArea, cW = 1.f - cU - cV;
            if (cU >= 0.f && cV >= 0.f && cW >= 0.f)
                return {acAt.X, acAt.Y, cU * acA.Z + cV * acB.Z + cW * acC.Z};
        }
        Point best{};
        float distance = 1e30f;
        for (const auto& [cA, cB] : {std::pair(acA, acB), std::pair(acB, acC), std::pair(acC, acA)})
        {
            const float cX = cB.X - cA.X, cY = cB.Y - cA.Y;
            const Point cOn = Between(cA, cB, std::clamp(((acAt.X - cA.X) * cX + (acAt.Y - cA.Y) * cY) / std::max(cX * cX + cY * cY, 0.01f), 0.f, 1.f));
            if (const float cAway = Flat(cOn, acAt); cAway < distance)
            {
                distance = cAway;
                best = cOn;
            }
        }
        return best;
    }

    uint64_t Locate(const Point& acAt, Point& aOut) const noexcept
    {
        uint64_t found = kNone;
        float best = kOffMesh;
        for (uint32_t i = 0; i < m_meshes.size(); ++i)
        {
            const Mesh& cMesh = m_meshes[i];
            for (uint32_t j = 0; j < cMesh.TriangleCount; ++j)
            {
                const Triangle& cTriangle = cMesh.Triangles[j];
                const Point &cA = cMesh.Corners[cTriangle.Corners[0]], &cB = cMesh.Corners[cTriangle.Corners[1]], &cC = cMesh.Corners[cTriangle.Corners[2]];
                if (cTriangle.Flags & Triangle::kDeleted || std::min({cA.X, cB.X, cC.X}) - acAt.X > best || acAt.X - std::max({cA.X, cB.X, cC.X}) > best || std::min({cA.Y, cB.Y, cC.Y}) - acAt.Y > best || acAt.Y - std::max({cA.Y, cB.Y, cC.Y}) > best)
                    continue;
                const Point cOn = ClosestOn(acAt, cA, cB, cC);
                const float cAway = Flat(cOn, acAt) + 2.f * std::max(0.f, std::abs(cOn.Z - acAt.Z) - 40.f); // another floor is further than the next wall
                if (cAway < best)
                {
                    best = cAway;
                    found = (static_cast<uint64_t>(i) << 16) | j;
                    aOut = cOn;
                }
            }
        }
        return found;
    }

    // Like a string pulled tight through all the gates
    static std::vector<Point> Pull(const Point& acFrom, const std::vector<std::pair<Point, Point>>& acGates) noexcept
    {
        std::vector<Point> way;
        Point apex = acFrom, left = acFrom, right = acFrom;
        size_t leftAt = 0, rightAt = 0; // number of the gate + 1
        const auto cSame = [](const Point& acA, const Point& acB) { return Flat(acA, acB) < 0.1f; };
        size_t turns = 0;
        for (size_t i = 1; i <= acGates.size() && turns < 4 * acGates.size() + 8; ++i, ++turns)
        {
            const auto& [cLeft, cRight] = acGates[i - 1];
            if (Cross(apex, right, cRight) >= 0.f)
            {
                if (cSame(apex, right) || Cross(apex, left, cRight) < 0.f)
                {
                    right = cRight;
                    rightAt = i;
                }
                else
                {
                    way.push_back(left);
                    apex = right = left;
                    i = rightAt = leftAt;
                    continue;
                }
            }
            if (Cross(apex, left, cLeft) <= 0.f)
            {
                if (cSame(apex, left) || Cross(apex, right, cLeft) > 0.f)
                {
                    left = cLeft;
                    leftAt = i;
                }
                else
                {
                    way.push_back(right);
                    apex = left = right;
                    i = leftAt = rightAt;
                    continue;
                }
            }
        }
        way.push_back(acGates.back().first);
        std::vector<Point> out;
        for (const Point& cPoint : way)
        {
            if (out.empty() ? Flat(acFrom, cPoint) > 1.f || way.size() == 1 : Flat(out.back(), cPoint) > 1.f)
                out.push_back(cPoint);
        }
        return out;
    }

    std::vector<Mesh> m_meshes;
    std::unordered_map<uint32_t, uint32_t> m_byId;
    std::vector<std::vector<Point>> m_away;
};
} // namespace NavPath
