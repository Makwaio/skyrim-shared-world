#include <TiltedOnlinePCH.h>
#include <Services/ModKeys.h>

#include <Services/DragonbornService.h>
#include <Services/CombatMovesService.h>
#include <Services/ImguiService.h>
#include <Services/ModEffectService.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/SpecialAttackService.h>
#include <Services/SpecialStride.h>
#include <Services/HitFeel.h>
#include <Services/BrawlService.h>
#include <Services/TransportService.h>
#include <Services/VoiceService.h>
#include <Services/WhipClips.h>

#include <Events/DisconnectedEvent.h>
#include <Events/HealthChangeEvent.h>
#include <Events/SpellCastEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifySpecial.h>
#include <Messages/RequestSpecial.h>

#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <Components.h>
#include <Forms/SpellItem.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <Magic/ActorMagicCaster.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <imgui.h>

#include <atomic>
#include <cmath>
#include <mutex>
#include <random>
#include <unordered_map>

namespace
{
using Clock = std::chrono::steady_clock;

// What is in the plugin
constexpr const char* kPlugin = "TogetherRelics.esp";
constexpr float kBesideFirst[3]{2.4f, 0.f, 0.f}; // the dark bow's second arrow on the string, from the first
constexpr uint32_t kFirstWeapon = 0x810, kWhip = 0x81A, kClaw = 0x818, kBow = 0x819, kFirstLight = 0x850, kDragonHead = 0x870, kBarrage = 0x880, kIceHit = 0x883;
constexpr uint32_t kFirstSound = 0x8A0;
// The dragon scimitar and its gilded one
constexpr const char* kGearPlugin = "TogetherRuneDragon.esp";
constexpr std::array<uint32_t, 2> kScimitars{0x804, 0x89A};
constexpr uint32_t kIsDragon = 0x35D59; // the game's own keyword
// The Dragonborn's sword, Light of the Third Day, and the one he gave away: now and then a hit calls the lightning (29/12)
constexpr const char* kHeavenPlugin = "TogetherDragonborn.esp";
constexpr std::array<uint32_t, 2> kLightSwords{0x84C, 0x966};
constexpr float kZapChance = 0.25f, kZapDamage = 35.f;
constexpr auto kZapAgain = 2s; // for the same one who strikes

// The lights and the ice in the plugin, one of each movement first (without the bow's)
enum Lights : uint8_t
{
    kBarrageLight = 9,
    kIce,
    kMark,
    kHealed,
    kBloodHealed,
    kArmorBreaks,
    kSeverCut,
    kZapLight, // lightning on whoever it is meant for
    kSlamLight, // the ground under a jumping blow of a heavy weapon
    kWheelLight, // the weapon's way round before it
    kLightMax
};
constexpr std::array<float, kLightMax> kShines{2.7f, 2.2f, 2.2f, 2.5f, 2.2f, 2.3f, 2.7f, 1.4f, 2.2f, 2.f, 1e6f, 5.8f, 2.2f, 2.2f, 1.5f, 1.1f, 1.2f, 2.1f, 0.9f}; // seconds, until nothing of it is left. The ice stays until somebody stops it

// Which of them break the ground, and from what moment on it stays where it was struck (31/12: "The ground break effect from doing the
// slams needs to actually remain in place to where it was casted"). The others belong to the body
struct Ground
{
    uint8_t Effect;
    const char* cpModel;
    float StaysAt;
};
constexpr Ground kGrounds[]{
    {SpecialMove::kJudgement, "together\\relics\\fx_judgement.nif", 1.50f}, {SpecialMove::kWarstrike, "together\\relics\\fx_warstrike.nif", 0.80f}, {SpecialMove::kIceCleave, "together\\relics\\fx_icecleave.nif", 1.20f},
    {SpecialMove::kPowerstab, "together\\relics\\fx_powerstab.nif", 0.58f}, {SpecialMove::kSmash, "together\\relics\\fx_smash.nif", 0.80f},       {SpecialMove::kQuickSmash, "together\\relics\\fx_quicksmash.nif", 0.22f},
    {kSlamLight, "together\\relics\\fx_slam.nif", 0.f},
};

// The sounds in the plugin, all of them the game's own, in this order from kFirstSound
enum Sound : uint8_t
{
    kSwing,
    kBoomLong,
    kBoomShort,
    kStomp,
    kThunder,
    kCrumble,
    kRestore,
    kCharge,
    kFrost,
    kIcicle,
    kAbsorb,
    kSoulTrap,
    kFire,
    kClub,
    kBlunt,
    kSlash,
    kBash,
    kRoar,
    kBite,
    kIceFall,
    kIceBreak,
    kSoundMax,
    kNoSound = kSoundMax, // only the ground shakes
    kFadeLong,            // the long boom, or the stomp, gets quieter
    kCutLong              // and stops
};

// What each special attack sounds like. Each sound is set off early by the time it takes to get loud, so that what is heard,
// seen and felt falls on the same moment (29/12: "the animations and hits have to match the sound effects"). From the
// game's files, seconds until loud: Swing .18, Slash .12, Bash .02, Blunt .17, BoomShort .20 and .46, BoomLong .34, .52,
// .70, .88.., Stomp 1.20, 1.46, 1.66, Thunder .05, Fire .06, Frost .12, Bite .44, Charge 1.04, Restore .24.
// The last number: how hard the ground shakes, at that very moment
struct Heard
{
    uint8_t Move;
    float At;
    Sound What;
    float Shake;
};
constexpr Heard kHeard[]{
    // the cut that carries him up (0.66), the turn high in the air, the cut down and the landing (1.50)
    {SpecialMove::kJudgement, 0.48f, kSwing, 0.f}, {SpecialMove::kJudgement, 0.49f, kBlunt, 0.f}, {SpecialMove::kJudgement, 0.61f, kThunder, 0.f}, {SpecialMove::kJudgement, 0.66f, kNoSound, 0.3f},
    {SpecialMove::kJudgement, 0.30f, kStomp, 0.f}, {SpecialMove::kJudgement, 1.15f, kCrumble, 0.f}, {SpecialMove::kJudgement, 1.24f, kSwing, 0.f}, {SpecialMove::kJudgement, 1.30f, kBoomShort, 0.f}, {SpecialMove::kJudgement, 1.50f, kNoSound, 0.8f}, {SpecialMove::kJudgement, 1.72f, kNoSound, 0.35f}, {SpecialMove::kJudgement, 1.86f, kNoSound, 0.45f},
    // the blow (0.80) and the shockwave's second boom (1.06)
    {SpecialMove::kWarstrike, 0.45f, kCrumble, 0.f}, {SpecialMove::kWarstrike, 0.60f, kBoomShort, 0.f}, {SpecialMove::kWarstrike, 0.62f, kSwing, 0.f}, {SpecialMove::kWarstrike, 0.63f, kBlunt, 0.f},
    {SpecialMove::kWarstrike, 0.80f, kNoSound, 0.85f}, {SpecialMove::kWarstrike, 1.06f, kNoSound, 0.55f},
    // lightning where the blade cuts (0.55) and into the blade held up (1.12)
    {SpecialMove::kHealing, 0.31f, kRestore, 0.f}, {SpecialMove::kHealing, 0.37f, kSwing, 0.f}, {SpecialMove::kHealing, 0.43f, kSlash, 0.f}, {SpecialMove::kHealing, 0.50f, kThunder, 0.f}, {SpecialMove::kHealing, 0.55f, kNoSound, 0.35f},
    {SpecialMove::kHealing, 0.08f, kCharge, 0.f}, {SpecialMove::kHealing, 1.07f, kThunder, 0.f}, {SpecialMove::kHealing, 1.15f, kNoSound, 0.3f},
    {SpecialMove::kIceCleave, 0.44f, kSwing, 0.f}, {SpecialMove::kIceCleave, 0.50f, kFrost, 0.f}, {SpecialMove::kIceCleave, 0.52f, kIcicle, 0.f}, {SpecialMove::kIceCleave, 0.62f, kNoSound, 0.3f},
    // the stab into the ground (1.22) and its small shockwave
    {SpecialMove::kIceCleave, 0.98f, kSwing, 0.f}, {SpecialMove::kIceCleave, 1.02f, kBoomShort, 0.f}, {SpecialMove::kIceCleave, 1.14f, kIceBreak, 0.f}, {SpecialMove::kIceCleave, 1.20f, kBash, 0.f}, {SpecialMove::kIceCleave, 1.22f, kNoSound, 0.65f},
    {SpecialMove::kSacrifice, 0.16f, kBite, 0.f}, {SpecialMove::kSacrifice, 0.42f, kSwing, 0.f}, {SpecialMove::kSacrifice, 0.50f, kAbsorb, 0.f}, {SpecialMove::kSacrifice, 0.60f, kNoSound, 0.2f}, {SpecialMove::kSacrifice, 0.98f, kSlash, 0.f}, {SpecialMove::kSacrifice, 1.10f, kNoSound, 0.2f},
    // the thrust and the fan (0.58)
    {SpecialMove::kPowerstab, 0.38f, kSwing, 0.f}, {SpecialMove::kPowerstab, 0.38f, kBoomShort, 0.f}, {SpecialMove::kPowerstab, 0.52f, kFire, 0.f}, {SpecialMove::kPowerstab, 0.58f, kNoSound, 0.65f}, {SpecialMove::kPowerstab, 0.84f, kNoSound, 0.4f}, {SpecialMove::kPowerstab, 1.22f, kNoSound, 0.3f},
    // the maul strikes once (0.80), the second sound is the ground bursting (1.20). What still rolls after that is let down
    {SpecialMove::kSmash, 0.00f, kStomp, 0.f}, {SpecialMove::kSmash, 0.60f, kSwing, 0.f}, {SpecialMove::kSmash, 0.63f, kBlunt, 0.f}, {SpecialMove::kSmash, 0.78f, kBash, 0.f}, {SpecialMove::kSmash, 0.80f, kNoSound, 0.7f},
    {SpecialMove::kSmash, 1.00f, kBoomShort, 0.f}, {SpecialMove::kSmash, 1.20f, kNoSound, 1.f}, {SpecialMove::kSmash, 1.36f, kFadeLong, 0.f}, {SpecialMove::kSmash, 1.60f, kCutLong, 0.f},
    {SpecialMove::kWheelLand, 0.02f, kSwing, 0.f}, // the rest comes from the ground, the moment they land
    {SpecialMove::kQuickSmash, 0.03f, kBoomShort, 0.f}, {SpecialMove::kQuickSmash, 0.05f, kSwing, 0.f}, {SpecialMove::kQuickSmash, 0.06f, kBlunt, 0.f}, {SpecialMove::kQuickSmash, 0.21f, kBash, 0.f}, {SpecialMove::kQuickSmash, 0.23f, kNoSound, 0.7f}, {SpecialMove::kQuickSmash, 0.48f, kNoSound, 0.5f},
    // the four cuts (0.20, 0.44, 0.70, 1.04)
    {SpecialMove::kSliceAndDice, 0.08f, kSlash, 0.f}, {SpecialMove::kSliceAndDice, 0.32f, kSlash, 0.f}, {SpecialMove::kSliceAndDice, 0.58f, kSlash, 0.f}, {SpecialMove::kSliceAndDice, 0.92f, kSlash, 0.f},
    {SpecialMove::kSliceAndDice, 1.02f, kBash, 0.f}, {SpecialMove::kSliceAndDice, 1.04f, kNoSound, 0.3f},
    {SpecialMove::kDragonArrows, 0.f, kRoar, 0.35f}, {SpecialMove::kDragonArrows, 0.02f, kFire, 0.f},
    {SpecialMove::kSever, 0.02f, kSwing, 0.f}, {SpecialMove::kSever, 0.08f, kSlash, 0.f}, {SpecialMove::kSever, 0.10f, kAbsorb, 0.f}, {SpecialMove::kSever, 0.18f, kBash, 0.f}, {SpecialMove::kSever, 0.20f, kNoSound, 0.35f},
    {SpecialMove::kLash, 0.00f, kSwing, 0.f}, {SpecialMove::kLash, 0.08f, kSlash, 0.f}, {SpecialMove::kLash, 0.17f, kBash, 0.f}, {SpecialMove::kLash, 0.18f, kAbsorb, 0.f}, {SpecialMove::kLash, 0.20f, kNoSound, 0.3f},
    {SpecialMove::kIceBarrage, 0.00f, kCharge, 0.f}, {SpecialMove::kIceBarrage, 0.82f, kIceBreak, 0.f}, {SpecialMove::kIceBarrage, 0.84f, kFrost, 0.f}, {SpecialMove::kIceBarrage, 0.90f, kIceFall, 0.5f},
};
constexpr auto kBiteLoud = 440ms; // that long after it is set off
constexpr float kShakeFull = 250.f, kShakeNone = 1500.f; // from whoever strikes
constexpr auto kIceAgain = 200ms;

constexpr float kPi = 3.14159265f;
constexpr float kInFront = 60.f * kPi / 180.f, kAims = 15.f * kPi / 180.f;
constexpr float kFarAim = 3000.f;
// The heavy ones: godswords, the dragon two-hander and the dragon maul (29/12 21:52: "cut right through one guy ... and
// hit the other guy knocking 1 or 2 over, possibly killing 2/3 in one strike on really weak armored enemies")
enum Knocks : uint8_t
{
    kStaggered = 1,
    kKneel,
    kDown,
    kGuardBroken,
    kSlammed, // nobody: the ground under a jumping blow, to be seen and heard
    kHurled   // thrown back, also as a block of ice
};
constexpr float kBig = 200.f, kThrown = 4.f;          // taller than this stays up, the force as in PushActorAway
constexpr auto kOnKnees = 2200ms, kGuardDown = 1500ms, kNotAgain = 3000ms;
constexpr float kCutReach = 200.f, kCutFront = 80.f * 3.14159265f / 180.f; // who else the blade meets
constexpr std::array<float, 2> kCutOn{0.85f, 0.65f};   // what the second and the third get of a blow
constexpr float kPowerCut = 1.6f;                      // a power attack carries through harder
constexpr float kWeakArmor = 200.f, kWeakMore = 0.5f;  // without armor a heavy blow takes up to half as much again
constexpr float kHeavyArmor = 400.f;                   // from here on they are hard to knock over
constexpr float kDownChance = 0.3f, kDownPower = 0.8f, kBreakChance = 0.35f;
constexpr auto kCutAgain = 600ms; // one swing cuts on once
constexpr float kSlamAhead = 97.f, kSlamWide = 270.f, kSlamDamage = 0.5f; // the ground under a jumping blow
constexpr auto kUntilBurst = 400ms, kBoomBefore = 200ms;  // from the strike to the burst, and how long the boom takes to get loud
constexpr float kHurls = 11.f;                            // the force, kThrown is what a heavy blow has
// The slam out of a jump. Drawn back for so long, then down at that speed; the weapon needs the last bit to come round
constexpr float kDrawsBack = 0.36f, kRises = 260.f, kFalls = 1500.f, kComesRound = 0.20f, kLandsBy = 1.5f, kSlamStamina = 40.f;
constexpr float kToHavok = 0.0142875f, kAirKeeps = 0.7f; // of the speed a body is given in the air (measured in BrawlService)
constexpr float kDragonArrow = 1.5f; // of a normal one
constexpr float kPairOfClaws = 1.15f; // what a claw in each hand adds to every blow of theirs
constexpr uint32_t kLiesMs = 4000; // of a freeze: fallen out of the ice, before they try to stand
constexpr auto kHoldAgain = 1s;      // whoever is held by ice: their own mind lets them go now and then
constexpr auto kRefusedFor = 600ms;
constexpr float kIceReach = 320.f;   // around whoever it is aimed at: everybody who stands together (the table's 200 is only the least of it)
constexpr const char* kFontName = "Battle 20";
constexpr const char* kBackEvent = "TgSpecOut"; // of the behavior files: back to standing, only heard while in one of our movements
constexpr float kBackIn = 0.2f;                  // that long before the end

struct Frozen
{
    Clock::time_point Until, NextHold;
    bool IsSolid = false; // stands as a block of ice and falls when it breaks, not only held
    Clock::time_point Falls{};
    bool HasFallen = false;
};
struct Broken
{
    Clock::time_point Until;
    float Factor;
};
std::mutex s_lock; // blows come from any thread
struct DragonFlight
{
    uint32_t Handle;
    NiPoint3 At{};
    bool HasFlown = false;
    Clock::time_point MovedAt = Clock::now();
};
Vector<DragonFlight> s_dragons; // the dark bow's dragons in the air
std::unordered_map<uint32_t, Frozen> s_frozen;
std::unordered_map<uint32_t, Broken> s_broken;
std::vector<std::pair<uint32_t, uint32_t>> s_struck; // by and at whom a sword of light landed, to be looked at by the game's own thread
// A swing of a godsword, the dragon two-hander, a maul or a warhammer that landed
struct Swung
{
    uint32_t By, At;
    uint8_t Move; // which of them, by its special attack
    bool IsPower, IsBlocked, IsHammer;
};
std::vector<Swung> s_swung; // the lock above
std::atomic<bool> s_isInMove{false}, s_isArmed{false};
std::atomic<int> s_shots{0}; // the dark bow's special lasts two shots (29/12)

// The blow this game strikes right now
struct Blow
{
    const Actor* pVictim{};
    float Factor{1.f};
    bool IsSwing{}; // a heavy blade that goes on into the next one: as good as a swing
};
thread_local Blow s_blow;

// 1.7.104: what a blow is made of, as far as it's needed here
struct HitData
{
    uint8_t pad0[0x18];
    uint32_t hBy, hTarget;
    uint32_t hSource; // the arrow
    uint8_t pad24[0x30 - 0x24];
    const TESForm* pWeapon;
    uint8_t pad38[0x50 - 0x38];
    float Total, Physical;
    uint8_t pad58[0x5C - 0x58];
    float Blocked; // which part of it
    uint8_t pad60[0x80 - 0x60];
    uint32_t Flags;
};
static_assert(offsetof(HitData, pWeapon) == 0x30);
static_assert(offsetof(HitData, Total) == 0x50);
static_assert(offsetof(HitData, Blocked) == 0x5C);
static_assert(offsetof(HitData, Flags) == 0x80);
// The bits of the game's own HitData (1.6 has them one apart from older ones, so both places are looked at)
constexpr uint32_t kBashed = 0x4000 | 0x8000, kPowered = 0x10000 | 0x20000;

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

void Hold(Actor* apActor, bool aHold) noexcept
{
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "SetDontMove"))
    {
        const PapyrusFunction<void, Actor, bool> cFunction(pFunction);
        cFunction(apActor, aHold);
    }
}

