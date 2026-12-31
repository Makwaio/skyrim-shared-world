#include <TiltedOnlinePCH.h>

#include <Services/HitFeel.h>
#include <Services/BrawlService.h>
#include <Services/PapyrusService.h>
#include <Services/SpecialAttackService.h>

#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <vector>

// What a look at sixty of the game's swings said (30/12): in third person the shoulder goes 40 to 65 units with a blow, in first
// person only 8 to 15, so the arm waves and nobody seems to stand behind it. And with one hand the blow counts at 0.37 s while the
// blade is only seen to pass at 0.45 to 0.6 s. So here: the eyes and arms go with the blade, whatever animation plays, and what is
// felt of a blow waits until the blade is really there.
namespace
{
using Clock = std::chrono::steady_clock;
using Vec = glm::vec3;

constexpr size_t kWorld = 0x7C;       // 1.7.104: of every node, where it is
constexpr size_t kWorldToEyes = 0x110; // of the camera, the numbers the picture is worked out with
constexpr size_t kUpdateAnimation = 0x7D;
constexpr float kPi = 3.14159265f, kDegree = kPi / 180.f;

// The kinds of weapon as Actor.GetEquippedItemType tells them
enum Kind : uint8_t
{
    kFist,
    kSword,
    kDagger,
    kWarAxe,
    kMace,
    kGreatsword,
    kBattleaxe, // and warhammers
    kKindMax
};
// How long the blade stops, in seconds, and how hard everything else is
struct Weight
{
    float Stop, Force;
};
constexpr std::array<Weight, kKindMax> kWeights{{{0.040f, 0.75f}, {0.050f, 0.9f}, {0.030f, 0.6f}, {0.060f, 1.0f}, {0.070f, 1.1f}, {0.075f, 1.3f}, {0.090f, 1.5f}}};
constexpr float kPowerStop = 1.35f, kPowerForce = 1.45f, kKillStop = 1.5f, kKillForce = 1.3f, kLongestStop = 0.13f;
constexpr float kStopped = 0.06f;  // what is left of the time meanwhile
constexpr float kCatchUp = 1.35f;  // and how much faster it goes afterwards, until nothing is owed
constexpr float kVictimStop = 0.8f;
constexpr auto kWaitForBlade = 200ms; // the longest that a blow waits to be seen
constexpr auto kOneSwing = 220ms;     // everybody struck in it is one stop
constexpr float kNear = 1800.f;       // further away nobody can tell
constexpr size_t kMostBent = 10;
constexpr float kJolt = 65.f;         // degrees in a second

struct Turn
{
    Vec Row[3];

    Vec operator*(const Vec& acV) const noexcept { return {glm::dot(Row[0], acV), glm::dot(Row[1], acV), glm::dot(Row[2], acV)}; }
    Turn Back() const noexcept { return {{{Row[0].x, Row[1].x, Row[2].x}, {Row[0].y, Row[1].y, Row[2].y}, {Row[0].z, Row[1].z, Row[2].z}}}; }
    Turn operator*(const Turn& acOther) const noexcept
    {
        const Turn cBack = acOther.Back();
        Turn out;
        for (int i = 0; i < 3; ++i)
            out.Row[i] = {glm::dot(Row[i], cBack.Row[0]), glm::dot(Row[i], cBack.Row[1]), glm::dot(Row[i], cBack.Row[2])};
        return out;
    }
};
struct Placed
{
    Turn World;
    Vec At;
    float Scale;
};
static_assert(sizeof(Placed) == 0x34);

Placed& PlacedOf(NiAVObject* apNode) noexcept
{
    return *reinterpret_cast<Placed*>(reinterpret_cast<uint8_t*>(apNode) + kWorld);
}

Turn About(const Vec& acAxis, float aAngle) noexcept
{
    const float cLong = glm::length(acAxis);
    if (cLong < 1e-6f)
        return {{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}}};
    const Vec a = acAxis / cLong;
    const float c = std::cos(aAngle), s = std::sin(aAngle), t = 1.f - c;
    return {{{c + a.x * a.x * t, a.x * a.y * t - a.z * s, a.x * a.z * t + a.y * s}, {a.y * a.x * t + a.z * s, c + a.y * a.y * t, a.y * a.z * t - a.x * s}, {a.z * a.x * t - a.y * s, a.z * a.y * t + a.x * s, c + a.z * a.z * t}}};
}
// A turn as an axis as long as its angle
Turn About(const Vec& acSpin) noexcept
{
    return About(acSpin, glm::length(acSpin));
}

bool IsGood(const Vec& acV) noexcept
{
    return std::isfinite(acV.x) && std::isfinite(acV.y) && std::isfinite(acV.z);
}

NiNode* AsNode(NiAVObject* apObject) noexcept
{
    using TAsNode = NiNode*(NiAVObject*);
    return (*reinterpret_cast<TAsNode***>(apObject))[3](apObject);
}

// Hands and fingers are in a list of a BSFlattenedBoneTree, see FirstPersonBody.cpp
struct FlatBone
{
    Placed Local, World;
    int16_t Parent;
    int16_t Unknown[3];
    NiAVObject* pNode;
    const char* pName;
};
static_assert(sizeof(FlatBone) == 0x80);

template <class TDo> void EachFlatBone(NiAVObject* apObject, const TDo& acDo) noexcept
{
    using TKind = const char* const*(NiAVObject*);
    const char* const* pKind = (*reinterpret_cast<TKind***>(apObject))[2](apObject);
    if (!pKind || !*pKind || std::strcmp(*pKind, "BSFlattenedBoneTree") != 0)
        return;
    auto* pTree = reinterpret_cast<uint8_t*>(apObject);
    const uint32_t cCount = *reinterpret_cast<uint32_t*>(pTree + 0x128);
    FlatBone* pBones = *reinterpret_cast<FlatBone**>(pTree + 0x130);
    for (uint32_t i = 0; pBones && cCount < 2000 && i < cCount; ++i)
        acDo(pBones, cCount, i);
}

template <class TDo> void EachBelow(NiAVObject* apObject, const TDo& acDo, int aDeep = 0) noexcept
{
    acDo(apObject);
    NiNode* pNode = aDeep < 40 ? AsNode(apObject) : nullptr;
    for (uint16_t i = 0; pNode && i < pNode->children.length; ++i)
        if (NiAVObject* pChild = pNode->children.data[i])
            EachBelow(pChild, acDo, aDeep + 1);
}

// Everything of a body, the listed bones too
void MoveAll(NiAVObject* apBody, const Turn& acTurn, const Vec& acAbout, const Vec& acBy) noexcept
{
    const auto cMove = [&](Placed& aWorld)
    {
        aWorld.World = acTurn * aWorld.World;
        aWorld.At = acAbout + acTurn * (aWorld.At - acAbout) + acBy;
    };
    EachBelow(apBody,
              [&](NiAVObject* apNode)
              {
                  cMove(PlacedOf(apNode));
                  EachFlatBone(apNode, [&](FlatBone* apBones, uint32_t, uint32_t aAt) { cMove(apBones[aAt].World); });
              });
}

// Where a bone is, out of the list if it's in there
Placed* Find(NiAVObject* apBody, const BSFixedString& acName) noexcept
{
    const char* pName = *reinterpret_cast<const char* const*>(&acName);
    Placed* pFound = nullptr;
    EachBelow(apBody, [&](NiAVObject* apNode) { EachFlatBone(apNode, [&](FlatBone* apBones, uint32_t, uint32_t aAt) { pFound = !pFound && apBones[aAt].pName == pName ? &apBones[aAt].World : pFound; }); });
    if (pFound)
        return pFound;
    NiAVObject* pNode = static_cast<NiNode*>(apBody)->GetByName(const_cast<BSFixedString&>(acName));
    return pNode ? &PlacedOf(pNode) : nullptr;
}

// One part and all that hangs on it, about itself
void TurnPart(NiAVObject* apBody, const BSFixedString& acName, const Turn& acTurn) noexcept
{
    NiAVObject* pPart = static_cast<NiNode*>(apBody)->GetByName(const_cast<BSFixedString&>(acName));
    const Placed* pWhere = Find(apBody, acName);
    if (!pPart || !pWhere)
        return;
    const Vec cAbout = pWhere->At;
    const auto cMove = [&](Placed& aWorld)
    {
        aWorld.World = acTurn * aWorld.World;
        aWorld.At = cAbout + acTurn * (aWorld.At - cAbout);
    };
    EachBelow(pPart, [&](NiAVObject* apNode) { cMove(PlacedOf(apNode)); });
    const char* pName = *reinterpret_cast<const char* const*>(&acName); // the same text is the same address in the game
    EachBelow(apBody,
              [&](NiAVObject* apNode)
              {
                  EachFlatBone(apNode,
                               [&](FlatBone* apBones, uint32_t aCount, uint32_t aAt)
                               {
                                   int deep = 0;
                                   for (int i = static_cast<int>(aAt); i >= 0 && i < static_cast<int>(aCount) && deep < 64; i = apBones[i].Parent, ++deep)
                                       if (apBones[i].pName == pName)
                                       {
                                           cMove(apBones[aAt].World);
                                           return;
                                       }
                               });
              });
}

// The game's bare fist is a loose hand around a stick that isn't there: in first person one looks right through it. So while the
// player's fists are up, every finger is laid where it belongs in a closed fist, whatever animation plays. A hand that is open on
// purpose, for a grip or a push, is much further from it and stays open.
struct Joint
{
    float X, Y, Z, W; // the right hand's, the left one is its mirror
};
constexpr std::array<Joint, 15> kFistJoints{{{0.0326f, -0.2433f, 0.6993f, -0.6714f}, {0.6227f, 0.0000f, 0.0000f, 0.7825f}, {0.6829f, 0.0000f, 0.0000f, 0.7305f}, {0.8535f, -0.0296f, 0.0565f, 0.5171f}, {0.8593f, 0.0000f, 0.0000f, 0.5115f}, {-0.6492f, 0.0000f, 0.0000f, -0.7606f}, {0.8616f, 0.0023f, 0.0926f, 0.4991f}, {0.8593f, 0.0000f, 0.0000f, 0.5115f}, {0.5481f, 0.0000f, 0.0000f, 0.8364f}, {0.8838f, 0.0432f, 0.1165f, 0.4511f}, {0.8593f, 0.0000f, 0.0000f, 0.5115f}, {-0.7528f, 0.0000f, 0.0000f, -0.6582f}, {0.8656f, 0.0035f, 0.2578f, 0.4293f}, {0.8593f, 0.0000f, 0.0000f, 0.5115f}, {-0.8056f, 0.0000f, 0.0000f, -0.5924f}}};
constexpr float kIsFist = 62.f, kIsOpen = 84.f; // degrees from it, the middle joints of the four fingers. An open hand has 97
float s_fistsUp = 0.f;

