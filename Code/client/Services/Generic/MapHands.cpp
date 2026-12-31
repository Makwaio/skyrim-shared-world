#include <TiltedOnlinePCH.h>

#include <Services/MapHands.h>
#include <Services/MapHandsPose.h>

#include <Services/BrawlService.h>
#include <Services/BrawlTools.h>
#include <Services/ShackleService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Messages/RequestDodge.h>

#include <Camera/PlayerCamera.h>
#include <Forms/TESRace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace
{
using Clock = std::chrono::steady_clock;
using namespace MapHandsPose;
using Way = RequestDodge::Way;

constexpr const char* kModels[2] = {"together\\maphands\\map.nif", "together\\maphands\\scroll.nif"};
constexpr float kSmall = 0.002f;     // nothing at all and the light on it goes wrong
constexpr float kAwayFaster = 1.7f;  // it is put away so many times as fast
constexpr auto kSayAgain = 3s;       // for whoever comes near in the meantime
constexpr auto kGivesUp = 9s;        // nothing heard of another player's paper for so long
constexpr uint32_t kWerewolf = 0xCDD84;
constexpr uint32_t kTakes = 0xC7A54, kUnfolds = 0xC7A55, kFolds = 0xC7A56; // a note's own sounds, Skyrim.esm

// 1.7.104: of every node
constexpr size_t kName = 0x10, kParent = 0x30, kLocal = 0x48, kWorld = 0x7C, kBound = 0xE4, kFlags = 0xF4, kSkin = 0x130;

template <class T> T& At(NiAVObject* apNode, size_t aWhere) noexcept
{
    return *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(apNode) + aWhere);
}
Placed& WorldOf(NiAVObject* apNode) noexcept
{
    return At<Placed>(apNode, kWorld);
}
NiNode* AsNode(NiAVObject* apObject) noexcept
{
    using TAsNode = NiNode*(NiAVObject*);
    return apObject ? (*reinterpret_cast<TAsNode***>(apObject))[3](apObject) : nullptr;
}
// The player's GetNiNode is the two arms while the eyes are used. The whole body is always here
NiNode* WholeBodyOf(TESObjectREFR* apRef) noexcept
{
    auto* pLoaded = static_cast<uint8_t*>(apRef->loadedState);
    return pLoaded ? *reinterpret_cast<NiNode**>(pLoaded + 0x68) : nullptr;
}