template <class TType, class... TArgs> void Do(const char* acpType, const char* acpName, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return;
    const PapyrusFunction<void, TType, TArgs...> cFunction(pFunction);
    cFunction(apThis, std::move(aArgs)...);
}

// The game's own ice of the shout Ice Form, over the whole body, and the way it breaks
constexpr uint32_t kIceSkin = 0xDC20E, kIceShatters = 0xEA51A;
constexpr float kShatters = 1.5f;

void Crust(Actor* apActor, float aSeconds) noexcept
{
    if (const TESForm* pIce = TESForm::GetById(kIceSkin))
        Do("EffectShader", "Play", pIce, static_cast<TESObjectREFR*>(apActor), aSeconds);
}

void Uncrust(Actor* apActor) noexcept
{
    if (const TESForm* pIce = TESForm::GetById(kIceSkin))
        Do("EffectShader", "Stop", pIce, static_cast<TESObjectREFR*>(apActor));
    if (const TESForm* pBreak = TESForm::GetById(kIceShatters))
        Do("EffectShader", "Play", pBreak, static_cast<TESObjectREFR*>(apActor), kShatters);
}

// What the shout does to a body: paralyzed and off its feet. In every game, on what each of them has of it
void Petrify(Actor* apActor, bool aIsSolid) noexcept
{
    apActor->SetActorValue(ActorValueInfo::kParalysis, aIsSolid ? 1.f : 0.f);
    if (aIsSolid && !apActor->actorState.IsKnockedDown()) // whoever flies already keeps flying
        Do<TESObjectREFR, Actor*, float>("ObjectReference", "PushActorAway", apActor, apActor, 0.f);
}

// Frozen solid: neither moves nor thinks, in whatever pose the ice caught them
void Stiffen(Actor* apActor, bool aIsStiff) noexcept
{
    Do<Actor, bool>("Actor", "EnableAI", apActor, !aIsStiff);
}

// 0 while the plugin isn't there
uint32_t Form(uint32_t aId) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(kPlugin);
    return pMod && pMod->IsLoaded() ? pMod->GetFormId(aId) : 0;
}

bool IsScimitar(const TESForm* apWeapon) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(kGearPlugin);
    if (!apWeapon || !pMod || !pMod->IsLoaded())
        return false;
    return apWeapon->formID == pMod->GetFormId(kScimitars[0]) || apWeapon->formID == pMod->GetFormId(kScimitars[1]);
}

bool IsLightSword(const TESForm* apWeapon) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(kHeavenPlugin);
    if (!pMod || !pMod->IsLoaded())
        return false;
    return apWeapon->formID == pMod->GetFormId(kLightSwords[0]) || apWeapon->formID == pMod->GetFormId(kLightSwords[1]);
}

// The light a movement plays
uint8_t LightOf(uint8_t aMove) noexcept
{
    if (aMove == SpecialMove::kWheelAir || aMove == SpecialMove::kLash)
        return kLightMax;
    return aMove == SpecialMove::kIceBarrage ? kBarrageLight : aMove == SpecialMove::kSever ? kSeverCut : aMove == SpecialMove::kWheelLand ? kWheelLight : aMove;
}

constexpr uint32_t kIsWarhammer = 0x6D930; // a keyword of Skyrim's own

// Which of the relics it is, SpecialMove::kMax if it's none
uint8_t MoveOf(const TESForm* apWeapon) noexcept
{
    if (IsScimitar(apWeapon))
        return SpecialMove::kSever;
    const uint32_t cFirst = Form(kFirstWeapon);
    if (cFirst && apWeapon && apWeapon->formID == Form(kWhip))
        return SpecialMove::kLash;
    return cFirst && apWeapon && apWeapon->formID >= cFirst && apWeapon->formID < cFirst + SpecialMove::kIceBarrage ? static_cast<uint8_t>(apWeapon->formID - cFirst) : SpecialMove::kMax;
}

bool IsVariable(const Actor* apActor, const char* acpName) noexcept
{
    BSFixedString name(acpName);
    return Ask<bool, Actor, BSFixedString*>("ObjectReference", "GetAnimationVariableBool", false, apActor, &name);
}

bool IsReady(Actor* apActor) noexcept
{
    const auto& cState = apActor->actorState;
    return apActor->GetNiNode() && !apActor->IsDead() && !cState.IsInFurniture() && !cState.IsKnockedDown() && !cState.IsBleedingOut() && !Ask<bool>("Actor", "IsOnMount", false, apActor) && !cState.IsSwimming() &&
           !Ask<bool>("Actor", "IsInKillMove", false, apActor) && !IsVariable(apActor, "IsStaggering") && !IsVariable(apActor, "bInJumpState");
}

bool IsDragon(const Actor* apActor) noexcept
{
    TESForm* pKeyword = TESForm::GetById(kIsDragon);
    return pKeyword && Ask<bool, TESForm>("Form", "HasKeyword", false, static_cast<const TESForm*>(apActor), pKeyword);
}

// Mauls and warhammers (29/12: "If you get hit by mauler weapon types you should get ragdolled if your guard isn't up")
bool IsHammer(const TESForm* apWeapon) noexcept
{
    if (!apWeapon)
        return false;
    const uint8_t cMove = MoveOf(apWeapon);
    if (cMove == SpecialMove::kSmash || cMove == SpecialMove::kQuickSmash)
        return true;
    TESForm* pKeyword = TESForm::GetById(kIsWarhammer);
    return pKeyword && Ask<bool, TESForm>("Form", "HasKeyword", false, apWeapon, pKeyword);
}

// Who may not raise a guard, and until when. Only the game's own thread looks here
std::vector<std::pair<uint32_t, Clock::time_point>> s_severed;

// The dragon scimitar's cut: what they cast and what protects them is gone, the guard is knocked down and stays down a while
void Sever(Actor* apActor, uint32_t aMs) noexcept
{
    PapyrusService& papyrus = World::Get().ctx().at<PapyrusService>();
    for (const char* cpName : {"InterruptCast", "DispelAllSpells"})
    {
        if (const void* pFunction = papyrus.Get("Actor", cpName))
        {
            const PapyrusFunction<void, Actor> cFunction(pFunction);
            cFunction(apActor);
        }
    }
    BSFixedString lower("blockStop"), magnitude("staggerMagnitude"), stagger("staggerStart");
    apActor->SendAnimationEvent(&lower);
    if (const void* pFunction = papyrus.Get("ObjectReference", "SetAnimationVariableFloat"))
    {
        const PapyrusFunction<void, Actor, BSFixedString*, float> cFunction(pFunction);
        cFunction(apActor, &magnitude, 0.6f);
    }
    if (!apActor->actorState.IsBleedingOut())
        apActor->SendAnimationEvent(&stagger);
    std::erase_if(s_severed, [&](const auto& acOne) { return acOne.first == apActor->formID; });
    s_severed.emplace_back(apActor->formID, Clock::now() + std::chrono::milliseconds(aMs));
}

void WatchSevered() noexcept
{
    const auto cNow = Clock::now();
    std::erase_if(s_severed,
        [&](const auto& acOne)
        {
            Actor* pActor = Cast<Actor>(TESForm::GetById(acOne.first));
            if (cNow >= acOne.second || !pActor || !pActor->GetNiNode() || pActor->IsDead())
                return true;
            if (IsVariable(pActor, "IsBlocking"))
            {
                BSFixedString lower("blockStop");
                pActor->SendAnimationEvent(&lower);
            }
            return false;
        });
}

std::optional<uint32_t> ServerIdOf(const Actor* apActor) noexcept
{
    auto view = World::Get().view<FormIdComponent>();
    const auto cIt = std::find_if(view.begin(), view.end(), [&](entt::entity aEntity) { return view.get<FormIdComponent>(aEntity).Id == apActor->formID; });
    return cIt == view.end() ? std::nullopt : Utils::GetServerId(*cIt);
}

bool IsLeftClaw(const Actor* apActor) noexcept
{
    const TESForm* pLeft = apActor->GetEquippedWeapon(0);
    return pLeft && pLeft->formID == Form(kClaw);
}

// How wide somebody is, from the middle
float Width(Actor* apActor) noexcept
{
    const NiPoint3 cMost = apActor->GetBoundMax(), cLeast = apActor->GetBoundMin();
    return std::clamp((cMost.x - cLeast.x + cMost.y - cLeast.y) / 4.f, 10.f, 500.f);
}

float Height(Actor* apActor) noexcept
{
    return std::clamp(apActor->GetBoundMax().z, 40.f, 800.f);
}

// From where they look, -pi to pi
void Stagger(Actor* apActor, float aHard) noexcept
{
    if (apActor->actorState.IsBleedingOut()) // it would shake them out of dying
        return;
    BSFixedString magnitude("staggerMagnitude"), stagger("staggerStart");
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("ObjectReference", "SetAnimationVariableFloat"))
    {
        const PapyrusFunction<void, Actor, BSFixedString*, float> cFunction(pFunction);
        cFunction(apActor, &magnitude, std::move(aHard));
    }
    apActor->SendAnimationEvent(&stagger);
}

// Who is on their knees, and until when. Only the game's own thread looks here
std::vector<std::pair<uint32_t, Clock::time_point>> s_kneeling;

void WatchKneeling() noexcept
{
    const auto cNow = Clock::now();
    std::erase_if(s_kneeling,
        [&](const auto& acOne)
        {
            if (cNow < acOne.second)
                return false;
            Actor* pActor = Cast<Actor>(TESForm::GetById(acOne.first));
            if (pActor && pActor->GetNiNode() && !pActor->IsDead() && !pActor->actorState.IsBleedingOut())
            {
                BSFixedString up("bleedOutStop");
                pActor->SendAnimationEvent(&up);
            }
            return true;
        });
}

// Big ones, dragons and riders stay on their feet
bool CanBeKnocked(Actor* apActor) noexcept
{
    return apActor->GetNiNode() && apActor->currentProcess && !apActor->IsDead() && !apActor->actorState.IsBleedingOut() && !apActor->GetExtension()->IsPlayer() && Height(apActor) < kBig &&
           !IsDragon(apActor) && !Ask<bool>("Actor", "IsOnMount", false, static_cast<const Actor*>(apActor));
}

// What a heavy blow does to a body, in this game
void Knock(Actor* apActor, const Actor* apBy, uint8_t aHow) noexcept
{
    if (!CanBeKnocked(apActor))
        return;
    if (aHow == kHurled) // whoever is ice already flies as they are
    {
        const NiPoint3 cFrom = apBy ? apBy->position : apActor->position;
        apActor->currentProcess->KnockExplosion(apActor, &cFrom, apBy ? kHurls : 0.f);
        return;
    }
    if (apActor->actorState.IsKnockedDown() || SpecialAttackService::IsFrozen(apActor))
        return;
    if (aHow == kKneel)
    {
        BSFixedString down("bleedOutStart");
        if (apActor->SendAnimationEvent(&down))
        {
            std::erase_if(s_kneeling, [&](const auto& acOne) { return acOne.first == apActor->formID; });
            s_kneeling.emplace_back(apActor->formID, Clock::now() + kOnKnees);
            return;
        }
        aHow = kDown; // a body that can't kneel falls
    }
    if (aHow == kDown)
    {
        const NiPoint3 cFrom = apBy ? apBy->position : apActor->position;
        apActor->currentProcess->KnockExplosion(apActor, &cFrom, apBy ? kThrown : 0.f);
        return;
    }
    if (aHow == kGuardBroken)
    {
        BSFixedString lower("blockStop");
        apActor->SendAnimationEvent(&lower);
        std::erase_if(s_severed, [&](const auto& acOne) { return acOne.first == apActor->formID; });
        s_severed.emplace_back(apActor->formID, Clock::now() + kGuardDown);
    }
    Stagger(apActor, aHow == kGuardBroken ? 0.8f : 0.55f);
}

// 1.7.104: a bhkCharacterController on its way through the air, as CombatMovesService knows it
struct Flight
{
    uint8_t pad0[0x200];
    uint32_t State; // 0 on the ground, 1 jumps, 2 in the air
    uint8_t pad204[0x218 - 0x204];
    uint32_t Flags;
};
static_assert(offsetof(Flight, Flags) == 0x218);
constexpr uint32_t kHasGround = 0x700; // of the flags

Flight* FlightOf(const Actor* apActor) noexcept
{
    return reinterpret_cast<Flight*>(apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr);
}

bool IsStanding(const Flight* apFlight) noexcept
{
    return apFlight && !apFlight->State && (apFlight->Flags & kHasGround);
}

// 6 reads how fast the body goes in the physics world, 7 sets it. Units a second
void SetSpeed(Flight* apFlight, float aX, float aY, float aZ) noexcept
{
    constexpr float cScale = kToHavok / kAirKeeps;
    alignas(16) const float cSpeed[4]{aX * cScale, aY * cScale, aZ * cScale, 0.f};
    using TSet = void(void*, const float*);
    reinterpret_cast<TSet*>((*reinterpret_cast<void***>(apFlight))[7])(apFlight, cSpeed);
}

std::array<float, 3> SpeedOf(Flight* apFlight) noexcept
{
    alignas(16) float speed[4]{};
    using TGet = void(void*, float*);
    reinterpret_cast<TGet*>((*reinterpret_cast<void***>(apFlight))[6])(apFlight, speed);
    return {speed[0] / kToHavok, speed[1] / kToHavok, speed[2] / kToHavok};
}