Turn FromJoint(const Joint& acJoint, float aSide) noexcept
{
    const float x = acJoint.X, y = acJoint.Y * aSide, z = acJoint.Z * aSide, w = acJoint.W;
    return {{{1.f - 2.f * (y * y + z * z), 2.f * (x * y - z * w), 2.f * (x * z + y * w)}, {2.f * (x * y + z * w), 1.f - 2.f * (x * x + z * z), 2.f * (y * z - x * w)}, {2.f * (x * z - y * w), 2.f * (y * z + x * w), 1.f - 2.f * (x * x + y * y)}}};
}

// The fingers of a hand that wants to get hold of somebody: hardly bent, the thumb as it is
Turn OpenJoint(const Joint& acJoint, float aSide) noexcept
{
    const float cTurned = acJoint.W < 0.f ? -1.f : 1.f, cHalf = std::acos(std::clamp(acJoint.W * cTurned, -1.f, 1.f)), cLong = std::max(0.001f, std::sin(cHalf)), cNow = std::sin(cHalf * 0.24f) / cLong * cTurned;
    return FromJoint({acJoint.X * cNow, acJoint.Y * cNow, acJoint.Z * cNow, std::cos(cHalf * 0.24f)}, aSide);
}

void CloseFists(NiAVObject* apBody, float aHow, bool aIsFirst, bool aIsOpen = false) noexcept
{
    static const auto s_names = []()
    {
        std::array<BSFixedString, 30> names{};
        for (int i = 0; i < 30; ++i)
        {
            const char cSide = i < 15 ? 'R' : 'L';
            const int cAt = i % 15;
            char name[40];
            snprintf(name, sizeof(name), "NPC %c Finger%d%d [%cF%d%d]", cSide, cAt / 3, cAt % 3, cSide, cAt / 3, cAt % 3);
            names[i].Set(name);
        }
        return names;
    }();
    struct Found
    {
        Placed* pWhere;    // where it is
        NiAVObject* pTwin; // some of a list have a node of their own as well, and the skin may ask either
        const Placed* pOn; // what carries it
        int Joint;         // 0 to 14 the right hand, 15 to 29 the left
        Turn Local, Missing;
        Vec Place;
        float Angle;
    };
    static thread_local std::vector<Found> s_found;
    s_found.clear();
    int listed = 0;
    const auto cTake = [&](const char* apName, Placed& aWhere, const Placed& acOn, NiAVObject* apTwin)
    {
        for (int i = 0; apName && i < 30; ++i)
        {
            if (*reinterpret_cast<const char* const*>(&s_names[i]) != apName)
                continue;
            const Turn cLocal = acOn.World.Back() * aWhere.World;
            if (aIsOpen && i % 15 < 3)
                return;
            const Turn cMissing = (aIsOpen ? OpenJoint(kFistJoints[i % 15], i < 15 ? 1.f : -1.f) : FromJoint(kFistJoints[i % 15], i < 15 ? 1.f : -1.f)) * cLocal.Back();
            const float cCos = (cMissing.Row[0].x + cMissing.Row[1].y + cMissing.Row[2].z - 1.f) * 0.5f;
            s_found.push_back({&aWhere, apTwin, &acOn, i, cLocal, cMissing, acOn.World.Back() * (aWhere.At - acOn.At), std::acos(std::clamp(cCos, -1.f, 1.f))});
            return;
        }
    };
    // The body has its fingers in a list, the two arms of the first person have them as nodes. Whoever carries others comes first
    const auto cSearch = [&](const auto& acSelf, NiAVObject* apNode, NiAVObject* apOn, int aDeep) -> void
    {
        const auto cNameOf = [](NiAVObject* apOne) { return *reinterpret_cast<const char* const*>(reinterpret_cast<uint8_t*>(apOne) + 0x10); };
        // Only where it hangs on its hand: the twins of a list hang somewhere else
        if (const char* pOnName = apOn ? cNameOf(apOn) : nullptr; pOnName && (std::strstr(pOnName, "Hand") || std::strstr(pOnName, "Finger")))
            cTake(cNameOf(apNode), PlacedOf(apNode), PlacedOf(apOn), nullptr);
        EachFlatBone(apNode,
                     [&](FlatBone* apBones, uint32_t, uint32_t aAt)
                     {
                         FlatBone& bone = apBones[aAt];
                         if (bone.Parent < 0 || bone.Parent >= static_cast<int>(aAt))
                             return;
                         const size_t cWas = s_found.size();
                         cTake(bone.pName, bone.World, apBones[bone.Parent].World, bone.pNode);
                         listed += static_cast<int>(s_found.size() - cWas);
                     });
        NiNode* pNode = aDeep < 60 ? AsNode(apNode) : nullptr;
        for (uint16_t i = 0; pNode && i < pNode->children.length; ++i)
            if (NiAVObject* pChild = pNode->children.data[i])
                acSelf(acSelf, pChild, apNode, aDeep + 1);
    };
    cSearch(cSearch, apBody, nullptr, 0);

    float open[2]{}, how[2]{};
    int middle[2]{};
    for (const Found& found : s_found)
        if (found.Joint % 3 == 1 && found.Joint % 15 > 2)
        {
            open[found.Joint / 15] += found.Angle / kDegree;
            ++middle[found.Joint / 15];
        }
    for (int i = 0; i < 2; ++i)
    {
        open[i] = middle[i] ? open[i] / middle[i] : 180.f;
        how[i] = aIsOpen ? aHow : aHow * std::clamp((kIsOpen - open[i]) / (kIsOpen - kIsFist), 0.f, 1.f);
    }
    static Clock::time_point s_next[2]{};
    static int s_told[2]{};
    if (!aIsOpen && s_told[aIsFirst] < 4 && Clock::now() > s_next[aIsFirst])
    {
        ++s_told[aIsFirst];
        s_next[aIsFirst] = Clock::now() + 2s;
        spdlog::info("Hit feel: {} person, {} finger joints, {} of them from a list, hands {:.0f} and {:.0f} degrees from a closed fist, closed by {:.2f} and {:.2f}", aIsFirst ? "first" : "third", s_found.size(), listed, open[0], open[1], how[0], how[1]);
    }
    for (const Found& found : s_found)
    {
        const Turn& m = found.Missing;
        const float cHow = how[found.Joint / 15];
        if (cHow <= 0.f)
            continue;
        const Turn cLocal = found.Angle > 0.002f ? About(Vec{m.Row[2].y - m.Row[1].z, m.Row[0].z - m.Row[2].x, m.Row[1].x - m.Row[0].y}, found.Angle * cHow) * found.Local : found.Local;
        const Turn cWorld = found.pOn->World * cLocal;
        const Vec cAt = found.pOn->At + found.pOn->World * found.Place;
        if (!IsGood(cWorld.Row[0]) || !IsGood(cWorld.Row[1]) || !IsGood(cWorld.Row[2]) || !IsGood(cAt))
            return;
        found.pWhere->World = cWorld;
        found.pWhere->At = cAt;
        if (found.pTwin)
        {
            PlacedOf(found.pTwin).World = cWorld;
            PlacedOf(found.pTwin).At = cAt;
        }
    }
}

struct Names
{
    BSFixedString Spine{"NPC Spine1 [Spn1]"}, Neck{"NPC Neck [Neck]"}, Right{"WEAPON"}, Left{"SHIELD"}, RightHand{"NPC R Hand [RHnd]"}, LeftHand{"NPC L Hand [LHnd]"};
};
const Names& NamesNow() noexcept
{
    static const Names s_names; // made once, the game counts how often each is in use
    return s_names;
}

// Goes after what it's pulled to like something heavy on a spring. Under 1 it swings past it once
struct Spring
{
    Vec At{}, Speed{};

    void Step(const Vec& acTo, float aQuick, float aDamp, float aDelta) noexcept
    {
        for (float left = aDelta; left > 0.f; left -= 0.004f) // in small steps, so a slow picture doesn't throw it
        {
            const float cStep = std::min(left, 0.004f);
            Speed += (aQuick * aQuick * (acTo - At) - 2.f * aDamp * aQuick * Speed) * cStep;
            At += Speed * cStep;
        }
        if (!IsGood(At) || !IsGood(Speed))
            *this = {};
    }
    bool IsStill() const noexcept { return glm::dot(At, At) < 1e-7f && glm::dot(Speed, Speed) < 1e-5f; }
};

// 1.7.104: what a blow is made of, as far as it's needed here (the same as in SpecialAttackService.cpp)
struct HitData
{
    uint8_t pad0[0x18];
    uint32_t hBy, hTarget, hSource;
    uint8_t pad24[0x30 - 0x24];
    const TESForm* pWeapon;
    uint8_t pad38[0x50 - 0x38];
    float Total, Physical;
    uint8_t pad58[4];
    float Blocked;
    uint8_t pad60[0x80 - 0x60];
    uint32_t Flags;
};
static_assert(offsetof(HitData, Blocked) == 0x5C && offsetof(HitData, Flags) == 0x80);
constexpr uint32_t kPowered = 0x10000 | 0x20000;

struct Blow
{
    uint32_t By{}, At{};
    bool IsPower{}, IsBlocked{}, IsKill{}, IsShot{};
    Clock::time_point When{};
    bool IsSeen{};
};
// Somebody whose time stands still for a moment, and who gets it back afterwards
struct Stop
{
    uint32_t Who{};
    float Left{}, Owed{};
};
// Somebody who was struck
struct Bent
{
    uint32_t Who{};
    Spring Body;
    Vec Kick{};
    float KickLeft{};
    float Slow{15.f};      // how soon they are back up, less is slower
    float Middle{1.f}, Neck{0.7f}; // how much of it goes into the middle of the body and into the neck: by where the blow landed
    Placed Last{};
};

std::mutex s_lock; // blows and movements come from any thread
std::vector<Blow> s_blows;
std::vector<Stop> s_stops;
std::atomic<bool> s_hasStops{false}, s_tells{false};
std::vector<HitFeel::Touch> s_touches; // the lock above
std::vector<Bent> s_bent; // from here on only the thread that draws
struct Swing
{
    uint32_t By{};
    Clock::time_point When{};
};
std::vector<Swing> s_swings;

