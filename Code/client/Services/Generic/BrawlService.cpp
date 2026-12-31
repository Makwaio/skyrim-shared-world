#include <TiltedOnlinePCH.h>
#include <Services/ModKeys.h>

#include <Services/BrawlService.h>
#include <Services/SpecialStride.h>
#include <Services/GoreService.h>
#include <Services/BrawlTools.h>
#include <Services/CombatMovesService.h>
#include <Services/DragonbornService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/SpecialAttackService.h>
#include <Services/TakedownService.h>
#include <Services/TransportService.h>
#include <Services/VoiceService.h>

#include <Events/BoundUnderEvent.h>
#include <Events/BoundUpEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyBrawl.h>
#include <Messages/RequestBrawl.h>

#include <AI/AIProcess.h>
#include <AI/Movement/PlayerControls.h>
#include <Camera/PlayerCamera.h>
#include <Components.h>
#include <DInputHook.hpp>
#include <Services/HitFeel.h>
#include <Services/TrainingPartner.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>

// The bare hands' own animations and what they do. Drawn so that every one of them begins and ends in the same guard: the next
// may follow as soon as the fist or the foot has landed, and the behavior files blend 0.14 seconds between them.
namespace
{
using namespace BrawlTools;

constexpr size_t kFreeLook = 0xD4;                   // of the state of the view from outside: how far it was turned round the player

constexpr auto kHeldFrom = 220ms;     // a button down that long means the other move
constexpr auto kWheelFrom = 300ms;    // the command wheel opens from here on
constexpr auto kSlashWaits = 450ms;   // so long the weapon's own slash is tried after a kick
constexpr auto kPressLasts = 650ms;   // so long a press waits for its turn
constexpr auto kChainLasts = 1100ms;  // and so long the punches count as one row
constexpr auto kSpinAgain = 1300ms;   // the second turn after the first is the jumping one
constexpr auto kViewBack = 450ms;     // after the last move that had to be seen from outside
constexpr float kFrontCone = 60.f * kPi / 180.f, kWideCone = 105.f * kPi / 180.f, kStepCone = 55.f * kPi / 180.f;
constexpr float kGripFar = 52.f, kChokeFar = 17.f; // where whoever is held stands, as the animations are drawn
constexpr float kBig = 200.f;                       // from here on nobody falls over
constexpr float kDownBehind = 170.f, kDownNear = 110.f, kDownReach = 230.f; // whoever lies further off is only meant when nobody stands ahead
constexpr auto kIdleHold = 1500ms;                  // 30/12/2026: without a movement they shove one off after that
constexpr float kLongHold = 8.f;                    // seconds with knees and headbutts, less for whoever is stronger
constexpr float kHoldsFor = 4.8f, kPinsFor = 12.f, kPinsWeak = 40.f; // seconds
constexpr float kThrowsOff = 0.4f;                  // of their health: whoever has more can throw off who sits on them
constexpr auto kFirstTry = 1400ms, kNextTry = 1500ms;
constexpr float kLeastThrow = 0.2f, kMostThrow = 0.6f; // how often it works, right above that and with all of their health
constexpr float kElbowSide = -8.f, kElbowAhead = 117.f; // where the elbow lands, as it is drawn
constexpr int kShakes = 9;                          // presses until a player is out of somebody's hands
constexpr float kUnderFor = 4.5f;                   // seconds another player can be sat on
constexpr auto kNotAgain = 7s;                      // no player is thrown about without end
constexpr float kPlayerFalls = 0.35f;               // how often a good kick takes a player off their feet
constexpr float kTired = 0.55f;                     // of a blow without any stamina left
constexpr float kBareHands = 0.22f;                // of what these arts are worth with claws or daggers. A quarter was still too much (30/12/2026)
constexpr float kCounter = 1.5f;                    // right out of a dodge
constexpr auto kSqueeze = 900ms;

// How a blow meets somebody: how far ahead of whoever strikes the fist, elbow, knee or foot is at that moment, as it is drawn
// (tools/contact.py), what of the other body it goes to, and which limb the last bit of the way is done with
struct Contact
{
    float Fits;
    uint8_t Part; // HitFeel::Touch
    uint8_t Limb, Other; // the first blow and every second one after it, the ones between
    uint8_t Heard;
    float Loud;
    float Long{}; // from the ankle to the part of the foot or the shin that strikes, 0 as usual
};
constexpr uint8_t kNoLimb = 9, kBoth = 8;
constexpr Contact ContactOf(uint8_t aMove) noexcept
{
    using Touch = HitFeel::Touch;
    switch (aMove)
    {
    case BrawlMove::kJab: return {54.f, Touch::kHead, 1, 1, kFlesh, 0.75f};
    case BrawlMove::kCross: return {70.f, Touch::kHead, 0, 0, kFlesh, 1.f};
    case BrawlMove::kElbow: return {52.f, Touch::kHead, 4, 4, kPunched, 0.8f};
    case BrawlMove::kHook: return {51.f, Touch::kHead, 1, 1, kFlesh, 1.f};
    case BrawlMove::kBackfist: return {58.f, Touch::kHead, 0, 0, kPunched, 0.85f};
    case BrawlMove::kUpper: return {47.f, Touch::kHead, 0, 0, kPunched, 1.f};
    case BrawlMove::kRound: return {73.f, Touch::kChest, 2, 2, kKicked, 0.9f};
    case BrawlMove::kRoundLeft: return {70.f, Touch::kChest, 3, 3, kKicked, 0.9f};
    case BrawlMove::kLowKick: return {71.f, Touch::kThigh, 2, 2, kKicked, 0.8f, -8.f};
    case BrawlMove::kBlows: return {48.f, Touch::kBelly, 1, 0, kFlesh, 0.85f};
    case BrawlMove::kBurst: return {55.f, Touch::kHead, 1, 0, kFlesh, 0.9f};
    case BrawlMove::kFront: return {80.f, Touch::kBelly, 2, 2, kShoved, 1.f, 22.f};
    case BrawlMove::kSpin: return {73.f, Touch::kChest, 2, 2, kKicked, 1.f};
    case BrawlMove::kFly: return {74.f, Touch::kChest, 2, 2, kKicked, 1.f};
    case BrawlMove::kTornado: return {74.f, Touch::kHead, 2, 2, kKicked, 1.f};
    case BrawlMove::kSomersault: return {46.f, Touch::kHead, kNoLimb, kNoLimb, kKicked, 0.9f};
    case BrawlMove::kSweep: return {70.f, Touch::kShin, 2, 2, kPunched, 0.8f, 4.f};
    case BrawlMove::kKnee: return {47.f, Touch::kBelly, 6, 6, kPunched, 1.f};
    case BrawlMove::kHeel: return {76.f, Touch::kChest, 2, 2, kKicked, 1.f};
    case BrawlMove::kSide: return {72.f, Touch::kChest, 3, 3, kKicked, 1.f};
    case BrawlMove::kSuperman: return {84.f, Touch::kHead, 0, 0, kPunched, 1.f};
    case BrawlMove::kSlam: return {36.f, Touch::kChest, kNoLimb, kNoLimb, kShoved, 1.f};
    case BrawlMove::kPalm: return {70.f, Touch::kChest, kBoth, kBoth, kShoved, 1.f, 16.f};
    case BrawlMove::kStomp: return {0.f, Touch::kChest, kNoLimb, kNoLimb, kSmash, 0.9f};
    case BrawlMove::kSoar: return {70.f, Touch::kChest, 3, 3, kKicked, 1.f};
    case BrawlMove::kHoldKnee: return {0.f, Touch::kBelly, kNoLimb, kNoLimb, kPunched, 1.f};
    case BrawlMove::kButt: return {0.f, Touch::kHead, kNoLimb, kNoLimb, kHard, 1.f};
    case BrawlMove::kThrow: return {0.f, Touch::kChest, kNoLimb, kNoLimb, kShoved, 1.f};
    case BrawlMove::kTakedown:
    case BrawlMove::kSuplex:
    case BrawlMove::kSweepSlam:
    case BrawlMove::kElbowDrop: return {0.f, Touch::kChest, kNoLimb, kNoLimb, kLands, 1.f};
    case BrawlMove::kPileDriver: return {0.f, Touch::kHead, kNoLimb, kNoLimb, kLands, 1.f};
    case BrawlMove::kTackle: return {40.f, Touch::kBelly, kNoLimb, kNoLimb, kShoved, 1.f};
    case BrawlMove::kPounce: return {40.f, Touch::kChest, kNoLimb, kNoLimb, kStabs, 1.f};
    case BrawlMove::kGroin: return {0.f, Touch::kBelly, kNoLimb, kNoLimb, kPunched, 1.f};
    case BrawlMove::kPress:
    case BrawlMove::kMonkey:
    case BrawlMove::kHipLeft:
    case BrawlMove::kHipRight: return {0.f, Touch::kChest, kNoLimb, kNoLimb, kShoved, 1.f};
    case BrawlMove::kSnap: return {0.f, Touch::kHead, kNoLimb, kNoLimb, kHard, 1.f};
    case BrawlMove::kBehead: return {0.f, Touch::kHead, kNoLimb, kNoLimb, kStabs, 1.f};
    case BrawlMove::kPoundRight: return {0.f, Touch::kHead, 0, 0, kFlesh, 1.f};
    case BrawlMove::kPoundLeft: return {0.f, Touch::kHead, 1, 1, kPunched, 0.8f};
    case BrawlMove::kStabRight:
    case BrawlMove::kStabLeft: return {0.f, Touch::kChest, kNoLimb, kNoLimb, kStabs, 1.f};
    case BrawlMove::kGrab: return {48.f, Touch::kChest, kNoLimb, kNoLimb, kCloth, 1.f};
    case BrawlMove::kChoke: return {0.f, Touch::kHead, kNoLimb, kNoLimb, kStruggles, 0.7f};
    case BrawlMove::kForearm: return {52.f, Touch::kHead, 4, 4, kPunched, 1.f};
    case BrawlMove::kForearmLeft: return {46.f, Touch::kHead, 5, 5, kPunched, 1.f};
    case BrawlMove::kChop: return {55.f, Touch::kChest, 0, 0, kFlesh, 1.f};
    case BrawlMove::kEuro: return {42.f, Touch::kHead, 4, 4, kPunched, 1.f};
    case BrawlMove::kBoot: return {62.f, Touch::kHead, 2, 2, kKicked, 1.f};
    case BrawlMove::kKneeLift: return {52.f, Touch::kBelly, 6, 6, kPunched, 1.f};
    case BrawlMove::kLariat: return {56.f, Touch::kHead, 4, 4, kPunched, 1.f};
    case BrawlMove::kDropkick: return {76.f, Touch::kChest, kNoLimb, kNoLimb, kKicked, 1.f};
    case BrawlMove::kLegDrop: return {0.f, Touch::kChest, kNoLimb, kNoLimb, kLands, 1.f};
    default: return {0.f, Touch::kChest, kNoLimb, kNoLimb, kSoundMax, 0.f};
    }
}
// Which hand it is in a row of blows, as they are drawn, and where the last one goes: up under the chin
constexpr uint8_t LimbOf(uint8_t aMove, uint8_t aBlow) noexcept
{
    const Contact cContact = ContactOf(aMove);
    if (aMove == BrawlMove::kBlows)
        return aBlow == 1 ? 1 : 0;
    return aBlow % 2 ? cContact.Other : cContact.Limb;
}
constexpr uint8_t PartOf(uint8_t aMove, uint8_t aBlow) noexcept
{
    return aMove == BrawlMove::kBlows && aBlow == 3 ? static_cast<uint8_t>(HitFeel::Touch::kHead) : ContactOf(aMove).Part;
}
// How it sends whoever it meets: over to the left of whoever strikes (below 0 to the right), up under the chin, and how hard
struct Sent
{
    float Side, Up, Hard;
};
constexpr Sent SentBy(uint8_t aMove, uint8_t aBlow) noexcept
{
    switch (aMove)
    {
    case BrawlMove::kJab: return {0.f, 0.f, 0.8f};
    case BrawlMove::kCross: return {0.35f, 0.f, 1.15f};
    case BrawlMove::kElbow: return {-0.9f, 0.f, 1.2f};
    case BrawlMove::kHook: return {-1.f, 0.f, 1.3f};
    case BrawlMove::kBackfist: return {-1.f, 0.f, 1.5f};
    case BrawlMove::kUpper: return {0.f, 1.f, 1.6f};
    case BrawlMove::kRound: return {0.8f, 0.f, 1.6f};
    case BrawlMove::kRoundLeft: return {-0.8f, 0.f, 1.6f};
    case BrawlMove::kLowKick: return {0.5f, 0.f, 1.3f};
    case BrawlMove::kBlows: return {aBlow == 1 ? -0.4f : 0.4f, aBlow == 3 ? 1.f : 0.f, aBlow == 3 ? 1.5f : 1.f};
    case BrawlMove::kBurst: return {aBlow % 2 ? -0.5f : 0.5f, aBlow == 7 ? 1.f : 0.f, 0.9f};
    case BrawlMove::kTornado: return {0.8f, 0.f, 2.f};
    case BrawlMove::kFront:
    case BrawlMove::kPalm:
    case BrawlMove::kKnee:
    case BrawlMove::kKneeLift:
    case BrawlMove::kHoldKnee: return {0.f, 0.f, 1.6f};
    case BrawlMove::kSuperman: return {0.f, 0.f, 1.8f};
    case BrawlMove::kForearm: return {0.9f, 0.f, 1.3f};
    case BrawlMove::kForearmLeft: return {-0.9f, 0.f, 1.3f};
    case BrawlMove::kChop: return {0.f, 0.f, 1.5f};
    case BrawlMove::kEuro: return {0.f, 1.f, 1.6f};
    default: return {0.f, 0.f, 1.3f};
    }
}
// From when on somebody who is thrown is in nobody's hands any more, and where they land: ahead of whoever throws, to their right
struct Landing
{
    float LetsGo, Ahead, Side;
};
constexpr Landing LandingOf(uint8_t aMove) noexcept
{
    switch (aMove)
    {
    case BrawlMove::kThrow: return {0.50f, 32.f, -178.f};
    case BrawlMove::kPress: return {1.62f, 220.f, 18.f};
    case BrawlMove::kMonkey: return {0.86f, -122.f, -2.f};
    case BrawlMove::kHipLeft: return {0.60f, 20.f, -100.f};
    case BrawlMove::kHipRight: return {0.60f, 20.f, 100.f};
    case BrawlMove::kSuplex: return {0.60f, -198.f, 4.f};
    default: return {};
    }
}
constexpr float kSoarFar = 650.f, kSoarFast = 720.f; // how far off somebody may be for the long kick, and how fast it goes

constexpr uint8_t kPunches[]{BrawlMove::kJab, BrawlMove::kCross, BrawlMove::kElbow, BrawlMove::kHook, BrawlMove::kBackfist, BrawlMove::kUpper};

std::atomic<bool> s_takes{false}, s_busy{false}, s_roots{false}, s_walks{false}, s_goesAhead{false};
std::atomic<uint8_t> s_ways{0}; // which of the walking keys are down: 1 ahead, 2 back, 4 left, 8 right
// Claws or daggers in hand: their slashes stay the game's own, except while s_owns, when one of these movements runs
std::atomic<bool> s_blades{false}, s_owns{false}, s_wheel{false};
std::atomic<bool> s_wasHit{false};
std::atomic<uint32_t> s_satOn{0};
std::atomic<bool> s_drops{false}; // with claws or daggers in the air over somebody who lies: the next left click is ours
std::atomic<bool> s_legs{false}; // any other weapon is out: the hands belong to it, only the kick is ours
bool s_claws = false; // only the game's own thread, as the next one
bool s_isLeftArmed = false;
std::atomic<bool> s_isWrestler{false}, s_isBare{false};
// Each blow winds up where the one before it ended: right forearm, left forearm, European uppercut, chop, once round into the clothesline
constexpr uint8_t kForearms[]{BrawlMove::kForearm, BrawlMove::kForearmLeft, BrawlMove::kEuro, BrawlMove::kChop, BrawlMove::kLariat};
constexpr float kLegSide = 4.f, kLegAhead = 56.f; // where the back of the leg lands, as it is drawn
constexpr bool IsDrop(uint8_t aMove) noexcept { return aMove == BrawlMove::kElbowDrop || aMove == BrawlMove::kLegDrop; }
// Who else stands like a wrestler, until when. They say so every few seconds
std::unordered_map<uint32_t, Clock::time_point> s_wrestlers;
std::atomic<uint32_t> s_buttonDown{0}, s_buttonPressed[2]{};
std::mutex s_lock;
std::vector<uint32_t> s_held; // the lock above
std::vector<std::pair<void**, void*>> s_unlinked; // only the input's own thread
bool IsHeld_(const Actor* apActor) noexcept
{
    return BrawlService::IsHeld(apActor);
}

struct HitData
{
    uint8_t pad0[0x50];
    float Total, Physical, Limb, Blocked, Resisted;
};
struct Blow
{
    const Actor* pVictim{};
    float Factor{1.f}; // of what the game makes of the blow
    float Worth{};     // or what it does before the armor, whatever is in the hand; the more of the two when both are given
    float Was{}, Is{};
    float Most{}; // it takes no more than this, 0 is as much as it does
};
thread_local Blow s_blow;

// A button as the game's input gets to know it, see PlayerControls.cpp
struct Button
{
    void* pVtable;
    uint32_t Device, Type;
    Button* pNext;
    BSFixedString Name;
    uint32_t IdCode;
    uint32_t Pad;
    float Value, HeldFor;
};
static_assert(offsetof(Button, Value) == 0x28);

// Whoever this player just laid hands on is meant by the next moves too, whatever they were before: a guard, a merchant, a follower
std::unordered_map<uint32_t, Clock::time_point> s_quarrels;
bool IsQuarrel(const Actor* apActor) noexcept
{
    const auto it = s_quarrels.find(apActor->formID);
    return it != s_quarrels.end() && Clock::now() < it->second;
}

bool IsEnemy(Actor* apActor, Actor* apOf) noexcept
{
    if (IsRemotePlayer(apActor))
        return World::Get().GetServerSettings().PvpEnabled;
    if ((IsQuarrel(apActor) || TrainingPartner::IsOne(apActor)) && apOf == PlayerCharacter::Get()) // a partner is meant from the first blow on
        return true;
    return apActor->GetCombatTarget() == apOf || Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apActor, apOf);
}

bool CanFall(Actor* apActor) noexcept
{
    return !IsRestrained(apActor) && apActor->GetNiNode() && apActor->currentProcess && !apActor->IsDead() && !apActor->actorState.IsBleedingOut() && !apActor->GetExtension()->IsPlayer() && Height(apActor) < kBig && !IsDragon(apActor) &&
           !IsActor("IsOnMount", apActor);
}

// Another player can count as knocked down in this game long after they got up in their own: what counts is where the hips are
bool IsStanding(Actor* apActor) noexcept
{
    const auto cHips = BoneOf(apActor, "NPC Pelvis [Pelv]"), cHead = BoneOf(apActor, "NPC Head [Head]");
    return IsRemotePlayer(apActor) && cHips && cHead && cHips->z - apActor->position.z > 45.f && cHead->z - cHips->z > 25.f;
}

bool IsDown(Actor* apActor) noexcept
{
    return apActor->actorState.IsKnockedDown() && !IsStanding(apActor);
}

// Everybody these hands may touch at all: no children, nobody of one's own side
template <class T> void ForOthers(PlayerCharacter* apPlayer, T&& aDo, bool aIsAnybody = false) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == apPlayer || !pActor->GetNiNode() || pActor->IsDead() || pActor->IsDisabled() || Far(apPlayer->position, pActor->position) > 700.f || DragonbornService::IsPeace(apPlayer, pActor))
            continue;
        if (IsRemotePlayer(pActor) ? !World::Get().GetServerSettings().PvpEnabled : !aIsAnybody && IsActor("IsPlayerTeammate", pActor) && !IsQuarrel(pActor))
            continue;
        if (!IsChild(pActor))
            aDo(pActor);
    }
}

// From here on they go back to their guard. The next move always gets its chance before that
float EndOf(const BrawlMove& acMove) noexcept
{
    return std::max(acMove.Seconds - kBrawlBackIn, acMove.Next + 0.03f);
}

bool IsGettingUp(const Actor* apActor) noexcept
{
    return apActor->actorState.GetKnockState() == 6;
}

// Another player who just went down under us: their own game keeps them there a moment longer than their picture in this one
constexpr auto kFreshFor = 3000ms;
struct Fresh
{
    uint32_t Actor{};
    std::chrono::steady_clock::time_point Until{};
} s_fresh;

bool IsFresh(const Actor* apActor) noexcept
{
    return apActor->formID == s_fresh.Actor && std::chrono::steady_clock::now() < s_fresh.Until;
}

// The closest one who lies on the ground, alive. Whoever was thrown often lands behind who threw them
Actor* FindDown(PlayerCharacter* apPlayer, float aReach, bool aIsAllRound, float aBelow = 80.f) noexcept
{
    Actor* pFound = nullptr;
    float best = aReach;
    ForOthers(apPlayer,
        [&](Actor* apActor)
        {
            if ((!IsFresh(apActor) && (!apActor->actorState.IsKnockedDown() || (IsRemotePlayer(apActor) && IsGettingUp(apActor)))) || !IsEnemy(apActor, apPlayer) || apActor->position.z - apPlayer->position.z > 80.f || apPlayer->position.z - apActor->position.z > aBelow)
                return;
            const NiPoint3 cAt = BoneOf(apActor, "NPC Pelvis [Pelv]").value_or(apActor->position);
            const float cFar = Far(apPlayer->position, cAt);
            if (cFar < best && (cFar < (aIsAllRound ? kDownBehind : 60.f) || std::abs(Beside(apPlayer, cAt)) < kWideCone))
            {
                best = cFar;
                pFound = apActor;
            }
        });
    if (!pFound || best < kDownNear)
        return pFound;
    bool stands = false;
    ForOthers(apPlayer,
        [&](Actor* apActor)
        {
            stands = stands || (!IsDown(apActor) && !IsFresh(apActor) && IsEnemy(apActor, apPlayer) && Far(apPlayer->position, apActor->position) < best + 30.f && std::abs(Beside(apPlayer, apActor->position)) < kStepCone);
        });
    return stands ? nullptr : pFound;
}

// Whoever was thrown, taken down or kicked over stays there for a while, in every player's game by itself, so that there is time to get to
// them. The game gets a body up as soon as it lies still
struct Stay
{
    std::chrono::steady_clock::time_point Fell{}, Until{}, Again{}, Rose{};
};
std::unordered_map<uint32_t, Stay> s_stays;
std::chrono::steady_clock::time_point s_wantsUp{}; // this player lies there and pressed an attack button
constexpr auto kUpFrom = 1300ms;
std::chrono::steady_clock::time_point s_felledAt{}; // by somebody's fists or feet
constexpr auto kStaysThrown = 4500ms, kStaysKicked = 3000ms, kJustUp = 700ms;
constexpr float kRisingHead = 50.f; // the head that far over the ground: no longer lying

float HeadOver(Actor* apActor) noexcept
{
    const auto cHead = BoneOf(apActor, "NPC Head [Head]");
    return cHead ? cHead->z - apActor->position.z : 0.f;
}

// Half up, or only just on their feet
bool IsRising(Actor* apActor) noexcept
{
    const auto it = s_stays.find(apActor->formID);
    const bool cIsJustUp = !apActor->actorState.IsKnockedDown() && it != s_stays.end() && std::chrono::steady_clock::now() - it->second.Rose < kJustUp;
    return (IsGettingUp(apActor) || cIsJustUp) && HeadOver(apActor) > kRisingHead;
}

Actor* FindRising(PlayerCharacter* apPlayer, float aReach) noexcept
{
    Actor* pFound = nullptr;
    float best = aReach;
    ForOthers(apPlayer,
        [&](Actor* apActor)
        {
            if (!IsRising(apActor) || !IsEnemy(apActor, apPlayer) || std::abs(apActor->position.z - apPlayer->position.z) > 80.f)
                return;
            const float cFar = Far(apPlayer->position, apActor->position);
            if (cFar < best && (cFar < kDownBehind || std::abs(Beside(apPlayer, apActor->position)) < kWideCone))
            {
                best = cFar;
                pFound = apActor;
            }
        });
    if (!pFound || best < kDownNear)
        return pFound;
    bool stands = false;
    ForOthers(apPlayer, [&](Actor* apActor) { stands = stands || (apActor != pFound && !apActor->actorState.IsKnockedDown() && IsEnemy(apActor, apPlayer) && Far(apPlayer->position, apActor->position) < best && std::abs(Beside(apPlayer, apActor->position)) < kStepCone); });
    return stands ? nullptr : pFound;
}

// Which way up a body lies: across the shoulders and from the hips to the head, the chest looks to where the two cross
bool LiesOnFront(Actor* apActor) noexcept
{
    const auto cLeft = BoneOf(apActor, "NPC L UpperArm [LUar]"), cRight = BoneOf(apActor, "NPC R UpperArm [RUar]"), cHead = BoneOf(apActor, "NPC Head [Head]"), cHips = BoneOf(apActor, "NPC Pelvis [Pelv]");
    if (!cLeft || !cRight || !cHead || !cHips)
        return false;
    return (cHead->x - cHips->x) * (cRight->y - cLeft->y) - (cHead->y - cHips->y) * (cRight->x - cLeft->x) < 0.f;
}

float HealthOf(Actor* apActor) noexcept
{
    return apActor->GetActorValue(ActorValueInfo::kHealth) / std::max(apActor->GetActorPermanentValue(ActorValueInfo::kHealth), 1.f);
}

// Why somebody can't be grabbed, nothing when they can. Never children
const char* WhyNot(PlayerCharacter* apPlayer, Actor* apActor) noexcept
{
    if (IsChild(apActor))
        return "Children stay out of it.";
    if (IsRemotePlayer(apActor) && !World::Get().GetServerSettings().PvpEnabled)
        return "Players can't fight each other on this server.";
    if (DragonbornService::IsPeace(apPlayer, apActor))
        return "There is peace between you.";
    if (IsDragon(apActor) || IsAnimal(apActor))
        return "You can only grab people.";
    if (Height(apActor) >= kTallest)
        return "Too big to grab.";
    if (Height(apActor) <= kShortest)
        return "Too small to grab.";
    if (IsHeld_(apActor))
        return "Somebody already has hold of them.";
    if (IsActor("IsOnMount", apActor))
        return "They are on a horse.";
    if (apActor->actorState.IsInFurniture())
        return "Not while they sit or work there.";
    if (apActor->actorState.IsBleedingOut())
        return "They are already on their knees.";
    return CanBeHeld(apActor) ? nullptr : "You can't get hold of them.";
}

// Out of somebody's hands and through the air
constexpr bool IsHurled(uint8_t aEffect) noexcept
{
    return aEffect == BrawlMove::kHurled || aEffect == BrawlMove::kHurledOn || aEffect == BrawlMove::kHurledBack || aEffect == BrawlMove::kHurledRight;
}
// They fly away from there
NiPoint3 HurledFrom(const Actor* apBy, uint8_t aEffect) noexcept
{
    NiPoint3 from = aEffect == BrawlMove::kHurledOn ? Ahead(apBy, -70.f) : aEffect == BrawlMove::kHurledBack ? Ahead(apBy, 175.f) : Ahead(apBy, 40.f, aEffect == BrawlMove::kHurledRight ? -120.f : 120.f);
    if (aEffect == BrawlMove::kHurledOn || aEffect == BrawlMove::kHurledBack)
        from.z -= 25.f;
    return from;
}
// Has landed on the back already
bool HasLanded(Actor* apActor) noexcept
{
    const auto cHips = BoneOf(apActor, "NPC Pelvis [Pelv]");
    return cHips && cHips->z < apActor->position.z + 42.f;
}
// A kick or a blow takes them off their feet from where it meets them: high up they go over backwards, a sweep takes the legs away to the side it goes
NiPoint3 FelledFrom(const Actor* apBy, const Actor* apWhom, uint8_t aMove) noexcept
{
    if (aMove == BrawlMove::kSweep)
    {
        const float cX = apWhom->position.x - apBy->position.x, cY = apWhom->position.y - apBy->position.y, cFar = std::max(1.f, std::hypot(cX, cY));
        NiPoint3 from = apWhom->position; // from their left: the sweeping leg comes from the right of whoever strikes
        from.x += cY / cFar * 60.f - cX / cFar * 25.f;
        from.y += -cX / cFar * 60.f - cY / cFar * 25.f;
        return from;
    }
    NiPoint3 from = apBy->position;
    const uint8_t cPart = ContactOf(aMove).Part;
    from.z += (cPart == HitFeel::Touch::kHead ? 100.f : cPart == HitFeel::Touch::kChest ? 80.f : cPart == HitFeel::Touch::kBelly ? 60.f : 20.f) * SizeOf(apWhom);
    return from;
}
// Right onto somebody out of a dash
constexpr bool IsLeap(uint8_t aMove) noexcept
{
    return aMove == BrawlMove::kTackle || aMove == BrawlMove::kPounce;
}
// Whoever was thrown last by this player, as long as they fly
struct Thrown
{
    uint32_t Actor{};
    Clock::time_point From{}, Until{};
    std::vector<uint32_t> Met;
};
Thrown s_thrown;
uint8_t s_struckWith = BrawlMove::kNone; // the last blow that hurt somebody, for how they fall

