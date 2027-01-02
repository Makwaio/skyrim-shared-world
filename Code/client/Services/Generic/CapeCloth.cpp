#include <TiltedOnlinePCH.h>

#include <Services/CapeCloth.h>
#include <Services/CapeSim.h>

#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <execution>
#include <future>
#include <memory>
#include <unordered_map>
#include <vector>

// The models of the capes hang on bones of the back and the hips. Their shapes are called TgSwing0907:Something (9 rows of 7
// points of cloth), TgSwing0808 (the covenant's, over the left shoulder) or TgLies44:Something (44 points of something that
// lies on the armor, such as the cloth tied in front).
// The game gives a model of one shape another name when it is put on, then the number of bones tells what it is.
// First come kFixed bones of the body, only to be read, then one for each point: where those are the renderer reads through a
// list of addresses, which point at places of our own here. A game without this draws the cape hanging still
namespace
{
using namespace CapeSim;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr float kFar = 4500.f;       // further away they hang still
constexpr size_t kBest = 14;         // so many of the nearest move in every picture, the others in every second one
constexpr size_t kMost = 64;
constexpr int kRows = 9, kColumns = 7, kSide = 8, kLies = 44; // kSide: rows and columns of the one over the shoulder
constexpr float kBall = 40.f;        // added to each point's bound in the models
constexpr auto kLookAgain = milliseconds(600);
constexpr auto kForget = milliseconds(1500);
constexpr auto kSettles = milliseconds(200);

// 1.7.104: of every node
constexpr size_t kName = 0x10, kParent = 0x30, kLocal = 0x48, kWorld = 0x7C, kFlags = 0xF4, kSkin = 0x130, kDrawn = 0x138, kTriangles = 0x158;
constexpr uint32_t kHidden = 1;

// How the skeleton stands in the files. The same order as in reskin.py
struct FixedBone
{
    const char* cpName;
    Bone Is;
    Place Stands;
};
constexpr int kFixed = 14;
const FixedBone kBonesInFile[kFixed]{
    {"NPC Pelvis [Pelv]", kPelvis, {{1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, 68.9113f}, 1.f}},
    {"NPC Spine1 [Spn1]", kSpine1, {{1.f, 1.297782e-06f, -2.048526e-07f, -1.312256e-06f, 0.9942499f, -0.1070841f, 6.47028e-08f, 0.1070841f, 0.9942499f}, {0.f, -4.858528f, 81.44332f}, 1.f}},
    {"NPC Spine2 [Spn2]", kSpine2, {{1.f, 2.656857e-06f, -4.486306e-07f, -2.573091e-06f, 0.9910335f, 0.1336138f, 7.996007e-07f, -0.1336138f, 0.9910335f}, {0.f, -5.93182f, 91.24884f}, 1.f}},
    {"NPC L Clavicle [LClv]", kLClav, {{-0.4490087f, -0.3923977f, -0.8027547f, 0.305089f, 0.777091f, -0.5504999f, 0.8398284f, -0.4920909f, -0.2292044f}, {-1.695084f, 2.502241f, 109.7421f}, 1.f}},
    {"NPC R Clavicle [RClv]", kRClav, {{-0.4490073f, 0.3923928f, 0.8027581f, -0.3050932f, 0.7770926f, -0.5504954f, -0.8398278f, -0.4920924f, -0.2292039f}, {1.695106f, 2.50223f, 109.742f}, 1.f}},
    {"NPC L Thigh [LThg]", kLThigh, {{-0.9942721f, -0.04137854f, -0.09854391f, -0.03790557f, 0.9986013f, -0.03685883f, 0.09993124f, -0.03291234f, -0.9944499f}, {-6.615073f, 0.0003943626f, 68.9113f}, 1.f}},
    {"NPC R Thigh [RThg]", kRThigh, {{-0.9942753f, 0.04137909f, 0.09851138f, 0.0379083f, 0.9986016f, -0.03684796f, -0.09989837f, -0.03290262f, -0.9944535f}, {6.615068f, 0.0003943626f, 68.9113f}, 1.f}},
    {"NPC L Calf [LClf]", kLCalf, {{-0.9948479f, -0.03868514f, -0.09370818f, -0.02268978f, 0.9858481f, -0.1660986f, 0.09880757f, -0.1631166f, -0.9816466f}, {-10.12277f, -1.311605f, 33.5136f}, 1.f}},
    {"NPC R Calf [RClf]", kRCalf, {{-0.9948539f, 0.03865546f, 0.09365706f, 0.02267061f, 0.9858516f, -0.1660803f, -0.09875188f, -0.1631024f, -0.9816546f}, {10.12161f, -1.311219f, 33.51347f}, 1.f}},
    {"NPC L Foot [Lft ]", kLFoot, {{-0.9630353f, -0.150264f, -0.2235704f, -0.269368f, 0.5432535f, 0.7951833f, 0.001968032f, 0.8260123f, -0.5636487f}, {-12.74189f, -5.95401f, 6.076832f}, 1.f}},
    {"NPC R Foot [Rft ]", kRFoot, {{-0.9630354f, 0.1502641f, 0.2235703f, 0.269368f, 0.5432538f, 0.7951832f, -0.001967914f, 0.8260122f, -0.5636489f}, {12.7393f, -5.953111f, 6.076473f}, 1.f}},
    {"NPC L UpperArm [LUar]", kLArm, {{-0.9073185f, -0.07714021f, -0.4133066f, -0.08738369f, 0.9961572f, 0.005906142f, 0.4112627f, 0.04147503f, -0.9105727f}, {-12.96893f, -5.228956f, 106.5231f}, 1.f}},
    {"NPC R UpperArm [RUar]", kRArm, {{-0.9073193f, 0.07713989f, 0.4133054f, 0.08738345f, 0.9961572f, 0.005906561f, -0.4112614f, 0.04147525f, -0.9105734f}, {12.96901f, -5.228895f, 106.5231f}, 1.f}},
    {"NPC Head [Head]", kHead, {{0.9999431f, 0.01060444f, -0.001170168f, -0.01060333f, 0.9999433f, 0.0009516446f, 0.001180193f, -0.0009391968f, 0.9999988f}, {0.f, -1.547517f, 120.3436f}, 1.f}},
};

template <class T> T& Of(void* apFrom, size_t aWhere) noexcept
{
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(apFrom) + aWhere);
}
const char* NameOf(NiAVObject* apNode) noexcept
{
    const char* pName = Of<const char*>(apNode, kName);
    return pName ? pName : "";
}
NiNode* AsNode(NiAVObject* apObject) noexcept
{
    using TAsNode = NiNode*(NiAVObject*);
    return (*reinterpret_cast<TAsNode***>(apObject))[3](apObject);
}
template <class TDo> void EachBelow(NiAVObject* apObject, const TDo& acDo, int aDeep = 0) noexcept
{
    acDo(apObject);
    NiNode* pNode = aDeep < 40 ? AsNode(apObject) : nullptr;
    for (uint16_t i = 0; pNode && i < pNode->children.length; ++i)
        if (NiAVObject* pChild = pNode->children.data[i])
            EachBelow(pChild, acDo, aDeep + 1);
}

