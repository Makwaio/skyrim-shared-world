#include <TiltedOnlinePCH.h>

#include <Services/ClawDraw.h>

#include <Camera/PlayerCamera.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

// Skyrim has no movement for taking out what one puts one's hands into. While claws are drawn or put away, both arms reach
// back to where they are carried and come forward again. Only the picture is changed: the game works everybody out again for
// the next one, so nothing has to be put back. Every game does this for those it sees, nothing is sent
namespace
{
using Vec = glm::vec3;
using Clock = std::chrono::steady_clock;

// What is in the plugin
constexpr const char* kPlugin = "TogetherRelics.esp";
constexpr uint32_t kClaw = 0x818;

// 1.7.104: of every node
constexpr size_t kWorld = 0x7C;

struct Placed
{
    float Turn[9];
    Vec At;
    float Scale;
};
static_assert(sizeof(Placed) == 0x34);

// Hands, fingers and some more are no nodes of their own: a BSFlattenedBoneTree keeps them in a list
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

Placed& WorldOf(NiAVObject* apNode) noexcept
{
    return *reinterpret_cast<Placed*>(reinterpret_cast<uint8_t*>(apNode) + kWorld);
}

NiNode* AsNode(NiAVObject* apObject) noexcept
{
    using TAsNode = NiNode*(NiAVObject*);
    return (*reinterpret_cast<TAsNode***>(apObject))[3](apObject);
}

const char* KindOf(NiAVObject* apObject) noexcept
{
    using TKind = const char* const*(NiAVObject*);
    const char* const* pKind = (*reinterpret_cast<TKind***>(apObject))[2](apObject);
    return pKind ? *pKind : nullptr;
}

template <class TDo> void EachBelow(NiAVObject* apObject, const TDo& acDo, int aDeep = 0) noexcept
{
    acDo(apObject);
    NiNode* pNode = aDeep < 40 ? AsNode(apObject) : nullptr;
    for (uint16_t i = 0; pNode && i < pNode->children.length; ++i)
        if (NiAVObject* pChild = pNode->children.data[i])
            EachBelow(pChild, acDo, aDeep + 1);
}

// 1.7.104: of such a tree, how many bones at 0x128 and the list at 0x130
template <class TDo> void EachFlatBone(NiAVObject* apBody, const TDo& acDo) noexcept
{
    EachBelow(apBody,
              [&](NiAVObject* apNode)
              {
                  const char* pKind = KindOf(apNode);
                  if (!pKind || std::strcmp(pKind, "BSFlattenedBoneTree") != 0)
                      return;
                  auto* pTree = reinterpret_cast<uint8_t*>(apNode);
                  const uint32_t cCount = *reinterpret_cast<uint32_t*>(pTree + 0x128);
                  FlatBone* pBones = *reinterpret_cast<FlatBone**>(pTree + 0x130);
                  for (uint32_t i = 0; pBones && cCount < 2000 && i < cCount; ++i)
                      acDo(pBones, cCount, i);
              });
}

NiAVObject* NodeOf(NiAVObject* apBody, const BSFixedString& acName) noexcept
{
    return static_cast<NiNode*>(apBody)->GetByName(const_cast<BSFixedString&>(acName));
}

// Where a bone is, whether it is a node or only in a list
const Placed* BoneOf(NiAVObject* apBody, const BSFixedString& acName) noexcept
{
    // The same text is the same address in the game
    const char* pName = *reinterpret_cast<const char* const*>(&acName);
    const Placed* pFound = nullptr;
    EachFlatBone(apBody,
                 [&](FlatBone* apBones, uint32_t, uint32_t aAt)
                 {
                     if (!pFound && apBones[aAt].pName == pName)
                         pFound = &apBones[aAt].World;
                 });
    if (pFound)
        return pFound;
    NiAVObject* pNode = NodeOf(apBody, acName);
    return pNode ? &WorldOf(pNode) : nullptr;
}

// Every place that hangs on a bone, each once: nodes below it, bones below it in the lists, and the weapon node in that hand
void Gather(NiAVObject* apBody, const BSFixedString& acBone, const BSFixedString& acHeld, std::vector<Placed*>& aOut) noexcept
{
    aOut.clear();
    const auto cAll = [&](NiAVObject* apFrom) { EachBelow(apFrom, [&](NiAVObject* apNode) { aOut.push_back(&WorldOf(apNode)); }); };
    if (NiAVObject* pPart = NodeOf(apBody, acBone))
        cAll(pPart);
    if (NiAVObject* pHeld = NodeOf(apBody, acHeld))
        cAll(pHeld);
    const char* pName = *reinterpret_cast<const char* const*>(&acBone);
    EachFlatBone(apBody,
                 [&](FlatBone* apBones, uint32_t aCount, uint32_t aAt)
                 {
                     int deep = 0;
                     for (int i = static_cast<int>(aAt); i >= 0 && i < static_cast<int>(aCount) && deep < 64; i = apBones[i].Parent, ++deep)
                     {
                         if (apBones[i].pName == pName)
                         {
                             aOut.push_back(&apBones[aAt].World);
                             if (apBones[aAt].pNode)
                                 cAll(apBones[aAt].pNode);
                             return;
                         }
                     }
                 });
    std::sort(aOut.begin(), aOut.end());
    aOut.erase(std::unique(aOut.begin(), aOut.end()), aOut.end());
}

// Rows of a turn, as the game keeps it
struct Turning
{
    float M[3][3];
    Vec Of(const Vec& acV) const noexcept
    {
        return {M[0][0] * acV.x + M[0][1] * acV.y + M[0][2] * acV.z, M[1][0] * acV.x + M[1][1] * acV.y + M[1][2] * acV.z,
                M[2][0] * acV.x + M[2][1] * acV.y + M[2][2] * acV.z};
    }
};

// The shortest turn that brings the one direction onto the other
Turning From(const Vec& acFrom, const Vec& acTo) noexcept
{
    const Vec a = glm::normalize(acFrom), b = glm::normalize(acTo);
    const Vec v = glm::cross(a, b);
    const float c = glm::dot(a, b);
    Turning t{{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}}};
    if (c < -0.999f)
        return t;
    const float k = 1.f / (1.f + c);
    t.M[0][0] = c + v.x * v.x * k;
    t.M[0][1] = v.x * v.y * k - v.z;
    t.M[0][2] = v.x * v.z * k + v.y;
    t.M[1][0] = v.y * v.x * k + v.z;
    t.M[1][1] = c + v.y * v.y * k;
    t.M[1][2] = v.y * v.z * k - v.x;
    t.M[2][0] = v.z * v.x * k - v.y;
    t.M[2][1] = v.z * v.y * k + v.x;
    t.M[2][2] = c + v.z * v.z * k;
    return t;
}