// Hands and fingers also stand in a list of bones, see FirstPersonBody.cpp
struct FlatBone
{
    Placed Local;
    Placed World;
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
const char* TextOf(const BSFixedString& acName) noexcept
{
    return *reinterpret_cast<const char* const*>(&acName); // the same text is the same address in the game
}

struct Kept
{
    Placed Was;
    Placed Made;
};

struct Holder
{
    uint32_t FormId{};
    bool IsMine{};
    Kind What{};
    float At{}, Clock_{};
    bool IsAway{};
    Clock::time_point Heard{}, NextSay{};
    NiNode* pBody{};
    NiAVObject* pModel{};
    std::vector<std::pair<Placed*, int>> Bones;
    std::unordered_map<Placed*, Kept> Bent;
};
std::vector<Holder> s_holders;

// This player's own: what waits for the paper to be open
struct
{
    enum What
    {
        kNothing,
        kMap,
        kTable
    } Waits{};
    bool IsHurried{}, IsOpen{}, WasSeen{}, IsReady{};
    Clock::time_point Since{}, OpenedAt{}, SeenAt{};
} s_mine;

std::atomic<bool> s_isMapAsked{false}, s_isMapOut{false}, s_passes{false};
std::atomic<bool> s_isHurried{false};
std::atomic<Clock::rep> s_askedAt{0};
bool s_hasNoModel[2]{};
float s_stopsAt = -1.f; // for pictures
bool s_says = false;

struct Wish
{
    bool IsOff{};
    float Speed{1.f};
};
const Wish& WishNow() noexcept
{
    static Wish s_wish;
    static Clock::time_point s_next{};
    const auto cNow = Clock::now();
    if (cNow < s_next)
        return s_wish;
    s_next = cNow + std::chrono::seconds(2);
    s_wish = {};
    std::ifstream file(std::filesystem::path(TiltedPhoques::GetPath()) / "map-hands.txt");
    if (std::string word; file >> word)
    {
        const float cNumber = std::strtof(word.c_str(), nullptr);
        s_wish.IsOff = word == "off";
        if (cNumber >= 0.2f && cNumber <= 10.f)
            s_wish.Speed = cNumber;
    }
    return s_wish;
}

bool IsOnMount(const Actor* apActor) noexcept
{
    using TIsOnMount = bool(const Actor*);
    POINTER_SKYRIMSE(TIsOnMount, s_isOnMount, 17965); // as in RiderService.cpp
    return s_isOnMount.Get()(apActor);
}

bool IsFirstPerson() noexcept
{
    const auto* pCamera = PlayerCamera::Get();
    return pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kFirstPerson;
}

// Null: both hands are free for it
const char* Hinders(Actor* apActor) noexcept
{
    const auto& state = apActor->actorState;
    NiNode* pBody = WholeBodyOf(apActor);
    if (!pBody)
        return "no body";
    if (apActor->IsDead() || state.IsBleedingOut() || state.IsKnockedDown())
        return "on the ground";
    if (state.GetWeaponState() != 0 || state.GetAttackState() != 0)
        return "something in the hands";
    if (state.IsSwimming())
        return "in the water";
    // A leader may sit at it, on a chair or a throne: 3 sits, everything else is on the way there or lies in a bed
    const uint32_t cSits = state.flags1 >> 14 & 0xF;
    if ((cSits && (cSits != 3 || apActor == PlayerCharacter::Get())) || IsOnMount(apActor))
        return "sits";
    if ((apActor->race && apActor->race->formID == kWerewolf) || apActor->IsVampireLord())
        return "a beast";
    if (ShackleService::IsBound(apActor->formID) || ShackleService::IsSeated(apActor))
        return "bound";
    if (BrawlService::IsHeld(apActor))
        return "held";
    if (apActor->IsInCombat())
        return "a fight";
    if (apActor == PlayerCharacter::Get())
    {
        if (BrawlService::IsBusy())
            return "busy";
        // Through one's own eyes there is only something to see while the own body is shown. Under the open map it isn't, but friends still see it
        if (!s_mine.IsOpen && IsFirstPerson() && (At<uint32_t>(pBody, kFlags) & 1))
            return "no body of one's own to see";
    }
    return nullptr;
}

// One of the game's sounds that only its descriptor is left of, as BrawlTools::Hear does it
void Hear(Actor* apActor, uint32_t aDescriptor) noexcept
{
    constexpr uint32_t kSome = 0x5CC66, kIts = 0x5CC65;
    struct Copy
    {
        alignas(16) uint8_t Bytes[0x80];
    };
    static std::unordered_map<uint32_t, Copy> s_copies;
    static size_t s_at = 0;
    TESForm *pSome = TESForm::GetById(kSome), *pWanted = TESForm::GetById(aDescriptor);
    const TESForm* pIts = TESForm::GetById(kIts);
    if (!pSome || !pIts || !pWanted || !apActor->GetNiNode())
        return;
    for (size_t at = 0x20; at <= 0x60 && !s_at; at += sizeof(void*))
        if (*reinterpret_cast<const TESForm* const*>(reinterpret_cast<const uint8_t*>(pSome) + at) == pIts)
            s_at = at;
    if (!s_at)
        return;
    auto [it, isNew] = s_copies.try_emplace(aDescriptor);
    if (isNew)
    {
        std::memcpy(it->second.Bytes, pSome, s_at + sizeof(void*));
        *reinterpret_cast<TESForm**>(it->second.Bytes + s_at) = pWanted;
    }
    BrawlTools::Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, reinterpret_cast<TESForm*>(it->second.Bytes), apActor);
}

void Say(uint8_t aWay) noexcept
{
    RequestDodge request{};
    request.Where = aWay;
    World::Get().GetRunner().Queue(
        [request]()
        {
            auto& transport = World::Get().GetTransport();
            if (transport.IsConnected())
                transport.Send(request);
        });
}

// ---- the model

NiAVObject* Model(const char* acpPath) noexcept // GorePieces.cpp
{
    struct Args
    {
        uint32_t Nothing{0};
        uint32_t Detail{3};
        bool Flags[4]{true, false, true, true};
    } args;
    using TDemand = uint32_t(const char*, NiPointer<NiNode>*, const Args*);
    POINTER_SKYRIMSE(TDemand, s_demand, 75782);
    using TClone = NiAVObject*(NiAVObject*);
    POINTER_SKYRIMSE(TClone, s_clone, 70187);
    NiPointer<NiNode> model{};
    const uint32_t cError = s_demand.Get()(acpPath, &model, &args);
    if (cError || !model.object)
    {
        spdlog::warn("Map in hand: no model {} ({})", acpPath, cError);
        return nullptr;
    }
    NiAVObject* pMine = s_clone.Get()(model.object);
    model = nullptr;
    return pMine;
}

int BoneOf(NiAVObject* apNode) noexcept
{
    const char* pName = apNode ? At<const char*>(apNode, kName) : nullptr;
    if (!pName || std::strncmp(pName, "TgMap", 5) != 0)
        return -1;
    pName += 5;
    if (!std::strncmp(pName, "Paper", 5))
        return std::clamp(std::atoi(pName + 5), 0, kPaper - 1);
    return !std::strcmp(pName, "RodTop") ? kRodTop : !std::strcmp(pName, "RodBottom") ? kRodBottom : !std::strcmp(pName, "Quill") ? kQuill : -1;
}

