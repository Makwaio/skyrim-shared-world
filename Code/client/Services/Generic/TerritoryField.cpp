#include <TiltedOnlinePCH.h>

#include "TerritoryField.h"

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>
#include <limits>

#include "TerritoryRelief.inl"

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

// Smooth noise from 0 to 1, another for every seed
float Ragged(float aX, float aY, uint32_t aSeed) noexcept
{
    const auto cHash = [aSeed](int aAlong, int aUp) {
        uint32_t n = uint32_t(aAlong) * 374761393u + uint32_t(aUp) * 668265263u + aSeed * 2246822519u;
        n = (n ^ (n >> 13)) * 1274126177u;
        return float((n ^ (n >> 16)) & 0xFFFFu) / 65535.f;
    };
    const int cX = int(std::floor(aX)), cY = int(std::floor(aY));
    float x = aX - cX, y = aY - cY;
    x = x * x * (3.f - 2.f * x), y = y * y * (3.f - 2.f * y);
    const float cLow = cHash(cX, cY) * (1.f - x) + cHash(cX + 1, cY) * x, cHigh = cHash(cX, cY + 1) * (1.f - x) + cHash(cX + 1, cY + 1) * x;
    return cLow * (1.f - y) + cHigh * y;
}

// The nearest point of that hold around a spot, for one that lies on the edge of it
ptrdiff_t PointIn(const TerritoryField& acMap, int aX, int aY, uint8_t aHold) noexcept
{
    const int cWide = int(acMap.Wide), cHigh = int(acMap.High);
    ptrdiff_t found = -1;
    int nearest = INT_MAX;
    for (int y = std::max(0, aY - 40); y < std::min(cHigh, aY + 41); ++y)
    {
        for (int x = std::max(0, aX - 40); x < std::min(cWide, aX + 41); ++x)
        {
            const int cFar = (x - aX) * (x - aX) + (y - aY) * (y - aY);
            if (cFar < nearest && acMap.Holds[size_t(y) * cWide + x] == aHold)
                nearest = cFar, found = ptrdiff_t(y) * cWide + x;
        }
    }
    return found;
}

