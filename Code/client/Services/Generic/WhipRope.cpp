#include <TiltedOnlinePCH.h>

#include <Services/SpecialAttackService.h>
#include <Services/WhipRope.h>
#include <Services/WhipSim.h>

#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <unordered_map>

// A whip's model is a grip and kPieces loose shapes called TgWhip00 and up (whip.py). As the model has them they lie rolled up like
// a snail: on the ground and in the inventory. Here they are laid along the rope, right before the picture is drawn
namespace
{
using namespace WhipSim;
using Clock = std::chrono::steady_clock;

constexpr float kFar = 4500.f;

// 1.7.104: of every node, and of every shape
constexpr size_t kName = 0x10, kParent = 0x30, kLocal = 0x48, kWorld = 0x7C, kBound = 0xE4, kOwnBound = 0x110;

template <class T> T& Of(void* apFrom, size_t aWhere) noexcept
{
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(apFrom) + aWhere);
}
NiNode* AsNode(NiAVObject* apObject) noexcept
{
    using TAsNode = NiNode*(NiAVObject*);
    return (*reinterpret_cast<TAsNode***>(apObject))[3](apObject);
}
struct Bound
{
    V Mid;
    float Radius;
};

struct Model
{
    NiNode* pRoot{};
    NiAVObject* pPieces[kPieces]{};
};

// The whip that hangs on this node, if there is one
bool Find(NiAVObject* apHolder, Model& aModel) noexcept
{
    NiNode* pHolder = apHolder ? AsNode(apHolder) : nullptr;
    for (uint16_t i = 0; pHolder && i < pHolder->children.length; ++i)
    {
        NiAVObject* pChild = pHolder->children.data[i];
        NiNode* pRoot = pChild ? AsNode(pChild) : nullptr;
        if (!pRoot || pRoot->children.length < kPieces)
            continue;
        int found = 0;
        for (uint16_t k = 0; k < pRoot->children.length; ++k)
        {
            NiAVObject* pPiece = pRoot->children.data[k];
            const char* pName = pPiece ? Of<const char*>(pPiece, kName) : nullptr;
            if (!pName || std::strncmp(pName, "TgWhip", 6) || pName[6] < '0' || pName[6] > '9' || pName[7] < '0' || pName[7] > '9')
                continue;
            const int cAt = (pName[6] - '0') * 10 + pName[7] - '0';
            if (cAt >= kPieces || aModel.pPieces[cAt])
                continue;
            aModel.pPieces[cAt] = pPiece;
            ++found;
        }
        if (found == kPieces)
        {
            aModel.pRoot = pRoot;
            return true;
        }
        aModel = {};
    }
    return false;
}

// 1.7.104: what this player sees of themselves in their own eyes is another body than the one the others see
NiNode* OwnBody(PlayerCharacter* apPlayer) noexcept
{
    using TBody = NiNode*(PlayerCharacter*, bool);
    return (*reinterpret_cast<TBody***>(apPlayer))[0x6F](apPlayer, true);
}

struct Held
{
    Rope Its;
    V Hand;  // against the feet, the last time
    bool HasHand{};
    Clock::time_point Seen;
};
std::unordered_map<uint64_t, Held> s_held;

void Lay(Held& aHeld, const Model& acModel, NiNode* apBody, Actor* apActor, bool aIsOwnEyes, float aSeconds) noexcept
{
    Hand hand;
    hand.Grip = Of<Place>(acModel.pRoot, kWorld);
    hand.Feet = {apActor->position.x, apActor->position.y, apActor->position.z};
    const float cTurn = apActor->rotation.z, cDown = std::clamp(apActor->rotation.x, -1.5f, 1.5f);
    hand.Ahead = {std::sin(cTurn) * std::cos(cDown), std::cos(cTurn) * std::cos(cDown), -std::sin(cDown)};
    hand.Aim = hand.Feet + V{0.f, 0.f, 92.f} + hand.Ahead * 200.f;
    hand.HasBody = !aIsOwnEyes;

    // A blow: once the hand comes to the front, or at the latest when the blow lands
    const V cHand = hand.Grip.At - hand.Feet;
    const V cFast = aHeld.HasHand && aSeconds > 1e-4f ? (cHand - aHeld.Hand) * (1.f / aSeconds) : V{};
    if (aSeconds > 1e-4f || !aHeld.HasHand)
        aHeld.Hand = cHand;
    aHeld.HasHand = true;
    const uint32_t cState = apActor->actorState.GetAttackState();
    const float cToFront = Dot(cFast, hand.Ahead);
    hand.IsStriking = cState == 3 || (cState == 2 && cToFront > 150.f) || (SpecialAttackService::IsMoving(apActor->formID) && cToFront > 200.f);

    aHeld.Its.Step(hand, aSeconds);
    Place pieces[kPieces];
    aHeld.Its.Pieces(hand, pieces);
    Bound around = Of<Bound>(acModel.pRoot, kBound);
    for (int i = 0; i < kPieces; ++i)
    {
        Of<Place>(acModel.pPieces[i], kWorld) = pieces[i];
        const Bound& cOwn = Of<Bound>(acModel.pPieces[i], kOwnBound);
        const float cRadius = std::clamp(cOwn.Radius, 1.f, 30.f) * pieces[i].Scale;
        const V cMid = pieces[i] * cOwn.Mid;
        Of<Bound>(acModel.pPieces[i], kBound) = {cMid, cRadius};
        around.Radius = std::max(around.Radius, Long(cMid - around.Mid) + cRadius);
    }
    // Whatever holds it has to be seen when only the whip is
    NiAVObject* pUp = acModel.pRoot;
    for (int i = 0; pUp && i < 40; ++i)
    {
        Bound& its = Of<Bound>(pUp, kBound);
        its.Radius = std::max(its.Radius, Long(its.Mid - around.Mid) + around.Radius);
        if (pUp == static_cast<NiAVObject*>(apBody))
            break;
        pUp = Of<NiAVObject*>(pUp, kParent);
    }
}
} // namespace