// Along a line through the world: how far of it is free, 1 when nothing is in the way. Function table entry 0x33 of the cell's own physics, as GorePieces.cpp asks it
struct alignas(16) Ray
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
    alignas(16) float Way[4]{};
    void* pCollectors[4]{};
    bool HasFailed{};
};
static_assert(offsetof(Ray, Filter) == 0x24 && offsetof(Ray, Normal) == 0x30 && offsetof(Ray, Part) == 0x40 && offsetof(Ray, Keys) == 0x50 && offsetof(Ray, pBody) == 0x80 && offsetof(Ray, HasFailed) == 0xC0);
float FreeUntil(const Actor* apIn, const NiPoint3& acFrom, const NiPoint3& acTo) noexcept
{
    using TGetWorld = void*(TESObjectCELL*);
    POINTER_SKYRIMSE(TGetWorld, s_getWorld, 18995);
    void* pWorld = apIn->parentCell ? s_getWorld.Get()(apIn->parentCell) : nullptr;
    if (!pWorld)
        return 1.f;
    constexpr float kToHavok = 0.0142875f;
    float from = 0.f;
    for (int i = 0; i < 6; ++i)
    {
        Ray ray{};
        NiPoint3 start = acFrom;
        start.x += (acTo.x - acFrom.x) * from, start.y += (acTo.y - acFrom.y) * from, start.z += (acTo.z - acFrom.z) * from;
        ray.From[0] = start.x * kToHavok, ray.From[1] = start.y * kToHavok, ray.From[2] = start.z * kToHavok;
        ray.To[0] = acTo.x * kToHavok, ray.To[1] = acTo.y * kToHavok, ray.To[2] = acTo.z * kToHavok;
        ray.Filter = 19; // as debris: the ground, walls, things that stand there
        ray.Keys[0] = ~0u;
        using TPick = bool(void*, Ray*);
        (*reinterpret_cast<TPick***>(pWorld))[0x33](pWorld, &ray);
        if (ray.HasFailed || !ray.pBody)
            return 1.f;
        const float cHit = from + (1.f - from) * ray.Part;
        const uint32_t cLayer = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(ray.pBody) + 0x2C) & 0x7F;
        // loose things, weapons, arrows, people, what only starts something: nobody lands against those
        const bool cIsLoose = (cLayer >= 4 && cLayer <= 8) || cLayer == 10 || cLayer == 11 || cLayer == 12 || cLayer == 15 || cLayer == 19 || cLayer == 20 || cLayer == 22 || cLayer == 30 || cLayer == 33;
        if (!cIsLoose)
        {
            spdlog::info("Martial arts: something of layer {} is in the way at {:.2f}", cLayer, cHit);
            return cHit;
        }
        from = cHit + 0.03f;
        if (from >= 1.f)
            return 1.f;
    }
    return 1.f;
}

// The throw that is on its way: whether there is room for the way it is drawn, and how much higher the ground is where they land
struct
{
    Clock::time_point Of{};
    bool IsDrawn{}, Flies{};
    float Higher{}, From{}, Until{};
    NiPoint3 Spot{}; // where they stood when the hands let go: whoever throws may turn meanwhile
    float Turn{};
} s_landing;
float s_atLeast = 0.f; // what the next blow does before the armor, if it would do less

// Whoever gave up under somebody, in every game, as long as that one sits there
std::vector<uint32_t> s_givenUp;
bool HasGivenUp(uint32_t aId) noexcept
{
    return std::find(s_givenUp.begin(), s_givenUp.end(), aId) != s_givenUp.end();
}
bool s_isJumpedFromBehind = false; // while a leap onto somebody's back is dealt with

// What lies under somebody who sits on them does meanwhile
constexpr uint8_t VictimOf(uint8_t aMove, uint8_t aHow) noexcept
{
    if (aMove >= BrawlMove::kMax)
        return BrawlMove::kNone;
    if (aHow < 2)
        return kBrawlMoves[aMove].Victim;
    const bool cIsPounded = aMove == BrawlMove::kPoundRight || aMove == BrawlMove::kPoundLeft || aMove == BrawlMove::kStabRight || aMove == BrawlMove::kStabLeft;
    if (cIsPounded)
        return aHow == 3 ? BrawlMove::kStruckFront : BrawlMove::kStruckBack;
    if (aMove == BrawlMove::kMount)
        return aHow == 3 ? BrawlMove::kUnderFront : BrawlMove::kUnderBack;
    if (aMove == BrawlMove::kTie)
        return aHow == 3 ? BrawlMove::kTiedFront : BrawlMove::kTiedBack;
    if (aMove == BrawlMove::kBehead)
        return BrawlMove::kBeheaded;
    return BrawlMove::kNone;
}

// The same, but whoever gave up lies there with open hands
uint8_t VictimNow(uint32_t aId, uint8_t aMove, uint8_t aHow) noexcept
{
    if (aMove == BrawlMove::kMount && aHow >= 2 && HasGivenUp(aId))
        return aHow == 3 ? BrawlMove::kYieldFront : BrawlMove::kYieldBack;
    return VictimOf(aMove, aHow);
}

constexpr bool IsTossed(uint8_t aMove) noexcept
{
    return aMove == BrawlMove::kTossedBack || aMove == BrawlMove::kTossedFront;
}
constexpr bool IsBrokenOff(uint8_t aMove) noexcept
{
    return aMove == BrawlMove::kPushedOff || aMove == BrawlMove::kJolted;
}
// Where a movement carries this player: to the right, ahead, from when on and for how long
struct Way
{
    float Side, Ahead, From, For;
};
constexpr Way WayOf(uint8_t aMove) noexcept
{
    switch (aMove)
    {
    case BrawlMove::kTossedBack: return {80.f, 2.f, 0.18f, 0.44f};
    case BrawlMove::kTossedFront: return {-70.f, -55.f, 0.18f, 0.44f};
    case BrawlMove::kPushedOff: return {0.f, -85.f, 0.20f, 0.45f};
    case BrawlMove::kJolted: return {-18.f, -42.f, 0.04f, 0.36f};
    default: return {};
    }
}

// Those who throw somebody off: until they stand again nothing else has a say in what their body does
struct Bucking
{
    uint32_t Actor;
    Clock::time_point Until;
};
std::vector<Bucking> s_bucking;
std::vector<Bucking> s_lying; // lie in our animation until then, after that the game gets them up
void WatchBucking(bool aIsAll) noexcept
{
    const auto cNow = Clock::now();
    std::erase_if(s_bucking,
                  [&](const Bucking& acOne)
                  {
                      if (!aIsAll && cNow < acOne.Until)
                          return false;
                      {
                          std::scoped_lock _(s_lock);
                          std::erase(s_held, acOne.Actor);
                      }
                      if (Actor* pActor = Cast<Actor>(TESForm::GetById(acOne.Actor)))
                      {
                          pActor->flags &= ~kNothingPushes;
                          if (pActor->GetNiNode() && !pActor->GetExtension()->IsRemote())
                              KeepStill(pActor, false);
                      }
                      return true;
                  });
}

// It starts at the speed it's given and dies away evenly, walls stop it
void Push(Actor* apActor, float aX, float aY, float aSeconds) noexcept
{
    using TPush = void(bhkCharacterController*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TPush, s_push, 78282);
    bhkCharacterController* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    if (!pController)
        return;
    NiPoint3 way{};
    way.x = 2.f * aX / aSeconds;
    way.y = 2.f * aY / aSeconds;
    if (apActor == PlayerCharacter::Get()) // the game only takes a stronger one than what still runs: the older one ends here
    {
        auto* pRuns = reinterpret_cast<uint8_t*>(pController);
        *reinterpret_cast<float*>(pRuns + 0x220) = 0.f;                      // how long it still goes on
        std::fill_n(reinterpret_cast<float*>(pRuns + 0xA0), 4, 0.f); // how it slows down
    }
    s_push.Get()(pController, &way, aSeconds);
}

// 0 on the ground, 1 jumps, 2 in the air
uint32_t FlightOf(const Actor* apActor) noexcept
{
    const auto* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    return pController ? *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(pController) + 0x200) : 0;
}

// 1.7.104: how fast the body goes in the physics world, 6 reads it and 7 sets it
constexpr float kToHavok = 0.0142875f;
constexpr float kAirKeeps = 0.7f; // of the speed a body is given in the air, measured 30/12/2026 in six flights

std::optional<std::array<float, 3>> SpeedOf(const Actor* apActor) noexcept
{
    auto* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    if (!pController)
        return std::nullopt;
    alignas(16) float speed[4]{};
    using TGet = void(void*, float*);
    reinterpret_cast<TGet*>((*reinterpret_cast<void***>(pController))[6])(pController, speed);
    return std::array{speed[0] / kToHavok, speed[1] / kToHavok, speed[2] / kToHavok};
}

void SetSpeed(const Actor* apActor, float aX, float aY, float aZ) noexcept
{
    auto* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    if (!pController)
        return;
    alignas(16) const float cSpeed[4]{aX * kToHavok, aY * kToHavok, aZ * kToHavok, 0.f};
    using TSet = void(void*, const float*);
    reinterpret_cast<TSet*>((*reinterpret_cast<void***>(pController))[7])(pController, cSpeed);
}

void Blink(uint32_t aActorValue) noexcept
{
    using TBlink = void(uint32_t);
    POINTER_SKYRIMSE(TBlink, s_blink, 52845);
    s_blink.Get()(aActorValue);
}

// From the middle of whoever strikes to the skin of what they strike at
float SkinFar(const Actor* apOf, Actor* apAt, uint8_t aPart) noexcept
{
    constexpr const char* cParts[]{"NPC Head [Head]", "NPC Spine2 [Spn2]", "NPC Spine1 [Spn1]"};
    constexpr float cThick[]{8.f, 12.f, 11.f};
    const NiPoint3 cAt = BoneOf(apAt, cParts[std::min<uint8_t>(aPart, 2)]).value_or(apAt->position); // the legs count as the belly above them
    return Far(apOf->position, cAt) - cThick[std::min<uint8_t>(aPart, 2)] * SizeOf(apAt);
}

// The game's own unarmed blow grows only with gloves, these arts grow with whoever knows them
float PowerOf(PlayerCharacter* apPlayer) noexcept
{
    const float cPlain = std::max(4.f, apPlayer->GetActorValue(ActorValueInfo::kUnarmedDamage));
    return std::clamp((10.f + 0.9f * static_cast<float>(apPlayer->GetLevel())) / cPlain, 1.f, 15.f);
}

// 0 the left hand, 1 the right one. Bare: 0
bool IsBare(const Actor* apActor) noexcept
{
    for (const int32_t cHand : {0, 1})
    {
        if (Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", -1, apActor, static_cast<int32_t>(cHand)) != 0)
            return false;
    }
    return true;
}

// Claws, or a dagger, and in the other hand nothing or another one
struct Blades
{
    bool IsAny{}, IsClaws{}, IsLeft{}, IsRight{};
};
Blades BladesOf(const PlayerCharacter* apPlayer) noexcept
{
    constexpr int32_t kNothing = 0, kDagger = 2;
    bool claws[2]{}, blade[2]{};
    for (const int32_t cHand : {0, 1})
    {
        claws[cHand] = SpecialAttackService::IsClaws(apPlayer->GetEquippedWeapon(static_cast<uint32_t>(cHand)));
        const int32_t cType = claws[cHand] ? kDagger : Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", -1, apPlayer, static_cast<int32_t>(cHand));
        if (cType != kNothing && cType != kDagger)
            return {};
        blade[cHand] = cType == kDagger;
    }
    return {blade[0] || blade[1], claws[1], blade[0], blade[1]};
}

constexpr bool IsPound(uint8_t aMove) noexcept
{
    return aMove == BrawlMove::kPoundRight || aMove == BrawlMove::kPoundLeft || aMove == BrawlMove::kStabRight || aMove == BrawlMove::kStabLeft;
}

// The world goes on behind most of them, their keys are their own
bool IsAnyMenuOpen() noexcept
{
    static const BSFixedString s_menus[] = {"InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "FavoritesMenu", "MapMenu", "Journal Menu", "TweenMenu", "Lockpicking Menu", "StatsMenu", "LevelUp Menu", "Book Menu",
                                            "Sleep/Wait Menu", "MessageBoxMenu", "Training Menu", "Crafting Menu", "Console", "Loading Menu", "RaceSex Menu", "Main Menu", "Dialogue Menu"};
    auto* pUi = UI::Get();
    return !pUi || World::Get().GetOverlayService().GetActive() || std::any_of(std::begin(s_menus), std::end(s_menus), [&](const BSFixedString& acName) { return pUi->GetMenuOpen(acName); });
}

// Claws of their own: a werewolf, a vampire lord
bool IsBeast(const Actor* apActor) noexcept
{
    const TESForm* pRace = Ask<TESForm*>("Actor", "GetRace", nullptr, apActor);
    return pRace && (pRace->formID == 0xCDD84 || (pRace->formID & 0xFFFFFF) == 0x283A);
}

// The keys are those of the mod's list (Services/ModKeys, changed in Skyrim's Settings, Controls). One row for each key that is in
// use: what a tap of it does and what holding it does
struct Key
{
    BrawlService::Press Tap, Held;
    std::array<int, 2> Codes;
    bool IsDown{}, HasFired{};
    Clock::time_point DownAt{};
};
std::vector<Key> s_keys;
bool s_isOff = false;

// The game itself doesn't hear of these while the fists are up: T would wait, Q belongs to a spell
void Swallow(bool aSwallow) noexcept
{
    for (uint32_t i = 0; i < 256; ++i)
        TiltedPhoques::DInputHook::Get().Keep(static_cast<uint8_t>(i), false);
    if (!aSwallow)
        return;
    for (const Key& cKey : s_keys)
    {
        if (s_legs && cKey.Tap != BrawlService::kKick)
            continue;
        for (const int cCode : cKey.Codes)
        {
            if (const uint32_t cButton = ModKeys::Button(cCode); cButton && cButton < 256)
                TiltedPhoques::DInputHook::Get().Keep(static_cast<uint8_t>(cButton), true);
        }
    }
}

void BuildKeys() noexcept
{
    struct Bind
    {
        ModKeys::Action Of;
        BrawlService::Press Does;
        bool IsHeld;
    };
    constexpr Bind s_binds[]{{ModKeys::kKick, BrawlService::kKick, false},      {ModKeys::kUpper, BrawlService::kUpperTap, false}, {ModKeys::kFlip, BrawlService::kUpperHeld, true},
                             {ModKeys::kSpin, BrawlService::kTurn, false},      {ModKeys::kGrab, BrawlService::kGrip, false},      {ModKeys::kSweep, BrawlService::kLow, false},
                             {ModKeys::kPalm, BrawlService::kBodyHeld, true},   {ModKeys::kBody, BrawlService::kBodyTap, false},   {ModKeys::kSpecial, BrawlService::kFury, false},
                             {ModKeys::kClaws, BrawlService::kOwn, true},       {ModKeys::kWeapon, BrawlService::kOwn, false},    {ModKeys::kStyle, BrawlService::kSwitch, true}};
    s_keys.clear();
    const auto cFind = [](int aCode) { return std::find_if(s_keys.begin(), s_keys.end(), [&](const Key& acKey) { return acKey.Codes[0] == aCode; }); };
    for (const Bind& cBind : s_binds)
    {
        const int cCode = ModKeys::Code(cBind.Of);
        if (!cCode)
            continue;
        auto it = cFind(cCode);
        if (it == s_keys.end())
        {
            s_keys.push_back({BrawlService::kPressMax, BrawlService::kPressMax, {cCode, 0}});
            it = s_keys.end() - 1;
        }
        (cBind.IsHeld ? it->Held : it->Tap) = cBind.Does;
    }
    // V is the microphone for everybody who hasn't moved it, the spinning kick is also on it when it is free
    if (!ModKeys::IsChosen(ModKeys::kSpin) && ModKeys::Code(ModKeys::kTalk) != 'V' && cFind('V') == s_keys.end())
        s_keys.push_back({BrawlService::kTurn, BrawlService::kTurn, {'V', 0}});
    const int cWheel = ModKeys::Code(ModKeys::kWheel);
    for (Key& key : s_keys)
    {
        if (key.Held == BrawlService::kPressMax && key.Codes[0] != cWheel)
            key.Held = key.Tap; // only a tap: at once
        key.IsDown = key.HasFired = true; // whatever is down now was meant for something else
    }
}

// Built anew when a key changed. "off" on a line of its own in martial-arts.txt next to the program: none of it
void ReadKeys() noexcept
{
    static uint32_t s_built = ~0u;
    static int s_talk = -1;
    if (const uint32_t cVersion = ModKeys::Version(); cVersion != s_built || s_talk != ModKeys::Code(ModKeys::kTalk))
    {
        s_built = cVersion, s_talk = ModKeys::Code(ModKeys::kTalk);
        BuildKeys();
    }
    s_isOff = false;
    std::ifstream file(std::filesystem::path(TiltedPhoques::GetPath()) / "martial-arts.txt");
    for (std::string line; std::getline(file, line);)
        s_isOff |= line.rfind("off", 0) == 0;
}

const char* const kPressNames[BrawlService::kPressMax]{"punch", "punchheld", "hook", "round", "kick", "upper", "flip", "turn", "grab", "sweep", "body", "palm", "special", "own", "ahead", "back", "left", "right", "style"};
// Only for tests, "@fist punch,punch,300,kick": one after the other as soon as each may follow, a number waits that many ms
std::vector<std::string> s_row;
Clock::time_point s_rowAt{};

} // namespace

BrawlService::BrawlService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    ReadKeys();
    {
        std::ifstream file(std::filesystem::path(TiltedPhoques::GetPath()) / "fighting-style.txt");
        std::string word;
        s_isWrestler = (file >> word) && word == "wrestling";
    }
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&BrawlService::OnUpdate>(this);
    m_notifyConnection = aDispatcher.sink<NotifyBrawl>().connect<&BrawlService::OnNotify>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&BrawlService::OnDisconnected>(this);
}

bool BrawlService::Takes() noexcept
{
    return s_takes && !s_legs;
}

bool BrawlService::IsWaitingFor(int aKey) noexcept
{
    const auto it = std::find_if(s_keys.begin(), s_keys.end(), [&](const Key& acKey) { return acKey.Codes[0] == aKey; });
    return s_takes && !s_legs && it != s_keys.end() && it->Tap < kPressMax && !(it->IsDown && Clock::now() - it->DownAt >= kWheelFrom);
}

void BrawlService::NoteWheel(bool aIsOpen) noexcept
{
    s_wheel = aIsOpen;
}

bool BrawlService::IsWrestling() noexcept
{
    return s_isWrestler && s_isBare;
}

void BrawlService::Switch() noexcept
{
    if (!s_isBare)
        return;
    s_isWrestler = !s_isWrestler;
    m_chain = m_punches = m_kicks = 0;
    std::ofstream(std::filesystem::path(TiltedPhoques::GetPath()) / "fighting-style.txt") << (s_isWrestler ? "wrestling" : "kungfu") << std::endl;
    Utils::ShowHudMessage(s_isWrestler ? "Fighting style: wrestling" : "Fighting style: kung fu");
    spdlog::info("Martial arts: the style is {}", s_isWrestler ? "wrestling" : "kung fu");
}

bool BrawlService::IsBusy() noexcept
{
    return s_busy;
}

bool BrawlService::IsHeld(const Actor* apActor) noexcept
{
    if (!apActor)
        return false;
    std::scoped_lock _(s_lock);
    return std::find(s_held.begin(), s_held.end(), apActor->formID) != s_held.end() || TakedownService::IsBusy(apActor);
}

float BrawlService::RoomAhead(float aSide, float aAhead, float aFar) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || aAhead < 0.5f)
        return aFar;
    const float cWay = pPlayer->rotation.z + std::atan2(aSide, aAhead), cSin = std::sin(cWay), cCos = std::cos(cWay);
    float room = aFar;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            if (IsDown(apActor) || apActor->IsDead() || std::abs(apActor->position.z - pPlayer->position.z) > 100.f || !IsEnemy(apActor, pPlayer))
                return;
            const float cX = apActor->position.x - pPlayer->position.x, cY = apActor->position.y - pPlayer->position.y, cAhead = cX * cSin + cY * cCos, cBeside = std::abs(cX * cCos - cY * cSin);
            if (cAhead > 0.f && cBeside < Width(apActor) + 22.f)
                room = std::min(room, std::max(20.f, cAhead - Width(apActor) - 50.f));
        });
    return room;
}

bool BrawlService::IsInHands(const Actor* apActor) noexcept
{
    return apActor && (apActor->formID == s_satOn || IsHeld(apActor));
}

bool BrawlService::IsStiff(const Actor* apActor, uint32_t aAction) noexcept
{
    switch (aAction)
    {
    case 0x13004: case 0x13005: case 0x13383: case 0x2E2F6: case 0x2E2F7: case 0x50C96: // attacks of every kind
    case 0x13006: case 0x13008: case 0x959F8: case 0x3B4A7:                              // jump, shout, set off, sprint
    case 0x132AF: case 0x46BAF:                                                          // draw and put away a weapon
        return IsHeld(apActor);
    default: return false;
    }
}

void BrawlService::Weigh(const Actor* apVictim, void* apHit) noexcept
{
    if (TakedownService::Weigh(apVictim, apHit) || !apVictim || !apHit || s_blow.pVictim != apVictim)
        return;
    auto& hit = *static_cast<HitData*>(apHit);
    s_blow.Was = hit.Total;
    if (s_blow.Worth > 0.f && hit.Total <= 0.01f) // a staff or a spell is in that hand: no blow of its own
    {
        hit.Total = hit.Physical = s_blow.Is = s_blow.Worth;
        return;
    }
    float factor = s_blow.Factor;
    if (s_blow.Worth > 0.f)
    {
        const float cAll = hit.Total + std::max(0.f, hit.Resisted), cPasses = std::clamp(hit.Total / cAll, 0.2f, 1.f);
        factor = std::max(factor, s_blow.Worth * cPasses / hit.Total);
    }
    if (s_blow.Most > 0.f && hit.Total * factor > s_blow.Most)
        factor = s_blow.Most / hit.Total;
    hit.Total *= factor;
    hit.Physical *= factor;
    s_blow.Is = hit.Total;
}

bool LandingHolds() noexcept;
InputEvent* BrawlService::Sift(InputEvent* apFirst) noexcept
{
    static uint32_t s_swallowed = 0;
    auto* pFirst = reinterpret_cast<Button*>(apFirst);
    const bool cTakes = s_takes && (!s_blades || s_owns), cRoots = s_roots || CombatMovesService::IsRooted() || LandingHolds();
    bool walks = false, goesAhead = false;
    float stickSide = 0.f, stickAhead = 0.f;
    uint8_t ways = 0;
    Button** ppLink = &pFirst;
    while (Button* pButton = *ppLink)
    {
        // A typed character and a new device have no name there: Esc in a text field was read as an address (crash 30/12 10:23)
        const char* cpName = pButton->Type == 2 || pButton->Type == 4 ? nullptr : pButton->Name.AsAscii();
        bool isOurs = false;
        if (cpName && *cpName)
        {
            const bool cIsButton = pButton->Type == 0;
            const uint32_t cBit = !cIsButton ? 0 : !std::strcmp(cpName, "Right Attack/Block") ? 1 : !std::strcmp(cpName, "Left Attack/Block") ? 2 : 0;
            if (cBit)
            {
                const bool cIsDown = pButton->Value != 0.f;
                if (cIsDown && !(s_buttonDown & cBit))
                {
                    if (cTakes || (cBit == 1 && s_drops && s_takes))
                    {
                        s_swallowed |= cBit;
                        ++s_buttonPressed[cBit - 1];
                    }
                    else
                        s_swallowed &= ~cBit;
                }
                cIsDown ? s_buttonDown |= cBit : s_buttonDown &= ~cBit;
                isOurs = (s_swallowed & cBit) != 0; // the game hears of a button from its first moment to its last, or not at all
                if (!cIsDown)
                    s_swallowed &= ~cBit;
            }
            else if (!std::strcmp(cpName, "Forward") || !std::strcmp(cpName, "Back") || !std::strcmp(cpName, "Strafe Left") || !std::strcmp(cpName, "Strafe Right") || !std::strcmp(cpName, "Move"))
            {
                const bool cIsDown = !cIsButton || pButton->Value != 0.f;
                walks |= cIsDown;
                goesAhead |= cIsDown && *cpName == 'F';
                if (cIsButton && cIsDown)
                    ways |= *cpName == 'F' ? 1 : *cpName == 'B' ? 2 : cpName[7] == 'L' ? 4 : 8;
                if (!cIsButton) // a stick has its two numbers there
                {
                    stickSide = pButton->Value;
                    stickAhead = pButton->HeldFor;
                }
                isOurs = (cRoots || SpecialStride::Takes()) && cIsDown;
            }
        }
        // A jump would cut the dash
        if (cpName && !std::strcmp(cpName, "Jump") && CombatMovesService::IsRooted())
            isOurs = true;
        if (isOurs)
        {
            s_unlinked.emplace_back(reinterpret_cast<void**>(ppLink), pButton);
            *ppLink = pButton->pNext;
        }
        else
            ppLink = &pButton->pNext;
    }
    s_walks = walks;
    s_goesAhead = goesAhead;
    s_ways = ways;
    SpecialStride::Keys(ways ? static_cast<float>(!!(ways & 8)) - static_cast<float>(!!(ways & 4)) : stickSide, ways ? static_cast<float>(!!(ways & 1)) - static_cast<float>(!!(ways & 2)) : stickAhead);
    // The first one's link is on this stack, it needs no mending
    std::erase_if(s_unlinked, [&](const auto& acOne) { return acOne.first == reinterpret_cast<void**>(&pFirst); });
    return reinterpret_cast<InputEvent*>(pFirst);
}

void BrawlService::PutBack() noexcept
{
    while (!s_unlinked.empty()) // the last one taken out goes in first
    {
        *s_unlinked.back().first = s_unlinked.back().second;
        s_unlinked.pop_back();
    }
}

void BrawlService::Send(uint8_t aKind, uint8_t aMove, const Actor* apTarget, uint32_t aAmount) noexcept
{
    RequestBrawl request{};
    request.Kind = aKind;
    request.Move = aMove;
    request.Amount = aAmount;
    if (apTarget)
    {
        const auto cId = ServerIdOf(apTarget);
        if (!cId)
            return;
        request.TargetId = *cId;
    }
    m_transport.Send(request);
}

bool BrawlService::Play(Actor* apActor, uint8_t aMove, bool aIsLoop) noexcept
{
    if (aMove >= BrawlMove::kMax)
        return false;
    const BrawlMove& cMove = kBrawlMoves[aMove];
    if (!apActor || !apActor->GetNiNode() || !Tell(apActor, cMove.cpEvent))
        return false;
    std::erase_if(m_outs, [&](const auto& acOne) { return acOne.first == apActor->formID; });
    std::erase_if(m_moving, [&](const Moving& acOne) { return acOne.Actor == apActor->formID; });
    const Actor* pWhom = ContactOf(aMove).Fits > 0.f ? FindAhead(apActor, aMove) : nullptr;
    m_moving.push_back({apActor->formID, Clock::now() + std::chrono::milliseconds(aIsLoop ? 30000 : static_cast<int64_t>(EndOf(cMove) * 1000.f)), aMove, Clock::now(), pWhom ? pWhom->formID : 0});
    return true;
}

// The air, right before each blow. What it meets is heard in Harm, the blows of others are only seen here
void BrawlService::Sounds(const Actor* apActor, uint8_t aMove) noexcept
{
    const BrawlMove& cMove = kBrawlMoves[aMove];
    const auto cNow = Clock::now();
    const auto cIn = [&](float aSeconds) { return cNow + std::chrono::milliseconds(static_cast<int64_t>(std::max(0.f, aSeconds) * 1000.f)); };
    if (IsTossed(aMove)) // through the air, and down
    {
        m_sounds.push_back({apActor->formID, cIn(0.2f), kAirKick});
        m_sounds.push_back({apActor->formID, cIn(0.58f), kLands});
        m_sounds.push_back({apActor->formID, cIn(0.6f), kCloth});
    }
    if (aMove == BrawlMove::kPushedOff)
    {
        m_sounds.push_back({apActor->formID, cIn(0.2f), kShoved});
        m_sounds.push_back({apActor->formID, cIn(0.45f), kCloth});
    }
    if (aMove == BrawlMove::kJolted)
        m_sounds.push_back({apActor->formID, cIn(0.05f), kStruggles});
    if (aMove == BrawlMove::kSweepSlam) // their legs go, they land, then all of the other one's weight
    {
        m_sounds.push_back({apActor->formID, cIn(0.22f), kAirKick});
        m_sounds.push_back({apActor->formID, cIn(0.55f), kLands});
        m_sounds.push_back({apActor->formID, cIn(0.82f), kAirKick});
    }
    if (aMove == BrawlMove::kPileDriver)
        m_sounds.push_back({apActor->formID, cIn(0.35f), kStruggles});
    if (IsDrop(aMove) || aMove == BrawlMove::kDropkick)
        m_sounds.push_back({apActor->formID, cIn(0.2f), kAirKick});
    if (aMove == BrawlMove::kPress) // up, held there, down
    {
        m_sounds.push_back({apActor->formID, cIn(0.3f), kStruggles});
        m_sounds.push_back({apActor->formID, cIn(1.45f), kAirKick});
    }
    if (aMove == BrawlMove::kMonkey) // their own back first
    {
        m_sounds.push_back({apActor->formID, cIn(0.5f), kCloth});
        m_sounds.push_back({apActor->formID, cIn(0.7f), kAirKick});
    }
    if (aMove == BrawlMove::kHipLeft || aMove == BrawlMove::kHipRight)
        m_sounds.push_back({apActor->formID, cIn(0.35f), kAirKick});
    if (aMove == BrawlMove::kSnap || aMove == BrawlMove::kBehead)
        m_sounds.push_back({apActor->formID, cIn(0.12f), kStruggles});
    if (cMove.Damage <= 0.f)
        return;
    const uint8_t cHeard = ContactOf(aMove).Heard;
    const bool cIsKick = cHeard == kKicked || aMove == BrawlMove::kFront || aMove == BrawlMove::kSweep;
    for (uint8_t i = 0; i < (cMove.Does == BrawlMove::kDropped ? 1 : cMove.Blows); ++i)
    {
        if (cHeard != kLands && aMove != BrawlMove::kButt)
            m_sounds.push_back({apActor->formID, cIn(cMove.At[i] - (cIsKick ? 0.17f : 0.06f)), static_cast<uint8_t>(cIsKick ? kAirKick : kAirPunch)});
        if (apActor != PlayerCharacter::Get())
            m_sounds.push_back({apActor->formID, cIn(cMove.At[i]), i, true, aMove});
    }
}