struct
{
    Vec Lean{}, Push{};
    Clock::time_point Until{};
} s_wanted; // by a movement, see HitFeel::Lean
Spring s_lean, s_push;       // of the eyes, in their own axes: to the right, ahead, up
Vec s_lastTip[2]{};
bool s_hasTip = false;
float s_blade = 0.f, s_bladeBefore = 0.f; // how fast it goes
Vec s_edge{}, s_edgeWay{}, s_edgeFrom{};  // the same blade in the world: where it is seen from the shoulders, how it goes, and where they are
float s_edgeStep = 0.f;                   // how long a picture takes
Vec s_bladeWay{};
Placed s_lastArms{};
// The eyes as the game had them and as they were left. Somebody who stands still has them worked out only once
struct Eyes
{
    NiAVObject* pWhose{};
    Placed Was{}, Left{};
    float WasSee[16]{};
} s_eyes;

struct Wish
{
    float All{1.f}, Stop{1.f}, Eyes{1.f}, Arms{1.f}, Flinch{1.f};
};
// From hit-feel.txt next to the program, read once a second: "off", or how strong it is: all of it, then the stop, the eyes, the arms, the flinch
const Wish& WishNow() noexcept
{
    static Wish s_wish;
    static Clock::time_point s_next{};
    const auto cNow = Clock::now();
    if (cNow < s_next)
        return s_wish;
    s_next = cNow + 1s;
    s_wish = {};
    std::ifstream file(std::filesystem::path(TiltedPhoques::GetPath()) / "hit-feel.txt");
    float* const cInto[]{&s_wish.All, &s_wish.Stop, &s_wish.Eyes, &s_wish.Arms, &s_wish.Flinch};
    size_t at = 0;
    for (std::string word; file >> word;)
    {
        if (word == "off")
        {
            s_wish = {0.f, 0.f, 0.f, 0.f, 0.f};
            break;
        }
        char* pEnd = nullptr;
        const float cNumber = std::strtof(word.c_str(), &pEnd);
        if (pEnd != word.c_str() && at < std::size(cInto) && cNumber >= 0.f && cNumber <= 3.f)
            *cInto[at++] = cNumber;
    }
    return s_wish;
}

uint8_t KindOf(const Actor* apActor) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "GetEquippedItemType");
    const int32_t cKind = pFunction ? PapyrusFunction<int32_t, Actor, int32_t>(pFunction)(apActor, 1) : 0;
    return cKind > 0 && cKind < kKindMax ? static_cast<uint8_t>(cKind) : static_cast<uint8_t>(kFist);
}

bool HasBareHands(const Actor* apActor) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "GetEquippedItemType");
    if (!pFunction)
        return false;
    const PapyrusFunction<int32_t, Actor, int32_t> cAsk(pFunction);
    return cAsk(apActor, 0) == 0 && cAsk(apActor, 1) == 0;
}

// A dull knock on top of the game's own sound, for the blows that should be felt
void Thud(Actor* apAt, float aLoud) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName("TogetherRelics.esp");
    TESForm* pSound = pMod && pMod->IsLoaded() ? TESForm::GetById(pMod->GetFormId(0x8A0 + 16)) : nullptr; // Bash, loud at once
    auto& papyrus = World::Get().ctx().at<PapyrusService>();
    const void* pPlay = pSound ? papyrus.Get("Sound", "Play") : nullptr;
    if (!pPlay || !apAt->GetNiNode())
        return;
    const PapyrusFunction<int32_t, TESForm, TESObjectREFR*> cPlay(pPlay);
    const int32_t cInstance = cPlay(pSound, apAt);
    if (const void* pVolume = cInstance ? papyrus.Get("Sound", "SetInstanceVolume") : nullptr)
    {
        const PapyrusFunction<void, TESForm, int32_t, float> cVolume(pVolume);
        cVolume(nullptr, cInstance, std::clamp(aLoud, 0.f, 1.f));
    }
}

// The hands of time of one body
using TUpdateAnimation = void(TESObjectREFR*, float);
TUpdateAnimation* RealPlayerUpdate = nullptr;
TUpdateAnimation* RealActorUpdate = nullptr;

float TimeOf(uint32_t aWho, float aDelta) noexcept
{
    if (!s_hasStops.load(std::memory_order_relaxed) || !(aDelta > 0.f))
        return aDelta;
    std::scoped_lock _(s_lock);
    const auto cIt = std::find_if(s_stops.begin(), s_stops.end(), [&](const Stop& acStop) { return acStop.Who == aWho; });
    if (cIt == s_stops.end())
        return aDelta;
    float out = 0.f;
    const float cStill = std::min(cIt->Left, aDelta);
    if (cStill > 0.f)
    {
        out += cStill * kStopped;
        cIt->Owed += cStill * (1.f - kStopped);
        cIt->Left -= cStill;
    }
    const float cRest = aDelta - cStill, cMore = std::min(cIt->Owed, cRest * (kCatchUp - 1.f));
    cIt->Owed -= cMore;
    out += cRest + cMore;
    if (cIt->Left <= 0.f && cIt->Owed <= 1e-4f)
    {
        s_stops.erase(cIt);
        s_hasStops = !s_stops.empty();
    }
    return out;
}
// Whoever pressed a button on the ground gets up quicker: the game's own movement takes five seconds and a half
std::array<std::atomic<uint32_t>, 8> s_risers{};
constexpr float kRise = 2.4f;
float Rising(const TESObjectREFR* apWho) noexcept
{
    for (auto& one : s_risers)
        if (one.load(std::memory_order_relaxed) == apWho->formID)
        {
            const uint32_t cKnock = static_cast<const Actor*>(apWho)->actorState.GetKnockState();
            if (cKnock == 0)
                one = 0;
            return cKnock == 6 ? kRise : 1.f;
        }
    return 1.f;
}
void HookPlayerUpdate(TESObjectREFR* apThis, float aDelta)
{
    RealPlayerUpdate(apThis, TimeOf(apThis->formID, aDelta) * Rising(apThis));
}
void HookActorUpdate(TESObjectREFR* apThis, float aDelta)
{
    RealActorUpdate(apThis, TimeOf(apThis->formID, aDelta) * Rising(apThis));
}

TUpdateAnimation* TakeOver(const void* apObject, TUpdateAnimation* apHook) noexcept
{
    auto** pTable = *reinterpret_cast<TUpdateAnimation** const*>(apObject);
    DWORD old = 0;
    if (pTable[kUpdateAnimation] == apHook || !VirtualProtect(pTable + kUpdateAnimation, sizeof(void*), PAGE_READWRITE, &old))
        return nullptr;
    TUpdateAnimation* pReal = pTable[kUpdateAnimation];
    // Kept before the game can come by there
    (apHook == HookPlayerUpdate ? RealPlayerUpdate : RealActorUpdate) = pReal;
    std::atomic_thread_fence(std::memory_order_seq_cst);
    pTable[kUpdateAnimation] = apHook;
    VirtualProtect(pTable + kUpdateAnimation, sizeof(void*), old, &old);
    return pReal;
}

void Freeze(uint32_t aWho, float aSeconds) noexcept
{
    if (aSeconds <= 0.f)
        return;
    std::scoped_lock _(s_lock);
    auto it = std::find_if(s_stops.begin(), s_stops.end(), [&](const Stop& acStop) { return acStop.Who == aWho; });
    if (it == s_stops.end())
    {
        if (s_stops.size() >= 24)
            return;
        it = s_stops.insert(s_stops.end(), Stop{aWho});
    }
    it->Left = std::max(it->Left, aSeconds);
    s_hasStops = true;
}

void Bend(uint32_t aWho, const Vec& acKick, float aMiddle, float aNeck, float aSlow = 15.f) noexcept
{
    auto it = std::find_if(s_bent.begin(), s_bent.end(), [&](const Bent& acBent) { return acBent.Who == aWho; });
    if (it == s_bent.end())
    {
        if (s_bent.size() >= kMostBent)
            return;
        it = s_bent.insert(s_bent.end(), Bent{aWho});
    }
    it->Kick = acKick;
    it->KickLeft = 0.05f;
    it->Middle = aMiddle;
    it->Neck = aNeck;
    it->Slow = aSlow;
}

// Where a blow of these arts lands on them, when it is one
std::optional<HitFeel::Touch> StruckAt(uint32_t aBy, uint32_t aWhom) noexcept
{
    std::scoped_lock _(s_lock);
    for (const HitFeel::Touch& touch : s_touches)
    {
        if (touch.Who == aBy && touch.Whom == aWhom && touch.At < HitFeel::Touch::kNeckHold)
            return touch;
    }
    return std::nullopt;
}

bool IsSwinging(const Actor* apActor) noexcept
{
    const uint32_t cState = apActor->actorState.GetAttackState();
    return cState >= 1 && cState <= 7;
}

// The blade in the eyes' own axes, or before the body in third person
void WatchBlade(PlayerCharacter* apPlayer, NiAVObject* apEyes, float aDelta) noexcept
{
    const Names& names = NamesNow();
    NiNode* pBody = apPlayer->GetNiNode();
    s_bladeBefore = s_blade;
    Vec way{};
    float most = 0.f;
    static Vec s_lastEdge[2]{};
    if (pBody && aDelta > 0.f)
    {
        const bool cIsOwnEyes = apEyes && PlayerCamera::Get()->currentState && PlayerCamera::Get()->currentState->id == TESCameraState::kFirstPerson;
        s_edgeFrom = cIsOwnEyes ? PlacedOf(apEyes).At : Vec{apPlayer->position.x, apPlayer->position.y, apPlayer->position.z + 100.f};
        s_edgeStep = aDelta;
        const Turn cToEyes = PlacedOf(apEyes).World.Back();
        const Vec cEyes = PlacedOf(apEyes).At;
        const bool cIsFist = KindOf(apPlayer) == kFist;
        for (int i = 0; i < 2; ++i)
        {
            const BSFixedString& name = cIsFist ? (i ? names.LeftHand : names.RightHand) : (i ? names.Left : names.Right);
            NiAVObject* pHand = pBody->GetByName(const_cast<BSFixedString&>(name));
            if (!pHand)
                continue;
            const Placed& hand = PlacedOf(pHand);
            const Vec cAlong{hand.World.Row[0].y, hand.World.Row[1].y, hand.World.Row[2].y}; // a blade lies on the second axis
            const Vec cTip = cToEyes * (hand.At + cAlong * (cIsFist ? 5.f : 50.f) - cEyes);
            const Vec cWay = (cTip - s_lastTip[i]) / aDelta;
            const Vec cEdge = hand.At + cAlong * (cIsFist ? 5.f : 40.f) - s_edgeFrom, cEdgeWay = (cEdge - s_lastEdge[i]) / aDelta;
            s_lastEdge[i] = cEdge;
            if (s_hasTip && glm::length(cWay) > most && glm::length(cWay) < 9000.f)
            {
                most = glm::length(cWay);
                way = cWay;
                s_edge = cEdge;
                s_edgeWay = cEdgeWay;
            }
            s_lastTip[i] = cTip;
        }
        s_hasTip = true;
    }
    else
        s_hasTip = false;
    s_blade = most;
    s_bladeWay = way;
}

