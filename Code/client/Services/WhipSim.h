#pragma once
// How a whip moves: a row of short pieces that hangs from the grip. It has weight, drags over the ground, goes round the legs, and
// is thrown out to the front in a blow, unrolling from the grip to its point. Knows nothing of the game, so the same code runs in the workshop
#include <Services/CapeSim.h>

namespace WhipSim
{
using CapeSim::Cross;
using CapeSim::Dot;
using CapeSim::Long;
using CapeSim::Place;
using CapeSim::Unit;
using CapeSim::V;

constexpr int kPieces = 25;
constexpr float kTop = 9.4f; // of the grip, where the first piece begins
// as in whip.py
constexpr float LongOf(int i) { return i == kPieces - 1 ? 9.5f : 5.2f - .055f * static_cast<float>(i); }
constexpr float ThickOf(int i) { return 2.2f - 1.4f * static_cast<float>(i) / kPieces; }
constexpr float kWhole = [] { float l = 0.f; for (int i = 0; i < kPieces; ++i) l += LongOf(i); return l; }();

// Hung at the hip: rolled up beside the grip, each round a little further out and a little smaller. In the weapon's own space,
// whose y runs down the leg and whose z points into it
inline void Rolled(Place* apOut)
{
    V at{0.f, kTop, 0.f}, y{0.f, 1.f, 0.f};
    float turned = 0.f;
    for (int i = 0; i < kPieces; ++i)
    {
        const float cRadius = 9.6f - 3.6f * static_cast<float>(i) / kPieces;
        turned += LongOf(i) / cRadius * (i < 2 ? .5f : 1.f);
        y = Unit({-std::sin(turned), std::cos(turned), i < 1 ? 0.f : -.085f});
        const V x = Unit(V{y.y, -y.x, 0.f}), z = Cross(x, y);
        Place& out = apOut[i];
        const float turn[9]{x.x, y.x, z.x, x.y, y.y, z.y, x.z, y.z, z.z};
        std::memcpy(out.Turn, turn, sizeof(turn));
        out.At = at;
        out.Scale = 1.f;
        at += y * LongOf(i);
    }
}

struct Hand
{
    Place Grip;      // the weapon as the hand holds it now
    V Ahead;         // where whoever holds it looks
    V Aim;           // what a blow is meant for
    V Feet;
    bool HasBody{};  // to be gone round (not in their own eyes)
    bool IsStriking{};
};

struct Rope
{
    V At[kPieces + 1], Was[kPieces + 1];
    V Tip, Way;           // of the grip, the last time
    float Thrown = -1.f;  // seconds since it was thrown out
    float Rest = 0.f;     // until it may be thrown again
    bool IsReady{};

    static V TipOf(const Place& acGrip) { return acGrip * V{0.f, kTop, 0.f}; }
    static V WayOf(const Place& acGrip) { return acGrip.Rotated({0.f, 1.f, 0.f}); }

    void Lay(const Hand& acHand)
    {
        Tip = TipOf(acHand.Grip);
        Way = WayOf(acHand.Grip);
        const float cSize = acHand.Grip.Scale;
        V at = Tip, way = Way;
        for (int i = 0; i <= kPieces; ++i)
        {
            At[i] = Was[i] = at;
            if (i < kPieces)
                at += way * (LongOf(i) * cSize);
            way = Unit(way * .7f + V{0.f, 0.f, -.3f} - acHand.Ahead * .05f);
            if (at.z < acHand.Feet.z + 1.5f)
                way = Unit(V{way.x - acHand.Ahead.x * .3f, way.y - acHand.Ahead.y * .3f, 0.f}), at.z = acHand.Feet.z + 1.5f;
        }
        Thrown = -1.f;
        IsReady = true;
    }