struct BoneData
{
    Place ToBone;
    V Mid;
    float Radius;
    uint32_t Pad44;
    void* pWeights;
    uint16_t Count;
    uint16_t Pad52;
    uint32_t Pad54;
};
static_assert(sizeof(BoneData) == 0x58);

struct Skin
{
    void* pSkin{};
    NiAVObject** pBones{};
    const Place** pPlaces{};
    const BoneData* pData{};
    void* pPartition{};
    uint32_t Count{};
};
Skin SkinOf(NiAVObject* apShape) noexcept
{
    using TAsGeometry = NiAVObject*(NiAVObject*);
    if (!(*reinterpret_cast<TAsGeometry***>(apShape))[7](apShape))
        return {};
    void* pSkin = Of<void*>(apShape, kSkin);
    void* pData = pSkin ? Of<void*>(pSkin, 0x10) : nullptr;
    if (!pData)
        return {};
    const Skin cSkin{pSkin, Of<NiAVObject**>(pSkin, 0x28), Of<const Place**>(pSkin, 0x30), Of<const BoneData*>(pData, 0x50), Of<void*>(pSkin, 0x18), Of<uint32_t>(pData, 0x58)};
    return cSkin.pBones && cSkin.pPlaces && cSkin.pData && cSkin.Count && cSkin.Count <= 256 ? cSkin : Skin{};
}

// The points of a model, if they are where they should be
bool Copy(void* apTo, const void* apFrom, size_t aSize) noexcept
{
    __try
    {
        std::memcpy(apTo, apFrom, aSize);
        return true;
    }
    __except (1)
    {
        return false;
    }
}

struct Partition // 1.7.104, one of a NiSkinPartition's list
{
    uint64_t Kind;
    void* pLists[6];
    uint16_t Points, Triangles, Bones, Strips, PerPoint, Pad42;
    float Unk44;
    void* pDrawn;
};
static_assert(sizeof(Partition) == 0x50);

// A worn thing as it is needed to lay a cape on it
struct Raw
{
    std::vector<uint8_t> Points;
    std::vector<uint16_t> Triangles;
    std::vector<uint8_t> Kinds; // of each bone, 0: body, 1: arms and shoulder plates, 2: head
    uint32_t Wide{}, WeightsAt{};
    Place ToFile;
};
uint8_t KindOf(const char* apName) noexcept
{
    for (const char* cpLoose : {"Pauldron", "UpperArm", "UpperarmTwist", "Forearm", "Hand", "Finger", "Thumb", "Clavicle"})
        if (std::strstr(apName, cpLoose))
            return 1;
    return std::strstr(apName, "Head") ? 2 : 0;
}
bool Read(NiAVObject* apShape, const Skin& acSkin, Raw& aRaw) noexcept
{
    int known = -1;
    aRaw.Kinds.assign(acSkin.Count, 0);
    for (uint32_t i = 0; i < acSkin.Count; ++i)
    {
        const char* pName = acSkin.pBones[i] ? NameOf(acSkin.pBones[i]) : "";
        aRaw.Kinds[i] = KindOf(pName);
        for (int j = 0; j < kFixed - 1 && known < 0; ++j) // anything but the head
            if (!std::strcmp(pName, kBonesInFile[j].cpName))
            {
                known = j;
                aRaw.ToFile = kBonesInFile[j].Stands * acSkin.pData[i].ToBone;
            }
    }
    if (known < 0 || !acSkin.pPartition)
        return false;
    const uint32_t cParts = Of<uint32_t>(acSkin.pPartition, 0x10), cPoints = Of<uint32_t>(acSkin.pPartition, 0x20);
    const void* pParts = Of<void*>(acSkin.pPartition, 0x18);
    if (!pParts || !cParts || cParts > 64 || !cPoints || cPoints > 65535)
        return false;
    for (uint32_t i = 0; i < cParts; ++i)
    {
        Partition part;
        struct
        {
            void* pBuffers[2];
            uint64_t Kind;
            uint64_t Count;
            const uint8_t* pPoints;
            const uint16_t* pTriangles;
        } drawn;
        if (!Copy(&part, static_cast<const Partition*>(pParts) + i, sizeof(part)) || !part.pDrawn || !Copy(&drawn, part.pDrawn, sizeof(drawn)) || !drawn.pPoints || !drawn.pTriangles)
            return false;
        const uint32_t cWide = static_cast<uint32_t>(drawn.Kind & 0xF) * 4, cWeights = static_cast<uint32_t>(drawn.Kind >> 28 & 0xF) * 4;
        if (cWide < 24 || !cWeights || cWeights + 12 > cWide)
            return false;
        if (aRaw.Points.empty())
        {
            aRaw.Wide = cWide;
            aRaw.WeightsAt = cWeights;
            aRaw.Points.resize(static_cast<size_t>(cPoints) * cWide);
            if (!Copy(aRaw.Points.data(), drawn.pPoints, aRaw.Points.size()))
                return false;
        }
        else if (aRaw.Wide != cWide)
            return false;
        const size_t cAt = aRaw.Triangles.size();
        aRaw.Triangles.resize(cAt + part.Triangles * 3u);
        if (!Copy(aRaw.Triangles.data() + cAt, drawn.pTriangles, part.Triangles * 6u))
            return false;
    }
    return true;
}
float Half(uint16_t aHalf) noexcept
{
    const int e = aHalf >> 10 & 31;
    const float m = static_cast<float>(aHalf & 1023);
    return e ? std::ldexp(m + 1024.f, e - 25) : std::ldexp(m, -24);
}
Armor Worked(const std::vector<Raw>& acAll)
{
    Armor armor;
    for (const Raw& raw : acAll)
    {
        const size_t n = raw.Points.size() / raw.Wide;
        std::vector<V> at(n);
        std::vector<V> kind(n); // x: loose, y: head
        for (size_t i = 0; i < n; ++i)
        {
            const uint8_t* p = raw.Points.data() + i * raw.Wide;
            V v;
            std::memcpy(&v, p, sizeof(v));
            at[i] = raw.ToFile * v;
            uint16_t w[4];
            std::memcpy(w, p + raw.WeightsAt, sizeof(w));
            for (int j = 0; j < 4; ++j)
            {
                const uint8_t b = p[raw.WeightsAt + 8 + j];
                const uint8_t k = b < raw.Kinds.size() ? raw.Kinds[b] : 0;
                (k == 1 ? kind[i].x : k == 2 ? kind[i].y : kind[i].z) += Half(w[j]);
            }
        }
        for (const V& p : at)
            if (p.z < 66.f && p.z > 8.f)
                armor.Low.push_back(p);
        for (size_t i = 0; i + 2 < raw.Triangles.size(); i += 3)
        {
            const uint16_t *t = &raw.Triangles[i], a = t[0], b = t[1], c = t[2];
            if (a >= n || b >= n || c >= n)
                continue;
            const auto [low, high] = std::minmax({at[a].z, at[b].z, at[c].z});
            if (high < 60.f || low > 120.f || std::min({std::abs(at[a].x), std::abs(at[b].x), std::abs(at[c].x)}) > 32.f || (kind[a].y + kind[b].y + kind[c].y) > .9f)
                continue;
            armor.P.insert(armor.P.end(), {at[a], at[b], at[c]});
            armor.IsLoose.push_back(kind[a].x + kind[b].x + kind[c].x > 1.8f);
        }
    }
    return armor;
}

