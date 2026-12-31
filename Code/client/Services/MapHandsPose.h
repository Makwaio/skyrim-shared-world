#pragma once
// How somebody takes out a map or a scroll, opens it, writes on it and puts it away: where the paper is and where the hands go, second for second.
// Knows nothing of the game, so that it can be looked at without it.

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>

namespace MapHandsPose
{
using Vec = glm::vec3;

// As the game has it, a row after the other
struct Turn
{
    Vec Row[3];

    Vec operator*(const Vec& acV) const noexcept { return {glm::dot(Row[0], acV), glm::dot(Row[1], acV), glm::dot(Row[2], acV)}; }
    Turn operator*(const Turn& acOther) const noexcept
    {
        Turn out;
        for (int i = 0; i < 3; ++i)
            for (int k = 0; k < 3; ++k)
                out.Row[i][k] = Row[i].x * acOther.Row[0][k] + Row[i].y * acOther.Row[1][k] + Row[i].z * acOther.Row[2][k];
        return out;
    }
    Turn Back() const noexcept { return {{{Row[0].x, Row[1].x, Row[2].x}, {Row[0].y, Row[1].y, Row[2].y}, {Row[0].z, Row[1].z, Row[2].z}}}; }
    Vec Axis(int aWhich) const noexcept { return {Row[0][aWhich], Row[1][aWhich], Row[2][aWhich]}; }
    static Turn Of(const Vec& acX, const Vec& acY, const Vec& acZ) noexcept { return {{{acX.x, acY.x, acZ.x}, {acX.y, acY.y, acZ.y}, {acX.z, acY.z, acZ.z}}}; }
};

struct Placed
{
    Turn World;
    Vec At;
    float Scale;
};
static_assert(sizeof(Placed) == 0x34);

inline Vec Unit(const Vec& acV) noexcept
{
    const float cLength = glm::length(acV);
    return cLength > 1e-5f ? acV / cLength : Vec{0.f, 0.f, 1.f};
}

// Without what goes along the other one
inline Vec Beside(const Vec& acV, const Vec& acOf) noexcept
{
    return Unit(acV - acOf * glm::dot(acV, acOf));
}

inline Turn About(const Vec& acAxis, float aAngle) noexcept
{
    const float c = std::cos(aAngle), s = std::sin(aAngle), t = 1.f - c, x = acAxis.x, y = acAxis.y, z = acAxis.z;
    return {{{c + x * x * t, x * y * t - z * s, x * z * t + y * s}, {y * x * t + z * s, c + y * y * t, y * z * t - x * s}, {z * x * t - y * s, z * y * t + x * s, c + z * z * t}}};
}

inline Turn Shortest(const Vec& acFrom, const Vec& acTo) noexcept
{
    const Vec cFrom = Unit(acFrom), cTo = Unit(acTo), cAxis = glm::cross(cFrom, cTo);
    const float cSin = glm::length(cAxis);
    return cSin < 1e-5f ? About({0.f, 0.f, 1.f}, 0.f) : About(cAxis / cSin, std::atan2(cSin, glm::dot(cFrom, cTo)));
}

inline float Soft(float aFrom, float aTo, float aAt) noexcept
{
    const float t = std::clamp((aAt - aFrom) / (aTo - aFrom), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

enum class Kind
{
    kMap,
    kScroll
};

// The models have so many bones: the paper from one end to the other, two rods, the quill
constexpr int kPaper = 73, kRodTop = 73, kRodBottom = 74, kQuill = 75, kBones = 76;

struct Paper
{
    float Long, Wide;   // along the way it opens, and across
    float Core, Thick;  // the hollow in the middle of a roll, and how much each turn adds
    float Open;         // half of what lies open in the end
};
constexpr Paper kPapers[2] = {{48.f, 35.f, 0.55f, 0.11f, 21.5f}, {29.f, 22.f, 0.78f, 0.10f, 12.6f}};

// Seconds from the start on. Putting it away is the same backwards
struct Times
{
    float Belt, Front, Opened, Pen, Writes, Ready;
};
constexpr Times kTimes[2] = {{0.24f, 0.52f, 0.95f, 0.95f, 0.95f, 1.0f}, {0.22f, 0.48f, 0.84f, 1.06f, 1.32f, 1.60f}};

struct Hand
{
    Vec Grip, Palm, Fingers, Elbow, Thumb; // Thumb: where its tip goes, all zero for left alone
    float How{}, Curl{1.f}, Pinch{};       // Pinch: the thumb goes to its place that much
    Turn Frame() const noexcept { return Turn::Of(Palm, Fingers, glm::cross(Palm, Fingers)); }
};

// Where the holder stands: between the shoulders, or for the one who looks through these eyes, between them
struct Stance
{
    Vec At;
    Turn World; // right, ahead, up
    float Size{1.f};
    bool IsFirst{};
};

struct Pose
{
    Placed Bones[kBones];
    Hand Right, Left;
    bool HasPaper{}, HasPen{};
    float Looks{}; // the head goes down to it that much
};

inline Hand Mix(const Hand& acA, const Hand& acB, float aHow) noexcept
{
    Hand out;
    out.Grip = acA.Grip + (acB.Grip - acA.Grip) * aHow;
    out.Palm = Unit(acA.Palm + (acB.Palm - acA.Palm) * aHow);
    out.Fingers = Beside(acA.Fingers + (acB.Fingers - acA.Fingers) * aHow, out.Palm);
    out.Elbow = Unit(acA.Elbow + (acB.Elbow - acA.Elbow) * aHow);
    out.Thumb = acA.Thumb + (acB.Thumb - acA.Thumb) * aHow;
    out.How = acA.How + (acB.How - acA.How) * aHow;
    out.Curl = acA.Curl + (acB.Curl - acA.Curl) * aHow;
    out.Pinch = acA.Pinch + (acB.Pinch - acA.Pinch) * aHow;
    return out;
}

inline float RollOf(const Paper& acPaper, float aWound) noexcept
{
    return std::sqrt(acPaper.Core * acPaper.Core + std::max(aWound, 0.f) * acPaper.Thick / 3.14159f);
}

// One line of the paper: where it is and how it's turned, in the paper's own room. aHalf: half of what lies open
inline void LineOf(const Paper& acPaper, float aS, float aHalf, float aSag, float aWave, float aClock, Vec& aAt, float& aAngle) noexcept
{
    const float cSide = aS < 0.f ? -1.f : 1.f, cFar = std::abs(aS);
    const auto cBow = [&](float aX) { const float u = aX / std::max(aHalf, 1.f); return -aSag * (1.f - u * u) + aWave * std::sin(aX * 0.33f - aClock * 2.1f) * (1.f - u * u); };
    if (cFar <= aHalf)
    {
        aAt = {aS, 0.f, cBow(aS)};
        aAngle = std::atan2(cBow(aS + 0.1f) - cBow(aS - 0.1f), 0.2f);
        return;
    }
    const float cWound = acPaper.Long * 0.5f - aHalf, cOuter = RollOf(acPaper, cWound), cHere = RollOf(acPaper, cWound - (cFar - aHalf));
    const float cAngle = (cOuter - cHere) * 6.28319f / acPaper.Thick;
    aAt = {cSide * (aHalf + cHere * std::sin(cAngle)), 0.f, cOuter - cHere * std::cos(cAngle)};
    aAngle = cSide * cAngle;
}

// Where the nib is while it writes: across, down the sheet, and how high above it
inline Vec NibAt(float aClock) noexcept
{
    constexpr float kLine = 1.7f, kBack = 0.45f, kAll = kLine + kBack;
    constexpr float kFrom[7] = {-6.f, -7.f, -7.f, -3.f, 2.f, -7.f, -6.f}, kTo[7] = {6.5f, 6.f, 0.f, 4.f, 7.f, 5.f, 6.f}, kDown[7] = {2.2f, 3.6f, 5.f, -4.f, -6.5f, 6.4f, 7.8f};
    const float cLines = std::max(aClock, 0.f) / kAll;
    const int cLine = static_cast<int>(cLines) % 7, cNext = (cLine + 1) % 7;
    const float cIn = (cLines - std::floor(cLines)) * kAll;
    if (cIn < kLine)
    {
        const float u = cIn / kLine;
        const float cHop = std::max(0.f, std::sin(u * 25.f) - 0.9f) * 2.5f; // from word to word
        return {kFrom[cLine] + (kTo[cLine] - kFrom[cLine]) * u + std::sin(cIn * 26.f) * 0.22f, kDown[cLine] + std::sin(cIn * 34.f) * 0.28f, cHop};
    }
    const float u = Soft(0.f, 1.f, (cIn - kLine) / kBack);
    return {kTo[cLine] + (kFrom[cNext] - kTo[cLine]) * u, kDown[cLine] + (kDown[cNext] - kDown[cLine]) * u, std::sin(u * 3.14159f) * 1.6f};
}

// Everything in the holder's own room first (right, ahead, up), then out into the world.
// aAt: seconds since it began, backwards again while it's put away. aClock: runs on
inline void Make(Kind aKind, const Stance& acStance, float aAt, float aClock, Pose& aOut) noexcept
{
    const int cWhich = aKind == Kind::kMap ? 0 : 1;
    const Paper& paper = kPapers[cWhich];
    const Times& times = kTimes[cWhich];
    const Vec cRight{1.f, 0.f, 0.f}, cAhead{0.f, 1.f, 0.f}, cUp{0.f, 0.f, 1.f};
    const bool cIsMap = aKind == Kind::kMap;

    // The paper as it's held
    const float cLean = cIsMap ? (acStance.IsFirst ? 0.20f : 0.42f) : (acStance.IsFirst ? 0.50f : 0.80f);
    const Vec cU{0.f, std::sin(cLean), std::cos(cLean)}, cN{0.f, -std::cos(cLean), std::sin(cLean)};
    Vec middle = cIsMap ? (acStance.IsFirst ? Vec{0.f, 31.f, -6.5f} : Vec{0.f, 26.f, -7.f}) : (acStance.IsFirst ? Vec{0.f, 31.f, -7.f} : Vec{-1.f, 27.f, -12.f});
    const float cHow = Soft(times.Front, times.Opened, aAt);
    const float cHalf = 0.4f + (paper.Open - 0.4f) * cHow;
    const float cRoll = RollOf(paper, paper.Long * 0.5f - cHalf);
    const Turn cSheet = cIsMap ? Turn::Of(cRight, cU, cN) : Turn::Of(cU * -1.f, cRight, cN);
    if (!cIsMap) // the upper end stays where it is, the lower one is pulled down
        middle += cU * (paper.Open - cHalf);
    if (!acStance.IsFirst)
        middle.z += std::sin(aClock * 1.7f) * 0.25f;

    // The hands on it
    Hand right, left;
    const Vec cDown = cUp * -1.f;
    if (cIsMap)
    {
        const Vec cLow = cU * -5.f + cN * (cRoll - 1.f);
        right.Palm = Unit(cRight * -1.f + cN * 0.12f);
        right.Fingers = Beside(cN * -1.f + cU * 0.25f, right.Palm);
        right.Grip = middle + cRight * cHalf + cLow - right.Palm * cRoll;
        right.Elbow = Unit(cDown + cRight * 0.55f - cAhead * 0.2f);
        right.Thumb = middle + cRight * (cHalf - 0.6f) + cU * -2.5f + cN * (cRoll * 2.f + 0.5f);
        left.Palm = Unit(cRight + cN * 0.12f);
        left.Fingers = Beside(cN * -1.f + cU * 0.25f, left.Palm);
        left.Grip = middle - cRight * cHalf + cLow - left.Palm * cRoll;
        left.Elbow = Unit(cDown - cRight * 0.55f - cAhead * 0.2f);
        left.Thumb = middle - cRight * (cHalf - 0.6f) + cU * -2.5f + cN * (cRoll * 2.f + 0.5f);
        right.Curl = left.Curl = 0.72f;
        right.Pinch = left.Pinch = 1.f;
    }
    else
    {
        right.Palm = cN * -1.f;
        right.Fingers = Beside(cU + cRight * -0.25f, right.Palm);
        right.Grip = middle - cU * cHalf + cRight * (paper.Wide * 0.5f - 1.2f) + cN * (cRoll * 2.f);
        right.Elbow = Unit(cDown + cRight * 0.8f - cAhead * 0.2f);
        right.Curl = 0.85f;
        // The other one lies under it, the palm up
        left.Palm = cN;
        left.Fingers = Beside(cRight + cU * 0.75f, left.Palm);
        const Vec cTop = middle + cU * (cHalf - 7.5f * cHow);
        left.Grip = cTop - cRight * 3.f - cN * 3.4f;
        left.Elbow = Unit(cDown - cRight * 0.5f);
        left.Curl = 0.02f;
        left.Thumb = left.Grip + left.Fingers * 1.f + glm::cross(left.Palm, left.Fingers) * 6.f - cN * 0.5f;
        left.Pinch = 1.f;
        if (acStance.IsFirst) // seen from above, that arm would be in the way of the paper: it holds the edge
        {
            left.Palm = Unit(cRight + cN * 0.15f);
            left.Fingers = Beside(cN * -1.f + cU * 0.3f, left.Palm);
            left.Grip = middle + cU * (cHalf - 9.f * cHow) - cRight * (paper.Wide * 0.5f + 0.4f);
            left.Thumb = left.Grip + cRight * 2.5f + cN * 1.2f + cU * 1.5f;
            left.Curl = 0.9f;
            left.Pinch = 1.f;
        }
    }
    left.How = Soft(times.Belt * 0.8f, times.Front, aAt);

    // At the belt, and on the way from there: whatever is closed goes along with the right hand
    Hand belt;
    belt.Palm = Unit(cRight * -1.f + cAhead * 0.1f);
    belt.Fingers = Beside(cDown + cAhead * 0.35f, belt.Palm);
    belt.Grip = acStance.IsFirst ? Vec{17.f, 12.f, -52.f} : Vec{17.5f, 3.f, -37.f};
    belt.Elbow = Unit(cAhead * -1.f + cRight * 0.5f);
    belt.Curl = 0.9f;
    belt.Thumb = belt.Grip;
    Turn sheet = cSheet;
    Hand hold = right;
    if (aAt < times.Front)
    {
        const float cCarried = Soft(times.Belt, times.Front, aAt);
        hold = Mix(belt, right, cCarried);
        hold.Grip += (cAhead * 5.f + cRight * 3.f) * std::sin(cCarried * 3.14159f);
        const Turn cGoes = hold.Frame() * right.Frame().Back();
        middle = hold.Grip + cGoes * (middle - right.Grip);
        sheet = cGoes * cSheet;
    }
    hold.How = Soft(0.f, times.Belt, aAt);
    aOut.HasPaper = aAt >= times.Belt * 0.92f;

    // The quill
    aOut.HasPen = false;
    Vec nib = belt.Grip, feather = cUp;
    if (!cIsMap && aAt > times.Opened)
    {
        Hand pouch = belt;
        pouch.Grip = acStance.IsFirst ? Vec{15.f, 14.f, -46.f} : Vec{14.f, 9.f, -33.f};
        pouch.Curl = 0.6f;
        const float cWrites = Soft(times.Pen, times.Writes, aAt);
        const Vec cNib = NibAt(aClock);
        // Under the hand the paper is flat
        const Vec cPoint = middle + cRight * cNib.x - cU * cNib.y + cN * (cNib.z + (1.f - cWrites) * 4.f - 0.25f);
        const Vec cFeather = acStance.IsFirst ? Unit(cN * 0.55f + cRight * 0.62f + cU * 0.38f) : Unit(cN * 0.80f + cRight * 0.46f + cU * 0.08f);
        Hand writes;
        writes.Palm = Unit(cRight * -0.62f - cN * 0.72f + cU * 0.1f);
        writes.Fingers = Beside(cU * 0.80f - cRight * 0.45f - cN * 0.30f, writes.Palm);
        writes.Grip = cPoint + cRight * 3.6f - cU * 2.6f + cN * 3.1f;
        writes.Elbow = Unit(cDown + cRight * 0.9f - cAhead * 0.1f);
        writes.Curl = 0.62f;
        writes.Thumb = cPoint + cFeather * 3.0f - cU * 0.6f - cRight * 0.3f;
        writes.Pinch = 1.f;
        pouch.Thumb = pouch.Grip;
        const float cFetches = Soft(times.Opened, times.Pen, aAt);
        hold.How = 1.f;
        hold = cWrites > 0.f ? Mix(pouch, writes, cWrites) : Mix(hold, pouch, cFetches);
        hold.How = 1.f;
        hold.Grip += (cAhead * 4.f) * std::sin((cWrites > 0.f ? cWrites : cFetches) * 3.14159f);
        aOut.HasPen = aAt >= times.Pen - 0.02f;
        // It keeps its place in the hand
        const Turn cGoes = hold.Frame() * writes.Frame().Back();
        nib = hold.Grip + cGoes * (cPoint - writes.Grip);
        feather = cGoes * cFeather;
    }
    aOut.Looks = Soft(times.Belt, times.Opened, aAt);

    // Out into the world
    const auto cPlace = [&](const Vec& acAt) { return acStance.At + acStance.World * (acAt * acStance.Size); };
    const auto cOut = [&](Hand aHand)
    {
        aHand.Grip = cPlace(aHand.Grip);
        aHand.Thumb = cPlace(aHand.Thumb);
        aHand.Palm = acStance.World * aHand.Palm;
        aHand.Fingers = acStance.World * aHand.Fingers;
        aHand.Elbow = acStance.World * aHand.Elbow;
        return aHand;
    };
    aOut.Right = cOut(hold);
    aOut.Left = cOut(left);
    const Turn cWorld = acStance.World * sheet;
    const float cSag = (cIsMap ? 1.3f : 0.5f) * cHow, cWave = (cIsMap ? 0.22f : 0.1f) * cHow;
    for (int i = 0; i < kPaper; ++i)
    {
        Vec at;
        float angle;
        LineOf(paper, (static_cast<float>(i) / (kPaper - 1) - 0.5f) * paper.Long, cHalf, cSag, cWave, aClock, at, angle);
        const float c = std::cos(angle), s = std::sin(angle);
        aOut.Bones[i] = {cWorld * Turn::Of({c, 0.f, s}, cAhead, {-s, 0.f, c}), cPlace(middle + sheet * at), acStance.Size};
    }
    for (int i = 0; i < 2; ++i)
        aOut.Bones[kRodTop + i] = {cWorld, cPlace(middle + sheet * Vec{i ? cHalf : -cHalf, 0.f, cRoll}), acStance.Size};
    const Vec cFeather = acStance.World * feather, cFlat = Unit(glm::cross(acStance.World * cN, cFeather)); // its broad side to the reader
    aOut.Bones[kQuill] = {Turn::Of(cFlat, glm::cross(cFeather, cFlat), cFeather), cPlace(nib), acStance.Size};
}

// ---- the arms. A rig gives Placed* Get(which) and Turn(which, turn, about) with all that hangs on it
enum Bone
{
    kUpper,
    kFore,
    kHand,
    kTwistHand,
    kTwistElbow,
    kThumb0,
    kThumb1,
    kThumb2,
    kFinger, // four times three
    kArmBones = kFinger + 12
};
constexpr float kPalm = 6.f, kHalfHand = 1.7f;
constexpr float kCurl[3] = {0.663f, 1.484f, 2.094f};
constexpr float kLastCurl = (kCurl[2] - kCurl[1]) * 0.5f;

// acShift: the whole arm goes there first. What is nearer than 15 to these eyes isn't drawn, so in first person the arms come forward
template <class TRig> bool BendArm(TRig& aRig, bool aIsRight, const Hand& acHand, const Vec& acShift = {}) noexcept
{
    const float cHow = acHand.How;
    if (cHow <= 0.f)
        return true;
    Placed *pUpper = aRig.Get(kUpper), *pFore = aRig.Get(kFore), *pHand = aRig.Get(kHand), *pPoint = aRig.Get(kFinger), *pMiddle = aRig.Get(kFinger + 3), *pSmall = aRig.Get(kFinger + 9);
    if (!pUpper || !pFore || !pHand || !pPoint || !pMiddle || !pSmall)
        return false;
    aRig.ShiftAll(kUpper, acShift * cHow);
    const Vec cShoulder = pUpper->At, cWas = pHand->At;
    const float cUpper = glm::distance(cShoulder, pFore->At), cForeLong = glm::distance(pFore->At, cWas), cSize = pHand->Scale;
    if (cUpper < 3.f || cUpper > 60.f || cForeLong < 3.f || cForeLong > 60.f || cSize < 0.2f || cSize > 3.f)
        return false;

    // The arm: the elbow goes where both halves reach the wrist's new place
    const Vec cGoes = acHand.Grip - (acHand.Fingers * kPalm + acHand.Palm * kHalfHand) * cSize;
    const Vec cWrist = cWas + (cGoes - cWas) * cHow;
    const float cFar = std::clamp(glm::distance(cWrist, cShoulder), std::abs(cUpper - cForeLong) + 1.f, cUpper + cForeLong - 0.3f);
    const Vec cAlong = Unit(cWrist - cShoulder), cHas = pFore->At - cShoulder;
    const Vec cSide = Beside(Unit(cHas - cAlong * glm::dot(cHas, cAlong)) * (1.f - cHow) + Unit(acHand.Elbow) * cHow, cAlong);
    const float cCos = std::clamp((cUpper * cUpper + cFar * cFar - cForeLong * cForeLong) / (2.f * cUpper * cFar), -1.f, 1.f);
    const Vec cElbow = cShoulder + cAlong * (cUpper * cCos) + cSide * (cUpper * std::sqrt(1.f - cCos * cCos));
    aRig.TurnAll(kUpper, Shortest(pFore->At - cShoulder, cElbow - cShoulder), cShoulder);
    const Vec cFore = pFore->At;
    aRig.TurnAll(kFore, Shortest(pHand->At - cFore, cShoulder + cAlong * cFar - cFore), cFore);

    // The hand: fingers, thumb side and palm from how they are to how they shall be
    const float cSign = aIsRight ? -1.f : 1.f;
    const Vec cHand = pHand->At;
    const Vec cF = Unit(pMiddle->At - cHand), cL = Beside(pPoint->At - pSmall->At, cF), cN = glm::cross(cF, cL) * cSign;
    const Turn cTurn = Turn::Of(acHand.Fingers, glm::cross(acHand.Palm, acHand.Fingers) * cSign, acHand.Palm) * Turn::Of(cF, cL, cN).Back();
    const float cAngle = std::acos(std::clamp((cTurn.Row[0].x + cTurn.Row[1].y + cTurn.Row[2].z - 1.f) * 0.5f, -1.f, 1.f));
    const Vec cAxis = Unit({cTurn.Row[2].y - cTurn.Row[1].z, cTurn.Row[0].z - cTurn.Row[2].x, cTurn.Row[1].x - cTurn.Row[0].y});
    if (cAngle > 0.001f)
        aRig.TurnAll(kHand, About(cAxis, cAngle * cHow), cHand);
    // The skin of the forearm goes along with it, less and less towards the elbow
    const Vec cBone = Unit(cHand - cFore);
    const float cTwist = cAngle * glm::dot(cAxis, cBone) * cHow;
    if (const Placed* pTwist = aRig.Get(kTwistHand))
        aRig.TurnAll(kTwistHand, About(cBone, cTwist * 0.66f), pTwist->At);
    if (const Placed* pTwist = aRig.Get(kTwistElbow))
        aRig.TurnAll(kTwistElbow, About(cBone, cTwist * 0.33f), pTwist->At);

    // The fingers close
    const Vec cCloses = Unit(glm::cross(acHand.Fingers, acHand.Palm));
    for (int finger = 0; finger < 4; ++finger)
    {
        for (int i = 0; i < 3; ++i)
        {
            const Placed* pBone = aRig.Get(kFinger + finger * 3 + i);
            const Placed* pNext = i < 2 ? aRig.Get(kFinger + finger * 3 + i + 1) : nullptr;
            if (!pBone || (i < 2 && !pNext))
                break;
            const Vec cStart = pBone->At;
            float more = kLastCurl * acHand.Curl;
            if (pNext)
            {
                const Vec cSegment = pNext->At - cStart;
                more = kCurl[i] * acHand.Curl - std::atan2(glm::dot(cSegment, acHand.Palm), glm::dot(cSegment, acHand.Fingers));
            }
            aRig.TurnAll(kFinger + finger * 3 + i, About(cCloses, more * cHow), cStart);
        }
    }
    // The thumb goes over to its place, twice, a joint at a time
    const float cPinch = acHand.Pinch * cHow;
    if (Placed *p0 = aRig.Get(kThumb0), *p1 = aRig.Get(kThumb1), *p2 = aRig.Get(kThumb2); p0 && p1 && p2 && cPinch > 0.f)
    {
        for (int round = 0; round < 2; ++round)
        {
            for (int i = 0; i < 2; ++i)
            {
                const Placed* pBone = i ? p1 : p0;
                const Vec cStart = pBone->At, cTip = p2->At + Unit(p2->At - p1->At) * (2.6f * cSize);
                const Turn cAll = Shortest(cTip - cStart, acHand.Thumb - cStart);
                const float cBends = std::acos(std::clamp((cAll.Row[0].x + cAll.Row[1].y + cAll.Row[2].z - 1.f) * 0.5f, -1.f, 1.f));
                const Vec cAbout = Unit(glm::cross(cTip - cStart, acHand.Thumb - cStart));
                if (cBends > 0.01f)
                    aRig.TurnAll(i ? kThumb1 : kThumb0, About(cAbout, std::min(cBends, 0.5f) * cPinch), cStart);
            }
        }
    }
    return true;
}
} // namespace MapHandsPose
