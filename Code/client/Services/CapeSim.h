#pragma once
// How a cape moves: a sheet of points hung on the shoulders, pulled by its weight, pushed by the air it is carried through,
// kept off the back, the legs and the ground. Knows nothing of the game, so the same code runs in the workshop
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace CapeSim
{
struct V
{
    float x{}, y{}, z{};
    V operator+(const V& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V operator-(const V& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V operator*(float s) const { return {x * s, y * s, z * s}; }
    void operator+=(const V& o) { x += o.x, y += o.y, z += o.z; }
    void operator-=(const V& o) { x -= o.x, y -= o.y, z -= o.z; }
};
inline float Dot(const V& a, const V& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V Cross(const V& a, const V& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Long(const V& a) { return std::sqrt(Dot(a, a)); }
inline V Unit(const V& a, const V& aElse = {0.f, 0.f, 1.f}) { const float l = Long(a); return l > 1e-6f ? a * (1.f / l) : aElse; }

// The same as the game's: turned (rows), then made larger, then moved
struct Place
{
    float Turn[9]{1, 0, 0, 0, 1, 0, 0, 0, 1};
    V At;
    float Scale{1.f};
    V Rotated(const V& p) const { return {Turn[0] * p.x + Turn[1] * p.y + Turn[2] * p.z, Turn[3] * p.x + Turn[4] * p.y + Turn[5] * p.z, Turn[6] * p.x + Turn[7] * p.y + Turn[8] * p.z}; }
    V operator*(const V& p) const { return Rotated(p) * Scale + At; }
    Place operator*(const Place& o) const
    {
        Place r;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                r.Turn[i * 3 + j] = Turn[i * 3] * o.Turn[j] + Turn[i * 3 + 1] * o.Turn[3 + j] + Turn[i * 3 + 2] * o.Turn[6 + j];
        r.Scale = Scale * o.Scale;
        r.At = *this * o.At;
        return r;
    }
    Place Back() const
    {
        Place r;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                r.Turn[i * 3 + j] = Turn[j * 3 + i];
        r.Scale = 1.f / Scale;
        r.At = r.Rotated(At) * -r.Scale;
        return r;
    }
};
static_assert(sizeof(Place) == 0x34);

enum Bone { kPelvis, kSpine, kSpine1, kSpine2, kLClav, kRClav, kLThigh, kRThigh, kLCalf, kRCalf, kLFoot, kRFoot, kLArm, kRArm, kLFore, kRFore, kHead, kBones };
constexpr uint8_t kLShoulder = 200; // between collar bone and arm, for what lies over the shoulder

struct World
{
    Place On[kBones]; // from how the figure stands in the files to where the bone has it now
    V Wind;           // of the air, over the ground
    float Ground{-1e9f};
    float Seconds{1.f / 60.f};
    float Time{};
    int Rounds{8};
    bool IsRiding{}, IsInWater{};
};

struct Feel // what makes the cloth look right, found by trying in the workshop
{
    float Weight{640.f};
    float Push{.0018f};
    float Calm{2.f};    // how fast a swing dies down, by the second
    float Flutter{.30f};
    float Breeze{16.f};
    float Taken{.8f};   // so much of the body's way the cloth is simply taken along
    float Aside{14.f};  // how fast a swing to the side dies down, else each step wags it
    float Turned{.5f};  // so much of a turn it is taken along
    float Turns{.22f};  // so many seconds behind it
    float Trails{.4f};  // but never further than this, radians
    float Sprint{2.4f};  // so much harder the wind takes it once somebody sprints, a jog only lets it float
    float Lifted{.6f};  // and so much of its weight it loses then
    float High{.66f};   // 1: may fly up straight, 0: hangs straight down. Of the length, how far below where it hangs is 1 - this
};

// What is worn below, three points for each triangle, as it stands in the files
struct Armor
{
    std::vector<V> P;
    std::vector<uint8_t> IsLoose; // for each triangle, 1: shoulder plates and sleeves, cloth goes in below them
    std::vector<V> Low;           // the points of what is worn on the legs
};

// How thick the legs are behind: thigh above and below, calf above and below
struct Legs
{
    float R[4]{9.f, 7.f, 7.f, 5.8f};
    static constexpr V Line(int i) { return i == 0 ? V{6.5f, -1.f, 66.f} : i == 1 ? V{9.2f, .5f, 37.f} : i == 2 ? V{9.2f, -.5f, 36.f} : V{11.f, -3.5f, 9.f}; }
    static Legs Of(const std::vector<V>& acLow)
    {
        Legs legs;
        std::vector<float> thick[4];
        for (const V& at : acLow)
        {
            if (at.z > 66.f || at.z < 10.f)
                continue;
            const V p{std::abs(at.x), at.y, at.z};
            const int k = p.z > 36.5f ? 0 : 2;
            const V a = Line(k), ab = Line(k + 1) - a;
            const float t = std::clamp(Dot(p - a, ab) / Dot(ab, ab), 0.f, 1.f);
            const V d = p - (a + ab * t);
            const float l = Long(d);
            if (d.y < -.5f * l)
                thick[k + (t > .5f)].push_back(l);
        }
        for (int k = 0; k < 4; ++k)
            if (thick[k].size() > 20)
            {
                const size_t n = thick[k].size() * 98 / 100;
                std::nth_element(thick[k].begin(), thick[k].begin() + n, thick[k].end());
                legs.R[k] = std::clamp(thick[k][n] + .4f, legs.R[k], legs.R[k] + 5.f);
            }
        return legs;
    }
};

// Seen from the line of the shoulders and the back
inline V Inside(const V& p)
{
    if (p.z >= 101.f)
        return {std::clamp(p.x, -12.f, 12.f), -3.f, 104.f};
    return {0.f, -2.f, p.z};
}
inline bool Through(const V& s, const V& d, const V& a, const V& b, const V& c, float& t)
{
    const V e = b - a, f = c - a, h = Cross(d, f);
    const float k = Dot(e, h);
    if (std::abs(k) < 1e-7f)
        return false;
    const V q = s - a;
    const float u = Dot(q, h) / k;
    if (u < 0.f || u > 1.f)
        return false;
    const V r = Cross(q, e);
    const float v = Dot(d, r) / k;
    if (v < 0.f || u + v > 1.f)
        return false;
    t = Dot(f, r) / k;
    return t > 0.f;
}

// How far out of the body the clothes go in the direction of a point. aWide: also so far around it
class Reach
{
public:
    explicit Reach(const Armor& acArmor, bool aOver) : m_armor(acArmor), m_isOver(aOver) {}
    // How far beyond the point, below 0: inside of it. Below -50: nothing there
    float operator()(const V& p, const V* apAround, int aAround)
    {
        const V s = Inside(p);
        const float cFar = Long(p - s) + 12.f;
        m_near.clear();
        const V cEnd = Unit(p - s) * cFar;
        float wide = 0.f;
        for (int i = 0; i < aAround; ++i)
            wide = std::max(wide, Long(apAround[i] - p));
        for (size_t i = 0; i + 2 < m_armor.P.size(); i += 3)
        {
            // the middle of the triangle against the stretch the rays go through
            const V m = (m_armor.P[i] + m_armor.P[i + 1] + m_armor.P[i + 2]) * (1.f / 3.f), q = m - s;
            const float t = std::clamp(Dot(q, cEnd) / (cFar * cFar), 0.f, 1.f), r = wide + 5.f;
            const V e = q - cEnd * t;
            if (Dot(e, e) < r * r)
                m_near.push_back(static_cast<int>(i));
        }
        float most = -100.f;
        for (int i = -1; i < aAround; ++i)
        {
            const V at = i < 0 ? p : apAround[i], from = Inside(at);
            const float l = Long(at - from), h = One(from, Unit(at - from), l + 12.f);
            if (h >= 0.f)
                most = std::max(most, h - l);
        }
        return most;
    }

private:
    float One(const V& s, const V& d, float aFar)
    {
        float body = -1.f;
        m_hits.clear();
        for (int i : m_near)
        {
            float t;
            if (!Through(s, d, m_armor.P[i], m_armor.P[i + 1], m_armor.P[i + 2], t) || t > aFar)
                continue;
            if (m_isOver || !m_armor.IsLoose[i / 3])
                body = std::max(body, t);
            else
                m_hits.push_back(t);
        }
        if (m_hits.empty())
            return body;
        // plates that lie flat on the body belong to it, below those that stand off there is room for the cloth
        std::sort(m_hits.begin(), m_hits.end());
        float at = body >= 0.f ? body : m_hits[0];
        for (float t : m_hits)
        {
            if (t - at > kGap && at > 4.f)
                break;
            at = std::max(at, t);
        }
        return at;
    }
    static constexpr float kGap = 4.2f;
    const Armor& m_armor;
    bool m_isOver;
    std::vector<int> m_near;
    std::vector<float> m_hits;
};

// A piece that only lies on the armor (the cloth tied in front): how far each of its points goes out or in
inline void Lay(const Armor& acArmor, bool aOver, const std::vector<V>& acPoints, float aRoom, std::vector<V>& aFit)
{
    Reach reach(acArmor, aOver);
    const size_t n = acPoints.size();
    std::vector<float> by(n, -100.f), smooth(n);
    for (size_t i = 0; i < n; ++i)
    {
        const V& p = acPoints[i];
        const V s = Inside(p), o = Unit(p - s), x = Unit(Cross(o, {0.f, .2f, 1.f}), {1.f, 0.f, 0.f}), y = Cross(o, x);
        const V around[4]{p + x * 1.6f, p - x * 1.6f, p + y * 1.6f, p - y * 1.6f};
        const float h = reach(p, around, 4);
        if (h > -50.f)
            by[i] = std::clamp(h + aRoom, -7.f, 9.f);
    }
    // like its neighbors, but never into the armor
    for (size_t i = 0; i < n; ++i)
    {
        float sum = 0.f, w = 0.f;
        for (size_t j = 0; j < n; ++j)
            if (by[j] > -50.f)
            {
                const V d = acPoints[i] - acPoints[j];
                const float k = std::exp(-Dot(d, d) / 18.f) + 1e-6f;
                sum += by[j] * k, w += k;
            }
        smooth[i] = w > 0.f ? sum / w : 0.f;
    }
    aFit.resize(n);
    for (size_t i = 0; i < n; ++i)
        aFit[i] = Unit(acPoints[i] - Inside(acPoints[i])) * std::max(smooth[i], by[i] > -50.f ? by[i] - .5f : smooth[i]);
}

// Something carried on the back or at the hip, such as a sheathed sword or a quiver: cloth lies over it. Known by how high its
// outer side is over a flat grid along it and across it, already wider than it is, because cloth between two points is straight
struct Carried
{
    static constexpr float kCell = 2.f, kNone = -1e6f;
    Place Stands; // x along it, y across, z away from the body, in the space of the node it hangs on
    float Low[2]{};
    int N[2]{};
    std::vector<float> High;

    // Three points for each triangle and the way out, both in the space of its node. No High: nothing to lie over
    static Carried Of(const std::vector<V>& acTriangles, const V& acOut)
    {
        Carried o;
        if (acTriangles.size() < 3)
            return o;
        V low = acTriangles[0], high = low;
        for (const V& p : acTriangles)
        {
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
        const V cSize = high - low;
        const V cLong = cSize.y >= cSize.x && cSize.y >= cSize.z ? V{0.f, 1.f, 0.f} : cSize.x >= cSize.z ? V{1.f, 0.f, 0.f} : V{0.f, 0.f, 1.f};
        const V cOut = acOut - cLong * Dot(acOut, cLong);
        if (Long(cOut) < .3f || std::max({cSize.x, cSize.y, cSize.z}) > 200.f)
            return o;
        const V z = Unit(cOut), y = Cross(z, cLong);
        const float cTurn[9]{cLong.x, y.x, z.x, cLong.y, y.y, z.y, cLong.z, y.z, z.z};
        std::copy(cTurn, cTurn + 9, o.Stands.Turn);
        const Place cBack = o.Stands.Back();
        std::vector<V> points;
        for (size_t i = 0; i + 2 < acTriangles.size(); i += 3)
        {
            const V a = cBack * acTriangles[i], b = cBack * acTriangles[i + 1] - a, c = cBack * acTriangles[i + 2] - a;
            const int n = std::clamp(static_cast<int>(std::max({Long(b), Long(c), Long(c - b)}) / 1.5f) + 1, 1, 60);
            for (int j = 0; j <= n; ++j)
                for (int k = 0; k + j <= n; ++k)
                    points.push_back(a + b * (static_cast<float>(j) / n) + c * (static_cast<float>(k) / n));
        }
        constexpr float kAlong = 6.f, kAcross = 5.f, kDown = 9.f; // so much wider on each side, and from there on it slopes down
        float to[2]{-1e9f, -1e9f};
        o.Low[0] = o.Low[1] = 1e9f;
        for (const V& p : points)
        {
            o.Low[0] = std::min(o.Low[0], p.x), o.Low[1] = std::min(o.Low[1], p.y);
            to[0] = std::max(to[0], p.x), to[1] = std::max(to[1], p.y);
        }
        const float cMore[2]{kAlong + kDown, kAcross + kDown};
        for (int i = 0; i < 2; ++i)
        {
            o.Low[i] -= cMore[i] + kCell;
            o.N[i] = static_cast<int>((to[i] + cMore[i] - o.Low[i]) / kCell) + 3;
        }
        std::vector<float> own(static_cast<size_t>(o.N[0]) * o.N[1], kNone);
        for (const V& p : points)
        {
            float& at = own[static_cast<size_t>((p.x - o.Low[0]) / kCell + .5f) * o.N[1] + static_cast<size_t>((p.y - o.Low[1]) / kCell + .5f)];
            at = std::max(at, p.z);
        }
        o.High.assign(own.size(), kNone);
        const int cA = static_cast<int>(cMore[0] / kCell), cB = static_cast<int>(cMore[1] / kCell);
        for (int i = 0; i < o.N[0]; ++i)
            for (int j = 0; j < o.N[1]; ++j)
            {
                const float h = own[i * o.N[1] + j];
                if (h <= kNone)
                    continue;
                for (int a = std::max(0, i - cA); a <= std::min(o.N[0] - 1, i + cA); ++a)
                    for (int b = std::max(0, j - cB); b <= std::min(o.N[1] - 1, j + cB); ++b)
                    {
                        const float x = std::max(0.f, std::abs(a - i) * kCell - kAlong), y = std::max(0.f, std::abs(b - j) * kCell - kAcross), d = std::sqrt(x * x + y * y);
                        if (d < kDown)
                            o.High[a * o.N[1] + b] = std::max(o.High[a * o.N[1] + b], h - d * .9f);
                    }
            }
        return o;
    }
    // How high it is there
    float At(float aX, float aY) const
    {
        const float x = (aX - Low[0]) / kCell, y = (aY - Low[1]) / kCell;
        if (x < 0.f || y < 0.f || x >= N[0] - 1.f || y >= N[1] - 1.f)
            return kNone;
        const int i = static_cast<int>(x), j = static_cast<int>(y);
        const float* p = &High[i * N[1] + j];
        const float u = x - i, v = y - j;
        if (p[0] <= kNone || p[1] <= kNone || p[N[1]] <= kNone || p[N[1] + 1] <= kNone)
            return kNone;
        return (p[0] * (1.f - v) + p[1] * v) * (1.f - u) + (p[N[1]] * (1.f - v) + p[N[1] + 1] * v) * u;
    }
};

class Cape
{
public:
    struct Load { Place Node; const Carried* pIts; };
    std::vector<Load> Loads;     // set anew before each Step
    int Rows{}, Columns{};
    std::vector<V> Rest;         // in the file's stance
    std::vector<uint8_t> Host;   // Bone that carries it when it is pinned
    std::vector<V> Skin;         // the armor's surface below each point, same stance; x > 1e8: none known
    std::vector<V> Out;          // away from the body there
    std::vector<float> Room;     // how far off the surface the folds need the sheet to be
    std::vector<float> Front;    // so far before the back it hangs in the file, only the covenant's cape does
    float Pleats{3.f};
    Legs Leg;
    Feel How;
    std::vector<V> At, Was, Now; // Now: turned out, after smoothing
    std::vector<V> Fit;          // how far the armor worn pushes the point out

    int I(int r, int c) const { return r * Columns + c; }

    void Setup(int aRows, int aColumns, const V* apRest, float aPleats)
    {
        Rows = aRows, Columns = aColumns, Pleats = aPleats;
        Rest.assign(apRest, apRest + aRows * aColumns);
        Fit.assign(Rest.size(), {});
        Skin.assign(Rest.size(), {1e9f, 0, 0});
        Out.assign(Rest.size(), {0, -1, 0});
        Room.assign(Rest.size(), 1.f);
        Host.assign(Rest.size(), kSpine2);
        for (int r = 0; r < Rows; ++r)
            for (int c = 0; c < Columns; ++c)
            {
                const V& p = Rest[I(r, c)];
                Host[I(r, c)] = r < 2 ? (std::abs(p.x) > 11.f && r == 0 ? (p.x < 0 ? kLClav : kRClav) : kSpine2) : p.z > 88.f ? kSpine2 : p.z > 76.f ? kSpine1 : kPelvis;
                const float s = std::min(1.f, r / (Rows * .45f));
                Room[I(r, c)] = .8f + Pleats * s * s * (3.f - 2.f * s);
            }
        Front.assign(Rest.size(), 0.f);
        for (size_t i = 0; i < Rest.size(); ++i)
            Front[i] = std::max(0.f, Rest[i].y + 4.f + Room[i] * .5f);
        Ropes();
        m_isNew = true;
    }
    // After Fit changed: the lengths of the cloth follow the new shape of its upper edge
    void Ropes()
    {
        m_links.clear();
        const auto cLink = [&](int a, int b, float aStiff) { m_links.push_back({a, b, Long(Fitted(a) - Fitted(b)), aStiff}); };
        for (int r = 0; r < Rows; ++r)
            for (int c = 0; c < Columns; ++c)
            {
                if (r + 1 < Rows) cLink(I(r, c), I(r + 1, c), 1.f);
                if (c + 1 < Columns) cLink(I(r, c), I(r, c + 1), .85f);
                if (r + 1 < Rows && c + 1 < Columns) cLink(I(r, c), I(r + 1, c + 1), .35f), cLink(I(r, c + 1), I(r + 1, c), .35f);
                if (r + 2 < Rows) cLink(I(r, c), I(r + 2, c), .22f);
                if (c + 2 < Columns) cLink(I(r, c), I(r, c + 2), .30f);
            }
        m_far.assign(Rest.size(), 0.f);
        for (int c = 0; c < Columns; ++c)
            for (int r = 2; r < Rows; ++r)
                m_far[I(r, c)] = m_far[I(r - 1, c)] + Long(Fitted(I(r, c)) - Fitted(I(r - 1, c)));
    }
    static float Ask(Reach& aReach, const V& p, const V* apSteps, int aSteps)
    {
        V around[14];
        for (int i = 0; i < aSteps; ++i)
            around[i] = p + apSteps[i];
        return aReach(p, around, aSteps);
    }
    // Its upper edge onto what is worn, and what lies below the rest of it
    void Dress(const Armor& acArmor, bool aOver)
    {
        Reach reach(acArmor, aOver);
        Leg = Legs::Of(acArmor.Low);
        const size_t n = Rest.size();
        std::vector<float> by(n, -100.f);
        std::vector<V> top(n);
        const int cMid = Columns / 2;
        std::vector<float> at(Columns);
        for (int r = 0; r < Rows; ++r)
            for (int j = 0; j < Columns; ++j)
            {
                const int c = cMid + (j % 2 ? -(j + 1) / 2 : j / 2); // from the middle to both sides
                const int i = I(r, c);
                at[c] = static_cast<float>(c);
                Skin[i] = {1e9f, 0.f, 0.f};
                Fit[i] = {};
                top[i] = Rest[i];
                if (Rest[i].z < 66.f)
                    continue;
                V around[14];
                int m = 0;
                for (int a = -1; a <= 1; ++a)
                    for (int b = -1; b <= 1; ++b)
                        if ((a || b) && r + a >= 0 && r + a < Rows && c + b >= 0 && c + b < Columns && (r < kPinned || a == 0 || b == 0))
                            around[m++] = (Rest[I(r + a, c + b)] - Rest[i]) * .5f;
                if (r < 5)
                    for (int b = -1; b <= 1; b += 2) // ridges on the back are narrower than the columns are apart
                        if (c + b >= 0 && c + b < Columns)
                            for (float f : {.13f, .26f, .38f})
                                around[m++] = (Rest[I(r, c + b)] - Rest[i]) * f;
                float h = Ask(reach, Rest[i], around, m);
                // A big shoulder plate in the way: fastened further in, between the neck and the plate, instead of standing up over it
                if (r < kPinned && h + Room[i] > kLift && c != cMid)
                {
                    float least = h;
                    for (float in = .25f; in <= 2.1f; in += .25f)
                    {
                        const float u = c < cMid ? c + in : c - in;
                        if (std::abs(u - at[c < cMid ? c + 1 : c - 1]) < .38f || (u - at[c < cMid ? c + 1 : c - 1]) * (c - cMid) <= 0.f)
                            break; // the next one is there
                        const int k = std::min(static_cast<int>(u), Columns - 2);
                        const V p = Rest[I(r, k)] + (Rest[I(r, k + 1)] - Rest[I(r, k)]) * (u - k);
                        const float g = Ask(reach, p, around, m);
                        if (g < -50.f || g > least - .4f)
                            continue;
                        least = h = g, top[i] = p, at[c] = u;
                        if (g + Room[i] <= kLift)
                            break;
                    }
                }
                const V s = Inside(top[i]), o = Unit(top[i] - s, {0.f, -1.f, 0.f});
                if (h < -50.f)
                    continue;
                Skin[i] = top[i] + o * h;
                Out[i] = o;
                by[i] = std::clamp(h + Room[i], -8.f, 10.f);
            }
        for (int r = 0; r < kPinned; ++r)
            for (int c = 0; c < Columns; ++c)
            {
                float sum = 0.f, w = 0.f;
                for (int b = -1; b <= 1; ++b)
                    if (c + b >= 0 && c + b < Columns && by[I(r, c + b)] > -50.f)
                        sum += by[I(r, c + b)] * (b ? 1.f : 2.f), w += b ? 1.f : 2.f;
                const float d = w > 0.f ? std::max(sum / w, by[I(r, c)] > -50.f ? by[I(r, c)] : -100.f) : 0.f;
                const V& p = top[I(r, c)];
                Fit[I(r, c)] = p + Unit(p - Inside(p), {0.f, -1.f, 0.f}) * d - Rest[I(r, c)];
            }
        // the rest hangs from there
        for (int r = kPinned; r < Rows; ++r)
            for (int c = 0; c < Columns; ++c)
                Fit[I(r, c)] = Fit[I(kPinned - 1, c)] * (1.f - static_cast<float>(r - kPinned + 1) / (Rows - kPinned));
        Ropes();
        m_isNew = true;
    }
    V Fitted(int i) const { return Rest[i] + Fit[i]; }
    void Restart() { m_isNew = true; }

    void Step(const World& w)
    {
        const size_t n = Rest.size();
        const float cSize = w.On[kSpine2].Scale;
        m_pin.resize(n);
        const V cJoint{-13.f, -5.2f, 106.5f};
        const Place &cCollar = w.On[kLClav], &cArm = w.On[kLArm];
        for (int i = 0; i < 9; ++i)
            m_shoulder.Turn[i] = cCollar.Turn[i] * .4f + cArm.Turn[i] * .6f;
        float* t = m_shoulder.Turn;
        const V a = Unit({t[0], t[1], t[2]}), b = Unit(V{t[3], t[4], t[5]} - a * Dot(a, {t[3], t[4], t[5]})), c = Cross(a, b);
        t[0] = a.x, t[1] = a.y, t[2] = a.z, t[3] = b.x, t[4] = b.y, t[5] = b.z, t[6] = c.x, t[7] = c.y, t[8] = c.z;
        m_shoulder.Scale = cCollar.Scale;
        m_shoulder.At = {};
        m_shoulder.At = cCollar * cJoint - m_shoulder * cJoint;
        m_isSide = Host[0] == kLShoulder;
        for (size_t i = 0; i < n; ++i)
            m_pin[i] = Held(w, i) * Fitted(static_cast<int>(i));
        m_loads.clear();
        for (const Load& load : Loads)
        {
            const Place cOn = load.Node * load.pIts->Stands;
            m_loads.push_back({cOn, cOn.Back(), load.pIts});
        }
        // the seam stays on the shoulders, what is fastened below it goes out over what is carried
        for (int c = 0; !m_loads.empty() && c < Columns; ++c)
        {
            V& p = m_pin[I(kPinned - 1, c)];
            const V by = Over(p, 2.4f * cSize);
            const float l = Long(by);
            p += l > 13.f * cSize ? by * (13.f * cSize / l) : by;
        }
        V top; // the middle of its upper edge, one shoulder alone swings to and fro
        for (int c = 0; c < Columns; ++c)
            top += m_pin[c] * (1.f / Columns);
        const V jump = m_isNew ? V{} : top - m_top;
        const float cJump = Long(jump);
        if (!m_isNew && At.size() == n && cJump > 60.f && cJump < 400.f && cJump > 3500.f * std::max(w.Seconds, .001f))
        {
            // put somewhere else: the cloth comes along as it is
            for (size_t i = 0; i < n; ++i)
                At[i] += jump, Was[i] += jump, m_pinWas[i] += jump;
            m_top = top;
            m_speed = {};
        }
        else if (m_isNew || cJump > 250.f || At.size() != n)
        {
            At = Was = m_pin;
            m_isNew = false;
            m_speed = {};
            m_top = top;
            m_back = {};
        }
        const float cAll = std::clamp(w.Seconds, .001f, .1f);
        // Turning around takes the cloth along as well, left behind it would wind itself around the legs. The hips also swing with
        // each step, 13 degrees to both sides in a run, that mustn't wag it: it goes along with where the figure faces on the whole
        {
            const V now = w.On[kPelvis].Rotated({0.f, -1.f, 0.f});
            const V cHipWas = m_hip;
            m_turning = std::max(0.f, m_turning - cAll * 1.5f);
            if (now.x * now.x + now.y * now.y > .16f)
            {
                if (m_back.x == 0.f && m_back.y == 0.f)
                    m_back = Unit(V{now.x, now.y, 0.f});
                else
                {
                    const float by = std::atan2(m_back.x * now.y - m_back.y * now.x, m_back.x * now.x + m_back.y * now.y);
                    m_turning = std::max(m_turning, std::clamp((std::abs(by) - .3f) / .25f, 0.f, 1.f));
                    const float cBeyond = by - std::clamp(by, -How.Trails, How.Trails), cSlow = (by - cBeyond) * (1.f - std::exp(-cAll / How.Turns));
                    const auto cTurn = [](V& p, const V& acAround, float c, float s) { const float x = p.x - acAround.x, y = p.y - acAround.y; p.x = acAround.x + x * c - y * s, p.y = acAround.y + x * s + y * c; };
                    cTurn(m_back, {}, std::cos(cBeyond + cSlow), std::sin(cBeyond + cSlow));
                    if (const float a = cBeyond + cSlow * How.Turned; std::abs(a) > 1e-5f)
                    {
                        const float c = std::cos(a), s = std::sin(a);
                        for (size_t i = 0; i < n; ++i)
                            cTurn(At[i], cHipWas, c, s), cTurn(Was[i], cHipWas, c, s);
                        if (std::abs(a) > .5f && m_pinWas.size() == n) // turned at a stroke: also where it hangs
                            for (size_t i = 0; i < n; ++i)
                                cTurn(m_pinWas[i], cHipWas, c, s);
                    }
                }
            }
            m_hip = w.On[kPelvis].At;
        }
        const int cParts = std::max(1, static_cast<int>(std::ceil(cAll / .0185f)));
        const float dt = cAll / cParts;
        const V cFrom = m_top, cTo = top;
        std::vector<V>& was = m_pinWas;
        if (was.size() != n)
            was = m_pin;
        for (int s = 1; s <= cParts; ++s)
        {
            m_goal.resize(n);
            const float t = static_cast<float>(s) / cParts;
            for (size_t i = 0; i < n; ++i)
                m_goal[i] = was[i] + (m_pin[i] - was[i]) * t;
            Part(w, dt, w.Time - cAll + dt * s, (cTo - cFrom) * (1.f / cAll), cSize, 1.f - t, cAll);
        }
        was = m_pin;
        m_top = cTo;
        Shape(cSize);
    }
    // Where point i is and how it is turned, against how it lies in the file
    const Place& Turned(int i) const { return m_out[i]; }

private:
    struct Loaded { Place On, Back; const Carried* pIts; };
    std::vector<Loaded> m_loads;
    // How far out a point has to go to lie on what is carried
    V Over(const V& p, float aRoom, float aDeep = 22.f) const
    {
        V by;
        for (const Loaded& load : m_loads)
        {
            const V q = load.Back * (p + by);
            const float h = load.pIts->At(q.x, q.y);
            if (h <= Carried::kNone)
                continue;
            const float d = h + aRoom / load.On.Scale - q.z;
            if (d > 0.f && d < aDeep)
                by += load.On.Rotated({0.f, 0.f, d * load.On.Scale});
        }
        return by;
    }
    const Place& Held(const World& w, size_t i) const { return Host[i] == kLShoulder ? m_shoulder : w.On[Host[i]]; }
    Place m_shoulder;
    struct Link { int A, B; float Long, Stiff; };
    std::vector<Link> m_links;
    std::vector<float> m_far;
    std::vector<V> m_pin, m_pinWas, m_goal, m_push;
    std::vector<Place> m_out;
    V m_top, m_speed, m_back, m_hip;
    std::vector<uint8_t> m_lost; // on its way home, right through what is in the way
    float m_still{}, m_wound{}, m_tucked{}, m_turning{}, m_run{}; // m_turning: 1 while it whirls around, m_run: 1 in a sprint
    bool m_isNew{true}, m_isSide{}; // over the left shoulder only

    static constexpr int kPinned = 2;
    static constexpr float kLift = 3.6f;

    static float Wave(float a) { return std::sin(a) + .5f * std::sin(a * 1.71f + 1.3f) + .3f * std::sin(a * 2.63f + 4.1f); }

    void Part(const World& w, float dt, float aTime, const V& acSpeed, float aSize, float aLeft, float aAll)
    {
        // the air: the figure's own way through it, and a little of its own
        m_speed += (acSpeed - m_speed) * std::min(1.f, dt * 12.f);
        const float cFast = Long(m_speed);
        const V cFlow = m_speed * -1.f;
        const float cGust = How.Breeze * (.6f + .4f * Wave(aTime * .37f)) + How.Flutter * cFast * std::min(1.f, cFast / 300.f);
        const V cBack = w.On[kPelvis].Rotated({0.f, -1.f, 0.f});
        const V cSide = w.On[kPelvis].Rotated({1.f, 0.f, 0.f});
        // a jog lets it float, a sprint blows it out. A dash or a roll is over before the wind has it
        m_run += (std::clamp((std::sqrt(acSpeed.x * acSpeed.x + acSpeed.y * acSpeed.y) - 375.f) / 85.f, 0.f, 1.f) - m_run) * (1.f - std::exp(-dt * 5.f));
        const float cBoost = std::max(1.f + .45f * std::clamp((cFast - 400.f) / 180.f, 0.f, 1.f), 1.f + (How.Sprint - 1.f) * m_run);
        const float cBeat = 2.6f + cFast * .021f; // slow when standing, quick when running
        // The cloth is taken along by the body for the most part: it feels the wind of a run, not so much the jolt of its start
        const V cAcross = Unit(V{m_back.y, -m_back.x, 0.f}), cSway = cAcross * (Dot(acSpeed, cAcross) * (1.f - How.Taken)); // all of the way aside
        const V cAlong{acSpeed.x * How.Taken + cSway.x, acSpeed.y * How.Taken + cSway.y, acSpeed.z * How.Taken * .5f};
        m_push.assign(At.size(), {});
        for (int r = kPinned; r < Rows; ++r)
            for (int c = 0; c < Columns; ++c)
            {
                const int i = I(r, c);
                const V across = At[I(r, std::min(c + 1, Columns - 1))] - At[I(r, std::max(c - 1, 0))];
                const V down = At[I(std::min(r + 1, Rows - 1), c)] - At[I(r - 1, c)];
                const V n = Unit(Cross(across, down), cBack);
                const float d = static_cast<float>(r) / (Rows - 1), u = static_cast<float>(c) / (Columns - 1) - .5f;
                const float g = cGust * (.25f + .75f * d);
                const V gust = n * (g * .8f * Wave(aTime * cBeat - d * 4.2f + u * 2.4f)) + cBack * (g * .5f * Wave(aTime * cBeat * .43f + u * 3.1f + 2.f)) + cSide * (g * .35f * Wave(aTime * cBeat * .31f + d * 2.f));
                const V v = (At[i] - Was[i]) * (1.f / dt) + cAlong;
                const V rel = (w.Wind + gust - v) * cBoost;
                (void)cFlow;
                const float into = Dot(rel, n);
                V a = n * (How.Push * into * std::abs(into)) + (rel - n * into) * .15f;
                const float l = Long(a), cMost = How.Weight * 3.2f;
                m_push[i] = l > cMost ? a * (cMost / l) : a;
            }
        // Standing still for a while it finds its way back to how it should hang, whatever a fight or a roll did to it
        m_still = cFast < 45.f && w.On[kSpine2].Turn[8] > .75f ? m_still + dt : 0.f;
        // or wound around the legs
        const V &cHemA = At[I(Rows - 1, 0)], &cHemB = At[I(Rows - 1, Columns - 1)];
        m_wound = Dot(cHemB - cHemA, cSide) * (Rest.back().x - Rest[I(Rows - 1, 0)].x) < 0.f && w.On[kSpine2].Turn[8] > .75f ? m_wound + dt : 0.f;
        // or a corner of the hem is tucked in: two neighbors stay the wrong way round
        bool isTucked = false;
        for (int r = Rows / 2; r < Rows && !isTucked; ++r)
            for (int c = 0; c + 1 < Columns && !isTucked; ++c)
            {
                const float want = Rest[I(r, c + 1)].x - Rest[I(r, c)].x;
                isTucked = Dot(At[I(r, c + 1)] - At[I(r, c)], cSide) * want < .05f * want * want * aSize;
            }
        m_tucked = isTucked && m_turning <= 0.f && w.On[kSpine2].Turn[8] > .75f ? m_tucked + dt : std::max(0.f, m_tucked - dt * 2.f);
        const float cUntuck = std::clamp((m_tucked - .4f) / .4f, 0.f, 1.f);
        const float cHome = std::max(std::clamp((m_still - .7f) / 1.5f, 0.f, 1.f), std::clamp((m_wound - .4f) / .6f, 0.f, 1.f)) * (m_wound > .8f ? 5.f : 1.6f) * dt;
        const float cWeight = w.IsInWater ? How.Weight * .12f : How.Weight * (1.f - How.Lifted * m_run);
        const float cAside = 1.f - std::exp(-How.Aside * (1.f - m_turning) * dt);
        const float cKeep = std::exp(-(w.IsInWater ? 5.f : How.Calm) * dt);
        m_lost.assign(At.size(), 0);
        const bool cIsStuck = m_still > 1.6f || m_wound > .8f;
        // Home is on top of what is carried there. Below it the cloth would be on its way through the blade for as long as they stand
        const bool cIsLoaded = !m_loads.empty() && (cHome > 0.f || cUntuck > 0.f || m_still > 1.6f);
        for (size_t i = 0; i < At.size(); ++i)
        {
            if (static_cast<int>(i) < kPinned * Columns)
            {
                Was[i] = At[i] = m_goal[i];
                continue;
            }
            V v = (At[i] - Was[i]) * cKeep;
            v -= cAcross * (Dot(v, cAcross) * cAside);
            const float l = Long(v), cMost = 2600.f * dt;
            if (l > cMost)
                v = v * (cMost / l);
            Was[i] = At[i] = At[i] + cAlong * dt;
            const V cGoal = cIsLoaded ? m_goal[i] + Over(m_goal[i], Room[i] * aSize * .8f + 1.2f * aSize, 60.f) : m_goal[i];
            if (cHome > 0.f)
            {
                // only what is far off, the breeze stays
                const V to = cGoal - At[i];
                const float l = Long(to), cOff = l - 14.f * aSize;
                if (cOff > 0.f)
                {
                    const V by = to * (cOff / l * cHome);
                    At[i] += by, Was[i] += by;
                    m_lost[i] = cIsStuck && cOff > 6.f * aSize;
                }
            }
            if (cUntuck > 0.f || m_still > 1.6f)
            {
                const float aside = Dot(cGoal - At[i], cAcross), off = std::abs(aside) - 6.f * aSize;
                if (off > 0.f)
                {
                    const V by = cAcross * (std::copysign(off, aside) * std::max(cUntuck, .4f) * 5.f * dt);
                    At[i] += by, Was[i] += by;
                    m_lost[i] |= off > 3.f * aSize;
                }
            }
            At[i] += v + (m_push[i] + V{0.f, 0.f, -cWeight}) * (dt * dt);
        }
        for (int round = 0; round < w.Rounds; ++round)
        {
            for (const Link& k : m_links)
            {
                const bool a = k.A >= kPinned * Columns, b = k.B >= kPinned * Columns;
                if (!a && !b)
                    continue;
                const V d = At[k.B] - At[k.A];
                const float l = Long(d), want = k.Long * aSize;
                if (l < 1e-4f)
                    continue;
                const V by = d * ((l - want) / l * k.Stiff * (a && b ? .5f : 1.f) * (m_lost[k.A] || m_lost[k.B] ? .2f : 1.f));
                if (a) At[k.A] += by;
                if (b) At[k.B] -= by;
            }
            // never longer than it is, seen from where it hangs
            for (int r = kPinned; r < Rows; ++r)
                for (int c = 0; c < Columns; ++c)
                {
                    const V& top = At[I(kPinned - 1, c)];
                    V& p = At[I(r, c)];
                    const V d = p - top;
                    const float l = Long(d), cMost = m_far[I(r, c)] * aSize * 1.03f;
                    if (l > cMost)
                        p = top + d * (cMost / l);
                }
            if (round % 2 == 1 || round + 1 == w.Rounds)
                KeepOff(w, aSize);
        }
        (void)aLeft, (void)aAll;
    }

    static void Off(V& p, V& was, const V& to)
    {
        // what is pushed out also loses some of its way along: cloth doesn't slide on cloth
        const V by = to - p;
        p = to;
        was += by * .9f;
        was += (p - was) * .12f;
    }

    void KeepOff(const World& w, float aSize)
    {
        const auto cAt = [&](Bone b, float x, float y, float z) { return w.On[b] * V{x, y, z}; };
        struct Pill { V A, B; float RA, RB; };
        // how the figure stands in the files: hips at 68, knees 36, ankles 7; feet 4 to 7 apart from the middle
        const Pill cPills[] = {
            {cAt(kLThigh, -6.5f, -1.f, 66.f), cAt(kLThigh, -9.2f, .5f, 37.f), Leg.R[0], Leg.R[1]},
            {cAt(kRThigh, 6.5f, -1.f, 66.f), cAt(kRThigh, 9.2f, .5f, 37.f), Leg.R[0], Leg.R[1]},
            {cAt(kLCalf, -9.2f, -.5f, 36.f), cAt(kLCalf, -11.f, -3.5f, 9.f), Leg.R[2], Leg.R[3]},
            {cAt(kRCalf, 9.2f, -.5f, 36.f), cAt(kRCalf, 11.f, -3.5f, 9.f), Leg.R[2], Leg.R[3]},
            {cAt(kLFoot, -11.f, -4.f, 5.f), cAt(kLFoot, -13.5f, 9.f, 3.f), 5.5f, 4.f},
            {cAt(kRFoot, 11.f, -4.f, 5.f), cAt(kRFoot, 13.5f, 9.f, 3.f), 5.5f, 4.f},
            {cAt(kLThigh, -9.f, 0.f, 40.f), cAt(kRThigh, 9.f, 0.f, 40.f), Leg.R[1] - 1.f, Leg.R[1] - 1.f}, // nothing gets between the legs
            {cAt(kLCalf, -10.f, -1.5f, 24.f), cAt(kRCalf, 10.f, -1.5f, 24.f), Leg.R[3] - .8f, Leg.R[3] - .8f},
            {cAt(kPelvis, -5.f, -1.f, 72.f), cAt(kPelvis, 5.f, -1.f, 72.f), 11.f, 11.f},
            {cAt(kLArm, m_isSide ? -13.f : -21.f, -4.5f, m_isSide ? 105.f : 98.f), cAt(kLArm, -31.f, -4.f, 88.f), m_isSide ? 9.f : 5.5f, m_isSide ? 7.f : 5.f},
            {cAt(kRArm, 21.f, -4.f, 98.f), cAt(kRArm, 31.f, -4.f, 88.f), 5.5f, 5.f},
        };
        const V cBack = w.On[kPelvis].Rotated({0.f, -1.f, 0.f});
        const V cHip = cAt(kPelvis, 0.f, 0.f, 70.f);
        // calves and feet as seen from behind
        constexpr float kFlat = 10.f, kSlope = 12.f, kFalls = .9f;
        const V cLeft = w.On[kPelvis].Rotated({1.f, 0.f, 0.f}), cUp = Cross(cLeft, cBack);
        struct Bump { float X, Z, Back; } bumps[14];
        {
            int k = 0;
            for (int i = 2; i < 6; ++i)
                for (int j = 0; j < (i < 4 ? 4 : 3); ++j)
                {
                    const float t = i < 4 ? j / 3.f : j / 2.f;
                    const V q = cPills[i].A + (cPills[i].B - cPills[i].A) * t;
                    bumps[k++] = {Dot(q, cLeft), Dot(q, cUp), Dot(q, cBack) + (cPills[i].RA + (cPills[i].RB - cPills[i].RA) * t) * aSize};
                }
        }
        const V cHead = cAt(kHead, 0.f, 0.f, 122.f);
        const V cUpBack = w.On[kSpine2].Rotated({0.f, -1.f, 0.f});
        const V cChest = cAt(kSpine2, 0.f, 0.f, 100.f);
        // Upright and not falling it never flies higher than this, also when somebody dashes off
        const float cUpright = w.On[kSpine2].Turn[8], cDown = std::clamp((-m_speed.z - 120.f) / 200.f, 0.f, 1.f);
        const float cHigh = How.High + (1.f - How.High) * std::max(cDown, std::clamp((.55f - cUpright) / .3f, 0.f, 1.f));
        for (int r = kPinned; r < Rows; ++r)
            for (int c = 0; c < Columns; ++c)
            {
                const int i = I(r, c);
                V& p = At[i];
                const float room = Room[i] * aSize;
                // the armor below it, as a plane that goes along with the back
                if (Skin[i].x < 1e8f)
                {
                    const Place& on = Held(w, i);
                    const V at = on * Skin[i], out = on.Rotated(Out[i]);
                    const float d = Dot(p - at, out) - room;
                    if (d < 0.f)
                        Off(p, Was[i], p - out * d);
                }
                if (!m_loads.empty() && !m_lost[i])
                    if (const V by = Over(p, room * .8f + 1.2f * aSize); by.x || by.y || by.z)
                        Off(p, Was[i], p + by);
                for (const Pill& k : cPills)
                {
                    if (m_lost[i])
                        break;
                    const V ab = k.B - k.A, ap = p - k.A;
                    const float t = std::clamp(Dot(ap, ab) / std::max(1e-3f, Dot(ab, ab)), 0.f, 1.f);
                    const V q = k.A + ab * t, d = p - q;
                    const float l = Long(d), cNeed = (k.RA + (k.RB - k.RA) * t) * aSize + room * .75f;
                    if (l < cNeed)
                    {
                        // out behind, never through to the front
                        V way = l > 1e-3f ? d * (1.f / l) : cBack;
                        const float b = Dot(way, cBack);
                        if (b < .15f && Front[i] <= 0.f)
                            way = Unit(way + cBack * (.15f - b + .25f), cBack);
                        Off(p, Was[i], q + way * cNeed);
                    }
                }
                // A heel is smaller than the points are apart: they already go out behind it when it comes near them
                if (Front[i] <= 0.f && !m_lost[i])
                {
                    const float x = Dot(p, cLeft), z = Dot(p, cUp), back = Dot(p, cBack);
                    float need = -1e9f;
                    for (const Bump& b : bumps)
                    {
                        const float u = x - b.X, v = z - b.Z, d = std::sqrt(u * u + v * v) - kFlat * aSize;
                        if (d < kSlope * aSize)
                            need = std::max(need, b.Back - std::max(0.f, d) * kFalls);
                    }
                    if (const float d = need + room * 1.2f - back; d > 0.f && d < 40.f * aSize)
                        Off(p, Was[i], p + cBack * d);
                }
                // it stays behind the body, also after a flip
                const float cUpper = std::clamp((static_cast<float>(r) - kPinned) / (Rows * .4f), 0.f, 1.f);
                const V plane = cChest + (cHip - cChest) * cUpper, way = Unit(cUpBack + (cBack - cUpBack) * cUpper, cBack);
                const float d = Dot(p - plane, way) - (3.f + room * .5f - Front[i]) * aSize;
                if (d < 0.f)
                    Off(p, Was[i], p - way * d);
                const V hang = p - At[I(kPinned - 1, c)];
                const float cLong = Long(hang), cOver = hang.z + cLong * (1.f - cHigh);
                if (cOver > 0.f && cHigh < .99f)
                {
                    // turned down around where it hangs
                    const float z = -cLong * (1.f - cHigh), flat = std::sqrt(std::max(0.f, cLong * cLong - z * z)), now = std::sqrt(hang.x * hang.x + hang.y * hang.y);
                    const float k = now > 1e-3f ? flat / now : 0.f;
                    const V to = At[I(kPinned - 1, c)] + V{hang.x * k, hang.y * k, z};
                    Off(p, Was[i], p + (to - p) * .3f);
                }
                const V h = p - cHead;
                const float l = Long(h);
                if (l < 11.f * aSize && l > 1e-3f)
                    Off(p, Was[i], cHead + h * (11.f * aSize / l));
                if (w.IsRiding)
                {
                    const V m = cAt(kPelvis, 0.f, -26.f, 47.f);
                    const V x = w.On[kPelvis].Rotated({1.f, 0.f, 0.f}), up{0.f, 0.f, 1.f}, along = Unit(Cross(up, x), cBack);
                    const V q = p - m;
                    const float a = Dot(q, x) / (21.f * aSize), b = Dot(q, along) / (62.f * aSize), e = q.z / (21.f * aSize), s = std::sqrt(a * a + b * b + e * e);
                    if (s < 1.f && s > 1e-3f)
                        Off(p, Was[i], m + q * (1.f / s));
                }
                if (p.z < w.Ground + 1.f)
                    Off(p, Was[i], {p.x, p.y, w.Ground + 1.f});
            }
    }

    // How each point is turned: along the cloth's width, down its length, and off it
    static void Axes(const std::vector<V>& p, int r, int c, int aRows, int aColumns, V* apTo)
    {
        const auto at = [&](int a, int b) { return p[a * aColumns + b]; };
        const V x = Unit(at(r, std::min(c + 1, aColumns - 1)) - at(r, std::max(c - 1, 0)), {1, 0, 0});
        const V d = at(std::min(r + 1, aRows - 1), c) - at(std::max(r - 1, 0), c);
        const V n = Unit(Cross(x, d), {0, 1, 0});
        apTo[0] = x, apTo[1] = n, apTo[2] = Cross(x, n);
    }
    void Shape(float aSize)
    {
        // a little smoothing for the eye, the points themselves stay
        Now = At;
        for (int r = kPinned; r < Rows; ++r)
            for (int c = 0; c < Columns; ++c)
            {
                V s = At[I(r, c)] * 4.f;
                float n = 4.f;
                const auto add = [&](int a, int b, float k) { if (a >= 0 && a < Rows && b >= 0 && b < Columns) s += At[I(a, b)] * k, n += k; };
                if (c > 0 && c + 1 < Columns) add(r, c - 1, 1.f), add(r, c + 1, 1.f);
                if (r + 1 < Rows) add(r - 1, c, 1.f), add(r + 1, c, 1.f);
                V& now = Now[I(r, c)];
                now = s * (1.f / n);
                if (!m_loads.empty())
                    now += Over(now, Room[I(r, c)] * aSize * .8f);
            }
        std::vector<V>& rest = m_goal;
        rest.resize(Rest.size());
        for (size_t i = 0; i < Rest.size(); ++i)
            rest[i] = Fitted(static_cast<int>(i));
        m_out.resize(Rest.size());
        for (int r = 0; r < Rows; ++r)
            for (int c = 0; c < Columns; ++c)
            {
                const int i = I(r, c);
                V a[3], b[3];
                Axes(rest, r, c, Rows, Columns, a);
                Axes(Now, r, c, Rows, Columns, b);
                Place& o = m_out[i];
                const float A[3][3] = {{a[0].x, a[0].y, a[0].z}, {a[1].x, a[1].y, a[1].z}, {a[2].x, a[2].y, a[2].z}}, B[3][3] = {{b[0].x, b[0].y, b[0].z}, {b[1].x, b[1].y, b[1].z}, {b[2].x, b[2].y, b[2].z}};
                for (int j = 0; j < 3; ++j)
                    for (int k = 0; k < 3; ++k)
                        o.Turn[j * 3 + k] = B[0][j] * A[0][k] + B[1][j] * A[1][k] + B[2][j] * A[2][k];
                o.Scale = aSize;
                o.At = Now[i] - o.Rotated(Rest[i]) * aSize;
            }
    }
};
} // namespace CapeSim
