#include <TiltedOnlinePCH.h>
#include <Services/ModKeys.h>

#include <Services/BattleService.h>
#include <Services/CapeCloth.h>
#include <Services/ClawDraw.h>
#include <Services/WhipRope.h>
#include <Services/FirstPersonBody.h>
#include <Services/GateService.h>
#include <Services/HandsService.h>
#include <Services/HitFeel.h>
#include <Services/MapHands.h>
#include <Services/FeetGuard.h>
#include <Services/GoreService.h>
#include <Services/NpcTalkService.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>
#include <Services/VoiceService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyHands.h>
#include <Messages/RequestHands.h>

#include <Camera/PlayerCamera.h>
#include <Components/TESFullName.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace
{
using Clock = std::chrono::steady_clock;

constexpr float kReaches = 190.f;              // so near somebody has to be to be offered a hand
constexpr float kApart = 52.f;                 // from the middle of one to the middle of the other
constexpr float kTooFar = 105.f, kTooClose = 20.f; // no arm gets there, or they stand in each other
constexpr float kCloses = 2.5f;                // in one second so many times from an open hand to a held one
constexpr auto kGivesUp = 1500ms;

// How two hands lie in each other, in the game's own units at the size of a grown person. Worked out on the game's skeleton
constexpr float kPalm = 6.f;    // from the wrist to the middle of the palm
constexpr float kThick = 1.7f;  // half a hand
constexpr float kCross = 0.65f; // how much the fingers point to the other one instead of down
constexpr float kTurnSin = 0.2588f, kTurnCos = 0.9659f; // the palms are turned by 15 degrees
constexpr float kCurl[3] = {0.663f, 1.484f, 2.094f};    // 38, 85 and 120 degrees
constexpr float kLastCurl = (kCurl[2] - kCurl[1]) * 0.5f;

using Vec = glm::vec3;

// As the game has it, a row after the other
struct Turn
{
    Vec Row[3];

    Vec operator*(const Vec& acV) const noexcept { return {glm::dot(Row[0], acV), glm::dot(Row[1], acV), glm::dot(Row[2], acV)}; }
    Turn operator*(const Turn& acOther) const noexcept
    {
        const Vec cX{acOther.Row[0].x, acOther.Row[1].x, acOther.Row[2].x}, cY{acOther.Row[0].y, acOther.Row[1].y, acOther.Row[2].y}, cZ{acOther.Row[0].z, acOther.Row[1].z, acOther.Row[2].z};
        Turn out;
        for (int i = 0; i < 3; ++i)
            out.Row[i] = {glm::dot(Row[i], cX), glm::dot(Row[i], cY), glm::dot(Row[i], cZ)};
        return out;
    }
};

// Where something is in the world, of every node the game draws
struct Placed
{
    Turn World;
    Vec At;
    float Scale;
};
static_assert(sizeof(Placed) == 0x34);
constexpr size_t kPlaced = 0x7C;

Placed& PlacedOf(NiAVObject* apNode) noexcept
{
    return *reinterpret_cast<Placed*>(reinterpret_cast<uint8_t*>(apNode) + kPlaced);
}

NiNode* AsNode(NiAVObject* apObject) noexcept
{
    using TAsNode = NiNode*(NiAVObject*);
    return (*reinterpret_cast<TAsNode***>(apObject))[3](apObject);
}

// The node and all that hangs on it, about one point
void TurnAll(NiAVObject* apObject, const Turn& acTurn, const Vec& acAbout, int aDeep = 0) noexcept
{
    Placed& placed = PlacedOf(apObject);
    placed.World = acTurn * placed.World;
    placed.At = acAbout + acTurn * (placed.At - acAbout);
    NiNode* pNode = aDeep < 24 ? AsNode(apObject) : nullptr;
    for (uint16_t i = 0; pNode && i < pNode->children.length; ++i)
        if (NiAVObject* pChild = pNode->children.data[i])
            TurnAll(pChild, acTurn, acAbout, aDeep + 1);
}

// The node and all that hangs on it, a piece further
void ShiftAll(NiAVObject* apObject, const Vec& acBy, int aDeep = 0) noexcept
{
    PlacedOf(apObject).At += acBy;
    NiNode* pNode = aDeep < 24 ? AsNode(apObject) : nullptr;
    for (uint16_t i = 0; pNode && i < pNode->children.length; ++i)
        if (NiAVObject* pChild = pNode->children.data[i])
            ShiftAll(pChild, acBy, aDeep + 1);
}

Vec Unit(const Vec& acV) noexcept
{
    const float cLength = glm::length(acV);
    return cLength > 1e-5f ? acV / cLength : Vec{0.f, 0.f, 1.f};
}

// Without what goes along the other one
Vec Beside(const Vec& acV, const Vec& acOf) noexcept
{
    return Unit(acV - acOf * glm::dot(acV, acOf));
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
    return cSin < 1e-5f ? About({0.f, 0.f, 1.f}, 0.f) : About(cAxis / cSin, std::atan2(cSin, glm::dot(cFrom, cTo)));
}

struct Names
{
    BSFixedString Upper, Fore, Hand, TwistHand, TwistElbow;
    BSFixedString Finger[4][3];
};

const Names& NamesOf(bool aIsRight) noexcept
{
    // Made once, the game counts how often each is in use
    static Names s_right{{"NPC R UpperArm [RUar]"}, {"NPC R Forearm [RLar]"}, {"NPC R Hand [RHnd]"}, {"NPC R ForearmTwist1 [RLt1]"}, {"NPC R ForearmTwist2 [RLt2]"},
                         {{{"NPC R Finger10 [RF10]"}, {"NPC R Finger11 [RF11]"}, {"NPC R Finger12 [RF12]"}},
                          {{"NPC R Finger20 [RF20]"}, {"NPC R Finger21 [RF21]"}, {"NPC R Finger22 [RF22]"}},
                          {{"NPC R Finger30 [RF30]"}, {"NPC R Finger31 [RF31]"}, {"NPC R Finger32 [RF32]"}},
                          {{"NPC R Finger40 [RF40]"}, {"NPC R Finger41 [RF41]"}, {"NPC R Finger42 [RF42]"}}}};
    static Names s_left{{"NPC L UpperArm [LUar]"}, {"NPC L Forearm [LLar]"}, {"NPC L Hand [LHnd]"}, {"NPC L ForearmTwist1 [LLt1]"}, {"NPC L ForearmTwist2 [LLt2]"},
                        {{{"NPC L Finger10 [LF10]"}, {"NPC L Finger11 [LF11]"}, {"NPC L Finger12 [LF12]"}},
                         {{"NPC L Finger20 [LF20]"}, {"NPC L Finger21 [LF21]"}, {"NPC L Finger22 [LF22]"}},
                         {{"NPC L Finger30 [LF30]"}, {"NPC L Finger31 [LF31]"}, {"NPC L Finger32 [LF32]"}},
                         {{"NPC L Finger40 [LF40]"}, {"NPC L Finger41 [LF41]"}, {"NPC L Finger42 [LF42]"}}}};
    return aIsRight ? s_right : s_left;
}

bool IsFirstPerson() noexcept
{
    const auto* pCamera = PlayerCamera::Get();
    return pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kFirstPerson;
}

Vec Ahead(const Actor* apActor) noexcept
{
    return {std::sin(apActor->rotation.z), std::cos(apActor->rotation.z), 0.f};
}

// One arm as it is before it's bent
struct Arm
{
    bool IsRight{};
    NiAVObject *pUpper{}, *pFore{}, *pHand{}; // none: whoever plays looks through these eyes, only the place counts
    Vec Shoulder{}, Wrist{};
    float Upper{22.8f}, Fore{16.f}, Size{1.f};

    float Reach() const noexcept { return (Upper + Fore + kPalm * Size) * 0.95f; }
};

bool Find(Actor* apActor, bool aIsRight, Arm& aOut) noexcept
{
    aOut.IsRight = aIsRight;
    if (apActor == PlayerCharacter::Get() && IsFirstPerson())
    {
        const Vec cAhead = Ahead(apActor), cRight{cAhead.y, -cAhead.x, 0.f};
        aOut.Shoulder = Vec{apActor->position.x, apActor->position.y, apActor->position.z + 104.f} + cRight * (aIsRight ? 13.f : -13.f);
        aOut.Wrist = aOut.Shoulder - Vec{0.f, 0.f, 36.f};
        return true;
    }
    NiNode* pBody = apActor->GetNiNode();
    const Names& names = NamesOf(aIsRight);
    const auto cNode = [&](const BSFixedString& acName) { return pBody ? pBody->GetByName(const_cast<BSFixedString&>(acName)) : nullptr; };
    aOut.pUpper = cNode(names.Upper);
    aOut.pFore = cNode(names.Fore);
    aOut.pHand = cNode(names.Hand);
    if (!aOut.pUpper || !aOut.pFore || !aOut.pHand)
        return false;
    aOut.Shoulder = PlacedOf(aOut.pUpper).At;
    aOut.Wrist = PlacedOf(aOut.pHand).At;
    aOut.Upper = glm::distance(aOut.Shoulder, PlacedOf(aOut.pFore).At);
    aOut.Fore = glm::distance(PlacedOf(aOut.pFore).At, aOut.Wrist);
    aOut.Size = PlacedOf(aOut.pHand).Scale;
    return aOut.Upper > 5.f && aOut.Upper < 60.f && aOut.Fore > 5.f && aOut.Fore < 60.f && aOut.Size > 0.3f && aOut.Size < 3.f;
}

// acGrip: between the two palms. acPalm: where the palm looks. acFingers: where the fingers point, at a right angle to it. acElbow: roughly where the elbow goes
void BendArm(Actor* apActor, const Arm& acArm, const Vec& acGrip, const Vec& acPalm, const Vec& acFingers, const Vec& acElbow, float aHow, float aCurl) noexcept
{
    if (!acArm.pUpper)
        return;
    const Names& names = NamesOf(acArm.IsRight);
    NiNode* pBody = apActor->GetNiNode();
    const auto cNode = [&](const BSFixedString& acName) { return pBody->GetByName(const_cast<BSFixedString&>(acName)); };
    const auto cAt = [](NiAVObject* apNode) -> const Vec& { return PlacedOf(apNode).At; };

    // The arm: the elbow goes where both halves reach the wrist's new place
    const Vec cShoulder = acArm.Shoulder;
    const Vec cGoes = acGrip - (acFingers * kPalm + acPalm * kThick) * acArm.Size;
    const Vec cWrist = acArm.Wrist + (cGoes - acArm.Wrist) * aHow;
    const float cFar = std::clamp(glm::distance(cWrist, cShoulder), std::abs(acArm.Upper - acArm.Fore) + 1.f, acArm.Upper + acArm.Fore - 0.4f);
    const Vec cAlong = Unit(cWrist - cShoulder);
    // On the way there the elbow leaves the place it has
    const Vec cHas = cAt(acArm.pFore) - cShoulder;
    const Vec cSide = Beside(Unit(cHas - cAlong * glm::dot(cHas, cAlong)) * (1.f - aHow) + Unit(acElbow) * aHow, cAlong);
    const float cCos = std::clamp((acArm.Upper * acArm.Upper + cFar * cFar - acArm.Fore * acArm.Fore) / (2.f * acArm.Upper * cFar), -1.f, 1.f);
    const Vec cElbow = cShoulder + cAlong * (acArm.Upper * cCos) + cSide * (acArm.Upper * std::sqrt(1.f - cCos * cCos));
    TurnAll(acArm.pUpper, Shortest(cAt(acArm.pFore) - cShoulder, cElbow - cShoulder), cShoulder);
    const Vec cFore = cAt(acArm.pFore);
    TurnAll(acArm.pFore, Shortest(cAt(acArm.pHand) - cFore, cShoulder + cAlong * cFar - cFore), cFore);

    // The hand: fingers, thumb side and palm from how they are to how they shall be
    NiAVObject *pPoint = cNode(names.Finger[0][0]), *pMiddle = cNode(names.Finger[1][0]), *pSmall = cNode(names.Finger[3][0]);
    if (!pPoint || !pMiddle || !pSmall)
        return;
    const float cSign = acArm.IsRight ? -1.f : 1.f;
    const Vec cHand = cAt(acArm.pHand);
    const Vec cF = Unit(cAt(pMiddle) - cHand), cL = Beside(cAt(pPoint) - cAt(pSmall), cF), cN = glm::cross(cF, cL) * cSign;
    const Vec cThumb = glm::cross(acPalm, acFingers) * cSign;
    Turn turn;
    for (int i = 0; i < 3; ++i)
        turn.Row[i] = {acFingers[i] * cF.x + cThumb[i] * cL.x + acPalm[i] * cN.x, acFingers[i] * cF.y + cThumb[i] * cL.y + acPalm[i] * cN.y, acFingers[i] * cF.z + cThumb[i] * cL.z + acPalm[i] * cN.z};
    const float cAngle = std::acos(std::clamp((turn.Row[0].x + turn.Row[1].y + turn.Row[2].z - 1.f) * 0.5f, -1.f, 1.f));
    const Vec cAxis = Unit({turn.Row[2].y - turn.Row[1].z, turn.Row[0].z - turn.Row[2].x, turn.Row[1].x - turn.Row[0].y});
    if (cAngle > 0.001f)
        TurnAll(acArm.pHand, About(cAxis, cAngle * aHow), cHand);
    // The skin of the forearm goes along with it, less and less towards the elbow
    const Vec cBone = Unit(cHand - cFore);
    const float cTwist = cAngle * glm::dot(cAxis, cBone) * aHow;
    if (NiAVObject* pTwist = cNode(names.TwistHand))
        TurnAll(pTwist, About(cBone, cTwist * 0.66f), cAt(pTwist));
    if (NiAVObject* pTwist = cNode(names.TwistElbow))
        TurnAll(pTwist, About(cBone, cTwist * 0.33f), cAt(pTwist));

    // The fingers close around the other hand
    const Vec cCloses = Unit(glm::cross(acFingers, acPalm));
    for (const auto& finger : names.Finger)
    {
        for (int i = 0; i < 3; ++i)
        {
            NiAVObject* pBone = cNode(finger[i]);
            NiAVObject* pNext = i < 2 ? cNode(finger[i + 1]) : nullptr;
            if (!pBone || (i < 2 && !pNext))
                break;
            const Vec cStart = cAt(pBone);
            float more = kLastCurl * aCurl;
            if (pNext)
            {
                const Vec cSegment = cAt(pNext) - cStart;
                more = kCurl[i] * aCurl - std::atan2(glm::dot(cSegment, acPalm), glm::dot(cSegment, acFingers));
            }
            TurnAll(pBone, About(cCloses, more * aHow), cStart);
        }
    }
}

template <class TReturn, class... TArgs> TReturn Ask(const char* acpName, TReturn aDefault, Actor* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, Actor, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

template <class... TArgs> void Call(const char* acpName, Actor* apThis, TArgs... aArgs) noexcept
{
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", acpName))
    {
        const PapyrusFunction<void, Actor, TArgs...> cFunction(pFunction);
        cFunction(apThis, std::move(aArgs)...);
    }
}

// Both hands are needed for something else, or they lie on the ground. Null: nothing is in the way
const char* Hinders(Actor* apActor) noexcept
{
    const auto& state = apActor->actorState;
    if (apActor->IsDead())
        return "dead";
    if (state.IsWeaponDrawn())
        return "a weapon in hand";
    if (state.IsBleedingOut() || state.IsKnockedDown())
        return "on the ground";
    if (apActor != PlayerCharacter::Get() && apActor->IsInCombat())
        return "a fight";
    if (state.IsInFurniture())
        return "sits or lies";
    return nullptr;
}

bool IsHere(const Actor* apActor) noexcept
{
    const auto* pExtension = const_cast<Actor*>(apActor)->GetExtension();
    return pExtension && !pExtension->IsRemote();
}

std::string NameOf(const Actor* apActor) noexcept
{
    const auto* pName = apActor->baseForm ? Cast<TESFullName>(apActor->baseForm) : nullptr;
    const char* cpName = pName ? pName->value.AsAscii() : nullptr;
    return cpName && *cpName ? cpName : "Somebody";
}

float Flat(const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    return std::hypot(acA.x - acB.x, acA.y - acB.y);
}

// Skyrim widens the view by a tenth the moment one sprints and takes it back just as suddenly (1.7.104, no setting for it).
// It works the view out anew for every picture, so what it wants is eased to here, just before the world is drawn.
// sprint-view.txt next to the program, for trying: the seconds the change takes (0.45), "off" leaves it as the game has it
float SprintViewSeconds() noexcept
{
    static float s_seconds = 0.45f;
    static Clock::time_point s_next{};
    const auto cNow = Clock::now();
    if (cNow < s_next)
        return s_seconds;
    s_next = cNow + std::chrono::seconds(1);
    s_seconds = 0.45f;
    std::ifstream file(std::filesystem::path(TiltedPhoques::GetPath()) / "sprint-view.txt");
    if (std::string word; file >> word)
    {
        const float cNumber = std::strtof(word.c_str(), nullptr);
        if (word == "off")
            s_seconds = 0.f;
        else if (cNumber > 0.f && cNumber <= 30.f)
            s_seconds = cNumber;
    }
    return s_seconds;
}

void SoftenSprintView() noexcept
{
    static const float* s_pView = nullptr;
    static Clock::time_point s_before{}, s_sprinted{};
    static float s_wanted = 0.f, s_shown = 0.f, s_speed = 0.f, s_left = 0.f;

    const auto cNow = Clock::now();
    const float cDelta = std::clamp(std::chrono::duration<float>(cNow - s_before).count(), 0.f, 0.05f);
    s_before = cNow;

    auto* pPlayer = PlayerCharacter::Get();
    auto* pCamera = PlayerCamera::Get();
    NiNode* pRoot = pCamera ? pCamera->TESCamera::cameraRoot.object : nullptr;
    NiAVObject* pLens = pRoot && pRoot->children.length ? pRoot->children.data[0] : nullptr;
    const TESCameraState* pState = pCamera ? pCamera->TESCamera::currentState : nullptr;
    const float cSeconds = SprintViewSeconds();
    if (!pPlayer || !pLens || !pState || cSeconds <= 0.f)
    {
        s_pView = nullptr;
        return;
    }
    // 1.7.104: of a camera, what it sees: left, right, top, bottom
    float* pView = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pLens) + 0x150);
    const float cRight = pView[1];
    if (!(cRight > 0.05f && cRight < 20.f))
        return;
    // Not what was left there last time: the game has worked it out again
    if (s_pView != pView || cRight != s_left)
        s_wanted = cRight;
    if ((pPlayer->actorState.flags1 >> 8 & 1) != 0)
        s_sprinted = cNow;

    // Only around a sprint, and only in the two usual views: every other change of the view stays as quick as it was
    const bool cEases = s_pView == pView && cNow - s_sprinted < std::chrono::seconds(2) &&
        (pState->id == TESCameraState::kFirstPerson || pState->id == TESCameraState::kThirdPerson);
    s_pView = pView;
    if (cEases)
    {
        // A spring that doesn't swing: it sets off softly, arrives softly and turns round as softly when the key is let go
        const float cPull = 5.f / cSeconds, cOff = s_shown - s_wanted, cFade = std::exp(-cPull * cDelta);
        const float cStep = (s_speed + cPull * cOff) * cDelta;
        s_speed = (s_speed - cPull * cStep) * cFade;
        s_shown = s_wanted + (cOff + cStep) * cFade;
    }
    else
    {
        s_shown = s_wanted;
        s_speed = 0.f;
    }
    if (std::abs(s_shown - cRight) > 0.0002f)
    {
        const float cHow = s_shown / cRight;
        for (int i = 0; i < 4; ++i)
            pView[i] *= cHow;
    }
    s_left = pView[1];
}