// A movement of ours ends the jump they were in, and they'd sink slowly from there: as if they jumped again, by next to nothing
void StayInAir(Flight* apFlight) noexcept
{
    if (apFlight->State)
        return;
    using TJump = void(Flight*, float);
    POINTER_SKYRIMSE(TJump, s_jump, 78262);
    s_jump.Get()(apFlight, 1.f);
    apFlight->State = 1;
}

// 31/12: the Armadyl godsword's special 'should be able to keep moving forward so that it's like a forward upperward slash'.
// Which part of their own pace they keep at what moment: wound up, one step in (0.22 to 0.44), off the ground with the cut (0.70 to
// 1.46), down on the knee until 1.96, up again
struct Pace
{
    float At, Part;
};
constexpr Pace kStride[]{{0.f, 1.f}, {0.14f, 0.7f}, {0.24f, 0.45f}, {0.5f, 0.5f}, {0.62f, 0.85f}, {0.7f, 1.f}, {1.38f, 1.f}, {1.5f, 0.4f}, {1.58f, 0.f}, {1.98f, 0.f}, {2.12f, 0.8f}};
constexpr float kStrideOver = 2.12f;                                     // the body is told to stand at 2.1: whoever still goes on runs from there
constexpr float kSlowest = 150.f, kFastest = 480.f, kFromStanding = 300.f; // units a second
std::atomic<float> s_keySide{0.f}, s_keyAhead{0.f};
std::atomic<bool> s_strides{false};

bool WantsAhead() noexcept
{
    return s_keyAhead > 0.3f;
}

float PartAt(float aAt) noexcept
{
    for (size_t i = 1; i < std::size(kStride); ++i)
        if (aAt < kStride[i].At)
            return kStride[i - 1].Part + (kStride[i].Part - kStride[i - 1].Part) * (aAt - kStride[i - 1].At) / (kStride[i].At - kStride[i - 1].At);
    return kStride[std::size(kStride) - 1].Part;
}

// The game's own push, a new one in every picture: along the ground, up stairs, not through walls. The others see the way as any other
void Drive(PlayerCharacter* apPlayer, float aSide, float aAhead, float aSpeed) noexcept
{
    using TPush = void(void*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TPush, s_push, 78282);
    auto* pController = reinterpret_cast<uint8_t*>(FlightOf(apPlayer));
    if (!pController)
        return;
    // It only takes a stronger one than what still runs: the older one ends here (as in CombatMovesService)
    *reinterpret_cast<float*>(pController + 0x220) = 0.f;
    std::fill_n(reinterpret_cast<float*>(pController + 0xA0), 4, 0.f);
    const float cLong = std::hypot(aSide, aAhead);
    if (aSpeed <= 0.f || cLong <= 0.f)
        return;
    const float cSin = std::sin(apPlayer->rotation.z), cCos = std::cos(apPlayer->rotation.z);
    NiPoint3 way{};
    way.x = (aSide * cCos + aAhead * cSin) * aSpeed / cLong;
    way.y = (aAhead * cCos - aSide * cSin) * aSpeed / cLong;
    s_push.Get()(pController, &way, 0.2f);
}

// aAt: seconds into that special attack, negative while there is none. True: it is over, they run on
bool Stride(PlayerCharacter* apPlayer, float aAt, bool aIsPaused) noexcept
{
    static Clock::time_point s_last{}, s_placeAt{};
    static NiPoint3 s_place{}, s_from{};
    static float s_pace = 0.f, s_own = 0.f, s_speed = 0.f;
    const auto cNow = Clock::now();
    const float cStep = std::min(0.1f, std::chrono::duration<float>(cNow - std::exchange(s_last, cNow)).count());
    if (aAt < 0.f)
    {
        s_strides = false;
        if (const float cFor = std::chrono::duration<float>(cNow - s_placeAt).count(); cFor > 0.08f)
        {
            s_pace = cFor < 0.5f ? std::hypot(apPlayer->position.x - s_place.x, apPlayer->position.y - s_place.y) / cFor : 0.f;
            s_place = apPlayer->position;
            s_placeAt = cNow;
        }
        return false;
    }
    Flight* pFlight = apPlayer->GetNiNode() ? FlightOf(apPlayer) : nullptr;
    if (aIsPaused || !pFlight)
        return false;
    const bool cGoes = WantsAhead() && !SpecialAttackService::IsFrozen(apPlayer);
    if (!s_strides)
    {
        if (!cGoes)
            return false; // whoever stands still is held as ever
        s_own = s_pace < 40.f ? kFromStanding : std::clamp(s_pace, kSlowest, kFastest);
        s_speed = aAt < 0.15f ? std::min(s_pace, kFastest) : 0.f;
        s_from = apPlayer->position;
        s_strides = true;
        Hold(apPlayer, false);
        spdlog::info("Special attack: goes on forward from {:.2f} s, pace {:.0f}, own {:.0f}", aAt, s_pace, s_own);
    }
    if (aAt >= kStrideOver && cGoes)
    {
        spdlog::info("Special attack: went {:.0f} forward, runs on", std::hypot(apPlayer->position.x - s_from.x, apPlayer->position.y - s_from.y));
        s_pace = s_speed;
        return true;
    }
    const float cSide = s_keySide, cAhead = std::max(s_keyAhead.load(), 0.3f);
    float want = cGoes ? s_own * PartAt(aAt) : 0.f;
    if (want > 0.f) // up to whoever stands there, not through them
        want *= std::clamp((BrawlService::RoomAhead(cSide, cAhead, 60.f) - 20.f) / 40.f, 0.f, 1.f);
    s_speed += (want - s_speed) * std::min(1.f, cStep * 16.f);
    if (s_speed < 6.f)
        s_speed = 0.f;
    if (!pFlight->State) // over an edge they fall as they are
        Drive(apPlayer, cSide, cAhead, s_speed);
    if (aAt < 0.55f || aAt > 1.5f) // a foot that is down stays on its spot, the next step makes up for it
        HitFeel::Stand({apPlayer->formID});
    return false;
}

// Greatswords 5, battleaxes and warhammers 6: the relics are among them
bool HoldsTwoHander(const Actor* apActor) noexcept
{
    const int32_t cType = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", -1, apActor, 1);
    return cType == 5 || cType == 6;
}

std::atomic<bool> s_isJumpSlam{false};

float ArmorOf(Actor* apActor) noexcept
{
    return apActor->GetActorValue(ActorValueInfo::kDamageResist);
}

float Beside(const Actor* apActor, const NiPoint3& acTo) noexcept
{
    return std::remainder(std::atan2(acTo.x - apActor->position.x, acTo.y - apActor->position.y) - apActor->rotation.z, 2.f * kPi);
}

float Far(const NiPoint3& acOne, const NiPoint3& acOther) noexcept
{
    return std::hypot(acOne.x - acOther.x, acOne.y - acOther.y);
}

bool IsEnemy(Actor* apActor, Actor* apOf) noexcept
{
    return apActor->GetCombatTarget() == apOf || Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apActor, apOf);
}

// Everybody this player could strike at all
template <class T> void ForOthers(PlayerCharacter* apPlayer, T&& aDo) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == apPlayer || !pActor->GetNiNode() || pActor->IsDead() || pActor->IsDisabled() || DragonbornService::IsPeace(apPlayer, pActor))
            continue;
        if (pActor->GetExtension()->IsRemotePlayer() ? !World::Get().GetServerSettings().PvpEnabled : Ask<bool>("Actor", "IsPlayerTeammate", false, static_cast<const Actor*>(pActor)))
            continue;
        aDo(pActor);
    }
}

// The way the game's own blows arrive: with armor, skills, blocking, blood, sound and staggering. How much health it took
float Hit(Actor* apBy, Actor* apVictim, float aFactor, bool aIsLeft, bool aIsSwing = false) noexcept
{
    using THit = void(Actor*, Actor*, void*, bool);
    POINTER_SKYRIMSE(THit, s_hit, 38627);
    const float cBefore = apVictim->GetActorValue(ActorValueInfo::kHealth);
    s_blow = {apVictim, aFactor, aIsSwing};
    s_hit.Get()(apBy, apVictim, nullptr, aIsLeft);
    s_blow = {};
    return std::max(0.f, cBefore - std::max(0.f, apVictim->GetActorValue(ActorValueInfo::kHealth)));
}

// Goes through our own hook, which tells the others
float Bleed(Actor* apBy, Actor* apVictim, float aAmount) noexcept
{
    using TDamage = bool(Actor*, float, Actor*, bool);
    POINTER_SKYRIMSE(TDamage, s_damage, 37335);
    const float cBefore = apVictim->GetActorValue(ActorValueInfo::kHealth);
    s_damage.Get()(apVictim, aAmount, apBy, false);
    return std::max(0.f, cBefore - std::max(0.f, apVictim->GetActorValue(ActorValueInfo::kHealth)));
}

// The way the game's own scripts cast: at once, without a move of the hands and without magicka
void CastIce(Actor* apBy, Actor* apVictim) noexcept
{
    TESForm* pForm = TESForm::GetById(Form(kIceHit));
    auto* pSpell = pForm ? Cast<MagicItem>(pForm) : nullptr;
    MagicCaster* pCaster = apBy->GetMagicCaster(MagicSystem::CastingSource::INSTANT);
    if (!pSpell || !pCaster)
        return;
    // MagicCaster.h leaves out the last one, who is to blame for it
    using TCast = uint64_t(MagicCaster*, MagicItem*, bool, TESObjectREFR*, float, bool, float, Actor*);
    (*reinterpret_cast<TCast***>(pCaster))[1](pCaster, pSpell, false, apVictim, 1.f, false, 0.f, apBy);
}

void Restore(PlayerCharacter* apPlayer, uint32_t aActorValue, float aAmount) noexcept
{
    const float cMissing = apPlayer->GetActorPermanentValue(aActorValue) - apPlayer->GetActorValue(aActorValue), cAmount = std::min(aAmount, cMissing);
    if (cAmount <= 0.f || apPlayer->IsDead())
        return;
    apPlayer->actorValueOwner.ForceCurrent(ActorValueOwner::ForceMode::DAMAGE, aActorValue, cAmount);
    if (aActorValue == ActorValueInfo::kHealth)
        World::Get().GetRunner().Trigger(HealthChangeEvent(apPlayer->formID, cAmount));
}

// The flags of a piece of a model: the first one hides it
void SetShown(NiAVObject* apObject, bool aShown) noexcept
{
    constexpr uint32_t kHidden = 1;
    uint32_t& flags = *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(apObject) + 0xF4);
    flags = aShown ? flags & ~kHidden : flags | kHidden;
}

// 1.7.104: what this player sees of themselves in their own eyes is another body than the one the others see
NiNode* OwnBody(PlayerCharacter* apPlayer) noexcept
{
    using TBody = NiNode*(PlayerCharacter*, bool);
    return (*reinterpret_cast<TBody***>(apPlayer))[0x6F](apPlayer, true);
}

struct Turn
{
    float M[3][3];
};
Turn& TurnOf(NiAVObject* apObject) noexcept
{
    return *reinterpret_cast<Turn*>(reinterpret_cast<uint8_t*>(apObject) + 0x48); // where a node keeps how it's turned in the one above
}

// The claws' model holds them three times: in the fist, and against each hip. Which of them is seen depends on where it is
void DressClaws(NiNode* apBody, bool aIsPair) noexcept
{
    static BSFixedString s_sheath("WeaponSword"), s_right("WEAPON"), s_left("SHIELD"), s_held("TgHeld"), s_hip("TgSheath"), s_other("TgSheathOther");
    if (!apBody)
        return;
    for (BSFixedString* pName : {&s_sheath, &s_right, &s_left})
    {
        NiAVObject* pNode = apBody->GetByName(*pName);
        if (!pNode)
            continue;
        const bool cIsSheathed = pName == &s_sheath;
        if (cIsSheathed) // put away they hang as the model says, not as they were last turned in the fist
        {
            auto* pHolder = static_cast<NiNode*>(pNode);
            for (uint16_t i = 0; i < pHolder->children.length; ++i)
            {
                NiAVObject* pChild = pHolder->children[i];
                if (pChild && pChild->GetByName(s_held))
                    TurnOf(pChild) = Turn{{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}}};
            }
        }
        if (NiAVObject* pHeld = pNode->GetByName(s_held))
            SetShown(pHeld, !cIsSheathed);
        if (NiAVObject* pHip = pNode->GetByName(s_hip))
            SetShown(pHip, cIsSheathed);
        if (NiAVObject* pOther = pNode->GetByName(s_other))
            SetShown(pOther, cIsSheathed && aIsPair);
    }
}

// The dark bow shoots two. The game hangs a copy of an arrow from the quiver on the right hand while it is on the string, and takes
// everything off there when it's let go. So a copy of that copy, a little beside it, lies on the same side of the bow and bends, turns
// and goes away with it. (The one in the bow's model, TgSecondArrow, went through the middle of the bow and stays hidden)
void DressBow(NiNode* apBody) noexcept
{
    static BSFixedString s_hand("WEAPON"), s_arrow("Arrow:0");
    auto* pHand = apBody ? static_cast<NiNode*>(apBody->GetByName(s_hand)) : nullptr;
    NiAVObject* pFirst = nullptr;
    int arrows = 0;
    for (uint16_t i = 0; pHand && i < pHand->children.length; ++i)
    {
        NiAVObject* pChild = pHand->children[i];
        if (pChild && pChild->GetByName(s_arrow))
        {
            pFirst = pChild;
            ++arrows;
        }
    }
    if (arrows != 1)
        return;
    using TClone = NiAVObject*(NiAVObject*);
    using TAttach = void(NiNode*, NiAVObject*, bool);
    POINTER_SKYRIMSE(TClone, s_clone, 70187);
    NiAVObject* pSecond = s_clone.Get()(pFirst);
    if (!pSecond)
        return;
    // Where a node is in the one above: how it's turned, then the place. In the hand's own measure
    auto* pAt = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(pSecond) + 0x48 + sizeof(Turn));
    for (int i = 0; i < 3; ++i)
        pAt[i] += kBesideFirst[i];
    (*reinterpret_cast<TAttach***>(pHand))[0x35](pHand, pSecond, true);
}

bool IsNocked(const Actor* apActor) noexcept
{
    const uint32_t cState = apActor->actorState.GetAttackState();
    return cState == 9 || cState == 10; // the arrow is on the string, the bow is drawn
}

// Swords look the same from both sides, so the game turns a weapon in the fist as it likes (the left one always, the right one
// with a weapon in each hand and in blows of other mods). Claws have a back and three blades that belong over the knuckles: they
// stay there, whatever the animation does to the node they hang on (29/12: "the claws kinda bend to the right")
void TurnClaw(NiNode* apBody, bool aIsLeft) noexcept
{
    static BSFixedString s_shield("SHIELD"), s_right("WEAPON"), s_held("TgHeld");
    static constexpr Turn kInLeft{{{0.f, 1.f, 0.f}, {0.34202f, 0.f, -0.939693f}, {-0.939693f, 0.f, -0.34202f}}};
    static constexpr Turn kInRight{{{0.f, 1.f, 0.f}, {0.f, 0.f, -1.f}, {-1.f, 0.f, 0.f}}}; // how the skeleton holds a sword at rest
    const Turn& cWanted = aIsLeft ? kInLeft : kInRight;
    auto* pHand = apBody ? static_cast<NiNode*>(apBody->GetByName(aIsLeft ? s_shield : s_right)) : nullptr;
    if (!pHand)
        return;
    const Turn& cNode = TurnOf(pHand);
    Turn turn;
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k)
            turn.M[i][k] = cNode.M[0][i] * cWanted.M[0][k] + cNode.M[1][i] * cWanted.M[1][k] + cNode.M[2][i] * cWanted.M[2][k];
    for (uint16_t i = 0; i < pHand->children.length; ++i)
    {
        NiAVObject* pChild = pHand->children[i];
        if (pChild && pChild->GetByName(s_held))
            TurnOf(pChild) = turn;
    }
}