// Whoever stands where that blow goes, in every game the same way
Actor* BrawlService::FindAhead(Actor* apOf, uint8_t aMove) const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const BrawlMove& cMove = kBrawlMoves[aMove];
    const float cReach = std::max(cMove.Reach, 90.f) + cMove.Step;
    float best = cReach;
    Actor* pFound = nullptr;
    const auto cLook = [&](Actor* apActor)
    {
        if (apActor == apOf || !apActor->GetNiNode() || IsDown(apActor) || apActor->IsDead() || std::abs(apActor->position.z - apOf->position.z) > 130.f)
            return;
        const float cFar = Far(apOf->position, apActor->position) - Width(apActor), cBeside = std::abs(Beside(apOf, apActor->position)), cHow = cFar + cBeside * 40.f;
        if (cBeside > kStepCone || cFar > cReach || cHow >= best || (apOf == pPlayer && !IsEnemy(apActor, pPlayer)))
            return;
        best = cHow;
        pFound = apActor;
    };
    ForOthers(pPlayer, cLook);
    if (apOf != pPlayer)
        cLook(pPlayer);
    return pFound;
}

// What a blow sounds like where it lands
void BrawlService::HearBlow(Actor* apAt, uint8_t aMove, uint8_t aBlow) noexcept
{
    const BrawlMove& cMove = kBrawlMoves[aMove];
    const Contact cContact = ContactOf(aMove);
    const bool cIsLast = aBlow + 1 >= cMove.Blows;
    if (IsVariable(apAt, "IsBlocking") && aMove != BrawlMove::kPalm)
        return Hear(apAt, kHard, 0.9f);
    if (cContact.Heard < kSoundMax)
        Hear(apAt, static_cast<Sound>(cContact.Heard), cContact.Loud);
    // The last one of a row, and whatever is heavy, has a deep knock under it
    if ((cMove.Blows > 1 && cIsLast) || aMove == BrawlMove::kHoldKnee || aMove == BrawlMove::kUpper)
        Hear(apAt, kKicked, 0.6f);
    if (cMove.Damage >= 1.7f && aMove != BrawlMove::kPoundLeft)
        Hear(apAt, kBlunt);
}

// Back to a stand, but not yet
void BrawlService::StandLater(const Actor* apActor, std::chrono::milliseconds aIn) noexcept
{
    std::erase_if(m_outs, [&](const auto& acOne) { return acOne.first == apActor->formID; });
    m_outs.emplace_back(apActor->formID, Clock::now() + aIn);
}

void BrawlService::HearFall(Actor* apActor) noexcept
{
    const auto cHips = BoneOf(apActor, "NPC Pelvis [Pelv]");
    if (!cHips)
        return;
    std::erase_if(m_falling, [&](const Falling& acOne) { return acOne.Actor == apActor->formID; });
    m_falling.push_back({apActor->formID, Clock::now(), cHips->z, cHips->z, Clock::now()});
}

// A body is heard when it comes to rest on the ground, or on a table
void BrawlService::WatchFalling() noexcept
{
    const auto cNow = Clock::now();
    std::erase_if(m_falling,
                  [&](Falling& arOne)
                  {
                      Actor* pActor = Cast<Actor>(TESForm::GetById(arOne.Actor));
                      const auto cHips = pActor && pActor->GetNiNode() ? BoneOf(pActor, "NPC Pelvis [Pelv]") : std::nullopt;
                      const float cFor = std::chrono::duration<float>(cNow - arOne.Since).count(), cPassed = std::chrono::duration<float>(cNow - arOne.LastAt).count();
                      if (!cHips || cFor > 2.5f)
                          return true;
                      if (cPassed < 0.02f)
                          return false;
                      const float cSpeed = (cHips->z - arOne.Last) / cPassed;
                      arOne.Top = std::max(arOne.Top, cHips->z);
                      arOne.Last = cHips->z;
                      arOne.LastAt = cNow;
                      if (cFor < 0.15f || arOne.Top - cHips->z < 25.f || cSpeed < -70.f)
                          return false;
                      Hear(pActor, kLands, std::clamp((arOne.Top - cHips->z) / 70.f, 0.5f, 1.f));
                      Hear(pActor, kCloth, 0.5f);
                      return true;
                  });
}

// Every hand and foot that is on its way to somebody, or holds them. The animation alone fits only two people of the same height
// on flat ground
void BrawlService::WatchTouches() noexcept
{
    const auto cNow = Clock::now();
    const auto cSmooth = [](float aFrom, float aTo, float aAt)
    {
        const float cX = std::clamp((aAt - aFrom) / (aTo - aFrom), 0.f, 1.f);
        return cX * cX * (3.f - 2.f * cX);
    };
    std::vector<HitFeel::Touch> touches;
    for (const Grip& grip : m_grips)
    {
        if (grip.How >= kOnBack) // nobody has them by the neck
            continue;
        const auto cMoves = std::find_if(m_moving.begin(), m_moving.end(), [&](const Moving& acOne) { return acOne.Actor == grip.By; });
        const float cFor = cMoves == m_moving.end() ? 0.f : std::chrono::duration<float>(cNow - cMoves->Since).count();
        float how = cSmooth(0.02f, 0.2f, std::chrono::duration<float>(cNow - grip.Since).count());
        if (cMoves != m_moving.end())
            how *= cMoves->Move == BrawlMove::kThrow ? 1.f - cSmooth(0.42f, 0.56f, cFor) : cMoves->Move == BrawlMove::kTakedown ? 1.f - cSmooth(0.f, 0.14f, cFor) : cMoves->Move == BrawlMove::kSuplex || cMoves->Move == BrawlMove::kSweepSlam || cMoves->Move == BrawlMove::kPileDriver || (cMoves->Move >= BrawlMove::kPress && cMoves->Move <= BrawlMove::kSnap) ? 1.f - cSmooth(0.f, 0.16f, cFor) : 1.f;
        for (uint8_t i = 0; i < 2 && how > 0.f; ++i)
            touches.push_back({grip.By, grip.Target, i, grip.IsBehind ? HitFeel::Touch::kThroat : HitFeel::Touch::kNeckHold, how, 45.f});
    }
    for (const Moving& moving : m_moving)
    {
        if (moving.Move >= BrawlMove::kMax)
            continue;
        if (moving.Move == BrawlMove::kTie || moving.Move == BrawlMove::kBind || moving.Move == BrawlMove::kBindLow) // a hand around each wrist, then the left one keeps both
        {
            const float cPassed = std::chrono::duration<float>(cNow - moving.Since).count();
            const Actor* pBy = Cast<Actor>(TESForm::GetById(moving.Actor));
            uint32_t whom = 0;
            bool isOver = false;
            if (moving.Move == BrawlMove::kTie)
            {
                const auto cGrip = std::find_if(m_grips.begin(), m_grips.end(), [&](const Grip& acOne) { return acOne.By == moving.Actor; });
                if (cGrip != m_grips.end() && cGrip->IsPlaying)
                {
                    whom = cGrip->Target;
                    isOver = cGrip->How == kOnBack;
                }
            }
            else
            {
                float best = 130.f;
                for (const Moving& other : m_moving)
                {
                    const Actor* pOther = other.Move == BrawlMove::kBound || other.Move == BrawlMove::kBoundLow ? Cast<Actor>(TESForm::GetById(other.Actor)) : nullptr;
                    if (const float cFar = pBy && pOther ? Far(pBy->position, pOther->position) : 1e9f; cFar < best)
                    {
                        best = cFar;
                        whom = other.Actor;
                    }
                }
            }
            const float cEach = cSmooth(0.16f, 0.38f, cPassed) * (1.f - cSmooth(0.97f, 1.06f, cPassed)), cBoth = cSmooth(1.0f, 1.1f, cPassed) * (1.f - cSmooth(1.88f, 1.97f, cPassed));
            for (uint8_t i = 0; i < 2 && whom && cEach > 0.f; ++i)
                touches.push_back({moving.Actor, whom, i, isOver ? HitFeel::Touch::kWristOver : HitFeel::Touch::kWrist, cEach, 40.f});
            if (whom && cEach <= 0.f && cBoth > 0.f)
                touches.push_back({moving.Actor, whom, 1, HitFeel::Touch::kWrists, cBoth, 40.f});
            continue;
        }
        const BrawlMove& cMove = kBrawlMoves[moving.Move];
        const Contact cContact = ContactOf(moving.Move);
        const bool cIsPound = IsPound(moving.Move);
        const uint32_t cWhom = cIsPound && m_pin.Target && moving.Actor == PlayerCharacter::Get()->formID ? m_pin.Target : moving.Whom;
        if (!cWhom)
            continue;
        const float cFor = std::chrono::duration<float>(cNow - moving.Since).count() - HitFeel::Behind(moving.Actor);
        for (uint8_t i = 0; i < cMove.Blows; ++i)
        {
            float at = cMove.At[i];
            if (moving.Move == BrawlMove::kSoar)
                at = m_running && moving.Actor == PlayerCharacter::Get()->formID && m_running->StruckAt != Clock::time_point{} ? std::chrono::duration<float>(m_running->StruckAt - moving.Since).count() : std::max(cFor, 0.3f);
            const float cBefore = cMove.Blows > 3 ? 0.06f : 0.1f, cHow = cSmooth(at - cBefore, at - 0.01f, cFor) * (1.f - cSmooth(at + 0.05f, at + (cMove.Blows > 3 ? 0.1f : 0.17f), cFor));
            if (cHow <= 0.f)
                continue;
            const uint8_t cLimb = LimbOf(moving.Move, i);
            auto part = static_cast<HitFeel::Touch::Kind>(PartOf(moving.Move, i));
            if (moving.Move == BrawlMove::kKnee) // out of a jump it comes in higher
            {
                Actor *pBy = Cast<Actor>(TESForm::GetById(moving.Actor)), *pAt = Cast<Actor>(TESForm::GetById(cWhom));
                const auto cHead = pBy && pAt ? BoneOf(pAt, "NPC Head [Head]") : std::nullopt, cBelly = cHead ? BoneOf(pAt, "NPC Spine1 [Spn1]") : std::nullopt;
                const float cKnee = pBy ? pBy->position.z + 88.f * SizeOf(pBy) : 0.f; // as high as it is drawn
                if (cBelly && cKnee > cBelly->z + 8.f)
                    part = cKnee > cBelly->z + (cHead->z - cBelly->z) * 0.65f ? HitFeel::Touch::kHead : HitFeel::Touch::kChest;
            }
            const auto cPart = part;
            const Sent cSent = SentBy(moving.Move, i);
            const float cMost = cLimb == 2 || cLimb == 3 ? 40.f : cLimb < 2 || cLimb == kBoth ? 36.f : 24.f;
            for (uint8_t limb : {uint8_t{0}, uint8_t{1}})
                if (cLimb == kBoth)
                    touches.push_back({moving.Actor, cWhom, limb, cPart, cHow, cMost, cContact.Long, cSent.Side, cSent.Up, cSent.Hard});
            if (cLimb != kBoth)
                touches.push_back({moving.Actor, cWhom, cLimb, cPart, cHow, cMost, cContact.Long, cSent.Side, cSent.Up, cSent.Hard});
        }
    }
    HitFeel::Reach(std::move(touches));
    // Nobody's feet glide along while one of these movements carries them: whoever moves, whoever is meant, whoever is held
    std::vector<uint32_t> stand;
    for (const Moving& moving : m_moving)
    {
        if (std::any_of(m_grips.begin(), m_grips.end(), [&](const Grip& acOne) { return acOne.Target == moving.Actor && acOne.How >= kOnBack && !acOne.IsFelled; })) // lies there
            continue;
        if (moving.Move != BrawlMove::kMount && !IsDrop(moving.Move) && moving.Move != BrawlMove::kDropkick && moving.Move != BrawlMove::kTie && moving.Move != BrawlMove::kBoundLow && !IsPound(moving.Move))
            stand.push_back(moving.Actor);
        if (moving.Whom)
            stand.push_back(moving.Whom);
    }
    for (const Grip& grip : m_grips)
    {
        if (grip.How < kOnBack || grip.IsFelled)
            stand.push_back(grip.Target);
        if (grip.How < kOnBack)
            stand.push_back(grip.By);
    }
    HitFeel::Stand(stand);
}

BrawlService::Grip* BrawlService::OwnGrip() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cIt = std::find_if(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return pPlayer && acGrip.By == pPlayer->formID; });
    return cIt == m_grips.end() ? nullptr : &*cIt;
}

bool BrawlService::IsReady(PlayerCharacter* apPlayer) const noexcept
{
    const auto& cState = apPlayer->actorState;
    return apPlayer->GetNiNode() && !apPlayer->IsDead() && !cState.IsInFurniture() && !cState.IsKnockedDown() && !cState.IsBleedingOut() && !cState.IsSwimming() && !IsActor("IsOnMount", apPlayer) &&
           !IsActor("IsInKillMove", apPlayer) && !IsVariable(apPlayer, "IsStaggering") && !SpecialAttackService::IsFrozen(apPlayer);
}

void BrawlService::WatchKeys() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    static Clock::time_point s_nextLook{};
    const auto cNow = Clock::now();
    if (cNow >= s_nextLook)
    {
        s_nextLook = cNow + 2s;
        ReadKeys();
        if (s_takes)
            Swallow(true);
    }
    const bool cIsHere = (m_isOn || TakedownService::IsBusy(pPlayer)) && m_transport.IsOnline() && pPlayer->GetNiNode() && !pPlayer->IsDead() && !UI::Get()->IsGamePaused();
    bool takes = cIsHere && !s_isOff && pPlayer->actorState.IsWeaponFullyDrawn();
    const bool cIsHeld = cIsHere && (IsHeld(pPlayer) || m_under.IsSatOn); // whatever is in one's hands, the attack buttons shake the other one off
    const Blades cBlades = takes ? BladesOf(pPlayer) : Blades{};
    s_claws = cBlades.IsClaws;
    s_isLeftArmed = cBlades.IsLeft;
    const bool cIsBare = takes && IsBare(pPlayer), cWasLegs = s_legs;
    s_isBare = cIsBare;
    takes = takes && !IsBeast(pPlayer) && !IsActor("IsOnMount", pPlayer) && !pPlayer->actorState.IsInFurniture() && !pPlayer->actorState.IsSwimming();
    s_blades = takes && !cIsBare && !cIsHeld;
    s_legs = s_blades && !cBlades.IsAny; // 30/12/2026: "being able to kick with any weapon out would be sweet"
    takes = (takes || cIsHeld) && !s_wheel && !IsAnyMenuOpen();
    if (takes != s_takes || (takes && s_legs != cWasLegs))
    {
        s_takes = takes;
        Swallow(takes);
        spdlog::info("Martial arts: {}", !takes ? "hands down" : s_legs ? "only the kick, another weapon is out" : s_claws ? "the claws are out" : s_blades ? "the daggers are out" : "the fists are up");
        for (Key& key : s_keys)
            key.IsDown = key.HasFired = true; // whatever is down now was meant for something else
    }
    if (!takes)
    {
        m_next.reset();
        return;
    }
    const bool cIsAir = m_airSince != Clock::time_point{};
    WatchWays();
    for (Key& key : s_keys)
    {
        if (s_legs && key.Tap != BrawlService::kKick)
            continue;
        const bool cIsDown = (key.Codes[0] && VoiceService::IsKeyDown(key.Codes[0])) || (key.Codes[1] && VoiceService::IsKeyDown(key.Codes[1]));
        if (cIsDown && !key.IsDown)
        {
            key.DownAt = cNow;
            key.HasFired = key.Tap == key.Held || (key.Held == kOwn && !s_claws); // only claws have a special attack besides the fists' own
            if (key.HasFired)
                { if (key.Tap < kPressMax) OnPress(key.Tap); }
        }
        else if (!key.HasFired && cIsDown && cNow - key.DownAt >= (key.Held == kPressMax ? kWheelFrom : kHeldFrom))
        {
            key.HasFired = true;
            if (key.Held < kPressMax)
                OnPress(key.Held);
        }
        else if (!key.HasFired && !cIsDown && key.IsDown)
        {
            key.HasFired = true;
            { if (key.Tap < kPressMax) OnPress(key.Tap); }
        }
        key.IsDown = cIsDown;
    }
    // The attack buttons come from the game, so they are whatever it says they are
    static std::array<uint32_t, 2> s_seen{};
    static std::array<bool, 2> s_waits{};
    static std::array<Clock::time_point, 2> s_since{};
    const auto* pControls = PlayerControls::GetInstance();
    if (!pControls || pControls->Data.PrevMoveVec.y < 0.5f)
        m_aheadSince = {};
    else if (m_aheadSince == Clock::time_point{})
        m_aheadSince = cNow;
    for (uint32_t i = 0; i < 2; ++i)
    {
        const uint32_t cCount = s_buttonPressed[i];
        if (cCount != s_seen[i])
        {
            s_seen[i] = cCount;
            s_since[i] = cNow;
            s_waits[i] = i == 1 ? !cIsBare : cIsAir; // 30/12/2026: no fan of holding the right one
            if (!s_waits[i])
                OnPress(i ? kHookTap : kPunch);
        }
        else if (s_waits[i] && !(s_buttonDown & (1u << i)))
        {
            s_waits[i] = false;
            OnPress(i ? kHookTap : kPunch);
        }
        else if (s_waits[i] && cNow - s_since[i] >= kHeldFrom)
        {
            s_waits[i] = false;
            OnPress(i ? kHookHeld : kPunchHeld);
        }
    }
}

// 30/12/2026: throws by direction. Whoever ran up to somebody still has the key down: only a new tap counts
void BrawlService::WatchWays() noexcept
{
    static bool s_isFree = false;
    const Grip* pGrip = OwnGrip();
    const uint8_t cWays = s_ways;
    if (!pGrip || pGrip->How != kInFront || m_pin.Target)
    {
        s_isFree = false;
        return;
    }
    if (!cWays)
        s_isFree = true;
    else if (s_isFree)
    {
        s_isFree = false;
        OnPress(cWays & 4 ? kToLeft : cWays & 8 ? kToRight : cWays & 2 ? kToBack : kToAhead);
    }
}

// Whoever stands where somebody lands goes down with them
// When a blow counts. A throw does where they land, or at once where the hands let go if there is no room for it: then the game flings them
static float CountsAt(const PlayerCharacter* apPlayer, uint8_t aMove, uint8_t aBlow, Clock::time_point aSince, float aPassed, uint32_t aWhom) noexcept
{
    const float cAt = kBrawlMoves[aMove].At[aBlow];
    const Landing cLanding = LandingOf(aMove);
    if (cLanding.LetsGo <= 0.f || aPassed < cLanding.LetsGo - 0.1f)
        return cAt;
    if (s_landing.Of != aSince)
    {
        const float cSize = SizeOf(apPlayer);
        NiPoint3 chest = apPlayer->position, over = Ahead(apPlayer, cLanding.Ahead * cSize, cLanding.Side * cSize);
        chest.z += 85.f * cSize;
        over.z = chest.z;
        NiPoint3 below = over;
        below.z = apPlayer->position.z - 70.f;
        const float cWay = FreeUntil(apPlayer, chest, over), cDown = FreeUntil(apPlayer, over, below), cHigher = over.z + (below.z - over.z) * cDown - apPlayer->position.z;
        s_landing = {aSince, cWay >= 1.f && cDown < 1.f && std::abs(cHigher) < 45.f, false, cHigher, cLanding.LetsGo, cAt - 0.07f};
        spdlog::info("Martial arts: {} lands {:.0f} higher, way free {:.2f}, {}", kBrawlMoves[aMove].cpEvent + 5, cHigher, cWay, s_landing.IsDrawn ? "as drawn" : "flung");
    }
    if (!s_landing.IsDrawn)
        return cLanding.LetsGo;
    if (!s_landing.Flies && aPassed >= cLanding.LetsGo && aWhom)
    {
        s_landing.Flies = true;
        s_landing.Spot = apPlayer->position;
        s_landing.Turn = apPlayer->rotation.z;
        s_thrown = {aWhom, Clock::now() + 50ms, Clock::now() + std::chrono::milliseconds(static_cast<int64_t>((cAt - cLanding.LetsGo) * 1000.f) + 100), {}};
    }
    return cAt;
}

bool BrawlService::HasRoom(const Actor* apBy, uint8_t aMove, float aYaw) noexcept
{
    const Landing cLanding = LandingOf(aMove);
    const float cSize = SizeOf(apBy), cSin = std::sin(aYaw), cCos = std::cos(aYaw);
    NiPoint3 chest = apBy->position, over = apBy->position;
    over.x += (cSin * cLanding.Ahead + cCos * cLanding.Side) * cSize;
    over.y += (cCos * cLanding.Ahead - cSin * cLanding.Side) * cSize;
    chest.z += 85.f * cSize;
    over.z = chest.z;
    NiPoint3 below = over;
    below.z = apBy->position.z - 70.f;
    if (FreeUntil(apBy, chest, over) < 1.f)
        return false;
    const float cDown = FreeUntil(apBy, over, below);
    return cDown < 1.f && std::abs(over.z + (below.z - over.z) * cDown - apBy->position.z) < 30.f;
}

void BrawlService::WatchThrown() noexcept
{
    const auto cNow = Clock::now();
    if (!s_thrown.Actor || cNow < s_thrown.From)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Actor* pFlies = Cast<Actor>(TESForm::GetById(s_thrown.Actor));
    const auto cAt = pFlies && cNow < s_thrown.Until ? BoneOf(pFlies, "NPC Pelvis [Pelv]") : std::nullopt;
    if (!cAt)
    {
        s_thrown = {};
        return;
    }
    std::vector<Actor*> met;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            if (apActor == pFlies || IsRemotePlayer(apActor) || IsDown(apActor) || !IsEnemy(apActor, pPlayer) || !CanFall(apActor) || IsHeld(apActor) || Far(*cAt, apActor->position) > 45.f + Width(apActor) || cAt->z < apActor->position.z - 30.f ||
                cAt->z > apActor->position.z + 150.f || std::find(s_thrown.Met.begin(), s_thrown.Met.end(), apActor->formID) != s_thrown.Met.end())
                return;
            met.push_back(apActor);
        });
    for (Actor* pActor : met)
    {
        s_thrown.Met.push_back(pActor->formID);
        spdlog::info("Martial arts: {:X} is hit by {:X} who flies", pActor->formID, pFlies->formID);
        Harm(pActor, BrawlMove::kThrow, 0.5f, false);
        if (!pActor->IsDead())
            Affect(pActor, BrawlMove::kDown);
    }
}

// Up to where a slash has landed it goes on, after that a kick may follow it. 0 none, 1 to 3 on its way, 4 and 5 after it
bool BrawlService::IsFree() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint32_t cState = pPlayer->actorState.GetAttackState();
    if (s_legs && !SpecialAttackService::IsInMove() && (cState >= 8 || (!cState && IsVariable(pPlayer, "IsBlocking")))) // out of a drawn bow, or from behind the shield
    {
        Tell(pPlayer, cState ? "attackStop" : "blockStop");
        return true;
    }
    if (SpecialAttackService::IsInMove() || (cState && cState != 4 && cState != 5))
        return false;
    if (cState)
        Tell(pPlayer, "attackStop");
    return true;
}

void BrawlService::Slash(bool aIsLeft) noexcept
{
    constexpr uint32_t kRightAttack = 0x13005, kLeftAttack = 0x13004;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    m_slash = !s_legs && (aIsLeft || !BladesOf(pPlayer).IsRight) ? kLeftAttack : kRightAttack;
    m_slashBy = Clock::now() + kSlashWaits;
    if (m_running)
        Finish();
    m_lastEnd = Clock::now();
}

void BrawlService::WatchSlash() noexcept
{
    if (!m_slash)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    if (cNow > m_slashBy || m_running || !IsReady(pPlayer) || pPlayer->actorState.GetAttackState() || m_world.ctx().at<CombatMovesService>().StrikeNow(pPlayer, m_slash))
    {
        spdlog::info("Martial arts: a slash out of it, {} ms, attack state {}", std::chrono::duration_cast<std::chrono::milliseconds>(cNow - m_slashBy + kSlashWaits).count(), pPlayer->actorState.GetAttackState());
        m_slash = 0;
    }
}

void BrawlService::OnPress(Press aPress) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;
    if (TakedownService::IsBusy(pPlayer)) // under a thief every press shakes too
        return m_world.ctx().at<TakedownService>().Shake();
    const auto cHeldIn = std::find_if(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return acGrip.Target == pPlayer->formID; });
    if (cHeldIn != m_grips.end()) // every press shakes at the hands that hold them
    {
        cHeldIn->Shaken += 1.f / kShakes;
        if (cHeldIn->Shaken >= 1.f)
        {
            cHeldIn->Shaken = -10.f;
            Send(RequestBrawl::kBreakFree);
        }
        return;
    }
    if (m_under.IsSatOn)
    {
        m_under.Shaken += 1.f / kShakes;
        return;
    }
    if (pPlayer->actorState.IsKnockedDown())
        s_wantsUp = Clock::now();
    if (m_running && !m_running->HasEnded && std::chrono::duration<float>(Clock::now() - m_running->StartedAt).count() < kBrawlMoves[m_running->Move].Next)
    {
        m_next = {aPress, Clock::now()};
        return;
    }
    m_next.reset();
    m_early.reset();
    if (!m_pin.Target && !OwnGrip() && IsVariable(pPlayer, "IsStaggering")) // a blow just shook them: it comes as soon as they stand firm again
    {
        m_early = {aPress, Clock::now()};
        return;
    }
    if (s_blades && !m_pin.Target && !OwnGrip() && !IsFree()) // their own slash comes first, up to where it has landed
    {
        m_early = {aPress, Clock::now()};
        return;
    }
    bool isSure = false;
    const uint8_t cMove = Resolve(aPress, isSure);
    if (cMove < BrawlMove::kMax)
        Begin(cMove, isSure);
}

void BrawlService::NoteHit() noexcept
{
    s_wasHit = true;
}

// The right button with bare fists. Where one walks picks the kick, but only the first one of a row: whoever goes after somebody
// holds a key down all the time, and the row goes on as it should
uint8_t BrawlService::Kick(bool& aIsSure) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    const auto cIsKick = [](uint8_t aMove) { return aMove == BrawlMove::kLowKick || aMove == BrawlMove::kRound || aMove == BrawlMove::kRoundLeft || aMove == BrawlMove::kSpin || aMove == BrawlMove::kFront || aMove == BrawlMove::kSweep || aMove == BrawlMove::kBoot || aMove == BrawlMove::kKneeLift; };
    const bool cIsRow = cNow - m_lastEnd < kChainLasts, cIsNext = cIsRow && cIsKick(m_lastMove);
    const bool cAfterTwo = cIsRow && m_punches >= 2; // two punches and the kick: a hard one
    if (FindDown(pPlayer, kDownReach, !IsFirstPerson()))
        return BrawlMove::kStomp;
    float side = 0.f, ahead = 0.f;
    if (const auto* pControls = PlayerControls::GetInstance())
        side = pControls->Data.PrevMoveVec.x, ahead = pControls->Data.PrevMoveVec.y;
    if (!cIsNext)
        m_kicks = 0;
    const bool cIsStep = m_aheadSince != Clock::time_point{} && cNow - m_aheadSince < 350ms; // just now, not on the way all along
    if (ahead > 0.5f && std::abs(side) < 0.5f && m_lastMove != BrawlMove::kFront && m_lastMove != BrawlMove::kBoot && (cIsStep || (!cIsRow && (pPlayer->actorState.flags1 >> 8 & 1) != 0)))
    {
        aIsSure = cAfterTwo;
        m_kicks = 0;
        return BrawlMove::kFront;
    }
    if (!cIsNext && ahead < -0.5f)
    {
        m_kicks = 1;
        return BrawlMove::kSweep;
    }
    if (!cIsNext && std::abs(side) > 0.5f)
    {
        m_kicks = 2;
        aIsSure = cAfterTwo;
        return side < 0.f ? BrawlMove::kRoundLeft : BrawlMove::kRound;
    }
    if (cAfterTwo && !cIsNext) // out of the punches right into the big ones
        m_kicks = 1;
    const uint8_t cAt = m_kicks;
    m_kicks = static_cast<uint8_t>((m_kicks + 1) % 3);
    if (!cAt)
        return BrawlMove::kLowKick;
    if (cAt == 1)
        return BrawlMove::kRound;
    aIsSure = true; // the third one ends it
    return IsFirstPerson() && !m_wasFirstPerson ? BrawlMove::kRoundLeft : BrawlMove::kSpin; // that one turns the whole body, not through one's own eyes
}

// The other style, on the same buttons: 31/12/2026, "build it in the same way as kungfu but wrestling". The slams come out of the grab
uint8_t BrawlService::Wrestle(Press aPress, bool& aIsSure) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cAfterTwo = Clock::now() - m_lastEnd < kChainLasts && m_punches >= 2;
    switch (aPress)
    {
    case kPunch:
    case kPunchHeld:
    {
        uint8_t move = kForearms[m_chain % std::size(kForearms)];
        if (move == BrawlMove::kLariat && IsFirstPerson() && !m_wasFirstPerson) // turns the whole body, not through one's own eyes
            move = kForearms[++m_chain % std::size(kForearms)];
        m_chain = static_cast<uint8_t>((m_chain + 1) % std::size(kForearms));
        return move;
    }
    case kHookTap:
    case kHookHeld:
        switch (const uint8_t cKick = Kick(aIsSure); cKick) // the same way of walking, the same place in the row
        {
        case BrawlMove::kStomp: return BrawlMove::kLegDrop;
        case BrawlMove::kFront:
        case BrawlMove::kSpin: return BrawlMove::kBoot;
        case BrawlMove::kRoundLeft:
            if (!m_kicks) // the third one, through one's own eyes
                return BrawlMove::kBoot;
            [[fallthrough]];
        case BrawlMove::kRound: return BrawlMove::kKneeLift;
        default: return cKick;
        }
    case kUpperTap: return BrawlMove::kEuro;
    case kBodyHeld: return BrawlMove::kChop;
    case kLow: return BrawlMove::kTackle; // both legs, and on top of them
    case kUpperHeld: return BrawlMove::kDropkick;
    case kTurn: aIsSure = cAfterTwo; return BrawlMove::kLariat;
    case kKick:
        if (FindDown(pPlayer, kDownReach, !IsFirstPerson()))
            return BrawlMove::kMax; // the stomp, as ever
        aIsSure = cAfterTwo;
        return BrawlMove::kBoot;
    default: return BrawlMove::kMax; // as ever
    }
}

