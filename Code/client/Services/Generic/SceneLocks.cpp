#include <TiltedOnlinePCH.h>

#include <Services/SceneLocks.h>

#include <Components.h>
#include <PlayerCharacter.h>
#include <World.h>

namespace
{
using Clock = std::chrono::steady_clock;

constexpr auto kStageScripts = 10s;  // a stage's own script runs this long after it at most (busy right after a login)
constexpr auto kApartFor = 5s;       // a loading screen takes the other player away for a moment too
constexpr uint8_t kSavingOff = 1;    // PlayerCharacter + 0xB12, set by Game.SetInChargen
constexpr size_t kSceneFlags = 0xB12;

std::atomic<Clock::rep> s_ignoreUntil{0}; // the scene is somewhere else: locks from it don't count here
std::atomic<Clock::rep> s_watchUntil{0};  // the scene is probably here, with the other player
std::atomic<bool> s_lockedByOthers{false};
Clock::time_point s_lastTogether{};

using TPlayerControls = void(void*, uint32_t, void*, bool, bool, bool, bool, bool, bool, bool, bool, int32_t);
using TSetInChargen = void(void*, uint32_t, void*, bool, bool, bool);
using TSetPlayerAIDriven = void(void*, uint32_t, void*, bool);
using TSetGhost = void(void*, uint32_t, Actor*, bool);
using TImageSpace = void(void*, uint32_t, TESForm*, float);
using TImageSpacePopTo = void(void*, uint32_t, TESForm*, TESForm*, float);
using TImageSpaceRemove = void(void*, uint32_t, TESForm*);
TPlayerControls* RealDisablePlayerControls = nullptr;
TPlayerControls* RealEnablePlayerControls = nullptr;
TSetInChargen* RealSetInChargen = nullptr;
TSetPlayerAIDriven* RealSetPlayerAIDriven = nullptr;
TSetGhost* RealSetGhost = nullptr;
TImageSpace* RealApplyImageSpace = nullptr;
TImageSpace* RealCrossFade = nullptr;
TImageSpace* RealRemoveCrossFade = nullptr; // the form is not used
TImageSpacePopTo* RealPopTo = nullptr;
TImageSpaceRemove* RealRemoveImageSpace = nullptr;

// Papyrus threads
bool IgnoreLock(const char* acpWhat) noexcept
{
    const auto cNow = Clock::now().time_since_epoch().count();
    if (cNow < s_ignoreUntil)
    {
        spdlog::info("A scene somewhere else wanted to lock this player ({}), ignored", acpWhat);
        return true;
    }
    if (cNow < s_watchUntil)
        s_lockedByOthers = true;
    return false;
}

void HookDisablePlayerControls(void* apVm, uint32_t aStack, void* apTag, bool aMovement, bool aFighting, bool aCamera, bool aLooking, bool aSneaking, bool aMenu, bool aActivate, bool aJournal, int32_t aPovType)
{
    if (!IgnoreLock("controls"))
        RealDisablePlayerControls(apVm, aStack, apTag, aMovement, aFighting, aCamera, aLooking, aSneaking, aMenu, aActivate, aJournal, aPovType);
}

void HookSetInChargen(void* apVm, uint32_t aStack, void* apTag, bool aNoSaving, bool aNoWaiting, bool aShowMessage)
{
    if (!(aNoSaving || aNoWaiting || aShowMessage) || !IgnoreLock("saving and waiting"))
        RealSetInChargen(apVm, aStack, apTag, aNoSaving, aNoWaiting, aShowMessage);
}

void HookSetPlayerAIDriven(void* apVm, uint32_t aStack, void* apTag, bool aDriven)
{
    if (!aDriven || !IgnoreLock("walking by itself"))
        RealSetPlayerAIDriven(apVm, aStack, apTag, aDriven);
}

// A vision (MQ206, Alduin's Bane) turns the player into a ghost: nobody attacks them and no potion works
void HookSetGhost(void* apVm, uint32_t aStack, Actor* apActor, bool aIsGhost)
{
    if (!aIsGhost || apActor != PlayerCharacter::Get() || !IgnoreLock("ghost"))
        RealSetGhost(apVm, aStack, apActor, aIsGhost);
}

// What the scene looks like on the screen. Mods' own effects, after a drink for example, aren't from a stage.
bool IgnoreImageSpace(const TESForm* apForm) noexcept
{
    return apForm && apForm->formID >> 24 < 5 && IgnoreLock("screen effect");
}

void HookApplyImageSpace(void* apVm, uint32_t aStack, TESForm* apForm, float aStrength)
{
    if (!IgnoreImageSpace(apForm))
        RealApplyImageSpace(apVm, aStack, apForm, aStrength);
}

void HookCrossFade(void* apVm, uint32_t aStack, TESForm* apForm, float aSeconds)
{
    if (!IgnoreImageSpace(apForm))
        RealCrossFade(apVm, aStack, apForm, aSeconds);
}

void HookPopTo(void* apVm, uint32_t aStack, TESForm* apFrom, TESForm* apTo, float aStrength)
{
    if (IgnoreImageSpace(apTo))
        RealRemoveImageSpace(apVm, aStack, apFrom);
    else
        RealPopTo(apVm, aStack, apFrom, apTo, aStrength);
}

bool IsSomeoneHere(World& aWorld) noexcept
{
    const auto cView = aWorld.view<FormIdComponent, RemoteComponent, PlayerComponent>();
    return cView.begin() != cView.end();
}

TiltedPhoques::Initializer s_sceneLockHooks(
    []()
    {
        // The natives behind Game.DisablePlayerControls, EnablePlayerControls, SetInChargen and SetPlayerAIDriven (1.7.104)
        POINTER_SKYRIMSE(TPlayerControls, s_disable, 55454);
        POINTER_SKYRIMSE(TPlayerControls, s_enable, 55455);
        POINTER_SKYRIMSE(TSetInChargen, s_inChargen, 55576);
        POINTER_SKYRIMSE(TSetPlayerAIDriven, s_aiDriven, 55577);
        RealDisablePlayerControls = s_disable.Get();
        RealEnablePlayerControls = s_enable.Get();
        RealSetInChargen = s_inChargen.Get();
        RealSetPlayerAIDriven = s_aiDriven.Get();
        TP_HOOK(&RealDisablePlayerControls, HookDisablePlayerControls);
        TP_HOOK(&RealSetInChargen, HookSetInChargen);
        TP_HOOK(&RealSetPlayerAIDriven, HookSetPlayerAIDriven);

        // Actor.SetGhost, and ImageSpaceModifier: Apply, ApplyCrossFade, RemoveCrossFade, PopTo and Remove
        POINTER_SKYRIMSE(TSetGhost, s_setGhost, 54966);
        POINTER_SKYRIMSE(TImageSpace, s_apply, 55936);
        POINTER_SKYRIMSE(TImageSpace, s_crossFade, 55937);
        POINTER_SKYRIMSE(TImageSpace, s_removeCrossFade, 55949);
        POINTER_SKYRIMSE(TImageSpacePopTo, s_popTo, 55938);
        POINTER_SKYRIMSE(TImageSpaceRemove, s_remove, 55939);
        RealSetGhost = s_setGhost.Get();
        RealApplyImageSpace = s_apply.Get();
        RealCrossFade = s_crossFade.Get();
        RealRemoveCrossFade = s_removeCrossFade.Get();
        RealPopTo = s_popTo.Get();
        RealRemoveImageSpace = s_remove.Get();
        TP_HOOK(&RealSetGhost, HookSetGhost);
        TP_HOOK(&RealApplyImageSpace, HookApplyImageSpace);
        TP_HOOK(&RealCrossFade, HookCrossFade);
        TP_HOOK(&RealPopTo, HookPopTo);
    });
} // namespace