// 1.7.104: which bones a shape hangs on. Two lists of the same length, the nodes and where they are
void FindBones(Holder& aHolder) noexcept
{
    aHolder.Bones.clear();
    int shapes = 0, strangers = 0;
    EachBelow(aHolder.pModel,
              [&](NiAVObject* apNode)
              {
                  if (const int cBone = BoneOf(apNode); cBone >= 0 && AsNode(apNode))
                      aHolder.Bones.emplace_back(&WorldOf(apNode), cBone);
                  using TAsGeometry = NiAVObject*(NiAVObject*);
                  if (!(*reinterpret_cast<TAsGeometry***>(apNode))[7](apNode))
                      return;
                  auto* pSkin = At<uint8_t*>(apNode, kSkin);
                  auto* pData = pSkin ? *reinterpret_cast<uint8_t**>(pSkin + 0x10) : nullptr;
                  if (!pData)
                      return;
                  auto** pBones = *reinterpret_cast<NiAVObject***>(pSkin + 0x28);
                  auto** pPlaces = *reinterpret_cast<Placed***>(pSkin + 0x30);
                  const uint32_t cCount = *reinterpret_cast<uint32_t*>(pData + 0x58);
                  ++shapes;
                  for (uint32_t i = 0; pBones && pPlaces && cCount <= 256 && i < cCount; ++i)
                  {
                      const int cBone = BoneOf(pBones[i]);
                      if (cBone >= 0 && pPlaces[i] && pPlaces[i] != &WorldOf(pBones[i]))
                          aHolder.Bones.emplace_back(pPlaces[i], cBone);
                      NiAVObject* pUp = pBones[i];
                      for (int k = 0; pUp && pUp != aHolder.pModel && k < 4; ++k)
                          pUp = At<NiAVObject*>(pUp, kParent);
                      strangers += pUp != aHolder.pModel;
                  }
              });
    static int s_told = 0;
    if (s_told++ < 4)
        spdlog::info("Map in hand: {} shapes, {} places to keep, {} bones that hang elsewhere", shapes, aHolder.Bones.size(), strangers);
}

// What gets new things on a body lit by lamps and fires: the game says it to its scene after it has hung a weapon on
// somebody, and takes it back before. Without it the paper is black in every house
void TellLights(NiAVObject* apModel, bool aIsThere) noexcept
{
    using TTell = void(void*, NiAVObject*);
    POINTER_SKYRIMSE(void*, s_scenes, 390951); // the first of four is the world
    POINTER_SKYRIMSE(TTell, s_forget, 106336);
    POINTER_SKYRIMSE(TTell, s_add, 106330);
    void* pScene = *s_scenes.Get();
    if (!pScene)
        return;
    s_forget.Get()(pScene, apModel);
    if (aIsThere)
        s_add.Get()(pScene, apModel);
}

// The game leaves out what isn't in the picture, and asks where it was before the arms were bent
void SetBounds(NiAVObject* apObject, const Vec& acMiddle, float aFar) noexcept
{
    EachBelow(apObject,
              [&](NiAVObject* apNode)
              {
                  At<Vec>(apNode, kBound) = acMiddle;
                  At<float>(apNode, kBound + sizeof(Vec)) = aFar;
              });
}

bool HasModel(const Holder& acHolder) noexcept
{
    if (!acHolder.pModel || !acHolder.pBody)
        return false;
    for (uint16_t i = 0; i < acHolder.pBody->children.length; ++i)
        if (acHolder.pBody->children.data[i] == acHolder.pModel)
            return true;
    return false;
}

void TakeModelAway(Holder& aHolder, NiNode* apBody) noexcept
{
    if (apBody && apBody == aHolder.pBody && HasModel(aHolder))
    {
        TellLights(aHolder.pModel, false);
        using TDetach = void(NiNode*, NiAVObject*);
        (*reinterpret_cast<TDetach***>(apBody))[0x38](apBody, aHolder.pModel);
    }
    aHolder.pModel = nullptr; // with another body the old one is gone, and this with it
    aHolder.pBody = nullptr;
    aHolder.Bones.clear();
}

bool GiveModel(Holder& aHolder, NiNode* apBody) noexcept
{
    if (aHolder.pBody == apBody && HasModel(aHolder))
        return true;
    aHolder.pBody = nullptr;
    aHolder.Bones.clear();
    aHolder.pModel = Model(kModels[aHolder.What == Kind::kMap ? 0 : 1]);
    if (!aHolder.pModel)
        return false;
    using TAttach = void(NiNode*, NiAVObject*, bool);
    (*reinterpret_cast<TAttach***>(apBody))[0x35](apBody, aHolder.pModel, true);
    struct UpdateData
    {
        float Time{};
        uint32_t Flags{};
    } data;
    using TUpdate = void(NiAVObject*, UpdateData*);
    POINTER_SKYRIMSE(TUpdate, s_update, 70251);
    s_update.Get()(aHolder.pModel, &data);
    TellLights(aHolder.pModel, true);
    aHolder.pBody = apBody;
    FindBones(aHolder);
    return true;
}