// Low, the hands open and ahead, as long as they only stand or walk there. The others hear of it with the end of every movement and every few seconds
void BrawlService::WatchStance() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    const auto cStands = [&](const Actor* apActor)
    {
        return const_cast<Actor*>(apActor)->GetNiNode() && !apActor->IsDead() && !IsHeld(apActor) && !apActor->actorState.IsKnockedDown() && !apActor->actorState.IsBleedingOut() && !apActor->actorState.IsSwimming() &&
               !(apActor->actorState.flags1 >> 8 & 1) && !IsVariable(const_cast<Actor*>(apActor), "IsStaggering") && !IsVariable(const_cast<Actor*>(apActor), "IsBlocking") &&
               std::none_of(m_moving.begin(), m_moving.end(), [&](const Moving& acOne) { return acOne.Actor == apActor->formID && cNow < acOne.Until - 180ms; });
    };
    std::vector<uint32_t> low;
    const bool cIsOne = IsWrestling() && !s_legs;
    if (cIsOne && !m_running && !OwnGrip() && !m_pin.Target && !m_under.IsSatOn && m_airSince == Clock::time_point{} && !m_world.ctx().at<CombatMovesService>().HasJustDashed() && cStands(pPlayer))
        low.push_back(pPlayer->formID);
    for (auto it = s_wrestlers.begin(); it != s_wrestlers.end();)
    {
        Actor* pOther = Cast<Actor>(TESForm::GetById(it->first));
        if (cNow > it->second || !pOther || pOther == pPlayer)
        {
            it = s_wrestlers.erase(it);
            continue;
        }
        if (pOther->actorState.IsWeaponDrawn() && cStands(pOther))
            low.push_back(it->first);
        ++it;
    }
    HitFeel::Crouch(low);
    static bool s_said = false;
    static Clock::time_point s_nextSaid{};
    if (m_isOn && m_transport.IsOnline() && (cIsOne != s_said || (cIsOne && cNow >= s_nextSaid)) && !m_running && !OwnGrip() && !m_pin.Target && !IsHeld(pPlayer))
    {
        s_said = cIsOne;
        s_nextSaid = cNow + 5s;
        Send(RequestBrawl::kStop, 0, nullptr, cIsOne ? 1 : 0);
    }
}

// Which movement a press means right now
uint8_t BrawlService::Resolve(Press aPress, bool& aIsSure) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    aIsSure = m_isOutOfDash = false;
    m_after = kPressMax;
    if (aPress == kSwitch)
    {
        Switch();
        return BrawlMove::kNone;
    }
    if (const Grip* pHolds = OwnGrip(); aPress >= kToAhead && aPress <= kToRight && (m_pin.Target || !pHolds || pHolds->How != kInFront))
        return BrawlMove::kNone;
    if (m_pin.Target)
    {
        // The one that would kill them is the cut, but only while our animation has them on their back: else see StrikeHeld
        Actor* pUnder = Cast<Actor>(TESForm::GetById(m_pin.Target));
        const Grip* pLies = OwnGrip();
        if (aPress <= kHookHeld && s_blades && pUnder && pLies && pLies->How == kOnBack && pLies->IsPlaying && !IsRemotePlayer(pUnder) && !pUnder->IsDead() && (s_claws || BladesOf(pPlayer).IsRight) &&
            pUnder->GetActorValue(ActorValueInfo::kHealth) <= std::max(m_pin.Took * 1.1f, pUnder->GetActorPermanentValue(ActorValueInfo::kHealth) * 0.06f))
            return BrawlMove::kBehead;
        if (aPress == kPunch || aPress == kPunchHeld || aPress == kHookTap || aPress == kHookHeld)
        {
            m_pin.IsLeft = !m_pin.IsLeft;
            if (s_blades && !s_claws)
            {
                const bool cIsLeft = s_isLeftArmed && (m_pin.IsLeft || !BladesOf(pPlayer).IsRight);
                return cIsLeft ? BrawlMove::kStabLeft : BrawlMove::kStabRight;
            }
            return m_pin.IsLeft ? BrawlMove::kPoundLeft : BrawlMove::kPoundRight;
        }
        EndPin();
        return BrawlMove::kNone;
    }
    if (const Grip* pGrip = OwnGrip())
    {
        const bool cIsBehind = pGrip->IsBehind;
        switch (aPress)
        {
        case kPunch:
        case kPunchHeld:
            if (cIsBehind)
            {
                m_nextSqueeze = std::min(m_nextSqueeze, cNow); // tighter
                return BrawlMove::kNone;
            }
            m_kneeNext = !m_kneeNext;
            return m_kneeNext ? BrawlMove::kButt : BrawlMove::kHoldKnee;
        case kHookTap:
        case kHookHeld: return cIsBehind ? BrawlMove::kNone : BrawlMove::kGroin;
        case kToAhead: return BrawlMove::kPress;
        case kToBack: return BrawlMove::kMonkey;
        case kToLeft: return BrawlMove::kHipLeft;
        case kToRight: return BrawlMove::kHipRight;
        case kUpperTap: return cIsBehind ? BrawlMove::kNone : BrawlMove::kSweepSlam;
        case kBodyHeld: return cIsBehind ? BrawlMove::kSuplex : BrawlMove::kSweepSlam; // on the uppercut's key since 30/12/2026 22:32
        case kLow:
        case kUpperHeld: // and this one on the sweep's
            if (!cIsBehind)
                return BrawlMove::kPileDriver;
            EndOwnGrip(true);
            Finish();
            return BrawlMove::kNone;
        case kKick:
            if (!cIsBehind)
                return BrawlMove::kThrow;
            EndOwnGrip(true);
            return BrawlMove::kFront;
        case kTurn: // 30/12/2026: executions "on 40% or less hp enemies"
            if (cIsBehind)
                return BrawlMove::kSuplex;
            if (Actor* pHeld = Cast<Actor>(TESForm::GetById(pGrip->Target)); pHeld && HealthOf(pHeld) <= kThrowsOff)
                return BrawlMove::kSnap;
            BreakOff(false);
            return BrawlMove::kNone;
        case kGrip: return cIsBehind ? BrawlMove::kSuplex : BrawlMove::kTakedown;
        case kFury:
        case kOwn: return BrawlMove::kNone; // not with somebody in one's hands
        default:
            EndOwnGrip(true);
            Finish();
            return BrawlMove::kNone;
        }
    }

    const bool cIsRow = cNow - m_lastEnd < kChainLasts;
    if (!cIsRow)
        m_chain = m_punches = 0;
    const bool cAfterTwo = cIsRow && m_punches >= 2;
    auto& moves = m_world.ctx().at<CombatMovesService>();
    if (aPress == kOwn && s_claws)
    {
        if (m_running)
            Finish();
        m_world.ctx().at<SpecialAttackService>().OnKey();
        return BrawlMove::kNone;
    }
    // A button that came during a kick: now it's the weapon's own slash. With an empty left hand the right one is a hook out of it
    if (s_legs && aPress != kKick)
    {
        const int32_t cType = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", -1, pPlayer, 1);
        if (aPress <= kPunchHeld && cType >= 1 && cType <= 6) // swords to battleaxes
            Slash(false);
        return BrawlMove::kNone;
    }
    // Over somebody who lies there a jump and the left button are the elbow, unless somebody who stands is closer
    if (aPress == kPunch && m_airSince != Clock::time_point{} && FindDown(pPlayer, kDownReach, true, 280.f))
        return BrawlMove::kElbowDrop;
    if (s_blades && aPress <= kHookHeld && (aPress <= kPunchHeld || s_isLeftArmed))
    {
        Slash(aPress >= kHookTap);
        return BrawlMove::kNone;
    }
    // First: the push of a dodge lifts them off the ground for a moment, that's no jump
    if (moves.HasJustDashed())
    {
        uint8_t cOut = aPress == kPunch || aPress == kPunchHeld ? BrawlMove::kSuperman : aPress == (IsBare(pPlayer) ? kHookTap : kKick) ? BrawlMove::kSide : aPress == kHookTap || aPress == kHookHeld || aPress == kKick ? BrawlMove::kSlam : aPress == kGrip ? (s_blades && !s_legs ? BrawlMove::kPounce : BrawlMove::kTackle) : BrawlMove::kNone;
        if (IsWrestling()) // a clothesline and a boot on the run, the shoulder and the spear stay
            cOut = cOut == BrawlMove::kSuperman ? BrawlMove::kLariat : cOut == BrawlMove::kSide ? BrawlMove::kBoot : cOut;
        if (cOut < BrawlMove::kMax)
        {
            moves.UseDash();
            m_isOutOfDash = true;
            return cOut;
        }
    }
    if (m_airSince != Clock::time_point{} && IsWrestling() && (aPress == kHookTap || aPress == kKick || aPress == kTurn || aPress == kUpperHeld))
        return aPress == kHookTap && FindDown(pPlayer, kDownReach, true, 280.f) ? BrawlMove::kLegDrop : BrawlMove::kDropkick;
    if (m_airSince != Clock::time_point{})
    {
        switch (aPress)
        {
        case kPunch: return BrawlMove::kKnee;
        case kPunchHeld:
        case kHookHeld: return BrawlMove::kHeel;
        case kHookTap:
        case kTurn:
        case kUpperHeld: return BrawlMove::kFly;
        case kKick: return BrawlMove::kSide;
        default: return BrawlMove::kNone;
        }
    }
    if (IsWrestling())
    {
        if (const uint8_t cMove = Wrestle(aPress, aIsSure); cMove != BrawlMove::kMax)
            return cMove;
    }
    switch (aPress)
    {
    case kPunch:
    case kPunchHeld:
    {
        uint8_t move = kPunches[m_chain % std::size(kPunches)];
        if (move == BrawlMove::kBackfist && IsFirstPerson() && !m_wasFirstPerson) // it turns the whole body, through one's own eyes the uppercut follows
            move = kPunches[++m_chain % std::size(kPunches)];
        m_chain = static_cast<uint8_t>((m_chain + 1) % std::size(kPunches));
        return move;
    }
    case kHookTap: return IsBare(pPlayer) ? Kick(aIsSure) : BrawlMove::kHook;
    case kHookHeld: return BrawlMove::kRound;
    case kKick:
        if (Actor* pDown = FindDown(pPlayer, kDownReach, !IsFirstPerson()))
        {
            const NiPoint3 cAt = BoneOf(pDown, "NPC Spine1 [Spn1]").value_or(pDown->position);
            if (const float cBeside = Beside(pPlayer, cAt); std::abs(cBeside) > kStepCone && Far(pPlayer->position, cAt) > 25.f)
                pPlayer->SetRotation(pPlayer->rotation.x, pPlayer->rotation.y, pPlayer->rotation.z + cBeside);
            return BrawlMove::kStomp;
        }
        aIsSure = cAfterTwo; // two punches and the kick: off their feet
        return BrawlMove::kFront;
    case kUpperTap: return BrawlMove::kUpper;
    case kUpperHeld: return BrawlMove::kSomersault;
    case kTurn:
        aIsSure = cAfterTwo;
        return (m_lastMove == BrawlMove::kSpin || m_lastMove == BrawlMove::kRound) && cNow - m_lastEnd < kSpinAgain ? BrawlMove::kTornado : BrawlMove::kSpin;
    case kGrip:
        if (FindRising(pPlayer, kDownReach + 80.f)) // half up already: a leap onto them, and down again
            return s_blades && !s_legs ? BrawlMove::kPounce : BrawlMove::kTackle;
        if (Actor* pDown = FindDown(pPlayer, kDownReach, true))
        {
            StartPin(pDown);
            return BrawlMove::kNone;
        }
        if (s_blades) // 30/12/2026: "with weapons you cannot grab people". Out of a dash they still jump on somebody, and on somebody who lies there
            return BrawlMove::kNone;
        return BrawlMove::kGrab;
    case kLow: return BrawlMove::kSweep;
    case kBodyTap: return BrawlMove::kBlows;
    case kBodyHeld: return BrawlMove::kPalm;
    case kFury:
    case kOwn:
        if (!IsReady(pPlayer) || !m_world.ctx().at<SpecialAttackService>().Spend(SpecialMove::kFists))
            return BrawlMove::kNone;
        aIsSure = true;
        return BrawlMove::kBurst;
    default: return BrawlMove::kNone;
    }
}

// The view from outside may have been turned round them: they strike where one looks, as with any weapon
void BrawlService::FaceView() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    auto* pCamera = PlayerCamera::Get();
    if (!pCamera || !pCamera->currentState || pCamera->currentState->id != TESCameraState::kThirdPerson || !pCamera->cameraRoot.object)
        return;
    const auto* pRoot = reinterpret_cast<const uint8_t*>(pCamera->cameraRoot.object);
    const auto* cpTurn = reinterpret_cast<const float*>(pRoot + kWorldTurn);
    const auto& cAt = *reinterpret_cast<const NiPoint3*>(pRoot + kWorldAt);
    const float cX = pPlayer->position.x - cAt.x, cY = pPlayer->position.y - cAt.y, cAbove = cAt.z - pPlayer->position.z - 60.f;
    if (cAbove > 0.f && cX * cX + cY * cY < cAbove * cAbove * 0.8f) // looks steeply down: that is no direction to strike in
        return;
    // Whichever of its axes points at them is the one it looks along
    float best = 0.f, yaw = pPlayer->rotation.z;
    for (int i = 0; i < 3; ++i)
    {
        const float cSide = cpTurn[i], cAhead = cpTurn[3 + i], cMeets = cSide * cX + cAhead * cY;
        if (std::abs(cMeets) > std::abs(best))
        {
            best = cMeets;
            yaw = cMeets > 0.f ? std::atan2(cSide, cAhead) : std::atan2(-cSide, -cAhead);
        }
    }
    const float cTurn = Wrap(yaw - pPlayer->rotation.z);
    if (std::abs(cTurn) < 0.06f)
        return;
    float& free = *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pCamera->currentState) + kFreeLook);
    spdlog::info("Martial arts: turns {:.2f} to where one looks, free look {:.2f}", cTurn, free);
    if (std::isfinite(free) && std::abs(std::abs(Wrap(free)) - std::abs(cTurn)) < 0.35f)
        free = 0.f;
    pPlayer->SetRotation(pPlayer->rotation.x, pPlayer->rotation.y, pPlayer->rotation.z + cTurn);
}

static NiPoint3 s_stepFrom{}, s_stepTo{}; // where both stood when the step began
static uint32_t s_onto{}; // whoever is still getting up and leapt onto

// A sudden turn of one's own view only confuses, a soft one keeps them in it
static float SoftTurn(float aTurn) noexcept
{
    return IsFirstPerson() ? std::clamp(Wrap(aTurn), -0.4f, 0.4f) : Wrap(aTurn);
}

// Towards whoever stands ahead, to where the fist or the foot meets their skin: closer, or a little back if they stand too close
uint32_t BrawlService::Step(uint8_t aMove) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    BrawlMove cMove = kBrawlMoves[aMove];
    constexpr float kStride = 78.f, kRunning = 130.f; // one step of the legs, and what somebody who runs still has in them
    if (!m_isOutOfDash && m_airSince == Clock::time_point{} && aMove != BrawlMove::kBurst && aMove != BrawlMove::kFly && !IsLeap(aMove))
        cMove.Step = std::min(cMove.Step, s_goesAhead ? kRunning : kStride);
    const Contact cContact = ContactOf(aMove);
    if (cMove.Step <= 0.f)
        return 0;
    float best = cMove.Reach + cMove.Step, goes = s_goesAhead ? cMove.Step * 0.5f : cMove.Step * 0.12f, way = pPlayer->rotation.z;
    const bool cIsLow = aMove == BrawlMove::kStomp;
    Actor* pWhom = nullptr;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            const bool cIsEnemy = IsEnemy(apActor, pPlayer);
            if (s_onto ? apActor->formID != s_onto : IsDown(apActor) != cIsLow || (!cIsEnemy && aMove != BrawlMove::kGrab)) // hands can be laid on anybody
                return;
            const NiPoint3 cAt = cIsLow ? BoneOf(apActor, "NPC Spine1 [Spn1]").value_or(apActor->position) : apActor->position; // a body that fell lies somewhere else than its owner stands
            const float cFar = Far(pPlayer->position, cAt) - (cIsLow ? 15.f : Width(apActor)), cBeside = Beside(pPlayer, cAt), cHow = cFar + std::abs(cBeside) * 40.f + (cIsEnemy ? 0.f : 80.f);
            if (cFar >= cMove.Reach + cMove.Step || cHow >= best || (!s_onto && std::abs(cBeside) > kStepCone) || std::abs(apActor->position.z - pPlayer->position.z) > 120.f)
                return;
            best = cHow;
            pWhom = apActor;
            way = pPlayer->rotation.z + cBeside;
            goes = cIsLow ? std::clamp(cFar - cMove.Reach * 0.45f, 0.f, cMove.Step) : 0.f;
        },
        aMove == BrawlMove::kGrab);
    const float cSeconds = std::max(0.18f, cMove.At[0] + 0.05f);
    if (pWhom && !cIsLow)
    {
        m_turnLeft = SoftTurn(way - pPlayer->rotation.z); // the blow goes straight ahead, so they face them
        s_stepFrom = pPlayer->position;
        s_stepTo = pWhom->position;
        const float cFar = Height(pWhom) > kBig ? Far(pPlayer->position, pWhom->position) - Width(pWhom) : SkinFar(pPlayer, pWhom, cContact.Part);
        const float cGap = cFar - cContact.Fits * SizeOf(pPlayer) + 3.f;
        goes = std::clamp(cGap, -16.f, cMove.Step);
        if (cGap < -20.f && !IsRemotePlayer(pWhom) && Height(pWhom) <= kBig && !IsVariable(pWhom, "IsBlocking")) // breast to breast there is no room for a blow
        {
            const float cBack = std::min(-cGap - 16.f, 34.f);
            Push(pWhom, std::sin(way) * cBack, std::cos(way) * cBack, cSeconds);
        }
        spdlog::info("Martial arts: {} skin to skin {:.0f}, fits at {:.0f}, goes {:.0f}, turns {:.2f}", cMove.cpEvent + 5, cFar, cContact.Fits * SizeOf(pPlayer), goes, m_turnLeft);
    }
    if (std::abs(goes) >= 3.f)
    {
        if (m_airSince != Clock::time_point{})
            Fly(std::sin(way) * goes, std::cos(way) * goes, cSeconds);
        else
            Push(pPlayer, std::sin(way) * goes, std::cos(way) * goes, cSeconds);
    }
    return pWhom ? pWhom->formID : 0;
}

// Down onto somebody who lies there, so that the elbow meets their chest. A real leap, however low the jump still is: up, flat in the air, down across them
uint32_t BrawlService::DropOnto(uint8_t aMove) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Actor* pWhom = FindDown(pPlayer, kDownReach, true, 280.f);
    if (!pWhom)
        return 0;
    NiPoint3 chest = BoneOf(pWhom, "NPC Spine2 [Spn2]").value_or(pWhom->position);
    if (const float cHigh = chest.z - pWhom->position.z; cHigh > 30.f && m_airSince == Clock::time_point{})
    {
        const NiPoint3 cFrom = BoneOf(pWhom, "NPC Pelvis [Pelv]").value_or(chest);
        float x = chest.x - cFrom.x, y = chest.y - cFrom.y;
        if (std::hypot(x, y) < 10.f) // still upright: away from whoever did it
            x = chest.x - pPlayer->position.x, y = chest.y - pPlayer->position.y;
        const float cGoes = std::min(cHigh, 100.f) * 0.8f / std::max(1.f, std::hypot(x, y));
        chest.x += x * cGoes;
        chest.y += y * cGoes;
        chest.z = pWhom->position.z + 12.f;
    }
    const NiPoint3 cChest = chest, cHead = BoneOf(pWhom, "NPC Head [Head]").value_or(cChest), cHips = BoneOf(pWhom, "NPC Pelvis [Pelv]").value_or(cChest);
    float yaw = pPlayer->rotation.z;
    if (const float cX = cChest.x - pPlayer->position.x, cY = cChest.y - pPlayer->position.y; std::hypot(cX, cY) > 45.f)
        yaw = std::atan2(cX, cY);
    if (Far(cHead, cHips) > 12.f) // across them, from the side this player is on
    {
        const float cTurn = Wrap(std::atan2(cHead.x - cHips.x, cHead.y - cHips.y) + kPi / 2.f - yaw);
        yaw = Wrap(yaw + (std::abs(cTurn) <= kPi / 2.f ? cTurn : Wrap(cTurn + kPi)));
    }
    pPlayer->SetRotation(pPlayer->rotation.x, pPlayer->rotation.y, yaw);
    const float cSize = SizeOf(pPlayer), cSide = (aMove == BrawlMove::kLegDrop ? kLegSide : kElbowSide) * cSize, cAhead = (aMove == BrawlMove::kLegDrop ? kLegAhead : kElbowAhead) * cSize, cSin = std::sin(yaw), cCos = std::cos(yaw), cTime = kBrawlMoves[aMove].At[0];
    const float cX = cChest.x - cCos * cSide - cSin * cAhead - pPlayer->position.x, cY = cChest.y + cSin * cSide - cCos * cAhead - pPlayer->position.y;
    const float cDown = pPlayer->position.z - (std::min({cChest.z, cHead.z, cHips.z}) - 9.f);
    constexpr float kFalls = 1100.f;
    if (m_airSince == Clock::time_point{}) // from a stand: the hop is part of the movement
    {
        Push(pPlayer, cX, cY, cTime);
        spdlog::info("Martial arts: a leg for {:X}, {:.0f} to go", pWhom->formID, std::hypot(cX, cY));
        return pWhom->formID;
    }
    if (const auto cSpeed = SpeedOf(pPlayer))
        SetSpeed(pPlayer, (*cSpeed)[0], (*cSpeed)[1], std::clamp(0.5f * kFalls * cTime - cDown / cTime, -900.f, 420.f));
    Fly(cX, cY, cTime);
    spdlog::info("Martial arts: an elbow for {:X}, {:.0f} to go, {:.0f} down", pWhom->formID, std::hypot(cX, cY), cDown);
    return pWhom->formID;
}

// Straight at somebody out of a second jump: as fast as it takes, and no further than to them, so nobody flies past them off a
// cliff. The push ends at a wall by itself
void BrawlService::Fly(float aX, float aY, float aSeconds) noexcept
{
    const auto cNow = Clock::now();
    m_flying = {aX / aSeconds, aY / aSeconds, PlayerCharacter::Get()->position, cNow, cNow + std::chrono::milliseconds(static_cast<int64_t>(aSeconds * 1000.f)), cNow, false};
}

void BrawlService::WatchFlying() noexcept
{
    if (m_flying.Until == Clock::time_point{})
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    const float cPassed = std::chrono::duration<float>(cNow - m_flying.Since).count();
    const auto cSpeed = SpeedOf(pPlayer);
    if (cNow >= m_flying.Until || !m_running || !cSpeed || !IsReady(pPlayer) || (cPassed > 0.15f && !FlightOf(pPlayer)))
    {
        spdlog::info("Martial arts: flew {:.0f} of {:.0f} in {:.2f} s{}", Far(pPlayer->position, m_flying.From), std::hypot(m_flying.X, m_flying.Y) * cPassed, cPassed, m_flying.IsCarried ? ", carried" : "");
        if (cSpeed && FlightOf(pPlayer))
            SetSpeed(pPlayer, m_flying.X * 0.12f, m_flying.Y * 0.12f, (*cSpeed)[2]); // not on past whoever they flew at
        m_flying = {};
        return;
    }
    const float cFlew = Far(pPlayer->position, m_flying.From), cShould = std::hypot(m_flying.X, m_flying.Y) * cPassed;
    // What is missing is caught up with within a tenth of a second, and nobody gets ahead of it
    const float cFast = std::hypot(m_flying.X, m_flying.Y), cPart = cFast > 1.f ? std::clamp(1.f + (cShould - cFlew) / (cFast * 0.1f), 0.5f, 1.5f) / kAirKeeps : 1.f;
    SetSpeed(pPlayer, m_flying.X * cPart, m_flying.Y * cPart, (*cSpeed)[2]);
    if (!m_flying.IsCarried && cPassed > 0.07f && cFlew < cShould * 0.3f)
        spdlog::info("Martial arts: only flew {:.0f} of {:.0f} after {:.2f} s, speed was {:.0f} {:.0f} {:.0f}, flight {}", cFlew, cShould, cPassed, (*cSpeed)[0], (*cSpeed)[1], (*cSpeed)[2], FlightOf(pPlayer)), m_flying.IsCarried = true;
    if (m_flying.IsCarried && m_running->Whom) // somebody they see is right ahead, so no wall is in the way
    {
        const float cStep = std::min(std::chrono::duration<float>(cNow - m_flying.Last).count(), 0.05f);
        NiPoint3 to = pPlayer->position;
        to.x += m_flying.X * cStep;
        to.y += m_flying.Y * cStep;
        pPlayer->ForcePosition(to);
    }
    m_flying.Last = cNow;
}

std::optional<float> BrawlService::Soar(float aSide, float aAhead) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (s_takes)
        spdlog::info("Martial arts: second jump, ready {}, grip {}, pinned {:X}, keys {:.1f} {:.1f}", pPlayer && IsReady(pPlayer), OwnGrip() != nullptr, m_pin.Target, aSide, aAhead);
    if (!s_takes || s_legs || !pPlayer || !IsReady(pPlayer) || OwnGrip() || m_pin.Target || IsHeld(pPlayer) || aAhead < -0.5f || std::abs(aSide) > std::abs(aAhead) + 0.3f)
        return std::nullopt;
    if (m_running && !m_running->HasEnded && std::chrono::duration<float>(Clock::now() - m_running->StartedAt).count() < kBrawlMoves[m_running->Move].Next)
        return std::nullopt;
    if (!IsFirstPerson())
        FaceView();
    float best = kSoarFar;
    Actor* pWhom = nullptr;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            const float cFar = Far(pPlayer->position, apActor->position), cBeside = std::abs(Beside(pPlayer, apActor->position)), cUp = apActor->position.z - pPlayer->position.z, cHow = cFar + cBeside * 250.f;
            if (cFar > kSoarFar || cBeside > 50.f * kPi / 180.f || cHow >= best || cUp > 90.f || cUp < -260.f || IsDown(apActor) || !IsEnemy(apActor, pPlayer))
            {
                if (cFar < 500.f)
                    spdlog::info("Martial arts: no flying kick at {:X}, {:.0f} away, {:.2f} beside, {:.0f} up, down {}, stands {}, enemy {}", apActor->formID, cFar, cBeside, cUp, apActor->actorState.IsKnockedDown(), IsStanding(apActor), IsEnemy(apActor, pPlayer));
                return;
            }
            // What the player sees depends on the camera, and not everybody looks this way: one of the two is enough, no wall is between them
            if (!(cFar < 420.f && std::abs(cUp) < 50.f) && !Ask<bool, Actor, TESObjectREFR*>("Actor", "HasLOS", true, pPlayer, apActor) && !Ask<bool, Actor, TESObjectREFR*>("Actor", "HasLOS", false, apActor, pPlayer))
            {
                spdlog::info("Martial arts: no flying kick at {:X}, {:.0f} away, something is between them", apActor->formID, cFar);
                return;
            }
            best = cHow;
            pWhom = apActor;
        });
    if (!pWhom)
    {
        spdlog::info("Martial arts: nobody ahead for a flying kick");
        return std::nullopt;
    }
    const float cTurn = Beside(pPlayer, pWhom->position);
    pPlayer->SetRotation(pPlayer->rotation.x, pPlayer->rotation.y, pPlayer->rotation.z + cTurn);
    m_turnLeft = 0.f;
    if (!Begin(BrawlMove::kSoar, false))
        return std::nullopt;
    const float cGap = std::max(0.f, SkinFar(pPlayer, pWhom, HitFeel::Touch::kChest) - ContactOf(BrawlMove::kSoar).Fits * SizeOf(pPlayer) + 6.f);
    const float cSeconds = std::clamp(cGap / kSoarFast, 0.36f, 0.85f);
    Fly(std::sin(pPlayer->rotation.z) * cGap, std::cos(pPlayer->rotation.z) * cGap, cSeconds);
    m_running->Whom = m_soarAt = pWhom->formID;
    for (Moving& moving : m_moving)
        if (moving.Actor == pPlayer->formID)
            moving.Whom = m_soarAt;
    m_soarUntil = Clock::now() + std::chrono::milliseconds(static_cast<int64_t>(cSeconds * 1000.f) + 60);
    // They have to arrive with the foot in front of the chest: about 15 over where the other one stands. The foot is there after
    // two thirds of the time, the push gets slower and slower
    constexpr float kFalls = 1100.f;
    const float cThere = cSeconds * 0.8f, cUp = pWhom->position.z + 15.f - pPlayer->position.z, cSpeed = std::max(0.f, kFalls * 0.5f * cThere + cUp / cThere);
    const float cHigh = std::clamp(cSpeed * cSpeed / (2.f * kFalls), 4.f, 110.f);
    spdlog::info("Martial arts: flies at {:X}, {:.0f} to go in {:.2f} s, they stand {:.0f} higher, jumps {:.0f}", pWhom->formID, cGap, cSeconds, pWhom->position.z - pPlayer->position.z, cHigh);
    return cHigh;
}

