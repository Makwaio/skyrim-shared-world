#include <TiltedOnlinePCH.h>

#include "TerritoryField.h"

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>
#include <limits>

namespace
{
// Squared distance to the nearest point that is set, along one line (Felzenszwalb and Huttenlocher)
void AlongLine(const float* acpFrom, float* apTo, int aCount, std::vector<int>& aCorner, std::vector<float>& aEdge) noexcept
{
    int k = 0;
    aCorner[0] = 0;
    aEdge[0] = -std::numeric_limits<float>::infinity();
    aEdge[1] = std::numeric_limits<float>::infinity();
    for (int q = 1; q < aCount; ++q)
    {
        float s;
        for (;;)
        {
            const int v = aCorner[k];
            s = ((acpFrom[q] + float(q) * float(q)) - (acpFrom[v] + float(v) * float(v))) / float(2 * (q - v));
            if (s > aEdge[k] || k == 0)
                break;
            --k;
        }
        if (s <= aEdge[k])
            s = aEdge[k];
        ++k;
        aCorner[k] = q;
        aEdge[k] = s;
        aEdge[k + 1] = std::numeric_limits<float>::infinity();
    }
    k = 0;
    for (int q = 0; q < aCount; ++q)
    {
        while (aEdge[k + 1] < float(q))
            ++k;
        const float cAway = float(q - aCorner[k]);
        apTo[q] = cAway * cAway + acpFrom[aCorner[k]];
    }
}

struct Box
{
    int Left{INT_MAX}, Bottom{INT_MAX}, Right{-1}, Top{-1};

    void Take(int aX, int aY) noexcept
    {
        Left = std::min(Left, aX), Right = std::max(Right, aX);
        Bottom = std::min(Bottom, aY), Top = std::max(Top, aY);
    }
    [[nodiscard]] bool IsEmpty() const noexcept { return Right < 0; }
};

// How far points are from the nearest one that doesn't fit, a box of the map at a time
struct Ruler
{
    std::vector<float> Away, From, To, Edge;
    std::vector<int> Corner;
    int Left{}, Bottom{}, Across{}, Up{};

    template <class T> void Measure(const Box& acBox, int aWide, int aHigh, const T& acFits) noexcept
    {
        constexpr int kAround = int(TerritoryField::kFar) + 2; // farther out than that nothing changes anymore
        Left = std::max(0, acBox.Left - kAround), Bottom = std::max(0, acBox.Bottom - kAround);
        Across = std::min(aWide, acBox.Right + kAround + 1) - Left, Up = std::min(aHigh, acBox.Top + kAround + 1) - Bottom;
        Away.resize(size_t(Across) * Up);
        for (int y = 0; y < Up; ++y)
        {
            for (int x = 0; x < Across; ++x)
                Away[size_t(y) * Across + x] = acFits(size_t(y + Bottom) * aWide + x + Left) ? 1e9f : 0.f;
        }
        const size_t cLong = size_t(std::max(Across, Up));
        From.resize(cLong), To.resize(cLong), Edge.resize(cLong + 1), Corner.resize(cLong);
        for (int x = 0; x < Across; ++x)
        {
            for (int y = 0; y < Up; ++y)
                From[y] = Away[size_t(y) * Across + x];
            AlongLine(From.data(), To.data(), Up, Corner, Edge);
            for (int y = 0; y < Up; ++y)
                Away[size_t(y) * Across + x] = To[y];
        }
        for (int y = 0; y < Up; ++y)
        {
            float* pRow = Away.data() + size_t(y) * Across;
            std::copy(pRow, pRow + Across, From.begin());
            AlongLine(From.data(), pRow, Across, Corner, Edge);
        }
    }
    [[nodiscard]] float At(int aX, int aY) const noexcept { return std::sqrt(Away[size_t(aY - Bottom) * Across + aX - Left]); }
};

uint8_t InEighths(float aAway) noexcept
{
    return static_cast<uint8_t>(std::min(255.f, aAway * 8.f + 0.5f));
}
} // namespace

bool TerritoryField::Unpack(std::span<const uint8_t> acRuns, uint32_t aWide, uint32_t aHigh) noexcept
{
    Wide = aWide;
    High = aHigh;
    const size_t cAll = size_t(aWide) * aHigh;
    Holds.clear();
    Holds.reserve(cAll);
    for (size_t i = 0; i + 1 < acRuns.size(); i += 2)
    {
        if (Holds.size() + acRuns[i] > cAll)
            return false;
        Holds.insert(Holds.end(), acRuns[i], std::min(acRuns[i + 1], kNobody));
    }
    return Holds.size() == cAll;
}

