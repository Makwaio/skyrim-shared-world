#include <TiltedOnlinePCH.h>

#include <Services/FirstPersonBody.h>
#include <Services/CombatMovesService.h>

#include <AI/AIProcess.h>
#include <Interface/UI.h>

#include <Camera/PlayerCamera.h>
#include <Forms/TESRace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>

// The game keeps the whole body for the third person and hides it in the first, where only two arms are drawn. Here it
// is shown in first person too: moved a bit back, so the eyes aren't inside the chest, and without the head when that
// would be seen. Only where things are in this picture is changed, the game works it out again for the next one, so
// nothing has to be put back and nobody else sees any of it.
namespace
{
using Vec = glm::vec3;

// 1.7.104: of every node
constexpr size_t kWorld = 0x7C, kFlags = 0xF4;
constexpr uint32_t kHidden = 1;
constexpr uint32_t kWerewolf = 0xCDD84; // the race
constexpr float kSmall = 0.001f; // nothing at all and the light on it goes wrong

struct Placed
{
    float Turn[9];
    Vec At;
    float Scale;
};
static_assert(sizeof(Placed) == 0x34);

Placed& WorldOf(NiAVObject* apNode) noexcept
{
    return *reinterpret_cast<Placed*>(reinterpret_cast<uint8_t*>(apNode) + kWorld);
}
uint32_t& FlagsOf(NiAVObject* apNode) noexcept
{
    return *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(apNode) + kFlags);
}
// The player's GetNiNode is the two arms while the eyes are used. The whole body is always here
NiNode* WholeBodyOf(TESObjectREFR* apRef) noexcept
{
    auto* pLoaded = static_cast<uint8_t*>(apRef->loadedState);
    return pLoaded ? *reinterpret_cast<NiNode**>(pLoaded + 0x68) : nullptr;
}
NiNode* AsNode(NiAVObject* apObject) noexcept
{
    using TAsNode = NiNode*(NiAVObject*);
    return (*reinterpret_cast<TAsNode***>(apObject))[3](apObject);
}

// Hands, fingers and some more are no nodes of their own: a BSFlattenedBoneTree keeps them in a list, and what is worn on
// them follows that list. Moved without it, an arm is pulled out from the body to where the hand was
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

const char* KindOf(NiAVObject* apObject) noexcept
{
    using TKind = const char* const*(NiAVObject*);
    const char* const* pKind = (*reinterpret_cast<TKind***>(apObject))[2](apObject);
    return pKind ? *pKind : nullptr;
}

// 1.7.104: of such a tree, how many bones at 0x128 and the list at 0x130
template <class TDo> void EachFlatBone(NiAVObject* apObject, const TDo& acDo) noexcept
{
    const char* pKind = KindOf(apObject);
    if (!pKind || std::strcmp(pKind, "BSFlattenedBoneTree") != 0)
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

// Does it to the part with that name, to all that hangs on it, and to the same bones in the lists
template <class TDo> void EachOf(NiAVObject* apBody, const BSFixedString& acName, const TDo& acDo) noexcept
{
    if (NiAVObject* pPart = static_cast<NiNode*>(apBody)->GetByName(const_cast<BSFixedString&>(acName)))
        EachBelow(pPart, [&](NiAVObject* apNode) { acDo(WorldOf(apNode)); });
    // The same text is the same address in the game
    const char* pName = *reinterpret_cast<const char* const*>(&acName);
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
                                           acDo(apBones[aAt].World);
                                           return;
                                       }
                               });
              });
}

// A part and all that hangs on it goes into one point: what is worn there is gone too
void Shrink(NiAVObject* apBody, const BSFixedString& acName) noexcept
{
    NiAVObject* pPart = static_cast<NiNode*>(apBody)->GetByName(const_cast<BSFixedString&>(acName));
    if (!pPart)
        return;
    const Vec cInto = WorldOf(pPart).At;
    EachOf(apBody, acName,
           [&](Placed& aWorld)
           {
               aWorld.At = cInto;
               aWorld.Scale = kSmall;
           });
}

// The game works out where everything is anew before each picture, but not always: a part it leaves alone still stands
// where this put it, and was then shrunk and moved a second and a third time, up into the eyes. So it is remembered, and
// what hasn't changed since is put back first
struct Kept
{
    Placed Was;
    Placed Made;
};

template <class TDo> void EachPlaced(NiAVObject* apBody, const TDo& acDo) noexcept
{
    EachBelow(apBody,
              [&](NiAVObject* apNode)
              {
                  acDo(WorldOf(apNode));
                  EachFlatBone(apNode, [&](FlatBone* apBones, uint32_t, uint32_t aAt) { acDo(apBones[aAt].World); });
              });
}

