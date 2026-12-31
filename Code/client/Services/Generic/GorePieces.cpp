#include <TiltedOnlinePCH.h>

#include <Services/GorePieces.h>

#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESRace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace
{
using Vec = GorePieces::Vec;
using Turn = GorePieces::Turn;
using Placed = GorePieces::Placed;

constexpr size_t kMostPieces = 14, kMostSprings = 24; // the oldest go first, a battle has hundreds of dead
constexpr auto kLies = 90s;                           // so long after it came to rest
constexpr auto kNoLongerThan = 150s;
constexpr auto kLookAgain = 500ms;
constexpr size_t kMostPools = 24;
constexpr float kSpreads = 10.f, kPoolStays = 180.f; // seconds
// So wide the pool under each cut gets, of the model's radius of 40
constexpr float kPoolWide[GoreCut::kPartMax]{1.f, 0.7f, 0.7f, 0.5f, 0.5f, 0.85f, 0.85f, 0.6f, 0.6f, 1.25f};
constexpr float kSmall = 0.002f; // a part that's gone. Nothing at all, and the light on what hangs on it goes wrong
constexpr float kFalls = 900.f;  // units a second faster each second, a bit more than on earth as everything in Skyrim
constexpr float kFastest = 1400.f;
constexpr float kToHavok = 0.0142875f;
constexpr uint8_t kNoSide = 0xFF;
constexpr uint32_t kHidden = 1; // of kFlags
constexpr uint32_t kLayerNothing = 15, kLayerDeadBody = 32, kLayerDebris = 19;

// 1.7.104: of every node
constexpr size_t kSkin = 0x130; // of a shape
constexpr size_t kName = 0x10, kParent = 0x30, kCollision = 0x40, kLocal = 0x48, kWorld = 0x7C, kFlags = 0xF4, kUserData = 0xF8;
static_assert(sizeof(Placed) == 0x34);

template <class T> T& At(NiAVObject* apNode, size_t aWhere) noexcept
{
    return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(apNode) + aWhere);
}
Placed& WorldOf(NiAVObject* apNode) noexcept
{
    return At<Placed>(apNode, kWorld);
}
Placed& LocalOf(NiAVObject* apNode) noexcept
{
    return At<Placed>(apNode, kLocal);
}
NiNode* ParentOf(NiAVObject* apNode) noexcept
{
    return At<NiNode*>(apNode, kParent);
}
const char* NameOf(NiAVObject* apNode) noexcept
{
    const char* pName = At<const char*>(apNode, kName);
    return pName ? pName : "";
}
NiNode* AsNode(NiAVObject* apObject) noexcept
{
    using TAsNode = NiNode*(NiAVObject*);
    return apObject ? (*reinterpret_cast<TAsNode***>(apObject))[3](apObject) : nullptr;
}

template <class TDo> void EachChild(NiAVObject* apObject, const TDo& acDo) noexcept
{
    NiNode* pNode = AsNode(apObject);
    for (uint16_t i = 0; pNode && i < pNode->children.length; ++i)
        if (NiAVObject* pChild = pNode->children.data[i])
            acDo(pChild);
}
template <class TDo> void EachBelow(NiAVObject* apObject, const TDo& acDo, int aDeep = 0) noexcept
{
    acDo(apObject);
    if (aDeep < 40)
        EachChild(apObject, [&](NiAVObject* apChild) { EachBelow(apChild, acDo, aDeep + 1); });
}

// What it is made of is copied, the look isn't
NiAVObject* CloneOf(NiAVObject* apObject) noexcept
{
    using TClone = NiAVObject*(NiAVObject*);
    POINTER_SKYRIMSE(TClone, s_clone, 70187);
    return s_clone.Get()(apObject);
}
void Attach(NiNode* apParent, NiAVObject* apChild) noexcept
{
    using TAttach = void(NiNode*, NiAVObject*, bool);
    (*reinterpret_cast<TAttach***>(apParent))[0x35](apParent, apChild, true);
}
void Detach(NiNode* apParent, NiAVObject* apChild) noexcept
{
    using TDetach = void(NiNode*, NiAVObject*);
    (*reinterpret_cast<TDetach***>(apParent))[0x38](apParent, apChild);
}
void Update(NiAVObject* apObject) noexcept
{
    struct UpdateData
    {
        float Time{};
        uint32_t Flags{};
    } data;
    using TUpdate = void(NiAVObject*, UpdateData*);
    POINTER_SKYRIMSE(TUpdate, s_update, 70251);
    s_update.Get()(apObject, &data);
}
void SetLayer(NiAVObject* apObject, uint32_t aLayer) noexcept
{
    using TSetLayer = void(NiAVObject*, uint32_t);
    POINTER_SKYRIMSE(TSetLayer, s_setLayer, 77998);
    s_setLayer.Get()(apObject, aLayer);
}

void* HavokOf(TESObjectCELL* apCell) noexcept
{
    using TGetWorld = void*(TESObjectCELL*);
    POINTER_SKYRIMSE(TGetWorld, s_getWorld, 18995);
    return apCell ? s_getWorld.Get()(apCell) : nullptr;
}

// 1.7.104: what a ray through the world is asked with, and answered
struct alignas(16) Pick
{
    float From[4]{}, To[4]{};
    bool HasFilter{};
    uint32_t Filter{}, UserData{};
    alignas(16) float Normal[4]{};
    float Part{1.f};
    int32_t Extra{-1};
    alignas(16) uint32_t Keys[8]{};
    int32_t KeyIndex{};
    alignas(16) const void* pBody{};
    alignas(16) float Ray[4]{};
    void* pCollectors[4]{};
    bool HasFailed{};
};
static_assert(offsetof(Pick, Filter) == 0x24 && offsetof(Pick, Normal) == 0x30 && offsetof(Pick, Part) == 0x40 && offsetof(Pick, Keys) == 0x50);
static_assert(offsetof(Pick, KeyIndex) == 0x70 && offsetof(Pick, pBody) == 0x80 && offsetof(Pick, Ray) == 0x90 && offsetof(Pick, pCollectors) == 0xA0 && offsetof(Pick, HasFailed) == 0xC0);

void* s_pHavok = nullptr; // where the pieces fall right now

bool Hits(const Vec& acFrom, const Vec& acTo, Vec& aWhere, Vec& aNormal) noexcept
{
    if (!s_pHavok)
        return false;
    Pick pick{};
    for (int i = 0; i < 3; ++i)
    {
        pick.From[i] = acFrom[i] * kToHavok;
        pick.To[i] = acTo[i] * kToHavok;
    }
    pick.Filter = kLayerDebris;
    pick.Keys[0] = ~0u;
    using TPick = bool(void*, Pick*);
    (*reinterpret_cast<TPick***>(s_pHavok))[0x33](s_pHavok, &pick);
    if (pick.HasFailed || !pick.pBody || pick.Part >= 1.f)
        return false;
    aWhere = acFrom + (acTo - acFrom) * pick.Part;
    aNormal = {pick.Normal[0], pick.Normal[1], pick.Normal[2]};
    const float cLong = glm::length(aNormal);
    if (!(cLong > 0.5f && cLong < 1.5f))
        return false;
    aNormal /= cLong;
    return true;
}

Vec Unit(const Vec& acV, const Vec& acElse = {0.f, 0.f, 1.f}) noexcept
{
    const float cLong = glm::length(acV);
    return cLong > 1e-4f ? acV / cLong : acElse;
}