// ---- the arms

struct ArmNames
{
    BSFixedString Of[kArmBones];
};
const ArmNames& NamesOf(bool aIsRight) noexcept
{
    static const auto s_make = [](const char* acpSide)
    {
        const std::string cSide(acpSide);
        const auto cName = [&](const std::string& acLong, const std::string& acShort) { return BSFixedString(("NPC " + cSide + " " + acLong + " [" + cSide + acShort + "]").c_str()); };
        auto* pNames = new ArmNames{};
        pNames->Of[kUpper] = cName("UpperArm", "Uar");
        pNames->Of[kFore] = cName("Forearm", "Lar");
        pNames->Of[kHand] = cName("Hand", "Hnd");
        pNames->Of[kTwistHand] = cName("ForearmTwist1", "Lt1");
        pNames->Of[kTwistElbow] = cName("ForearmTwist2", "Lt2");
        for (int i = 0; i < 3; ++i)
            pNames->Of[kThumb0 + i] = cName("Finger0" + std::to_string(i), "F0" + std::to_string(i));
        for (int finger = 0; finger < 4; ++finger)
            for (int i = 0; i < 3; ++i)
                pNames->Of[kFinger + finger * 3 + i] = cName("Finger" + std::to_string(finger + 1) + std::to_string(i), "F" + std::to_string(finger + 1) + std::to_string(i));
        return pNames;
    };
    static const ArmNames *s_pRight = s_make("R"), *s_pLeft = s_make("L"); // for good, the game counts how often each is in use
    return aIsRight ? *s_pRight : *s_pLeft;
}

// What hangs together on one body, for one picture
struct Body
{
    explicit Body(Holder& aHolder, NiNode* apRoot) noexcept
        : TheHolder(aHolder)
        , pRoot(apRoot)
    {
        EachBelow(pRoot, [&](NiAVObject* apNode) { EachFlatBone(apNode, [&](FlatBone* apBones, uint32_t aCount, uint32_t aAt) { if (!aAt) Lists.emplace_back(apBones, aCount); }); });
    }

    Placed* Find(const BSFixedString& acName) const noexcept
    {
        if (NiAVObject* pNode = pRoot->GetByName(const_cast<BSFixedString&>(acName)))
            return &WorldOf(pNode);
        for (const auto& [pBones, cCount] : Lists)
            for (uint32_t i = 0; i < cCount; ++i)
                if (pBones[i].pName == TextOf(acName))
                    return &pBones[i].World;
        return nullptr;
    }
    // With all that hangs on it
    template <class TDo> void EachWith(const BSFixedString& acName, const TDo& acDo) noexcept
    {
        const auto cDo = [&](Placed& aWorld)
        {
            TheHolder.Bent.try_emplace(&aWorld, Kept{aWorld, {}});
            acDo(aWorld);
        };
        if (NiAVObject* pPart = pRoot->GetByName(const_cast<BSFixedString&>(acName)))
            EachBelow(pPart, [&](NiAVObject* apNode) { cDo(WorldOf(apNode)); });
        const char* pName = TextOf(acName);
        for (const auto& [pBones, cCount] : Lists)
            for (uint32_t i = 0; i < cCount; ++i)
                for (int k = static_cast<int>(i), deep = 0; k >= 0 && k < static_cast<int>(cCount) && deep < 64; k = pBones[k].Parent, ++deep)
                    if (pBones[k].pName == pName)
                    {
                        cDo(pBones[i].World);
                        break;
                    }
    }

    void TurnAll(const BSFixedString& acName, const Turn& acTurn, const Vec acAbout) noexcept
    {
        EachWith(acName, [&](Placed& aWorld) { aWorld.World = acTurn * aWorld.World; aWorld.At = acAbout + acTurn * (aWorld.At - acAbout); });
    }
    void ShiftAll(const BSFixedString& acName, const Vec acBy) noexcept
    {
        EachWith(acName, [&](Placed& aWorld) { aWorld.At += acBy; });
    }