// A dash easily goes past whoever stands close: the blow out of it turns round to them
static void TurnBack(PlayerCharacter* apPlayer, const BrawlMove& acMove) noexcept
{
    float best = 230.f, turn = 0.f;
    bool isAhead = false;
    ForOthers(apPlayer,
        [&](Actor* apActor)
        {
            if (IsDown(apActor) || !IsEnemy(apActor, apPlayer) || std::abs(apActor->position.z - apPlayer->position.z) > 100.f)
                return;
            const float cFar = Far(apPlayer->position, apActor->position) - Width(apActor), cBeside = Beside(apPlayer, apActor->position);
            if (std::abs(cBeside) <= kStepCone)
                isAhead = isAhead || cFar < acMove.Reach + acMove.Step;
            else if (cFar < best)
            {
                best = cFar;
                turn = cBeside;
            }
        });
    if (isAhead || turn == 0.f)
        return;
    spdlog::info("Martial arts: turns {:.2f} to whom the dash went past", turn);
    apPlayer->SetRotation(apPlayer->rotation.x, apPlayer->rotation.y, apPlayer->rotation.z + turn);
}

static float s_groundAt{}; // how high the ground was they jumped off

bool BrawlService::Begin(uint8_t aMove, bool aIsSure) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !IsReady(pPlayer))
        return false;
    const BrawlMove& cMove = kBrawlMoves[aMove];
    const bool cIsFree = !OwnGrip() && !m_pin.Target;
    if (!cMove.IsSeen && IsFirstPerson())
    {
        PlayerCamera::Get()->ForceThirdPerson();
        m_wasFirstPerson = true;
    }
    else if (cIsFree && !IsTossed(aMove) && !IsBrokenOff(aMove) && aMove != BrawlMove::kPushOff && aMove != BrawlMove::kRise && !IsDrop(aMove) && aMove != BrawlMove::kBind && aMove != BrawlMove::kBindLow)
        FaceView();
    if (m_isOutOfDash && !IsFirstPerson()) // through one's own eyes a sudden turn only confuses
        TurnBack(pPlayer, cMove);
    m_isOutOfDash = false;
    if (!Play(pPlayer, aMove, false))
    {
        spdlog::warn("Martial arts: this body doesn't know {}", cMove.cpEvent);
        return false;
    }
    float factor = 1.f;
    if (cMove.Stamina > 0.f)
    {
        if (pPlayer->GetActorValue(ActorValueInfo::kStamina) <= 0.f)
        {
            factor = kTired;
            if (cMove.Stamina >= 7.f)
                Blink(ActorValueInfo::kStamina);
        }
        else
            pPlayer->actorValueOwner.ForceCurrent(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kStamina, -cMove.Stamina);
    }
    if (CombatMovesService::IsUntouchable(pPlayer))
        factor *= kCounter; // a blow right out of the dodge
    const bool cIsPunch = aMove <= BrawlMove::kUpper || (aMove >= BrawlMove::kForearm && aMove <= BrawlMove::kEuro);
    m_punches = cIsPunch ? static_cast<uint8_t>(std::min(m_punches + 1, 9)) : 0;
    m_running = Running{aMove, Clock::now(), 0, factor, aIsSure, false};
    m_lastMove = aMove;
    m_lastEnd = Clock::now() + std::chrono::milliseconds(static_cast<int64_t>(cMove.Next * 1000.f));
    m_turnLeft = 0.f;
    if (cIsFree)
    {
        if (Actor* pRises = IsLeap(aMove) ? FindRising(pPlayer, cMove.Reach + cMove.Step) : nullptr)
        {
            s_onto = pRises->formID;
            s_stays[s_onto].Until = {};
            spdlog::info("Martial arts: {:X} is still getting up, state {}, head {:.0f} high", s_onto, pRises->actorState.GetKnockState(), HeadOver(pRises));
        }
        m_running->Whom = IsDrop(aMove) ? DropOnto(aMove) : Step(aMove);
        m_running->IsOnto = s_onto && m_running->Whom == s_onto;
        s_onto = 0;
    }
    if (const auto cSpeed = SpeedOf(pPlayer); cSpeed && m_airSince != Clock::time_point{} && FlightOf(pPlayer) && (aMove == BrawlMove::kKnee || aMove == BrawlMove::kHeel || aMove == BrawlMove::kFly || aMove == BrawlMove::kSide || aMove == BrawlMove::kDropkick))
    {
        // The crouch of the landing would cut the kick off: up again just as much as it takes until the foot is there
        constexpr float kFalls = 1100.f;
        const Actor* pWhom = m_running->Whom ? Cast<Actor>(TESForm::GetById(m_running->Whom)) : nullptr;
        const float cHigh = std::clamp(pPlayer->position.z - (pWhom ? pWhom->position.z : s_groundAt), 0.f, 250.f), cTime = cMove.At[0] + (aMove == BrawlMove::kKnee ? 0.04f : 0.09f);
        if (const float cUp = std::min(0.5f * kFalls * cTime - cHigh / cTime, 300.f); cUp > (*cSpeed)[2] || aMove == BrawlMove::kKnee) // a knee that still rises would go over them
        {
            SetSpeed(pPlayer, (*cSpeed)[0], (*cSpeed)[1], cUp);
            spdlog::info("Martial arts: {} {:.0f} above the ground, up with {:.0f} instead of {:.0f}", cMove.cpEvent + 5, cHigh, cUp, (*cSpeed)[2]);
        }
    }
    for (Moving& moving : m_moving)
        if (moving.Actor == pPlayer->formID && m_running->Whom)
            moving.Whom = m_running->Whom;
    Sounds(pPlayer, aMove);
    if (const Grip* pGrip = OwnGrip(); pGrip && (pGrip->How < kOnBack || pGrip->IsPlaying))
    {
        if (Actor* pTarget = Cast<Actor>(TESForm::GetById(pGrip->Target)))
            Play(pTarget, VictimNow(pTarget->formID, aMove, pGrip->How), false);
    }
    Send(RequestBrawl::kStart, aMove);
    spdlog::info("Martial arts: {}{}", cMove.cpEvent + 5, aIsSure ? ", they will go down" : "");
    return true;
}

// Back to the guard, or to holding whoever is held
void BrawlService::Finish() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const Grip* pGrip = OwnGrip();
    const uint8_t cLoop = m_pin.Target ? BrawlMove::kMount : pGrip ? (pGrip->IsBehind ? BrawlMove::kChoke : BrawlMove::kHold) : BrawlMove::kNone;
    if (m_running)
        m_running->HasEnded = true;
    if (cLoop < BrawlMove::kMax)
    {
        m_running.reset();
        Play(pPlayer, cLoop, true);
        if (pGrip && (pGrip->How < kOnBack || pGrip->IsPlaying))
            Play(Cast<Actor>(TESForm::GetById(pGrip->Target)), VictimNow(pGrip->Target, cLoop, pGrip->How), true);
        Send(RequestBrawl::kStart, cLoop);
        return;
    }
    m_running.reset();
    std::erase_if(m_moving, [&](const Moving& acOne) { return acOne.Actor == pPlayer->formID; });
    Tell(pPlayer, kBrawlOut);
    Send(RequestBrawl::kStop, 0, nullptr, IsWrestling() ? 1 : 0); // 1: stands like a wrestler
}

// Killed while their fall still waited, the game takes them for lying already: no fall comes, they get up and stand there, dead. That
// is noticed here for everybody who went down in a fight like this, in every player's game
struct Dying
{
    Clock::time_point Until{}, StandsSince{};
    uint32_t Tries{};
};
static std::unordered_map<uint32_t, Dying> s_dying;
static void Collapse(Actor* apActor) noexcept
{
    if (!apActor->currentProcess || !apActor->GetNiNode() || apActor->GetExtension()->IsPlayer())
        return;
    spdlog::info("Martial arts: {:X} died in knock state {}, falls for good", apActor->formID, apActor->actorState.GetKnockState());
    apActor->actorState.SetKnockState(0);
    apActor->currentProcess->KnockExplosion(apActor, &apActor->position, 0.f);
}

static void WatchDying() noexcept
{
    const auto cNow = Clock::now();
    for (auto it = s_dying.begin(); it != s_dying.end();)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        Dying& dying = it->second;
        if (!pActor || !pActor->GetNiNode() || cNow > dying.Until || dying.Tries >= 5)
        {
            it = s_dying.erase(it);
            continue;
        }
        const auto cHips = pActor->IsDead() ? BoneOf(pActor, "NPC Pelvis [Pelv]") : std::nullopt;
        const auto cHead = cHips ? BoneOf(pActor, "NPC Head [Head]") : std::nullopt;
        if (!cHead || cHead->z - cHips->z < 30.f || cHips->z - pActor->position.z < 40.f)
            dying.StandsSince = {};
        else if (dying.StandsSince == Clock::time_point{})
            dying.StandsSince = cNow;
        else if (cNow - dying.StandsSince > 400ms)
        {
            ++dying.Tries;
            dying.StandsSince = cNow + 600ms; // time to fall
            Collapse(pActor);
        }
        ++it;
    }
}

// The first moment the game gets them up they are let go limp once more, until their time is over
static void WatchStays() noexcept
{
    const auto cNow = Clock::now();
    for (auto it = s_stays.begin(); it != s_stays.end();)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        Stay& stay = it->second;
        if (!pActor || !pActor->GetNiNode() || pActor->IsDead() || cNow - stay.Fell > 20s)
        {
            it = s_stays.erase(it);
            continue;
        }
        ++it;
        if (IsHeld_(pActor) || BrawlService::Pinned() == pActor->formID)
            stay.Until = {};
        if (!IsGettingUp(pActor))
            continue;
        if (cNow < stay.Until && CanFall(pActor) && pActor->currentProcess)
        {
            if (cNow < stay.Again)
                continue;
            stay.Again = cNow + 200ms;
            pActor->currentProcess->KnockExplosion(pActor, &pActor->position, 0.f);
            spdlog::info("Martial arts: {:X} stays down, {} ms after the fall", pActor->formID, std::chrono::duration_cast<std::chrono::milliseconds>(cNow - stay.Fell).count());
            continue;
        }
        if (stay.Rose == Clock::time_point{})
            spdlog::info("Martial arts: {:X} gets up, {} ms after the fall", pActor->formID, std::chrono::duration_cast<std::chrono::milliseconds>(cNow - stay.Fell).count());
        stay.Rose = cNow;
    }
}

static std::atomic<uint32_t> s_struckBare{0};
static std::atomic<int64_t> s_struckBareAt{0};

bool BrawlService::HasJustStruck(uint32_t aFormId) noexcept
{
    return s_struckBare == aFormId && Clock::now().time_since_epoch().count() - s_struckBareAt < std::chrono::duration_cast<Clock::duration>(1s).count();
}

float BrawlService::Harm(Actor* apVictim, uint8_t aMove, float aFactor, bool aIsLeft) noexcept
{
    s_struckWith = aMove;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    // Only a stab is a blow of the blade, and never less than a fist would do there and half as much again. A kick is worth the same
    // with anything in hand, so that a better sword makes no better kick
    const bool cIsArmed = s_blades && !s_legs;
    const float cFist = (cIsArmed ? 1.f : kBareHands) * std::max(10.f + 0.9f * static_cast<float>(pPlayer->GetLevel()), pPlayer->GetActorValue(ActorValueInfo::kUnarmedDamage));
    float power = PowerOf(pPlayer) * kBareHands, worth = 0.f;
    if (s_legs || s_blades)
    {
        const bool cIsStab = !s_legs && (IsPound(aMove) || aMove == BrawlMove::kPounce || aMove == BrawlMove::kBehead);
        const Blades cBlades = s_legs ? Blades{} : BladesOf(pPlayer);
        aIsLeft = cBlades.IsLeft && ((cIsStab && aIsLeft) || !cBlades.IsRight);
        power = cIsStab ? 1.6f / kBrawlMoves[aMove].Damage : cIsArmed ? 1.f : 0.f; // with claws or daggers the weapon's own blow, more with a better one
        worth = kBrawlMoves[aMove].Damage * aFactor * cFist * (cIsStab ? 1.5f : 1.f);
    }
    worth = std::max(worth, std::exchange(s_atLeast, 0.f));
    const float cFactor = kBrawlMoves[aMove].Damage * aFactor * power;
    if (aMove != BrawlMove::kChoke) // that one is heard as long as it lasts, see WatchGrips
        HearBlow(apVictim, aMove, m_running ? static_cast<uint8_t>(std::max(0, m_running->Blow - 1)) : 0);
    if (IsRemotePlayer(apVictim)) // their own game does it
    {
        Send(RequestBrawl::kStrike, aMove, apVictim, static_cast<uint32_t>((worth > 0.f ? worth : kBrawlMoves[aMove].Damage * aFactor * cFist) * 100.f));
        return 0.f;
    }
    using THit = void(Actor*, Actor*, void*, bool);
    POINTER_SKYRIMSE(THit, s_hit, 38627);
    const float cBefore = apVictim->GetActorValue(ActorValueInfo::kHealth);
    s_blow = {apVictim, cFactor, worth};
    const Grip* pLies = m_pin.Target == apVictim->formID ? OwnGrip() : nullptr;
    const bool cLeavesCut = cIsArmed && IsPound(aMove) && pLies && pLies->How == kOnBack && pLies->IsPlaying && (s_claws || BladesOf(pPlayer).IsRight);
    if (IsLeap(aMove) || cLeavesCut)
        s_blow.Most = std::max(1.f, cBefore * 0.48f);
    if (s_legs || !s_blades || !IsPound(aMove)) // no stab
    {
        s_struckBareAt = Clock::now().time_since_epoch().count();
        s_struckBare = apVictim->formID;
    }
    // The game ignores blows while a fall still waits (5). Whoever is kept down under us is in that state again and again
    const bool cWaits = (m_pin.Target == apVictim->formID || IsDrop(aMove) || aMove == BrawlMove::kStomp) && apVictim->actorState.GetKnockState() == 5;
    if (cWaits)
        apVictim->actorState.SetKnockState(7);
    s_hit.Get()(pPlayer, apVictim, nullptr, aIsLeft);
    if (cWaits && !apVictim->IsDead() && apVictim->actorState.GetKnockState() == 7)
        apVictim->actorState.SetKnockState(5);
    else if (cWaits && apVictim->IsDead())
        Collapse(apVictim);
    else if (IsPound(aMove) && m_pin.Target == apVictim->formID && cBefore > 0.f && apVictim->GetActorValue(ActorValueInfo::kHealth) <= 0.f)
        Collapse(apVictim); // limp with the last punch: until the game calls them dead they would get up
    const float cWas = s_blow.Was, cIs = s_blow.Is;
    s_blow = {};
    const float cTaken = std::max(0.f, cBefore - std::max(0.f, apVictim->GetActorValue(ActorValueInfo::kHealth)));
    spdlog::info("Martial arts: {} takes {:.0f} from {:X}{} (the game's {:.1f} made {:.1f}, worth {:.0f})", kBrawlMoves[aMove].cpEvent + 5, cTaken, apVictim->formID, apVictim->IsDead() ? ", dead" : "", cWas, cIs, worth);
    return cTaken;
}

static void Apply(Actor* apVictim, const Actor* apBy, uint8_t aEffect) noexcept
{
    if (aEffect >= BrawlMove::kDown)
        s_dying[apVictim->formID] = {Clock::now() + 45s, {}, 0};
    if (!apVictim->GetNiNode() || apVictim->IsDead())
        return;
    const bool cFalls = aEffect >= BrawlMove::kDown;
    if (aEffect == BrawlMove::kPinned && apVictim->actorState.GetKnockState() != 6 && apVictim->actorState.IsKnockedDown())
        return; // lies still
    if (!cFalls || !CanFall(apVictim))
    {
        if (aEffect == BrawlMove::kBreakGuard || aEffect == BrawlMove::kShove)
            Tell(apVictim, "blockStop");
        if (apVictim->actorState.IsKnockedDown())
            return;
        Stagger(apVictim, aEffect == BrawlMove::kFlinch ? 0.2f : aEffect == BrawlMove::kReel ? 0.65f : 0.95f);
        if (aEffect == BrawlMove::kShove && apBy)
        {
            const float cFar = std::max(1.f, Far(apVictim->position, apBy->position));
            Push(apVictim, (apVictim->position.x - apBy->position.x) / cFar * 110.f, (apVictim->position.y - apBy->position.y) / cFar * 110.f, 0.35f);
        }
        return;
    }
    // They fall out of the very pose they are in. No movement of ours may wait in them for when they get up, so that ends once they lie
    World::Get().ctx().at<BrawlService>().StandLater(apVictim, 700ms);
    NiPoint3 from = apVictim->position;
    float force = 0.f;
    if (apBy && aEffect == BrawlMove::kDown)
    {
        from = FelledFrom(apBy, apVictim, s_struckWith);
        force = s_struckWith == BrawlMove::kSweep ? 3.f : 4.f;
    }
    else if (apBy && aEffect == BrawlMove::kLaunch)
    {
        from = apBy->position; // back, and a little up
        from.z -= 45.f;
        force = 4.5f;
    }
    else if (apBy && IsHurled(aEffect))
    {
        if (!HasLanded(apVictim))
        {
            from = HurledFrom(apBy, aEffect);
            force = aEffect == BrawlMove::kHurled ? 5.f : 5.5f;
        }
    }
    if (aEffect == BrawlMove::kDropped && apVictim->actorState.IsKnockedDown()) // lies already. A new fall is only taken from whoever stands
    {
        apVictim->actorState.SetKnockState(0);
        from.z -= 40.f;
        force = 1.2f;
    }
    else if (aEffect == BrawlMove::kDropped && apBy && s_isJumpedFromBehind) // onto the face: the push comes from behind, at the shoulders
    {
        from = apBy->position;
        from.z += 95.f;
        force = 2.6f;
    }
    apVictim->currentProcess->KnockExplosion(apVictim, &from, force);
    if (aEffect != BrawlMove::kPinned)
    {
        const auto cNow = Clock::now();
        s_stays[apVictim->formID] = {cNow, cNow + (IsHurled(aEffect) || aEffect == BrawlMove::kDropped ? kStaysThrown : kStaysKicked), cNow, {}};
        World::Get().ctx().at<BrawlService>().HearFall(apVictim);
    }
}

void BrawlService::Affect(Actor* apVictim, uint8_t aEffect) noexcept
{
    if (aEffect == BrawlMove::kNothing || IsRemotePlayer(apVictim))
        return;
    Apply(apVictim, PlayerCharacter::Get(), aEffect);
    Send(RequestBrawl::kEffect, 0, apVictim, aEffect);
}

// Every blow costs them some of their balance. Whoever has none left goes down with the next good one, and can be grabbed
uint8_t BrawlService::Unbalance(Actor* apVictim, uint8_t aMove, uint8_t aEffect, bool aIsSure) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    Balance& balance = m_balance[apVictim->formID];
    const float cRested = std::chrono::duration<float>(cNow - balance.At).count() - 1.5f;
    if (cRested > 0.f)
        balance.Left = std::min(1.f, balance.Left + 0.12f * cRested);
    balance.At = cNow;
    const bool cGuards = IsVariable(apVictim, "IsBlocking"), cWasBroken = cNow < balance.BrokenUntil;
    const float cStrong = std::clamp(static_cast<float>(apVictim->GetLevel()) / static_cast<float>(pPlayer->GetLevel() + 5), 0.5f, 2.5f);
    balance.Left -= std::max(0.3f, kBrawlMoves[aMove].Damage) * 0.17f / cStrong * (cGuards ? 0.4f : 1.f);
    const bool cBreaks = balance.Left <= 0.f;
    if (cBreaks)
    {
        balance.Left = 1.f;
        balance.BrokenUntil = cNow + 3500ms;
        spdlog::info("Martial arts: {:X} is out of balance", apVictim->formID);
    }
    if (cGuards && aMove == BrawlMove::kFront) // the foot against the shield: it opens, and they go back
        return BrawlMove::kShove;
    if (cGuards && aEffect != BrawlMove::kBreakGuard)
        return BrawlMove::kNothing;
    if (aEffect == BrawlMove::kFlinch || aEffect == BrawlMove::kNothing)
        return cBreaks ? BrawlMove::kReel : aEffect;
    if (aIsSure)
        return aEffect == BrawlMove::kShove ? BrawlMove::kLaunch : aEffect == BrawlMove::kReel ? BrawlMove::kDown : aEffect;
    if (aEffect == BrawlMove::kDown || aEffect == BrawlMove::kLaunch)
    {
        const float cChance = std::clamp(0.45f / cStrong + (1.f - balance.Left) * 0.6f, 0.1f, 0.95f);
        if (!cBreaks && !cWasBroken && std::uniform_real_distribution<float>(0.f, 1.f)(m_random) > cChance)
            return BrawlMove::kReel;
    }
    else if ((cBreaks || cWasBroken) && aEffect == BrawlMove::kReel)
        return BrawlMove::kDown;
    return aEffect;
}

// A fist or a foot is there
void BrawlService::Strike(uint8_t aBlow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const Running cRunning = *m_running;
    const BrawlMove& cMove = kBrawlMoves[cRunning.Move];
    if (m_pin.Target || OwnGrip())
        return StrikeHeld(aBlow);
    if ((cMove.Does == BrawlMove::kDropped || IsHurled(cMove.Does)) && !IsLeap(cRunning.Move)) // out of a hold that is over
        return;
    if (cRunning.Move == BrawlMove::kGrab)
        return TryGrab();
    const bool cIsStomp = cRunning.Move == BrawlMove::kStomp || IsDrop(cRunning.Move), cIsWide = cMove.Most > 1;
    std::vector<std::pair<float, Actor*>> found;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            const bool cIsOnto = cRunning.IsOnto && apActor->formID == cRunning.Whom, cLies = IsDown(apActor) && !cIsOnto; // half up is up
            const bool cIsDroppedOn = IsDrop(cRunning.Move) && apActor->formID == cRunning.Whom; // even while they get up
            if (cLies != cIsStomp && !(cLies && cRunning.Move == BrawlMove::kHeel) && !cIsDroppedOn)
                return;
            const NiPoint3 cAt = cLies || cIsDroppedOn ? BoneOf(apActor, "NPC Spine1 [Spn1]").value_or(apActor->position) : apActor->position;
            if (cIsDroppedOn)
            {
                const float cOff = Far(pPlayer->position, cAt) - 15.f;
                if (cOff <= cMove.Reach && std::abs(cAt.z - pPlayer->position.z) < 130.f)
                    found.emplace_back(cOff, apActor);
                else
                    spdlog::info("Martial arts: the elbow met nobody, they are {:.0f} off and {:.0f} higher, lie {}", cOff, cAt.z - pPlayer->position.z, cLies);
                return;
            }
            const float cFar = Far(pPlayer->position, cAt) - (cLies ? 15.f : Width(apActor)), cUp = apActor->position.z - pPlayer->position.z, cBeside = std::abs(Beside(pPlayer, cAt));
            if (cUp > 130.f || cUp < -90.f - (cLies ? 60.f : Height(apActor)) || cFar > cMove.Reach)
                return;
            const bool cIsEnemy = IsEnemy(apActor, pPlayer);
            if (IsDrop(cRunning.Move)) // only whoever it was meant for
            {
                if (apActor->formID == cRunning.Whom)
                    found.emplace_back(cFar, apActor);
                return;
            }
            // Whoever a leap out of a dash was meant for is met also when the dash carried this player past them
            const bool cIsMeant = IsLeap(cRunning.Move) && apActor->formID == cRunning.Whom;
            if (cBeside > (cIsWide && cIsEnemy ? kWideCone : kFrontCone) && cFar > 20.f && !cIsMeant)
                return;
            found.emplace_back(cIsMeant ? -100.f : cFar + cBeside * 60.f + (cIsEnemy ? 0.f : 200.f), apActor);
        });
    std::sort(found.begin(), found.end(), [](const auto& acOne, const auto& acOther) { return acOne.first < acOther.first; });
    for (size_t i = 0; i < found.size() && i < cMove.Most; ++i)
    {
        Actor* pVictim = found[i].second;
        if (i && !IsEnemy(pVictim, pPlayer)) // bystanders are only met by what was aimed at them
            continue;
        const bool cIsOnto = cRunning.IsOnto && pVictim->formID == cRunning.Whom, cWasDown = pVictim->actorState.IsKnockedDown() && !cIsOnto;
        const float cTook = Harm(pVictim, cRunning.Move, cRunning.Factor * (i ? 0.7f : 1.f), cMove.IsLeft);
        if (IsLeap(cRunning.Move) && !i && IsRemotePlayer(pVictim)) // they fall in their own game first
            m_follow = {pVictim->formID, Clock::now() + 900ms};
        if (IsDrop(cRunning.Move) && !pVictim->IsDead() && CanFall(pVictim)) // all of the weight: they bounce, and lie there once more
            Affect(pVictim, BrawlMove::kDropped);
        if (pVictim->IsDead() || IsRemotePlayer(pVictim) || cWasDown)
            continue;
        uint8_t cEffect = aBlow + 1 == cMove.Blows ? static_cast<uint8_t>(cMove.Does) : static_cast<uint8_t>(BrawlMove::kFlinch);
        if (cRunning.Move == BrawlMove::kSpin && m_next && !cRunning.IsSure) // the next kick is already on its way: they stay up for it
            cEffect = BrawlMove::kReel;
        s_isJumpedFromBehind = IsLeap(cRunning.Move) && !i && std::abs(Beside(pVictim, pPlayer->position)) > 1.75f;
        if (IsLeap(cRunning.Move) && !i && m_running && CanFall(pVictim) && CanBeHeld(pVictim) && !IsHeld(pVictim))
        {
            const uint8_t cHow = s_isJumpedFromBehind ? kOnFront : kOnBack;
            s_isJumpedFromBehind = false;
            m_running.reset();
            StartPin(pVictim);
            if (!m_pin.Target)
                return;
            m_pin.IsStabbed = cRunning.Move == BrawlMove::kPounce;
            m_pin.Took = m_pin.IsStabbed ? cTook : 0.f;
            if (cIsOnto && HeadOver(pVictim) < kRisingHead) // went down again in the meantime: onto a body that lies there
                return;
            Fell(pPlayer, pVictim, cHow);
            Send(RequestBrawl::kGrab, BrawlMove::kPounce, pVictim, cHow);
            return;
        }
        Affect(pVictim, Unbalance(pVictim, cRunning.Move, cEffect, cRunning.IsSure));
        s_isJumpedFromBehind = false;
        if (IsLeap(cRunning.Move) && !i && CanFall(pVictim) && CanBeHeld(pVictim) && m_running)
        {
            m_running.reset();
            StartPin(pVictim); // down with them
            m_pin.IsStabbed = m_pin.Target && cRunning.Move == BrawlMove::kPounce;
            return;
        }
    }
}

// What is done to somebody who can't get away
// The harder the blow that kills, the further the game throws the dead: what health there is goes first, the blow only takes the last of it
static float LastBlow(Actor* apTarget) noexcept
{
    const float cHealth = apTarget->GetActorValue(ActorValueInfo::kHealth);
    if (IsRemotePlayer(apTarget))
        return std::max(1.f, std::min(apTarget->GetActorPermanentValue(ActorValueInfo::kHealth) / 3.f, cHealth - 10.f));
    if (cHealth > 1.f)
        apTarget->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 1.f);
    return 30.f;
}

void BrawlService::StrikeHeld(uint8_t aBlow) noexcept
{
    const Running cRunning = *m_running;
    const BrawlMove& cMove = kBrawlMoves[cRunning.Move];
    const Grip* pGrip = OwnGrip();
    Actor* pTarget = Cast<Actor>(TESForm::GetById(m_pin.Target ? m_pin.Target : pGrip->Target));
    if (!pTarget || !pTarget->GetNiNode())
        return;
    if (m_pin.Target)
    {
        m_pin.LastPunch = Clock::now();
        m_pin.IsStabbed = m_pin.IsStabbed || (s_blades && !s_legs);
        const bool cIsBlade = s_blades && !s_legs && !IsRemotePlayer(pTarget) && !pTarget->IsDead();
        if (cRunning.Move == BrawlMove::kBehead)
            s_atLeast = LastBlow(pTarget);
        if (cIsBlade)
            GoreService::Behead(pTarget->formID); // if they die of it
        m_pin.Took = std::max(m_pin.Took, Harm(pTarget, cRunning.Move, cRunning.Factor, cMove.IsLeft));
        return;
    }
    // The first one hurts, with the last one they are let go: until then they are seen to be hit and to fall back
    const bool cEnds = (IsHurled(cMove.Does) || cMove.Does == BrawlMove::kDropped) && aBlow + 1 >= cMove.Blows;
    if (cRunning.Move == BrawlMove::kSnap)
        s_atLeast = LastBlow(pTarget);
    if (cEnds)
        EndOwnGrip(true);
    if (!aBlow || cMove.Does != BrawlMove::kDropped)
        Harm(pTarget, cRunning.Move, cRunning.Factor, false);
    if (cEnds && IsRemotePlayer(pTarget))
        s_fresh = {pTarget->formID, Clock::now() + kFreshFor};
    if (cEnds && !pTarget->IsDead())
        Affect(pTarget, cMove.Does);
    if (cEnds && IsHurled(cMove.Does) && !s_landing.IsDrawn)
        s_thrown = {pTarget->formID, Clock::now() + 80ms, Clock::now() + 1000ms, {}};
}