// Whether the blade is where they are, with the next picture at the latest: as far round as they stand, or past them already
bool HasReached(uint32_t aWhom) noexcept
{
    Actor* pAt = Cast<Actor>(TESForm::GetById(aWhom));
    NiNode* pBody = pAt ? pAt->GetNiNode() : nullptr;
    if (!pBody)
        return true;
    static BSFixedString s_chest("NPC Spine2 [Spn2]");
    NiAVObject* pChest = pBody->GetByName(s_chest);
    const Vec cThere = (pChest ? PlacedOf(pChest).At : Vec{pAt->position.x, pAt->position.y, pAt->position.z + 80.f}) - s_edgeFrom;
    const float cFar = glm::length(cThere), cFast = glm::length(s_edgeWay);
    if (cFar < 1.f || cFast < 1.f)
        return true;
    const Vec cNext = s_edge + s_edgeWay * std::min(s_edgeStep, 0.02f);
    return glm::dot(cNext - cThere * (glm::length(cNext) / cFar), s_edgeWay / cFast) >= -6.f;
}

void Show(const Blow& acBlow, PlayerCharacter* apPlayer, NiAVObject* apEyes, const Wish& acWish) noexcept
{
    Actor* pBy = Cast<Actor>(TESForm::GetById(acBlow.By));
    Actor* pAt = Cast<Actor>(TESForm::GetById(acBlow.At));
    if (!pAt || !pAt->GetNiNode())
        return;
    const Vec cAt{pAt->position.x, pAt->position.y, pAt->position.z}, cMe{apPlayer->position.x, apPlayer->position.y, apPlayer->position.z};
    if (glm::distance(cAt, cMe) > kNear)
        return;
    const bool cIsMine = pBy == apPlayer, cIsMe = pAt == apPlayer;
    const Weight& cWeight = kWeights[pBy && !acBlow.IsShot ? KindOf(pBy) : static_cast<uint8_t>(kDagger)];
    float force = cWeight.Force * (acBlow.IsPower ? kPowerForce : 1.f) * (acBlow.IsKill ? kKillForce : 1.f) * (acBlow.IsBlocked ? 0.55f : 1.f) * acWish.All;
    float stop = cWeight.Stop * (acBlow.IsPower ? kPowerStop : 1.f) * (acBlow.IsKill ? kKillStop : 1.f) * acWish.All * acWish.Stop;
    stop = std::min(stop, kLongestStop);

    // One swing is one stop, however many it strikes
    const auto cNow = Clock::now();
    std::erase_if(s_swings, [&](const Swing& acSwing) { return cNow - acSwing.When > kOneSwing; });
    const bool cIsFirst = std::none_of(s_swings.begin(), s_swings.end(), [&](const Swing& acSwing) { return acSwing.By == acBlow.By; });
    if (pBy && !acBlow.IsShot && cIsFirst && !(cIsMine && SpecialAttackService::IsHeld() && !BrawlService::IsBusy()))
    {
        s_swings.push_back({acBlow.By, cNow});
        Freeze(acBlow.By, stop);
        if (cIsMine || cIsMe)
            Freeze(acBlow.At, stop * kVictimStop);
    }

    // They bend away from whoever struck, and to the side the blade went
    Vec way = pBy ? cAt - Vec{pBy->position.x, pBy->position.y, pBy->position.z} : Vec{};
    way.z = 0.f;
    way = glm::length(way) > 1.f ? glm::normalize(way) : Vec{std::sin(pAt->rotation.z), std::cos(pAt->rotation.z), 0.f} * -1.f;
    if (cIsMine && s_blade > 200.f)
    {
        Vec side = PlacedOf(apEyes).World * (s_bladeWay / s_blade);
        side.z = 0.f;
        way += side * 0.8f;
        if (glm::length(way) > 0.1f)
            way = glm::normalize(way);
    }
    if (!pAt->IsDead() && !pAt->actorState.IsKnockedDown())
    {
        // In the face: the head flies back, the body hardly moves. In the belly: they fold over the fist. Else all of them goes along
        const auto cTouch = StruckAt(acBlow.By, acBlow.At);
        const auto cPart = cTouch ? std::optional{cTouch->At} : std::nullopt;
        const float cMiddle = !cPart ? 1.f : *cPart == HitFeel::Touch::kHead ? 0.45f : *cPart == HitFeel::Touch::kBelly ? -1.5f : *cPart >= HitFeel::Touch::kThigh ? -0.6f : 1.2f;
        const float cNeck = !cPart ? 0.7f : *cPart == HitFeel::Touch::kHead ? 2.4f : *cPart == HitFeel::Touch::kBelly ? -0.8f : 0.5f;
        if (cTouch && cTouch->Hard > 0.f)
        {
            // These arts: a hook spins the head and the shoulders round, an uppercut throws the chin up, a knee folds them, a straight one rocks them back
            const Vec cLeft{-way.y, way.x, 0.f}, cGoes = glm::normalize(way * (1.f - 0.6f * std::abs(cTouch->Side)) + cLeft * cTouch->Side + Vec{0.f, 0.f, 1e-4f});
            const bool cIsHead = *cPart == HitFeel::Touch::kHead, cIsBelly = *cPart == HitFeel::Touch::kBelly;
            const Vec cTurns = (Vec{-cGoes.y, cGoes.x, 0.f} + Vec{0.f, 0.f, -0.9f * cTouch->Side}) * (8.f * kDegree * cTouch->Hard * (acBlow.IsBlocked ? 0.5f : 1.f) * acWish.Flinch * acWish.All);
            Bend(acBlow.At, cTurns, cIsHead ? 0.8f : cIsBelly ? -1.7f : cMiddle, cIsHead ? 1.1f + 0.4f * cTouch->Up : cIsBelly ? -0.9f : cNeck, cTouch->Hard > 1.2f ? 9.5f : 12.f);
        }
        else
            Bend(acBlow.At, Vec{-way.y, way.x, 0.f} * (10.f * kDegree * force * acWish.Flinch), cMiddle, cNeck); // about this axis their top goes along the way
    }

    if (cIsMine && !acBlow.IsShot && cIsFirst)
    {
        // The blade meets something: the eyes are held back for a moment and go down with it
        const Vec cGoes = s_blade > 1.f ? s_bladeWay / s_blade : Vec{0.f, 1.f, 0.f};
        s_lean.Speed += Vec{0.35f - cGoes.z * 0.5f, 0.45f * cGoes.x, -0.55f * cGoes.x} * ((acBlow.IsBlocked ? -1.4f : 1.f) * force * kJolt);
        if (acBlow.IsPower || acBlow.IsKill || cWeight.Force > 1.2f)
            Thud(pAt, (acBlow.IsKill ? 0.55f : 0.35f) * std::min(1.f, force));
    }
    if (cIsMe && !acBlow.IsBlocked)
    {
        const Vec cFrom = PlacedOf(apEyes).World.Back() * way; // where the blow sends the head, in its own axes
        s_lean.Speed += Vec{-cFrom.y * 1.5f, cFrom.x * 1.2f, -cFrom.x * 0.9f} * (force * kJolt);
    }
    if (s_tells)
        spdlog::info("Hit feel: {:X} strikes {:X}{}{}{}, blade {:.0f}, {} ms after it counted, stops {:.0f} ms, force {:.2f}", acBlow.By, acBlow.At, acBlow.IsPower ? " power" : "", acBlow.IsBlocked ? " blocked" : "", acBlow.IsKill ? " kill" : "",
                     s_blade, std::chrono::duration_cast<std::chrono::milliseconds>(cNow - acBlow.When).count(), stop * 1000.f, force);
}

// The eyes themselves: only this picture, not where the player looks or strikes
void TurnEyes(NiAVObject* apEyes, const Turn& acTurn, const Vec& acBy) noexcept
{
    Placed& eyes = PlacedOf(apEyes);
    const Vec cAt = eyes.At;
    eyes.World = acTurn * eyes.World;
    eyes.At += acBy;
    // Where the world lies as seen from them: what it was, after the way back
    float(&see)[4][4] = *reinterpret_cast<float(*)[4][4]>(reinterpret_cast<uint8_t*>(apEyes) + kWorldToEyes);
    const Turn cBack = acTurn.Back();
    const Vec cOff = cAt - cBack * (cAt + acBy);
    for (auto& row : see)
    {
        const Vec cRow{row[0], row[1], row[2]};
        row[3] += glm::dot(cRow, cOff);
        for (int k = 0; k < 3; ++k)
            row[k] = cRow.x * cBack.Row[0][k] + cRow.y * cBack.Row[1][k] + cRow.z * cBack.Row[2][k];
    }
}

bool IsSame(const Placed& acA, const Placed& acB) noexcept
{
    return std::memcmp(&acA, &acB, sizeof(Placed)) == 0;
}

void PutEyesBack(NiAVObject* apEyes) noexcept
{
    if (s_eyes.pWhose == apEyes && IsSame(PlacedOf(apEyes), s_eyes.Left))
    {
        PlacedOf(apEyes) = s_eyes.Was;
        std::memcpy(reinterpret_cast<uint8_t*>(apEyes) + kWorldToEyes, s_eyes.WasSee, sizeof(s_eyes.WasSee));
    }
    s_eyes.pWhose = nullptr;
}
// Whoever reaches for somebody
struct Lay
{
    Vec Place;
    Joint Hand;
};
// Where a hand lies, from the neck bone in its own axes, as the animations are drawn (tools/contact.py)
constexpr Lay kLays[2][2]{
    {{{-5.3517f, -7.5111f, -4.6035f}, {0.6778f, -0.2247f, 0.4857f, -0.5042f}}, {{9.1695f, -3.9931f, -4.6877f}, {0.7208f, 0.4500f, -0.3980f, -0.3457f}}},
    {{{-12.9422f, 5.7178f, 1.6754f}, {0.4032f, -0.7143f, -0.0196f, 0.5716f}}, {{2.1562f, -10.6709f, 3.5331f}, {0.3203f, -0.0018f, 0.8808f, -0.3487f}}}};