// 1.7.104: what Main::Update calls to have the picture drawn, right after everybody has been moved
using TDraw = uint64_t(void*);
TDraw* RealDraw = nullptr;

uint64_t HookDraw(void* apMain)
{
    MapHands::Before();
    if (auto* pHands = World::Get().ctx().find<HandsService>())
        pHands->Bend();
    if (auto* pGates = World::Get().ctx().find<GateService>())
        pGates->Pose();
    if (auto* pBattles = World::Get().ctx().find<BattleService>())
        pBattles->PoseOnLadders();
    ClawDraw::Pose();
    SoftenSprintView();
    FeetGuard::Before();
    HitFeel::Draw();
    FeetGuard::Drawn();
    FirstPersonBody::Draw();
    MapHands::Draw(); // the own body is where the eyes want it now
    if (auto* pGore = World::Get().ctx().find<GoreService>())
        pGore->Draw();
    WhipRope::Draw(); // out of the hand where it is now
    CapeCloth::Draw(); // last: the capes hang on where everybody is now
    return RealDraw(apMain);
}

TiltedPhoques::Initializer s_handsHook(
    []()
    {
        POINTER_SKYRIMSE(TDraw, s_draw, 36555);
        RealDraw = s_draw.Get();
        TP_HOOK(&RealDraw, HookDraw);
    });
} // namespace