Turn About(const Vec& acAxis, float aAngle) noexcept
{
    const float c = std::cos(aAngle), s = std::sin(aAngle), t = 1.f - c, x = acAxis.x, y = acAxis.y, z = acAxis.z;
    return {{{c + x * x * t, x * y * t - z * s, x * z * t + y * s}, {y * x * t + z * s, c + y * y * t, y * z * t - x * s}, {z * x * t - y * s, z * y * t + x * s, c + z * z * t}}};
}
Turn Shortest(const Vec& acFrom, const Vec& acTo) noexcept
{
    const Vec cFrom = Unit(acFrom), cTo = Unit(acTo), cAxis = glm::cross(cFrom, cTo);
    const float cSin = glm::length(cAxis);
    return cSin < 1e-6f ? Turn{} : About(cAxis / cSin, std::atan2(cSin, glm::dot(cFrom, cTo)));
}
// Its columns are three directions: along, as near as possible to the side, and what is left
Turn Frame(const Vec& acAlong, const Vec& acSide) noexcept
{
    const Vec cZ = Unit(acAlong);
    Vec x = acSide - cZ * glm::dot(acSide, cZ);
    if (glm::length(x) < 1e-3f)
        x = glm::cross(cZ, std::abs(cZ.z) < 0.9f ? Vec{0.f, 0.f, 1.f} : Vec{1.f, 0.f, 0.f});
    x = Unit(x);
    const Vec cY = glm::cross(cZ, x);
    return {{{x.x, cY.x, cZ.x}, {x.y, cY.y, cZ.y}, {x.z, cY.z, cZ.z}}};
}
Placed OnParent(const Placed& acParent, const Placed& acWorld) noexcept
{
    const Turn cBack = acParent.Rot.Back();
    return {cBack * acWorld.Rot, cBack * (acWorld.At - acParent.At) / acParent.Scale, acWorld.Scale / acParent.Scale};
}
Placed InWorld(const Placed& acParent, const Placed& acLocal) noexcept
{
    return {acParent.Rot * acLocal.Rot, acParent.At + acParent.Rot * (acLocal.At * acParent.Scale), acParent.Scale * acLocal.Scale};
}

NiAVObject* Find(NiAVObject* apRoot, const char* acpName) noexcept
{
    BSFixedString name(acpName);
    return apRoot ? apRoot->GetByName(name) : nullptr;
}

// The game's own way down leaves nodes out now and then, so this goes to each of them
void Settle(NiAVObject* apObject, int aDeep = 0) noexcept
{
    EachChild(apObject, [&](NiAVObject* apChild) {
        if (AsNode(apChild) && aDeep < 40)
        {
            WorldOf(apChild) = InWorld(WorldOf(apObject), LocalOf(apChild));
            Settle(apChild, aDeep + 1);
        }
    });
}
// 1.7.104: which bones a shape hangs on. Two lists of the same length, the nodes and where they are
struct Skin
{
    NiAVObject** pBones{};
    const Placed** pPlaces{};
    uint32_t Count{};
    const void* pData{}; // a copy shares it
};
Skin SkinOf(NiAVObject* apShape) noexcept
{
    using TAsGeometry = NiAVObject*(NiAVObject*);
    if (!(*reinterpret_cast<TAsGeometry***>(apShape))[7](apShape))
        return {};
    auto* pSkin = At<uint8_t*>(apShape, kSkin);
    auto* pData = pSkin ? *reinterpret_cast<uint8_t**>(pSkin + 0x10) : nullptr;
    if (!pData)
        return {};
    const Skin cSkin{*reinterpret_cast<NiAVObject***>(pSkin + 0x28), *reinterpret_cast<const Placed***>(pSkin + 0x30), *reinterpret_cast<uint32_t*>(pData + 0x58), pData};
    return cSkin.pBones && cSkin.pPlaces && cSkin.Count <= 256 ? cSkin : Skin{};
}
// Once per part of a body, for the log: nodes that aren't where their parent puts them, before the pieces are drawn
void Tell(NiAVObject* apRoot) noexcept
{
    static int s_told = 0;
    if (++s_told > 12)
        return;
    int nodes = 0, zero = 0;
    std::string names;
    EachBelow(apRoot, [&](NiAVObject* apNode) {
        const Skin cSkin = SkinOf(apNode);
        for (uint32_t i = 0; i < cSkin.Count; ++i)
        {
            ++nodes;
            if (glm::distance(cSkin.pPlaces[i]->At, WorldOf(apRoot).At) < 400.f)
                continue;
            ++zero;
            if (names.size() < 200)
                names += std::string(" ") + (cSkin.pBones[i] ? NameOf(cSkin.pBones[i]) : "small");
        }
    });
    spdlog::info("Gore: {} bones, {} of them far away:{}", nodes, zero, names);
}

// Hair is a shape of its own on the head and hangs down over the neck
bool IsHair(NiAVObject* apNode) noexcept
{
    const char* pName = NameOf(apNode);
    for (; *pName; ++pName)
        if ((pName[0] == 'H' || pName[0] == 'h') && pName[1] == 'a' && pName[2] == 'i' && pName[3] == 'r')
            return !AsNode(apNode);
    return false;
}

// Where weapons and shields hang, all in capitals
bool IsHook(NiAVObject* apNode) noexcept
{
    const char* pName = NameOf(apNode);
    return !std::strcmp(pName, "WEAPON") || !std::strcmp(pName, "SHIELD") || !std::strcmp(pName, "QUIVER") || !std::strcmp(pName, "BOLT");
}

struct PartInfo
{
    const char* cpNode;  // the first bone that goes
    const char* cpHolds; // the bone of the body the wound is on
    float Wound;         // half as wide
    const char* cpModel;
};
constexpr const char* kLimbWound = "togethergore\\woundlimb.nif";
constexpr const char* kNeckWound = "togethergore\\woundneck.nif";
constexpr const char* kWaistWound = "togethergore\\woundwaist.nif";
constexpr const char* kSpray = "togethergore\\bloodspray.nif";
constexpr const char* kSplash = "togethergore\\bloodsplash.nif";
constexpr const char* kPool = "togethergore\\bloodpool.nif";
constexpr PartInfo kParts[GoreCut::kPartMax]{
    {"NPC Head [Head]", "NPC Neck [Neck]", 5.f, kNeckWound},
    {"NPC L UpperArm [LUar]", "NPC L Clavicle [LClv]", 6.f, kLimbWound},
    {"NPC R UpperArm [RUar]", "NPC R Clavicle [RClv]", 6.f, kLimbWound},
    {"NPC L Forearm [LLar]", "NPC L UpperArm [LUar]", 4.2f, kLimbWound},
    {"NPC R Forearm [RLar]", "NPC R UpperArm [RUar]", 4.2f, kLimbWound},
    {"NPC L Thigh [LThg]", "NPC Pelvis [Pelv]", 8.5f, kLimbWound},
    {"NPC R Thigh [RThg]", "NPC Pelvis [Pelv]", 8.5f, kLimbWound},
    {"NPC L Calf [LClf]", "NPC L Thigh [LThg]", 5.2f, kLimbWound},
    {"NPC R Calf [RClf]", "NPC R Thigh [RThg]", 5.2f, kLimbWound},
    {"NPC Pelvis [Pelv]", "NPC Spine [Spn0]", 12.f, kWaistWound},
};

// Joint after joint, the last one is only a point
struct Chain
{
    const char* cpJoints[4];
    float Thick[4];
};
constexpr Chain kArms[2]{{{"NPC L UpperArm [LUar]", "NPC L Forearm [LLar]", "NPC L Hand [LHnd]", "NPC L Finger21 [LF21]"}, {4.5f, 3.5f, 2.5f, 2.f}},
                         {{"NPC R UpperArm [RUar]", "NPC R Forearm [RLar]", "NPC R Hand [RHnd]", "NPC R Finger21 [RF21]"}, {4.5f, 3.5f, 2.5f, 2.f}}};
constexpr Chain kLegs[2]{{{"NPC L Thigh [LThg]", "NPC L Calf [LClf]", "NPC L Foot [Lft ]", "NPC L Toe0 [LToe]"}, {6.5f, 5.f, 4.f, 2.5f}},
                         {{"NPC R Thigh [RThg]", "NPC R Calf [RClf]", "NPC R Foot [Rft ]", "NPC R Toe0 [RToe]"}, {6.5f, 5.f, 4.f, 2.5f}}};