// In a jump the body does other things than the eyes: cloth and shoulders got into the whole picture. A step down a
// stair is in the air too, for a moment, and is no jump
bool IsInAir(PlayerCharacter* apPlayer) noexcept
{
    static std::chrono::steady_clock::time_point s_since{};
    static bool s_was = false;
    const auto* pController = apPlayer->currentProcess ? apPlayer->currentProcess->GetCharController() : nullptr;
    // 1.7.104: of the controller, at 0x200: 0 on the ground, 1 jumps, 2 falls
    const uint32_t cState = pController ? *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(pController) + 0x200) : 0;
    const bool cOff = cState == 1 || cState == 2;
    const auto cNow = std::chrono::steady_clock::now();
    if (cOff && !s_was)
        s_since = cNow;
    s_was = cOff;
    return cState == 1 || (cOff && cNow - s_since > std::chrono::milliseconds(200));
}

struct Names
{
    BSFixedString Head{"NPC Head [Head]"}, Neck{"NPC Neck [Neck]"}, LeftArm{"NPC L UpperArm [LUar]"}, RightArm{"NPC R UpperArm [RUar]"}, Magic{"NPC Head MagicNode [Hmag]"};
    BSFixedString Chest{"NPC Spine2 [Spn2]"}, TweenMenu{"TweenMenu"};
};

// From first-person-body.txt next to the program, read once a second: "off", or how far the body stands behind the eyes
// then how near to the eyes the picture starts (0: as the game has it), then how far under the eyes the head is. A nearer
// start than the game's leaves less depth for everything far: the sky and the effects flickered with 5
struct Wish
{
    bool IsOff{};
    float Back{19.f};
    float Near{0.f};
    float Under{12.f};
    float Lean{59.f}; // how far forward the feet go, seen from above; parts higher up go less far
};

const Wish& WishNow() noexcept
{
    static Wish s_wish;
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return s_wish;
    s_next = cNow + std::chrono::seconds(1);
    s_wish = {};
    std::ifstream file(std::filesystem::path(TiltedPhoques::GetPath()) / "first-person-body.txt");
    int numbers = 0;
    for (std::string word; file >> word;)
    {
        s_wish.IsOff |= word == "off";
        char* pEnd = nullptr;
        const float cNumber = std::strtof(word.c_str(), &pEnd);
        if (pEnd == word.c_str() || !(cNumber > -60.f && cNumber < 60.f))
            continue;
        if (numbers++ == 0)
            s_wish.Back = cNumber;
        else if (numbers == 2 && cNumber >= 1.f && cNumber <= 30.f)
            s_wish.Near = cNumber;
        else if (numbers == 3)
            s_wish.Under = cNumber;
        else if (numbers == 4)
            s_wish.Lean = cNumber;
    }
    return s_wish;
}

// The game starts the world's picture a bit away from the eyes, which cuts a hole into the own chest. While the body is
// shown it starts nearer, else as the game had it
void SetNear(TESCamera* apCamera, float aNear) noexcept // 0 puts it back
{
    static float* s_pChanged = nullptr;
    static float s_was = 0.f;
    NiNode* pRoot = apCamera->cameraRoot.object;
    NiAVObject* pEyes = pRoot && pRoot->children.length ? pRoot->children.data[0] : nullptr;
    // 1.7.104: of a camera, what it sees: left, right, top, bottom, near, far
    float* pNear = pEyes ? reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pEyes) + 0x160) : nullptr;
    if (!pNear || !(*pNear > 0.f && *pNear < 100.f))
        return;
    if (aNear <= 0.f)
    {
        if (s_pChanged == pNear)
            *pNear = s_was;
        s_pChanged = nullptr;
        return;
    }
    if (s_pChanged != pNear)
    {
        s_pChanged = pNear;
        s_was = *pNear;
        spdlog::info("Own body in first person: the picture started {} from the eyes", s_was);
    }
    *pNear = std::min(aNear, s_was);
}
// Skyrim stops the look down at 40 degrees while sitting, too early to see the own lap. Standing it lets go nearly
// straight down
void SetLookWhileSitting(bool aFar) noexcept
{
    POINTER_SKYRIMSE(float, s_setting, 371031); // fSittingMaxLookingDown, the number is at 8
    static float s_was = 0.f;
    float* pDegrees = s_setting.Get() + 2;
    if (s_was == 0.f)
    {
        if (!(*pDegrees > 1.f && *pDegrees < 90.f))
            return;
        s_was = *pDegrees;
    }
    *pDegrees = aFar ? std::max(s_was, 85.f) : s_was;
}