HandsService::HandsService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_handsConnection = aDispatcher.sink<NotifyHands>().connect<&HandsService::OnHands>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&HandsService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&HandsService::OnDisconnected>(this);
}

void HandsService::OnHands(const NotifyHands& acMessage) noexcept
{
    const auto cKnown = std::find_if(m_pairs.begin(), m_pairs.end(), [&](const Pair& acPair) { return acPair.Who == acMessage.Who && acPair.Whom == acMessage.Whom && !acPair.IsOver; });
    if (acMessage.What == NotifyHands::kLetGo)
    {
        for (auto& pair : m_pairs)
            if (pair.Who == acMessage.Who && pair.Whom == acMessage.Whom)
                pair.IsOver = true;
        return;
    }
    const bool cIsOffer = acMessage.What == NotifyHands::kOffer;
    // Nobody has a hand for two at a time here
    for (auto& pair : m_pairs)
        if (pair.Who == acMessage.Who || (!cIsOffer && (pair.Whom == acMessage.Whom || pair.Whom == acMessage.Who || pair.Who == acMessage.Whom)))
            pair.IsOver = true;
    Pair pair{};
    if (cKnown != m_pairs.end())
        pair = *cKnown; // the arm is out already
    else
    {
        pair.Who = acMessage.Who;
        pair.Whom = acMessage.Whom;
    }
    pair.IsOver = false;
    pair.IsOffer = cIsOffer;
    pair.IsLed = acMessage.What == NotifyHands::kLed;
    pair.Began = Clock::now();
    pair.Hindered = {};
    std::erase_if(m_pairs, [&](const Pair& acPair) { return acPair.Who == pair.Who && acPair.Whom == pair.Whom; });
    m_pairs.push_back(pair);

    const Actor* pWho = Utils::GetByServerId<Actor>(pair.Who);
    const Actor* pWhom = Utils::GetByServerId<Actor>(pair.Whom);
    const Actor* pPlayer = PlayerCharacter::Get();
    if (!pWho || !pWhom)
        return;
    if (Ask<bool>("IsChild", true, const_cast<Actor*>(pWho)) || Ask<bool>("IsChild", true, const_cast<Actor*>(pWhom))) // only the grown-up
    {
        m_pairs.pop_back();
        return;
    }
    spdlog::info("Hands: {:X} {} {:X}", pWho->formID, cIsOffer ? "holds out a hand to" : pair.IsLed ? "goes along hand in hand with" : "holds the hand of", pWhom->formID);
    if (cIsOffer && pWhom == pPlayer)
        Utils::ShowHudMessage(fmt::format("{} holds out a hand to you. Press {} to take it.", NameOf(pWho), ModKeys::NameOf(ModKeys::Code(ModKeys::kHands))).c_str());
    else if (cIsOffer && pWho == pPlayer)
        Utils::ShowHudMessage(fmt::format("You hold out your hand to {}.", NameOf(pWhom)).c_str());
}