struct Reached
{
    uint32_t Who{};
    uint8_t Limb{};
    Placed Left{};
    int Part{-1}, Wanted{-1}; // another part of them is struck than the move wanted
};
std::vector<Reached> s_reached;

// Shoulder and elbow, or hip and knee, turn so that the hand or the foot gets there
void ReachOne(const HitFeel::Touch& acTouch, bool aIsFirst) noexcept
{
    struct Limb
    {
        BSFixedString Upper, Lower, End;
    };
    static const Limb s_limbs[]{{"NPC R UpperArm [RUar]", "NPC R Forearm [RLar]", "NPC R Hand [RHnd]"},
                                {"NPC L UpperArm [LUar]", "NPC L Forearm [LLar]", "NPC L Hand [LHnd]"},
                                {"NPC R Thigh [RThg]", "NPC R Calf [RClf]", "NPC R Foot [Rft ]"},
                                {"NPC L Thigh [LThg]", "NPC L Calf [LClf]", "NPC L Foot [Lft ]"}};
    static const BSFixedString s_neck{"NPC Neck [Neck]"}, s_parts[]{"NPC Head [Head]", "NPC Spine2 [Spn2]", "NPC Spine1 [Spn1]"};
    Actor* pWho = Cast<Actor>(TESForm::GetById(acTouch.Who));
    Actor* pWhom = Cast<Actor>(TESForm::GetById(acTouch.Whom));
    NiNode* pBody = pWho ? pWho->GetNiNode() : nullptr;
    NiNode* pOther = pWhom ? pWhom->GetNiNode() : nullptr;
    if (!pBody || !pOther || acTouch.Limb > 7 || acTouch.How <= 0.f || (aIsFirst && pWho == PlayerCharacter::Get()))
        return;
    const bool cIsJoint = acTouch.Limb > 3; // the elbow or the knee itself
    const Limb& limb = s_limbs[acTouch.Limb & 3];
    const Placed *pUpper = Find(pBody, limb.Upper), *pLower = Find(pBody, limb.Lower), *pEnd = Find(pBody, limb.End);
    const bool cIsWrist = acTouch.At >= HitFeel::Touch::kWrist, cIsHold = acTouch.At >= HitFeel::Touch::kNeckHold && !cIsWrist;
    const Placed* pPart = Find(pOther, cIsHold ? s_neck : s_parts[std::min<int>(acTouch.At, 2)]);
    if (!pUpper || !pLower || !pEnd || !pPart)
        return;
    if (!cIsWrist && !cIsHold && !cIsJoint && acTouch.At <= HitFeel::Touch::kShin)
    {
        // One of them stands higher: what is out of reach gives way to the part that isn't
        const float cSpan = glm::length(pLower->At - pUpper->At) + glm::length(pEnd->At - pLower->At) + 22.f * pEnd->Scale;
        float up = 0.f; // of the part asked for last, from the shoulder or the hip
        const auto cMisses = [&](int aAt) noexcept
        {
            if (aAt < 3)
            {
                const Placed* pSpot = Find(pOther, s_parts[aAt]);
                up = pSpot ? std::abs(pSpot->At.z - pUpper->At.z) : 0.f;
                return pSpot ? glm::length(pSpot->At - pUpper->At) - cSpan : 1e9f;
            }
            float best = 1e9f;
            for (int i = 2; i < 4; ++i)
            {
                const Placed *pFrom = Find(pOther, aAt == 3 ? s_limbs[i].Upper : s_limbs[i].Lower), *pTo = Find(pOther, aAt == 3 ? s_limbs[i].Lower : s_limbs[i].End);
                if (!pFrom || !pTo)
                    continue;
                if (const Vec cSpot = pFrom->At + (pTo->At - pFrom->At) * 0.6f - pUpper->At; glm::length(cSpot) - cSpan < best)
                {
                    best = glm::length(cSpot) - cSpan;
                    up = std::abs(cSpot.z);
                }
            }
            return best;
        };
        const int cWas = static_cast<int>(acTouch.At);
        int at = cWas;
        auto known = std::find_if(s_reached.begin(), s_reached.end(), [&](const Reached& acOne) { return acOne.Who == acTouch.Who && acOne.Limb == acTouch.Limb; });
        if (known != s_reached.end() && known->Part == cWas)
            at = cWas; // chosen a moment ago
        else if (known != s_reached.end() && known->Part >= 0 && known->Wanted == cWas)
            at = known->Part;
        else if (float misses = cMisses(cWas); misses > 8.f && up > (acTouch.Limb < 2 ? 46.f : 62.f))
            for (int by = 1; by < 5 && misses > 4.f; ++by) // the nearest part that will do
                for (const int i : {cWas - by, cWas + by})
                    if (const float cThis = i >= 0 && i < (acTouch.Limb < 2 ? 4 : 5) ? cMisses(i) : 1e9f; cThis + 6.f < misses && misses > 4.f)
                    {
                        misses = cThis;
                        at = i;
                    }
        if (at != cWas)
        {
            HitFeel::Touch other = acTouch;
            other.At = static_cast<decltype(other.At)>(at);
            if (known == s_reached.end())
                known = s_reached.insert(s_reached.end(), Reached{acTouch.Who, acTouch.Limb});
            if (s_tells && known->Part != at)
                spdlog::info("Hit feel: limb {} strikes part {} instead of {}", acTouch.Limb, at, cWas);
            known->Part = at;
            known->Wanted = cWas;
            return ReachOne(other, aIsFirst);
        }
    }
    Vec middle = pPart->At; // of what they are struck at
    if (cIsWrist)
    {
        const Placed *pRight = Find(pOther, s_limbs[0].End), *pLeft = Find(pOther, s_limbs[1].End);
        if (!pRight || !pLeft || cIsJoint)
            return;
        middle = acTouch.At == HitFeel::Touch::kWrists ? (pRight->At + pLeft->At) * 0.5f : ((acTouch.Limb & 1) != 0) == (acTouch.At == HitFeel::Touch::kWrist) ? pLeft->At : pRight->At;
    }
    if (acTouch.At == HitFeel::Touch::kThigh || acTouch.At == HitFeel::Touch::kShin)
    {
        float best = 1e9f;
        for (int i = 2; i < 4; ++i)
        {
            const Placed *pFrom = Find(pOther, acTouch.At == HitFeel::Touch::kThigh ? s_limbs[i].Upper : s_limbs[i].Lower), *pTo = Find(pOther, acTouch.At == HitFeel::Touch::kThigh ? s_limbs[i].Lower : s_limbs[i].End);
            if (!pFrom || !pTo)
                return;
            const float cSpan = glm::length(pLower->At - pUpper->At) + glm::length(pEnd->At - pLower->At);
            Vec cHere = pFrom->At + (pTo->At - pFrom->At) * 0.6f;
            for (float part = 0.5f; part > 0.05f && glm::length(cHere - pUpper->At) > cSpan + 14.f * pEnd->Scale; part -= 0.1f) // out of the foot's reach: further up
                cHere = pFrom->At + (pTo->At - pFrom->At) * part;
            if (const float cAway = glm::length(cHere - pUpper->At); cAway < best)
            {
                best = cAway;
                middle = cHere;
            }
        }
    }
    auto reached = std::find_if(s_reached.begin(), s_reached.end(), [&](const Reached& acOne) { return acOne.Who == acTouch.Who && acOne.Limb == acTouch.Limb; });
    if (reached != s_reached.end() && IsSame(*pEnd, reached->Left))
        return; // the game hasn't moved them since
    constexpr float kThick[]{8.f, 12.f, 11.f, 8.f, 6.f};
    if (cIsJoint)
    {
        const Vec cFrom{pUpper->At.x - middle.x, pUpper->At.y - middle.y, 0.f}, cIs = pLower->At - pUpper->At;
        if (glm::length(cFrom) < 1.f || glm::length(cIs) < 5.f)
            return;
        Vec to = middle + glm::normalize(cFrom) * ((kThick[acTouch.At] + 4.f) * pPart->Scale);
        to.z += acTouch.At == HitFeel::Touch::kHead ? 4.f * pPart->Scale : 0.f;
        const float cFar = glm::length(to - pLower->At), cHow = acTouch.How * std::clamp(2.f - cFar / acTouch.Most, 0.f, 1.f);
        const Vec cThere = to - pUpper->At, cAxis = glm::cross(cIs, cThere);
        if (cHow <= 0.f || !IsGood(to) || glm::length(cAxis) < 1e-3f)
            return;
        TurnPart(pBody, limb.Upper, About(cAxis, std::min(0.6f, std::atan2(glm::length(cAxis), glm::dot(cIs, cThere))) * cHow));
        if (reached == s_reached.end())
            reached = s_reached.insert(s_reached.end(), Reached{acTouch.Who, acTouch.Limb});
        reached->Left = *Find(pBody, limb.End);
        if (s_tells)
            spdlog::info("Hit feel: limb {} of {:X} is {:.1f} from {:X}, by {:.2f}, now {:.1f}", acTouch.Limb, acTouch.Who, cFar, acTouch.Whom, cHow, glm::length(Find(pBody, limb.Lower)->At - to));
        return;
    }
    Vec cUpper = pUpper->At, cLower = pLower->At, cEnd = pEnd->At;
    const Turn cHand = pEnd->World;
    Turn held = cHand;
    Vec goal;
    Turn lies = cHand;
    if (cIsHold)
    {
        const Lay& cLay = kLays[acTouch.At == HitFeel::Touch::kThroat][acTouch.Limb & 1];
        goal = pPart->At + pPart->World * (cLay.Place * pPart->Scale);
        lies = pPart->World * FromJoint(cLay.Hand, 1.f);
    }
    else if (cIsWrist) // the palm around it: the hand comes from its own shoulder
    {
        const Vec cFrom = cUpper - middle;
        if (glm::length(cFrom) < 6.f)
            return;
        goal = middle + glm::normalize(cFrom) * (5.5f * pEnd->Scale);
    }
    else
    {
        // The knuckles, or the foot itself, onto the skin on their side of the body
        const bool cIsHand = acTouch.Limb < 2;
        const Vec cTip = cIsHand ? cEnd + Vec{cHand.Row[0].z, cHand.Row[1].z, cHand.Row[2].z} * ((acTouch.Long != 0.f ? acTouch.Long : 8.f) * pEnd->Scale) : cEnd + glm::normalize(cEnd - cLower) * ((acTouch.Long != 0.f ? acTouch.Long : 10.f) * pEnd->Scale);
        Vec from{cUpper.x - middle.x, cUpper.y - middle.y, 0.f};
        if (glm::length(from) < 1.f)
            return;
        Vec skin = middle + glm::normalize(from) * (kThick[acTouch.At] * pPart->Scale);
        skin.z += acTouch.At == HitFeel::Touch::kHead ? 4.f * pPart->Scale : 0.f;
        goal = cEnd + skin - cTip;
    }
    const float cFar = glm::length(goal - cEnd), cHow = acTouch.How * std::clamp(2.f - cFar / acTouch.Most, 0.f, 1.f);
    if (cHow <= 0.f || !IsGood(goal))
        return;
    goal = cEnd + (goal - cEnd) * cHow;
    const float a = glm::length(cLower - cUpper), b = glm::length(cEnd - cLower);
    if (a < 5.f || b < 5.f || a > 90.f || b > 90.f)
        return;
    // A straight arm isn't long enough: the back takes the shoulder there
    const Placed* pBack = Find(pBody, s_parts[2]);
    if (const float cMisses = glm::length(goal - cUpper) - (a + b) * 0.985f; cMisses > 0.f && acTouch.Limb < 2 && !cIsHold && !cIsWrist && pBack)
    {
        const Vec cPivot = pBack->At, cArm = cUpper - cPivot, cAbout = glm::cross(cArm, glm::normalize(goal - cUpper));
        if (const float cGains = glm::length(cAbout); cGains > 6.f)
        {
            TurnPart(pBody, s_parts[2], About(cAbout, std::min(0.42f, cMisses / cGains)));
            cUpper = pUpper->At;
            cLower = pLower->At;
            cEnd = pEnd->At;
            held = pEnd->World;
        }
    }
    const float cLong = std::clamp(glm::length(goal - cUpper), std::abs(a - b) * 1.05f + 1.f, (a + b) * 0.995f);
    const Vec cWay = glm::normalize(goal - cUpper), cToUpper = (cUpper - cLower) / a, cToEnd = (cEnd - cLower) / b;
    Vec hinge = glm::cross(cToUpper, cToEnd);
    if (glm::length(hinge) < 0.02f)
        hinge = glm::cross(cToUpper, Vec{0.f, 0.f, 1.f});
    if (glm::length(hinge) < 1e-3f)
        return;
    const float cNow = std::acos(std::clamp(glm::dot(cToUpper, cToEnd), -1.f, 1.f)), cWant = std::acos(std::clamp((a * a + b * b - cLong * cLong) / (2.f * a * b), -1.f, 1.f));
    const Turn cBends = About(hinge, cWant - cNow);
    const Vec cThen = glm::normalize(cLower + cBends * (cEnd - cLower) - cUpper);
    const Vec cAxis = glm::cross(cThen, cWay);
    const Turn cSwings = About(cAxis, std::atan2(glm::length(cAxis), glm::dot(cThen, cWay)));
    // The hand keeps how it is turned, or lies down on them
    const Turn cMissing = lies * cHand.Back();
    const float cAngle = std::acos(std::clamp((cMissing.Row[0].x + cMissing.Row[1].y + cMissing.Row[2].z - 1.f) * 0.5f, -1.f, 1.f));
    const Turn cLays = cAngle > 0.002f ? About(Vec{cMissing.Row[2].y - cMissing.Row[1].z, cMissing.Row[0].z - cMissing.Row[2].x, cMissing.Row[1].x - cMissing.Row[0].y}, cAngle * cHow) * cHand : cHand;
    TurnPart(pBody, limb.Lower, cBends);
    TurnPart(pBody, limb.Upper, cSwings);
    const Turn cIs = cSwings * (cBends * held);
    TurnPart(pBody, limb.End, cLays * cIs.Back());
    if (reached == s_reached.end())
        reached = s_reached.insert(s_reached.end(), Reached{acTouch.Who, acTouch.Limb});
    const Placed* pLeft = Find(pBody, limb.End);
    reached->Left = *pLeft;
    if (s_tells)
        spdlog::info("Hit feel: limb {} of {:X} is {:.1f} from {:X}, by {:.2f}, now {:.1f}", acTouch.Limb, acTouch.Who, cFar, acTouch.Whom, cHow, glm::length(pLeft->At - goal));
}