// What was found out for one cape on one set of clothes, soldiers wear the same
struct Fitting
{
    std::vector<V> Skin, Out, Fit, Lies;
    Legs Leg;
    float Took{};
};
using FittingPtr = std::shared_ptr<const Fitting>;

// A sheathed weapon or a quiver, the cape lies over it
struct Hung
{
    NiNode* pNode{}; // held
    size_t What{};
    std::shared_ptr<const Carried> pIts;
};

struct Shape
{
    NiAVObject* pShape{}; // held
    void* pSkin{};
    const Place** pPlaces{};
    std::vector<const Place*> Before;
    bool IsSwing{};
};

struct Wearer
{
    uint32_t Id{};
    NiNode* pBody{};
    Clock::time_point NextLook, Seen, Changed; // the last: since when it is this body
    std::vector<Shape> Shapes;
    std::vector<Hung> Weapons;
    std::vector<NiAVObject*> Tails; // held, a cape over the whole back hides them
    std::vector<std::pair<NiAVObject*, NiNode*>> Lights; // held, the glow of what is sheathed below it and where that hangs
    size_t Clothes{};
    bool IsOurs{}, IsMade{}; // one of our own armors, and one the cloth in front was made on
    const Place* const* pFixed{};
    Place ToBody[kFixed];
    Cape Swing;
    std::vector<V> Lies, LiesFit;
    std::vector<V> LiesHooded; // the points of the cloth in front in its wide form, for hoods
    std::vector<uint8_t> LiesHost;
    std::vector<Place> SwingStands, LiesStands; // of the bone each point hangs on, in the files
    std::shared_ptr<std::vector<Place>> SwingPlaces, LiesPlaces;
    std::future<FittingPtr> Pending;
    size_t PendingKey{};
    bool IsRunning{};
    V Hips; // when the places were worked out
    float Waited{}, Distance{};
    bool IsPosed{};
};

std::unordered_map<uint32_t, std::unique_ptr<Wearer>> s_wearers;
std::unordered_map<size_t, FittingPtr> s_fittings;
std::unordered_map<size_t, std::shared_ptr<const Carried>> s_carried;
std::vector<std::pair<Clock::time_point, std::shared_ptr<std::vector<Place>>>> s_old; // a picture may still look at them
int s_running = 0;

void Mix(size_t& aHash, size_t aValue) noexcept
{
    aHash ^= aValue + 0x9E3779B97F4A7C15ull + (aHash << 6) + (aHash >> 2);
}

// A sheathed blade's glow would shine through the cloth. It is back as soon as the blade is drawn
void Kindle(Wearer& aWearer, bool aAll) noexcept
{
    std::erase_if(aWearer.Lights, [&](const std::pair<NiAVObject*, NiNode*>& acLight) {
        NiAVObject* pUp = acLight.first;
        for (int i = 0; pUp && pUp != acLight.second && i < 12; ++i)
            pUp = Of<NiAVObject*>(pUp, kParent);
        if (!aAll && pUp && pUp == acLight.second)
            return false;
        Of<uint32_t>(acLight.first, kFlags) &= ~kHidden;
        acLight.first->DecRef();
        acLight.second->DecRef();
        return true;
    });
}

void LetGo(Wearer& aWearer) noexcept
{
    for (Shape& shape : aWearer.Shapes)
    {
        if (Of<void*>(shape.pShape, kSkin) == shape.pSkin && Of<const Place**>(shape.pSkin, 0x30) == shape.pPlaces)
            for (size_t i = 0; i < shape.Before.size(); ++i)
                shape.pPlaces[kFixed + i] = shape.Before[i];
        shape.pShape->DecRef();
    }
    aWearer.Shapes.clear();
    aWearer.Swing.Loads.clear();
    for (Hung& hung : aWearer.Weapons)
        hung.pNode->DecRef();
    aWearer.Weapons.clear();
    for (NiAVObject* pTail : aWearer.Tails)
    {
        Of<uint32_t>(pTail, kFlags) &= ~kHidden;
        pTail->DecRef();
    }
    aWearer.Tails.clear();
    Kindle(aWearer, true);
    const auto cNow = Clock::now();
    if (aWearer.SwingPlaces)
        s_old.emplace_back(cNow, std::move(aWearer.SwingPlaces));
    if (aWearer.LiesPlaces)
        s_old.emplace_back(cNow, std::move(aWearer.LiesPlaces));
    aWearer.SwingPlaces = aWearer.LiesPlaces = nullptr;
    aWearer.Swing.Rest.clear();
    aWearer.Lies.clear();
    aWearer.LiesHooded.clear();
    aWearer.pFixed = nullptr;
    aWearer.IsPosed = false;
}

// Blood is laid over what is worn as a layer that shares its skin: it goes along by itself, and is no cape and no piece of armor
bool IsBlood(NiAVObject* apShape) noexcept
{
    return !std::strcmp(NameOf(apShape), "SkinnedDecal");
}