void HandsService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_pairs.clear();
}

bool HandsService::IsLed(uint32_t aFormId) const noexcept
{
    return std::any_of(m_pairs.begin(), m_pairs.end(), [&](const Pair& acPair) { return acPair.IsLed && !acPair.IsOver && acPair.WhoId == aFormId; });
}

void HandsService::LetGo(uint32_t aServerId) const noexcept
{
    RequestHands request{};
    request.What = RequestHands::kLetGo;
    request.Who = aServerId;
    m_transport.Send(request);
}

void HandsService::OnUpdate(const UpdateEvent&) noexcept
{
    UpdateKey();
    const auto cNow = Clock::now();
    if (m_pairs.empty() || cNow < m_nextLook || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextLook = cNow + 100ms;
    for (auto& pair : m_pairs)
    {
        Actor* pWho = Utils::GetByServerId<Actor>(pair.Who);
        Actor* pWhom = Utils::GetByServerId<Actor>(pair.Whom);
        const bool cAreHere = pWho && pWhom && pWho->GetNiNode() && pWhom->GetNiNode();
        const uint32_t cWasLed = pair.IsLed ? pair.WhoId : 0;
        pair.WhoId = cAreHere ? pWho->formID : 0;
        pair.WhomId = cAreHere ? pWhom->formID : 0;
        if (pair.IsOver || !cAreHere)
        {
            if (Actor* pWasLed = cWasLed && pair.NextStep != Clock::time_point{} ? Cast<Actor>(TESForm::GetById(cWasLed)) : nullptr)
                Call("ClearKeepOffsetFromActor", pWasLed);
            pair.NextStep = {};
            continue;
        }
        const char* pWhy = Hinders(pWho);
        if (!pWhy)
            pWhy = Hinders(pWhom);
        if (!pWhy && pair.IsOffer && cNow - pair.Began > std::chrono::seconds(NotifyHands::kOfferSeconds))
            pWhy = "nobody took it";
        if (!pWhy)
            pair.Hindered = {};
        else if (pair.Hindered == Clock::time_point{})
            pair.Hindered = cNow;
        else if (cNow - pair.Hindered > kGivesUp)
        {
            // The game that has one of them tells the server
            const bool cMineIsWho = IsHere(pWho);
            if (cMineIsWho || IsHere(pWhom))
            {
                spdlog::info("Hands: {:X} and {:X} let go, {}", pair.WhoId, pair.WhomId, pWhy);
                LetGo(cMineIsWho ? pair.Who : pair.Whom);
                pair.Hindered = cNow;
            }
        }
        if (pair.IsLed && !pair.IsOffer && IsHere(pWho))
        {
            if (pWhy)
            {
                if (std::exchange(pair.NextStep, {}) != Clock::time_point{})
                    Call("ClearKeepOffsetFromActor", pWho);
            }
            else if (cNow >= pair.NextStep)
                Lead(pair, pWho, pWhom);
        }
    }
    std::erase_if(m_pairs, [](const Pair& acPair) { return acPair.IsOver && (acPair.Holds <= 0.f || !acPair.WhoId) && acPair.NextStep == Clock::time_point{}; });
}

// Beside the other one, on the side where they are already. The game has this for companions
void HandsService::Lead(Pair& aPair, Actor* apWho, Actor* apWhom) noexcept
{
    aPair.NextStep = Clock::now() + 250ms;
    const Vec cAhead = Ahead(apWhom);
    const float cX = apWho->position.x - apWhom->position.x, cY = apWho->position.y - apWhom->position.y;
    const float cSide = cX * cAhead.y - cY * cAhead.x; // to the right of whoever leads
    if (!aPair.HasSide || Flat(apWho->position, apWhom->position) > 260.f)
    {
        aPair.HasSide = true;
        aPair.IsOnRight = cSide < 0.f; // seen from the one who is led
    }
    const float cSize = std::clamp(PlacedOf(apWho->GetNiNode()).Scale, 0.6f, 1.6f);
    const float cApart = (aPair.IsOnRight ? -kApart : kApart) * cSize;
    // A little ahead: they keep to where the other one was a moment ago
    Call<Actor*, float, float, float, float, float, float, float, float>("KeepOffsetFromActor", apWho, apWhom, cApart, 8.f, 0.f, 0.f, 0.f, 0.f, 90.f, 6.f);
}

void HandsService::UpdateKey() noexcept
{
    const bool cIsDown = m_transport.IsOnline() && VoiceService::IsKeyDown(ModKeys::Code(ModKeys::kHands));
    if (cIsDown && !m_isKeyDown)
    {
        static const BSFixedString s_menus[] = {"Dialogue Menu", "InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "MapMenu", "Journal Menu", "Book Menu", "Lockpicking Menu", "FavoritesMenu", "TweenMenu", "Sleep/Wait Menu", "StatsMenu", "MessageBoxMenu"};
        const auto* pUi = UI::Get();
        if (pUi && std::none_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acName) { return pUi->GetMenuOpen(acName); }))
            HoldOut();
    }
    m_isKeyDown = cIsDown;
}