// Hip and knee, or shoulder and elbow, bend so that the end of the limb gets there. It keeps how it is turned
bool Carry(NiNode* apBody, const BSFixedString& acUpper, const BSFixedString& acLower, const BSFixedString& acEnd, Vec aGoal) noexcept
{
    const Placed *pUpper = Find(apBody, acUpper), *pLower = Find(apBody, acLower), *pEnd = Find(apBody, acEnd);
    if (!pUpper || !pLower || !pEnd || !IsGood(aGoal))
        return false;
    const Vec cUpper = pUpper->At, cLower = pLower->At, cEnd = pEnd->At;
    const Turn cHeld = pEnd->World;
    const float a = glm::length(cLower - cUpper), b = glm::length(cEnd - cLower);
    if (a < 5.f || b < 5.f || a > 90.f || b > 90.f || glm::length(aGoal - cUpper) < 1.f)
        return false;
    const float cLong = std::clamp(glm::length(aGoal - cUpper), std::abs(a - b) * 1.05f + 1.f, (a + b) * 0.995f);
    const Vec cWay = glm::normalize(aGoal - cUpper), cToUpper = (cUpper - cLower) / a, cToEnd = (cEnd - cLower) / b;
    const Vec cHinge = glm::cross(cToUpper, cToEnd);
    if (glm::length(cHinge) < 0.02f)
        return false;
    const float cNow = std::acos(std::clamp(glm::dot(cToUpper, cToEnd), -1.f, 1.f)), cWant = std::acos(std::clamp((a * a + b * b - cLong * cLong) / (2.f * a * b), -1.f, 1.f));
    const Turn cBends = About(cHinge, cWant - cNow);
    const Vec cThen = glm::normalize(cLower + cBends * (cEnd - cLower) - cUpper), cAxis = glm::cross(cThen, cWay);
    const Turn cSwings = About(cAxis, std::atan2(glm::length(cAxis), glm::dot(cThen, cWay)));
    TurnPart(apBody, acLower, cBends);
    TurnPart(apBody, acUpper, cSwings);
    const Turn cIs = cSwings * (cBends * cHeld);
    TurnPart(apBody, acEnd, cHeld * cIs.Back());
    return true;
}

struct Foot
{
    bool IsDown{};
    float StepLeft{};
    Vec Lock{}, Off{}, From{}, Was{}; // Was: from the middle of the body, as the animation had it
    Placed Left{};
    float Slid{}, Kept{}; // for tests: how far it would have gone along the ground, and went
    Vec Told{};
};
struct Stander
{
    uint32_t Who{};
    Clock::time_point Until{};
    Foot Feet[2];
    Vec Root{};
    bool IsNew{true};
};
std::vector<std::pair<uint32_t, Clock::time_point>> s_stand; // the lock above
std::vector<Stander> s_standers;                             // only the thread that draws
constexpr float kStepFor = 0.15f, kStepFar = 17.f, kStepMost = 36.f, kStepUp = 6.f;