void TerritoryField::Divide(std::span<const Spot> acCities, std::span<const Place> acPlaces) noexcept
{
    const int cWide = int(Wide), cHigh = int(High);
    const size_t cPlaces = std::min(acPlaces.size(), kIds - kFirstPlace);

    // The hold a place lies in: the one under it, or the nearest land's
    std::vector<uint8_t> lies(cPlaces, kNobody);
    for (size_t p = 0; p < cPlaces; ++p)
    {
        const int cX = int(acPlaces[p].At.X), cY = int(acPlaces[p].At.Y);
        float nearest = FLT_MAX;
        for (int y = std::max(0, cY - 40); y < std::min(cHigh, cY + 41); ++y)
        {
            for (int x = std::max(0, cX - 40); x < std::min(cWide, cX + 41); ++x)
            {
                const uint8_t cHold = Holds[size_t(y) * cWide + x];
                const float cFar = float((x - cX) * (x - cX) + (y - cY) * (y - cY));
                if (cHold != kNobody && cFar < nearest)
                    nearest = cFar, lies[p] = cHold;
            }
        }
    }

    Ids = Holds;
    for (int y = 0; y < cHigh; ++y)
    {
        for (int x = 0; x < cWide; ++x)
        {
            const size_t i = size_t(y) * cWide + x;
            const uint8_t cHold = Holds[i];
            if (cHold >= kHolds)
                continue;
            const auto cSquared = [&](const Spot& acAt) { return (acAt.X - x - 0.5f) * (acAt.X - x - 0.5f) + (acAt.Y - y - 0.5f) * (acAt.Y - y - 0.5f); };
            float best = cHold < acCities.size() ? cSquared(acCities[cHold]) : FLT_MAX;
            for (size_t p = 0; p < cPlaces; ++p)
            {
                if (lies[p] != cHold || !acPlaces[p].Own.empty())
                    continue;
                const float cFar = cSquared(acPlaces[p].At);
                if (cFar < best && cFar <= acPlaces[p].Reach * acPlaces[p].Reach)
                    best = cFar, Ids[i] = static_cast<uint8_t>(kFirstPlace + p);
            }
        }
    }

    // Drawn borders go over everything else, across holds too: line by line, between the edges that cross it
    std::vector<float> crossings;
    for (size_t p = 0; p < cPlaces; ++p)
    {
        const std::vector<Spot>& cOwn = acPlaces[p].Own;
        if (cOwn.size() < 3)
            continue;
        for (int y = 0; y < cHigh; ++y)
        {
            const float cAt = float(y) + 0.5f;
            crossings.clear();
            for (size_t i = 0, j = cOwn.size() - 1; i < cOwn.size(); j = i++)
            {
                if ((cOwn[i].Y > cAt) != (cOwn[j].Y > cAt))
                    crossings.push_back(cOwn[i].X + (cAt - cOwn[i].Y) / (cOwn[j].Y - cOwn[i].Y) * (cOwn[j].X - cOwn[i].X));
            }
            std::sort(crossings.begin(), crossings.end());
            for (size_t i = 0; i + 1 < crossings.size(); i += 2)
            {
                const int cFrom = std::max(0, int(std::ceil(crossings[i] - 0.5f))), cTo = std::min(cWide, int(std::ceil(crossings[i + 1] - 0.5f)));
                for (int x = cFrom; x < cTo; ++x)
                {
                    const size_t cHere = size_t(y) * cWide + x;
                    if (Holds[cHere] < kHolds)
                        Ids[cHere] = static_cast<uint8_t>(kFirstPlace + p);
                }
            }
        }
    }

    // How far every point is from other land, and where each piece has room for its flag
    Picture.assign(Ids.size() * 4, 0);
    struct Piece
    {
        Box Around;
        double X{}, Y{}, Count{};
        float Deepest{}, Best{FLT_MAX};
    };
    std::vector<Piece> pieces(kIds);
    for (size_t i = 0; i < Ids.size(); ++i)
    {
        const int x = int(i % cWide), y = int(i / cWide);
        Piece& piece = pieces[Ids[i]];
        piece.Around.Take(x, y);
        piece.X += x, piece.Y += y, piece.Count += 1.;
        Picture[i * 4] = Ids[i];
    }
    Middles.fill({});
    Ruler ruler;
    for (size_t id = 0; id < kIds; ++id)
    {
        Piece& piece = pieces[id];
        if (piece.Around.IsEmpty())
            continue;
        ruler.Measure(piece.Around, cWide, cHigh, [&](size_t aAt) { return Ids[aAt] == id; });
        for (int y = piece.Around.Bottom; y <= piece.Around.Top; ++y)
        {
            for (int x = piece.Around.Left; x <= piece.Around.Right; ++x)
            {
                const size_t i = size_t(y) * cWide + x;
                if (Ids[i] != id)
                    continue;
                const float cAway = ruler.At(x, y);
                Picture[i * 4 + 1] = InEighths(cAway);
                piece.Deepest = std::max(piece.Deepest, cAway);
            }
        }
        if (id == kNobody)
            continue;
        const float cX = float(piece.X / piece.Count), cY = float(piece.Y / piece.Count), cEnough = piece.Deepest * 0.7f;
        for (int y = piece.Around.Bottom; y <= piece.Around.Top; ++y)
        {
            for (int x = piece.Around.Left; x <= piece.Around.Right; ++x)
            {
                if (Ids[size_t(y) * cWide + x] != id || ruler.At(x, y) < cEnough)
                    continue;
                const float cFar = (x - cX) * (x - cX) + (y - cY) * (y - cY);
                if (cFar < piece.Best)
                    piece.Best = cFar, Middles[id] = {x + 0.5f, y + 0.5f};
            }
        }
    }
}

void TerritoryField::Measure(std::span<const uint8_t> acSides) noexcept
{
    const int cWide = int(Wide), cHigh = int(High);
    std::array<uint8_t, 256> side{};
    for (size_t id = 0; id < side.size(); ++id)
        side[id] = id < acSides.size() ? acSides[id] : uint8_t(0xFF);
    std::array<Box, 256> boxes{};
    for (size_t i = 0; i < Ids.size(); ++i)
        boxes[side[Ids[i]]].Take(int(i % cWide), int(i / cWide));
    Ruler ruler;
    for (size_t who = 0; who < boxes.size(); ++who)
    {
        const Box& box = boxes[who];
        if (box.IsEmpty())
            continue;
        ruler.Measure(box, cWide, cHigh, [&](size_t aAt) { return side[Ids[aAt]] == who; });
        for (int y = box.Bottom; y <= box.Top; ++y)
        {
            for (int x = box.Left; x <= box.Right; ++x)
            {
                const size_t i = size_t(y) * cWide + x;
                if (side[Ids[i]] == who)
                    Picture[i * 4 + 2] = InEighths(ruler.At(x, y));
            }
        }
    }
}