void HandsService::HoldOut() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    if (!pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || cNow < m_nextOffer)
        return;
    m_nextOffer = cNow + 700ms;
    // Pressed again: let go, or the hand comes back
    for (const auto& pair : m_pairs)
    {
        if (pair.IsOver || (pair.WhoId != pPlayer->formID && (pair.WhomId != pPlayer->formID || pair.IsOffer)))
            continue;
        LetGo(pair.WhoId == pPlayer->formID ? pair.Who : pair.Whom);
        return;
    }
    if (const char* pWhy = Hinders(pPlayer))
    {
        Utils::ShowHudMessage(pPlayer->actorState.IsWeaponDrawn() ? "Put your weapon away first." : "You can't hold out a hand now.");
        spdlog::info("Hands: not now, {}", pWhy);
        return;
    }
    // Another player close by, whoever is more in front of this one. Everybody else is spoken to, they decide for themselves
    Actor* pBest = nullptr;
    float best = 0.f;
    for (const auto entity : m_world.view<FormIdComponent, PlayerComponent>())
    {
        Actor* pOther = Cast<Actor>(TESForm::GetById(m_world.get<FormIdComponent>(entity).Id));
        if (!pOther || pOther == pPlayer || !pOther->GetNiNode() || pOther->IsDead())
            continue;
        const Vec cTo{pOther->position.x - pPlayer->position.x, pOther->position.y - pPlayer->position.y, 0.f};
        const float cFar = glm::length(cTo), cHigh = std::abs(pOther->position.z - pPlayer->position.z);
        if (cFar > kReaches || cHigh > 80.f)
            continue;
        if (const float cWorth = 2.f - cFar / kReaches + glm::dot(Unit(cTo), Ahead(pPlayer)); !pBest || cWorth > best)
        {
            pBest = pOther;
            best = cWorth;
        }
    }
    if (!pBest)
    {
        if (!m_world.ctx().at<NpcTalkService>().Say("(holds out a hand, to walk hand in hand)"))
            Utils::ShowHudMessage("Nobody is close enough to take your hand.");
        return;
    }
    for (const auto entity : m_world.view<FormIdComponent>())
    {
        if (m_world.get<FormIdComponent>(entity).Id != pBest->formID)
            continue;
        RequestHands request{};
        request.What = RequestHands::kOffer;
        request.Who = Utils::GetServerId(entity).value_or(0);
        if (request.Who)
            m_transport.Send(request);
        return;
    }
}