    // FirstPersonBody slants the body, feet forward, and a hand that hung at the side is stretched by that. How each part is
    // turned stays right, so all that hangs on this one is put back to where its own place on the part above says
    // Without aDoes it only tells how far off that is
    float Straighten(const BSFixedString& acName, bool aDoes) noexcept
    {
        float off = 0.f;
        const auto cHang = [&](Placed& aWorld, const Placed& acAbove, const Placed& acLocal)
        {
            const Vec cAt = acAbove.At + acAbove.World * (acLocal.At * acAbove.Scale);
            off = std::max(off, glm::distance(cAt, aWorld.At));
            if (!aDoes)
                return;
            TheHolder.Bent.try_emplace(&aWorld, Kept{aWorld, {}});
            aWorld.At = cAt;
        };
        const auto cDown = [&](const auto& acSelf, NiAVObject* apNode) -> void
        {
            NiNode* pNode = AsNode(apNode);
            for (uint16_t i = 0; pNode && i < pNode->children.length; ++i)
                if (NiAVObject* pChild = pNode->children.data[i])
                {
                    cHang(WorldOf(pChild), WorldOf(apNode), At<Placed>(pChild, kLocal));
                    acSelf(acSelf, pChild);
                }
        };
        if (NiAVObject* pPart = pRoot->GetByName(const_cast<BSFixedString&>(acName)))
            cDown(cDown, pPart);
        const char* pName = TextOf(acName);
        for (const auto& [pBones, cCount] : Lists)
        {
            std::vector<bool> isIn(cCount);
            for (uint32_t i = 0; i < cCount; ++i) // whatever hangs on something comes after it
            {
                const int cAbove = pBones[i].Parent;
                isIn[i] = pBones[i].pName == pName;
                if (isIn[i] || cAbove < 0 || cAbove >= static_cast<int>(i) || !isIn[cAbove])
                    continue;
                isIn[i] = true;
                cHang(pBones[i].World, pBones[cAbove].World, pBones[i].Local);
            }
        }
        return off;
    }

    Holder& TheHolder;
    NiNode* pRoot;
    std::vector<std::pair<FlatBone*, uint32_t>> Lists;
};

struct Rig
{
    Body& TheBody;
    const ArmNames& Names;
    Placed* Get(int aBone) const noexcept { return TheBody.Find(Names.Of[aBone]); }
    void TurnAll(int aBone, const Turn& acTurn, const Vec& acAbout) const noexcept { TheBody.TurnAll(Names.Of[aBone], acTurn, acAbout); }
    void ShiftAll(int aBone, const Vec& acBy) const noexcept { if (acBy != Vec{}) TheBody.ShiftAll(Names.Of[aBone], acBy); }
};

// ---- one who holds something

Holder* MineOf() noexcept
{
    const auto cIt = std::find_if(s_holders.begin(), s_holders.end(), [](const Holder& acHolder) { return acHolder.IsMine; });
    return cIt == s_holders.end() ? nullptr : &*cIt;
}

Holder& Begin(Actor* apActor, Kind aWhat, bool aIsMine) noexcept
{
    auto it = std::find_if(s_holders.begin(), s_holders.end(), [&](const Holder& acHolder) { return acHolder.FormId == apActor->formID; });
    if (it == s_holders.end())
    {
        s_holders.emplace_back();
        it = s_holders.end() - 1;
        it->FormId = apActor->formID;
    }
    else if (it->What != aWhat)
    {
        TakeModelAway(*it, WholeBodyOf(apActor));
        it->At = 0.f;
    }
    it->IsMine = aIsMine;
    it->What = aWhat;
    it->IsAway = false;
    it->Heard = Clock::now();
    it->NextSay = {};
    return *it;
}

void PutAway(Holder& aHolder) noexcept
{
    if (std::exchange(aHolder.IsAway, true))
        return;
    if (aHolder.IsMine)
        Say(Way::kPutAway);
    if (Actor* pActor = Cast<Actor>(TESForm::GetById(aHolder.FormId)); pActor && aHolder.pModel)
        Hear(pActor, kFolds);
}

void OpenTheMap() noexcept
{
    using TAddMessage = void(void*, const BSFixedString*, uint32_t, void*);
    POINTER_SKYRIMSE(TAddMessage, s_addMessage, 13631);
    POINTER_SKYRIMSE(void*, s_queue, 400445);
    static const BSFixedString s_map("MapMenu");
    if (!*s_queue.Get())
        return;
    s_passes = true;
    s_addMessage.Get()(*s_queue.Get(), &s_map, 1, nullptr);
    s_passes = false;
}

void TickMine(Clock::time_point aNow) noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    static const BSFixedString s_map("MapMenu");
    if (s_isMapAsked.exchange(false) && pPlayer)
    {
        Begin(pPlayer, Kind::kMap, true);
        s_mine = {};
        s_mine.Waits = s_mine.kMap;
        s_mine.Since = aNow;
    }
    Holder* pMine = MineOf();
    if (s_mine.Waits == s_mine.kNothing)
        return;
    const char* pWhy = pPlayer ? Hinders(pPlayer) : "nobody";
    if (!s_mine.IsOpen)
    {
        const bool cIsMap = s_mine.Waits == s_mine.kMap;
        const bool cIsDone = pMine && pMine->At >= kTimes[cIsMap ? 0 : 1].Ready;
        const bool cIsLate = aNow - s_mine.Since > 4s;
        if (!cIsDone && !pWhy && !cIsLate && pMine && !s_isHurried.exchange(false) && !s_mine.IsHurried)
            return;
        if (!s_mine.IsReady)
            spdlog::info("Map in hand: {} after {:.2f} s{}{}", cIsMap ? "the map opens" : "the War Table opens", std::chrono::duration<float>(aNow - s_mine.Since).count(), cIsDone ? "" : ", early: ", cIsDone ? "" : pWhy ? pWhy : "asked again");
        s_mine.IsReady = true;
        if (cIsMap)
        {
            OpenTheMap();
            s_mine.IsOpen = true;
            s_mine.OpenedAt = aNow;
        }
        else if (aNow - s_mine.Since > 6s) // nobody came for it
        {
            s_mine = {};
            if (pMine)
                PutAway(*pMine);
        }
        return;
    }
    bool isOver = !pMine;
    if (s_mine.Waits == s_mine.kMap)
    {
        const auto* pUi = UI::Get();
        const bool cIsUp = pUi && pUi->GetMenuOpen(s_map);
        s_mine.WasSeen |= cIsUp;
        if (cIsUp)
            s_mine.SeenAt = aNow;
        isOver |= !cIsUp && (s_mine.WasSeen ? aNow - s_mine.SeenAt > 350ms : aNow - s_mine.OpenedAt > 2s); // the picture comes back from black first
    }
    if (isOver)
    {
        s_mine = {};
        s_isMapOut = false;
        if (pMine)
            PutAway(*pMine);
    }
}