// Takes one shape of a cape over. The first of each kind also says where the points are
bool Take(Wearer& aWearer, NiAVObject* apShape, const Skin& acSkin) noexcept
{
    const bool cIsSide = acSkin.Count == kFixed + kSide * kSide, cIsSwing = cIsSide || acSkin.Count == kFixed + kRows * kColumns;
    const int rows = cIsSide ? kSide : kRows, columns = cIsSide ? kSide : kColumns, points = static_cast<int>(acSkin.Count) - kFixed;
    for (int i = 0; i < kFixed; ++i)
        if (!acSkin.pPlaces[i])
            return false;
    for (int i = 0; i < points; ++i)
        if (!acSkin.pPlaces[kFixed + i])
            return false;
    // The points of a model are counted from its own middle
    const Place cToFile = kBonesInFile[0].Stands * acSkin.pData[0].ToBone;
    if (!cIsSwing && std::strstr(NameOf(apShape), ":Hooded") && aWearer.LiesHooded.empty())
        for (int i = 0; i < points; ++i)
            aWearer.LiesHooded.push_back(cToFile * (acSkin.pData[kFixed + i].ToBone.Back() * acSkin.pData[kFixed + i].Mid));
    auto& places = cIsSwing ? aWearer.SwingPlaces : aWearer.LiesPlaces;
    if (!places)
    {
        std::vector<V> rest(points);
        std::vector<Place> stands(points);
        std::vector<float> room(points);
        std::vector<uint8_t> host(points, kSpine2);
        for (int i = 0; i < points; ++i)
        {
            const BoneData& bone = acSkin.pData[kFixed + i];
            const Place cBack = bone.ToBone.Back();
            stands[i] = cToFile * cBack;
            rest[i] = cToFile * (cBack * bone.Mid);
            room[i] = std::clamp(bone.Radius - kBall, 0.f, 9.f);
            const char* pHost = acSkin.pBones[kFixed + i] ? NameOf(acSkin.pBones[kFixed + i]) : "";
            for (const FixedBone& fixed : kBonesInFile)
                if (!std::strcmp(pHost, fixed.cpName))
                    host[i] = static_cast<uint8_t>(fixed.Is);
        }
        if (cIsSwing)
        {
            aWearer.Swing = {};
            aWearer.Swing.Setup(rows, columns, rest.data(), 3.f);
            aWearer.Swing.Room = room;
            if (cIsSide) // its models say what carries each point
                for (int i = 0; i < points; ++i)
                    aWearer.Swing.Host[i] = host[i] == kLArm ? kLShoulder : host[i];
            aWearer.SwingStands = std::move(stands);
        }
        else
        {
            aWearer.Lies = std::move(rest);
            aWearer.LiesFit.assign(points, {});
            aWearer.LiesHost = std::move(host);
            aWearer.LiesStands = std::move(stands);
        }
        places = std::make_shared<std::vector<Place>>(points);
        for (int i = 0; i < points; ++i)
            (*places)[i] = *acSkin.pPlaces[kFixed + i];
    }
    else if (places->size() != static_cast<size_t>(points))
        return false;
    if (!aWearer.pFixed)
        aWearer.pFixed = acSkin.pPlaces;
    Shape shape;
    shape.pShape = apShape;
    shape.pSkin = acSkin.pSkin;
    shape.pPlaces = acSkin.pPlaces;
    shape.IsSwing = cIsSwing;
    // Two shapes with one skin: the first has it already, and what stands there now is ours and not the body's
    if (acSkin.pPlaces[kFixed] == places->data())
        return true;
    for (int i = 0; i < points; ++i)
    {
        shape.Before.push_back(acSkin.pPlaces[kFixed + i]);
        acSkin.pPlaces[kFixed + i] = &(*places)[i];
    }
    apShape->IncRef();
    aWearer.Shapes.push_back(std::move(shape));
    return true;
}

bool IsCape(const Skin& acSkin) noexcept
{
    if (acSkin.Count != kFixed + kRows * kColumns && acSkin.Count != kFixed + kSide * kSide && acSkin.Count != kFixed + kLies)
        return false;
    for (int i = 0; i < kFixed; ++i)
        if (!acSkin.pBones[i] || std::strcmp(NameOf(acSkin.pBones[i]), kBonesInFile[i].cpName))
            return false;
    return true;
}
// Parts that a stronger piece took the place of stay in the model
bool IsPutAway(const Skin& acSkin, NiAVObject* apShape) noexcept
{
    if (Of<uint32_t>(apShape, kFlags) & kHidden)
        return true;
    using TKind = const char* const*(void*);
    const char* const* pKind = (*reinterpret_cast<TKind***>(acSkin.pSkin))[2](acSkin.pSkin);
    if (!pKind || !*pKind || std::strcmp(*pKind, "BSDismemberSkinInstance"))
        return false;
    const uint32_t cCount = Of<uint32_t>(acSkin.pSkin, 0x88);
    const uint8_t* pParts = Of<uint8_t*>(acSkin.pSkin, 0x90);
    if (!pParts || !cCount || cCount > 64)
        return false;
    for (uint32_t i = 0; i < cCount; ++i)
        if (pParts[i * 4])
            return false;
    return true;
}

bool IsTest() noexcept
{
    static const bool s_isTest = GetEnvironmentVariableA("STR_TESTDIR", nullptr, 0) > 0;
    return s_isTest;
}