ImFont* Font() noexcept
{
    for (ImFont* pFont : ImGui::GetIO().Fonts->Fonts)
    {
        if (std::strcmp(pFont->GetDebugName(), kFontName) == 0)
            return pFont;
    }
    return ImGui::GetFont();
}
} // namespace

SpecialAttackService::SpecialAttackService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&SpecialAttackService::OnUpdate>(this);
    m_notifyConnection = aDispatcher.sink<NotifySpecial>().connect<&SpecialAttackService::OnNotify>(this);
    m_spellConnection = aDispatcher.sink<SpellCastEvent>().connect<&SpecialAttackService::OnSpellCast>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&SpecialAttackService::OnDisconnected>(this);
    m_drawConnection = aImgui.OnDraw.connect<&SpecialAttackService::OnDraw>(this);
}

void SpecialStride::Keys(float aSide, float aAhead) noexcept
{
    s_keySide = aSide;
    s_keyAhead = aAhead;
}

bool SpecialStride::Takes() noexcept
{
    return s_strides;
}

bool SpecialAttackService::IsFrozen(const Actor* apActor) noexcept
{
    std::scoped_lock _(s_lock);
    return apActor && s_frozen.count(apActor->formID);
}

bool SpecialAttackService::IsStiff(const Actor* apActor, uint32_t aAction) noexcept
{
    switch (aAction)
    {
    case 0x13004: case 0x13005: case 0x13383: case 0x2E2F6: case 0x2E2F7: case 0x50C96: // attacks of every kind
    case 0x13006: case 0x13008: case 0x959F8: case 0x3B4A7:                              // jump, shout, set off, sprint
        return apActor != PlayerCharacter::Get() && IsFrozen(apActor);
    default: return false;
    }
}

bool SpecialAttackService::IsHeld() noexcept
{
    return s_isInMove || BrawlService::IsBusy() || IsFrozen(PlayerCharacter::Get());
}

void SpecialAttackService::Weigh(const Actor* apVictim, void* apHit) noexcept
{
    if (!apVictim || !apHit)
        return;
    auto& hit = *static_cast<HitData*>(apHit);
    float factor = s_blow.pVictim == apVictim ? s_blow.Factor : 1.f;
    if (hit.hSource)
    {
        TESObjectREFR* pArrow = TESObjectREFR::GetByHandle(hit.hSource);
        if (pArrow && pArrow->baseForm && pArrow->baseForm->formID == Form(kDragonHead))
        {
            factor *= kDragonArrow;
            if (NiNode* pFlame = pArrow->GetNiNode()) // the dragon goes out where it strikes someone (29/12)
                SetShown(pFlame, false);
        }
    }
    if (hit.pWeapon && hit.pWeapon->formID == Form(kClaw))
    {
        const Actor* pBy = Cast<Actor>(TESObjectREFR::GetByHandle(hit.hBy));
        const TESForm* pRight = pBy ? pBy->GetEquippedWeapon(1) : nullptr;
        if (pRight && pRight->formID == hit.pWeapon->formID && IsLeftClaw(pBy))
            factor *= kPairOfClaws;
    }
    {
        std::scoped_lock _(s_lock);
        const auto cIt = s_broken.find(apVictim->formID);
        if (cIt != s_broken.end() && Clock::now() < cIt->second.Until)
            factor *= cIt->second.Factor;
    }
    if (hit.pWeapon && IsLightSword(hit.pWeapon))
    {
        const auto* pBy = TESObjectREFR::GetByHandle(hit.hBy);
        std::scoped_lock _(s_lock);
        if (pBy && s_struck.size() < 16)
            s_struck.emplace_back(pBy->formID, apVictim->formID);
    }
    // A heavy weapon's swing (not the blows of our own special attacks)
    if (hit.pWeapon && (s_blow.pVictim != apVictim || s_blow.IsSwing) && !(hit.Flags & kBashed))
    {
        const uint8_t cMove = MoveOf(hit.pWeapon);
        Actor* pVictim = const_cast<Actor*>(apVictim);
        const bool cIsHammer = !pVictim->GetExtension()->IsPlayer() && hit.Total > 0.f && IsHammer(hit.pWeapon);
        if ((cMove <= SpecialMove::kSmash || cIsHammer) && !pVictim->GetExtension()->IsPlayer())
        {
            if (cMove <= SpecialMove::kSmash)
                factor *= 1.f + kWeakMore * std::clamp((kWeakArmor - ArmorOf(pVictim)) / kWeakArmor, 0.f, 1.f);
            const auto* pBy = TESObjectREFR::GetByHandle(hit.hBy);
            std::scoped_lock _(s_lock);
            if (pBy && !s_blow.IsSwing && s_swung.size() < 16)
                s_swung.push_back({pBy->formID, pVictim->formID, cMove, (hit.Flags & kPowered) != 0, hit.Blocked > 0.f, cIsHammer});
        }
    }
    if (factor == 1.f)
        return;
    hit.Total *= factor;
    hit.Physical *= factor;
}

uint32_t SpecialAttackService::ThrownBy(const void* apHit) noexcept
{
    const auto* pHit = static_cast<const HitData*>(apHit);
    if (!pHit || pHit->Blocked > 0.f || pHit->Total <= 0.f || (pHit->Flags & kBashed) || pHit->hSource || !IsHammer(pHit->pWeapon))
        return 0;
    const TESObjectREFR* pBy = TESObjectREFR::GetByHandle(pHit->hBy);
    return pBy ? pBy->formID : 0;
}

const Actor* SpecialAttackService::HammerBeside(const Actor* apActor) noexcept
{
    const Actor* pBest = nullptr;
    float best = 350.f;
    const auto cLook = [&](Actor* apOne)
    {
        if (!apOne || apOne == apActor || !apOne->GetNiNode() || apOne->IsDead() || !apOne->actorState.IsWeaponDrawn())
            return;
        const float cFar = Far(apOne->position, apActor->position);
        if (cFar < best && IsHammer(apOne->GetEquippedWeapon(1)))
        {
            best = cFar;
            pBest = apOne;
        }
    };
    cLook(PlayerCharacter::Get());
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
        cLook(Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i])));
    return pBest;
}

bool SpecialAttackService::IsOn() const noexcept
{
    return m_world.GetServerSettings().SpecialEnergyPerMinute && m_transport.IsOnline();
}

float SpecialAttackService::Energy() const noexcept
{
    return std::min(100.f, m_energy + std::chrono::duration<float, std::ratio<60>>(Clock::now() - m_energyAt).count() * static_cast<float>(m_world.GetServerSettings().SpecialEnergyPerMinute));
}

void SpecialAttackService::Send(RequestSpecial aRequest) noexcept
{
    m_transport.Send(aRequest);
}

// The one sequence of a model of ours, from its start. The game plays it for a light on a body, for one in the world nobody does
static bool Play(uint8_t* apNode, int aDeep = 0) noexcept
{
    if (!apNode)
        return false;
    // NiObjectNET: its controllers at 0x18, each has the next one at 0x40. 0x24 of a NiObject: itself, if it is a NiControllerManager
    for (auto* pController = *reinterpret_cast<uint8_t**>(apNode + 0x18); pController; pController = *reinterpret_cast<uint8_t**>(pController + 0x40))
    {
        using TAsManager = uint8_t*(void*);
        auto* pManager = reinterpret_cast<TAsManager*>((*reinterpret_cast<void***>(pController))[0x24])(pController);
        void** pSequences = pManager ? *reinterpret_cast<void***>(pManager + 0x50) : nullptr;
        if (!pSequences || !pSequences[0])
            continue;
        using TActivate = bool(void*, uint8_t, bool, float, float, void*, bool);
        POINTER_SKYRIMSE(TActivate, s_activate, 72463);
        s_activate.Get()(pSequences[0], 0, true, 1.f, 0.f, nullptr, false);
        return true;
    }
    NiNode* pNode = reinterpret_cast<NiAVObject*>(apNode)->AsNode();
    for (uint32_t i = 0; pNode && aDeep < 2 && i < pNode->children.length; ++i)
    {
        if (Play(reinterpret_cast<uint8_t*>(pNode->children.data[i]), aDeep + 1))
            return true;
    }
    return false;
}

// A light at a place of the world, as the game itself does it for what a blow throws up. It is gone by itself
bool SpecialAttackService::Break(Actor* apActor, uint8_t aEffect) noexcept
{
    const auto cIt = std::find_if(std::begin(kGrounds), std::end(kGrounds), [&](const Ground& acGround) { return acGround.Effect == aEffect; });
    if (cIt == std::end(kGrounds) || !apActor || !apActor->GetNiNode() || !apActor->parentCell)
        return false;
    KeepGround(cIt->cpModel);
    const auto* pBody = reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(apActor->GetNiNode()) + 0x7C); // how a node is turned in the world, where it is, how large
    using TSpawn = void*(TESObjectCELL*, float, const char*, const float*, const float*, float, uint32_t, NiAVObject*);
    POINTER_SKYRIMSE(TSpawn, s_spawn, 30072);
    void* pEffect = s_spawn.Get()(apActor->parentCell, kShines[aEffect], cIt->cpModel, pBody, pBody + 9, pBody[12], 7, nullptr);
    if (!pEffect)
        return false;
    static_cast<NiRefObject*>(pEffect)->IncRef();
    const auto cNow = Clock::now();
    m_broken.push_back({pEffect, apActor->formID, cNow + std::chrono::milliseconds(static_cast<int64_t>(cIt->StaysAt * 1000.f)), cNow + std::chrono::milliseconds(static_cast<int64_t>(kShines[aEffect] * 1000.f)), false, false, false});
    WatchBroken();
    spdlog::info("Special attack: ground {} breaks at {:.0f} {:.0f} {:.0f}", aEffect, pBody[9], pBody[10], pBody[11]);
    return true;
}

void SpecialAttackService::WatchBroken() noexcept
{
    const auto cNow = Clock::now();
    std::erase_if(m_broken,
        [&](Broken& arOne)
        {
            auto* pObject = *reinterpret_cast<uint8_t**>(static_cast<uint8_t*>(arOne.pEffect) + 0x30); // null while the model is still being fetched
            Actor* pActor = arOne.HasStayed ? nullptr : Cast<Actor>(TESForm::GetById(arOne.Actor));
            if (pActor && pActor->GetNiNode())
            {
                const auto* pBody = reinterpret_cast<const uint8_t*>(pActor->GetNiNode()) + 0x7C;
                std::memcpy(static_cast<uint8_t*>(arOne.pEffect) + 0x50, pBody, 12 * sizeof(float));
                if (pObject)
                    std::memcpy(pObject + 0x48, pBody, 12 * sizeof(float));
            }
            if (pObject && arOne.IsMoving && !arOne.IsShown)
            {
                arOne.IsShown = true;
                *reinterpret_cast<uint32_t*>(pObject + 0xF4) &= ~1u;
            }
            if (pObject && !arOne.IsMoving)
            {
                arOne.IsMoving = true;
                const bool cPlays = Play(pObject);
                spdlog::info("Special attack: the ground's model is there, {:.0f} ms before it's gone, plays {}", std::chrono::duration<float, std::milli>(arOne.Until - cNow).count(), cPlays);
            }
            if (cNow >= arOne.StaysAt && pObject)
                arOne.HasStayed = true;
            if (cNow < arOne.Until)
                return false;
            static_cast<NiRefObject*>(arOne.pEffect)->DecRef();
            return true;
        });
}

// One at a time once somebody is in the world, never let go of again: a few hundred triangles each
void SpecialAttackService::KeepGrounds() noexcept
{
    static size_t s_next = 0;
    static Clock::time_point s_at{};
    const auto cNow = Clock::now();
    if (s_next >= std::size(kGrounds) || cNow < s_at)
        return;
    s_at = cNow + 300ms;
    KeepGround(kGrounds[s_next].cpModel);
    if (++s_next == std::size(kGrounds))
        spdlog::info("Special attack: the grounds' models are loaded");
}

// Hidden, and so is every copy the game makes of it, until its movement runs
void SpecialAttackService::KeepGround(const char* acpModel) noexcept
{
    static std::vector<const char*> s_kept;
    if (std::find(s_kept.begin(), s_kept.end(), acpModel) != s_kept.end())
        return;
    struct Args
    {
        uint32_t Nothing{0};
        uint32_t Detail{3};
        bool Flags[4]{true, false, true, true};
    } args;
    using TDemand = uint32_t(const char*, void**, const Args*);
    POINTER_SKYRIMSE(TDemand, s_demand, 75782);
    void* pModel = nullptr; // counted for us
    const uint32_t cError = s_demand.Get()(acpModel, &pModel, &args);
    if (cError || !pModel)
        return spdlog::warn("Special attack: no model {} ({})", acpModel, cError);
    *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(pModel) + 0xF4) |= 1;
    s_kept.push_back(acpModel);
}

void SpecialAttackService::Swish(Actor* apActor) noexcept
{
    Hear(apActor, kSwing);
    spdlog::info("Leap slash: heavy swing of {:X}, {:.0f} high", apActor ? apActor->formID : 0, apActor ? apActor->position.z : 0.f);
}

void SpecialAttackService::Show(Actor* apActor, uint8_t aEffect) noexcept
{
    if (Break(apActor, aEffect))
        return;
    TESForm* pLight = aEffect < kLightMax ? TESForm::GetById(Form(kFirstLight + aEffect)) : nullptr;
    if (!pLight || !apActor || !apActor->GetNiNode())
        return;
    Hide(apActor->formID, aEffect);
    ModEffectService::PlayHere(pLight, apActor, true);
    m_lights.push_back({apActor->formID, aEffect, Clock::now() + std::chrono::milliseconds(static_cast<int64_t>(kShines[aEffect] * 1000.f))});
}

void SpecialAttackService::Hide(uint32_t aActor, uint8_t aEffect) noexcept
{
    const auto cIt = std::find_if(m_lights.begin(), m_lights.end(), [&](const Light& acLight) { return acLight.Actor == aActor && acLight.Effect == aEffect; });
    if (cIt == m_lights.end())
        return;
    m_lights.erase(cIt);
    ModEffectService::PlayHere(TESForm::GetById(Form(kFirstLight + aEffect)), Cast<TESObjectREFR>(TESForm::GetById(aActor)), false);
}

void SpecialAttackService::Sounds(const Actor* apActor, uint8_t aMove) noexcept
{
    Hush(apActor->formID);
    const auto cNow = Clock::now();
    for (const Heard& cHeard : kHeard)
    {
        if (cHeard.Move == aMove)
            m_cues.push_back({apActor->formID, cNow + std::chrono::milliseconds(static_cast<int64_t>(cHeard.At * 1000.f)), cHeard.What, cHeard.Shake});
    }
}

void SpecialAttackService::Hush(uint32_t aActor) noexcept
{
    std::erase_if(m_cues, [&](const Cue& acCue) { return acCue.Actor == aActor; });
}

// The sound comes from where they stand, so it fades with the way like any of the game's
int32_t SpecialAttackService::Hear(Actor* apActor, uint8_t aSound) noexcept
{
    TESForm* pSound = TESForm::GetById(Form(kFirstSound + aSound));
    return pSound && apActor && apActor->GetNiNode() ? Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pSound, apActor) : 0;
}

// The long boom of a maul's slam, turned down or off while it still plays
void SpecialAttackService::Damp(uint32_t aActor, uint8_t aHow) noexcept
{
    const auto cIt = m_long.find(aActor);
    if (cIt == m_long.end() || !cIt->second)
        return;
    PapyrusService& papyrus = m_world.ctx().at<PapyrusService>();
    // Functions of the game itself belong to nobody
    if (aHow == kFadeLong)
    {
        if (const void* pFunction = papyrus.Get("Sound", "SetInstanceVolume"))
        {
            const PapyrusFunction<void, TESForm, int32_t, float> cQuieter(pFunction);
            cQuieter(nullptr, cIt->second, 0.4f);
        }
        return;
    }
    if (const void* pFunction = papyrus.Get("Sound", "StopInstance"))
    {
        const PapyrusFunction<void, TESForm, int32_t> cStop(pFunction);
        cStop(nullptr, cIt->second);
    }
    m_long.erase(cIt);
}