// Out of the body, where the cut goes through and which way the part went on
bool CutOf(NiNode* apBody, uint8_t aPart, Vec& aWhere, Vec& aOut) noexcept
{
    NiAVObject* pNode = Find(apBody, kParts[aPart].cpNode);
    NiAVObject* pHolds = Find(apBody, kParts[aPart].cpHolds);
    if (!pNode || !pHolds)
        return false;
    aWhere = WorldOf(pNode).At;
    if (aPart == GoreCut::kHead)
        aOut = Unit(aWhere - WorldOf(pHolds).At);
    else if (aPart == GoreCut::kHalf)
    {
        NiAVObject* pAbove = Find(apBody, "NPC Spine1 [Spn1]");
        aOut = Unit(WorldOf(pHolds).At - (pAbove ? WorldOf(pAbove).At : aWhere), {0.f, 0.f, -1.f});
        aWhere = WorldOf(pHolds).At;
    }
    else
    {
        const bool cIsArm = aPart <= GoreCut::kRightForearm;
        const Chain& chain = (cIsArm ? kArms : kLegs)[(aPart & 1) ? 0 : 1];
        const bool cIsUpper = aPart == GoreCut::kLeftArm || aPart == GoreCut::kRightArm || aPart == GoreCut::kLeftLeg || aPart == GoreCut::kRightLeg;
        NiAVObject* pNext = Find(apBody, chain.cpJoints[cIsUpper ? 1 : 2]);
        aOut = pNext ? Unit(WorldOf(pNext).At - aWhere) : Vec{0.f, 0.f, -1.f};
    }
    return true;
}

// A model of the pack, one of its own each time. Null while the pack isn't there
NiAVObject* Model(const char* acpPath) noexcept
{
    struct Args
    {
        uint32_t Nothing{0};
        uint32_t Detail{3};
        bool Flags[4]{true, false, true, true};
    } args;
    using TDemand = uint32_t(const char*, NiPointer<NiNode>*, const Args*);
    POINTER_SKYRIMSE(TDemand, s_demand, 75782);
    NiPointer<NiNode> model{};
    const uint32_t cError = s_demand.Get()(acpPath, &model, &args);
    if (cError || !model.object)
    {
        static std::set<std::string> s_told;
        if (s_told.insert(acpPath).second)
            spdlog::warn("Gore: no model {} ({})", acpPath, cError);
        return nullptr;
    }
    NiAVObject* pMine = CloneOf(model.object);
    model = nullptr;
    return pMine;
}

void Splash(const char* acpModel, const Vec& acWhere, const Vec& acWay, float aSize, float aSeconds) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell)
        return;
    using TSpawn = void*(TESObjectCELL*, float, const char*, const Vec*, const Vec*, float, uint32_t, NiAVObject*);
    POINTER_SKYRIMSE(TSpawn, s_spawn, 30071);
    s_spawn.Get()(pPlayer->parentCell, aSeconds, acpModel, &acWay, &acWhere, aSize, 7, nullptr);
}

// The same everywhere for the same cut
struct Dice
{
    uint32_t State;
    float operator()(float aFrom, float aTo) noexcept
    {
        State = State * 1664525u + 1013904223u;
        return aFrom + (aTo - aFrom) * static_cast<float>(State >> 8) / 16777216.f;
    }
};
} // namespace

Vec GorePieces::Turn::operator*(const Vec& acV) const noexcept
{
    return {glm::dot(Row[0], acV), glm::dot(Row[1], acV), glm::dot(Row[2], acV)};
}

Turn GorePieces::Turn::Back() const noexcept
{
    return {{{Row[0].x, Row[1].x, Row[2].x}, {Row[0].y, Row[1].y, Row[2].y}, {Row[0].z, Row[1].z, Row[2].z}}};
}

Turn GorePieces::Turn::operator*(const Turn& acOther) const noexcept
{
    const Turn cColumns = acOther.Back();
    Turn out;
    for (int i = 0; i < 3; ++i)
        out.Row[i] = {glm::dot(Row[i], cColumns.Row[0]), glm::dot(Row[i], cColumns.Row[1]), glm::dot(Row[i], cColumns.Row[2])};
    return out;
}

GorePieces::Flesh GorePieces::FleshOf(const Actor* apActor) noexcept
{
    const uint32_t cRace = apActor && apActor->race ? apActor->race->formID : 0;
    switch (cRace)
    {
    // Skeletons, those of the Soul Cairn, spirits of ash
    case 0xB7998:
    case 0xEB872:
    case 0xB9FD7:
    case 0x2019FD3:
    case 0x200A94B:
    case 0x2006AFA:
    case 0x200894D:
    case 0x2007AF3:
    case 0x20023E2:
    case 0x403CECB:
    case 0x401B637: return Flesh::kNone;
    // Draugr
    case 0xD53:
    case 0xF71DC:
    case 0x402A6FD: return Flesh::kDry;
    default: return Flesh::kBleeds;
    }
}

uint16_t GorePieces::PartsOf(Actor* apActor) noexcept
{
    NiNode* pBody = apActor ? apActor->GetNiNode() : nullptr;
    constexpr uint32_t kNeverBleeds = 1 << 16;
    const TESNPC* pBase = apActor ? Cast<TESNPC>(apActor->baseForm) : nullptr;
    if (!pBase || (FleshOf(apActor) == Flesh::kBleeds && (pBase->actorData.actorBaseFlags & kNeverBleeds))) // ghosts
        return 0;
    uint16_t parts = 0;
    for (uint8_t i = 0; pBody && i < GoreCut::kPartMax; ++i)
        if (Find(pBody, kParts[i].cpNode) && Find(pBody, kParts[i].cpHolds))
            parts |= GoreCut::Bit(i);
    return parts;
}

bool GorePieces::IsKnown(uint32_t aFormId) const noexcept
{
    return std::any_of(m_bodies.begin(), m_bodies.end(), [&](const Body& acBody) { return acBody.ActorId == aFormId; });
}

bool GorePieces::Bleeds(uint32_t aFormId) const noexcept
{
    return std::any_of(m_bodies.begin(), m_bodies.end(), [&](const Body& acBody) { return acBody.ActorId == aFormId && acBody.Made == Flesh::kBleeds; });
}

const char* GorePieces::WoundOn(uint8_t aPart) noexcept
{
    return aPart < GoreCut::kPartMax ? kParts[aPart].cpHolds : nullptr;
}

bool GorePieces::Cut(Actor* apActor, uint8_t aPart, const Vec& acPush, uint32_t aSeed, bool aHasPiece) noexcept
{
    NiNode* pBody = apActor ? apActor->GetNiNode() : nullptr;
    if (!pBody || aPart >= GoreCut::kPartMax)
        return false;
    auto it = std::find_if(m_bodies.begin(), m_bodies.end(), [&](const Body& acBody) { return acBody.ActorId == apActor->formID; });
    if (it == m_bodies.end())
        it = m_bodies.insert(m_bodies.end(), Body{apActor->formID, 0, pBody, {}, {}, {}, FleshOf(apActor)});
    if (it->Parts & GoreCut::Bit(aPart))
        return true;
    Vec where, out;
    if (!CutOf(pBody, aPart, where, out))
        return false;

    const bool cHasPiece = aHasPiece && Copy(apActor, aPart, acPush, aSeed);
    if (aHasPiece && !cHasPiece && aPart == GoreCut::kHalf)
        return false; // half a body and nothing beside it looks wrong
    if (cHasPiece && it->Made == Flesh::kBleeds)
    {
        const auto cNow = Clock::now();
        const float cSize = std::min(kParts[aPart].Wound / 6.f, 1.4f);
        Splash(kSplash, where, out, cSize, 1.3f);
        m_springs.push_back({apActor->formID, nullptr, aPart, cNow, 9});
        m_springs.push_back({0, m_pieces.back().Root.object, aPart, cNow + 100ms, 3});
        while (m_springs.size() > kMostSprings)
            m_springs.erase(m_springs.begin());
    }
    if (it->Made == Flesh::kBleeds)
        Pour(apActor->formID, aPart);
    Dress(*it, apActor, aPart); // before it shrinks, as long as all bones are where they were
    Shrink(*it, apActor, aPart);
    it->Parts |= GoreCut::kGoesAlong[aPart];
    it->pRoot = pBody;
    it->QuietAt = Clock::now() + 10s;
    return true;
}