void TurnAbout(const std::vector<Placed*>& acPlaces, const Vec& acPoint, const Turning& acTurn) noexcept
{
    for (Placed* pPlace : acPlaces)
    {
        pPlace->At = acPoint + acTurn.Of(pPlace->At - acPoint);
        float turned[9];
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                turned[r * 3 + c] = acTurn.M[r][0] * pPlace->Turn[c] + acTurn.M[r][1] * pPlace->Turn[3 + c] + acTurn.M[r][2] * pPlace->Turn[6 + c];
        std::memcpy(pPlace->Turn, turned, sizeof(turned));
    }
}

struct Arm
{
    BSFixedString Upper, Fore, Hand, Held;
    float Side; // to the right of the body 1, to the left -1
};
struct Names
{
    BSFixedString Spine{"NPC Spine [Spn0]"};
    Arm Right{BSFixedString("NPC R UpperArm [RUar]"), BSFixedString("NPC R Forearm [RLar]"), BSFixedString("NPC R Hand [RHnd]"), BSFixedString("WEAPON"), 1.f};
    Arm Left{BSFixedString("NPC L UpperArm [LUar]"), BSFixedString("NPC L Forearm [LLar]"), BSFixedString("NPC L Hand [LHnd]"), BSFixedString("SHIELD"), -1.f};
};

// Elbow and hand are led so far (0 to 1) from where the game has them to behind the back
void Reach(NiAVObject* apBody, const Arm& acArm, const Vec& acTarget, const Vec& acPole, float aFar) noexcept
{
    const Placed* pShoulder = BoneOf(apBody, acArm.Upper);
    const Placed* pElbow = BoneOf(apBody, acArm.Fore);
    const Placed* pHand = BoneOf(apBody, acArm.Hand);
    if (!pShoulder || !pElbow || !pHand)
        return;
    const Vec s = pShoulder->At, e = pElbow->At, w = pHand->At;
    const float upper = glm::length(e - s), fore = glm::length(w - e);
    if (!(upper > 1.f && upper < 200.f && fore > 1.f && fore < 200.f))
        return;
    const Vec target = w + (acTarget - w) * aFar;
    const Vec to = target - s;
    const float away = std::clamp(glm::length(to), std::abs(upper - fore) + 0.5f, upper + fore - 0.2f);
    const Vec way = glm::normalize(to);
    // The elbow stays on its own side of the line from shoulder to hand, led outwards with the rest
    const Vec was = w - s;
    Vec bend = e - s - glm::normalize(was) * glm::dot(e - s, glm::normalize(was));
    if (glm::length(bend) < 0.01f)
        bend = acPole;
    bend = glm::normalize(bend) * (1.f - aFar) + glm::normalize(acPole) * aFar;
    bend -= way * glm::dot(bend, way);
    if (glm::length(bend) < 0.01f)
        return;
    bend = glm::normalize(bend);
    const float along = (upper * upper - fore * fore + away * away) / (2.f * away);
    const float off = std::sqrt(std::max(0.f, upper * upper - along * along));
    const Vec elbow = s + way * along + bend * off;

    static std::vector<Placed*> s_places; // only the thread that draws comes here
    const Turning cShoulder = From(e - s, elbow - s);
    const Vec hand = s + cShoulder.Of(w - s);
    Gather(apBody, acArm.Upper, acArm.Held, s_places);
    TurnAbout(s_places, s, cShoulder);
    Gather(apBody, acArm.Fore, acArm.Held, s_places);
    TurnAbout(s_places, elbow, From(hand - elbow, s + way * away - elbow));
}