// Each shape that can be seen below a node
template <class TDo> void EachSeen(NiAVObject* apObject, const TDo& acDo, int aDeep = 0) noexcept
{
    if (Of<uint32_t>(apObject, kFlags) & kHidden)
        return;
    using TAsShape = NiAVObject*(NiAVObject*);
    if (NiNode* pNode = AsNode(apObject))
    {
        for (uint16_t i = 0; aDeep < 12 && i < pNode->children.length; ++i)
            if (NiAVObject* pChild = pNode->children.data[i])
                EachSeen(pChild, acDo, aDeep + 1);
    }
    else if ((*reinterpret_cast<TAsShape***>(apObject))[9](apObject)) // made of triangles
    {
        const char* pName = NameOf(apObject);
        for (const char* cpLight : {"Blood", "Aura", "Wisp", "TgSecondArrow"})
            if (std::strstr(pName, cpLight))
                return;
        acDo(apObject);
    }
}
// How something stands against the node it hangs on. Not out of the two places in the world: in the picture a weapon is put onto the
// back they don't belong together yet, and what was looked at then would be kept
bool StandsOn(NiAVObject* apObject, NiNode* apNode, Place& aTo) noexcept
{
    aTo = {};
    int deep = 0;
    for (NiAVObject* pUp = apObject; pUp && deep < 16; pUp = Of<NiAVObject*>(pUp, kParent), ++deep)
    {
        if (pUp == static_cast<NiAVObject*>(apNode))
            return true;
        aTo = Of<Place>(pUp, kLocal) * aTo;
    }
    return false;
}
// Three points for each triangle of a shape, in the space of the node it hangs on
void TrianglesOf(NiAVObject* apShape, NiNode* apNode, std::vector<V>& aTo) noexcept
{
    Place stands;
    const auto cAdd = [&](const void* apDrawn, uint32_t aTriangles, uint32_t aPoints, const Place& acTo) {
        struct
        {
            void* pBuffers[2];
            uint64_t Kind;
            uint64_t Count;
            const uint8_t* pPoints;
            const uint16_t* pTriangles;
        } drawn;
        if (!apDrawn || !aTriangles || !aPoints || aPoints > 65535 || !Copy(&drawn, apDrawn, sizeof(drawn)) || !drawn.pPoints || !drawn.pTriangles)
            return;
        const uint32_t cWide = static_cast<uint32_t>(drawn.Kind & 0xF) * 4;
        if (cWide < 12)
            return;
        std::vector<uint8_t> points(static_cast<size_t>(aPoints) * cWide);
        std::vector<uint16_t> triangles(static_cast<size_t>(aTriangles) * 3);
        if (!Copy(points.data(), drawn.pPoints, points.size()) || !Copy(triangles.data(), drawn.pTriangles, triangles.size() * 2))
            return;
        const auto cAt = [&](uint16_t i) { V v; std::memcpy(&v, points.data() + i * cWide, sizeof(v)); return acTo * v; };
        for (size_t i = 0; i + 2 < triangles.size(); i += 3)
        {
            if (triangles[i] >= aPoints || triangles[i + 1] >= aPoints || triangles[i + 2] >= aPoints)
                continue;
            const V a = cAt(triangles[i]), b = cAt(triangles[i + 1]), c = cAt(triangles[i + 2]);
            if (std::isfinite(a.x + a.y + a.z + b.x + b.y + b.z + c.x + c.y + c.z) && Long(a) < 400.f && Long(b) < 400.f && Long(c) < 400.f)
                aTo.insert(aTo.end(), {a, b, c});
        }
    };
    if (const Skin cSkin = SkinOf(apShape); cSkin.Count)
    {
        // a bow, its limbs are bones of its own
        if (!cSkin.pPartition || !cSkin.pBones[0])
            return;
        if (!StandsOn(cSkin.pBones[0], apNode, stands))
        {
            if (!cSkin.pPlaces[0])
                return;
            stands = Of<Place>(apNode, kWorld).Back() * *cSkin.pPlaces[0];
        }
        const uint32_t cParts = Of<uint32_t>(cSkin.pPartition, 0x10), cPoints = Of<uint32_t>(cSkin.pPartition, 0x20);
        const void* pParts = Of<void*>(cSkin.pPartition, 0x18);
        for (uint32_t i = 0; pParts && i < cParts && cParts <= 64; ++i)
        {
            Partition part;
            if (Copy(&part, static_cast<const Partition*>(pParts) + i, sizeof(part)))
                cAdd(part.pDrawn, part.Triangles, cPoints, stands * cSkin.pData[0].ToBone);
        }
    }
    else if (StandsOn(apShape, apNode, stands))
        cAdd(Of<void*>(apShape, kDrawn), Of<uint16_t>(apShape, kTriangles), Of<uint16_t>(apShape, kTriangles + 2), stands);
}
// What is sheathed on the back and at the hips now
void LookAtWeapons(Wearer& aWearer, const std::vector<NiNode*>& acNodes) noexcept
{
    if (!aWearer.pFixed[0] || !aWearer.pFixed[2])
        return;
    std::vector<Hung> now;
    for (NiNode* pNode : acNodes)
    {
        const char* pName = NameOf(pNode);
        const bool cIsBack = !std::strcmp(pName, "WeaponBack") || !std::strcmp(pName, "WeaponBow") || !std::strcmp(pName, "QUIVER");
        const Place &cOn = Of<Place>(pNode, kWorld), cBack = cOn.Back();
        const int cHost = cIsBack ? 2 : 0;
        const V cOut = cBack.Rotated((*aWearer.pFixed[cHost] * kBonesInFile[cHost].Stands.Back()).Rotated({0.f, -1.f, 0.f}));
        size_t what = 1;
        int shapes = 0;
        EachSeen(pNode, [&](NiAVObject* apShape) {
            ++shapes;
            const void* pSkin = Of<void*>(apShape, kSkin);
            Mix(what, reinterpret_cast<size_t>(pSkin ? Of<void*>(const_cast<void*>(pSkin), 0x18) : Of<void*>(apShape, kDrawn)));
        });
        if (!shapes)
            continue;
        for (float f : {cOut.x, cOut.y, cOut.z})
            Mix(what, static_cast<size_t>(static_cast<int64_t>(std::lround(f * 5.f))));
        auto& pIts = s_carried[what];
        // Nothing to be read there: it may still be on its way into memory, so it is asked again, but not forever
        static std::unordered_map<size_t, int> s_empty;
        if (!pIts || (pIts->High.empty() && ++s_empty[what] < 10))
        {
            const auto cBegan = Clock::now();
            std::vector<V> triangles;
            EachSeen(pNode, [&](NiAVObject* apShape) { TrianglesOf(apShape, pNode, triangles); });
            pIts = std::make_shared<const Carried>(Carried::Of(triangles, cOut));
            if (IsTest())
                spdlog::info("Cape test: {} shapes on {} of {:X}, {} triangles, {} by {} fields, {:.1f} ms", shapes, pName, aWearer.Id, triangles.size() / 3, pIts->N[0], pIts->N[1], std::chrono::duration<float, std::milli>(Clock::now() - cBegan).count());
        }
        if (pIts->High.empty())
            continue;
        pNode->IncRef();
        now.push_back({pNode, what, pIts});
    }
    aWearer.Swing.Loads.clear();
    for (Hung& hung : aWearer.Weapons)
        hung.pNode->DecRef();
    aWearer.Weapons = std::move(now);
    if (s_carried.size() > 300)
        s_carried.clear(); // those in use are held by who carries them
}

// Of a Khajiit or an Argonian
bool IsTail(const Skin& acSkin) noexcept
{
    uint32_t its = 0;
    for (uint32_t i = 0; i < acSkin.Count; ++i)
        its += acSkin.pBones[i] && !std::strncmp(NameOf(acSkin.pBones[i]), "TailBone", 8);
    return its > 1 && its * 2 >= acSkin.Count;
}