void BrawlService::TryGrab() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const BrawlMove& cMove = kBrawlMoves[BrawlMove::kGrab];
    // Everybody the size of a person, whoever they are (30/12/2026: a guard couldn't be grabbed). An enemy first
    Actor* pTarget = nullptr;
    const char* cpWhy = nullptr;
    float best = 10000.f, bestNot = 10000.f;
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == pPlayer || !pActor->GetNiNode() || pActor->IsDead() || pActor->IsDisabled() || Far(pPlayer->position, pActor->position) > 500.f || IsDown(pActor))
            continue;
        const float cFar = Far(pPlayer->position, pActor->position) - Width(pActor);
        if (cFar >= cMove.Reach || std::abs(Beside(pPlayer, pActor->position)) > kFrontCone || std::abs(pActor->position.z - pPlayer->position.z) > 70.f)
            continue;
        if (const char* const cpNot = WhyNot(pPlayer, pActor))
        {
            if (cFar < bestNot)
                bestNot = cFar, cpWhy = cpNot;
            continue;
        }
        const float cHow = cFar + (IsEnemy(pActor, pPlayer) ? 0.f : 80.f);
        if (cHow < best)
            best = cHow, pTarget = pActor;
    }
    const auto cNow = Clock::now();
    static Clock::time_point s_nextWord{};
    const auto cSay = [&](const char* acpWhat)
    {
        if (cNow < s_nextWord)
            return;
        s_nextWord = cNow + 1500ms;
        Utils::ShowHudMessage(acpWhat);
    };
    if (!pTarget)
    {
        if (cpWhy)
        {
            spdlog::info("Martial arts: no grip, {}", cpWhy);
            cSay(cpWhy);
        }
        return;
    }
    const bool cWasEnemy = IsEnemy(pTarget, pPlayer);
    if (!IsRemotePlayer(pTarget))
    {
        std::erase_if(s_quarrels, [&](const auto& acOne) { return cNow > acOne.second; });
        s_quarrels[pTarget->formID] = cNow + 15s;
        if (!cWasEnemy) // hands on somebody are an attack like a first punch: they defend themselves, guards and witnesses see it
        {
            using THit = void(Actor*, Actor*, void*, bool);
            POINTER_SKYRIMSE(THit, s_hit, 38627);
            s_blow = {pTarget, 0.05f, 0.f};
            s_hit.Get()(pPlayer, pTarget, nullptr, false);
            s_blow = {};
            spdlog::info("Martial arts: {:X} was no enemy until now", pTarget->formID);
            if (pTarget->IsDead())
                return;
        }
    }
    const bool cIsBehind = std::abs(Wrap(pTarget->rotation.z - pPlayer->rotation.z)) < kPi / 3.f;
    Balance& balance = m_balance[pTarget->formID];
    const float cStrong = std::clamp(static_cast<float>(pTarget->GetLevel()) / static_cast<float>(pPlayer->GetLevel() + 5), 0.5f, 2.5f);
    const float cChance = 1.f - 0.2f * (cStrong - 0.5f) + (1.f - balance.Left) * 0.6f;
    const bool cIsSure = cIsBehind || cNow < balance.BrokenUntil || !cWasEnemy || IsRemotePlayer(pTarget) || IsVariable(pTarget, "IsStaggering") || TrainingPartner::IsOne(pTarget);
    if (!cIsSure && std::uniform_real_distribution<float>(0.f, 1.f)(m_random) > cChance)
    {
        spdlog::info("Martial arts: {:X} slips out of the grip", pTarget->formID);
        cSay("They slip out of your grip!");
        Affect(pTarget, BrawlMove::kFlinch);
        return;
    }
    if (!Tell(pTarget, kBrawlMoves[cIsBehind ? BrawlMove::kChoked : BrawlMove::kHeld].cpEvent)) // no human body
    {
        Affect(pTarget, BrawlMove::kReel);
        return;
    }
    TakeHold(pPlayer, pTarget, cIsBehind ? kBehind : kInFront);
    m_nextSqueeze = cNow + kSqueeze;
    m_kneeNext = true;
    Send(RequestBrawl::kGrab, BrawlMove::kGrab, pTarget, cIsBehind);
    if (const Press cAfter = std::exchange(m_after, kPressMax); cAfter < kPressMax && !m_next)
        m_next = {cIsBehind ? kGrip : cAfter, cNow};
}

void BrawlService::TakeHold(Actor* apBy, Actor* apTarget, uint8_t aHow) noexcept
{
    const bool cIsBehind = aHow == kBehind, cLies = aHow >= kOnBack;
    if (apBy == PlayerCharacter::Get())
        s_wasHit = false;
    for (size_t i = m_grips.size(); i-- > 0;)
    {
        if (m_grips[i].By == apBy->formID || m_grips[i].Target == apTarget->formID)
            LetGo(i);
    }
    if (!apTarget->GetExtension()->IsRemote())
    {
        Tell(apTarget, "attackStop");
        Tell(apTarget, "moveStop");
        if (apTarget != PlayerCharacter::Get())
            KeepStill(apTarget, true);
        else if (IsFirstPerson())
        {
            PlayerCamera::Get()->ForceThirdPerson();
            m_wasFirstPerson = true;
        }
    }
    if (apTarget == PlayerCharacter::Get())
    {
        m_running.reset();
        Utils::ShowHudMessage("Grabbed! Hit the attack buttons to break free!");
    }
    const float cApart = std::max(30.f, Far(apBy->position, apTarget->position));
    m_grips.push_back({apBy->formID, apTarget->formID, cIsBehind, Clock::now(), 0.f, apTarget->rotation.z, cLies ? 0.f : std::clamp((apTarget->position.z - apBy->position.z) / cApart, -0.5f, 0.5f), Clock::now() + 700ms, aHow});
    Hear(apTarget, kCloth);
    if (!cLies)
        Hear(apTarget, kFlesh, 0.35f);
    {
        std::scoped_lock _(s_lock);
        s_held.push_back(apTarget->formID);
    }
    if (!cLies) // see WatchLying
        Play(apTarget, cIsBehind ? BrawlMove::kChoked : BrawlMove::kHeld, true);
    spdlog::info("Martial arts: {:X} holds {:X}{}", apBy->formID, apTarget->formID, cIsBehind ? " from behind" : aHow == kOnBack ? " down, on their back" : cLies ? " down, on their front" : "");
}

// How much of the way whoever is leapt onto has fallen, as it is drawn (tools/brawl9.py): 60 units, there after half a second
constexpr float kFellFar = 60.f, kFellFor = 0.5f;
float FellPart(float aFor) noexcept
{
    constexpr float cAt[]{0.f, 0.06f, 0.12f, 0.18f, 0.24f, 0.30f, 0.36f, 0.42f, 0.50f}, cHow[]{0.f, 0.03f, 0.10f, 0.24f, 0.45f, 0.70f, 0.90f, 0.985f, 1.f};
    for (int i = 1; i < 9; ++i)
        if (aFor < cAt[i])
            return cHow[i - 1] + (cHow[i] - cHow[i - 1]) * std::max(0.f, aFor - cAt[i - 1]) / (cAt[i] - cAt[i - 1]);
    return 1.f;
}

// Whoever is leapt onto goes down under them in one movement of ours. No loose body, so nothing slides
void BrawlService::Fell(Actor* apBy, Actor* apTarget, uint8_t aHow) noexcept
{
    const float cX = apTarget->position.x - apBy->position.x, cY = apTarget->position.y - apBy->position.y, cFar = std::hypot(cX, cY);
    const float cWay = cFar > 12.f ? std::atan2(cX, cY) : apBy->rotation.z, cClimbs = cFar > 12.f ? std::clamp((apTarget->position.z - apBy->position.z) / cFar, -0.6f, 0.6f) : 0.f;
    TakeHold(apBy, apTarget, aHow);
    Grip& grip = m_grips.back();
    grip.IsPlaying = grip.IsFelled = true;
    grip.From = apTarget->position;
    grip.Way = cWay;
    grip.Climbs = cClimbs;
    if (apTarget->actorState.IsKnockedDown()) // half up already: out of the game's own getting up
    {
        Tell(apTarget, "GetUpExit");
        apTarget->actorState.SetKnockState(0);
    }
    grip.IsUnheard = !Play(apTarget, aHow == kOnFront ? BrawlMove::kFelledFront : BrawlMove::kFelledBack, false);
    spdlog::info("Martial arts: {:X} falls under them, climbs {:.2f}{}", apTarget->formID, cClimbs, grip.IsUnheard ? ", not yet" : "");
}

// An NPC somebody sits on. As long as the fall has them nothing of ours is heard: in the moment they would get up our animation takes
// over, and they lie there defending themselves. Whoever's body doesn't take it stays a fallen one, as it was before
bool BrawlService::WatchLying(size_t aGrip, Actor* apBy, Actor* apTarget) noexcept
{
    Grip& grip = m_grips[aGrip];
    const auto cNow = Clock::now();
    const bool cIsOwn = apBy == PlayerCharacter::Get();
    const float cFor = std::chrono::duration<float>(cNow - grip.Since).count();
    const auto cGiveUp = [&](const char* acpWhy)
    {
        spdlog::info("Martial arts: {:X} stays a fallen body, {}", apTarget->formID, acpWhy);
        LetGo(aGrip);
        if (!cIsOwn)
            return false;
        m_pin.IsLimp = true;
        Send(RequestBrawl::kLetGo);
        if (CanFall(apTarget))
            Affect(apTarget, BrawlMove::kDropped);
        return false;
    };
    if (grip.IsPlaying && grip.IsUnheard)
    {
        if (!Play(apTarget, grip.How == kOnFront ? BrawlMove::kFelledFront : BrawlMove::kFelledBack, false))
            return cFor > 0.4f ? cGiveUp("they don't hear the fall") : true;
        grip.IsUnheard = false;
        grip.Since = cNow;
        spdlog::info("Martial arts: {:X} falls after {:.0f} ms", apTarget->formID, cFor * 1000.f);
        return true;
    }
    if (grip.IsPlaying)
    {
        const auto cHead = BoneOf(apTarget, "NPC Head [Head]");
        return cFor > 0.5f && cHead && cHead->z - apBy->position.z > 75.f ? cGiveUp("the animation doesn't hold them down") : true;
    }
    if (grip.TriedAt == Clock::time_point{})
    {
        if (apTarget->actorState.IsKnockedDown() && !IsGettingUp(apTarget))
            return cFor > 4.f ? cGiveUp("they don't get up") : false;
        Tell(apTarget, "GetUpExit"); // out of the game's own getting up
        apTarget->actorState.SetKnockState(0);
        grip.TriedAt = cNow;
        return false;
    }
    if (cNow - grip.TriedAt < 20ms)
        return false;
    if (Play(apTarget, VictimNow(apTarget->formID, BrawlMove::kMount, grip.How), true))
    {
        spdlog::info("Martial arts: {:X} lies under them after {} ms", apTarget->formID, std::chrono::duration_cast<std::chrono::milliseconds>(cNow - grip.TriedAt).count());
        grip.IsPlaying = true;
        grip.Since = cNow;
        grip.Turn = apTarget->rotation.z;
        std::erase_if(m_outs, [&](const auto& acOne) { return acOne.first == apTarget->formID; });
        return true;
    }
    return cNow - grip.TriedAt > 400ms ? cGiveUp("the animation isn't heard") : false;
}

// Over one shoulder, and up again. The two are apart from now on
void BrawlService::Buck(size_t aGrip, uint8_t aMove) noexcept
{
    const Grip cGrip = m_grips[aGrip];
    Actor* pTarget = Cast<Actor>(TESForm::GetById(cGrip.Target));
    const uint8_t cMove = aMove != 0xFF ? aMove : cGrip.How == kOnFront ? BrawlMove::kBuckFront : BrawlMove::kBuckBack;
    if ((!cGrip.IsPlaying && aMove == 0xFF) || cGrip.IsBehind || !pTarget || IsRemotePlayer(pTarget) || !Play(pTarget, cMove, false)) // another player's body follows their own game
        return LetGo(aGrip);
    m_grips.erase(m_grips.begin() + aGrip);
    Hear(pTarget, kStruggles);
    s_bucking.push_back({cGrip.Target, Clock::now() + std::chrono::milliseconds(static_cast<int64_t>(EndOf(kBrawlMoves[cMove]) * 1000.f))});
}

// Both stay on their feet: whoever was held has their hands free first
void BrawlService::BreakOff(bool aIsHit) noexcept
{
    const Grip* pGrip = OwnGrip();
    if (!pGrip || pGrip->How >= kOnBack)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    spdlog::info("Martial arts: {:X} {}", pGrip->Target, aIsHit ? "gets free, somebody hit this player" : "shoves this player off");
    m_running.reset();
    m_next.reset();
    m_early.reset();
    Buck(static_cast<size_t>(pGrip - m_grips.data()), aIsHit ? BrawlMove::kFreed : BrawlMove::kPushOff);
    if (aIsHit)
        Tell(pPlayer, "staggerStop");
    if (!Begin(aIsHit ? BrawlMove::kJolted : BrawlMove::kPushedOff, false))
        Finish();
    Send(RequestBrawl::kLetGo); // after the movement, so that the others see what it was
}

// Whoever sat on them flies: ahead over the right shoulder, or back over the left one
void BrawlService::TossOff(Actor* apTarget) noexcept
{
    const Grip* pGrip = OwnGrip();
    const bool cIsHeld = pGrip != nullptr, cIsFront = pGrip ? pGrip->How == kOnFront : LiesOnFront(apTarget);
    spdlog::info("Martial arts: {:X} throws them off, {:.0f} percent health, on their {}{}", apTarget->formID, HealthOf(apTarget) * 100.f, cIsFront ? "front" : "back", pGrip && pGrip->IsPlaying ? "" : ", a fallen body");
    if (pGrip)
        Buck(static_cast<size_t>(pGrip - m_grips.data()));
    m_pin = {};
    m_running.reset();
    m_next.reset();
    m_balance[apTarget->formID] = {};
    Begin(cIsFront ? BrawlMove::kTossedFront : BrawlMove::kTossedBack, false);
    if (cIsHeld)
        Send(RequestBrawl::kLetGo); // after the movement, so that the others see who threw them
}

void BrawlService::LetGo(size_t aGrip) noexcept
{
    const Grip cGrip = m_grips[aGrip];
    m_grips.erase(m_grips.begin() + aGrip);
    std::erase(s_givenUp, cGrip.Target);
    {
        std::scoped_lock _(s_lock);
        std::erase(s_held, cGrip.Target);
    }
    std::erase_if(m_moving, [&](const Moving& acOne) { return acOne.Actor == cGrip.Target; });
    Actor* pTarget = Cast<Actor>(TESForm::GetById(cGrip.Target));
    if (!pTarget)
        return;
    pTarget->flags &= ~kNothingPushes;
    if (!pTarget->GetNiNode())
        return;
    if (!pTarget->GetExtension()->IsRemote() && pTarget != PlayerCharacter::Get())
        KeepStill(pTarget, false);
    // A moment for whatever throws them, else they would fall out of a stand. The dead go limp only after a third of a second
    const bool cDies = pTarget->IsDead() || pTarget->GetActorValue(ActorValueInfo::kHealth) <= 0.f; // the game calls them dead only some frames later
    StandLater(pTarget, cDies ? 1500ms : cGrip.How >= kOnBack && pTarget->GetExtension()->IsRemote() ? 450ms : 120ms);
}

void BrawlService::EndOwnGrip(bool aTell) noexcept
{
    const Grip* pGrip = OwnGrip();
    if (!pGrip)
        return;
    LetGo(static_cast<size_t>(pGrip - m_grips.data()));
    if (aTell)
        Send(RequestBrawl::kLetGo);
}

void BrawlService::StartPin(Actor* apTarget) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cIsOther = IsRemotePlayer(apTarget); // another player lies there only as long as their own game says
    if ((cIsOther ? !apTarget->actorState.IsKnockedDown() && !IsFresh(apTarget) : !CanFall(apTarget)) || !CanBeHeld(apTarget) || !IsReady(pPlayer))
        return;
    if (IsFirstPerson())
    {
        PlayerCamera::Get()->ForceThirdPerson();
        m_wasFirstPerson = true;
    }
    m_pin = {};
    std::erase(s_givenUp, apTarget->formID);
    m_pin.Target = apTarget->formID;
    m_pin.Since = m_pin.LastPunch = m_pin.DownAt = Clock::now();
    m_pin.From = pPlayer->position;
    m_pin.Looked = pPlayer->rotation.x;
    m_follow = {};
    m_running.reset();
    Play(pPlayer, BrawlMove::kMount, true);
    Hear(apTarget, kCloth);
    Send(RequestBrawl::kStart, BrawlMove::kMount);
    spdlog::info("Martial arts: on top of {:X}", apTarget->formID);
}

void BrawlService::EndPin() noexcept
{
    if (!m_pin.Target)
        return;
    Actor* pTarget = Cast<Actor>(TESForm::GetById(m_pin.Target));
    const bool cLies = OwnGrip() != nullptr;
    std::erase(s_givenUp, m_pin.Target);
    m_pin = {};
    m_running.reset();
    if (cLies && pTarget && CanFall(pTarget)) // two bodies in one place push each other apart: first this one is off them
    {
        const Grip* pGrip = OwnGrip();
        m_grips.erase(m_grips.begin() + (pGrip - m_grips.data()));
        s_lying.push_back({pTarget->formID, Clock::now() + 420ms});
        s_bucking.push_back({pTarget->formID, Clock::now() + 450ms});
    }
    else if (cLies)
    {
        EndOwnGrip(true);
    }
    Begin(BrawlMove::kRise, false);
}

void BrawlService::GiveUp(Actor* apTarget) noexcept
{
    s_givenUp.push_back(apTarget->formID);
    if (const Grip* pGrip = OwnGrip(); pGrip && pGrip->IsPlaying && !m_running)
        Play(apTarget, VictimNow(apTarget->formID, BrawlMove::kMount, pGrip->How), true);
    Hear(apTarget, kStruggles);
    Send(RequestBrawl::kStart, BrawlMove::kYieldBack);
    static std::string s_line;
    s_line = "They give up. " + ModKeys::NameOf(ModKeys::Code(ModKeys::kShackle)) + " binds their hands.";
    Utils::ShowHudMessage(s_line.c_str());
    spdlog::info("Martial arts: {:X} gives up, {:.0f} percent health{}", apTarget->formID, HealthOf(apTarget) * 100.f, m_pin.IsStabbed ? ", stabbed" : "");
}

uint32_t BrawlService::Pinned() noexcept
{
    return World::Get().ctx().at<BrawlService>().m_pin.Target;
}

bool BrawlService::GaveUp() noexcept
{
    const uint32_t cId = Pinned();
    Actor* pTarget = Cast<Actor>(TESForm::GetById(cId));
    return cId && pTarget && !pTarget->IsDead() && (IsRemotePlayer(pTarget) || HasGivenUp(cId));
}

void BrawlService::Refuse() noexcept
{
    BrawlService& me = World::Get().ctx().at<BrawlService>();
    Actor* pTarget = Cast<Actor>(TESForm::GetById(me.m_pin.Target));
    const auto cNow = Clock::now();
    if (!pTarget || pTarget->IsDead() || cNow < me.m_pin.NextNo)
        return;
    me.m_pin.NextNo = cNow + 900ms;
    if (const Grip* pGrip = me.OwnGrip(); pGrip && pGrip->IsPlaying && !me.m_running)
        me.Play(pTarget, VictimOf(BrawlMove::kPoundRight, pGrip->How), false);
    Hear(pTarget, kStruggles);
    Utils::ShowHudMessage(s_blades ? "They won't hold still. Stab them first." : "They won't hold still. Hit them until they give up.");
}

bool BrawlService::Tie() noexcept
{
    BrawlService& me = World::Get().ctx().at<BrawlService>();
    Actor* pTarget = Cast<Actor>(TESForm::GetById(me.m_pin.Target));
    if (!pTarget || pTarget->IsDead() || !GaveUp())
        return false;
    if (IsRemotePlayer(pTarget)) // their body follows their own game, and their server says whether they gave up
    {
        World::Get().GetDispatcher().trigger(BoundUnderEvent{pTarget->formID});
        return true;
    }
    if (me.m_running) // the last blow first
    {
        if (me.m_running->Move == BrawlMove::kTie || me.m_running->Blow < kBrawlMoves[me.m_running->Move].Blows)
            return false;
        me.m_running.reset();
    }
    me.m_next.reset();
    if (!me.Begin(BrawlMove::kTie, false))
        return false;
    me.m_sounds.push_back({pTarget->formID, Clock::now() + 450ms, kCloth});
    me.m_sounds.push_back({pTarget->formID, Clock::now() + 1250ms, kCloth});
    me.m_sounds.push_back({pTarget->formID, Clock::now() + 2100ms, kCloth});
    return true;
}

// Two of them, one behind the other: the hands of whoever stands or kneels in front
struct Binding
{
    uint32_t By, Whom;
    std::chrono::steady_clock::time_point Since;
    NiPoint3 From;          // where the one behind came from
    float Faced, Way, Were; // which way they looked, both look in the end, whoever is tied looked
    bool Kneels, IsTight, TurnsBoth;
};
std::vector<Binding> s_binds;
constexpr float kBindFar = 42.f, kBindLowFar = 38.f, kBindReach = 130.f, kBindTight = 2.2f; // tools/brawl10.py

bool BrawlService::BindUp(Actor* apBy, Actor* apWhom, bool aKneels) noexcept
{
    BrawlService& me = World::Get().ctx().at<BrawlService>();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cIsFree = [](Actor* apActor) { return apActor && apActor->GetNiNode() && !apActor->IsDead() && !apActor->actorState.IsKnockedDown() && !apActor->actorState.IsSwimming() && !apActor->actorState.IsInFurniture() && !IsActor("IsOnMount", apActor) && !IsInHands(apActor); };
    if (!cIsFree(apBy) || !cIsFree(apWhom) || apBy == apWhom || (apBy != pPlayer && apBy->GetExtension()->IsRemote()) || Height(apWhom) > kBig)
        return false;
    if (std::any_of(s_binds.begin(), s_binds.end(), [&](const Binding& acOne) { return acOne.By == apBy->formID || acOne.Whom == apWhom->formID || acOne.By == apWhom->formID; }))
        return false;
    const float cX = apWhom->position.x - apBy->position.x, cY = apWhom->position.y - apBy->position.y, cFar = std::hypot(cX, cY);
    if (cFar > kBindReach || std::abs(apWhom->position.z - apBy->position.z) > 50.f)
        return false;
    // Whoever this game moves is turned round by the arm, everybody else only from behind
    const bool cTurns = !apWhom->GetExtension()->IsRemote();
    const float cLine = cFar > 8.f ? std::atan2(cX, cY) : apBy->rotation.z;
    if (!cTurns && std::abs(Wrap(apWhom->rotation.z - cLine)) > 1.4f)
        return false;
    if (apBy == pPlayer)
    {
        if (me.m_running && me.m_running->Blow < kBrawlMoves[me.m_running->Move].Blows)
            return false;
        me.m_running.reset();
        me.m_next.reset();
        if (!me.Begin(aKneels ? BrawlMove::kBindLow : BrawlMove::kBind, false))
            return false;
    }
    else
    {
        if (!me.Play(apBy, aKneels ? BrawlMove::kBindLow : BrawlMove::kBind, false))
            return false;
        KeepStill(apBy, true);
        me.Send(RequestBrawl::kEffect, aKneels ? BrawlMove::kBindLow : BrawlMove::kBind, apBy, BrawlMove::kPlays);
    }
    if (!apWhom->GetExtension()->IsRemote())
    {
        Tell(apWhom, "attackStop");
        Tell(apWhom, "moveStop");
        if (apWhom != pPlayer)
            KeepStill(apWhom, true);
    }
    me.Play(apWhom, aKneels ? BrawlMove::kBoundLow : BrawlMove::kBound, false);
    me.Send(RequestBrawl::kEffect, aKneels ? BrawlMove::kBoundLow : BrawlMove::kBound, apWhom, BrawlMove::kPlays);
    const auto cNow = Clock::now();
    s_binds.push_back({apBy->formID, apWhom->formID, cNow, apBy->position, apBy->rotation.z, cTurns ? cLine : apWhom->rotation.z, apWhom->rotation.z, aKneels, false, cTurns});
    for (const int cAt : {380, 1250, 1650, 2030})
        me.m_sounds.push_back({apWhom->formID, cNow + std::chrono::milliseconds(cAt), kCloth});
    spdlog::info("Martial arts: {:X} binds {:X}, {:.0f} apart, turned {:.0f} degrees", apBy->formID, apWhom->formID, cFar, Wrap(cLine - apWhom->rotation.z) * 57.3f);
    return true;
}

void BrawlService::WatchBinds() noexcept
{
    const auto cNow = Clock::now();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    std::erase_if(m_moving, [&](const Moving& acOne) { return acOne.Actor == pPlayer->formID && (acOne.Move == BrawlMove::kBound || acOne.Move == BrawlMove::kBoundLow) && cNow >= acOne.Until; }); // tied in another game
    for (size_t i = s_binds.size(); i-- > 0;)
    {
        const Binding cOne = s_binds[i];
        Actor* pBy = Cast<Actor>(TESForm::GetById(cOne.By));
        Actor* pWhom = Cast<Actor>(TESForm::GetById(cOne.Whom));
        const float cFor = std::chrono::duration<float>(cNow - cOne.Since).count();
        const auto cIsLost = [](Actor* apActor) { return !apActor || !apActor->GetNiNode() || apActor->IsDead() || apActor->actorState.IsKnockedDown(); };
        const bool cIsBroken = cIsLost(pBy) || cIsLost(pWhom) || (pBy == pPlayer && !cOne.IsTight && (!m_running || (m_running->Move != BrawlMove::kBind && m_running->Move != BrawlMove::kBindLow)));
        const auto cFree = [&](Actor* apActor, bool aStands)
        {
            if (!apActor || !apActor->GetNiNode())
                return;
            apActor->flags &= ~kNothingPushes;
            if (apActor != pPlayer && !apActor->GetExtension()->IsRemote())
                KeepStill(apActor, false);
            if (aStands && !apActor->IsDead())
            {
                std::erase_if(m_moving, [&](const Moving& acMoving) { return acMoving.Actor == apActor->formID; });
                StandLater(apActor, 60ms);
            }
        };
        if (cIsBroken)
        {
            spdlog::info("Martial arts: {:X} doesn't get {:X} tied", cOne.By, cOne.Whom);
            s_binds.erase(s_binds.begin() + i);
            if (pBy != pPlayer)
                cFree(pBy, true);
            else
                pBy->flags &= ~kNothingPushes;
            if (!cOne.IsTight)
                cFree(pWhom, true);
            continue;
        }
        const float cHow = std::clamp(cFor / 0.36f, 0.f, 1.f), cPart = cHow * cHow * (3.f - 2.f * cHow);
        if (!cOne.IsTight)
        {
            pBy->flags |= kNothingPushes;
            pWhom->flags |= kNothingPushes;
            if (cOne.TurnsBoth)
                pWhom->SetRotation(0.f, 0.f, cOne.Were + Wrap(cOne.Way - cOne.Were) * cPart);
            const float cApart = (cOne.Kneels ? kBindLowFar : kBindFar) * 0.5f * (SizeOf(pBy) + SizeOf(pWhom));
            NiPoint3 to{};
            to.x = pWhom->position.x - std::sin(cOne.Way) * cApart;
            to.y = pWhom->position.y - std::cos(cOne.Way) * cApart;
            to.x = cOne.From.x + (to.x - cOne.From.x) * cPart;
            to.y = cOne.From.y + (to.y - cOne.From.y) * cPart;
            to.z = pBy->position.z; // on their own feet
            if (std::hypot(to.x - pBy->position.x, to.y - pBy->position.y) > 0.4f)
                pBy->ForcePosition(to);
            pBy->SetRotation(pBy->rotation.x, pBy->rotation.y, cOne.Faced + Wrap(cOne.Way - cOne.Faced) * cPart);
        }
        if (cFor >= kBindTight && !cOne.IsTight)
        {
            s_binds[i].IsTight = true;
            cFree(pWhom, true);
            spdlog::info("Martial arts: {:X} is tied by {:X}", cOne.Whom, cOne.By);
            World::Get().GetDispatcher().trigger(BoundUpEvent{cOne.By, cOne.Whom});
            continue; // whoever hears that may change the list
        }
        if (cFor >= kBrawlMoves[BrawlMove::kBind].Seconds - 0.05f)
        {
            s_binds.erase(s_binds.begin() + i);
            pBy->flags &= ~kNothingPushes;
            if (pBy != pPlayer)
                cFree(pBy, true);
        }
    }
}

// Players don't die as others do, the game brings them to their knees until they come back in a town
static bool IsDying(const PlayerCharacter* apPlayer) noexcept
{
    return apPlayer->actorState.IsBleedingOut() || apPlayer->GetActorValue(ActorValueInfo::kHealth) <= 0.f;
}

void BrawlService::WatchOwnDeath() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    static Clock::time_point s_since{}, s_again{};
    static bool s_isAsked = false;
    const auto cNow = Clock::now();
    if (!IsDying(pPlayer))
    {
        s_since = {};
        return;
    }
    if (s_since == Clock::time_point{})
    {
        s_since = s_again = cNow;
        s_isAsked = false;
        const bool cIsTheirs = IsHeld(pPlayer) || m_under.Until != Clock::time_point{};
        const bool cMoves = std::any_of(m_moving.begin(), m_moving.end(), [&](const Moving& acOne) { return acOne.Actor == pPlayer->formID; });
        spdlog::info("Martial arts: this player dies, bleeding out {}, knock state {}, held or sat on {}, in a move {}", pPlayer->actorState.IsBleedingOut(), pPlayer->actorState.GetKnockState(), cIsTheirs, cMoves);
        Actor* pUnder = m_pin.Target ? Cast<Actor>(TESForm::GetById(m_pin.Target)) : nullptr;
        m_pin = {};
        m_next.reset();
        m_early.reset();
        m_follow = {};
        if (OwnGrip())
        {
            EndOwnGrip(true);
            if (pUnder && CanFall(pUnder))
                Affect(pUnder, BrawlMove::kDropped);
        }
        if (cIsTheirs)
        {
            Send(RequestBrawl::kBreakFree, 0, nullptr, 1); // 1: nobody shoves them off
            for (size_t i = m_grips.size(); i-- > 0;)
                if (m_grips[i].Target == pPlayer->formID)
                    LetGo(i);
        }
        m_under = {};
        if (m_running)
        {
            m_running.reset();
            Finish();
        }
        else if (cMoves || cIsTheirs)
            Tell(pPlayer, kBrawlOut);
    }
    m_standsUntil = m_freeUntil = cNow + 3s;
    if (IsGettingUp(pPlayer) && pPlayer->currentProcess && cNow - s_again > 200ms) // killed on the ground: they don't get up from there
    {
        s_again = cNow;
        pPlayer->currentProcess->KnockExplosion(pPlayer, &pPlayer->position, 0.f);
    }
    if (!s_isAsked && cNow - s_since > 350ms && !pPlayer->actorState.IsKnockedDown())
    {
        s_isAsked = true;
        const bool cIsSeen = IsVariable(pPlayer, "IsBleedingOut");
        // Without a head nobody kneels: they fall, and the way back makes them whole first
        if (pPlayer->currentProcess && World::Get().ctx().at<GoreService>().IsHeadOff(pPlayer->formID))
            pPlayer->currentProcess->KnockExplosion(pPlayer, &pPlayer->position, 0.f);
        else if (!cIsSeen)
            Tell(pPlayer, "bleedOutStart");
        spdlog::info("Martial arts: this player is on their knees: {}, bleeding out {}", cIsSeen, pPlayer->actorState.IsBleedingOut());
    }
}