void HandsService::Bend() noexcept
{
    if (m_pairs.empty())
        return;
    const auto cNow = Clock::now();
    const float cDelta = std::min(std::chrono::duration<float>(cNow - m_lastBend).count(), 0.1f);
    m_lastBend = cNow;
    if (SharedCharacter::IsLoadingScreenUp())
        return;
    for (auto& pair : m_pairs)
        BendPair(pair, cDelta);
}

void HandsService::BendPair(Pair& aPair, float aDelta) noexcept
{
    Actor* pWho = aPair.WhoId ? Cast<Actor>(TESForm::GetById(aPair.WhoId)) : nullptr;
    Actor* pWhom = aPair.WhomId ? Cast<Actor>(TESForm::GetById(aPair.WhomId)) : nullptr;
    if (!pWho || !pWhom || !pWho->GetNiNode() || !pWhom->GetNiNode())
    {
        aPair.Holds = 0.f;
        return;
    }
    const Vec cAheadWho = Ahead(pWho), cAheadWhom = Ahead(pWhom);
    Vec to{pWhom->position.x - pWho->position.x, pWhom->position.y - pWho->position.y, 0.f};
    const float cApart = glm::length(to), cHigh = std::abs(pWhom->position.z - pWho->position.z);
    to = Unit(to);

    // Which hands: whoever has the other one on the right gives the right one. It only changes once they are clearly on the other side
    const float cSide = glm::dot(to, Vec{cAheadWho.y, -cAheadWho.x, 0.f});
    if (!aPair.HasSide || (aPair.Holds <= 0.f && !aPair.IsLed))
    {
        aPair.HasSide = true;
        aPair.IsOnRight = cSide > 0.f;
    }
    const bool cIsRight = aPair.IsOnRight;
    const float cGood = cIsRight ? cSide : -cSide;
    const bool cFits = !aPair.IsOver && aPair.Hindered == Clock::time_point{} &&
                       (aPair.IsOffer ? cApart < kReaches * 1.5f : cApart < kTooFar && cApart > kTooClose && cHigh < 45.f && cGood > 0.45f && glm::dot(cAheadWho, cAheadWhom) > 0.25f);
    aPair.Holds = std::clamp(aPair.Holds + (cFits ? aDelta : -aDelta) * kCloses, 0.f, 1.f);
    if (aPair.Holds <= 0.f)
        return;
    const float cHow = aPair.Holds * aPair.Holds * (3.f - 2.f * aPair.Holds);

    Arm mine, theirs;
    if (!Find(pWho, cIsRight, mine) || !Find(pWhom, !cIsRight, theirs))
        return;
    // While the game stands still, nobody is moved, and the arms are bent already
    const auto cIsBent = [](const Arm& acArm, const std::array<float, 9>& acWas) { return acArm.pUpper && std::memcmp(&PlacedOf(acArm.pUpper).World, acWas.data(), sizeof(acWas)) == 0; };
    const auto cKeep = [](const Arm& acArm, std::array<float, 9>& aWas)
    {
        if (acArm.pUpper)
            std::memcpy(aWas.data(), &PlacedOf(acArm.pUpper).World, sizeof(aWas));
    };
    const bool cMineIsBent = cIsBent(mine, aPair.Bent[0]), cTheirsIsBent = cIsBent(theirs, aPair.Bent[1]);

    if (aPair.IsOffer)
    {
        if (cMineIsBent)
            return;
        // Held out to them, the palm up
        const Vec cOut = Unit(Vec{pWhom->position.x, pWhom->position.y, 0.f} - Vec{mine.Shoulder.x, mine.Shoulder.y, 0.f});
        const Vec cPalm = Unit(Vec{0.f, 0.f, 1.f} + cOut * 0.15f);
        const Vec cGrip = mine.Shoulder + cOut * (mine.Reach() * 0.75f) - Vec{0.f, 0.f, mine.Reach() * 0.5f};
        BendArm(pWho, mine, cGrip, cPalm, Beside(cOut, cPalm), Vec{0.f, 0.f, -1.f} - cOut * 0.6f, cHow, 0.35f);
        cKeep(mine, aPair.Bent[0]);
        return;
    }

    const Vec cAhead = Unit(cAheadWho + cAheadWhom);
    const Vec cMiddle = (mine.Shoulder + theirs.Shoulder) * 0.5f;
    // As high as the shorter arm needs it, and a little of the swing that both arms have anyway
    const auto cHeight = [&](const Arm& acArm)
    {
        const float cReach = acArm.Reach(), cWide = std::hypot(cMiddle.x - acArm.Shoulder.x, cMiddle.y - acArm.Shoulder.y);
        return acArm.Shoulder.z - std::sqrt(std::max(cReach * cReach - cWide * cWide, 0.25f * cReach * cReach));
    };
    const auto cSwing = [&](const Arm& acArm) { return acArm.pUpper ? glm::dot(acArm.Wrist - acArm.Shoulder, cAhead) : 0.f; };
    const float cSways = std::clamp((cSwing(mine) + cSwing(theirs)) * 0.25f, -10.f, 10.f);
    const Vec cGrip = Vec{cMiddle.x, cMiddle.y, std::max(cHeight(mine), cHeight(theirs))} + cAhead * (cSways + 2.f);
    const Vec cAcross = Unit(Vec{theirs.Shoulder.x - mine.Shoulder.x, theirs.Shoulder.y - mine.Shoulder.y, 0.f});
    const Vec cPalm = Unit(cAhead * -kTurnCos - cAcross * kTurnSin), cDown{0.f, 0.f, -1.f};
    if (!cMineIsBent)
        BendArm(pWho, mine, cGrip, cPalm, Beside(Unit(cDown + cAcross * kCross), cPalm), cAhead * -1.f - cAcross * 0.35f, cHow, 1.f);
    if (!cTheirsIsBent)
        BendArm(pWhom, theirs, cGrip, cPalm * -1.f, Beside(Unit(cDown - cAcross * kCross), cPalm), cAhead * -1.f + cAcross * 0.35f, cHow, 1.f);
    cKeep(mine, aPair.Bent[0]);
    cKeep(theirs, aPair.Bent[1]);
}