void PlantFeet(float aDelta, bool aIsFirst) noexcept
{
    static const BSFixedString s_thigh[]{"NPC R Thigh [RThg]", "NPC L Thigh [LThg]"}, s_calf[]{"NPC R Calf [RClf]", "NPC L Calf [LClf]"}, s_foot[]{"NPC R Foot [Rft ]", "NPC L Foot [Lft ]"}, s_toe[]{"NPC R Toe0 [RToe]", "NPC L Toe0 [LToe]"};
    const auto cNow = Clock::now();
    std::vector<HitFeel::Touch> strikes;
    {
        std::scoped_lock _(s_lock);
        for (const auto& [cWho, cUntil] : s_stand)
        {
            auto it = std::find_if(s_standers.begin(), s_standers.end(), [&](const Stander& acOne) { return acOne.Who == cWho; });
            if (it == s_standers.end() && s_standers.size() < 48)
                it = s_standers.insert(s_standers.end(), Stander{cWho});
            if (it != s_standers.end())
                it->Until = cUntil;
        }
        strikes = s_touches;
    }
    for (size_t i = 0; i < s_standers.size();)
    {
        Stander& one = s_standers[i];
        Actor* pActor = Cast<Actor>(TESForm::GetById(one.Who));
        NiNode* pBody = pActor ? pActor->GetNiNode() : nullptr;
        const float cPast = std::chrono::duration<float>(cNow - one.Until).count();
        if (!pBody || pActor->IsDead() || pActor->actorState.IsKnockedDown() || cPast > 0.35f || (aIsFirst && pActor == PlayerCharacter::Get()))
        {
            if (s_tells && one.Feet[0].Slid + one.Feet[1].Slid > 1.f)
                spdlog::info("Hit feel: feet of {:X} would have slid {:.0f} and {:.0f}, slid {:.0f} and {:.0f}", one.Who, one.Feet[0].Slid, one.Feet[1].Slid, one.Feet[0].Kept, one.Feet[1].Kept);
            s_standers.erase(s_standers.begin() + i);
            continue;
        }
        ++i;
        const Placed *pFeet[2]{Find(pBody, s_foot[0]), Find(pBody, s_foot[1])}, *pToes[2]{Find(pBody, s_toe[0]), Find(pBody, s_toe[1])};
        if (!pFeet[0] || !pFeet[1] || !pToes[0] || !pToes[1] || (IsSame(*pFeet[0], one.Feet[0].Left) && IsSame(*pFeet[1], one.Feet[1].Left)))
            continue;
        const Vec cRoot{pActor->position.x, pActor->position.y, pActor->position.z};
        if (one.IsNew || glm::length(cRoot - one.Root) > 150.f)
        {
            const auto cUntil = one.Until;
            one = Stander{one.Who, cUntil};
            one.IsNew = false;
            one.Root = cRoot;
            for (int k = 0; k < 2; ++k)
                one.Feet[k].Was = pToes[k]->At - cRoot, one.Feet[k].Told = pToes[k]->At;
        }
        const Vec cGoes = aDelta > 1e-4f ? (cRoot - one.Root) / aDelta : Vec{};
        one.Root = cRoot;
        const float cScale = std::clamp(pToes[0]->Scale, 0.3f, 3.f);
        const Vec cToes[2]{pToes[0]->At, pToes[1]->At}, cAnkles[2]{pFeet[0]->At, pFeet[1]->At};
        const float cLowest = std::min(cToes[0].z, cToes[1].z);
        for (int k = 0; k < 2; ++k)
        {
            Foot& foot = one.Feet[k];
            const Vec cIs = cToes[k] - cRoot;
            const float cFast = aDelta > 1e-4f ? std::hypot(cIs.x - foot.Was.x, cIs.y - foot.Was.y) / aDelta : 0.f;
            foot.Was = cIs;
            const bool cStrikes = std::any_of(strikes.begin(), strikes.end(), [&](const HitFeel::Touch& acOne) { return acOne.Who == one.Who && acOne.How > 0.02f && acOne.Limb == 2 + k; });
            const bool cIsLow = !cStrikes && cPast < 0.2f && cToes[k].z < cLowest + 4.5f * cScale && cLowest < cRoot.z + 16.f && cLowest > cRoot.z - 30.f && cFast < 520.f;
            float up = 0.f;
            if (!cIsLow)
            {
                foot.IsDown = false;
                foot.StepLeft = 0.f;
                foot.Off *= std::exp(-aDelta / 0.05f);
            }
            else if (foot.StepLeft > 0.f)
            {
                foot.StepLeft = std::max(0.f, foot.StepLeft - aDelta);
                const float t = 1.f - foot.StepLeft / kStepFor, cSoft = t * t * (3.f - 2.f * t);
                Vec to = cToes[k] + Vec{cGoes.x, cGoes.y, 0.f} * std::min(0.07f, foot.StepLeft + 0.03f);
                const Vec cShown = foot.From + (to - foot.From) * cSoft;
                up = std::sin(t * 3.14159f) * kStepUp * cScale * std::min(1.f, glm::length(to - foot.From) / 25.f);
                foot.Off = cShown - cToes[k];
                foot.Lock = cShown;
                foot.IsDown = true;
            }
            else
            {
                if (!foot.IsDown)
                {
                    foot.IsDown = true;
                    foot.Lock = cToes[k] + foot.Off;
                }
                foot.Off = foot.Lock - cToes[k];
                const float cFar = std::hypot(foot.Off.x, foot.Off.y);
                if (cFar > kStepFar * cScale && (one.Feet[1 - k].StepLeft <= 0.f || cFar > kStepMost * cScale))
                {
                    foot.StepLeft = kStepFor;
                    foot.From = foot.Lock;
                }
            }
            foot.Off.z = 0.f;
            if (const float cFar = glm::length(foot.Off); cFar > 48.f * cScale)
                foot.Off *= 48.f * cScale / cFar;
            if (glm::length(foot.Off) > 0.3f || up > 0.3f)
                Carry(pBody, s_thigh[k], s_calf[k], s_foot[k], cAnkles[k] + foot.Off + Vec{0.f, 0.f, up});
            if (const Placed* pNow = Find(pBody, s_foot[k]))
                foot.Left = *pNow;
            if (const Placed* pToe = s_tells ? Find(pBody, s_toe[k]) : nullptr)
            {
                if (cIsLow && up < 0.5f)
                {
                    foot.Slid += cFast * aDelta * 0.f + std::hypot(cToes[k].x - foot.Told.x, cToes[k].y - foot.Told.y);
                    foot.Kept += std::hypot(pToe->At.x - foot.Lock.x, pToe->At.y - foot.Lock.y) > 1.f ? 1.f : 0.f;
                }
                foot.Told = cToes[k];
            }
        }
    }
}

// Like a wrestler: hips low and back over feet that stay, chest ahead, eyes up, both hands open before them. On top of whatever the game plays, so they walk with it
struct Low
{
    uint32_t Who{};
    float How{};
    bool IsAsked{};
    Placed Left{}, LeftFirst{};
};
std::vector<uint32_t> s_asked; // the lock above
std::vector<Low> s_low;        // only the thread that draws
float LowOf(uint32_t aWho) noexcept
{
    const auto it = std::find_if(s_low.begin(), s_low.end(), [&](const Low& acOne) { return acOne.Who == aWho; });
    return it == s_low.end() ? 0.f : it->How * it->How * (3.f - 2.f * it->How);
}

void CrouchAll(float aDelta, bool aIsFirst) noexcept
{
    static const BSFixedString s_leg[2][3]{{"NPC R Thigh [RThg]", "NPC R Calf [RClf]", "NPC R Foot [Rft ]"}, {"NPC L Thigh [LThg]", "NPC L Calf [LClf]", "NPC L Foot [Lft ]"}},
        s_arm[2][3]{{"NPC R UpperArm [RUar]", "NPC R Forearm [RLar]", "NPC R Hand [RHnd]"}, {"NPC L UpperArm [LUar]", "NPC L Forearm [LLar]", "NPC L Hand [LHnd]"}}, s_neck{"NPC Neck [Neck]"}, s_waist{"NPC Spine [Spn0]"};
    {
        std::scoped_lock _(s_lock);
        for (Low& one : s_low)
            one.IsAsked = false;
        for (const uint32_t cWho : s_asked)
        {
            auto it = std::find_if(s_low.begin(), s_low.end(), [&](const Low& acOne) { return acOne.Who == cWho; });
            if (it == s_low.end())
                it = s_low.insert(s_low.end(), Low{cWho});
            it->IsAsked = true;
        }
    }
    for (size_t i = 0; i < s_low.size();)
    {
        Low& one = s_low[i];
        one.How = std::clamp(one.How + aDelta * (one.IsAsked ? 4.5f : -7.f), 0.f, 1.f);
        Actor* pActor = Cast<Actor>(TESForm::GetById(one.Who));
        NiNode* pBody = pActor ? pActor->GetNiNode() : nullptr;
        if (!pBody || pActor->IsDead() || pActor->actorState.IsKnockedDown() || (!one.IsAsked && one.How <= 0.f))
        {
            s_low.erase(s_low.begin() + i);
            continue;
        }
        ++i;
        const float cHow = one.How * one.How * (3.f - 2.f * one.How);
        const bool cIsOwnEyes = aIsFirst && pActor == PlayerCharacter::Get();
        const Placed* pHand = Find(pBody, s_arm[0][2]);
        Placed& left = cIsOwnEyes ? one.LeftFirst : one.Left;
        if (!pHand || cHow <= 0.f || IsSame(*pHand, left)) // nobody has moved this body since
            continue;
        const float cSin = std::sin(pActor->rotation.z), cCos = std::cos(pActor->rotation.z), cSize = std::clamp(pHand->Scale, 0.3f, 3.f);
        const Vec cAhead{cSin, cCos, 0.f}, cRight{cCos, -cSin, 0.f};
        if (cIsOwnEyes) // the hands lower and further apart
        {
            for (int k = 0; k < 2; ++k)
                if (const Placed* pOne = Find(pBody, s_arm[k][2]))
                    Carry(pBody, s_arm[k][0], s_arm[k][1], s_arm[k][2], pOne->At + (cRight * (k ? -4.5f : 4.5f) + cAhead * 3.f - Vec{0.f, 0.f, 2.5f}) * (cHow * cSize));
        }
        else
        {
            const Placed *pFeet[2]{Find(pBody, s_leg[0][2]), Find(pBody, s_leg[1][2])};
            if (!pFeet[0] || !pFeet[1])
                continue;
            const Vec cFeet[2]{pFeet[0]->At, pFeet[1]->At};
            MoveAll(pBody, Turn{{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}}}, Vec{}, (cAhead * -5.f - Vec{0.f, 0.f, 9.f}) * (cHow * cSize));
            for (int k = 0; k < 2; ++k)
                Carry(pBody, s_leg[k][0], s_leg[k][1], s_leg[k][2], cFeet[k] + cRight * ((k ? -3.5f : 3.5f) * cHow * cSize));
            TurnPart(pBody, s_waist, About(cRight * (-22.f * kDegree * cHow)));
            TurnPart(pBody, s_neck, About(cRight * (17.f * kDegree * cHow)));
            const Placed *pRight = Find(pBody, s_arm[0][0]), *pLeft = Find(pBody, s_arm[1][0]);
            if (!pRight || !pLeft)
                continue;
            const Vec cMiddle = (pRight->At + pLeft->At) * 0.5f;
            for (int k = 0; k < 2; ++k)
                if (const Placed* pOne = Find(pBody, s_arm[k][2]))
                {
                    const Vec cWant = cMiddle + (cRight * (k ? -17.f : 18.f) + cAhead * (k ? 31.f : 27.f) + Vec{0.f, 0.f, k ? -7.f : -13.f}) * cSize;
                    Carry(pBody, s_arm[k][0], s_arm[k][1], s_arm[k][2], pOne->At + (cWant - pOne->At) * (0.85f * cHow));
                }
        }
        CloseFists(pBody, cHow, cIsOwnEyes, true);
        if (const Placed* pNow = Find(pBody, s_arm[0][2]))
            left = *pNow;
    }
}

void ReachAll(bool aIsFirst) noexcept
{
    std::vector<HitFeel::Touch> now;
    {
        std::scoped_lock _(s_lock);
        now = s_touches;
    }
    if (now.empty())
        s_reached.clear();
    for (const HitFeel::Touch& touch : now)
        ReachOne(touch, aIsFirst);
}
} // namespace

void HitFeel::Reach(std::vector<Touch> aTouches) noexcept
{
    std::scoped_lock _(s_lock);
    s_touches = std::move(aTouches);
}

void HitFeel::Stand(const std::vector<uint32_t>& acWho) noexcept
{
    const auto cNow = Clock::now();
    std::scoped_lock _(s_lock);
    std::erase_if(s_stand, [&](const auto& acOne) { return cNow - acOne.second > 400ms; });
    for (const uint32_t cWho : acWho)
    {
        const auto it = std::find_if(s_stand.begin(), s_stand.end(), [&](const auto& acOne) { return acOne.first == cWho; });
        if (it != s_stand.end())
            it->second = cNow;
        else
            s_stand.emplace_back(cWho, cNow);
    }
}

void HitFeel::Rise(uint32_t aWho) noexcept
{
    static size_t s_next = 0;
    if (std::none_of(s_risers.begin(), s_risers.end(), [&](const auto& acOne) { return acOne.load() == aWho; }))
        s_risers[s_next++ % s_risers.size()] = aWho;
}

