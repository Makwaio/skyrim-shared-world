
#include "AI/Movement/PlayerControls.h"

#include <Games/Skyrim/Interface/UI.h>

struct InputEvent;

#include <Misc/BSFixedString.h>
#include <atomic>

PlayerControls* PlayerControls::GetInstance()
{
    POINTER_SKYRIMSE(PlayerControls*, s_instance, 400864);
    return *(s_instance.Get());
}

void PlayerControls::SetActivateEnabled(bool abFlag)
{
    TP_THIS_FUNCTION(TSetActivateEnabled, void, PlayerControls, bool);
    POINTER_SKYRIMSE(TSetActivateEnabled, setActivateEnabled, 42345);
    TiltedPhoques::ThisCall(setActivateEnabled, this, abFlag);
}

void PlayerControls::SetCamSwitch(bool aSet) noexcept
{
    Data.remapMode = aSet;
}

BSInputEnableManager* BSInputEnableManager::Get()
{
    POINTER_SKYRIMSE(BSInputEnableManager*, s_instance, 400863);
    return *(s_instance.Get());
}

bool BSInputEnableManager::IsMovementControlsEnabled() noexcept
{
    using TIsMovementControlsEnabled = bool();
    POINTER_SKYRIMSE(TIsMovementControlsEnabled, s_isMovementControlsEnabled, 55485);
    return s_isMovementControlsEnabled.Get()();
}

void BSInputEnableManager::EnableOtherEvent(int32_t aFlags, bool aEnable, bool aUnk2)
{
    TP_THIS_FUNCTION(TSetEnabled, void, BSInputEnableManager, int32_t, bool, bool);
    POINTER_SKYRIMSE(TSetEnabled, setEnabled, 68545);
    TiltedPhoques::ThisCall(setEnabled, this, aFlags, aEnable, aUnk2);
}

// static TiltedPhoques::Initializer s_Init([]() { TiltedPhoques::Put<uint8_t>(0x14072E490, 0xCC); });

TP_THIS_FUNCTION(TProcessInputEvent, uint32_t, PlayerControls, InputEvent* const* apEvents, void* apSource);
static TProcessInputEvent* RealProcessInputEvent = nullptr;

// A button as the game's input gets to know it
struct Button
{
    void* pVtable;
    uint32_t Device, Type; // 0: a button
    Button* pNext;
    BSFixedString Name;
    uint32_t IdCode;
    uint32_t Pad;
    float Value, HeldFor;
};
static_assert(offsetof(Button, Value) == 0x28);

// The attack buttons as the game last heard of them: 1 right, 2 left. See CombatMovesService
std::atomic<uint32_t> g_attackButtons{0};

static void NoteAttackButtons(const InputEvent* apFirst) noexcept
{
    for (auto* pButton = reinterpret_cast<const Button*>(apFirst); pButton; pButton = pButton->pNext)
    {
        const char* cpName = pButton->Type == 0 ? pButton->Name.AsAscii() : nullptr;
        if (!cpName)
            continue;
        const uint32_t cBit = !std::strcmp(cpName, "Right Attack/Block") ? 1 : !std::strcmp(cpName, "Left Attack/Block") ? 2 : 0;
        if (pButton->Value != 0.f)
            g_attackButtons |= cBit;
        else
            g_attackButtons &= ~cBit;
    }
}
// Keys a test holds, see TestCommands.cpp. Gives back the first event, with the test's after the real ones
InputEvent* (*g_testKeys)(InputEvent*) = nullptr;
static uint32_t TP_MAKE_THISCALL(HookProcessInputEvent, PlayerControls, InputEvent* const* apEvents, void* apSource)
{
    UI* pUI = UI::Get();
    if (pUI && UI::ShouldUnpauseMenus() && pUI->IsUnpausedMenuOpen())
    {
        g_attackButtons = 0;
        InputEvent* pNoEvents = nullptr;
        return TiltedPhoques::ThisCall(RealProcessInputEvent, apThis, &pNoEvents, apSource);
    }

    if (g_testKeys)
    {
        InputEvent* pFirst = g_testKeys(apEvents ? *apEvents : nullptr);
        NoteAttackButtons(pFirst);
        return TiltedPhoques::ThisCall(RealProcessInputEvent, apThis, &pFirst, apSource);
    }

    NoteAttackButtons(apEvents ? *apEvents : nullptr);
    return TiltedPhoques::ThisCall(RealProcessInputEvent, apThis, apEvents, apSource);
}

static TiltedPhoques::Initializer s_playerControlsHooks(
    []()
    {
        POINTER_SKYRIMSE(TProcessInputEvent, s_processInputEvent, 42338);

        RealProcessInputEvent = s_processInputEvent.Get();

        TP_HOOK(&RealProcessInputEvent, HookProcessInputEvent);
    });