    void Step(const Hand& acHand, float aSeconds)
    {
        const V cTip = TipOf(acHand.Grip), cWay = WayOf(acHand.Grip);
        if (!IsReady || Long(cTip - Tip) > 250.f || !std::isfinite(At[kPieces].x + At[kPieces].y + At[kPieces].z))
            Lay(acHand);
        if (aSeconds <= 0.f)
            return;
        // A blow throws it out once
        Rest = std::max(0.f, Rest - aSeconds);
        if (acHand.IsStriking && Thrown < 0.f && Rest <= 0.f)
            Thrown = 0.f;
        const float cSize = acHand.Grip.Scale;
        const int cSteps = std::clamp(static_cast<int>(std::ceil(aSeconds * 200.f)), 1, 20);
        const float h = aSeconds / static_cast<float>(cSteps);
        const V cFromTip = Tip, cFromWay = Way;
        for (int n = 1; n <= cSteps; ++n)
        {
            const float t = static_cast<float>(n) / static_cast<float>(cSteps);
            Tip = cFromTip + (cTip - cFromTip) * t;
            Way = Unit(cFromWay + (cWay - cFromWay) * t, cWay);
            Small(acHand, h, cSize);
        }
    }

    // The pieces as they lie in the world: along their own y, the thorns to their x
    void Pieces(const Hand& acHand, Place* apOut) const
    {
        V y = WayOf(acHand.Grip), x = acHand.Grip.Rotated({1.f, 0.f, 0.f});
        for (int i = 0; i < kPieces; ++i)
        {
            const V d = Unit(At[i + 1] - At[i], y);
            // turned the shortest way from the one before
            const V a = Cross(y, d);
            const float c = Dot(y, d);
            if (c > -.99f)
                x = x * c + Cross(a, x) + a * (Dot(a, x) / (1.f + c));
            x = Unit(x - d * Dot(x, d), {1.f, 0.f, 0.f});
            y = d;
            const V z = Cross(x, y);
            Place& out = apOut[i];
            const float turn[9]{x.x, y.x, z.x, x.y, y.y, z.y, x.z, y.z, z.z};
            std::memcpy(out.Turn, turn, sizeof(turn));
            out.At = At[i];
            out.Scale = acHand.Grip.Scale;
        }
    }

private:
    static constexpr float kUnrolls = .10f; // seconds from the grip to the point
    static constexpr float kStays = .20f;   // thrown out, then it falls
    static constexpr float kAgain = .12f;
    static constexpr float kLighter = 1.15f; // each piece than the one before, so the end gives way more