void Show(Holder& aHolder, Actor* apActor, NiNode* apBody, float aDelta) noexcept
{
    const Times& times = kTimes[aHolder.What == Kind::kMap ? 0 : 1];
    const float cWas = aHolder.At, cSpeed = aHolder.IsMine ? WishNow().Speed : 1.f;
    aHolder.At = std::clamp(aHolder.At + (aHolder.IsAway ? -aDelta * kAwayFaster : aDelta) * cSpeed, 0.f, times.Ready);
    if (s_stopsAt >= 0.f && !aHolder.IsAway)
        aHolder.At = std::min(aHolder.At, s_stopsAt);
    aHolder.Clock_ += aDelta;
    if (!aHolder.IsAway)
    {
        if (cWas < times.Belt && aHolder.At >= times.Belt)
            Hear(apActor, kTakes);
        if (cWas < times.Front && aHolder.At >= times.Front)
            Hear(apActor, kUnfolds);
    }

    const bool cIsFirst = apActor == PlayerCharacter::Get() && IsFirstPerson();
    Body body(aHolder, apBody);
    const Rig cRight{body, NamesOf(true)}, cLeft{body, NamesOf(false)};
    const Placed *pRight = cRight.Get(kUpper), *pLeft = cLeft.Get(kUpper);
    if (!pRight || !pLeft)
        return;
    Stance stance;
    if (cIsFirst)
    {
        // In front of the eyes, a little up and down with them. The body has been put there already (FirstPersonBody)
        NiNode* pRoot = PlayerCamera::Get()->TESCamera::cameraRoot.object;
        NiAVObject* pLens = pRoot && pRoot->children.length ? pRoot->children.data[0] : nullptr;
        if (!pLens || (At<uint32_t>(apBody, kFlags) & 1))
            return;
        const Vec cLooks = WorldOf(pLens).World.Axis(0); // a camera looks along its first axis
        const float cYaw = std::atan2(cLooks.x, cLooks.y), cPitch = std::clamp(std::asin(std::clamp(cLooks.z, -1.f, 1.f)), -0.9f, 0.15f);
        stance.At = WorldOf(pLens).At;
        stance.World = Turn::Of({std::cos(cYaw), -std::sin(cYaw), 0.f}, {std::sin(cYaw), std::cos(cYaw), 0.f}, {0.f, 0.f, 1.f}) * About({1.f, 0.f, 0.f}, cPitch);
        stance.IsFirst = true;
        stance.Size = 1.1f;
    }
    else
    {
        stance.At = (pRight->At + pLeft->At) * 0.5f;
        stance.World = WorldOf(apBody).World;
        stance.Size = pRight->Scale > 0.3f && pRight->Scale < 3.f ? pRight->Scale : 1.f;
    }

    static int s_said = 0;
    const float cOff = std::max(body.Straighten(NamesOf(true).Of[kUpper], cIsFirst), body.Straighten(NamesOf(false).Of[kUpper], cIsFirst));
    if (s_said < 1 || s_says)
    {
        ++s_said;
        spdlog::info("Map in hand: arms were {:.2f} off, {} lists of bones", cOff, body.Lists.size());
    }

    Pose pose;
    Make(aHolder.What, stance, aHolder.At, aHolder.Clock_, pose);
    if (!cIsFirst && pose.Looks > 0.f)
    {
        static const BSFixedString s_neck("NPC Neck [Neck]"), s_head("NPC Head [Head]");
        const Vec cSide = stance.World.Axis(0);
        const float cDown = aHolder.What == Kind::kMap ? 0.7f : 1.f;
        if (const Placed* pNeck = body.Find(s_neck))
            body.TurnAll(s_neck, About(cSide, -0.2f * pose.Looks * cDown), pNeck->At);
        if (const Placed* pHead = body.Find(s_head))
            body.TurnAll(s_head, About(cSide, -0.3f * pose.Looks * cDown), pHead->At);
    }
    // What is nearer than 15 isn't drawn, so the arms come forward or they'd be cut off at the wrist
    const Vec cForward = cIsFirst ? stance.World * Vec{0.f, 16.f, -4.f} : Vec{};
    BendArm(cRight, true, pose.Right, cForward);
    BendArm(cLeft, false, pose.Left, cForward);
    for (auto& [pWhere, kept] : aHolder.Bent)
        kept.Made = *pWhere;
    if (cIsFirst)
        SetBounds(apBody, stance.At + stance.World.Axis(1) * 20.f, 80.f);

    if (!pose.HasPaper)
    {
        if (aHolder.pModel)
            TakeModelAway(aHolder, apBody);
        return;
    }
    if (!GiveModel(aHolder, apBody))
    {
        s_hasNoModel[aHolder.What == Kind::kMap ? 0 : 1] = true;
        aHolder.IsAway = true;
        return;
    }
    if (std::exchange(s_says, false))
    {
        const Placed& pen = pose.Bones[kQuill];
        const Vec cAt = stance.World.Back() * (pen.At - stance.At), cUp = stance.World.Back() * pen.World.Axis(2), cHand = stance.World.Back() * (cRight.Get(kHand)->At - stance.At);
        spdlog::info("Map in hand: pen at {:.1f} {:.1f} {:.1f} goes {:.2f} {:.2f} {:.2f}, hand at {:.1f} {:.1f} {:.1f}, size {:.2f}", cAt.x, cAt.y, cAt.z, cUp.x, cUp.y, cUp.z, cHand.x, cHand.y, cHand.z, stance.Size);
    }
    if (!pose.HasPen)
        pose.Bones[kQuill].Scale = kSmall;
    for (const auto& [pWhere, cBone] : aHolder.Bones)
        *pWhere = pose.Bones[cBone];
    if (!cIsFirst)
        SetBounds(aHolder.pModel, pose.Bones[kPaper / 2].At, 40.f);
    else
        SetBounds(aHolder.pModel, stance.At + stance.World.Axis(1) * 20.f, 80.f);
}
} // namespace