bool GorePieces::Shrink(Body& aBody, Actor* apActor, uint8_t aPart) noexcept
{
    NiNode* pBody = apActor->GetNiNode();
    NiAVObject* pNode = Find(pBody, kParts[aPart].cpNode);
    if (!pNode)
        return false;
    LocalOf(pNode).Scale = kSmall;
    // What is still in the hand has nothing to do with it
    EachBelow(pNode, [](NiAVObject* apNode) { if (IsHook(apNode)) LocalOf(apNode).Scale = 1.f / kSmall; });
    SetLayer(pNode, kLayerNothing);
    Update(pNode);
    // Long hair goes with the head, else it stays behind as a black tuft on the neck
    if (aPart == GoreCut::kHead)
        EachBelow(pBody, [&](NiAVObject* apNode) {
            if (!IsHair(apNode) || (At<uint32_t>(apNode, kFlags) & kHidden))
                return;
            At<uint32_t>(apNode, kFlags) |= kHidden;
            aBody.Hidden.push_back(apNode);
        });
    return true;
}

void GorePieces::Dress(Body& aBody, Actor* apActor, uint8_t aPart) noexcept
{
    if (aBody.Made == Flesh::kNone)
        return;
    const PartInfo& info = kParts[aPart];
    NiAVObject* pHolds = Find(apActor->GetNiNode(), info.cpHolds);
    Vec where, out;
    if (!pHolds || !AsNode(pHolds) || !CutOf(apActor->GetNiNode(), aPart, where, out))
        return;
    NiAVObject* pWound = Model(info.cpModel);
    if (!pWound)
        return;
    const Placed cHolds = WorldOf(pHolds);
    LocalOf(pWound) = OnParent(cHolds, {Frame(out, cHolds.Rot.Back().Row[0]), where, info.Wound / 10.f * cHolds.Scale});
    Attach(AsNode(pHolds), pWound);
    Update(pWound);
    NiPointer<NiAVObject> held{};
    held = pWound;
    aBody.Wounds.push_back(held);
}

bool GorePieces::Copy(Actor* apActor, uint8_t aPart, const Vec& acPush, uint32_t aSeed) noexcept
{
    NiNode* pBody = apActor->GetNiNode();
    NiNode* pWhere = ParentOf(pBody);
    if (!pWhere)
        return false;
    const auto cStarted = Clock::now();

    // Without what the bones collide with: that belongs to the body that stays
    std::vector<std::pair<NiAVObject*, void*>> collisions;
    EachBelow(pBody, [&](NiAVObject* apNode) {
        if (void* pCollision = std::exchange(At<void*>(apNode, kCollision), nullptr))
            collisions.emplace_back(apNode, pCollision);
    });
    NiAVObject* pCopy = CloneOf(pBody);
    for (const auto& [pNode, pCollision] : collisions)
        At<void*>(pNode, kCollision) = pCollision;
    NiNode* pRoot = AsNode(pCopy);
    if (!pRoot)
        return false;

    Piece piece{};
    piece.Root = pRoot;
    piece.ActorId = apActor->formID;
    piece.Part = aPart;
    piece.pWorld = HavokOf(apActor->parentCell);
    piece.Born = piece.StillSince = Clock::now();

    // Nobody's any more, and with empty hands
    std::vector<std::pair<NiNode*, NiAVObject*>> held;
    EachBelow(pRoot, [&](NiAVObject* apNode) {
        At<void*>(apNode, kUserData) = nullptr;
        if (IsHook(apNode))
            EachChild(apNode, [&](NiAVObject* apChild) { held.emplace_back(AsNode(apNode), apChild); });
    });
    for (const auto& [pNode, pChild] : held)
        Detach(pNode, pChild);

    NiAVObject* pPart = Find(pRoot, kParts[aPart].cpNode);
    Vec where, out;
    if (!pPart || !CutOf(pBody, aPart, where, out))
    {
        piece.Root = nullptr;
        return false;
    }

    // From the part up to the skeleton's first node, and everything that hangs on it
    std::vector<NiAVObject*> way;
    for (NiAVObject* pNode = ParentOf(pPart); pNode && pNode != pRoot; pNode = ParentOf(pNode))
        way.push_back(pNode);
    if (way.empty())
    {
        piece.Root = nullptr;
        return false;
    }
    const auto cShrink = [&](auto&& aSelf, NiAVObject* apNode) -> void {
        if (apNode == pPart)
            return;
        LocalOf(apNode) = Placed{};
        if (apNode == way.back())
            LocalOf(apNode).Scale = kSmall;
        EachChild(apNode, [&](NiAVObject* apChild) { aSelf(aSelf, apChild); });
    };
    cShrink(cShrink, way.back());

    const Placed cPart = WorldOf(Find(pBody, kParts[aPart].cpNode));
    LocalOf(pRoot) = OnParent(WorldOf(pWhere), {Turn{}, where, 1.f});
    LocalOf(pPart) = OnParent({Turn{}, where, kSmall}, cPart);

    Bones(piece, pBody, aPart);
    if (piece.Points.size() < 2)
    {
        spdlog::warn("Gore: {:X} has no bones for a {}", apActor->formID, GoreCut::kNames[aPart]);
        piece.Root = nullptr;
        return false;
    }

    // It flies and turns
    Dice dice{aSeed ^ aPart * 7919u};
    Vec middle{0.f};
    for (const Point& point : piece.Points)
        middle += point.At / static_cast<float>(piece.Points.size());
    const Vec cSpin = Unit(Vec{dice(-1.f, 1.f), dice(-1.f, 1.f), dice(-0.4f, 0.4f)} + glm::cross(Vec{0.f, 0.f, 1.f}, Unit(acPush, {0.f, 0.f, 0.f})) * 1.5f) *
                      (aPart == GoreCut::kHalf ? dice(0.3f, 1.f) : aPart == GoreCut::kHead ? dice(6.f, 13.f) : dice(4.f, 9.f));
    for (Point& point : piece.Points)
        point.Speed = acPush + glm::cross(cSpin, point.At - middle);

    if (NiAVObject* pWound = FleshOf(apActor) != Flesh::kNone ? Model(kParts[aPart].cpModel) : nullptr)
    {
        LocalOf(pWound) = OnParent(cPart, {Frame(-out, cPart.Rot.Back().Row[0]), where, kParts[aPart].Wound / 10.f * cPart.Scale});
        Attach(AsNode(pPart), pWound);
    }

    Bind(piece, pBody);
    Attach(pWhere, pRoot);
    Pose(piece);
    Tell(pRoot);
    while (m_pieces.size() >= kMostPieces)
    {
        Remove(m_pieces.front());
        m_pieces.erase(m_pieces.begin());
    }
    m_pieces.push_back(std::move(piece));
    spdlog::info("Gore: {} of {:X} comes off ({} points, {} bones, {} lie around, {} us)", GoreCut::kNames[aPart], apActor->formID, m_pieces.back().Points.size(), m_pieces.back().Bones.size(), m_pieces.size(), std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - cStarted).count());
    return true;
}