// Every hold but Whiterun's (whose cut Max likes as it is) is divided edge to edge: each point goes to the place, or the city, that is nearest over
// the land itself. Water and slopes are long ways, so a border runs along a river or over a ridge. A bucket queue: each step is so many sixteenths
void Tile(TerritoryField& aMap, std::span<const TerritoryField::Spot> acCities, std::span<const TerritoryField::Place> acPlaces, std::span<const uint8_t> acLies) noexcept
{
    constexpr uint8_t kKeptHold = 0;                   // Whiterun
    constexpr uint32_t kCityStart = 160, kRing = 1024; // the places start 10 points behind their city, so it keeps the land round its walls
    constexpr uint32_t kFarthest = kCityStart + 72 * 16; // the land of a village of 18 ends there. What nobody else reaches is the city's
    constexpr uint8_t kNone = 0xFF;
    const int cWide = int(aMap.Wide), cHigh = int(aMap.High);
    const size_t cAll = aMap.Holds.size();
    if (cWide != kReliefWide * 2 || cHigh != kReliefHigh * 2)
        return;

    // What a step onto each point costs, and how high it lies (in steps of the table)
    std::vector<float> step(cAll), high(cAll);
    for (int y = 0; y < cHigh; ++y)
    {
        const float v = std::clamp((y + 0.5f) / 2.f - 0.5f, 0.f, float(kReliefHigh - 1));
        const int j = std::min(int(v), kReliefHigh - 2);
        for (int x = 0; x < cWide; ++x)
        {
            const size_t i = size_t(y) * cWide + x;
            const float u = std::clamp((x + 0.5f) / 2.f - 0.5f, 0.f, float(kReliefWide - 1));
            const int k = std::min(int(u), kReliefWide - 2);
            const auto cAt = [&](int aAlong, int aUp) { return float(kRelief[aUp * kReliefWide + aAlong] & 127); };
            const float cX = u - k, cY = v - j;
            high[i] = (cAt(k, j) * (1.f - cX) + cAt(k + 1, j) * cX) * (1.f - cY) + (cAt(k, j + 1) * (1.f - cX) + cAt(k + 1, j + 1) * cX) * cY;
            const bool cIsWet = (kRelief[(y / 2) * kReliefWide + x / 2] & 128) != 0;
            step[i] = 0.75f + 0.5f * Ragged(x / 7.f, y / 7.f, 101u) + 0.3f * Ragged(x / 3.f, y / 3.f, 202u) + (cIsWet ? 3.f : 0.f);
        }
    }

    std::vector<uint32_t> walked(cAll, UINT32_MAX);
    std::vector<uint8_t> whose(cAll, kNone);
    std::array<std::vector<uint32_t>, kRing> ring;
    size_t waiting = 0;
    std::array<float, 256> slow{}; // the fewer live there, the longer each step
    slow.fill(1.f);
    for (size_t h = 0; h < acCities.size() && h < TerritoryField::kHolds; ++h)
        slow[h] = 1.f / acCities[h].Weight;
    for (size_t p = 0; p < acLies.size(); ++p)
        slow[TerritoryField::kFirstPlace + p] = 1.f / acPlaces[p].Weight;
    const auto cReach = [&](size_t aAt, uint32_t aFar, uint8_t aId) {
        if (aFar >= walked[aAt] || (aId >= TerritoryField::kFirstPlace && aFar > kFarthest))
            return;
        walked[aAt] = aFar, whose[aAt] = aId;
        ring[aFar % kRing].push_back(uint32_t(aAt));
        ++waiting;
    };
    for (size_t h = 0; h < acCities.size() && h < TerritoryField::kHolds; ++h)
    {
        const ptrdiff_t cAt = PointIn(aMap, int(acCities[h].X), int(acCities[h].Y), uint8_t(h));
        if (h != kKeptHold && cAt >= 0)
            cReach(size_t(cAt), 0, uint8_t(h));
    }
    for (size_t p = 0; p < acLies.size(); ++p)
    {
        if (acLies[p] == kKeptHold || acLies[p] >= TerritoryField::kHolds || !acPlaces[p].Own.empty())
            continue;
        const ptrdiff_t cAt = PointIn(aMap, int(acPlaces[p].At.X), int(acPlaces[p].At.Y), acLies[p]);
        if (cAt >= 0)
            cReach(size_t(cAt), kCityStart, uint8_t(TerritoryField::kFirstPlace + p));
    }

    for (uint32_t now = 0; waiting; ++now)
    {
        std::vector<uint32_t>& bucket = ring[now % kRing];
        for (size_t n = 0; n < bucket.size(); ++n) // no step is short enough to come back into this one
        {
            const size_t a = bucket[n];
            --waiting;
            if (walked[a] != now)
                continue;
            const int x = int(a % cWide), y = int(a / cWide);
            for (int dy = -1; dy <= 1; ++dy)
            {
                for (int dx = -1; dx <= 1; ++dx)
                {
                    const int cX = x + dx, cY = y + dy;
                    if ((!dx && !dy) || cX < 0 || cY < 0 || cX >= cWide || cY >= cHigh)
                        continue;
                    const size_t b = size_t(cY) * cWide + cX;
                    if (aMap.Holds[b] != aMap.Holds[a])
                        continue;
                    const float cSlope = std::min(20.f, 2.5f * std::abs(high[b] - high[a]) * 400.f / 512.f);
                    cReach(b, now + std::max(1u, uint32_t(16.f * ((dx && dy ? 1.414f : 1.f) * step[b] + cSlope) * slow[whose[a]] + 0.5f)), whose[a]);
                }
            }
        }
        bucket.clear();
    }

    for (size_t i = 0; i < cAll; ++i)
    {
        if (aMap.Holds[i] < TerritoryField::kHolds && aMap.Holds[i] != kKeptHold)
            aMap.Ids[i] = whose[i] != kNone ? whose[i] : aMap.Holds[i]; // behind a place's land where nobody gets to: the city's
    }
}

uint8_t InEighths(float aAway) noexcept
{
    return static_cast<uint8_t>(std::min(255.f, aAway * 8.f + 0.5f));
}
} // namespace