bool MapHands::HoldMapBack() noexcept
{
    if (s_passes || SharedCharacter::IsLoadingScreenUp())
        return false;
    const auto cNow = Clock::now();
    if (s_isMapOut)
    {
        // Pressed again, somebody is in a hurry
        if (s_mine.Waits == s_mine.kMap && !s_mine.IsOpen)
        {
            if (cNow.time_since_epoch().count() - s_askedAt.load() > std::chrono::duration_cast<Clock::duration>(200ms).count())
                s_isHurried = true;
            return true;
        }
        if (s_isMapAsked)
            return true;
        s_isMapOut = false;
    }
    auto* pPlayer = PlayerCharacter::Get();
    const auto* pUi = UI::Get();
    static const BSFixedString s_menus[] = {"MapMenu", "TweenMenu", "Journal Menu", "InventoryMenu", "MagicMenu", "Loading Menu", "Main Menu", "RaceSex Menu", "Book Menu", "Console"};
    if (!pPlayer || !pUi || WishNow().IsOff || s_hasNoModel[0] || s_mine.Waits != s_mine.kNothing || Hinders(pPlayer) || std::any_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acMenu) { return pUi->GetMenuOpen(acMenu); }))
        return false;
    s_askedAt = cNow.time_since_epoch().count();
    s_isHurried = false;
    s_isMapOut = true;
    s_isMapAsked = true;
    return true;
}

bool MapHands::TakeOutTable() noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    if (s_mine.Waits == s_mine.kTable && !s_mine.IsOpen)
    {
        if (cNow - s_mine.Since > 200ms)
            s_mine.IsHurried = true;
        return true;
    }
    if (!pPlayer || WishNow().IsOff || s_hasNoModel[1] || s_mine.Waits != s_mine.kNothing || s_isMapAsked || Hinders(pPlayer))
        return false;
    Begin(pPlayer, Kind::kScroll, true);
    s_mine = {};
    s_isHurried = false;
    s_mine.Waits = s_mine.kTable;
    s_mine.Since = cNow;
    return true;
}

bool MapHands::IsTableReady() noexcept
{
    return s_mine.Waits == s_mine.kTable && s_mine.IsReady && !s_mine.IsOpen;
}

void MapHands::OnTableOpen() noexcept
{
    if (s_mine.Waits == s_mine.kTable)
        s_mine.IsOpen = true;
}

void MapHands::OnTableClosed() noexcept
{
    if (s_mine.Waits != s_mine.kTable)
        return;
    s_mine = {};
    if (Holder* pMine = MineOf())
        PutAway(*pMine);
}