void SpecialAttackService::WatchCues(Clock::duration aPaused) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    for (size_t i = 0; i < m_cues.size();)
    {
        m_cues[i].At += aPaused;
        if (cNow < m_cues[i].At)
        {
            ++i;
            continue;
        }
        const Cue cCue = m_cues[i];
        m_cues.erase(m_cues.begin() + i);
        Actor* pActor = Cast<Actor>(TESForm::GetById(cCue.Actor));
        if (!pActor || !pActor->GetNiNode() || pActor->IsDead())
            continue;
        if (cCue.Sound == kFadeLong || cCue.Sound == kCutLong)
            Damp(cCue.Actor, cCue.Sound);
        else if (cCue.Sound == kBoomLong || cCue.Sound == kStomp)
            m_long[cCue.Actor] = Hear(pActor, cCue.Sound);
        else if (cCue.Sound != kNoSound)
            Hear(pActor, cCue.Sound);
        const float cFar = Far(pPlayer->position, pActor->position);
        const float cHard = cCue.Shake * std::clamp((kShakeNone - cFar) / (kShakeNone - kShakeFull), 0.f, 1.f);
        const void* pShake = cHard > 0.05f ? m_world.ctx().at<PapyrusService>().Get("Game", "ShakeCamera") : nullptr;
        if (pShake)
        {
            // A function of the game itself belongs to nobody. No source: around this player
            const PapyrusFunction<void, TESForm, TESObjectREFR*, float, float> cShake(pShake);
            cShake(nullptr, nullptr, cHard, 0.2f + 0.5f * cHard);
        }
    }
}

void SpecialAttackService::WatchLooks() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint32_t cClaw = Form(kClaw), cBow = Form(kBow);
    if (!cClaw || !cBow)
        return;
    auto dress = [&](Actor* apActor)
    {
        const TESForm* pRight = apActor->GetEquippedWeapon(1);
        const bool cIsOwn = apActor == pPlayer;
        const bool cIsPair = IsLeftClaw(apActor);
        if (cIsPair || (pRight && pRight->formID == cClaw))
        {
            DressClaws(apActor->GetNiNode(), cIsPair);
            if (cIsOwn)
                DressClaws(OwnBody(pPlayer), cIsPair);
            NiNode* const cBodies[]{apActor->GetNiNode(), cIsOwn ? OwnBody(pPlayer) : nullptr};
            for (NiNode* pBody : cBodies)
            {
                if (cIsPair)
                    TurnClaw(pBody, true);
                if (pRight && pRight->formID == cClaw)
                    TurnClaw(pBody, false);
            }
        }
        else if (pRight && pRight->formID == cBow)
        {
            bool isShown = IsNocked(apActor);
            if (isShown && cIsOwn) // with the last arrow only one flies
            {
                TESForm* pArrow = apActor->GetEquippedAmmo();
                isShown = pArrow && apActor->GetItemCountInInventory(pArrow) >= 2;
            }
            if (isShown)
                DressBow(apActor->GetNiNode());
            if (isShown && cIsOwn)
                DressBow(OwnBody(pPlayer));
        }
    };
    dress(pPlayer);
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != pPlayer && pActor->GetNiNode() && !pActor->IsDead())
            dress(pActor);
    }
}

bool SpecialAttackService::Move(Actor* apActor, uint8_t aMove) noexcept
{
    const SpecialMove& cMove = kSpecialMoves[aMove];
    BSFixedString event(cMove.cpEvent);
    if (!apActor->SendAnimationEvent(&event))
        return false;
    std::erase_if(m_moving, [&](const Moving& acOne) { return acOne.Actor == apActor->formID; });
    m_moving.push_back({apActor->formID, Clock::now() + std::chrono::milliseconds(static_cast<int64_t>((cMove.Seconds - kBackIn) * 1000.f))});
    return true;
}

void SpecialAttackService::OnKey() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!IsOn() || !pPlayer || m_running || m_fall || !pPlayer->actorState.IsWeaponFullyDrawn())
        return;
    const uint8_t cMove = MoveOf(pPlayer->GetEquippedWeapon(1));
    if (cMove >= SpecialMove::kMax)
        return;
    // Paid with the first of the two shots: pressing again only takes the rest back, however little is left
    if (Energy() < kSpecialMoves[cMove].Cost && !(cMove == SpecialMove::kDragonArrows && s_isArmed))
    {
        s_isArmed = false;
        std::scoped_lock _(m_drawLock);
        m_bar.RefusedAt = Clock::now();
        return;
    }
    if (cMove == SpecialMove::kDragonArrows)
    {
        s_isArmed = !s_isArmed; // the next two shots, another press takes them back
        s_shots = 2;
        spdlog::info("Special attack: {} {}", kSpecialMoves[cMove].cpName, s_isArmed ? "with the next two shots" : "called off");
    }
    else if (IsReady(pPlayer) && !pPlayer->actorState.GetAttackState())
        Begin(cMove);
}

bool SpecialAttackService::IsClaws(const TESForm* apWeapon) noexcept
{
    return MoveOf(apWeapon) == SpecialMove::kSliceAndDice;
}

bool SpecialAttackService::IsMoving(uint32_t aActor) noexcept
{
    const auto* pSelf = World::Get().ctx().find<SpecialAttackService>();
    return pSelf && std::any_of(pSelf->m_moving.begin(), pSelf->m_moving.end(), [&](const Moving& acOne) { return acOne.Actor == aActor; });
}

bool SpecialAttackService::IsInMove() noexcept
{
    return s_isInMove;
}

bool SpecialAttackService::IsJumpSlam() noexcept
{
    return s_isJumpSlam;
}

bool SpecialAttackService::StartJumpSlam() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || m_running || m_fall || !m_transport.IsOnline() || !pPlayer->GetNiNode() || pPlayer->IsDead() || !pPlayer->actorState.IsWeaponFullyDrawn() || pPlayer->actorState.IsKnockedDown() ||
        pPlayer->actorState.IsBleedingOut() || IsFrozen(pPlayer) || !HoldsTwoHander(pPlayer))
        return false;
    Flight* pFlight = FlightOf(pPlayer);
    if (!pFlight || (IsStanding(pFlight) && !IsVariable(pPlayer, "bInJumpState")))
        return false;
    if (pPlayer->GetActorValue(ActorValueInfo::kStamina) <= 0.f)
    {
        using TBlink = void(uint32_t);
        POINTER_SKYRIMSE(TBlink, s_blink, 52845);
        s_blink.Get()(ActorValueInfo::kStamina);
        return false;
    }
    const auto cSpeed = SpeedOf(pFlight);
    if (!Move(pPlayer, SpecialMove::kWheelAir))
    {
        spdlog::warn("Ground slam: this body doesn't know {}", kSpecialMoves[SpecialMove::kWheelAir].cpEvent);
        return false;
    }
    if (IsStanding(pFlight)) // the feet touch again already: up at once
    {
        StayInAir(pFlight);
        SetSpeed(pFlight, cSpeed[0], cSpeed[1], kRises);
    }
    World::Get().ctx().at<CombatMovesService>().ForgetJump(pPlayer->formID);
    auto* pCamera = PlayerCamera::Get();
    const bool cIsFirst = pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kFirstPerson;
    if (cIsFirst)
        pCamera->ForceThirdPerson();
    pPlayer->actorValueOwner.ForceCurrent(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kStamina, -kSlamStamina);
    m_fall = Fall{Clock::now(), cSpeed[0], cSpeed[1], cIsFirst};
    s_isInMove = s_isJumpSlam = true;
    RequestSpecial request{};
    request.Kind = RequestSpecial::kStart;
    request.Move = SpecialMove::kWheelAir;
    Send(request);
    spdlog::info("Ground slam: drawn back {:.0f} above the ground, speed {:.0f} {:.0f} {:.0f}", pPlayer->position.z - m_groundZ, cSpeed[0], cSpeed[1], cSpeed[2]);
    return true;
}

void SpecialAttackService::WatchFall(Clock::duration aPaused) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Flight* pFlight = pPlayer->GetNiNode() ? FlightOf(pPlayer) : nullptr;
    if (IsStanding(pFlight))
        m_groundZ = pPlayer->position.z;
    if (!m_fall)
        return;
    m_fall->StartedAt += aPaused;
    if (aPaused != Clock::duration::zero())
        return;
    if (!pFlight || pPlayer->IsDead() || pPlayer->actorState.IsKnockedDown())
        return End();
    const auto cNow = Clock::now();
    const float cPassed = std::chrono::duration<float>(cNow - m_fall->StartedAt).count(), cHigh = pPlayer->position.z - m_groundZ;
    if (!m_fall->IsComing)
    {
        const bool cIsDown = cPassed > 0.1f && IsStanding(pFlight);
        if (!cIsDown && cPassed < kDrawsBack) // hangs there with the weapon behind the back
        {
            StayInAir(pFlight);
            SetSpeed(pFlight, m_fall->X, m_fall->Y, std::min(std::max(SpeedOf(pFlight)[2], kRises * (1.f - cPassed / kDrawsBack)), kRises));
            return;
        }
        if (!cIsDown && cHigh > kFalls * kComesRound && cPassed < 4.f)
        {
            StayInAir(pFlight);
            SetSpeed(pFlight, m_fall->X, m_fall->Y, -kFalls);
            return;
        }
        Move(pPlayer, SpecialMove::kWheelLand);
        Show(pPlayer, LightOf(SpecialMove::kWheelLand));
        Sounds(pPlayer, SpecialMove::kWheelLand);
        m_running = Running{SpecialMove::kWheelLand, cNow, 0, 0, m_fall->WasFirstPerson};
        m_fall->IsComing = true;
        m_fall->StartedAt = cNow;
        RequestSpecial request{};
        request.Kind = RequestSpecial::kStart;
        request.Move = SpecialMove::kWheelLand;
        Send(request);
        spdlog::info("Ground slam: comes down from {:.0f} after {:.2f} s", cHigh, cPassed);
        return;
    }
    if (!IsStanding(pFlight) && cPassed < kLandsBy)
    {
        StayInAir(pFlight);
        // Down just as the weapon is. Where the ground is lower than where they jumped, it takes a moment more
        SetSpeed(pFlight, m_fall->X * 0.6f, m_fall->Y * 0.6f, -std::clamp(cHigh / std::max(kComesRound - cPassed, 0.03f), 500.f, kFalls * 1.3f));
        return;
    }
    m_fall.reset();
    Hold(pPlayer, true);
    if (cPassed > kComesRound) // the strike is when they land, never before
        m_running->StartedAt = cNow - std::chrono::milliseconds(static_cast<int64_t>(kComesRound * 1000.f));
    spdlog::info("Ground slam: lands after {:.2f} s", cPassed);
}

bool SpecialAttackService::Spend(uint8_t aMove) noexcept
{
    if (!IsOn() || m_running || m_fall)
        return false;
    if (Energy() < kSpecialMoves[aMove].Cost)
    {
        std::scoped_lock _(m_drawLock);
        m_bar.RefusedAt = Clock::now();
        return false;
    }
    m_energy = Energy() - kSpecialMoves[aMove].Cost;
    m_energyAt = Clock::now();
    RequestSpecial request{};
    request.Kind = RequestSpecial::kStart;
    request.Move = aMove;
    Send(request);
    spdlog::info("Special attack: {}, {:.0f} left", kSpecialMoves[aMove].cpName, m_energy);
    return true;
}

void SpecialAttackService::Begin(uint8_t aMove) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const SpecialMove& cMove = kSpecialMoves[aMove];
    auto* pCamera = PlayerCamera::Get();
    const bool cIsFirst = pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kFirstPerson;
    if (!Move(pPlayer, aMove))
    {
        spdlog::warn("Special attack: this body doesn't know {}", cMove.cpEvent);
        return;
    }
    // The claws' movement is there for one's own eyes too (the scimitar cuts with its first part), the others only from outside
    const bool cIsSeen = aMove == SpecialMove::kSliceAndDice || aMove == SpecialMove::kSever || aMove == SpecialMove::kLash;
    const bool cStays = cIsFirst && aMove == SpecialMove::kIceBarrage; // the game's own cast of the hands is what they see (31/12)
    const bool cLeave = cIsFirst && !cIsSeen && !cStays;
    if (cLeave)
        pCamera->ForceThirdPerson(); // or they'd see nothing of it
    m_energy = Energy() - cMove.Cost;
    m_energyAt = Clock::now();
    m_running = Running{aMove, Clock::now(), 0, 0, cLeave};
    s_isInMove = true;
    // The claws and the scimitar cut fast: they keep the mouse, the game's hold would take it (29/12: "remove mouse lock")
    if (!cIsSeen && !cStays && !(aMove == SpecialMove::kJudgement && WantsAhead()))
        Hold(pPlayer, true);
    Show(pPlayer, LightOf(aMove));
    Sounds(pPlayer, aMove);
    RequestSpecial request{};
    request.Kind = RequestSpecial::kStart;
    request.Move = aMove;
    Send(request);
    spdlog::info("Special attack: {}, {:.0f} left", cMove.cpName, m_energy);
}

void SpecialAttackService::End() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cWasFirst = (m_running && m_running->WasFirstPerson) || (m_fall && m_fall->WasFirstPerson);
    m_running.reset();
    m_fall.reset();
    s_isInMove = s_isJumpSlam = false;
    if (!pPlayer)
        return;
    if (!IsFrozen(pPlayer))
        Hold(pPlayer, false);
    if (cWasFirst && !pPlayer->IsDead())
        PlayerCamera::Get()->ForceFirstPerson();
}

// A sword of light landed: now and then the lightning answers. The game of whoever swung it decides, so it is decided once
void SpecialAttackService::WatchStruck() noexcept
{
    std::vector<std::pair<uint32_t, uint32_t>> struck;
    {
        std::scoped_lock _(s_lock);
        struck.swap(s_struck);
    }
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    for (const auto& [cBy, cAt] : struck)
    {
        Actor* pBy = Cast<Actor>(TESForm::GetById(cBy));
        Actor* pVictim = Cast<Actor>(TESForm::GetById(cAt));
        if (!pBy || !pVictim || !pVictim->GetNiNode() || pVictim->IsDead() || !m_transport.IsOnline() || (pBy != pPlayer && !pBy->GetExtension()->IsLocal()))
            continue;
        if (cNow < m_zapAt[cBy] || std::uniform_real_distribution<float>(0.f, 1.f)(m_random) >= kZapChance)
            continue;
        const auto cById = ServerIdOf(pBy), cAtId = ServerIdOf(pVictim);
        if (!cById || !cAtId)
            continue;
        m_zapAt[cBy] = cNow + kZapAgain;
        Show(pVictim, kZapLight);
        Hear(pVictim, kThunder);
        const float cTaken = pVictim->GetExtension()->IsRemotePlayer() ? 0.f : Bleed(pBy, pVictim, kZapDamage); // a player's own game does theirs
        spdlog::info("Sword of light: lightning on {:X}, takes {:.0f}", cAt, cTaken);
        RequestSpecial request{};
        request.Kind = RequestSpecial::kZap;
        request.ById = *cById;
        request.TargetId = *cAtId;
        request.Amount = static_cast<uint32_t>(kZapDamage);
        Send(request);
    }
}

// Knocked over here, and in everybody else's game
void SpecialAttackService::KnockAll(Actor* apBy, Actor* apVictim, uint8_t aHow) noexcept
{
    const auto cNow = Clock::now();
    if (!CanBeKnocked(apVictim))
        return;
    if (aHow != kStaggered) // nobody is thrown about without end
    {
        auto& again = m_knockedAt[apVictim->formID];
        if (cNow < again)
            return;
        again = cNow + kNotAgain;
    }
    Knock(apVictim, apBy, aHow);
    const auto cById = ServerIdOf(apBy), cAtId = ServerIdOf(apVictim);
    if (!cById || !cAtId)
        return;
    RequestSpecial request{};
    request.Kind = RequestSpecial::kKnock;
    request.ById = *cById;
    request.TargetId = *cAtId;
    request.Amount = aHow;
    Send(request);
}