void GorePieces::Bones(Piece& aPiece, NiNode* apBody, uint8_t aPart) noexcept
{
    const float cSize = std::clamp(WorldOf(Find(apBody, kParts[aPart].cpNode)).Scale, 0.3f, 3.f);
    const auto cPoint = [&](const Vec& acAt, float aRadius) -> uint8_t {
        aPiece.Points.push_back({acAt, acAt, {}, {}, aRadius * cSize, false});
        return static_cast<uint8_t>(aPiece.Points.size() - 1);
    };
    const auto cStick = [&](uint8_t aA, uint8_t aB, float aPartOfIt = 1.f) {
        aPiece.Sticks.push_back({aA, aB, glm::distance(aPiece.Points[aA].At, aPiece.Points[aB].At) * aPartOfIt, aPartOfIt < 1.f});
    };
    const auto cBone = [&](const char* acpName, uint8_t aFrom, uint8_t aTo, uint8_t aSide) {
        NiAVObject *pMine = Find(aPiece.Root.object, acpName), *pTheirs = Find(apBody, acpName);
        if (!pMine || !pTheirs)
            return;
        const auto& points = aPiece.Points;
        Bone bone{pMine, aFrom, aTo, aSide, Unit(points[aTo].At - points[aFrom].At)};
        const Placed cIs = WorldOf(pTheirs);
        if (aSide != kNoSide)
            bone.First = Frame(points[aTo].At - points[aFrom].At, points[aSide].At - points[aFrom].At).Back() * cIs.Rot;
        bone.Now = cIs.Rot;
        bone.Offset = cIs.Rot.Back() * (cIs.At - points[aFrom].At);
        bone.Scale = cIs.Scale;
        bone.IsRoot = aPiece.Bones.empty();
        aPiece.Bones.push_back(bone);
    };
    // One limb from this joint on. Where the first point is there already, it hangs on that
    const auto cNameOf = [&](const char* acpJoint) { return std::string_view(acpJoint) == "NPC L Foot [Lft ]" && !Find(apBody, acpJoint) ? "NPC L Foot [LLft ]" : acpJoint; }; // a draugr's is misspelled
    const auto cLimb = [&](const Chain& acChain, int aFirst, bool aIsLeg) {
        std::vector<uint8_t> mine;
        for (int i = aFirst; i < 4; ++i)
        {
            NiAVObject* pJoint = Find(apBody, cNameOf(acChain.cpJoints[i]));
            if (!pJoint)
                break;
            mine.push_back(cPoint(WorldOf(pJoint).At, acChain.Thick[i]));
        }
        for (size_t i = 0; i + 1 < mine.size(); ++i)
        {
            cStick(mine[i], mine[i + 1]);
            cBone(cNameOf(acChain.cpJoints[aFirst + i]), mine[i], mine[i + 1], kNoSide);
        }
        // Feet and hands hardly bend, elbows and knees not all the way
        for (size_t i = 0; i + 2 < mine.size(); ++i)
        {
            const bool cIsLast = i + 3 == mine.size();
            cStick(mine[i], mine[i + 2], cIsLast && aIsLeg ? 1.f : cIsLast ? 0.9f : 0.6f);
        }
        return mine;
    };

    switch (aPart)
    {
    case GoreCut::kHead:
    {
        const Placed cHead = WorldOf(Find(apBody, kParts[aPart].cpNode));
        const auto cAt = [&](float aX, float aY, float aZ) { return cHead.At + cHead.Rot * (Vec{aX, aY, aZ} * cHead.Scale); };
        const uint8_t cNeck = cPoint(cAt(0.f, 0.f, 0.f), 3.f), cTop = cPoint(cAt(0.f, 1.f, 9.f), 3.f), cFace = cPoint(cAt(0.f, 6.f, 3.5f), 2.f);
        cPoint(cAt(0.f, -4.5f, 5.f), 2.5f);
        cPoint(cAt(-3.f, 1.f, 4.5f), 2.5f);
        cPoint(cAt(3.f, 1.f, 4.5f), 2.5f);
        for (uint8_t a = 0; a < aPiece.Points.size(); ++a)
            for (uint8_t b = a + 1; b < aPiece.Points.size(); ++b)
                cStick(a, b);
        cBone(kParts[aPart].cpNode, cNeck, cTop, cFace);
        break;
    }
    case GoreCut::kLeftArm:
    case GoreCut::kRightArm: cLimb(kArms[aPart - GoreCut::kLeftArm], 0, false); break;
    case GoreCut::kLeftForearm:
    case GoreCut::kRightForearm: cLimb(kArms[aPart - GoreCut::kLeftForearm], 1, false); break;
    case GoreCut::kLeftLeg:
    case GoreCut::kRightLeg: cLimb(kLegs[aPart - GoreCut::kLeftLeg], 0, true); break;
    case GoreCut::kLeftShin:
    case GoreCut::kRightShin: cLimb(kLegs[aPart - GoreCut::kLeftShin], 1, true); break;
    case GoreCut::kHalf:
    {
        Vec where, out;
        NiAVObject *pLeft = Find(apBody, kLegs[0].cpJoints[0]), *pRight = Find(apBody, kLegs[1].cpJoints[0]);
        if (!CutOf(apBody, aPart, where, out) || !pLeft || !pRight)
            return;
        // The pelvis has to be the first bone, and turns with both hips
        const uint8_t cWaist = cPoint(where, 6.f), cMiddle = cPoint((WorldOf(pLeft).At + WorldOf(pRight).At) * 0.5f, 6.f), cSide = cPoint(WorldOf(pLeft).At, 6.f);
        cBone(kParts[aPart].cpNode, cWaist, cMiddle, cSide);
        const auto cLeft = cLimb(kLegs[0], 0, true), cRight = cLimb(kLegs[1], 0, true);
        if (cLeft.size() < 3 || cRight.size() < 3)
            return aPiece.Points.clear();
        cStick(cWaist, cMiddle);
        cStick(cWaist, cSide);
        cStick(cMiddle, cSide);
        cStick(cSide, cLeft[0]); // the same place
        cStick(cWaist, cRight[0]);
        cStick(cMiddle, cRight[0]);
        cStick(cSide, cRight[0]);
        for (const auto* pLeg : {&cLeft, &cRight})
            cStick(cWaist, (*pLeg)[1], 0.7f);
        cStick(cLeft[1], cRight[1], 0.6f);
        cStick(cLeft[2], cRight[2], 0.4f);
        break;
    }
    }
}