void HandsService::Hold(Actor* apActor, const glm::vec3& acLeft, const glm::vec3& acRight, const glm::vec3& acShift, float aHow, std::array<float, 3>& aLeftAt) noexcept
{
    NiNode* pBody = apActor->GetNiNode();
    if (!pBody || (apActor == PlayerCharacter::Get() && IsFirstPerson()))
        return;
    const Vec& cAt = PlacedOf(pBody).At;
    if (cAt.x == aLeftAt[0] && cAt.y == aLeftAt[1] && cAt.z == aLeftAt[2])
        return;
    const float cHow = std::clamp(aHow, 0.f, 1.f);
    ShiftAll(pBody, acShift * cHow);
    const Vec cAhead = Ahead(apActor), cDown{0.f, 0.f, -1.f}, cRightSide{cAhead.y, -cAhead.x, 0.f};
    for (const bool cIsRight : {false, true})
    {
        Arm arm;
        if (!Find(apActor, cIsRight, arm))
            continue;
        const Vec cOut = cIsRight ? cRightSide : cRightSide * -1.f;
        BendArm(apActor, arm, (cIsRight ? acRight : acLeft) + Vec{0.f, 0.f, 3.f}, cDown, cAhead, cDown - cAhead * 0.5f + cOut * 0.4f, cHow, 0.9f);
    }
    aLeftAt = {PlacedOf(pBody).At.x, PlacedOf(pBody).At.y, PlacedOf(pBody).At.z};
}