// The heavy blade goes on through: up to two more that stand in the swing are cut, and go over if they wear little
void SpecialAttackService::CutOn(Actor* apBy, Actor* apFirst, bool aIsPower, bool aIsHammer) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    ProcessLists* const pLists = ProcessLists::Get();
    const auto cNow = Clock::now();
    std::vector<std::pair<float, Actor*>> found;
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == apBy || pActor == apFirst || !pActor->GetNiNode() || pActor->IsDead() || pActor->IsDisabled() || pActor->GetExtension()->IsPlayer() || DragonbornService::IsPeace(apBy, pActor))
            continue;
        if (apBy == pPlayer && Ask<bool>("Actor", "IsPlayerTeammate", false, static_cast<const Actor*>(pActor)))
            continue;
        const float cUp = pActor->position.z - apBy->position.z;
        if (cUp > 150.f || cUp < -150.f || Far(apBy->position, pActor->position) - Width(pActor) > kCutReach || std::abs(Beside(apBy, pActor->position)) > kCutFront)
            continue;
        const auto cHit = m_hitAt.find(pActor->formID); // this swing has met them already
        if ((cHit != m_hitAt.end() && cNow - cHit->second < 300ms) || !IsEnemy(pActor, apBy))
            continue;
        found.emplace_back(Far(apFirst->position, pActor->position), pActor);
    }
    std::sort(found.begin(), found.end(), [](const auto& acOne, const auto& acOther) { return acOne.first < acOther.first; });
    for (size_t i = 0; i < found.size() && i < kCutOn.size(); ++i)
    {
        Actor* pNext = found[i].second;
        const bool cGuards = IsVariable(pNext, "IsBlocking");
        const bool cWearsLittle = ArmorOf(pNext) < kWeakArmor * 1.5f;
        const float cTaken = Hit(apBy, pNext, kCutOn[i] * (aIsPower ? kPowerCut : 1.f), false, true);
        spdlog::info("Heavy blade: goes on into {:X}, takes {:.0f}", pNext->formID, cTaken);
        KnockAll(apBy, pNext, (cWearsLittle || aIsHammer) && !cGuards ? kDown : kStaggered);
    }
}

// What a swing that landed does beyond its damage
void SpecialAttackService::WatchSwung() noexcept
{
    std::vector<Swung> swung;
    {
        std::scoped_lock _(s_lock);
        swung.swap(s_swung);
    }
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    for (const Swung& cOne : swung)
        m_hitAt[cOne.At] = cNow;
    // Whoever lies on the ground is left alone until they have been up for a while
    for (auto it = m_knockedAt.begin(); it != m_knockedAt.end();)
    {
        const Actor* pLies = cNow < it->second + 10s ? Cast<Actor>(TESForm::GetById(it->first)) : nullptr;
        if (!pLies)
        {
            it = m_knockedAt.erase(it);
            continue;
        }
        if (cNow < it->second && pLies->actorState.IsKnockedDown())
            it->second = cNow + kNotAgain;
        ++it;
    }
    for (const Swung& cOne : swung)
    {
        Actor* pBy = Cast<Actor>(TESForm::GetById(cOne.By));
        Actor* pVictim = Cast<Actor>(TESForm::GetById(cOne.At));
        if (!pBy || !pVictim || !pVictim->GetNiNode() || !m_transport.IsOnline() || (pBy != pPlayer && !pBy->GetExtension()->IsLocal()))
            continue;
        spdlog::info("Heavy blow: {:X} on {:X}, power {}, blocked {}, armor {:.0f}", cOne.By, cOne.At, cOne.IsPower, cOne.IsBlocked, ArmorOf(pVictim));
        auto& again = m_cutAt[cOne.By];
        if (!cOne.IsBlocked && cNow >= again && cOne.Move <= SpecialMove::kSmash)
        {
            again = cNow + kCutAgain;
            CutOn(pBy, pVictim, cOne.IsPower, cOne.IsHammer);
        }
        if (pVictim->IsDead())
            continue;
        const float cRoll = std::uniform_real_distribution<float>(0.f, 1.f)(m_random);
        if (cOne.IsHammer && !cOne.IsBlocked)
        {
            KnockAll(pBy, pVictim, kDown);
            continue;
        }
        if (cOne.Move > SpecialMove::kSmash)
            continue;
        if (cOne.IsBlocked)
        {
            if (cOne.IsPower || cRoll < kBreakChance)
                KnockAll(pBy, pVictim, kGuardBroken);
            else if (cOne.Move == SpecialMove::kSmash) // the maul shakes them through any guard
                KnockAll(pBy, pVictim, kStaggered);
            continue;
        }
        const float cChance = (cOne.IsPower ? kDownPower : kDownChance) * (ArmorOf(pVictim) >= kHeavyArmor ? 0.5f : 1.f);
        KnockAll(pBy, pVictim, cRoll < cChance ? kDown : kStaggered);
    }
}

void SpecialAttackService::Crack(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    Show(apActor, kSlamLight);
    Hear(apActor, kBash);
    Hear(apActor, kBlunt);
    m_cues.push_back({apActor->formID, cNow, kNoSound, 0.7f});
    m_cues.push_back({apActor->formID, cNow + kUntilBurst - kBoomBefore, kBoomShort, 0.f});
    m_cues.push_back({apActor->formID, cNow + kUntilBurst, kNoSound, 0.95f});
}

void SpecialAttackService::CrackAll(PlayerCharacter* apPlayer) noexcept
{
    Crack(apPlayer);
    if (const auto cById = ServerIdOf(apPlayer))
    {
        RequestSpecial request{};
        request.Kind = RequestSpecial::kKnock;
        request.ById = request.TargetId = *cById;
        request.Amount = kSlammed;
        Send(request);
    }
}

// A jumping blow with one of the heavy ones strikes the ground, and it bursts: everybody there without a guard goes down
void SpecialAttackService::WatchSlam() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint8_t cMove = MoveOf(pPlayer->GetEquippedWeapon(1));
    if (cMove > SpecialMove::kSmash || m_running || m_fall || pPlayer->IsDead() || !m_transport.IsOnline())
    {
        m_isAirSwing = false;
        return;
    }
    if (IsVariable(pPlayer, "bInJumpState"))
    {
        if (pPlayer->actorState.GetAttackState())
            m_isAirSwing = true;
        return;
    }
    if (!m_isAirSwing)
        return;
    m_isAirSwing = false;
    const auto cNow = Clock::now();
    if (cNow < m_slamAt || pPlayer->actorState.IsKnockedDown())
        return;
    m_slamAt = cNow + 1500ms;
    CrackAll(pPlayer);
    m_burst = Burst{cNow + kUntilBurst, pPlayer->position.x + std::sin(pPlayer->rotation.z) * kSlamAhead, pPlayer->position.y + std::cos(pPlayer->rotation.z) * kSlamAhead, cMove};
}

void SpecialAttackService::WatchBurst(Clock::duration aPaused) noexcept
{
    if (!m_burst)
        return;
    m_burst->At += aPaused;
    if (Clock::now() < m_burst->At)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const Burst cBurst = *m_burst;
    m_burst.reset();
    if (pPlayer->IsDead() || !m_transport.IsOnline())
        return;
    const uint8_t cMove = cBurst.Move;
    NiPoint3 middle = pPlayer->position;
    middle.x = cBurst.X;
    middle.y = cBurst.Y;
    std::vector<Actor*> found;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            const float cUp = apActor->position.z - pPlayer->position.z;
            if (cUp < 150.f && cUp > -150.f && !apActor->GetExtension()->IsPlayer() && Far(middle, apActor->position) - Width(apActor) <= kSlamWide && IsEnemy(apActor, pPlayer))
                found.push_back(apActor);
        });
    for (size_t i = 0; i < found.size() && i < kMostArea; ++i)
    {
        Actor* pVictim = found[i];
        const bool cGuards = IsVariable(pVictim, "IsBlocking");
        if (!cGuards)
        {
            const float cTaken = Hit(pPlayer, pVictim, kSlamDamage, false, true);
            spdlog::info("Ground slam: takes {:.0f} from {:X}", cTaken, pVictim->formID);
            KnockAll(pPlayer, pVictim, cMove >= SpecialMove::kPowerstab ? kDown : kKneel);
        }
        else if (cMove == SpecialMove::kSmash)
            KnockAll(pPlayer, pVictim, kStaggered);
    }
}

void SpecialAttackService::Strike(const Running& acRunning, uint8_t aBlow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const SpecialMove& cMove = kSpecialMoves[acRunning.Move];
    const SpecialMove::Blow& cBlow = cMove.Hits[aBlow];
    if (acRunning.Move == SpecialMove::kWheelLand && !aBlow)
        CrackAll(pPlayer);
    // Where a bursting blow has its middle
    NiPoint3 middle = pPlayer->position;
    middle.x += std::sin(pPlayer->rotation.z) * cBlow.Ahead;
    middle.y += std::cos(pPlayer->rotation.z) * cBlow.Ahead;
    std::vector<std::pair<float, Actor*>> found;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            const float cFar = Far(pPlayer->position, apActor->position) - Width(apActor), cUp = apActor->position.z - pPlayer->position.z;
            if (cUp > 150.f || cUp < -150.f - Height(apActor))
                return;
            const float cBeside = std::abs(Beside(pPlayer, apActor->position));
            if (cBlow.Cone > 0.f) // the fan: whoever stands in it
            {
                if (cFar > cBlow.Area || (cBeside > cBlow.Cone && cFar > 30.f))
                    return;
            }
            else if (cBlow.Area > 0.f) // the burst: enemies all around its middle, anybody only where the weapon itself comes down
            {
                if (Far(middle, apActor->position) - Width(apActor) > cBlow.Area)
                    return;
                const bool cIsMet = apActor->formID == acRunning.Target || (cBeside <= kInFront && cFar <= cMove.Reach * 0.5f) || apActor->GetExtension()->IsRemotePlayer();
                if (!cIsMet && !IsEnemy(apActor, pPlayer))
                    return;
            }
            // Who stands right there or in front is struck, whoever that is. Behind the back only enemies
            else if (cFar > cMove.Reach || (cBeside > kInFront && cFar > 30.f && !(cMove.Most > 1 && IsEnemy(apActor, pPlayer))))
                return;
            found.emplace_back(cFar + cBeside * 80.f - (apActor->formID == acRunning.Target ? 1000.f : 0.f), apActor);
        });
    std::sort(found.begin(), found.end(), [](const auto& acOne, const auto& acOther) { return acOne.first < acOther.first; });
    const size_t cMost = cBlow.Area > 0.f ? std::max(cMove.Most, kMostArea) : cMove.Most;
    if (found.size() > cMost)
        found.resize(cMost);
    if (m_running && !found.empty())
        m_running->Target = found.front().second->formID;

    for (const auto& [cScore, pVictim] : found)
    {
        const auto cId = ServerIdOf(pVictim);
        RequestSpecial request{};
        request.Move = acRunning.Move;
        request.Blow = aBlow;
        request.TargetId = cId.value_or(0);
        if (pVictim->GetExtension()->IsRemotePlayer())
        {
            request.Kind = RequestSpecial::kStrike;
            if (cId)
                Send(request);
            continue;
        }
        const uint32_t cForm = pVictim->formID;
        const bool cGuards = IsVariable(pVictim, "IsBlocking");
        const float cTaken = Hit(pPlayer, pVictim, cBlow.Damage, cBlow.IsLeft && IsLeftClaw(pPlayer));
        spdlog::info("Special attack: {} blow {} takes {:.0f} from {:X}", cMove.cpName, aBlow + 1, cTaken, cForm);
        request.Kind = RequestSpecial::kLanded;
        request.Amount = static_cast<uint32_t>(std::lround(cTaken));
        if (cId && (request.Amount || acRunning.Move == SpecialMove::kSever))
            Send(request);
        // The ground comes up (godswords: to their knees; two-hander and maul: off their feet)
        const bool cIsWheel = acRunning.Move == SpecialMove::kSmash || acRunning.Move == SpecialMove::kWheelLand;
        if (cBlow.Area > 0.f && (acRunning.Move <= SpecialMove::kSmash || cIsWheel) && !pVictim->IsDead())
        {
            if (cIsWheel) // the weapon shakes them, the burst throws them
                KnockAll(pPlayer, pVictim, aBlow && !cGuards ? kDown : kStaggered);
            else if (acRunning.Move == SpecialMove::kIceCleave)
                KnockAll(pPlayer, pVictim, cGuards ? kStaggered : kHurled); // the stab into the ground hurls them back (30/12)
            else if (!cGuards)
                KnockAll(pPlayer, pVictim, acRunning.Move >= SpecialMove::kPowerstab ? kDown : kKneel);
        }
    }
}

void SpecialAttackService::OnSpellCast(const SpellCastEvent& acEvent) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !IsOn() || m_running || m_fall || !acEvent.pCaster || acEvent.pCaster->pCasterActor != pPlayer || !acEvent.SpellId || acEvent.SpellId != Form(kBarrage))
        return;
    // Whoever is closest to where they look
    const float cUp = -pPlayer->rotation.x;
    float best = kAims;
    uint32_t target = 0;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            const float cFar = Far(pPlayer->position, apActor->position);
            if (cFar > kFarAim)
                return;
            const float cPitch = std::atan2(apActor->position.z + Height(apActor) * 0.55f - pPlayer->position.z - 115.f, std::max(cFar, 1.f));
            // A wide one, or one close by, is harder to miss
            const float cOff = std::hypot(Beside(pPlayer, apActor->position), cPitch - cUp) - std::atan2(Width(apActor), std::max(cFar, 1.f));
            if (cOff < best && Ask<bool, Actor, TESObjectREFR*>("Actor", "HasLOS", true, static_cast<const Actor*>(pPlayer), static_cast<TESObjectREFR*>(apActor)))
            {
                best = cOff;
                target = apActor->formID;
            }
        });
    Begin(SpecialMove::kIceBarrage);
    if (m_running)
        m_running->Target = target;
    spdlog::info("Special attack: Ice Barrage at {:X}", target);
}

void SpecialAttackService::Shatter(const Running& acRunning) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Actor* pFirst = Cast<Actor>(TESForm::GetById(acRunning.Target));
    if (!acRunning.Target || !pFirst || !pFirst->GetNiNode() || pFirst->IsDead())
        return;
    const SpecialMove& cMove = kSpecialMoves[SpecialMove::kIceBarrage];
    std::vector<Actor*> found{pFirst};
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            if (apActor != pFirst && found.size() < cMove.Most && Far(pFirst->position, apActor->position) - Width(apActor) < kIceReach && std::abs(pFirst->position.z - apActor->position.z) < 200.f &&
                !apActor->GetExtension()->IsRemotePlayer() && IsEnemy(apActor, pPlayer))
                found.push_back(apActor);
        });
    for (Actor* pVictim : found)
    {
        const auto cId = ServerIdOf(pVictim);
        if (!cId)
            continue;
        RequestSpecial request{};
        request.Move = SpecialMove::kIceBarrage;
        request.TargetId = *cId;
        request.Kind = RequestSpecial::kStrike;
        if (!pVictim->GetExtension()->IsRemotePlayer())
        {
            CastIce(pPlayer, pVictim);
            request.Kind = RequestSpecial::kLanded;
        }
        Send(request);
    }
    spdlog::info("Special attack: the ice reaches {}", found.size());
}

void SpecialAttackService::OnFlight(const TESObjectREFR* apProjectile, uint32_t aHandle) noexcept
{
    if (!apProjectile || !aHandle || !apProjectile->baseForm || apProjectile->baseForm->formID != Form(kDragonHead))
        return;
    DragonFlight flight{aHandle};
    flight.At = apProjectile->position;
    std::scoped_lock _(s_lock);
    s_dragons.push_back(flight);
}