void Look(Wearer& aWearer, Clock::time_point aNow) noexcept
{
    struct Found
    {
        NiAVObject* pShape;
        Skin Its;
    };
    static std::vector<Found> s_capes, s_clothes;
    static std::vector<NiNode*> s_hung;
    s_capes.clear();
    s_clothes.clear();
    s_hung.clear();
    EachBelow(aWearer.pBody, [&](NiAVObject* apNode) {
        const Skin cSkin = SkinOf(apNode);
        if (cSkin.Count && IsBlood(apNode))
            return;
        if (cSkin.Count)
            (IsCape(cSkin) ? s_capes : s_clothes).push_back({apNode, cSkin});
        else if (const char* pName = NameOf(apNode); !std::strncmp(pName, "Weapon", 6) || !std::strcmp(pName, "QUIVER"))
            for (const char* cpPlace : {"WeaponBack", "WeaponBow", "QUIVER", "WeaponSword", "WeaponAxe", "WeaponMace", "WeaponDagger", "WeaponSwordLeft", "WeaponAxeLeft", "WeaponMaceLeft", "WeaponDaggerLeft"})
                if (!std::strcmp(pName, cpPlace) && AsNode(apNode))
                    s_hung.push_back(AsNode(apNode));
    });
    static size_t s_count = 0;
    if (aWearer.Id == 0x14 && GetEnvironmentVariableA("STR_TESTDIR", nullptr, 0) && s_count != s_capes.size() * 100 + s_clothes.size())
    {
        s_count = s_capes.size() * 100 + s_clothes.size();
        std::string names;
        int nodes = 0;
        EachBelow(aWearer.pBody, [&](NiAVObject* apNode) {
            ++nodes;
            if (names.size() < 900 && !AsNode(apNode))
                names += std::string(" ") + NameOf(apNode) + ":" + std::to_string(SkinOf(apNode).Count);
        });
        spdlog::info("Cape test: {} capes, {} clothes, {} nodes:{}", s_capes.size(), s_clothes.size(), nodes, names);
    }
    // The same cape as before?
    std::erase_if(s_capes, [&](const Found& acCape) { // one skin is taken once
        return std::find_if(s_capes.begin(), s_capes.end(), [&](const Found& acOther) { return acOther.Its.pSkin == acCape.Its.pSkin; })->pShape != acCape.pShape;
    });
    bool isSame = s_capes.size() == aWearer.Shapes.size();
    for (size_t i = 0; isSame && i < s_capes.size(); ++i)
    {
        const Shape& shape = aWearer.Shapes[i];
        const auto& places = shape.IsSwing ? aWearer.SwingPlaces : aWearer.LiesPlaces;
        isSame = shape.pShape == s_capes[i].pShape && shape.pSkin == s_capes[i].Its.pSkin && shape.pPlaces == s_capes[i].Its.pPlaces && shape.pPlaces[kFixed] == places->data();
    }
    if (!isSame)
    {
        LetGo(aWearer);
        aWearer.Clothes = 0;
        for (const Found& cape : s_capes)
            if (!Take(aWearer, cape.pShape, cape.Its))
                spdlog::warn("Cape: {} of {:X} isn't as expected, it hangs still", NameOf(cape.pShape), aWearer.Id);
    }
    if (aWearer.Shapes.empty())
        return;
    // The red cloth behind the neck and the gold cloth in front have a second form, "...:Hooded", worn with a hood. The hoods
    // are the game's temple hood: six bones, the head, the upper back, both collar bones and both upper arm twists.
    const auto cHood = [](const Found& acFound) {
        if (acFound.Its.Count != 6 || (Of<uint32_t>(acFound.pShape, kFlags) & kHidden))
            return false;
        int has = 0;
        for (uint32_t i = 0; i < 6; ++i)
            for (const char* cpBone : {"NPC Head ", "NPC Spine2 ", "UpperarmTwist1"})
                if (acFound.Its.pBones[i] && std::strstr(NameOf(acFound.Its.pBones[i]), cpBone))
                    ++has;
        return has == 4;
    };
    const bool cIsHooded = std::any_of(s_clothes.begin(), s_clothes.end(), cHood);
    for (const Found& cape : s_capes)
    {
        const std::string cName = NameOf(cape.pShape);
        const bool cIsWide = cName.ends_with(":Hooded");
        const std::string cOther = (cName.ends_with(":Mantle") ? cName.substr(0, cName.size() - 7) : cName) + ":Hooded";
        if (!cIsWide && std::none_of(s_capes.begin(), s_capes.end(), [&](const Found& acFound) { return cOther == NameOf(acFound.pShape); }))
            continue;
        if (cIsWide == cIsHooded)
            Of<uint32_t>(cape.pShape, kFlags) &= ~kHidden;
        else
            Of<uint32_t>(cape.pShape, kFlags) |= kHidden;
    }
    if (aWearer.Swing.Columns == kColumns)
        for (const Found& found : s_clothes)
            if (!(Of<uint32_t>(found.pShape, kFlags) & kHidden) && IsTail(found.Its))
            {
                Of<uint32_t>(found.pShape, kFlags) |= kHidden;
                if (std::find(aWearer.Tails.begin(), aWearer.Tails.end(), found.pShape) == aWearer.Tails.end())
                {
                    found.pShape->IncRef();
                    aWearer.Tails.push_back(found.pShape);
                }
                if (IsTest())
                    spdlog::info("Cape test: tail {} of {:X} put away", NameOf(found.pShape), aWearer.Id);
            }
    if (!aWearer.Swing.Rest.empty())
        LookAtWeapons(aWearer, s_hung);
    if (aWearer.Swing.Columns == kColumns)
        for (NiNode* pNode : s_hung)
            EachBelow(pNode, [&](NiAVObject* apShape) {
                const char* pName = NameOf(apShape);
                if (AsNode(apShape) || (Of<uint32_t>(apShape, kFlags) & kHidden) || (!std::strstr(pName, "TgAura") && !std::strstr(pName, "TgWisp")))
                    return;
                Of<uint32_t>(apShape, kFlags) |= kHidden;
                apShape->IncRef();
                pNode->IncRef();
                aWearer.Lights.emplace_back(apShape, pNode);
            });

    if (aWearer.Pending.valid())
        return; // what comes back may be for something else by now, then the next look asks again
    size_t clothes = 1;
    bool isOurs = false, isMade = false;
    for (const Found& found : s_clothes)
    {
        const char* pName = NameOf(found.pShape);
        const bool cIsAway = IsPutAway(found.Its, found.pShape);
        if (cIsAway)
            continue;
        Mix(clothes, reinterpret_cast<size_t>(found.Its.pPartition));
        isMade |= !std::strcmp(pName, "FlutedPlates") || !std::strcmp(pName, "BlackPlates");
        isOurs |= isMade || !std::strcmp(pName, "DragonSpikes");
    }
    for (const V& v : aWearer.Swing.Rest)
        Mix(clothes, static_cast<size_t>(static_cast<int64_t>((v.x + v.y * 3.f + v.z * 7.f) * 100.f)));
    Mix(clothes, aWearer.Lies.size());
    if (clothes == aWearer.Clothes)
        return;
    aWearer.Clothes = clothes;
    aWearer.IsOurs = isOurs;
    aWearer.IsMade = isMade;

    const auto cKnown = s_fittings.find(clothes);
    if (cKnown != s_fittings.end())
    {
        std::promise<FittingPtr> now;
        now.set_value(cKnown->second);
        aWearer.Pending = now.get_future();
        aWearer.PendingKey = clothes;
        return;
    }
    if (s_running >= 2)
    {
        aWearer.Clothes = 0; // next time
        return;
    }
    auto raws = std::make_shared<std::vector<Raw>>();
    for (const Found& found : s_clothes)
    {
        if (IsPutAway(found.Its, found.pShape))
            continue;
        Raw raw;
        if (Read(found.pShape, found.Its, raw))
            raws->push_back(std::move(raw));
        else if (IsTest())
            spdlog::info("Cape test: {} of {:X} can't be read, partition {}", NameOf(found.pShape), aWearer.Id, found.Its.pPartition);
    }
    const bool cHasLies = !aWearer.Lies.empty();
    ++s_running;
    aWearer.IsRunning = true;
    aWearer.PendingKey = clothes;
    aWearer.Pending = std::async(std::launch::async, [raws, cape = aWearer.Swing, lies = cIsHooded && !aWearer.LiesHooded.empty() ? aWearer.LiesHooded : aWearer.Lies, isOver = isOurs && cHasLies, isAsMade = isMade]() mutable -> FittingPtr {
        const auto cBegan = Clock::now();
        const Armor cArmor = Worked(*raws);
        auto fitting = std::make_shared<Fitting>();
        if (!cape.Rest.empty())
        {
            cape.Dress(cArmor, isOver);
            fitting->Skin = cape.Skin, fitting->Out = cape.Out, fitting->Fit = cape.Fit, fitting->Leg = cape.Leg;
        }
        fitting->Lies.assign(lies.size(), {});
        if (!lies.empty() && !isAsMade)
            Lay(cArmor, isOver, lies, .4f, fitting->Lies);
        fitting->Took = std::chrono::duration<float, std::milli>(Clock::now() - cBegan).count();
        return fitting;
    });
    spdlog::info("Cape: {:X} wears one, {} shapes over {} pieces, {}", aWearer.Id, aWearer.Shapes.size(), raws->size(), isMade ? "made for it" : isOurs ? "over the shoulder plates" : "under the shoulder plates");
    (void)aNow;
}

