#include <TiltedOnlinePCH.h>

#include <Services/FirstPersonBody.h>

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

struct Names
{
    BSFixedString Head{"NPC Head [Head]"}, Neck{"NPC Neck [Neck]"}, LeftArm{"NPC L UpperArm [LUar]"}, RightArm{"NPC R UpperArm [RUar]"}, Magic{"NPC Head MagicNode [Hmag]"};
};

// From first-person-body.txt next to the program, read once a second: "off", or how far the body stands behind the eyes
// then how near to the eyes the picture starts, then how far under the eyes the head is
struct Wish
{
    bool IsOff{};
    float Back{14.f};
    float Near{5.f};
    float Under{12.f};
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
    const auto cNode = [&](const BSFixedString& acName) { return pBody->GetByName(const_cast<BSFixedString&>(acName)); };

    NiAVObject* pHead = nullptr;
    NiAVObject* pEyes = pCamera->TESCamera::cameraRoot.object;
    if (NiNode* pArms = pPlayer->GetNiNode(); pEyes && pArms != pBody)
        LiftGlow(pArms, pEyes, s_names.Magic);
    const Wish& wish = WishNow();
    SetLookWhileSitting(!wish.IsOff);
    bool isShown = !wish.IsOff && pEyes && !pPlayer->IsDead() && !pPlayer->actorState.IsKnockedDown() && !(pPlayer->race && pPlayer->race->formID == kWerewolf) && !pPlayer->IsVampireLord() && (pHead = cNode(s_names.Head));
    if (isShown)
    {
        // In a flip or a roll the head is nowhere near the eyes, and the body would be all over the picture
        const float cBelow = WorldOf(pEyes).At.z - WorldOf(pHead).At.z;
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
    const float cSize = cTall > 30.f ? std::clamp((WorldOf(pEyes).At.z - wish.Under - cGround.z) / cTall, 0.75f, 1.f) : 1.f;
    // And the head goes where the eyes are, less a step back
    const Vec cHead = cGround + (WorldOf(pHead).At - cGround) * cSize;
    const Vec cAhead{std::sin(pPlayer->rotation.z), std::cos(pPlayer->rotation.z), 0.f};
    const Vec cBy{WorldOf(pEyes).At.x - cAhead.x * wish.Back - cHead.x, WorldOf(pEyes).At.y - cAhead.y * wish.Back - cHead.y, 0.f};

    uint32_t bones = 0;
    const auto cMove = [&](Placed& aWorld)
    {
        aWorld.At = cGround + (aWorld.At - cGround) * cSize + cBy;
        aWorld.Scale *= cSize;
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
}