void WhipRope::Draw() noexcept
{
    static Clock::time_point s_last{};
    const auto cNow = Clock::now();
    float passed = std::clamp(std::chrono::duration<float>(cNow - s_last).count(), 0.f, .1f);
    s_last = cNow;
    PlayerCharacter* const pPlayer = PlayerCharacter::Get();
    const Mod* pMod = pPlayer ? ModManager::Get()->GetByName("TogetherRelics.esp") : nullptr;
    const uint32_t cWhip = pMod && pMod->IsLoaded() ? pMod->GetFormId(0x81A) : 0;
    if (!cWhip || !pPlayer->GetNiNode())
        return;
    if (UI* const pUI = UI::Get(); pUI && pUI->IsGamePaused())
        passed = 0.f;

    static BSFixedString s_right("WEAPON"), s_left("SHIELD"), s_sheath("WeaponSword");
    static Place s_rolled[kPieces];
    static bool s_isRolled = false;
    if (!s_isRolled)
    {
        s_isRolled = true;
        Rolled(s_rolled);
    }
    const auto cLook = [&](Actor* apActor, NiNode* apBody, bool aIsOwnEyes) {
        const TESForm *pRight = apActor->GetEquippedWeapon(1), *pLeft = apActor->GetEquippedWeapon(0);
        const bool cIsIn[2]{pRight && pRight->formID == cWhip, pLeft && pLeft->formID == cWhip};
        if (!apBody || (!cIsIn[0] && !cIsIn[1]))
            return;
        for (int side = 0; side < 2; ++side)
        {
            Model model;
            if (!cIsIn[side] || !Find(apBody->GetByName(side ? s_left : s_right), model))
                continue;
            Held& held = s_held[static_cast<uint64_t>(apActor->formID) << 2 | (aIsOwnEyes ? 2 : 0) | side];
            if (cNow - held.Seen > std::chrono::milliseconds(400))
                held = {};
            held.Seen = cNow;
            Lay(held, model, apBody, apActor, aIsOwnEyes, passed);
        }
        Model hung;
        if (cIsIn[0] && Find(apBody->GetByName(s_sheath), hung))
            for (int i = 0; i < kPieces; ++i)
                Of<Place>(hung.pPieces[i], kLocal) = s_rolled[i]; // from the next picture on it hangs like that by itself
    };
    cLook(pPlayer, pPlayer->GetNiNode(), false);
    cLook(pPlayer, OwnBody(pPlayer), true);
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == pPlayer || !pActor->GetNiNode() || pActor->IsDead())
            continue;
        const float dx = pActor->position.x - pPlayer->position.x, dy = pActor->position.y - pPlayer->position.y;
        if (dx * dx + dy * dy < kFar * kFar)
            cLook(pActor, pActor->GetNiNode(), false);
    }
    if (s_held.size() > 16)
        std::erase_if(s_held, [&](const auto& acOne) { return cNow - acOne.second.Seen > std::chrono::seconds(5); });

    static const bool s_isTest = GetEnvironmentVariableA("STR_TESTDIR", nullptr, 0) > 0;
    static Clock::time_point s_told{};
    if (s_isTest && cNow - s_told > std::chrono::seconds(3))
    {
        s_told = cNow;
        for (const auto& [key, held] : s_held)
            if (cNow == held.Seen)
            {
                const V &cTip = held.Its.At[0], &cEnd = held.Its.At[kPieces];
                spdlog::info("Whip test: {:X} own eyes {} side {}, grip {:.0f} {:.0f} {:.0f}, point {:.0f} {:.0f} {:.0f}, thrown {:.2f}, took {:.3f} ms", key >> 2, (key & 2) != 0, key & 1, cTip.x, cTip.y, cTip.z, cEnd.x, cEnd.y, cEnd.z,
                    held.Its.Thrown, std::chrono::duration<float, std::milli>(Clock::now() - cNow).count());
            }
    }
}