void MapHands::Before() noexcept
{
    for (Holder& holder : s_holders)
    {
        if (holder.Bent.empty())
            continue;
        Actor* pActor = Cast<Actor>(TESForm::GetById(holder.FormId));
        if (NiNode* pBody = pActor ? WholeBodyOf(pActor) : nullptr)
        {
            const auto cBack = [&](Placed& aWorld)
            {
                const auto it = holder.Bent.find(&aWorld);
                if (it != holder.Bent.end() && std::memcmp(&aWorld, &it->second.Made, sizeof(Placed)) == 0)
                    aWorld = it->second.Was;
            };
            EachBelow(pBody,
                      [&](NiAVObject* apNode)
                      {
                          cBack(WorldOf(apNode));
                          EachFlatBone(apNode, [&](FlatBone* apBones, uint32_t, uint32_t aAt) { cBack(apBones[aAt].World); });
                      });
        }
        holder.Bent.clear();
    }
}

void MapHands::Draw() noexcept
{
    static Clock::time_point s_before{};
    const auto cNow = Clock::now();
    const float cDelta = std::clamp(std::chrono::duration<float>(cNow - s_before).count(), 0.f, 0.1f);
    s_before = cNow;
    if (!s_isMapAsked && s_holders.empty() && s_mine.Waits == s_mine.kNothing)
        return;
    const bool cIsLoading = SharedCharacter::IsLoadingScreenUp();
    TickMine(cNow);
    for (Holder& holder : s_holders)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(holder.FormId));
        NiNode* pBody = pActor && !cIsLoading ? WholeBodyOf(pActor) : nullptr;
        if (!pBody)
        {
            holder.IsAway = true;
            holder.At = 0.f;
            holder.pModel = nullptr;
            holder.pBody = nullptr;
            continue;
        }
        if (!holder.IsAway)
        {
            if (Hinders(pActor) || (!holder.IsMine && cNow - holder.Heard > kGivesUp))
                PutAway(holder);
            else if (holder.IsMine && cNow >= holder.NextSay)
            {
                holder.NextSay = cNow + kSayAgain;
                Say(holder.What == Kind::kMap ? Way::kMapOut : Way::kScrollOut);
            }
        }
        Show(holder, pActor, pBody, cDelta);
        if (holder.IsAway && holder.At <= 0.f)
            TakeModelAway(holder, pBody);
    }
    std::erase_if(s_holders, [](const Holder& acHolder) { return acHolder.IsAway && acHolder.At <= 0.f; });
}

bool MapHands::OnOther(Actor* apActor, uint8_t aWay) noexcept
{
    if (aWay != Way::kMapOut && aWay != Way::kScrollOut && aWay != Way::kPutAway)
        return false;
    if (!apActor || apActor == PlayerCharacter::Get())
        return true;
    if (aWay == Way::kPutAway)
    {
        for (Holder& holder : s_holders)
            if (holder.FormId == apActor->formID)
                PutAway(holder);
    }
    else if (!s_hasNoModel[aWay == Way::kMapOut ? 0 : 1] && !Hinders(apActor))
    {
        const auto cCount = s_holders.size();
        Begin(apActor, aWay == Way::kMapOut ? Kind::kMap : Kind::kScroll, false);
        if (s_holders.size() != cCount)
            spdlog::info("Map in hand: {:X} takes out a {}", apActor->formID, aWay == Way::kMapOut ? "map" : "scroll");
    }
    return true;
}

// @maphands show map|table, away, stop <seconds> (-1: on), say
void MapHands::Test(const std::string& acWhat) noexcept
{
    std::istringstream words(acWhat);
    std::string what, name;
    words >> what >> name;
    auto* pPlayer = PlayerCharacter::Get();
    std::string whose;
    words >> whose; // a form's number: somebody else
    Actor* pOther = whose.empty() ? nullptr : Cast<Actor>(TESForm::GetById(static_cast<uint32_t>(std::strtoul(whose.c_str(), nullptr, 16))));
    if (what == "show" && pOther)
    {
        const char* pHow = Hinders(pOther);
        spdlog::info("Map in hand: {} takes it: {}", whose, pHow ? pHow : "yes");
        OnOther(pOther, name == "map" ? Way::kMapOut : Way::kScrollOut);
    }
    else if (what == "show" && pPlayer)
        Begin(pPlayer, name == "map" ? Kind::kMap : Kind::kScroll, true);
    else if (what == "away")
    {
        s_mine = {};
        s_isMapOut = false;
        for (Holder& holder : s_holders)
            PutAway(holder);
    }
    else if (what == "stop")
        s_stopsAt = std::strtof(name.c_str(), nullptr);
    s_says = true;
    const char* pWhy = pPlayer ? Hinders(pPlayer) : "nobody";
    spdlog::info("Map in hand: {} hold something, waits {}, open {}, own hands: {}", s_holders.size(), static_cast<int>(s_mine.Waits), s_mine.IsOpen, pWhy ? pWhy : "free");
    for (const Holder& holder : s_holders)
        spdlog::info("Map in hand: {:X} {} at {:.2f}{}, {} places", holder.FormId, holder.What == Kind::kMap ? "map" : "scroll", holder.At, holder.IsAway ? " going away" : "", holder.Bones.size());
}