void BrawlService::WatchDrops() noexcept
{
    const auto cNow = Clock::now();
    for (size_t i = s_lying.size(); i-- > 0;)
    {
        if (cNow < s_lying[i].Until)
            continue;
        Actor* pActor = Cast<Actor>(TESForm::GetById(s_lying[i].Actor));
        s_lying.erase(s_lying.begin() + i);
        if (!OwnGrip())
            Send(RequestBrawl::kLetGo);
        if (!pActor || !pActor->GetNiNode() || std::any_of(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return acGrip.Target == pActor->formID; }))
            continue;
        std::erase_if(m_moving, [&](const Moving& acOne) { return acOne.Actor == pActor->formID; });
        pActor->flags &= ~kNothingPushes;
        if (CanFall(pActor))
            Affect(pActor, BrawlMove::kDropped);
        else
            StandLater(pActor, 120ms);
    }
}

// The view goes down with them, else all of it happens below the picture, and up again afterwards unless they looked elsewhere
float kLooksDown = 0.95f;
constexpr float kLooksFor = 0.45f; // at 0.48 the two on the ground were still under the lower edge of the picture
static struct { Clock::time_point Since{}; float From{}, To{}; } s_look;
static void Look(PlayerCharacter* apPlayer) noexcept
{
    const float cPart = std::chrono::duration<float>(Clock::now() - s_look.Since).count() / kLooksFor;
    if (cPart > 1.2f)
        return;
    const float cWay = std::clamp(cPart, 0.f, 1.f), cSoft = cWay * cWay * (3.f - 2.f * cWay);
    apPlayer->SetRotation(s_look.From + (s_look.To - s_look.From) * cSoft, apPlayer->rotation.y, apPlayer->rotation.z);
}

// The third-person view that a move borrows from somebody who plays in first person: far enough away that both are in the picture
static struct { float Zoom = 0.10f, Up = -10.f, Down = 0.24f, Low = -0.05f; } s_borrowed; // Low: how far while one sits on somebody
static float* ThirdView() noexcept // what the game's third-person state keeps: 0x74 how far away it should be, 0x78 is, 0x64 how far above the head
{
    auto* pCamera = PlayerCamera::Get();
    if (!pCamera || !pCamera->currentState || pCamera->currentState->id != TESCameraState::kThirdPerson)
        return nullptr;
    auto* pAt = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pCamera->currentState) + 0x5C);
    return pAt[6] > -0.5f && pAt[6] < 2.f && pAt[7] > -0.5f && pAt[7] < 2.f && std::abs(pAt[2]) < 200.f ? pAt : nullptr;
}

static void Borrow(PlayerCharacter* apPlayer, bool aIsOn, bool aIsPinned) noexcept
{
    static bool s_on = false;
    static float s_was[3]{}, s_x = 0.f;
    static bool s_known = false;
    if (aIsOn && !s_on)
    {
        s_known = false;
        s_x = apPlayer->rotation.x;
        if (!aIsPinned && s_x < s_borrowed.Down)
            s_look = {Clock::now(), s_x, s_borrowed.Down};
    }
    if (aIsOn)
    {
        if (float* pAt = ThirdView())
        {
            if (!s_known)
                s_known = true, s_was[0] = pAt[2], s_was[1] = pAt[6], s_was[2] = pAt[7];
            pAt[2] = s_borrowed.Up;
            pAt[6] = pAt[7] = aIsPinned ? s_borrowed.Low : s_borrowed.Zoom;
        }
    }
    else if (s_on)
    {
        if (float* pAt = ThirdView(); pAt && s_known)
            pAt[2] = s_was[0], pAt[6] = s_was[1], pAt[7] = s_was[2];
        if (std::abs(apPlayer->rotation.x - s_borrowed.Down) < 0.08f)
            s_look = {Clock::now(), apPlayer->rotation.x, s_x};
    }
    s_on = aIsOn;
}

// Somebody badly hurt goes down on one knee in the game's own way. Not while they are sat on
static bool KeepUnder(Actor* apTarget) noexcept // whether their animation has to begin again
{
    if (!apTarget || !apTarget->GetNiNode() || IsRemotePlayer(apTarget) || apTarget->IsDead() || !apTarget->actorState.IsBleedingOut() || apTarget->GetActorValue(ActorValueInfo::kHealth) <= 0.f)
        return false;
    apTarget->actorState.flags1 &= ~ActorState::kLifeState;
    static uint32_t s_who = 0;
    static Clock::time_point s_at{};
    if (s_who == apTarget->formID && Clock::now() - s_at < 1500ms)
        return false;
    s_who = apTarget->formID;
    s_at = Clock::now();
    spdlog::info("Martial arts: {:X} wanted to go down on a knee, stays under", apTarget->formID);
    return true;
}

// Knees beside their hips, facing their head. They stay down
void BrawlService::WatchPin() noexcept
{
    if (!m_pin.Target && m_follow.Actor)
    {
        Actor* pFollowed = Cast<Actor>(TESForm::GetById(m_follow.Actor));
        if (!pFollowed || !pFollowed->GetNiNode() || pFollowed->IsDead() || Clock::now() > m_follow.Until)
            m_follow = {};
        else if (pFollowed->actorState.IsKnockedDown() && !IsGettingUp(pFollowed))
            StartPin(pFollowed);
    }
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    static bool s_down = false;
    static float s_looked = 0.f;
    if (const bool cIsDown = m_pin.Target != 0; cIsDown != s_down)
    {
        s_down = cIsDown;
        if (cIsDown)
            s_looked = m_pin.Looked;
        if (cIsDown ? s_looked < kLooksDown : s_looked < kLooksDown && std::abs(pPlayer->rotation.x - kLooksDown) < 0.08f)
            s_look = {Clock::now(), pPlayer->rotation.x, cIsDown ? kLooksDown : s_looked};
    }
    if (pPlayer->GetNiNode())
        Look(pPlayer);
    if (!m_pin.Target)
        return;
    Actor* pTarget = Cast<Actor>(TESForm::GetById(m_pin.Target));
    const auto cNow = Clock::now();
    if (!pTarget || !pTarget->GetNiNode() || !IsReady(pPlayer))
    {
        m_pin = {};
        if (OwnGrip())
        {
            EndOwnGrip(true);
            if (pTarget && CanFall(pTarget))
                Affect(pTarget, BrawlMove::kDropped);
        }
        if (pPlayer->GetNiNode() && !pPlayer->actorState.IsKnockedDown())
            Finish();
        return;
    }
    if (const Grip* pLies = OwnGrip(); pLies && pLies->IsPlaying && KeepUnder(pTarget))
        Play(pTarget, VictimNow(pTarget->formID, BrawlMove::kMount, pLies->How), true);
    const bool cIsOther = IsRemotePlayer(pTarget);
    if (cIsOther && !pTarget->IsDead() && cNow >= m_pin.NextWord) // their own game keeps them down, and says when they are free
    {
        m_pin.NextWord = cNow + 300ms;
        Send(RequestBrawl::kEffect, 0, pTarget, BrawlMove::kPinned);
    }
    const bool cIsPunching = m_running.has_value();
    const float cFor = std::chrono::duration<float>(cNow - m_pin.Since).count();
    // They run into a tackle with the key still down: only a new step gets them up
    static Clock::time_point s_stoodIn{};
    if (!s_walks)
        s_stoodIn = m_pin.Since;
    if ((pTarget->IsDead() && !cIsPunching && cNow - m_pin.LastPunch > 550ms) || (cFor > 0.5f && s_walks && s_stoodIn == m_pin.Since && !cIsPunching) || cFor > (cIsOther ? kUnderFor + 1.f : HealthOf(pTarget) > kThrowsOff && !HasGivenUp(pTarget->formID) ? kPinsFor : kPinsWeak) || pTarget->actorState.IsBleedingOut())
        return EndPin();
    const bool cIsHeld = OwnGrip() != nullptr, cIsAnimated = cIsHeld && OwnGrip()->IsPlaying;
    // One spot from the landing until somebody gets up: nothing pushes them along the ground, and they don't turn round with the view
    static struct { uint32_t Target; Clock::time_point Since; NiPoint3 At; float Way; bool IsSet; } s_spot{};
    if (s_spot.Target != m_pin.Target || s_spot.Since != m_pin.Since)
        s_spot = {m_pin.Target, m_pin.Since};
    if (cIsAnimated)
    {
        const Grip& grip = *OwnGrip();
        if (grip.IsFelled) // after them, down onto the same spot
        {
            const float cFalls = std::chrono::duration<float>(cNow - grip.Since).count(), cGone = kFellFar * SizeOf(pTarget), cHow = FellPart(cFalls * 1.1f);
            NiPoint3 at{};
            at.x = m_pin.From.x + (grip.From.x + std::sin(grip.Way) * cGone - m_pin.From.x) * cHow;
            at.y = m_pin.From.y + (grip.From.y + std::cos(grip.Way) * cGone - m_pin.From.y) * cHow;
            at.z = m_pin.From.z + (grip.From.z + grip.Climbs * cGone - m_pin.From.z) * cHow;
            pPlayer->ForcePosition(at);
            pPlayer->SetRotation(pPlayer->rotation.x, pPlayer->rotation.y, pPlayer->rotation.z + Wrap(grip.Way - pPlayer->rotation.z) * std::clamp(cFalls / 0.2f, 0.f, 1.f));
            m_turnLeft = 0.f;
        }
        else
        {
            if (!s_spot.IsSet)
            {
                s_spot.At = pPlayer->position;
                s_spot.Way = pPlayer->rotation.z;
                s_spot.IsSet = true;
            }
            const float cOff = Far(pPlayer->position, s_spot.At), cTurned = Wrap(pPlayer->rotation.z - s_spot.Way);
            if (std::chrono::duration<float>(cNow - grip.Since).count() < 0.9f) // it settles onto the ground
                s_spot.At.z = pPlayer->position.z;
            if (cOff > 0.4f || std::abs(pPlayer->position.z - s_spot.At.z) > 1.5f)
                pPlayer->ForcePosition(s_spot.At);
            if (std::abs(cTurned) > 0.001f)
            {
                pPlayer->SetRotation(pPlayer->rotation.x, pPlayer->rotation.y, s_spot.Way);
                auto* pCamera = PlayerCamera::Get(); // the view still goes round them
                if (pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kThirdPerson && std::abs(cTurned) < 0.5f)
                {
                    float& turned = *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pCamera->currentState) + 0xD4);
                    if (std::isfinite(turned) && std::abs(turned) < 7.f)
                        turned = Wrap(turned + cTurned);
                }
            }
            if (cOff > 3.f)
                spdlog::info("Martial arts: pushed {:.1f} off the spot, put back", cOff);
        }
    }
    // 30/12/2026 22:28: "If I stab them, they'll let me bind their hands immediately. If I punch them enough, eventually"
    if (!cIsOther && !pTarget->IsDead() && !HasGivenUp(pTarget->formID) && cFor > 0.6f && (m_pin.IsStabbed || HealthOf(pTarget) <= kThrowsOff) && !m_running)
        GiveUp(pTarget);
    // 30/12/2026: over 40 % of their health they can throw one off, under it never. Not in the middle of a blow
    if (m_pin.NextTry == Clock::time_point{})
        m_pin.NextTry = m_pin.Since + kFirstTry;
    if (!cIsOther && !pTarget->IsDead() && !HasGivenUp(pTarget->formID) && cNow >= m_pin.NextTry && !(m_running && m_running->Blow < kBrawlMoves[m_running->Move].Blows) && (cIsAnimated || (m_pin.IsLimp && pTarget->actorState.IsKnockedDown()) || cFor > 5.f))
    {
        m_pin.NextTry = cNow + kNextTry;
        const float cHealth = HealthOf(pTarget), cChance = cHealth <= kThrowsOff ? 0.f : kLeastThrow + (kMostThrow - kLeastThrow) * std::clamp((cHealth - kThrowsOff) / (1.f - kThrowsOff), 0.f, 1.f);
        if (std::uniform_real_distribution<float>(0.f, 1.f)(m_random) < cChance)
            return TossOff(pTarget);
    }
    const auto cHips = BoneOf(pTarget, "NPC Pelvis [Pelv]"), cHead = BoneOf(pTarget, "NPC Head [Head]");
    if (!cHips || !cHead)
        return EndPin();
    // 5: their fall still waits. Whoever doesn't go down at all isn't sat on
    if (!cIsHeld && cFor > 0.45f && !pTarget->IsDead() && (!pTarget->actorState.IsKnockedDown() || pTarget->actorState.GetKnockState() == 5) && cHead->z - cHips->z > 35.f && cHips->z - pTarget->position.z > 45.f)
    {
        spdlog::info("Martial arts: {:X} doesn't fall", pTarget->formID);
        return EndPin();
    }
    NiPoint3 at = *cHips;
    if (Far(at, pPlayer->position) > 260.f && cFor > 0.4f) // flew away
        return EndPin();
    at.z = std::min(cHips->z, cHead->z) - 9.f;
    const float cWay = std::clamp(cFor / 0.24f, 0.f, 1.f), cSoft = cWay * cWay * (3.f - 2.f * cWay);
    NiPoint3 goal{};
    goal.x = m_pin.From.x + (at.x - m_pin.From.x) * cSoft;
    goal.y = m_pin.From.y + (at.y - m_pin.From.y) * cSoft;
    goal.z = m_pin.From.z + (at.z - m_pin.From.z) * cSoft;
    if (cWay >= 1.f) // the body under them still moves a little, they don't jump with it
    {
        goal.x = pPlayer->position.x + (at.x - pPlayer->position.x) * 0.25f;
        goal.y = pPlayer->position.y + (at.y - pPlayer->position.y) * 0.25f;
        goal.z = pPlayer->position.z + (at.z - pPlayer->position.z) * 0.25f;
    }
    // Once our animation has them they lie where this player sits, not the other way round
    if (!cIsAnimated && std::abs(goal.x - pPlayer->position.x) + std::abs(goal.y - pPlayer->position.y) + std::abs(goal.z - pPlayer->position.z) > 0.5f)
        pPlayer->ForcePosition(goal);
    if (!cIsAnimated && Far(*cHead, *cHips) > 12.f)
    {
        const float cTurn = Wrap(std::atan2(cHead->x - cHips->x, cHead->y - cHips->y) - pPlayer->rotation.z);
        if (std::abs(cTurn) > 0.03f)
            pPlayer->SetRotation(pPlayer->rotation.x, pPlayer->rotation.y, pPlayer->rotation.z + cTurn * (cWay < 1.f ? std::max(0.2f, cSoft) : 0.15f));
    }
    if (!pTarget->IsDead() && pTarget->currentProcess && cNow - m_pin.DownAt > 250ms && (!pTarget->actorState.IsKnockedDown() || pTarget->actorState.GetKnockState() == 6))
    {
        m_pin.DownAt = cNow;
        if (cIsHeld)
            return;
        if (!cIsOther && !m_pin.IsLimp && cFor > 0.3f && !IsHeld(pTarget))
        {
            const uint8_t cHow = LiesOnFront(pTarget) ? kOnFront : kOnBack;
            TakeHold(pPlayer, pTarget, cHow);
            Send(RequestBrawl::kGrab, BrawlMove::kMount, pTarget, cHow);
        }
        else if (cIsOther)
            pTarget->currentProcess->KnockExplosion(pTarget, &pTarget->position, 0.f);
        else
            Affect(pTarget, BrawlMove::kPinned);
    }
}

// Somebody sits on this player: they stay down until it lasted long enough, or they shook the other one off
void BrawlService::WatchUnder() noexcept
{
    if (!m_under.IsSatOn && m_under.Until != Clock::time_point{} && s_wantsUp > m_under.Since && Clock::now() - m_under.Since > kUpFrom)
    {
        spdlog::info("Martial arts: this player gets up early, {} ms after the fall", std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - m_under.Since).count());
        m_under = {}; // up as soon as the body lies still, in the others' games too
        Send(RequestBrawl::kStop, 0, nullptr, IsWrestling() ? 3 : 2);
    }
    static Clock::time_point s_lies{};
    if (const bool cIsDown = PlayerCharacter::Get()->actorState.IsKnockedDown(); cIsDown && s_lies == Clock::time_point{})
        s_lies = Clock::now();
    else if (!cIsDown && s_lies != Clock::time_point{})
    {
        spdlog::info("Martial arts: this player stands again after {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - s_lies).count());
        s_lies = {};
    }
    if (PlayerCharacter* pOwn = PlayerCharacter::Get(); s_wantsUp > s_felledAt && Clock::now() - s_felledAt > kUpFrom && Clock::now() - s_felledAt < 15s && !m_under.IsSatOn && !pOwn->IsDead() && !IsDying(pOwn) && !IsHeld(pOwn) &&
        pOwn->currentProcess && pOwn->currentProcess->middleProcess && pOwn->actorState.IsKnockedDown())
    {
        // how long the game still leaves them on the ground, seconds; function 39896 counts it down and gets them up at nought
        const uint32_t cKnock = pOwn->actorState.GetKnockState();
        if (float& left = *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pOwn->currentProcess->middleProcess) + 0x2B0); (cKnock == 1 || cKnock == 3) && left > 0.f)
            left = 0.f;
        if (static Clock::time_point s_told{}; s_told != s_felledAt)
        {
            s_told = s_felledAt;
            HitFeel::Rise(pOwn->formID); // the game takes five seconds and a half to stand up
            Send(RequestBrawl::kStop, 0, nullptr, IsWrestling() ? 3 : 2);
            spdlog::info("Martial arts: this player gets up now, knock state {}", cKnock);
        }
    }
    if (m_under.Until == Clock::time_point{})
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    if (cNow > m_under.Until || !pPlayer->GetNiNode() || pPlayer->IsDead() || !pPlayer->currentProcess)
    {
        if (m_under.IsSatOn)
            m_freeUntil = cNow + kNotAgain;
        m_under = {};
        return;
    }
    if (m_under.IsSatOn && (m_under.Shaken >= 1.f || std::chrono::duration<float>(cNow - m_under.Since).count() > kUnderFor))
    {
        spdlog::info("Martial arts: this player is free again");
        m_under = {};
        m_standsUntil = m_freeUntil = cNow + kNotAgain;
        Send(RequestBrawl::kBreakFree);
        return;
    }
    if (cNow - m_under.DownAt > 250ms && (!pPlayer->actorState.IsKnockedDown() || IsGettingUp(pPlayer)))
    {
        m_under.DownAt = cNow;
        pPlayer->currentProcess->KnockExplosion(pPlayer, &pPlayer->position, 0.f);
    }
}

void BrawlService::WatchGrips() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    for (size_t i = m_grips.size(); i-- > 0;)
    {
        const Grip cGrip = m_grips[i];
        Actor* pBy = Cast<Actor>(TESForm::GetById(cGrip.By));
        Actor* pTarget = Cast<Actor>(TESForm::GetById(cGrip.Target));
        const bool cIsOwn = pBy == pPlayer;
        const float cFor = std::chrono::duration<float>(cNow - cGrip.Since).count();
        // A slam that has begun goes on, whoever only holds, knees or chokes loses them
        if (cIsOwn && cGrip.How < kOnBack && s_wasHit.exchange(false) && cFor > 0.15f && !pPlayer->IsDead() && !pPlayer->actorState.IsKnockedDown() && (!m_running || m_running->Move == BrawlMove::kHoldKnee || m_running->Move == BrawlMove::kButt || m_running->Move == BrawlMove::kGroin))
        {
            BreakOff(true);
            continue;
        }
        const auto cIsLost = [](Actor* apActor) { return !apActor || !apActor->GetNiNode() || apActor->IsDead() || apActor->actorState.IsKnockedDown(); };
        const bool cLies = cGrip.How >= kOnBack;
        if (cIsOwn && cLies && cGrip.IsPlaying && m_pin.Target == cGrip.Target && KeepUnder(pTarget))
            Play(pTarget, VictimNow(pTarget->formID, BrawlMove::kMount, cGrip.How), true);
        const bool cIsGone = cLies ? !pTarget || !pTarget->GetNiNode() || pTarget->IsDead() || pTarget->actorState.IsBleedingOut() || (cGrip.IsPlaying && pTarget->actorState.IsKnockedDown()) || (cIsOwn && m_pin.Target != cGrip.Target) : cIsLost(pTarget);
        if (cIsLost(pBy) || cIsGone || cFor > (cLies ? 45.f : 10.f) || (cIsOwn && IsVariable(pPlayer, "IsStaggering")))
        {
            LetGo(i);
            if (cIsOwn && cLies)
            {
                Send(RequestBrawl::kLetGo);
                if (!cIsGone && CanFall(pTarget))
                    Affect(pTarget, BrawlMove::kDropped);
                continue;
            }
            if (cIsOwn)
            {
                Send(RequestBrawl::kLetGo);
                if (!cIsLost(pPlayer) && !m_running)
                    Finish();
            }
            continue;
        }
        if (cLies && (!WatchLying(i, pBy, pTarget) || !cGrip.IsPlaying))
            continue;
        if (cGrip.IsFelled)
        {
            pTarget->flags |= kNothingPushes;
            const float cGone = FellPart(cFor) * kFellFar * SizeOf(pTarget), cSin = std::sin(cGrip.Way), cCos = std::cos(cGrip.Way);
            NiPoint3 cSpot{};
            cSpot.x = cGrip.From.x + cSin * cGone;
            cSpot.y = cGrip.From.y + cCos * cGone;
            cSpot.z = cGrip.From.z + cGrip.Climbs * cGone;
            pTarget->ForcePosition(cSpot);
            const float cFaces = cGrip.Way + (cGrip.How == kOnFront ? 0.f : kPi), cTurns = std::clamp(cFor / 0.15f, 0.f, 1.f);
            pTarget->SetRotation(0.f, 0.f, cFaces - Wrap(cFaces - cGrip.Turn) * (1.f - cTurns));
            if (cFor >= kFellFor && cIsOwn) // whoever sits there keeps the spot from now on, see WatchPin
                m_grips[i].IsFelled = false;
            else if (!cIsOwn && cFor >= kFellFor + 0.1f && Far(pBy->position, cSpot) < 14.f)
                m_grips[i].IsFelled = false;
            continue;
        }
        // Where the animations are drawn for them to stand
        const float cApart = (cLies ? 0.f : cGrip.IsBehind ? kChokeFar : kGripFar) * 0.5f * (SizeOf(pBy) + SizeOf(pTarget));
        NiPoint3 cAt = Ahead(pBy, cApart);
        cAt.z += cGrip.Slope * cApart; // on their own feet, also on a slope
        if (cIsOwn && m_running && s_landing.Of == m_running->StartedAt && s_landing.IsDrawn) // and onto the ground where they come down
        {
            const float cFlown = std::clamp((std::chrono::duration<float>(cNow - s_landing.Of).count() - s_landing.From) / (s_landing.Until - s_landing.From), 0.f, 1.f);
            if (s_landing.Flies)
            {
                cAt.x = s_landing.Spot.x + std::sin(s_landing.Turn) * cApart;
                cAt.y = s_landing.Spot.y + std::cos(s_landing.Turn) * cApart;
                cAt.z = s_landing.Spot.z + cGrip.Slope * cApart;
            }
            cAt.z += (s_landing.Higher - cGrip.Slope * cApart) * cFlown * cFlown * (3.f - 2.f * cFlown);
        }
        pTarget->flags |= kNothingPushes;
        const float cStill = std::hypot(cAt.x - pTarget->position.x, cAt.y - pTarget->position.y, cAt.z - pTarget->position.z);
        if (cStill > 0.3f)
        {
            // In the first moments they are pulled there, not put
            const float cPart = std::clamp(cFor / 0.15f, 0.25f, 1.f);
            NiPoint3 to{};
            to.x = pTarget->position.x + (cAt.x - pTarget->position.x) * cPart;
            to.y = pTarget->position.y + (cAt.y - pTarget->position.y) * cPart;
            to.z = pTarget->position.z + (cAt.z - pTarget->position.z) * cPart;
            pTarget->ForcePosition(to);
        }
        const float cFaces = (cIsOwn && m_running && s_landing.Of == m_running->StartedAt && s_landing.Flies ? s_landing.Turn : pBy->rotation.z) + (cGrip.IsBehind || cGrip.How == kOnFront ? 0.f : kPi), cTurns = std::clamp(cFor / 0.15f, 0.f, 1.f);
        pTarget->SetRotation(0.f, 0.f, cFaces - Wrap(cFaces - cGrip.Turn) * (1.f - cTurns));
        if (cNow >= cGrip.NextStruggle)
        {
            m_grips[i].NextStruggle = cNow + (cGrip.IsBehind ? 900ms : 1400ms);
            Hear(pTarget, kStruggles, cGrip.IsBehind ? 0.75f : 0.5f);
        }
        if (!cIsOwn || cLies)
            continue;
        if (cGrip.IsBehind && !m_running && cNow >= m_nextSqueeze)
        {
            m_nextSqueeze = cNow + kSqueeze;
            Harm(pTarget, BrawlMove::kChoke, 1.f, false);
            continue;
        }
        const float cStrong = std::clamp(static_cast<float>(pTarget->GetLevel()) / static_cast<float>(pPlayer->GetLevel() + 5), 0.6f, 2.5f);
        if (!cGrip.IsBehind)
        {
            const bool cIsTired = cFor > std::clamp(kLongHold / cStrong, 4.f, 9.f);
            if (!m_running && !m_next && (cIsTired || cNow - std::max(cGrip.Since, m_lastEnd) > kIdleHold))
                BreakOff(false);
            continue;
        }
        if (!m_running && !IsRemotePlayer(pTarget) && cFor > kHoldsFor / cStrong)
        {
            spdlog::info("Martial arts: {:X} shakes free", pTarget->formID);
            LetGo(i);
            Send(RequestBrawl::kLetGo);
            Finish();
            Stagger(pPlayer, 0.2f);
        }
    }
}

// What others do ends here too: a clip that is still being loaded would end itself at once
void BrawlService::WatchOthers() noexcept
{
    const auto cNow = Clock::now();
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    for (size_t i = 0; i < m_moving.size();)
    {
        if (cNow < m_moving[i].Until || m_moving[i].Actor == pPlayer->formID) // one's own is ended by Finish
        {
            ++i;
            continue;
        }
        const uint32_t cId = m_moving[i].Actor;
        m_moving.erase(m_moving.begin() + i);
        Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
        if (!pActor || !pActor->GetNiNode())
            continue;
        const auto cGrip = std::find_if(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return acGrip.Target == cId; });
        if (cGrip != m_grips.end())
        {
            if (cGrip->How < kOnBack || cGrip->IsPlaying)
                Play(pActor, VictimNow(cId, cGrip->How >= kOnBack ? BrawlMove::kMount : cGrip->IsBehind ? BrawlMove::kChoke : BrawlMove::kHold, cGrip->How), true);
        }
        else
            Tell(pActor, kBrawlOut);
    }
    for (size_t i = 0; i < m_sounds.size();)
    {
        if (cNow < m_sounds[i].At)
        {
            ++i;
            continue;
        }
        const Whoosh cWhoosh = m_sounds[i];
        m_sounds.erase(m_sounds.begin() + i);
        Actor* pBy = Cast<Actor>(TESForm::GetById(cWhoosh.Actor));
        if (!pBy || !pBy->GetNiNode())
            continue;
        if (!cWhoosh.IsBlow)
        {
            Hear(pBy, static_cast<Sound>(cWhoosh.Sound), cWhoosh.Sound == kAirKick ? 1.f : 0.8f);
            continue;
        }
        // Somebody else's blow: whom they hold, sit on, or have in front of them
        const auto cHolds = std::find_if(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return acGrip.By == cWhoosh.Actor; });
        const auto cMoves = std::find_if(m_moving.begin(), m_moving.end(), [&](const Moving& acOne) { return acOne.Actor == cWhoosh.Actor; });
        const bool cIsPound = IsPound(cWhoosh.Move), cIsHeld = kBrawlMoves[cWhoosh.Move].Victim != BrawlMove::kNone;
        Actor* pAt = cHolds != m_grips.end() ? Cast<Actor>(TESForm::GetById(cHolds->Target)) : cIsPound || cIsHeld ? pBy : cMoves != m_moving.end() ? Cast<Actor>(TESForm::GetById(cMoves->Whom)) : nullptr;
        if (pAt && (pAt == pBy || cIsHeld || Far(pAt->position, pBy->position) - Width(pAt) < kBrawlMoves[cWhoosh.Move].Reach + 15.f))
            HearBlow(pAt, cWhoosh.Move, cWhoosh.Sound);
    }
}

void BrawlService::WatchView() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Borrow(pPlayer, m_wasFirstPerson, m_pin.Target != 0);
    if (!m_wasFirstPerson)
        return;
    if (m_running || m_pin.Target || !m_grips.empty() || m_under.IsSatOn || m_airSince != Clock::time_point{} || pPlayer->actorState.IsKnockedDown())
        m_viewSince = Clock::now();
    else if (Clock::now() - m_viewSince > kViewBack)
    {
        m_wasFirstPerson = false;
        Borrow(pPlayer, false, false);
        if (!pPlayer->IsDead() && !pPlayer->actorState.IsKnockedDown())
            PlayerCamera::Get()->ForceFirstPerson();
    }
}