struct Watched
{
    uint32_t State{};
    Clock::time_point Began{};
    Clock::time_point Seen{};
    bool IsOut{};
    bool IsMoving{};
};

float Smooth(float a) noexcept
{
    a = std::clamp(a, 0.f, 1.f);
    return a * a * (3.f - 2.f * a);
}

// How far the hands are back, so many seconds after it began. Over when below 0
float FarAt(bool aIsOut, float aSeconds) noexcept
{
    const float cThere = aIsOut ? 0.26f : 0.34f, cStays = aIsOut ? 0.40f : 0.54f, cOver = aIsOut ? 0.72f : 0.90f;
    if (aSeconds >= cOver)
        return -1.f;
    if (aSeconds < cThere)
        return Smooth(aSeconds / cThere);
    if (aSeconds < cStays)
        return 1.f;
    return 1.f - Smooth((aSeconds - cStays) / (cOver - cStays));
}
} // namespace

void ClawDraw::Pose() noexcept
{
    static std::unordered_map<uint32_t, Watched> s_watched;

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const Mod* pMod = pPlayer ? ModManager::Get()->GetByName(kPlugin) : nullptr;
    const uint32_t cClaw = pMod && pMod->IsLoaded() ? pMod->GetFormId(kClaw) : 0;
    if (!cClaw)
        return;
    auto* pCamera = PlayerCamera::Get();
    const TESCameraState* pState = pCamera ? pCamera->TESCamera::currentState : nullptr;
    const bool cIsFirstPerson = pState && pState->id == TESCameraState::kFirstPerson;
    const auto cNow = Clock::now();

    static const Names s_names; // made once, the game counts how often each is in use

    const auto cLook = [&](Actor* apActor)
    {
        const TESForm* pRight = apActor->GetEquippedWeapon(1);
        const TESForm* pLeft = apActor->GetEquippedWeapon(0);
        const bool cRight = pRight && pRight->formID == cClaw, cLeft = pLeft && pLeft->formID == cClaw;
        if (!cRight && !cLeft)
            return;
        // 0 put away, 1 and 2 coming out, 3 out, 4 and 5 going away
        const uint32_t cState = apActor->actorState.GetWeaponState();
        const auto [it, cIsNew] = s_watched.try_emplace(apActor->formID);
        Watched& watched = it->second;
        const bool cWasGone = !cIsNew && cNow - watched.Seen > std::chrono::milliseconds(500);
        watched.Seen = cNow;
        if (!cIsNew && !cWasGone && watched.State != cState)
        {
            const bool cComesOut = watched.State == 0 && cState >= 1 && cState <= 3;
            const bool cGoesAway = watched.State == 3 && (cState == 4 || cState == 5 || cState == 0);
            if (cComesOut || cGoesAway)
            {
                watched.Began = cNow;
                watched.IsOut = cComesOut;
                watched.IsMoving = true;
                static bool s_told = false;
                if (!s_told)
                {
                    s_told = true;
                    spdlog::info("Claws: the hands go to the back for them");
                }
            }
        }
        watched.State = cState;
        if (!watched.IsMoving || (apActor == pPlayer && cIsFirstPerson) || apActor->actorState.IsKnockedDown())
            return;
        const float cFar = FarAt(watched.IsOut, std::chrono::duration<float>(cNow - watched.Began).count());
        if (cFar < 0.f)
        {
            watched.IsMoving = false;
            return;
        }
        NiNode* pBody = apActor->GetNiNode();
        const Placed* pSpine = pBody ? BoneOf(pBody, s_names.Spine) : nullptr;
        if (!pSpine)
            return;
        const float cSize = std::clamp(pSpine->Scale, 0.3f, 3.f);
        const Vec cAhead{std::sin(apActor->rotation.z), std::cos(apActor->rotation.z), 0.f};
        const Vec cAcross{cAhead.y, -cAhead.x, 0.f}; // to their right
        const Vec cUp{0.f, 0.f, 1.f};
        const Vec cBack = pSpine->At + (cUp * 3.f - cAhead * 9.5f) * cSize;
        const auto cArm = [&](const Arm& acArm)
        {
            const Vec cSide = cAcross * acArm.Side;
            Reach(pBody, acArm, cBack + cSide * (6.f * cSize), cSide - cAhead * 0.45f - cUp * 0.15f, cFar);
        };
        if (cRight)
            cArm(s_names.Right);
        if (cLeft)
            cArm(s_names.Left);
    };

    cLook(pPlayer);
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != pPlayer && pActor->GetNiNode() && !pActor->IsDead())
            cLook(pActor);
    }
    if (s_watched.size() > 64)
    {
        for (auto it = s_watched.begin(); it != s_watched.end();)
            it = cNow - it->second.Seen > std::chrono::seconds(30) ? s_watched.erase(it) : std::next(it);
    }
}