void SceneLocks::OnRemoteStage(World& aWorld) noexcept
{
    const auto cUntil = (Clock::now() + kStageScripts).time_since_epoch().count();
    const bool cSomeoneHere = IsSomeoneHere(aWorld);
    s_ignoreUntil = cSomeoneHere ? 0 : cUntil;
    s_watchUntil = cSomeoneHere ? cUntil : 0;
}

void SceneLocks::OnUpdate(World& aWorld) noexcept
{
    const auto cNow = Clock::now();
    if (!s_lockedByOthers || IsSomeoneHere(aWorld))
    {
        s_lastTogether = cNow;
        return;
    }
    if (cNow - s_lastTogether < kApartFor || !PlayerCharacter::Get())
        return;

    s_lockedByOthers = false;
    spdlog::info("The scene that locked this player is somewhere else now, giving the controls back");
    RealEnablePlayerControls(nullptr, 0, nullptr, true, true, true, true, true, true, true, true, 0);
    RealSetInChargen(nullptr, 0, nullptr, false, false, false);
    RealSetPlayerAIDriven(nullptr, 0, nullptr, false);
    RealSetGhost(nullptr, 0, PlayerCharacter::Get(), false);
    RealRemoveCrossFade(nullptr, 0, nullptr, 1.f);
}

void SceneLocks::OnWorldLoaded() noexcept
{
    RealSetGhost(nullptr, 0, PlayerCharacter::Get(), false);
    RealRemoveCrossFade(nullptr, 0, nullptr, 1.f);
}

void SceneLocks::AllowSaving() noexcept
{
    if (auto* pPlayer = PlayerCharacter::Get())
        reinterpret_cast<uint8_t*>(pPlayer)[kSceneFlags] &= ~kSavingOff;
}