void GorePieces::Step(Piece& aPiece, float aSeconds) noexcept
{
    auto& points = aPiece.Points;
    for (Point& point : points)
    {
        point.Speed.z -= kFalls * aSeconds;
        const float cFast = glm::length(point.Speed);
        if (cFast > kFastest)
            point.Speed *= kFastest / cFast;
        point.Before = point.At;
        point.At += point.Speed * aSeconds;
        point.Touches = false;
    }
    const auto cHold = [&]() {
        for (const Stick& stick : aPiece.Sticks)
        {
            Vec &a = points[stick.A].At, &b = points[stick.B].At;
            const Vec cWay = b - a;
            const float cFar = glm::length(cWay);
            if (stick.IsLeast && cFar >= stick.Length)
                continue;
            const Vec cMove = cFar > 1e-3f ? cWay * (0.5f * (cFar - stick.Length) / cFar) : Vec{0.f, 0.f, 0.5f * stick.Length};
            a += cMove;
            b -= cMove;
        }
    };
    for (int i = 0; i < 6; ++i)
        cHold();
    for (Point& point : points)
    {
        const Vec cMoved = point.At - point.Before;
        const float cFar = glm::length(cMoved);
        Vec where, normal;
        if (cFar > 1e-3f && Hits(point.Before, point.At + cMoved * (point.Radius / cFar), where, normal))
        {
            point.At += normal * std::max(0.f, point.Radius - glm::dot(point.At - where, normal));
            point.Normal = normal;
            point.Touches = true;
        }
        // What lies there goes along the ground, that way alone finds a wall but no floor
        else if (point.Normal != Vec{0.f} && Hits(point.Before, point.Before - point.Normal * (point.Radius * 1.3f), where, normal))
        {
            const float cDeep = point.Radius - glm::dot(point.At - where, normal);
            if (cDeep > -0.05f)
            {
                point.At += normal * std::max(0.f, cDeep);
                point.Normal = normal;
                point.Touches = true;
            }
        }
    }
    cHold();
    // Grass and mud hold it back, the longer the more, or a head would roll down the whole hill
    const bool cIsDown = std::any_of(points.begin(), points.end(), [](const Point& acPoint) { return acPoint.Touches; });
    if (cIsDown)
        aPiece.Rolled += aSeconds;
    const float cKeeps = cIsDown ? std::max(0.f, 1.f - (0.5f + 1.3f * aPiece.Rolled) * aSeconds) : 1.f;
    for (Point& point : points)
    {
        const Vec cWas = point.Speed;
        point.Speed = (point.At - point.Before) / aSeconds * (0.995f * cKeeps);
        if (!point.Touches)
        {
            point.Normal = Vec{0.f};
            continue;
        }
        const float cInto = glm::dot(cWas, point.Normal);
        const Vec cAlong = point.Speed - point.Normal * glm::dot(point.Speed, point.Normal);
        // Flesh hardly bounces and soon stops sliding
        point.Speed = cAlong * std::max(0.f, 1.f - 7.f * aSeconds) + point.Normal * (cInto < -160.f ? -0.22f * cInto : 0.f);
        const float cSlow = glm::length(point.Speed);
        if (cSlow < 25.f)
            point.Speed *= 0.8f;
    }
}

void GorePieces::Pose(Piece& aPiece) noexcept
{
    auto& points = aPiece.Points;
    NiNode* pRoot = aPiece.Root.object;
    const Placed cRoot{Turn{}, points[0].At, 1.f};
    if (NiNode* pWhere = ParentOf(pRoot))
        LocalOf(pRoot) = OnParent(WorldOf(pWhere), cRoot);
    for (Bone& bone : aPiece.Bones)
    {
        const Vec cPoints = Unit(points[bone.To].At - points[bone.From].At, bone.Pointed);
        if (bone.Side != kNoSide)
            bone.Now = Frame(cPoints, points[bone.Side].At - points[bone.From].At) * bone.First;
        else
            bone.Now = Shortest(bone.Pointed, cPoints) * bone.Now;
        bone.Pointed = cPoints;
        const Placed cIs{bone.Now, points[bone.From].At + bone.Now * bone.Offset, bone.Scale};
        // Where its parent is, down from the root
        std::array<NiAVObject*, 40> way;
        size_t count = 0;
        for (NiAVObject* pNode = ParentOf(bone.pNode); pNode && pNode != pRoot && count < way.size(); pNode = ParentOf(pNode))
            way[count++] = pNode;
        Placed parent = cRoot;
        while (count)
            parent = InWorld(parent, LocalOf(way[--count]));
        LocalOf(bone.pNode) = OnParent(parent, cIs);
    }
    Update(pRoot);
    Settle(pRoot);
    for (size_t i = 0; i < aPiece.Smalls.size(); ++i)
        (*aPiece.Places)[i] = InWorld(WorldOf(aPiece.Smalls[i].pNode), aPiece.Smalls[i].OnNode);
}

// Each shape of the copy on the bones of the copy
void GorePieces::Bind(Piece& aPiece, NiNode* apBody) noexcept
{
    NiNode* pRoot = aPiece.Root.object;
    std::map<const void*, Skin> theirs;
    struct Joint
    {
        NiAVObject *pTheirs, *pMine;
    };
    std::vector<Joint> joints;
    EachBelow(apBody, [&](NiAVObject* apNode) {
        if (const Skin cSkin = SkinOf(apNode); cSkin.Count)
            theirs.emplace(cSkin.pData, cSkin);
        else if (AsNode(apNode) && !std::strncmp(NameOf(apNode), "NPC ", 4))
            if (NiAVObject* pMine = Find(pRoot, NameOf(apNode)))
                joints.push_back({apNode, pMine});
    });

    std::map<const Placed*, size_t> smalls; // by where it is on the body, some shapes share them
    std::vector<std::pair<const Placed**, size_t>> open;
    uint32_t shapes = 0, alone = 0, strange = 0, none = 0;
    EachBelow(pRoot, [&](NiAVObject* apNode) {
        const Skin cSkin = SkinOf(apNode);
        if (!cSkin.Count)
            return;
        ++shapes;
        const auto cIt = theirs.find(cSkin.pData);
        const Skin cOld = cIt != theirs.end() && cIt->second.Count == cSkin.Count ? cIt->second : Skin{};
        if (!cOld.Count)
            ++alone;
        else if (cOld.pBones == cSkin.pBones)
        {
            spdlog::warn("Gore: {} of the copy shares its bones with the body", NameOf(apNode));
            return;
        }
        for (uint32_t i = 0; i < cSkin.Count; ++i)
        {
            NiAVObject* pBone = cSkin.pBones[i];
            NiAVObject* pTop = pBone;
            for (int j = 0; pTop && pTop != pRoot && j < 60; ++j)
                pTop = ParentOf(pTop);
            if (!pBone || pTop != pRoot)
            {
                NiAVObject* pTheirs = pBone ? pBone : cOld.Count ? cOld.pBones[i] : nullptr;
                pBone = pTheirs ? Find(pRoot, NameOf(pTheirs)) : nullptr;
                strange += pBone != nullptr;
            }
            if (pBone)
            {
                cSkin.pBones[i] = pBone;
                cSkin.pPlaces[i] = &WorldOf(pBone);
                continue;
            }
            const Placed* pWas = cOld.Count ? cOld.pPlaces[i] : nullptr;
            const Joint* pNearest = nullptr;
            float least = 60.f;
            for (const Joint& joint : joints)
                if (const float cFar = pWas ? glm::distance(WorldOf(joint.pTheirs).At, pWas->At) : least; cFar < least)
                {
                    least = cFar;
                    pNearest = &joint;
                }
            none += !pNearest;
            const auto [cSmall, cIsNew] = smalls.emplace(pNearest ? pWas : nullptr, aPiece.Smalls.size());
            if (cIsNew && pNearest)
                aPiece.Smalls.push_back({pNearest->pMine, OnParent(WorldOf(pNearest->pTheirs), *pWas)});
            else if (cIsNew)
                aPiece.Smalls.push_back({pRoot, {Turn{}, Vec{0.f}, kSmall}});
            open.emplace_back(&cSkin.pPlaces[i], cSmall->second);
        }
    });
    aPiece.Places = std::make_shared<std::vector<Placed>>(aPiece.Smalls.size());
    for (const auto& [pPlace, cIndex] : open)
        *pPlace = &(*aPiece.Places)[cIndex];
    static int s_told = 0;
    if (none || alone || ++s_told <= 12)
        spdlog::info("Gore: {} shapes of the copy, {} unlike the body's, {} joints, {} small places, {} bones found by name, {} not at all", shapes, alone, joints.size(), aPiece.Smalls.size(), strange, none);
}