// The dragons go out at the first thing they touch: the ground, a wall, a tree. Otherwise they bounced off stone and tumbled on
static void WatchFlights() noexcept
{
    constexpr auto kRest = std::chrono::milliseconds(60), kNeverLeft = std::chrono::milliseconds(3000);
    constexpr float kStill = 1.f;
    Vector<DragonFlight> flights;
    {
        std::scoped_lock _(s_lock);
        if (s_dragons.empty())
            return;
        flights.swap(s_dragons);
    }
    const auto cNow = Clock::now();
    for (size_t i = 0; i < flights.size();)
    {
        DragonFlight& flight = flights[i];
        TESObjectREFR* pArrow = TESObjectREFR::GetByHandle(flight.Handle);
        bool isOver = !pArrow || !pArrow->baseForm || pArrow->baseForm->formID != Form(kDragonHead);
        if (!isOver)
        {
            constexpr size_t kImpacts = 0xA0; // Projectile, 1.7.104: the list of what it has struck, the first one lies in the list itself
            const bool cHasStruck = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(pArrow) + kImpacts) != nullptr;
            const NiPoint3 cAt = pArrow->position;
            const float cX = cAt.x - flight.At.x, cY = cAt.y - flight.At.y, cZ = cAt.z - flight.At.z;
            if (!cHasStruck && cX * cX + cY * cY + cZ * cZ > kStill * kStill)
            {
                flight.At = cAt;
                flight.HasFlown = true;
                flight.MovedAt = cNow;
            }
            else if (cHasStruck || cNow - flight.MovedAt > (flight.HasFlown ? kRest : kNeverLeft))
            {
                if (NiNode* pDragon = pArrow->GetNiNode())
                    SetShown(pDragon, false);
                spdlog::info("Special attack: a dragon goes out where it {}, {:.0f} {:.0f} {:.0f}", cHasStruck ? "struck" : "came to rest", cAt.x, cAt.y, cAt.z);
                isOver = true;
            }
        }
        if (isOver)
            flights.erase(flights.begin() + i);
        else
            ++i;
    }
    std::scoped_lock _(s_lock); // new ones may have come meanwhile
    s_dragons.insert(s_dragons.end(), flights.begin(), flights.end());
}

bool SpecialAttackService::OnShot(Actor* apShooter, const TESForm* apWeapon, TESForm* apArrow, TESForm*& arDragon) noexcept
{
    arDragon = nullptr;
    if (!apWeapon || !apArrow || apWeapon->formID != Form(kBow) || !World::Get().GetServerSettings().SpecialEnergyPerMinute)
        return false;
    if (apShooter != PlayerCharacter::Get())
        return true;
    if (s_isArmed)
    {
        const bool cIsFirst = s_shots.fetch_sub(1) >= 2;
        if (!cIsFirst)
            s_isArmed = false;
        arDragon = TESForm::GetById(Form(kDragonHead));
        World::Get().GetRunner().Queue(
            [cIsFirst]()
            {
                auto& self = World::Get().ctx().at<SpecialAttackService>();
                if (!cIsFirst) // paid and told to the server already
                {
                    if (const PlayerCharacter* pOwn = PlayerCharacter::Get())
                        self.Sounds(pOwn, SpecialMove::kDragonArrows);
                    return;
                }
                self.m_energy = self.Energy() - kSpecialMoves[SpecialMove::kDragonArrows].Cost;
                self.m_energyAt = Clock::now();
                RequestSpecial request{};
                request.Kind = RequestSpecial::kStart;
                request.Move = SpecialMove::kDragonArrows;
                self.Send(request);
                if (const PlayerCharacter* pOwn = PlayerCharacter::Get())
                    self.Sounds(pOwn, SpecialMove::kDragonArrows);
            });
    }
    // The second one is taken out of the quiver too
    const bool cIsDouble = apShooter->GetItemCountInInventory(apArrow) >= 2;
    spdlog::info("Special attack: the dark bow shoots {}{}", cIsDouble ? "two arrows" : "the last arrow", arDragon ? ", dragons" : "");
    if (!cIsDouble)
        return false;
    World::Get().GetRunner().Queue(
        [cId = apArrow->formID]()
        {
            PlayerCharacter* pPlayer = PlayerCharacter::Get();
            TESForm* pArrow = TESForm::GetById(cId);
            if (pPlayer && pArrow && pPlayer->GetItemCountInInventory(pArrow) > 0)
                pPlayer->RemoveItem(static_cast<TESBoundObject*>(pArrow), 1, ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
        });
    return true;
}

void SpecialAttackService::OnNotify(const NotifySpecial& acMessage) noexcept
{
    if (acMessage.Kind == NotifySpecial::kEnergy)
    {
        m_energy = static_cast<float>(acMessage.Amount) / 10.f;
        m_energyAt = Clock::now();
        return;
    }
    if (acMessage.Move >= SpecialMove::kMax)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const SpecialMove& cMove = kSpecialMoves[acMessage.Move];
    Actor* pBy = Utils::GetByServerId<Actor>(acMessage.ById);
    Actor* pTarget = acMessage.TargetId ? Utils::GetByServerId<Actor>(acMessage.TargetId) : nullptr;
    const auto cNow = Clock::now();
    RequestSpecial request{};
    request.Move = acMessage.Move;
    request.Blow = acMessage.Blow;
    request.TargetId = acMessage.TargetId;
    request.ById = acMessage.ById;

    switch (acMessage.Kind)
    {
    case NotifySpecial::kStart:
    {
        if (acMessage.Move == SpecialMove::kDragonArrows && pBy && pBy != pPlayer)
            Sounds(pBy, acMessage.Move);
        if (!cMove.cpEvent || !pBy || !pBy->GetNiNode() || pBy->IsDead() || pBy == pPlayer)
            break;
        if (acMessage.Move == SpecialMove::kWheelAir || acMessage.Move == SpecialMove::kWheelLand)
            World::Get().ctx().at<CombatMovesService>().ForgetJump(pBy->formID);
        const bool cPlays = Move(pBy, acMessage.Move);
        Show(pBy, LightOf(acMessage.Move));
        Sounds(pBy, acMessage.Move);
        spdlog::info("Special attack: {:X} does {}, animation {}", pBy->formID, cMove.cpName, cPlays);
        break;
    }
    case NotifySpecial::kStrike: // this player is hit
    {
        if (!pBy || !pBy->GetNiNode() || pTarget != pPlayer || !pPlayer || pPlayer->IsDead() || !m_world.GetServerSettings().PvpEnabled)
            break;
        if (CombatMovesService::IsUntouchable(pPlayer))
        {
            spdlog::info("Special attack: {} went past", cMove.cpName);
            break;
        }
        request.Kind = RequestSpecial::kLanded;
        if (acMessage.Move == SpecialMove::kIceBarrage)
            CastIce(pBy, pPlayer);
        else if (acMessage.Blow < cMove.Blows)
        {
            const auto& cBlow = cMove.Hits[acMessage.Blow];
            request.Amount = static_cast<uint32_t>(std::lround(Hit(pBy, pPlayer, cBlow.Damage, cBlow.IsLeft && IsLeftClaw(pBy))));
            if (!request.Amount && acMessage.Move != SpecialMove::kSever)
                break;
        }
        spdlog::info("Special attack: {} of {:X} takes {}", cMove.cpName, pBy->formID, request.Amount);
        Send(request);
        break;
    }
    case NotifySpecial::kHeal:
        if (!pBy)
            break;
        if (acMessage.Move == SpecialMove::kLash)
        {
            Show(pBy, kBloodHealed);
            if (pBy == pPlayer)
                Restore(pPlayer, ActorValueInfo::kStamina, static_cast<float>(acMessage.Amount));
            break;
        }
        Show(pBy, acMessage.Move == SpecialMove::kSacrifice ? kBloodHealed : kHealed);
        if (acMessage.Move == SpecialMove::kSacrifice)
            Hear(pBy, kSoulTrap);
        if (pBy == pPlayer)
        {
            Restore(pPlayer, ActorValueInfo::kHealth, static_cast<float>(acMessage.Amount));
            Restore(pPlayer, ActorValueInfo::kMagicka, static_cast<float>(acMessage.More));
        }
        break;
    case NotifySpecial::kFreeze:
    {
        if (!pTarget || !pTarget->GetNiNode() || pTarget->IsDead() || IsDragon(pTarget) || Ask<bool>("Actor", "IsOnMount", false, static_cast<const Actor*>(pTarget)))
            break;
        const bool cIsSolid = CanBeKnocked(pTarget);
        // the last four seconds of it lie on the ground, getting up starts when it is over
        const uint32_t cStands = acMessage.Ms > kLiesMs + 1000 ? acMessage.Ms - kLiesMs : acMessage.Ms;
        {
            std::scoped_lock _(s_lock);
            s_frozen[pTarget->formID] = {cNow + std::chrono::milliseconds(acMessage.Ms), cNow, cIsSolid, cNow + std::chrono::milliseconds(cStands), false};
        }
        if (pTarget != pPlayer) // whatever they were in the middle of: a blow would carry them on
        {
            BSFixedString stop("attackStop"), stand("moveStop");
            pTarget->SendAnimationEvent(&stop);
            pTarget->SendAnimationEvent(&stand);
        }
        Crust(pTarget, static_cast<float>(cIsSolid ? cStands : acMessage.Ms) / 1000.f);
        Show(pTarget, kIce);
        if (cIsSolid)
            Stiffen(pTarget, true);
        if (cNow - m_iceAt > kIceAgain)
        {
            m_iceAt = cNow;
            Hear(pTarget, kIcicle);
        }
        if (pTarget == pPlayer)
            Utils::ShowHudMessage("You are frozen in place!");
        spdlog::info("Special attack: {:X} is frozen for {} ms, {}", pTarget->formID, acMessage.Ms, cIsSolid ? "solid" : "on their feet");
        break;
    }
    case NotifySpecial::kBreak:
    {
        if (!pTarget)
            break;
        if (acMessage.Move == SpecialMove::kLash)
        {
            if (!pTarget->GetNiNode() || pTarget->IsDead())
                break;
            Show(pTarget, kArmorBreaks);
            if (pTarget == pPlayer || !pTarget->GetExtension()->IsRemote()) // the game that they belong to takes it
                pTarget->actorValueOwner.ForceCurrent(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kStamina, -std::min(static_cast<float>(acMessage.Amount), std::max(0.f, pTarget->GetActorValue(ActorValueInfo::kStamina))));
            if (pTarget == pPlayer)
                Utils::ShowHudMessage("The whip drains your stamina!");
            spdlog::info("Special attack: {:X} loses {} stamina", pTarget->formID, acMessage.Amount);
            break;
        }
        if (acMessage.Move == SpecialMove::kSever)
        {
            if (!pTarget->GetNiNode() || pTarget->IsDead() || IsDragon(pTarget) || Ask<bool>("Actor", "IsOnMount", false, static_cast<const Actor*>(pTarget)))
                break;
            Sever(pTarget, acMessage.Ms);
            Show(pTarget, kArmorBreaks);
            if (pTarget == pPlayer)
                Utils::ShowHudMessage("Your guard is broken!");
            spdlog::info("Special attack: {:X} is severed for {} ms", pTarget->formID, acMessage.Ms);
            break;
        }
        {
            std::scoped_lock _(s_lock);
            s_broken[pTarget->formID] = {cNow + std::chrono::milliseconds(acMessage.Ms), 1.f + static_cast<float>(acMessage.Amount) / 100.f};
        }
        Show(pTarget, kArmorBreaks);
        if (pTarget == pPlayer)
            Utils::ShowHudMessage("Your armor is broken for a minute!");
        break;
    }
    case NotifySpecial::kZap:
    {
        if (!pTarget || !pTarget->GetNiNode() || pTarget->IsDead())
            break;
        Show(pTarget, kZapLight);
        if (acMessage.Amount) // from a sword: its own thunder, and a player's own game does the harm
        {
            Hear(pTarget, kThunder);
            if (pTarget == pPlayer && pBy && (!pBy->GetExtension()->IsRemotePlayer() || m_world.GetServerSettings().PvpEnabled))
                Bleed(pBy, pPlayer, static_cast<float>(acMessage.Amount));
        }
        break;
    }
    case NotifySpecial::kKnock: // a heavy blow in somebody else's game
        if (acMessage.Amount == kSlammed && pBy && pBy->GetNiNode())
        {
            Crack(pBy);
        }
        else if (pTarget && acMessage.Amount >= kStaggered && (acMessage.Amount <= kGuardBroken || acMessage.Amount == kHurled))
            Knock(pTarget, pBy, static_cast<uint8_t>(acMessage.Amount));
        break;
    case NotifySpecial::kMark:
        if (!pTarget)
            break;
        std::erase_if(m_cues, [&](const Cue& acCue) { return acCue.Actor == pTarget->formID && acCue.Sound == kBite; });
        if (acMessage.Ms)
        {
            Show(pTarget, kMark);
            m_cues.push_back({pTarget->formID, cNow + std::chrono::milliseconds(kBloodMarkMs) - kBiteLoud, kBite, 0.f}); // when it bursts
        }
        else
            Hide(pTarget->formID, kMark);
        if (pTarget == pPlayer && acMessage.Ms)
            Utils::ShowHudMessage("A mark of blood! Get away from whoever struck you!");
        break;
    case NotifySpecial::kBleed: // this game deals it
        if (!pBy || !pTarget || !pTarget->GetNiNode() || pTarget->IsDead())
            break;
        request.Kind = RequestSpecial::kBled;
        request.Amount = static_cast<uint32_t>(std::lround(Bleed(pBy, pTarget, static_cast<float>(acMessage.Amount))));
        spdlog::info("Special attack: the mark takes {} from {:X}", request.Amount, pTarget->formID);
        Send(request);
        break;
    default: break;
    }
}

void SpecialAttackService::WatchIce() noexcept
{
    const auto cNow = Clock::now();
    std::vector<std::pair<uint32_t, bool>> thawed;
    std::vector<Actor*> hold;
    std::vector<Actor*> falls;
    {
        std::scoped_lock _(s_lock);
        std::erase_if(s_broken, [&](const auto& acOne) { return cNow >= acOne.second.Until; });
        std::erase_if(s_frozen,
            [&](auto& aOne)
            {
                Actor* pActor = Cast<Actor>(TESForm::GetById(aOne.first));
                if (cNow >= aOne.second.Until || !pActor || !pActor->GetNiNode() || pActor->IsDead())
                {
                    thawed.emplace_back(aOne.first, aOne.second.IsSolid);
                    return true;
                }
                if (aOne.second.IsSolid && !aOne.second.HasFallen && cNow >= aOne.second.Falls)
                {
                    aOne.second.HasFallen = true;
                    falls.push_back(pActor);
                }
                // Somebody else's NPC may become this game's at any moment
                if (!aOne.second.HasFallen && cNow >= aOne.second.NextHold && !pActor->GetExtension()->IsRemote())
                {
                    aOne.second.NextHold = cNow + kHoldAgain;
                    hold.push_back(pActor);
                }
                return false;
            });
    }
    for (Actor* pActor : hold)
        Hold(pActor, true);
    for (Actor* pActor : falls) // the ice breaks: they drop out of it and lie there a moment
    {
        Stiffen(pActor, false);
        Hold(pActor, false); // nothing may keep them from getting up
        // A plain fall, no paralysis: that kept them down for long after it ended. The game has them rise about four seconds later
        if (!pActor->actorState.IsKnockedDown())
            Do<TESObjectREFR, Actor*, float>("ObjectReference", "PushActorAway", pActor, pActor, 0.f);
        Hide(pActor->formID, kIce);
        Uncrust(pActor);
        if (cNow - m_iceAt > kIceAgain)
        {
            m_iceAt = cNow;
            Hear(pActor, kIceBreak);
        }
        spdlog::info("Special attack: the ice around {:X} breaks, down they go", pActor->formID);
    }
    for (const auto& [cId, cWasSolid] : thawed)
    {
        Hide(cId, kIce);
        Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
        if (pActor && cWasSolid)
        {
            Stiffen(pActor, false); // also of those who went out of sight: nobody stays stiff for good
            if (pActor->IsDead() && pActor->GetNiNode() && !pActor->actorState.IsKnockedDown())
                Do<TESObjectREFR, Actor*, float>("ObjectReference", "PushActorAway", pActor, pActor, 0.f); // no statue of a corpse
            Petrify(pActor, false);
        }
        if (pActor && pActor->GetNiNode())
            Uncrust(pActor);
        if (pActor && cNow - m_iceAt > kIceAgain)
        {
            m_iceAt = cNow;
            Hear(pActor, kIceBreak);
        }
        if (pActor && !(pActor == PlayerCharacter::Get() && m_running))
            Hold(pActor, false);
        spdlog::info("Special attack: {:X} is free again", cId);
    }
}

void SpecialAttackService::WatchKey() noexcept
{
    const bool cIsDown = IsOn() && !BrawlService::Takes() && (VoiceService::IsKeyDown(ModKeys::Code(ModKeys::kSpecial)) || VoiceService::IsKeyDown(ModKeys::Code(ModKeys::kWeapon)));
    if (cIsDown && !m_wasDown && !UI::Get()->IsGamePaused())
        OnKey();
    m_wasDown = cIsDown;
}

void SpecialAttackService::WatchBar() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint8_t cInHand = IsOn() && pPlayer && pPlayer->GetNiNode() && !pPlayer->IsDead() && pPlayer->actorState.IsWeaponDrawn() ? MoveOf(pPlayer->GetEquippedWeapon(1)) : SpecialMove::kMax;
    const uint8_t cMove = cInHand == SpecialMove::kMax && IsOn() && BrawlService::Takes() ? static_cast<uint8_t>(SpecialMove::kFists) : cInHand;
    if (cMove != SpecialMove::kDragonArrows)
        s_isArmed = false;
    if (cMove < SpecialMove::kMax && !m_isEnergyKnown)
    {
        m_isEnergyKnown = true;
        Send(RequestSpecial{}); // how much was left the last time they were here
    }
    std::scoped_lock _(m_drawLock);
    m_bar.IsShown = cMove < SpecialMove::kMax;
    m_bar.IsArmed = s_isArmed;
    m_bar.Part = Energy() / 100.f;
    m_bar.Cost = cMove < SpecialMove::kMax ? kSpecialMoves[cMove].Cost / 100.f : 0.f;
    m_bar.cpName = cMove < SpecialMove::kMax ? kSpecialMoves[cMove].cpName : "";
}