void BrawlService::WatchRunning(float aPassed) noexcept
{
    if (!m_running)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!IsReady(pPlayer)) // struck down, frozen or staggered in the middle of it
    {
        m_running.reset();
        m_next.reset();
        m_sounds.clear();
        std::erase_if(m_moving, [&](const Moving& acOne) { return acOne.Actor == pPlayer->formID; });
        if (pPlayer->GetNiNode() && !pPlayer->actorState.IsKnockedDown())
            Tell(pPlayer, kBrawlOut);
        Send(RequestBrawl::kStop);
        return;
    }
    const uint8_t cWhich = m_running->Move;
    const BrawlMove& cMove = kBrawlMoves[cWhich];
    if (const Way cWay = WayOf(cWhich); cWay.For > 0.f && !m_running->Blow && aPassed >= cWay.From) // the animation leaves the way to us, so that walls stop it
    {
        m_running->Blow = 1;
        const float cSin = std::sin(pPlayer->rotation.z), cCos = std::cos(pPlayer->rotation.z);
        Push(pPlayer, cSin * cWay.Ahead + cCos * cWay.Side, cCos * cWay.Ahead - cSin * cWay.Side, cWay.For);
    }
    if (cWhich == BrawlMove::kSoar)
    {
        // The leg is out and stays out. It strikes when somebody is there, and they come down right after it
        const auto cNow = Clock::now();
        if (!m_running->Blow && aPassed >= cMove.At[0])
        {
            Actor* pAt = Cast<Actor>(TESForm::GetById(m_soarAt));
            const float cGap = pAt && pAt->GetNiNode() ? SkinFar(pPlayer, pAt, HitFeel::Touch::kChest) - ContactOf(cWhich).Fits * SizeOf(pPlayer) : 1000.f;
            const bool cIsLate = cNow >= m_soarUntil || (aPassed > 0.4f && !FlightOf(pPlayer));
            if (cGap < 9.f || cIsLate)
            {
                spdlog::info("Martial arts: the flying kick is there after {:.2f} s, {:.0f} left, {:.0f} over them", aPassed, cGap, pAt ? pPlayer->position.z - pAt->position.z : 0.f);
                m_running->StruckAt = cNow;
                m_running->Blow = 1;
                m_flying.Until = std::min(m_flying.Until, cNow);
                Strike(0);
                if (!m_running || m_running->Move != cWhich)
                    return;
            }
        }
        if (aPassed >= cMove.Next || (m_running->StruckAt != Clock::time_point{} && cNow - m_running->StruckAt > 230ms))
            Finish();
        return;
    }
    if (cWhich == BrawlMove::kBind || cWhich == BrawlMove::kBindLow)
    {
        m_turnLeft = 0.f;
        if (aPassed >= cMove.Seconds - 0.06f)
            Finish();
        return;
    }
    if (cWhich == BrawlMove::kTie)
    {
        if (aPassed < cMove.Seconds - 0.06f)
            return;
        const uint32_t cWho = m_pin.Target;
        m_running.reset();
        m_next.reset();
        spdlog::info("Martial arts: {:X} is tied", cWho);
        if (cWho)
            World::Get().GetDispatcher().trigger(BoundUnderEvent{cWho});
        EndPin();
        return;
    }
    // Whoever it goes to has moved on since the step began: shortly before it lands the rest of the way is set right
    if (!m_running->Blow && !m_running->IsAimed && cMove.Blows && cMove.Step > 0.f && aPassed >= cMove.At[0] - std::min(0.11f, cMove.At[0] * 0.5f) && aPassed < cMove.At[0])
    {
        m_running->IsAimed = true;
        Actor* pWhom = m_running->Whom ? Cast<Actor>(TESForm::GetById(m_running->Whom)) : nullptr;
        const bool cIsAloft = m_airSince != Clock::time_point{};
        if (pWhom && pWhom->GetNiNode() && !pWhom->IsDead() && (!IsDown(pWhom) || m_running->IsOnto) && Height(pWhom) <= kBig && std::abs(Beside(pPlayer, pWhom->position)) < kStepCone && std::abs(pWhom->position.z - pPlayer->position.z) < (cIsAloft ? 110.f : 60.f))
        {
            const float cLeft = cMove.At[0] - aPassed, cLeast = SkinFar(pPlayer, pWhom, ContactOf(cWhich).Part) - ContactOf(cWhich).Fits * SizeOf(pPlayer) + 2.f, cTurn = Beside(pPlayer, pWhom->position), cWay = pPlayer->rotation.z + cTurn;
            const float cGoes = std::clamp(cLeast, -14.f, IsLeap(cWhich) ? 130.f : 45.f);
            m_turnLeft = SoftTurn(cTurn);
            if (cIsAloft && FlightOf(pPlayer))
                Fly(std::sin(cWay) * cGoes, std::cos(cWay) * cGoes, std::max(cLeft, 0.07f)); // nothing pushes somebody in the air
            else if (std::abs(cGoes) > 3.f)
                Push(pPlayer, std::sin(cWay) * cGoes, std::cos(cWay) * cGoes, std::max(cLeft, 0.07f));
            spdlog::info("Martial arts: {} {:.0f} off shortly before it lands, went {:.0f}, they {:.0f}", cMove.cpEvent + 5, cLeast, Far(pPlayer->position, s_stepFrom), Far(pWhom->position, s_stepTo));
        }
    }
    while (m_running && m_running->Move == cWhich && m_running->Blow < cMove.Blows && aPassed >= CountsAt(pPlayer, cWhich, m_running->Blow, m_running->StartedAt, aPassed, OwnGrip() ? OwnGrip()->Target : 0))
    {
        const uint8_t cBlow = m_running->Blow++;
        if (Actor* pMeant = cMove.Reach > 0.f && m_running->Whom ? Cast<Actor>(TESForm::GetById(m_running->Whom)) : nullptr; pMeant && pMeant->GetNiNode() && ContactOf(cWhich).Fits > 0.f)
            spdlog::info("Martial arts: {} blow {} lands {:.0f} off", cMove.cpEvent + 5, cBlow, SkinFar(pPlayer, pMeant, ContactOf(cWhich).Part) - ContactOf(cWhich).Fits * SizeOf(pPlayer) + 3.f);
        Strike(cBlow);
        // Whoever is hit gives way. In a row of blows one goes after them, else all the later ones meet the air
        Actor* pWhom = m_running && m_running->Move == cWhich && cBlow + 1 < cMove.Blows && m_running->Whom ? Cast<Actor>(TESForm::GetById(m_running->Whom)) : nullptr;
        if (!pWhom || !pWhom->GetNiNode() || pWhom->IsDead() || IsDown(pWhom) || m_airSince != Clock::time_point{} || std::abs(Beside(pPlayer, pWhom->position)) > kStepCone || std::abs(pWhom->position.z - pPlayer->position.z) > 60.f)
            continue;
        const Contact cContact = ContactOf(cWhich);
        const float cFar = Height(pWhom) > kBig ? Far(pPlayer->position, pWhom->position) - Width(pWhom) : SkinFar(pPlayer, pWhom, cContact.Part);
        const float cGivesWay = std::clamp((cMove.At[cBlow + 1] - cMove.At[cBlow]) * 85.f, 6.f, 13.f); // every blow of a row pushes them that much further
        const float cGoes = std::min(cFar - cContact.Fits * SizeOf(pPlayer) + 3.f + cGivesWay, 45.f), cTurn = Beside(pPlayer, pWhom->position), cWay = pPlayer->rotation.z + cTurn;
        m_turnLeft = SoftTurn(cTurn);
        if (cGoes >= 4.f && cGoes + cContact.Fits < cMove.Reach + 90.f)
            Push(pPlayer, std::sin(cWay) * cGoes, std::cos(cWay) * cGoes, std::clamp(cMove.At[cBlow + 1] - aPassed, 0.07f, 0.3f));
    }
    if (!m_running || m_running->Move != cWhich)
        return;
    if (aPassed >= cMove.Next && m_next)
    {
        const auto cNext = *m_next;
        m_next.reset();
        if (Clock::now() - cNext.second < kPressLasts + std::chrono::milliseconds(static_cast<int64_t>(cMove.Next * 500.f)))
        {
            bool isSure = false;
            const uint8_t cFollows = Resolve(cNext.first, isSure);
            if (cFollows < BrawlMove::kMax && Begin(cFollows, isSure))
                return;
        }
        if (!m_running || m_running->Move != cWhich)
            return;
    }
    if (aPassed >= EndOf(cMove))
        Finish();
}

void BrawlService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    const auto cStep = cNow - m_lastFrame;
    m_lastFrame = cNow;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->GetNiNode())
    {
        s_takes = s_busy = s_roots = s_owns = s_blades = s_legs = false;
        return;
    }
    TrainingPartner::Update(m_world, m_transport);
    if (m_transport.IsOnline() && !m_isOn && cNow >= m_nextHello && ServerIdOf(pPlayer))
    {
        m_nextHello = cNow + 10s;
        Send(RequestBrawl::kHello);
    }
    if (UI::Get()->IsGamePaused())
    {
        if (m_running)
            m_running->StartedAt += cStep;
        for (Moving& moving : m_moving)
            moving.Until += cStep;
        for (Grip& grip : m_grips)
            grip.Since += cStep;
        WatchKeys();
        return;
    }
    // The ground under them comes and goes on a slope, a jump lasts
    const uint32_t cFlight = FlightOf(pPlayer);
    static Clock::time_point s_offSince{};
    if (!cFlight)
    {
        s_offSince = {};
        s_groundAt = pPlayer->position.z;
    }
    else if (s_offSince == Clock::time_point{})
        s_offSince = cNow;
    const bool cIsAir = cFlight == 1 || (cFlight && cNow - s_offSince > 220ms);
    if (!cIsAir)
        m_airSince = {};
    else if (m_airSince == Clock::time_point{})
        m_airSince = cNow;

    for (size_t i = m_outs.size(); i-- > 0;)
    {
        if (cNow < m_outs[i].second)
            continue;
        Actor* pActor = Cast<Actor>(TESForm::GetById(m_outs[i].first));
        m_outs.erase(m_outs.begin() + i);
        if (pActor && pActor->GetNiNode() && !IsHeld(pActor))
            Tell(pActor, kBrawlOut);
    }
    WatchKeys();
    if (!s_row.empty() && !m_next && cNow >= s_rowAt && (!m_running || std::chrono::duration<float>(cNow - m_running->StartedAt).count() > kBrawlMoves[m_running->Move].Next * 0.6f))
    {
        const std::string cOne = s_row.front();
        s_row.erase(s_row.begin());
        const int cWaits = std::atoi(cOne.c_str());
        s_rowAt = cNow + std::chrono::milliseconds(cWaits ? cWaits : 60);
        if (!cWaits)
            Test(cOne);
    }
    if (m_early && cNow - m_early->second > (s_blades ? 1000ms : 450ms))
        m_early.reset();
    if (m_early && !m_running && IsReady(pPlayer) && (!s_blades || IsFree()))
    {
        const Press cPress = m_early->first;
        m_early.reset();
        OnPress(cPress);
    }
    WatchSlash();
    WatchFlying();
    WatchRunning(m_running ? std::chrono::duration<float>(cNow - m_running->StartedAt).count() - HitFeel::Behind(pPlayer->formID) : 0.f);
    WatchGrips();
    WatchBinds();
    WatchPin();
    WatchOwnDeath();
    WatchDrops();
    WatchBucking(false);
    WatchDying();
    WatchStays();
    WatchUnder();
    WatchOthers();
    WatchView();
    WatchFalling();
    WatchThrown();
    WatchTouches();
    WatchStance();
    if (std::abs(m_turnLeft) > 0.01f)
    {
        const float cPart = m_turnLeft * std::clamp(std::chrono::duration<float>(cStep).count() * (IsFirstPerson() ? 9.f : 16.f), 0.f, 1.f);
        m_turnLeft -= cPart;
        pPlayer->SetRotation(pPlayer->rotation.x, pPlayer->rotation.y, pPlayer->rotation.z + cPart);
    }

    const bool cIsStuck = m_running && std::chrono::duration<float>(cNow - m_running->StartedAt).count() < kBrawlMoves[m_running->Move].Next;
    s_busy = cIsStuck || OwnGrip() || IsHeld(pPlayer) || m_pin.Target;
    s_roots = s_busy && !cIsAir;
    s_satOn = m_pin.Target;
    static Clock::time_point s_nextDrop{};
    if (!cIsAir || !s_blades || s_legs || m_running)
        s_drops = false;
    else if (cNow >= s_nextDrop)
    {
        s_nextDrop = cNow + 60ms;
        s_drops = FindDown(pPlayer, kDownReach, true, 280.f) != nullptr;
    }
    s_owns = m_running || OwnGrip() || IsHeld(pPlayer) || m_pin.Target || m_under.IsSatOn || m_slash;
}

void BrawlService::OnNotify(const NotifyBrawl& acMessage) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (acMessage.Kind == NotifyBrawl::kOn)
    {
        m_isOn = acMessage.Amount != 0;
        spdlog::info("Martial arts: {}", m_isOn ? "on" : "not on this server");
        return;
    }
    if (acMessage.Move >= BrawlMove::kMax || !pPlayer)
        return;
    Actor* pBy = Utils::GetByServerId<Actor>(acMessage.ById);
    Actor* pTarget = acMessage.TargetId ? Utils::GetByServerId<Actor>(acMessage.TargetId) : nullptr;
    const BrawlMove& cMove = kBrawlMoves[acMessage.Move];
    switch (acMessage.Kind)
    {
    case NotifyBrawl::kStart:
    {
        if (!pBy || pBy == pPlayer || !pBy->GetNiNode() || pBy->IsDead())
            break;
        if (acMessage.Move == BrawlMove::kYieldBack || acMessage.Move == BrawlMove::kYieldFront)
        {
            const auto cUnder = pTarget ? std::find_if(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return acGrip.By == pBy->formID && acGrip.Target == pTarget->formID; }) : m_grips.end();
            if (cUnder == m_grips.end() || cUnder->How < kOnBack || HasGivenUp(pTarget->formID))
                break;
            s_givenUp.push_back(pTarget->formID);
            if (cUnder->IsPlaying)
                Play(pTarget, VictimNow(pTarget->formID, BrawlMove::kMount, cUnder->How), true);
            break;
        }
        const bool cIsLoop = acMessage.Move == BrawlMove::kHold || acMessage.Move == BrawlMove::kChoke || acMessage.Move == BrawlMove::kMount;
        const bool cPlays = Play(pBy, acMessage.Move, cIsLoop);
        Sounds(pBy, acMessage.Move);
        const auto cGrip = pTarget ? std::find_if(m_grips.begin(), m_grips.end(), [&](const Grip& acGrip) { return acGrip.By == pBy->formID && acGrip.Target == pTarget->formID; }) : m_grips.end();
        if (cGrip != m_grips.end() && IsTossed(acMessage.Move))
            Buck(static_cast<size_t>(cGrip - m_grips.begin()));
        else if (cGrip != m_grips.end() && IsBrokenOff(acMessage.Move) && pTarget == pPlayer) // it's this player who shoves
        {
            LetGo(static_cast<size_t>(cGrip - m_grips.begin()));
            std::erase_if(m_outs, [&](const auto& acOne) { return acOne.first == pPlayer->formID; });
            if (acMessage.Move == BrawlMove::kPushedOff)
                Begin(BrawlMove::kPushOff, false);
            else
                Begin(BrawlMove::kFreed, false);
        }
        else if (cGrip != m_grips.end() && IsBrokenOff(acMessage.Move))
            Buck(static_cast<size_t>(cGrip - m_grips.begin()), acMessage.Move == BrawlMove::kPushedOff ? BrawlMove::kPushOff : BrawlMove::kFreed);
        else if (cGrip != m_grips.end() && (cGrip->How < kOnBack || cGrip->IsPlaying))
            Play(pTarget, VictimNow(pTarget->formID, acMessage.Move, cGrip->How), cIsLoop);
        spdlog::info("Martial arts: {:X} does {}, animation {}", pBy->formID, cMove.cpEvent + 5, cPlays);
        break;
    }
    case NotifyBrawl::kStop:
        if (!pBy || pBy == pPlayer || !pBy->GetNiNode())
            break;
        if (acMessage.Amount >= 2)
            HitFeel::Rise(pBy->formID);
        if (acMessage.Amount >= 2) // they get up sooner
            if (const auto it = s_stays.find(pBy->formID); it != s_stays.end())
                it->second.Until = {};
        std::erase_if(m_moving, [&](const Moving& acOne) { return acOne.Actor == pBy->formID; });
        Tell(pBy, kBrawlOut);
        if (acMessage.Amount & 1)
        {
            if (s_wrestlers.try_emplace(pBy->formID).second)
                spdlog::info("Martial arts: {:X} stands like a wrestler", pBy->formID);
            s_wrestlers[pBy->formID] = Clock::now() + 12s;
        }
        else
            s_wrestlers.erase(pBy->formID);
        break;
    case NotifyBrawl::kStrike: // this player is hit
    {
        if (!pBy || !pBy->GetNiNode() || pTarget != pPlayer || pPlayer->IsDead() || !m_world.GetServerSettings().PvpEnabled)
            break;
        if (CombatMovesService::IsUntouchable(pPlayer))
        {
            spdlog::info("Martial arts: {} went past", cMove.cpEvent + 5);
            break;
        }
        if (IsDying(pPlayer)) // has enough
            break;
        const bool cGuards = IsVariable(pPlayer, "IsBlocking");
        using THit = void(Actor*, Actor*, void*, bool);
        POINTER_SKYRIMSE(THit, s_hit, 38627);
        s_blow = {pPlayer, 0.f, static_cast<float>(acMessage.Amount) / 100.f};
        // Neither an execution nor a throw kills a player by itself, whatever the armor and the difficulty make of it
        if (acMessage.Move == BrawlMove::kSnap || acMessage.Move == BrawlMove::kBehead || cMove.Does == BrawlMove::kDropped || IsHurled(cMove.Does))
            s_blow.Most = std::max(0.4f, pPlayer->GetActorValue(ActorValueInfo::kHealth) * 0.4f);
        const bool cWaits = m_under.IsSatOn && pPlayer->actorState.GetKnockState() == 5; // see Harm
        if (cWaits)
            pPlayer->actorState.SetKnockState(7);
        s_hit.Get()(pBy, pPlayer, nullptr, cMove.IsLeft);
        if (cWaits && !pPlayer->IsDead() && pPlayer->actorState.GetKnockState() == 7)
            pPlayer->actorState.SetKnockState(5);
        s_blow = {};
        if (IsDying(pPlayer))
        {
            spdlog::info("Martial arts: {} of {:X} kills this player", cMove.cpEvent + 5, pBy->formID);
            WatchOwnDeath();
            break;
        }
        if (!cGuards && FallsFrom(acMessage.Move))
        {
            s_struckWith = acMessage.Move;
            Fall(pBy, cMove.Does);
            if (cMove.Does == BrawlMove::kDropped || IsHurled(cMove.Does)) // time for the other one to get on top
                m_under = {Clock::now(), Clock::now() + kFreshFor + 200ms, Clock::now(), 0.f, false};
        }
        else if (static Clock::time_point s_reelsAgain{}; !cGuards && !pPlayer->IsDead() && !pPlayer->actorState.IsKnockedDown() && !IsHeld(pPlayer) && cMove.Does >= BrawlMove::kReel && Clock::now() >= s_reelsAgain)
        {
            s_reelsAgain = Clock::now() + 2200ms;
            Stagger(pPlayer, cMove.Does == BrawlMove::kReel ? 0.4f : 0.8f);
        }
        spdlog::info("Martial arts: {} of {:X} hits this player", cMove.cpEvent + 5, pBy->formID);
        break;
    }
    case NotifyBrawl::kEffect:
        if (acMessage.Amount == BrawlMove::kPlays) // somebody is tied in another game
        {
            if (!pTarget || !pTarget->GetNiNode() || pTarget->IsDead() || (pTarget == pPlayer && IsDying(pPlayer)) || pTarget->actorState.IsKnockedDown() || acMessage.Move < BrawlMove::kBind || acMessage.Move > BrawlMove::kBoundLow)
                break;
            if (pTarget == pPlayer)
            {
                m_running.reset();
                m_next.reset();
                if (IsFirstPerson())
                {
                    PlayerCamera::Get()->ForceThirdPerson();
                    m_wasFirstPerson = true;
                }
            }
            else if (!pTarget->GetExtension()->IsRemote())
            {
                Tell(pTarget, "moveStop");
                KeepStill(pTarget, true);
                s_bucking.push_back({pTarget->formID, Clock::now() + 2250ms});
            }
            Play(pTarget, acMessage.Move, false);
            if (acMessage.Move == BrawlMove::kBound || acMessage.Move == BrawlMove::kBoundLow)
                StandLater(pTarget, 2300ms);
            if (pTarget == pPlayer)
                for (Moving& moving : m_moving)
                    if (moving.Actor == pPlayer->formID)
                        moving.Until = Clock::now() + 2300ms;
            spdlog::info("Martial arts: {:X} does {} for another game", pTarget->formID, cMove.cpEvent + 5);
            break;
        }
        if (pTarget && pTarget == pPlayer && acMessage.Amount == BrawlMove::kPinned)
        {
            const auto cNow = Clock::now();
            if (pPlayer->IsDead())
                break;
            if (!m_world.GetServerSettings().PvpEnabled || cNow < m_freeUntil || IsDying(pPlayer) || (!m_under.IsSatOn && !pPlayer->actorState.IsKnockedDown()))
            {
                Send(RequestBrawl::kBreakFree);
                break;
            }
            if (!m_under.IsSatOn)
            {
                m_under = {cNow, {}, {}, 0.f, true};
                Utils::ShowHudMessage("They are on top of you! Hit the attack buttons to get free!");
                spdlog::info("Martial arts: {:X} sits on this player", acMessage.ById);
            }
            m_under.Until = cNow + 1s;
            break;
        }
        if (!pTarget || pTarget == pPlayer || acMessage.Amount >= BrawlMove::kEffectMax)
            break;
        if (!pTarget->GetExtension()->IsPlayer())
            Apply(pTarget, pBy, static_cast<uint8_t>(acMessage.Amount));
        else if (pTarget->GetNiNode() && pTarget->currentProcess && !pTarget->IsDead() && (!pTarget->actorState.IsKnockedDown() || ((acMessage.Amount == BrawlMove::kPinned || acMessage.Amount == BrawlMove::kDown) && IsGettingUp(pTarget)))) // they fell in their own game
        {
            StandLater(pTarget, 700ms);
            pTarget->currentProcess->KnockExplosion(pTarget, &pTarget->position, 0.f);
            HearFall(pTarget);
            spdlog::info("Martial arts: player {:X} falls", pTarget->formID);
        }
        break;
    case NotifyBrawl::kHeld:
        if (pBy && pTarget && pBy->GetNiNode() && pTarget->GetNiNode() && !pTarget->IsDead())
        {
            const auto cHow = static_cast<uint8_t>(std::min<uint32_t>(acMessage.Amount, kOnFront));
            if (pTarget == pPlayer && IsDying(pPlayer))
            {
                Send(RequestBrawl::kBreakFree, 0, nullptr, 1);
                break;
            }
            if (acMessage.Move == BrawlMove::kPounce && cHow >= kOnBack)
                Fell(pBy, pTarget, cHow);
            else
                TakeHold(pBy, pTarget, cHow);
        }
        break;
    case NotifyBrawl::kFreed:
        if (pBy && pBy == pPlayer && pTarget && m_pin.Target == pTarget->formID)
            EndPin();
        for (size_t i = m_grips.size(); i-- > 0;)
        {
            if (!pBy || !pTarget || m_grips[i].By != pBy->formID || m_grips[i].Target != pTarget->formID)
                continue;
            LetGo(i);
            if (pBy == pPlayer)
            {
                m_running.reset();
                Finish();
                if (acMessage.Amount && !Begin(BrawlMove::kPushedOff, false)) // thrown off
                    Stagger(pPlayer, 0.4f);
            }
        }
        break;
    default: break;
    }
}

// Out of a throw or a takedown always, from a good kick now and then. Not again right after
bool BrawlService::FallsFrom(uint8_t aMove) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint8_t cDoes = kBrawlMoves[aMove].Does;
    const bool cIsOnto = IsLeap(aMove) && IsGettingUp(pPlayer) && Clock::now() >= m_freeUntil; // taken down again before they were up
    if (pPlayer->IsDead() || cDoes < BrawlMove::kDown || cDoes == BrawlMove::kPinned || !pPlayer->currentProcess || (!cIsOnto && (pPlayer->actorState.IsKnockedDown() || Clock::now() < m_standsUntil)) || IsActor("IsOnMount", pPlayer) || pPlayer->actorState.IsSwimming() ||
        pPlayer->actorState.IsInFurniture() || pPlayer->actorState.IsBleedingOut())
        return false;
    const bool cIsSure = IsHurled(cDoes) || cDoes == BrawlMove::kDropped;
    return cIsSure || std::uniform_real_distribution<float>(0.f, 1.f)(m_random) < kPlayerFalls;
}

void BrawlService::Fall(const Actor* apBy, uint8_t aEffect) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    m_standsUntil = Clock::now() + kNotAgain;
    s_felledAt = Clock::now();
    m_running.reset();
    m_next.reset();
    if (IsFirstPerson())
    {
        PlayerCamera::Get()->ForceThirdPerson();
        m_wasFirstPerson = true;
    }
    StandLater(pPlayer, 700ms);
    const bool cHasLanded = IsHurled(aEffect) && HasLanded(pPlayer);
    const NiPoint3 cFrom = cHasLanded ? pPlayer->position : IsHurled(aEffect) ? HurledFrom(apBy, aEffect) : aEffect == BrawlMove::kDown ? FelledFrom(apBy, pPlayer, s_struckWith) : apBy->position;
    pPlayer->currentProcess->KnockExplosion(pPlayer, &cFrom, cHasLanded ? 0.f : IsHurled(aEffect) ? 4.5f : aEffect == BrawlMove::kDropped ? 0.f : 3.f); // slammed down they lie there, they slid 3 m away from who wants to get on top
    HearFall(pPlayer);
    Send(RequestBrawl::kEffect, 0, pPlayer, BrawlMove::kDown);
    spdlog::info("Martial arts: this player falls");
}

void BrawlService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    while (!m_grips.empty())
        LetGo(m_grips.size() - 1);
    WatchBucking(true);
    s_lying.clear();
    s_stays.clear();
    s_quarrels.clear();
    m_isOn = false;
    m_running.reset();
    m_next.reset();
    m_pin = {};
    m_under = {};
    m_follow = {};
    m_balance.clear();
    m_moving.clear();
    m_sounds.clear();
    m_falling.clear();
    HitFeel::Reach({});
    m_nextHello = {};
}

void BrawlService::Test(const std::string& acWhat) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (acWhat.find(',') != std::string::npos)
    {
        std::stringstream parts(acWhat);
        s_row.clear();
        for (std::string one; std::getline(parts, one, ',');)
            s_row.push_back(one);
        s_rowAt = {};
        return;
    }
    if (acWhat.rfind("view", 0) == 0) // view <how far> <how high> <down> <down on the ground>: how a borrowed third-person view stands
    {
        std::istringstream rest(acWhat.substr(4));
        float zoom{}, up{}, down{}, ground{};
        if (rest >> zoom >> up >> down >> ground)
            s_borrowed = {zoom, up, down, zoom}, kLooksDown = ground;
        auto* pState = reinterpret_cast<uint8_t*>(PlayerCamera::Get()->currentState);
        std::string all;
        for (int i = 0x5C; pState && i < 0x8C; i += 4)
            all += fmt::format(" {:X}:{:.2f}", i, *reinterpret_cast<float*>(pState + i));
        spdlog::info("Martial arts: view state {}, {}", pState ? static_cast<int>(PlayerCamera::Get()->currentState->id) : -1, all);
        return;
    }
    if (acWhat == "partner")
    {
        TrainingPartner::Press();
        return;
    }
    if (acWhat == "partnerstate")
        return spdlog::info("Training partner: {}", TrainingPartner::Report());
    if (acWhat == "dash") // a tap on sprint while they walk ahead
        return m_world.ctx().at<CombatMovesService>().OnSprintTap(0.f, 1.f);
    if (acWhat.rfind("cam ", 0) == 0) // cam <x> <y> <z> <down> <turned>: where the free camera is and looks, in degrees
    {
        auto* pCamera = PlayerCamera::Get();
        std::istringstream numbers(acWhat.substr(4));
        float at[5]{};
        for (float& one : at)
            numbers >> one;
        if (pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kFree)
        {
            auto* pAt = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pCamera->currentState) + 0x30);
            spdlog::info("Martial arts: the camera was at {:.0f} {:.0f} {:.0f}, {:.2f} {:.2f}", pAt[0], pAt[1], pAt[2], pAt[3], pAt[4]);
            for (int i = 0; i < 5; ++i)
                pAt[i] = i < 3 ? at[i] : at[i] * kPi / 180.f;
        }
        return;
    }
    for (uint8_t i = 0; i < kPressMax; ++i)
    {
        if (acWhat == kPressNames[i])
            return OnPress(static_cast<Press>(i));
    }
    for (uint8_t i = 0; i < BrawlMove::kMax; ++i)
    {
        if (acWhat == kBrawlMoves[i].cpEvent + 5)
        {
            Begin(i, false);
            return;
        }
    }
    spdlog::info("Martial arts: on {}, takes {}, busy {}, first person {}, blades {}, claws {}, running {}, grips {}, pinned {:X}, flight {}, stamina {:.0f}, power {:.1f}", m_isOn, s_takes.load(), s_busy.load(), IsFirstPerson(), s_blades.load(), s_claws, m_running ? kBrawlMoves[m_running->Move].cpEvent + 5 : "nothing",
                 m_grips.size(), m_pin.Target, FlightOf(pPlayer), pPlayer->GetActorValue(ActorValueInfo::kStamina), PowerOf(pPlayer));
}