void Fit(Wearer& aWearer) noexcept
{
    if (!aWearer.Pending.valid() || aWearer.Pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    const FittingPtr cFitting = aWearer.Pending.get();
    if (aWearer.IsRunning)
    {
        aWearer.IsRunning = false;
        --s_running;
        if (s_fittings.size() > 200)
            s_fittings.clear();
        s_fittings[aWearer.PendingKey] = cFitting;
        spdlog::info("Cape: fitted for {:X} in {:.1f} ms", aWearer.Id, cFitting->Took);
    }
    if (aWearer.PendingKey != aWearer.Clothes)
        return;
    if (cFitting->Fit.size() == aWearer.Swing.Rest.size() && !cFitting->Fit.empty())
    {
        aWearer.Swing.Skin = cFitting->Skin;
        aWearer.Swing.Out = cFitting->Out;
        aWearer.Swing.Fit = cFitting->Fit;
        aWearer.Swing.Leg = cFitting->Leg;
        aWearer.Swing.Ropes();
        aWearer.Swing.Restart();
    }
    if (cFitting->Lies.size() == aWearer.Lies.size())
        aWearer.LiesFit = cFitting->Lies;
}

// Where the body is now, all that has to be asked of the game
bool Ask(Wearer& aWearer, Actor* apActor, float aSeconds, float aTime, int aRounds, CapeSim::World& aWorld) noexcept
{
    CapeSim::World& world = aWorld;
    for (int i = 0; i < kFixed; ++i)
    {
        const Place* pAt = aWearer.pFixed[i];
        if (!pAt)
            return false;
        world.On[kBonesInFile[i].Is] = *pAt * kBonesInFile[i].Stands.Back();
    }
    world.On[kSpine] = world.On[kSpine1];
    world.On[kLFore] = world.On[kLArm];
    world.On[kRFore] = world.On[kRArm];
    const V cHips = world.On[kPelvis] * V{0.f, 0.f, 69.f};
    if (!std::isfinite(cHips.x + cHips.y + cHips.z) || world.On[kPelvis].Scale < .05f || (std::abs(cHips.x) < 1.f && std::abs(cHips.y) < 1.f))
        return false;
    if (!aWearer.Swing.Rest.empty())
    {
        world.Seconds = aSeconds;
        world.Time = aTime + static_cast<float>(aWearer.Id % 97) * .37f; // no two alike
        world.Rounds = aRounds;
        world.Ground = std::min(apActor->position.z, cHips.z - 8.f);
        using TIsOnMount = bool(const Actor*);
        POINTER_SKYRIMSE(TIsOnMount, s_isOnMount, 17965);
        world.IsRiding = s_isOnMount.Get()(apActor);
        world.IsInWater = apActor->actorState.IsSwimming();
        aWearer.Swing.Loads.clear();
        for (const Hung& hung : aWearer.Weapons)
        {
            // taken into the hand since the last look?
            bool isThere = false;
            for (uint16_t i = 0; i < hung.pNode->children.length; ++i)
                isThere |= hung.pNode->children.data[i] != nullptr;
            const Place& on = Of<Place>(hung.pNode, kWorld);
            if (isThere && !(Of<uint32_t>(hung.pNode, kFlags) & kHidden) && Long(on.At - cHips) < 250.f)
                aWearer.Swing.Loads.push_back({on, hung.pIts.get()});
        }
    }
    aWearer.Hips = cHips;
    return true;
}
// The rest, several of them at the same time
void Move(Wearer& aWearer, const CapeSim::World& world) noexcept
{
    if (!aWearer.Swing.Rest.empty())
    {
        aWearer.Swing.Step(world);
        auto& places = *aWearer.SwingPlaces;
        for (size_t i = 0; i < places.size(); ++i)
            places[i] = aWearer.Swing.Turned(static_cast<int>(i)) * aWearer.SwingStands[i];
    }
    if (!aWearer.Lies.empty())
    {
        auto& places = *aWearer.LiesPlaces;
        for (size_t i = 0; i < places.size(); ++i)
        {
            Place moved;
            moved.At = aWearer.LiesFit[i];
            places[i] = world.On[aWearer.LiesHost[i]] * moved * aWearer.LiesStands[i];
        }
    }
    aWearer.IsPosed = true;
}
// Between two turns of the far ones: along with the body
void Along(Wearer& aWearer) noexcept
{
    const Place* pPelvis = aWearer.pFixed[0];
    const V cHips = *pPelvis * kBonesInFile[0].Stands.Back() * V{0.f, 0.f, 69.f}, cBy = cHips - aWearer.Hips;
    for (auto* pPlaces : {aWearer.SwingPlaces.get(), aWearer.LiesPlaces.get()})
        if (pPlaces)
            for (Place& place : *pPlaces)
                place.At += cBy;
    aWearer.Hips = cHips;
}
} // namespace