void GorePieces::Kick(Piece& aPiece) const noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    static Vec s_was{};
    static Clock::time_point s_at{};
    static Vec s_speed{};
    const auto cNow = Clock::now();
    const Vec cIs{pPlayer->position.x, pPlayer->position.y, pPlayer->position.z};
    if (cNow - s_at > 40ms)
    {
        const float cSeconds = std::chrono::duration<float>(cNow - s_at).count();
        s_speed = cSeconds < 0.5f ? (cIs - s_was) / cSeconds : Vec{0.f};
        s_was = cIs;
        s_at = cNow;
    }
    const float cFast = std::hypot(s_speed.x, s_speed.y);
    if (cFast < 60.f || cFast > 1500.f)
        return;
    for (Point& point : aPiece.Points)
    {
        const Vec cFrom = point.At - cIs;
        if (std::hypot(cFrom.x, cFrom.y) > 24.f + point.Radius || cFrom.z < -15.f || cFrom.z > 40.f)
            continue;
        const Vec cAway = Unit({cFrom.x, cFrom.y, 0.f}, {0.f, 0.f, 0.f});
        // Whoever walks away from it takes nothing along
        if (glm::dot(cAway, s_speed) <= 0.f)
            continue;
        point.Speed = Vec{s_speed.x, s_speed.y, 0.f} * 0.8f + cAway * 60.f + Vec{0.f, 0.f, cFast * 0.25f};
        aPiece.Sleeps = false;
        aPiece.Rolled = 0.f;
        aPiece.StillSince = cNow;
    }
}

void GorePieces::Remove(Piece& aPiece) noexcept
{
    if (NiNode* pRoot = aPiece.Root.object)
        if (NiNode* pParent = ParentOf(pRoot))
            Detach(pParent, pRoot);
    aPiece.Root = nullptr;
    // A picture that is still being drawn may look at them
    static std::vector<std::pair<Clock::time_point, std::shared_ptr<std::vector<Placed>>>> s_old;
    const auto cNow = Clock::now();
    std::erase_if(s_old, [&](const auto& acOld) { return cNow - acOld.first > 5s; });
    if (aPiece.Places)
        s_old.emplace_back(cNow, std::move(aPiece.Places));
}

bool GorePieces::IsHeadOff(uint32_t aFormId) const noexcept
{
    return std::any_of(m_bodies.begin(), m_bodies.end(), [&](const Body& acBody) { return acBody.ActorId == aFormId && acBody.Parts & GoreCut::Bit(GoreCut::kHead); });
}

void GorePieces::Mend(uint32_t aFormId) noexcept
{
    const auto cIt = std::find_if(m_bodies.begin(), m_bodies.end(), [&](const Body& acBody) { return acBody.ActorId == aFormId; });
    if (cIt == m_bodies.end())
        return;
    std::erase_if(m_springs, [&](const Spring& acSpring) { return acSpring.ActorId == aFormId; });
    std::erase_if(m_pools, [&](Pool& aPool) {
        if (aPool.ActorId != aFormId)
            return false;
        Dry(aPool);
        return true;
    });
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    NiNode* pBody = pActor ? pActor->GetNiNode() : nullptr;
    for (auto& wound : cIt->Wounds)
    {
        if (NiNode* pParent = ParentOf(wound.object))
            Detach(pParent, wound.object);
        wound = nullptr;
    }
    for (uint8_t i = 0; pBody && i < GoreCut::kPartMax; ++i)
    {
        NiAVObject* pNode = cIt->Parts & GoreCut::Bit(i) ? Find(pBody, kParts[i].cpNode) : nullptr;
        if (!pNode || LocalOf(pNode).Scale > 0.5f)
            continue;
        LocalOf(pNode).Scale = 1.f;
        EachBelow(pNode, [](NiAVObject* apNode) { if (IsHook(apNode)) LocalOf(apNode).Scale = 1.f; });
        SetLayer(pNode, 8);
        Update(pNode);
    }
    if (pBody && !cIt->Hidden.empty())
        EachBelow(pBody, [&](NiAVObject* apNode) {
            if (std::find(cIt->Hidden.begin(), cIt->Hidden.end(), apNode) != cIt->Hidden.end())
                At<uint32_t>(apNode, kFlags) &= ~kHidden;
        });
    spdlog::info("Gore: {:X} is in one piece again", aFormId);
    m_bodies.erase(cIt);
}

void GorePieces::Clear() noexcept
{
    for (Piece& piece : m_pieces)
        Remove(piece);
    m_pieces.clear();
    m_springs.clear();
    while (!m_bodies.empty())
        Mend(m_bodies.back().ActorId);
    for (Pool& pool : m_pools)
        Dry(pool);
    m_pools.clear();
}

void GorePieces::Pour(uint32_t aFormId, uint8_t aPart) noexcept
{
    const auto cIt = std::find_if(m_pools.begin(), m_pools.end(), [&](const Pool& acPool) { return acPool.ActorId == aFormId; });
    if (cIt != m_pools.end())
    {
        cIt->Wide = std::max(cIt->Wide, kPoolWide[aPart]);
        return;
    }
    while (m_pools.size() >= kMostPools)
    {
        Dry(m_pools.front());
        m_pools.erase(m_pools.begin());
    }
    const auto cNow = Clock::now();
    m_pools.push_back({{}, aFormId, aPart, kPoolWide[aPart], cNow + 1s, cNow, Vec{0.f}});
}

void GorePieces::Splat(const Piece& acPiece, Clock::time_point aNow) noexcept
{
    NiNode* pWhere = ParentOf(acPiece.Root.object);
    Vec hit, normal;
    const Vec cFrom = acPiece.Points[0].At + Vec{0.f, 0.f, 8.f};
    if (!pWhere || !Hits(cFrom, cFrom - Vec{0.f, 0.f, 36.f}, hit, normal) || normal.z < 0.7f)
        return;
    NiAVObject* pModel = Model(kPool);
    if (!pModel)
        return;
    while (m_pools.size() >= kMostPools)
    {
        Dry(m_pools.front());
        m_pools.erase(m_pools.begin());
    }
    const float cWide = kPoolWide[acPiece.Part] * 0.45f, cTurn = static_cast<float>((acPiece.ActorId + acPiece.Part * 53u) % 360u) / 180.f * 3.14159265f;
    LocalOf(pModel) = OnParent(WorldOf(pWhere), {Frame(normal, {std::cos(cTurn), std::sin(cTurn), 0.f}), hit + normal * 0.6f, cWide * 0.12f});
    Attach(pWhere, pModel);
    Update(pModel);
    NiPointer<NiAVObject> held{};
    held = pModel;
    m_pools.push_back({{held}, acPiece.ActorId, acPiece.Part, cWide, aNow, aNow, Vec{0.f}});
}

void GorePieces::Dry(Pool& aPool) noexcept
{
    for (auto& model : aPool.Model)
    {
        if (model.object)
            if (NiNode* pParent = ParentOf(model.object))
                Detach(pParent, model.object);
        model = nullptr;
    }
    aPool.Model.clear();
}