// The own shadow needs a head, the picture must not have one in it. It is behind the eyes and only gets into the picture
// when they look far down or, sitting, far round
bool IsHeadInSight(TESCamera* apCamera, const Vec& acHead) noexcept
{
    NiNode* pRoot = apCamera->cameraRoot.object;
    NiAVObject* pEyes = pRoot && pRoot->children.length ? pRoot->children.data[0] : nullptr;
    if (!pEyes)
        return true;
    const Placed& eyes = WorldOf(pEyes);
    const Vec cAhead{eyes.Turn[0], eyes.Turn[3], eyes.Turn[6]}; // a NiCamera looks along its first axis
    return glm::dot(cAhead, acHead - eyes.At) > 0.f;
}
// The glow of a power or shout hangs on a bone of the two arms' body that the game keeps above the eyes, out of sight. The
// one-handed movements by Kyrgyzguitarist hold it right in front of them: a bright ring in the middle of the picture
void LiftGlow(NiNode* apArms, NiAVObject* apEyes, const BSFixedString& acMagic) noexcept
{
    NiAVObject* pMagic = apArms ? apArms->GetByName(const_cast<BSFixedString&>(acMagic)) : nullptr;
    if (!pMagic)
        return;
    const Placed& eyes = WorldOf(apEyes); // turned like people are: second axis ahead, third up
    const Vec cUp{eyes.Turn[2], eyes.Turn[5], eyes.Turn[8]};
    const Vec cOff = WorldOf(pMagic).At - eyes.At;
    if (glm::dot(cOff, cUp) > 8.f)
        return;
    const Vec cBy = cUp * 11.f - cOff;
    EachOf(apArms, acMagic, [&](Placed& aWorld) { aWorld.At += cBy; });
}
} // namespace