void CapeCloth::Draw() noexcept
{
    static Clock::time_point s_last{}, s_report{};
    static float s_time = 0.f, s_took = 0.f, s_most = 0.f;
    static uint32_t s_frame = 0, s_pictures = 0;
    const auto cNow = Clock::now();
    const float cPassed = std::clamp(std::chrono::duration<float>(cNow - s_last).count(), 0.f, .1f);
    s_last = cNow;
    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    UI* const pUI = UI::Get();
    static const bool s_isTest = GetEnvironmentVariableA("STR_TESTDIR", nullptr, 0) > 0;
    if (s_isTest)
    {
        static Clock::time_point s_told{};
        if (cNow - s_told > std::chrono::seconds(8))
        {
            s_told = cNow;
            size_t shapes = 0;
            for (const auto& [id, pWearer] : s_wearers)
                shapes += pWearer->Shapes.size();
            spdlog::info("Cape test: player {} body {} paused {}, {} known, {} shapes, picture {}", pPlayer != nullptr, pPlayer && pPlayer->GetNiNode(), pUI && pUI->IsGamePaused(), s_wearers.size(), shapes, s_frame);
            if (const auto cIt = s_wearers.find(0x14); cIt != s_wearers.end() && !cIt->second->Swing.At.empty())
            {
                const Wearer& me = *cIt->second;
                const V &cTop = me.Swing.At[3], &cEnd = me.Swing.At[me.Swing.At.size() - 4], cHip = me.Hips;
                spdlog::info("Cape test: hips {:.0f} {:.0f} {:.0f}, top {:.0f} {:.0f} {:.0f}, end {:.0f} {:.0f} {:.0f}, posed {}, waited {:.2f}", cHip.x, cHip.y, cHip.z, cTop.x, cTop.y, cTop.z, cEnd.x, cEnd.y, cEnd.z, me.IsPosed, me.Waited);
            }
        }
    }
    if (!pPlayer || !pPlayer->GetNiNode() || (pUI && pUI->IsGamePaused()))
        return;
    s_time += cPassed;
    ++s_frame;
    std::erase_if(s_old, [&](const auto& acOld) { return cNow - acOld.first > std::chrono::seconds(5); });

    static std::vector<std::pair<Wearer*, Actor*>> s_here;
    s_here.clear();
    const V cEye{pPlayer->position.x, pPlayer->position.y, pPlayer->position.z};
    int looks = 0;
    const auto cVisit = [&](Actor* apActor) {
        NiNode* pBody = apActor->GetNiNode();
        const float cFar = Long(V{apActor->position.x, apActor->position.y, apActor->position.z} - cEye);
        if (!pBody || cFar > kFar)
            return;
        auto& pWearer = s_wearers[apActor->formID];
        if (!pWearer)
        {
            pWearer = std::make_unique<Wearer>();
            pWearer->Id = apActor->formID;
        }
        Wearer& wearer = *pWearer;
        wearer.Seen = cNow;
        wearer.Distance = cFar;
        if (wearer.pBody != pBody || (cNow >= wearer.NextLook && looks < 12))
        {
            if (wearer.pBody != pBody)
                wearer.Changed = cNow;
            wearer.pBody = pBody;
            wearer.NextLook = cNow + kLookAgain;
            ++looks;
            Look(wearer, cNow);
        }
        Fit(wearer);
        // Back from the own eyes the body isn't in its place yet in the first pictures: the cape only hangs on it until then
        if (cNow - wearer.Changed < kSettles)
            wearer.Swing.Restart();
        Kindle(wearer, false);
        if (!wearer.Shapes.empty())
            s_here.emplace_back(&wearer, apActor);
    };
    cVisit(pPlayer);
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != pPlayer)
            cVisit(pActor);
    }
    for (auto it = s_wearers.begin(); it != s_wearers.end();)
    {
        if (cNow - it->second->Seen < kForget)
        {
            ++it;
            continue;
        }
        if (it->second->Pending.valid())
        {
            it->second->Pending.wait();
            Fit(*it->second);
        }
        LetGo(*it->second);
        it = s_wearers.erase(it);
    }

    std::sort(s_here.begin(), s_here.end(), [](const auto& acA, const auto& acB) { return acA.first->Distance < acB.first->Distance; });
    struct Job
    {
        Wearer* pWearer;
        CapeSim::World On;
    };
    static std::vector<Job> s_jobs;
    s_jobs.clear();
    for (size_t i = 0; i < s_here.size(); ++i)
    {
        Wearer& wearer = *s_here[i].first;
        wearer.Waited += cPassed;
        const bool cIsNear = i < kBest && wearer.Distance < 1600.f;
        const uint32_t cEvery = cIsNear ? 1 : i < kMost ? 2 : 5;
        if (wearer.IsPosed && (s_frame + i) % cEvery)
        {
            Along(wearer);
            continue;
        }
        s_jobs.push_back({&wearer, {}});
        if (!Ask(wearer, s_here[i].second, std::max(wearer.Waited, .001f), s_time, cIsNear ? 8 : i < kMost ? 5 : 3, s_jobs.back().On))
        {
            s_jobs.pop_back();
            if (wearer.IsPosed)
                Along(wearer);
        }
        wearer.Waited = 0.f;
    }
    const auto cMove = [](Job& aJob) { Move(*aJob.pWearer, aJob.On); };
    if (s_jobs.size() > 3)
        std::for_each(std::execution::par, s_jobs.begin(), s_jobs.end(), cMove);
    else
        std::for_each(s_jobs.begin(), s_jobs.end(), cMove);

    const float cTook = std::chrono::duration<float, std::milli>(Clock::now() - cNow).count();
    s_took += cTook;
    s_most = std::max(s_most, cTook);
    ++s_pictures;
    if (cNow - s_report > std::chrono::seconds(60))
    {
        if (!s_here.empty())
            spdlog::info("Cape: {} here, {:.2f} ms for each picture, {:.2f} at most", s_here.size(), s_took / static_cast<float>(s_pictures), s_most);
        s_report = cNow;
        s_took = s_most = 0.f;
        s_pictures = 0;
    }
}