void HitFeel::Crouch(const std::vector<uint32_t>& acWho) noexcept
{
    std::scoped_lock _(s_lock);
    s_asked = acWho;
}

void HitFeel::Lean(float aDown, float aRight, float aAhead, float aUp) noexcept
{
    s_wanted = {Vec{-aDown, aRight, 0.f}, Vec{0.f, aAhead, aUp}, Clock::now() + 1200ms};
}

float HitFeel::Behind(uint32_t aWho) noexcept
{
    if (!s_hasStops.load(std::memory_order_relaxed))
        return 0.f;
    std::scoped_lock _(s_lock);
    const auto cIt = std::find_if(s_stops.begin(), s_stops.end(), [&](const Stop& acStop) { return acStop.Who == aWho; });
    return cIt == s_stops.end() ? 0.f : cIt->Owed;
}

void HitFeel::Tell(bool aOn) noexcept
{
    s_tells = aOn;
}

void HitFeel::OnBlow(Actor* apVictim, const void* apHit, bool aWasDead) noexcept
{
    const auto* pHit = static_cast<const HitData*>(apHit);
    if (!apVictim || !pHit || aWasDead || !pHit->hBy)
        return;
    const TESObjectREFR* pBy = TESObjectREFR::GetByHandle(pHit->hBy);
    if (!pBy || pBy == apVictim)
        return;
    if (apVictim == PlayerCharacter::Get())
        BrawlService::NoteHit();
    Blow blow{pBy->formID, apVictim->formID, (pHit->Flags & kPowered) != 0, pHit->Blocked > 0.f, apVictim->IsDead() || apVictim->GetActorValue(ActorValueInfo::kHealth) <= 0.f, pHit->hSource != 0, Clock::now()};
    std::scoped_lock _(s_lock);
    if (s_blows.size() < 32)
        s_blows.push_back(blow);
}

void HitFeel::Draw() noexcept
{
    static Clock::time_point s_before = Clock::now();
    const auto cNow = Clock::now();
    const float cDelta = std::clamp(std::chrono::duration<float>(cNow - s_before).count(), 0.f, 0.1f);
    s_before = cNow;

    auto* pPlayer = PlayerCharacter::Get();
    auto* pCamera = PlayerCamera::Get();
    NiNode* pRoot = pCamera ? pCamera->TESCamera::cameraRoot.object : nullptr;
    NiAVObject* pLens = pRoot && pRoot->children.length ? pRoot->children.data[0] : nullptr;
    const TESCameraState* pState = pCamera ? pCamera->TESCamera::currentState : nullptr;
    std::vector<Blow> now;
    const UI* pUI = UI::Get();
    if (!pPlayer || !pPlayer->GetNiNode() || !pLens || !pState || (pUI && pUI->IsGamePaused()))
    {
        s_hasTip = false;
        if (pUI && pUI->IsGamePaused())
            return; // nothing moves, what was there is still in place
        std::scoped_lock _(s_lock);
        s_blows.clear();
        return;
    }
    if (!RealPlayerUpdate)
    {
        TakeOver(pPlayer, HookPlayerUpdate);
        spdlog::info("Hit feel: the player's time {}", RealPlayerUpdate ? "can stop" : "can't stop");
    }
    PutEyesBack(pLens);
    const Wish& wish = WishNow();
    const bool cIsFirst = pState->id == TESCameraState::kFirstPerson;
    const Names& names = NamesNow();

    WatchBlade(pPlayer, pRoot, cDelta);
    const float cReal = KindOf(pPlayer) == kFist ? 300.f : 500.f; // slower is only on its way back for the swing
    const bool cSwings = IsSwinging(pPlayer) && !SpecialAttackService::IsHeld();

    {
        std::scoped_lock _(s_lock);
        for (size_t i = 0; i < s_blows.size();)
        {
            Blow& blow = s_blows[i];
            // The own blade is waited for: until it is where they are. A fist until it is past its fastest
            const bool cWaits = blow.By == pPlayer->formID && !blow.IsShot && cNow - blow.When < kWaitForBlade && std::none_of(s_touches.begin(), s_touches.end(), [&](const HitFeel::Touch& acTouch) { return acTouch.Who == blow.By && acTouch.Whom == blow.At; }) && (s_blade < cReal || (KindOf(pPlayer) == kFist ? s_blade >= s_bladeBefore * 0.97f : !HasReached(blow.At)));
            if (cWaits)
            {
                ++i;
                continue;
            }
            now.push_back(blow);
            s_blows.erase(s_blows.begin() + i);
        }
    }
    for (const Blow& blow : now)
    {
        if (!RealActorUpdate)
        {
            Actor* pOther = Cast<Actor>(TESForm::GetById(blow.At == pPlayer->formID ? blow.By : blow.At));
            if (pOther && pOther != pPlayer)
                TakeOver(pOther, HookActorUpdate);
        }
        Show(blow, pPlayer, pRoot, wish);
    }

    // Whoever is struck
    for (size_t i = 0; i < s_bent.size();)
    {
        Bent& bent = s_bent[i];
        Actor* pActor = Cast<Actor>(TESForm::GetById(bent.Who));
        NiNode* pBody = pActor ? pActor->GetNiNode() : nullptr;
        const bool cKicked = bent.KickLeft > 0.f;
        bent.KickLeft -= cDelta;
        bent.Body.Step(cKicked ? bent.Kick * 2.2f : Vec{}, cKicked ? 34.f : bent.Slow, cKicked ? 0.8f : bent.Slow < 15.f ? 0.8f : 0.62f, cDelta);
        if (!pBody || pActor->IsDead() || pActor->actorState.IsKnockedDown() || (!cKicked && bent.Body.IsStill()))
        {
            s_bent.erase(s_bent.begin() + i);
            continue;
        }
        ++i;
        NiAVObject* pSpine = pActor == pPlayer && cIsFirst ? nullptr : pBody->GetByName(const_cast<BSFixedString&>(names.Spine));
        if (!pSpine || IsSame(PlacedOf(pSpine), bent.Last))
            continue;
        TurnPart(pBody, names.Spine, About(bent.Body.At * bent.Middle));
        TurnPart(pBody, names.Neck, About(bent.Body.At * bent.Neck));
        bent.Last = PlacedOf(pSpine);
    }

    CrouchAll(cDelta, cIsFirst);
    PlantFeet(cDelta, cIsFirst);
    ReachAll(cIsFirst);

    const uint32_t cDrawn = pPlayer->actorState.GetWeaponState();
    const bool cFistsUp = cDrawn >= 2 && cDrawn <= 4 && !pPlayer->actorState.IsKnockedDown() && LowOf(pPlayer->formID) < 0.3f && HasBareHands(pPlayer);
    s_fistsUp = std::clamp(s_fistsUp + (cFistsUp ? cDelta : -cDelta) * 6.f, 0.f, 1.f);
    if (s_fistsUp > 0.f && wish.All > 0.f)
        CloseFists(pPlayer->GetNiNode(), s_fistsUp, cIsFirst);

    // The own eyes and arms. In their axes: x to the right, y ahead, z up
    const float cEyesHow = wish.All * wish.Eyes * (cIsFirst ? 1.f : 0.45f);
    Vec lean{}, push{};
    if (cSwings && s_blade > 60.f)
    {
        const float cHow = std::min(1.f, s_blade / 2250.f);
        const Vec cGoes = s_bladeWay / s_blade;
        // To the right with a blade that goes right, down with one that goes down, and a little over to that side
        lean = Vec{cGoes.z * 2.6f, cGoes.x * 2.8f, -cGoes.x * 3.2f} * cHow;
        push = Vec{cGoes.x * 1.5f, 2.6f, cGoes.z * 1.2f} * cHow;
    }
    if (cNow < s_wanted.Until)
    {
        lean += s_wanted.Lean;
        push += s_wanted.Push;
    }
    s_lean.Step(lean, 17.f, 0.66f, cDelta);
    s_push.Step(push, 15.f, 0.7f, cDelta);
    if (glm::length(s_lean.At) > 9.f)
        s_lean.At *= 9.f / glm::length(s_lean.At);
    if (cEyesHow <= 0.f || (s_lean.IsStill() && s_push.IsStill()))
        return;

    const Placed head = PlacedOf(pRoot);
    const Vec cSpin = head.World * (s_lean.At * (kDegree * cEyesHow)), cBy = head.World * (s_push.At * cEyesHow);
    if (cIsFirst && pPlayer->actorState.GetWeaponState() != 0)
    {
        NiNode* pArms = pPlayer->GetNiNode();
        if (!IsSame(PlacedOf(pArms), s_lastArms))
        {
            // They go with the eyes, and further: from the shoulders, which are a bit under and behind them
            const float cMore = 1.f + 1.7f * wish.Arms;
            const Vec cShoulders = head.At + head.World * Vec{0.f, -6.f, -16.f};
            MoveAll(pArms, About(cSpin), head.At, cBy);
            MoveAll(pArms, About(cSpin * (cMore - 1.f)), cShoulders, cBy * (0.9f * wish.Arms));
            s_lastArms = PlacedOf(pArms);
        }
    }
    s_eyes.pWhose = pLens;
    s_eyes.Was = PlacedOf(pLens);
    std::memcpy(s_eyes.WasSee, reinterpret_cast<uint8_t*>(pLens) + kWorldToEyes, sizeof(s_eyes.WasSee));
    TurnEyes(pLens, About(cSpin), cBy);
    s_eyes.Left = PlacedOf(pLens);
}

// Two crashes on 30/12 (exe +CE325F, called from 44704+58 and 41261+18b): the game puts whoever fights beside the player into the
// player's own combat group. While that fight is just over, the group it has just asked for can be gone already, and it takes nobody
// for a group. Without a group there is nobody to add, which is what the game itself answers for a missing target.
namespace
{
using TAddTarget = bool(void* apGroup, Actor* apTarget);
TAddTarget* RealAddTarget = nullptr;

bool HookAddTarget(void* apGroup, Actor* apTarget)
{
    if (apGroup)
        return RealAddTarget(apGroup, apTarget);
    spdlog::warn("Hit feel: a fight without a combat group, left alone (this crashed before)");
    return false;
}

TiltedPhoques::Initializer s_groupHook(
    []()
    {
        POINTER_SKYRIMSE(TAddTarget, s_addTarget, 44704);
        RealAddTarget = s_addTarget.Get();
        TP_HOOK(&RealAddTarget, HookAddTarget);
    });
} // namespace