    void Small(const Hand& acHand, float h, float aSize)
    {
        const float cGround = acHand.Feet.z;
        const float cKeep = std::exp(-(Thrown >= 0.f ? 1.f : 2.6f) * h);
        float pull = 0.f, front = 0.f;
        if (Thrown >= 0.f)
        {
            Thrown += h;
            front = Thrown / kUnrolls;
            pull = Thrown < kStays ? 1.f : 0.f;
            if (Thrown > kStays)
                Thrown = -1.f, Rest = kAgain;
        }
        // where it goes when it's thrown: out of the hand the way the grip points, then more and more to the front
        // rubbing inside takes the small quick wriggles away
        V fast[kPieces + 1];
        for (int i = 0; i <= kPieces; ++i)
            fast[i] = At[i] - Was[i];
        const float cRubs = 1.f - std::exp(-(Thrown >= 0.f ? 5.f : 26.f) * h);
        for (int i = 2; i <= kPieces; ++i)
            Was[i] -= ((i < kPieces ? (fast[i - 1] + fast[i + 1]) * .5f : fast[i - 1]) - fast[i]) * cRubs;
        V goal = Tip;
        const V cOut = Unit(acHand.Aim - Tip, acHand.Ahead);
        Was[0] = At[0];
        Was[1] = At[1];
        At[0] = Tip;
        At[1] = Tip + Way * (LongOf(0) * aSize);
        for (int i = 2; i <= kPieces; ++i)
        {
            V v = (At[i] - Was[i]) * cKeep;
            const float cMost = 3600.f * h; // nothing gets wild
            if (const float l = Long(v); l > cMost)
                v = v * (cMost / l);
            Was[i] = At[i];
            At[i] += v + V{0.f, 0.f, -650.f * h * h};
        }
        if (pull > 0.f)
        {
            for (int i = 0; i < kPieces; ++i)
            {
                const float s = static_cast<float>(i) / kPieces;
                const float w = std::min(1.f, s * 3.2f);
                goal += Unit(Way * (1.f - w) + cOut * w, cOut) * (LongOf(i) * aSize);
                if (i < 1 || s > front)
                    continue;
                // a spring that doesn't swing back
                const float k = 1.f - std::exp(-h * 34.f);
                const V by = (goal - At[i + 1]) * (k * pull);
                At[i + 1] += by;
                Was[i + 1] += by * .55f; // most of it as speed
            }
        }
        for (int round = 0; round < 12; ++round)
        {
            At[0] = Tip;
            At[1] = Tip + Way * (LongOf(0) * aSize);
            for (int i = 1; i < kPieces; ++i)
            {
                const float cLong = LongOf(i) * aSize;
                const V cOff = At[i + 1] - At[i];
                const float l = std::max(Long(cOff), 1e-3f);
                const V by = cOff * ((l - cLong) / l);
                const float cBack = i < 2 ? 0.f : 1.f / (1.f + kLighter);
                At[i + 1] -= by * (1.f - cBack);
                At[i] += by * cBack;
            }
            // no sharper bends than the pieces allow: the next but one stays so far away
            for (int i = 0; i + 2 <= kPieces; ++i)
            {
                const float a = LongOf(i) * aSize, b = LongOf(i + 1) * aSize, c = i < 4 ? .955f - .012f * static_cast<float>(i) : i < 8 ? .88f : .78f; // stiffer near the grip
                const float cLeast = std::sqrt(a * a + b * b + 2.f * a * b * c);
                const V cOff = At[i + 2] - At[i];
                const float l = std::max(Long(cOff), 1e-3f);
                if (l >= cLeast)
                    continue;
                const V by = cOff * ((cLeast - l) / l);
                const float cBack = i < 2 ? 0.f : 1.f / (1.f + kLighter * kLighter);
                At[i + 2] += by * (1.f - cBack);
                At[i] -= by * cBack;
            }
        }
        for (int i = 2; i <= kPieces; ++i)
        {
            const float cThick = ThickOf(i) * aSize;
            if (acHand.HasBody && i > 3)
            {
                // round the legs and the hips
                const float dx = At[i].x - acHand.Feet.x, dy = At[i].y - acHand.Feet.y, away = std::sqrt(dx * dx + dy * dy);
                const float cRoom = (11.f + cThick) * aSize;
                if (away < cRoom && At[i].z < cGround + 92.f * aSize && At[i].z > cGround - 20.f)
                {
                    const float cOut = away > .5f ? (cRoom - away) / away : 0.f;
                    const float bx = away > .5f ? dx * cOut : cRoom, by = dy * cOut;
                    At[i].x += bx, At[i].y += by;
                    Was[i].x += bx * .9f, Was[i].y += by * .9f; // pushed aside, not thrown
                }
            }
            if (const float cLow = cGround + cThick * .8f; At[i].z < cLow)
            {
                At[i].z = cLow;
                // it drags
                const float cRub = 1.f - std::exp(-9.f * h);
                Was[i].x += (At[i].x - Was[i].x) * cRub;
                Was[i].y += (At[i].y - Was[i].y) * cRub;
                Was[i].z = At[i].z;
            }
        }
        // what is left over, not taken for speed
        At[0] = Tip;
        At[1] = Tip + Way * (LongOf(0) * aSize);
        for (int i = 1; i < kPieces; ++i)
        {
            const V d = Unit(At[i + 1] - At[i], Unit(At[i] - At[i - 1], Way));
            const V cWanted = At[i] + d * (LongOf(i) * aSize), cBy = cWanted - At[i + 1];
            At[i + 1] = cWanted;
            Was[i + 1] += cBy;
        }
        for (int i = 2; i <= kPieces; ++i)
            At[i].z = std::max(At[i].z, cGround + ThickOf(i) * aSize * .8f);
    }
};
} // namespace WhipSim