void GorePieces::Spread(Clock::time_point aNow, const Vec& acPlayer) noexcept
{
    std::erase_if(m_pools, [&](Pool& aPool) {
        if (!aPool.Model.empty())
        {
            NiAVObject* pModel = aPool.Model.front().object;
            NiNode* pParent = ParentOf(pModel);
            const float cAge = std::chrono::duration<float>(aNow - aPool.Since).count();
            if (!pParent || cAge > kPoolStays || glm::distance(WorldOf(pModel).At, acPlayer) > 12000.f)
            {
                Dry(aPool);
                return true;
            }
            if (cAge < kSpreads + 0.5f) // runs out fast at first, then ever slower
            {
                const float cRest = 1.f - std::min(cAge / kSpreads, 1.f);
                LocalOf(pModel).Scale = aPool.Wide * (0.12f + 0.88f * (1.f - cRest * cRest)) / WorldOf(pParent).Scale;
                Update(pModel);
            }
            return false;
        }
        const bool cGivesUp = aNow - aPool.After > 25s;
        Actor* pActor = Cast<Actor>(TESForm::GetById(aPool.ActorId));
        NiNode* pBody = pActor ? pActor->GetNiNode() : nullptr;
        Vec where, out;
        if (!pBody || !CutOf(pBody, aPool.Part, where, out))
            return cGivesUp;
        // Only under a wound that has come to rest
        if (glm::distance(where, aPool.Lay) > 5.f)
        {
            aPool.Lay = where;
            aPool.Since = aNow;
            return cGivesUp;
        }
        if (aNow < aPool.After || aNow - aPool.Since < 600ms)
            return false;
        // Beside the stump, where nothing of the body is in the way. Whoever stands on their feet is too high up for one
        const Vec cFrom = where + Vec{out.x * 14.f, out.y * 14.f, 4.f};
        Vec hit, normal;
        NiNode* pWhere = ParentOf(pBody);
        if (!pWhere || !Hits(cFrom, cFrom - Vec{0.f, 0.f, 70.f}, hit, normal) || normal.z < 0.7f || hit.z > pActor->position.z + 45.f) // nor on the shoulders of whoever still stands
        {
            aPool.Since = aNow;
            return cGivesUp;
        }
        NiAVObject* pModel = Model(kPool);
        if (!pModel)
            return true;
        const float cTurn = static_cast<float>(aPool.ActorId % 360u) / 180.f * 3.14159265f;
        LocalOf(pModel) = OnParent(WorldOf(pWhere), {Frame(normal, {std::cos(cTurn), std::sin(cTurn), 0.f}), hit + normal * 0.7f, aPool.Wide * 0.12f});
        Attach(pWhere, pModel);
        Update(pModel);
        NiPointer<NiAVObject> held{};
        held = pModel;
        aPool.Model.push_back(held);
        aPool.Since = aNow;
        spdlog::info("Gore: blood runs out under {:X} at {:.0f} {:.0f} {:.0f}", aPool.ActorId, hit.x, hit.y, hit.z);
        return false;
    });
}

void GorePieces::Bleed() noexcept
{
    const auto cNow = Clock::now();
    for (Spring& spring : m_springs)
    {
        if (cNow < spring.Next)
            continue;
        Vec where, out;
        if (spring.ActorId)
        {
            Actor* pActor = Cast<Actor>(TESForm::GetById(spring.ActorId));
            NiNode* pBody = pActor ? pActor->GetNiNode() : nullptr;
            if (!pBody || !CutOf(pBody, spring.Part, where, out))
            {
                spring.Left = 0;
                continue;
            }
        }
        else
        {
            const auto cIt = std::find_if(m_pieces.begin(), m_pieces.end(), [&](const Piece& acPiece) { return acPiece.Root.object == spring.pPiece; });
            if (cIt == m_pieces.end())
            {
                spring.Left = 0;
                continue;
            }
            where = cIt->Points[0].At;
            out = Unit(cIt->Points[0].At - cIt->Points[1].At);
        }
        const float cSize = std::min(kParts[spring.Part].Wound / 6.f, 1.4f);
        Splash(kSpray, where, out, spring.ActorId ? cSize : cSize * 0.6f, 1.2f);
        // The heart beats on for a moment, each time weaker
        --spring.Left;
        spring.Next = cNow + std::chrono::milliseconds(200 + 500 / std::max(1, spring.Left));
    }
    std::erase_if(m_springs, [](const Spring& acSpring) { return acSpring.Left <= 0; });
}

void GorePieces::Draw() noexcept
{
    const auto cNow = Clock::now();
    const float cPassed = std::min(std::chrono::duration<float>(cNow - m_lastDraw).count(), 0.066f);
    m_lastDraw = cNow;
    if (m_pieces.empty() && m_bodies.empty() && m_pools.empty())
        return;

    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    void* pHavok = pPlayer ? HavokOf(pPlayer->parentCell) : nullptr;

    for (Body& body : m_bodies)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(body.ActorId));
        NiNode* pBody = pActor ? pActor->GetNiNode() : nullptr;
        if (!pBody || (cNow < body.NextLook && cNow > body.QuietAt && pBody == body.pRoot))
            continue;
        const bool cIsNew = pBody != body.pRoot, cIsTime = cNow >= body.NextLook;
        if (cIsTime)
            body.NextLook = cNow + kLookAgain;
        if (cIsNew)
        {
            spdlog::info("Gore: {:X} was built anew, taking the parts off again", body.ActorId);
            for (auto& wound : body.Wounds)
                wound = nullptr;
            body.Wounds.clear();
            body.Hidden.clear();
            body.pRoot = pBody;
        }
        for (uint8_t i = 0; i < GoreCut::kPartMax; ++i)
        {
            if (!(body.Parts & GoreCut::Bit(i)))
                continue;
            // Only where the cut went, what hangs on it goes along
            bool isInner = false;
            for (uint8_t j = 0; j < GoreCut::kPartMax; ++j)
                isInner |= j != i && (body.Parts & GoreCut::Bit(j)) && (GoreCut::kGoesAlong[j] & GoreCut::Bit(i));
            NiAVObject* pNode = isInner ? nullptr : Find(pBody, kParts[i].cpNode);
            if (!pNode)
                continue;
            if (cIsNew)
                Dress(body, pActor, i);
            if (LocalOf(pNode).Scale > kSmall * 2.f)
                Shrink(body, pActor, i), ++m_again;
            else if (cIsTime && cNow < body.QuietAt)
                SetLayer(pNode, kLayerNothing);
        }
    }

    if (!pHavok || UI::Get()->IsGamePaused())
        return;
    s_pHavok = pHavok;
    std::erase_if(m_pieces, [&](Piece& aPiece) {
        const Vec& cAt = aPiece.Points[0].At;
        const float cFar = glm::distance(cAt, Vec{pPlayer->position.x, pPlayer->position.y, pPlayer->position.z});
        const bool cIsOld = (aPiece.Sleeps && cNow - aPiece.StillSince > kLies && cFar > 900.f) || cNow - aPiece.Born > (cFar > 900.f ? kNoLongerThan : 2 * kNoLongerThan);
        // In another world, thrown out of the scene with its cell, fallen through the floor, or simply old
        const bool cIsGone = aPiece.pWorld != pHavok || !ParentOf(aPiece.Root.object) || !std::isfinite(cAt.x + cAt.y + cAt.z) || cAt.z < pPlayer->position.z - 8000.f || cFar > 12000.f;
        if (!cIsOld && !cIsGone)
            return false;
        Remove(aPiece);
        return true;
    });
    for (Piece& piece : m_pieces)
    {
        Kick(piece);
        if (piece.Sleeps)
            continue;
        const int cSteps = std::clamp(static_cast<int>(std::ceil(cPassed * 90.f)), 1, 6);
        for (int i = 0; i < cSteps && cPassed > 1e-4f; ++i)
            Step(piece, cPassed / static_cast<float>(cSteps));
        Pose(piece);
        float fastest = 0.f;
        bool touches = false;
        for (const Point& point : piece.Points)
        {
            fastest = std::max(fastest, glm::length(point.Speed));
            touches |= point.Touches;
        }
        if (fastest > 14.f + 8.f * piece.Rolled || !touches)
            piece.StillSince = cNow;
        else if (cNow - piece.StillSince > 700ms)
        {
            piece.Sleeps = true;
            if (Bleeds(piece.ActorId))
                Splat(piece, cNow);
        }
    }
    Bleed();
    Spread(cNow, {pPlayer->position.x, pPlayer->position.y, pPlayer->position.z});
}

void GorePieces::Report() const noexcept
{
    spdlog::info("Gore: {} bodies, {} pieces, {} springs, {} pools, shrunk again {} times", m_bodies.size(), m_pieces.size(), m_springs.size(), std::count_if(m_pools.begin(), m_pools.end(), [](const Pool& acPool) { return !acPool.Model.empty(); }), m_again);
    for (const Piece& piece : m_pieces)
        spdlog::info("Gore:   {} of {:X} at {:.0f} {:.0f} {:.0f}, {}", GoreCut::kNames[piece.Part], piece.ActorId, piece.Points[0].At.x, piece.Points[0].At.y, piece.Points[0].At.z, piece.Sleeps ? "lies still" : "moves");
}