void SpecialAttackService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    const auto cStep = cNow - m_lastUpdate;
    m_lastUpdate = cNow;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;
    WatchKey();
    WatchBar();
    WatchIce();
    if (!UI::Get()->IsGamePaused()) // nothing moves then
        WatchFlights();
    WatchSevered();
    WatchKneeling();
    WatchStruck();
    WatchSwung();
    WatchSlam();
    WatchBurst(UI::Get()->IsGamePaused() ? cStep : Clock::duration::zero());
    WatchFall(UI::Get()->IsGamePaused() ? cStep : Clock::duration::zero());
    WatchBroken();
    if (PlayerCharacter* pMe = PlayerCharacter::Get(); pMe && pMe->GetNiNode())
        KeepGrounds();
    for (size_t i = 0; i < m_lights.size();)
    {
        const Light cLight = m_lights[i];
        if (cNow >= cLight.Until)
            Hide(cLight.Actor, cLight.Effect);
        else
            ++i;
    }

    // An animation that is still being loaded would end itself at once, so the end comes from here
    for (size_t i = 0; i < m_moving.size();)
    {
        if (UI::Get()->IsGamePaused())
            m_moving[i].Until += cStep;
        if (cNow < m_moving[i].Until)
        {
            ++i;
            continue;
        }
        Actor* pActor = Cast<Actor>(TESForm::GetById(m_moving[i].Actor));
        BSFixedString event(kBackEvent);
        if (pActor && pActor->GetNiNode())
            pActor->SendAnimationEvent(&event);
        m_moving.erase(m_moving.begin() + i);
    }

    WatchLooks();
    WhipClips::Update();
    // Who is struck down in the middle of it makes no more noise
    if (pPlayer->IsDead() || pPlayer->actorState.IsKnockedDown())
        Hush(pPlayer->formID);
    WatchCues(UI::Get()->IsGamePaused() ? cStep : Clock::duration::zero());

    if (Stride(pPlayer, m_running && m_running->Move == SpecialMove::kJudgement ? std::chrono::duration<float>(cNow - m_running->StartedAt).count() : -1.f, UI::Get()->IsGamePaused()))
        return End();
    if (!m_running)
        return;
    if (m_fall && !UI::Get()->IsGamePaused()) // still in the air: nothing is struck yet
        return;
    if (UI::Get()->IsGamePaused())
    {
        m_running->StartedAt += cStep; // the movement stands still too
        return;
    }
    const SpecialMove& cMove = kSpecialMoves[m_running->Move];
    const float cAt = std::chrono::duration<float>(cNow - m_running->StartedAt).count();
    if (pPlayer->IsDead() || pPlayer->actorState.IsKnockedDown() || cAt >= cMove.Seconds)
        return End();
    while (m_running && m_running->Next < cMove.Blows && cAt >= cMove.Hits[m_running->Next].At)
    {
        const Running cRunning = *m_running;
        ++m_running->Next;
        cRunning.Move == SpecialMove::kIceBarrage ? Shatter(cRunning) : Strike(cRunning, cRunning.Next);
    }
}

void SpecialAttackService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_isEnergyKnown = false;
    m_energy = 100.f;
    m_energyAt = Clock::now();
    if (m_running || m_fall)
        End();
    m_burst.reset();
    m_cues.clear();
    s_severed.clear();
    s_kneeling.clear();
    m_zapAt.clear();
    m_knockedAt.clear();
    m_hitAt.clear();
    m_cutAt.clear();
    m_isAirSwing = false;
    std::scoped_lock _(s_lock);
    s_swung.clear();
    for (auto& [id, frozen] : s_frozen)
        frozen.Until = {}; // thaws with the next look
    s_broken.clear();
}

void SpecialAttackService::OnDraw() noexcept
{
    Bar bar;
    {
        std::scoped_lock _(m_drawLock);
        bar = m_bar;
    }
    if (!bar.IsShown)
        return;
    // Where the game hides its own display, this one goes too
    for (const char* cpMenu : {"Loading Menu", "MapMenu", "InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "StatsMenu", "Journal Menu", "Book Menu", "Crafting Menu", "Lockpicking Menu", "Sleep/Wait Menu", "FavoritesMenu", "Dialogue Menu", "TweenMenu"})
    {
        if (SharedCharacter::IsMenuOpen(cpMenu))
            return;
    }
    // Small and narrow, over the game's own bar for health in the middle
    const ImVec2 cSize = ImGui::GetIO().DisplaySize;
    auto& list = *ImGui::GetBackgroundDrawList();
    const float cUnit = cSize.y / 720.f, cWide = 168.f * cUnit, cHigh = std::max(3.f, 5.f * cUnit), cLeft = std::floor((cSize.x - cWide) / 2.f), cTop = std::floor(634.f * cUnit);
    const bool cIsRefused = Clock::now() - bar.RefusedAt < kRefusedFor, cIsEnough = bar.Part >= bar.Cost;
    const ImU32 cFrame = cIsRefused ? IM_COL32(200, 60, 48, 230) : bar.IsArmed ? IM_COL32(236, 214, 150, 240) : IM_COL32(187, 189, 191, 150);
    list.AddRectFilled(ImVec2(cLeft, cTop), ImVec2(cLeft + cWide, cTop + cHigh), IM_COL32(20, 18, 16, 150));
    const float cRight = cLeft + cWide * std::clamp(bar.Part, 0.f, 1.f);
    const ImU32 cUpper = cIsEnough ? IM_COL32(222, 190, 104, 235) : IM_COL32(128, 116, 88, 215), cLower = cIsEnough ? IM_COL32(142, 104, 38, 235) : IM_COL32(74, 66, 48, 215);
    list.AddRectFilledMultiColor(ImVec2(cLeft, cTop), ImVec2(cRight, cTop + cHigh), cUpper, cUpper, cLower, cLower);
    const float cMark = std::floor(cLeft + cWide * bar.Cost), cGap = 2.f * cUnit, cTip = 6.f * cUnit, cMiddle = cTop + cHigh / 2.f;
    list.AddLine(ImVec2(cMark, cTop - cGap), ImVec2(cMark, cTop + cHigh + cGap), cFrame, std::max(1.f, cUnit));
    list.AddRect(ImVec2(cLeft - cGap, cTop - cGap), ImVec2(cLeft + cWide + cGap, cTop + cHigh + cGap), cFrame, 0.f, 0, std::max(1.f, cUnit));
    for (const float cSide : {-1.f, 1.f})
    {
        const float cEdge = cSide < 0.f ? cLeft - cGap : cLeft + cWide + cGap;
        list.AddTriangleFilled(ImVec2(cEdge, cMiddle - cHigh), ImVec2(cEdge + cSide * cTip, cMiddle), ImVec2(cEdge, cMiddle + cHigh), cFrame);
    }
    std::string text = std::string("Y   ") + bar.cpName;
    ImFont* pFont = Font();
    const float cText = 17.f * cUnit, cLong = pFont->CalcTextSizeA(cText, FLT_MAX, 0.f, text.c_str()).x;
    const ImVec2 cAt(std::floor((cSize.x - cLong) / 2.f), std::floor(cTop - cGap - cText * 1.15f));
    const int cClear = cIsEnough || cIsRefused ? 225 : 120;
    list.AddText(pFont, cText, ImVec2(cAt.x + cUnit, cAt.y + cUnit), IM_COL32(0, 0, 0, cClear), text.c_str());
    list.AddText(pFont, cText, cAt, bar.IsArmed ? IM_COL32(246, 226, 160, cClear) : IM_COL32(255, 255, 255, cClear), text.c_str());
    if (BrawlService::IsWrestling()) // which of the two styles the hands are in
    {
        constexpr const char* cpStyle = "WRESTLING";
        const float cSmall = 14.f * cUnit, cWidth = pFont->CalcTextSizeA(cSmall, FLT_MAX, 0.f, cpStyle).x;
        const ImVec2 cThere(std::floor((cSize.x - cWidth) / 2.f), std::floor(cAt.y - cSmall * 1.2f));
        list.AddText(pFont, cSmall, ImVec2(cThere.x + cUnit, cThere.y + cUnit), IM_COL32(0, 0, 0, 225), cpStyle);
        list.AddText(pFont, cSmall, cThere, IM_COL32(214, 92, 60, 240), cpStyle);
    }
}

void SpecialAttackService::TestFill() noexcept
{
    m_energy = 100.f;
    m_energyAt = Clock::now();
    const PlayerCharacter* pPlayer = PlayerCharacter::Get(); // for tests, in the air: the slam
    if (const Flight* pFlight = pPlayer ? FlightOf(pPlayer) : nullptr; pFlight && !IsStanding(pFlight))
        spdlog::info("Ground slam: test, begins {}", StartJumpSlam());
}

void SpecialAttackService::TestReport() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    static BSFixedString s_shield("SHIELD");
    NiAVObject* pShield = pPlayer->GetNiNode() ? pPlayer->GetNiNode()->GetByName(s_shield) : nullptr;
    if (pShield)
    {
        const Turn& t = TurnOf(pShield);
        spdlog::info("Special attack: left hand {:.3f} {:.3f} {:.3f} / {:.3f} {:.3f} {:.3f} / {:.3f} {:.3f} {:.3f}, {} on it", t.M[0][0], t.M[0][1], t.M[0][2], t.M[1][0], t.M[1][1], t.M[1][2], t.M[2][0], t.M[2][1], t.M[2][2], static_cast<NiNode*>(pShield)->children.length);
    }
    spdlog::info("Special attack: first weapon {:X}, on {}, energy {:.0f}, armed {}, in a movement {}, frozen {}, lights {}", Form(kFirstWeapon), IsOn(), Energy(), s_isArmed.load(), m_running.has_value(), IsFrozen(pPlayer), m_lights.size());
    // The pieces of the models that are shown and hidden: the second arrow, the claws on the hips. -1: not there, 0 seen, 1 hidden
    NiNode* const cBodies[]{pPlayer->GetNiNode(), OwnBody(pPlayer)};
    for (NiNode* pBody : cBodies)
    {
        auto look = [pBody](const char* acpNode, const char* acpPart) -> int
        {
            if (!pBody)
                return -2;
            BSFixedString node(acpNode), part(acpPart);
            NiAVObject* pFound = acpNode[0] ? pBody->GetByName(node) : pBody;
            pFound = pFound ? pFound->GetByName(part) : nullptr;
            return pFound ? static_cast<int>(*reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(pFound) + 0xF4) & 1) : -1;
        };
        spdlog::info("Special attack: attack state {}, arrow {}, hips {} {} {}, fist {} {}", pPlayer->actorState.GetAttackState(), look("", "TgSecondArrow"), look("WeaponSword", "TgHeld"), look("WeaponSword", "TgSheath"), look("WeaponSword", "TgSheathOther"), look("WEAPON", "TgHeld"), look("SHIELD", "TgHeld"));
    }
    ForOthers(pPlayer, [&](Actor* apActor) {
        if (Far(pPlayer->position, apActor->position) < 1500.f)
            spdlog::info("Special attack: {:X} {:.0f} far, {:.2f} beside, wide {:.0f}, high {:.0f}, enemy {}, frozen {}", apActor->formID, Far(pPlayer->position, apActor->position), Beside(pPlayer, apActor->position), Width(apActor), Height(apActor), IsEnemy(apActor, pPlayer), IsFrozen(apActor));
    });
}

void SpecialAttackService::Cleave(float aReach, float aCos, float aFactor) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->GetNiNode() || pPlayer->IsDead())
        return;
    const float cAheadX = std::sin(pPlayer->rotation.z), cAheadY = std::cos(pPlayer->rotation.z);
    std::vector<Actor*> found;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            const float cX = apActor->position.x - pPlayer->position.x, cY = apActor->position.y - pPlayer->position.y;
            const float cFar = std::sqrt(cX * cX + cY * cY), cNear = cFar - Width(apActor);
            if (std::abs(apActor->position.z - pPlayer->position.z) < 130.f && cNear <= aReach && (cNear <= 40.f || cX * cAheadX + cY * cAheadY >= aCos * cFar))
                found.push_back(apActor);
        });
    // No boom here: what is heard is the weapon on the ground (CombatMovesService, Thud). A knock of the view only
    m_cues.push_back({pPlayer->formID, Clock::now(), kNoSound, 0.12f});
    for (Actor* pVictim : found)
    {
        const float cTaken = Hit(pPlayer, pVictim, aFactor, false);
        if (!pVictim->IsDead())
            Stagger(pVictim, 0.5f);
        spdlog::info("Leap slash: hits {:X}, {:.0f} health", pVictim->formID, cTaken);
    }
    spdlog::info("Leap slash: lands, {} in reach", found.size());
}

bool SpecialAttackService::IsFoeAhead(float aReach, float aCos) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->GetNiNode())
        return false;
    const float cAheadX = std::sin(pPlayer->rotation.z), cAheadY = std::cos(pPlayer->rotation.z);
    bool isThere = false;
    ForOthers(pPlayer,
        [&](Actor* apActor)
        {
            const float cX = apActor->position.x - pPlayer->position.x, cY = apActor->position.y - pPlayer->position.y;
            const float cFar = std::sqrt(cX * cX + cY * cY);
            if (std::abs(apActor->position.z - pPlayer->position.z) < 130.f && cFar - Width(apActor) <= aReach && cX * cAheadX + cY * cAheadY >= aCos * cFar)
                isThere = true;
        });
    return isThere;
}