void FirstPersonBody::Draw() noexcept
{
    static NiNode* s_pShown = nullptr; // the body this made visible

    auto* pPlayer = PlayerCharacter::Get();
    auto* pCamera = PlayerCamera::Get();
    NiNode* pBody = pPlayer ? WholeBodyOf(pPlayer) : nullptr;
    const TESCameraState* pState = pCamera ? pCamera->TESCamera::currentState : nullptr;
    if (!pBody || !pState || pState->id != TESCameraState::kFirstPerson)
    {
        s_pShown = nullptr; // the game shows or hides it as it likes
        if (pCamera)
            SetNear(pCamera, 0.f);
        return;
    }

    static const Names s_names; // made once, the game counts how often each is in use
    static std::unordered_map<Placed*, Kept> s_kept;
    EachPlaced(pBody,
               [&](Placed& aWorld)
               {
                   const auto it = s_kept.find(&aWorld);
                   if (it != s_kept.end() && std::memcmp(&aWorld, &it->second.Made, sizeof(Placed)) == 0)
                       aWorld = it->second.Was;
               });
    s_kept.clear();
    const auto cNode = [&](const BSFixedString& acName) { return pBody->GetByName(const_cast<BSFixedString&>(acName)); };

    NiAVObject* pHead = nullptr;
    NiNode* pRoot = pCamera->TESCamera::cameraRoot.object;
    NiAVObject* pEyes = pRoot;
    // The picture is taken from the lens, which the feel of a blow pushes and turns on top: a punch leans it forward and
    // down, and a body placed by the unmoved eyes then had its shoulders all over the picture
    NiAVObject* pLens = pRoot && pRoot->children.length && pRoot->children.data[0] ? pRoot->children.data[0] : pEyes;
    if (NiNode* pArms = pPlayer->GetNiNode(); pEyes && pArms != pBody)
        LiftGlow(pArms, pEyes, s_names.Magic);
    const Wish& wish = WishNow();
    SetLookWhileSitting(!wish.IsOff);
    bool isShown = !wish.IsOff && pEyes && !CombatMovesService::IsRooted() && !IsInAir(pPlayer) && !(UI::Get() && UI::Get()->GetMenuOpen(s_names.TweenMenu)) && !pPlayer->IsDead() && !pPlayer->actorState.IsKnockedDown() && !(pPlayer->race && pPlayer->race->formID == kWerewolf) && !pPlayer->IsVampireLord() && (pHead = cNode(s_names.Head));
    if (isShown)
    {
        // In a flip or a roll the head is nowhere near the eyes, and the body would be all over the picture
        const float cBelow = WorldOf(pLens).At.z - WorldOf(pHead).At.z;
        isShown = cBelow > -25.f && cBelow < 60.f;
    }
    if (!isShown)
    {
        if (s_pShown == pBody)
            FlagsOf(pBody) |= kHidden;
        s_pShown = nullptr;
        SetNear(pCamera, 0.f);
        return;
    }

    s_pShown = pBody;
    FlagsOf(pBody) &= ~kHidden;
    SetNear(pCamera, wish.Near);

    // The whole body carries its head higher than the eyes are, which would put them inside the chest. All of it gets a
    // little smaller from the ground up, so the feet stay where they are and nothing is pulled out of shape
    const Vec cGround = WorldOf(pBody).At;
    const float cTall = WorldOf(pHead).At.z - cGround.z;
    const float cSize = cTall > 30.f ? std::clamp((WorldOf(pLens).At.z - wish.Under - cGround.z) / cTall, 0.75f, 1.f) : 1.f;
    // And the head goes where the eyes are, less a step back: long enough that shoulders and collar are not right in front
    // of the eyes, where the picture would cut them open
    const float cBack = wish.Back;
    const Vec cHead = cGround + (WorldOf(pHead).At - cGround) * cSize;
    const Vec cAhead{std::sin(pPlayer->rotation.z), std::cos(pPlayer->rotation.z), 0.f};
    Vec cBy{WorldOf(pLens).At.x - cAhead.x * cBack - cHead.x, WorldOf(pLens).At.y - cAhead.y * cBack - cHead.y, 0.f};

    // Some movements hold the body higher or further forward than the eyes expect, and the shoulders would fill the
    // picture. Neck, shoulders and chest stay below the eyes and behind them, the body goes down and back as far as that takes
    float high = 0.f, forward = 0.f;
    for (const BSFixedString* pName : {&s_names.Neck, &s_names.LeftArm, &s_names.RightArm, &s_names.Chest})
    {
        NiAVObject* pPart = cNode(*pName);
        if (!pPart)
            continue;
        const Vec cAt = cGround + (WorldOf(pPart).At - cGround) * cSize + cBy - WorldOf(pLens).At;
        high = std::max(high, cAt.z + wish.Under + 5.f);
        forward = std::max(forward, glm::dot(cAt, cAhead) + cBack - 8.f);
    }
    cBy.z -= std::min(high, 60.f);
    const float cPush = std::min(forward, 40.f);

    EachPlaced(pBody, [&](Placed& aWorld) { s_kept[&aWorld].Was = aWorld; });

    // Feet right under a body that stands behind the eyes are never in the picture, not even with a kick. So the body
    // slants: nothing at the height of the head, all of it at the ground. Sneaking and sitting leave it straight
    const float cTop = cHead.z + cBy.z;
    const float cHigh = cHead.z - cGround.z;
    const float cStanding = std::clamp((cHigh - 80.f) / 25.f, 0.f, 1.f);
    const float cLean = wish.Lean * cStanding;
    uint32_t bones = 0;
    const auto cMove = [&](Placed& aWorld)
    {
        aWorld.At = cGround + (aWorld.At - cGround) * cSize + cBy;
        aWorld.Scale *= cSize;
        const float cDown = std::clamp((cTop - aWorld.At.z) / std::max(cHigh, 30.f), 0.f, 1.f);
        aWorld.At = aWorld.At + cAhead * (cLean * cDown - cPush * (1.f - cDown * cStanding));
    };
    EachBelow(pBody,
              [&](NiAVObject* apNode)
              {
                  cMove(WorldOf(apNode));
                  EachFlatBone(apNode,
                               [&](FlatBone* apBones, uint32_t, uint32_t aAt)
                               {
                                   cMove(apBones[aAt].World);
                                   ++bones;
                               });
              });
    static bool s_told = false;
    if (!s_told)
    {
        s_told = true;
        spdlog::info("Own body in first person: {} bones of a list move with it", bones);
    }

    if (IsHeadInSight(pCamera, WorldOf(pHead).At))
        Shrink(pBody, s_names.Neck); // with the head on it: closed lower down, there is no stump in the way
    // With something drawn the game's own two arms are there, two more would be in the way
    if (pPlayer->actorState.GetWeaponState() != 0)
    {
        Shrink(pBody, s_names.LeftArm);
        Shrink(pBody, s_names.RightArm);
    }
    EachPlaced(pBody, [&](Placed& aWorld) { s_kept[&aWorld].Made = aWorld; });
}