float TerritoryField::WeightOf(uint32_t aPeople, bool aIsCity) noexcept
{
    if (!aPeople)
        return 1.f;
    const float cPeople = std::max(2.f, std::round(aPeople / 5.f) * 5.f); // one more or less moves no border
    return aIsCity ? std::clamp(std::sqrt(cPeople / 60.f), 0.8f, 1.5f) : std::clamp(std::sqrt(cPeople / 18.f), 0.45f, 1.7f);
}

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
                if (cFar >= best)
                    continue;
                const float cReach = acPlaces[p].Reach * acPlaces[p].Weight * (0.9f + 0.25f * Ragged(x / 9.f, y / 9.f, uint32_t(p)));
                if (cFar <= cReach * cReach)
                    best = cFar, Ids[i] = static_cast<uint8_t>(kFirstPlace + p);
            }
        }
    }

    Tile(*this, acCities, acPlaces.first(cPlaces), lies);

    // A town's own core: from its middle to each of its flags and doors, kCore wide. Where two meet, the nearer one has it
    constexpr float kCore = 3.5f;
    std::vector<float> nearest(Ids.size(), kCore * kCore);
    for (size_t p = 0; p < cPlaces; ++p)
    {
        const Place& cPlace = acPlaces[p];
        if (!cPlace.Own.empty())
            continue;
        for (const Spot& cTo : cPlace.Core)
        {
            const float cAlongX = cTo.X - cPlace.At.X, cAlongY = cTo.Y - cPlace.At.Y, cLong = cAlongX * cAlongX + cAlongY * cAlongY;
            const int cLeft = std::max(0, int(std::min(cPlace.At.X, cTo.X) - kCore)), cRight = std::min(cWide - 1, int(std::max(cPlace.At.X, cTo.X) + kCore));
            const int cBottom = std::max(0, int(std::min(cPlace.At.Y, cTo.Y) - kCore)), cTop = std::min(cHigh - 1, int(std::max(cPlace.At.Y, cTo.Y) + kCore));
            for (int y = cBottom; y <= cTop; ++y)
            {
                for (int x = cLeft; x <= cRight; ++x)
                {
                    const size_t i = size_t(y) * cWide + x;
                    const float cX = x + 0.5f - cPlace.At.X, cY = y + 0.5f - cPlace.At.Y;
                    const float cPart = cLong > 0.f ? std::clamp((cX * cAlongX + cY * cAlongY) / cLong, 0.f, 1.f) : 0.f;
                    const float cFar = (cX - cPart * cAlongX) * (cX - cPart * cAlongX) + (cY - cPart * cAlongY) * (cY - cPart * cAlongY);
                    if (cFar < nearest[i] && Holds[i] < kHolds)
                        nearest[i] = cFar, Ids[i] = static_cast<uint8_t>(kFirstPlace + p);
                }
            }
        }
    }

    // Drawn borders go over everything else, across holds too: line by line, between the edges that cross it
    std::vector<float> crossings;
    for (size_t p = 0; p < cPlaces; ++p)
    {
        const std::vector<Spot>& cOwn = acPlaces[p].Own.size() >= 3 ? acPlaces[p].Own : acPlaces[p].Walls;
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
    Ruler ruler, dry;
    const bool cHasRelief = cWide == kReliefWide * 2 && cHigh == kReliefHigh * 2;
    const auto cIsDry = [&](size_t aAt) { return !cHasRelief || !(kRelief[(aAt / cWide / 2) * kReliefWide + aAt % cWide / 2] & 128); };
    // The places before the holds: the flag of a hold is large, it stands where theirs aren't
    for (size_t n = 0; n < kIds; ++n)
    {
        const size_t id = (n + kHolds) % kIds;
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
            }
        }
        if (id == kNobody)
            continue;
        // No color lies on the water, so no flag stands in it
        dry.Measure(piece.Around, cWide, cHigh, [&](size_t aAt) { return Ids[aAt] == id && cIsDry(aAt); });
        const auto cDeepest = [&](const Ruler& acRuler) {
            float deepest = 0.f;
            for (int y = piece.Around.Bottom; y <= piece.Around.Top; ++y)
            {
                for (int x = piece.Around.Left; x <= piece.Around.Right; ++x)
                    deepest = std::max(deepest, acRuler.At(x, y));
            }
            return deepest;
        };
        const float cOnLand = cDeepest(dry);
        const Ruler& room = cOnLand >= 1.f ? dry : ruler;
        piece.Deepest = cOnLand >= 1.f ? cOnLand : cDeepest(ruler);
        // In the middle of it (31/12/2026): where it's about as wide as it gets, and of all those spots the one closest to its center
        const float cX = float(piece.X / piece.Count), cY = float(piece.Y / piece.Count);
        const float cEnough = piece.Deepest * 0.8f;
        for (int y = piece.Around.Bottom; y <= piece.Around.Top; ++y)
        {
            for (int x = piece.Around.Left; x <= piece.Around.Right; ++x)
            {
                if (Ids[size_t(y) * cWide + x] != id || room.At(x, y) < cEnough)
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