void HandsService::Climb(Actor* apActor, const glm::vec3& acLeft, const glm::vec3& acRight, const glm::vec3& acLeftFoot, const glm::vec3& acRightFoot, const glm::vec3& acAhead, float aHow, std::array<float, 3>& aLeftAt) noexcept
{
    NiNode* pBody = apActor->GetNiNode();
    if (!pBody || (apActor == PlayerCharacter::Get() && IsFirstPerson()))
        return;
    static BSFixedString s_head("NPC Head [Head]");
    struct Leg
    {
        BSFixedString Thigh, Calf, Foot;
    };
    static Leg s_legs[] = {{{"NPC L Thigh [LThg]"}, {"NPC L Calf [LClf]"}, {"NPC L Foot [Lft ]"}}, {{"NPC R Thigh [RThg]"}, {"NPC R Calf [RClf]"}, {"NPC R Foot [Rft ]"}}};
    Arm arm;
    if (!Find(apActor, false, arm))
        return;
    // Nothing has moved it since the last picture: the game stands still, and he hangs there already
    if (arm.Wrist.x == aLeftAt[0] && arm.Wrist.y == aLeftAt[1] && arm.Wrist.z == aLeftAt[2])
        return;
    const float cHow = std::clamp(aHow, 0.f, 1.f);
    const Vec cUp{0.f, 0.f, 1.f}, cAhead = Unit(Vec{acAhead.x, acAhead.y, 0.f}), cSide = glm::cross(cAhead, cUp), cOver = glm::cross(cUp, cAhead);
    NiAVObject* pLegs[2][3]{};
    Turn level[2]{};
    for (int i = 0; i < 2; ++i)
    {
        pLegs[i][0] = pBody->GetByName(s_legs[i].Thigh), pLegs[i][1] = pBody->GetByName(s_legs[i].Calf), pLegs[i][2] = pBody->GetByName(s_legs[i].Foot);
        if (!pLegs[i][0] || !pLegs[i][1] || !pLegs[i][2])
            return;
        level[i] = PlacedOf(pLegs[i][2]).World;
    }
    // As the ladder leans, but looking up
    constexpr float kLeans = 0.62f, kLooksUp = 0.42f;
    TurnAll(pBody, About(cOver, kLeans * cHow), Vec{apActor->position.x, apActor->position.y, apActor->position.z});
    if (NiAVObject* pHead = pBody->GetByName(s_head))
        TurnAll(pHead, About(cOver, -(kLeans * 0.5f + kLooksUp) * cHow), PlacedOf(pHead).At);
    for (const bool cIsRight : {false, true})
    {
        if (!Find(apActor, cIsRight, arm))
            continue;
        const Vec cPalm = Unit(cAhead * 0.7f - cUp * 0.45f), cOut = cIsRight ? cSide : cSide * -1.f;
        BendArm(apActor, arm, cIsRight ? acRight : acLeft, cPalm, Beside(cUp + cAhead * 0.3f, cPalm), cUp * -0.8f + cOut * 0.6f - cAhead * 0.2f, cHow, 1.25f);
    }
    for (int i = 0; i < 2; ++i)
    {
        const Vec cHip = PlacedOf(pLegs[i][0]).At, cKnee = PlacedOf(pLegs[i][1]).At, cAnkle = PlacedOf(pLegs[i][2]).At;
        const float cThigh = glm::distance(cHip, cKnee), cShin = glm::distance(cKnee, cAnkle);
        if (cThigh < 10.f || cThigh > 90.f || cShin < 10.f || cShin > 90.f)
            continue;
        const Vec cGoes = cAnkle + ((i ? acRightFoot : acLeftFoot) - cAnkle) * cHow;
        const float cFar = std::clamp(glm::distance(cGoes, cHip), std::abs(cThigh - cShin) + 2.f, cThigh + cShin - 0.5f);
        const Vec cAlong = Unit(cGoes - cHip), cBends = Beside(cAhead + cUp * 0.45f + cSide * (i ? 0.3f : -0.3f), cAlong);
        const Vec cHas = cKnee - cHip, cWas = cHas - cAlong * glm::dot(cHas, cAlong);
        const Vec cOff = Beside((glm::length(cWas) > 0.5f ? Unit(cWas) : cBends) * (1.f - cHow) + cBends * cHow, cAlong);
        const float cCos = std::clamp((cThigh * cThigh + cFar * cFar - cShin * cShin) / (2.f * cThigh * cFar), -1.f, 1.f);
        const Vec cNew = cHip + cAlong * (cThigh * cCos) + cOff * (cThigh * std::sqrt(1.f - cCos * cCos));
        TurnAll(pLegs[i][0], Shortest(cKnee - cHip, cNew - cHip), cHip);
        const Vec cAt = PlacedOf(pLegs[i][1]).At;
        TurnAll(pLegs[i][1], Shortest(PlacedOf(pLegs[i][2]).At - cAt, cHip + cAlong * cFar - cAt), cAt);
        // The foot lies on the rung as it stood on the ground: what has been done to it since is taken back
        const Turn cIs = PlacedOf(pLegs[i][2]).World;
        Turn back;
        for (int row = 0; row < 3; ++row)
            back.Row[row] = {cIs.Row[0][row], cIs.Row[1][row], cIs.Row[2][row]};
        TurnAll(pLegs[i][2], level[i] * back, PlacedOf(pLegs[i][2]).At);
    }
    if (Find(apActor, false, arm))
        aLeftAt = {arm.Wrist.x, arm.Wrist.y, arm.Wrist.z};
}
