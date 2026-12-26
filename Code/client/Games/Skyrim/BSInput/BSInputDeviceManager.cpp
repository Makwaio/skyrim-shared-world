
#include <BSGraphics/BSGraphicsRenderer.h>
#include <Events/EventDispatcher.h>
#include <Games/Events.h>
#include <Games/TES.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>

struct BSInputDeviceManager;
struct InputEvent;

// SkyrimVM64.cpp: runs on the main thread at the start of the next frame
void QueueMainLoopTask(std::function<void()> aTask) noexcept;

// ---- Keyboard, mouse and gamepad at the same time ----------------------------------------------------------------
//
// With a gamepad enabled, Skyrim puts the whole interface in gamepad mode and ignores the keyboard and mouse in menus.
// This follows whichever device was used last instead: touch the keyboard or mouse and the menus, cursor and button
// hints switch to them; touch the gamepad and they switch back. Ported from Auto Input Switch (MIT licence,
// Parapets / Exit-9B, github.com/Exit-9B/AutoInputSwitch), checked against the 1.7.104 code.
namespace
{
enum InputDevice : uint32_t
{
    kKeyboard = 0,
    kMouse = 1,
    kGamepad = 2,
};

enum InputEventType : uint32_t
{
    kButton = 0,
    kDeviceConnect = 4,
};

// InputEvent: vtable, device at 0x8, event type at 0xC, next at 0x10. ButtonEvent adds value (0x28) and how long
// it's been held (0x2C).
struct InputEventView
{
    void* pVtable;
    uint32_t Device;
    uint32_t EventType;
    InputEventView* pNext;
};

std::atomic<bool> s_usingGamepad{false};
bool s_sinkRegistered = false;

void SetGamepadRumble(bool aEnabled) noexcept
{
    // Stores the flag the game checks before rumbling (1.7.104: 0x140CEE6E0, a single byte write)
    using TSetGamepadRumbleEnabled = void(bool);
    POINTER_SKYRIMSE(TSetGamepadRumbleEnabled, s_setRumble, 68531);
    s_setRumble.Get()(aEnabled);
}

bool GamepadRumblePreference() noexcept
{
    // INIPrefSetting bGamepadRumble:Controls
    POINTER_SKYRIMSE(Setting, s_rumbleSetting, 381962);
    return (s_rumbleSetting.Get()->data & 0xFF) != 0;
}

void SetUsingGamepad(bool aUsingGamepad) noexcept
{
    if (s_usingGamepad.exchange(aUsingGamepad) == aUsingGamepad)
        return;

    SetGamepadRumble(aUsingGamepad && GamepadRumblePreference());

    // Open menus redraw their button hints and show or hide the cursor
    QueueMainLoopTask(
        []()
        {
            UI* pUI = UI::Get();
            if (!pUI)
                return;
            for (IMenu* pMenu : pUI->menuStack)
            {
                if (pMenu)
                    pMenu->RefreshPlatform();
            }
        });
}

struct InputSwitchSink final : BSTEventSink<InputEvent*>
{
    BSTEventResult OnEvent(InputEvent* const* apEvent, const EventDispatcher<InputEvent*>*) override
    {
        for (auto* pEvent = apEvent ? reinterpret_cast<const InputEventView*>(*apEvent) : nullptr; pEvent; pEvent = pEvent->pNext)
        {
            if (pEvent->EventType == kDeviceConnect)
                continue;
            if (pEvent->EventType == kButton)
            {
                // A held button repeats: only a fresh press or a release counts
                const auto* pBytes = reinterpret_cast<const uint8_t*>(pEvent);
                const float cValue = *reinterpret_cast<const float*>(pBytes + 0x28);
                const float cHeld = *reinterpret_cast<const float*>(pBytes + 0x2C);
                if (cValue > 0.f && cHeld > 0.f)
                    continue;
            }

            if (pEvent->Device == kKeyboard || pEvent->Device == kMouse)
                SetUsingGamepad(false);
            else if (pEvent->Device == kGamepad)
                SetUsingGamepad(true);
        }
        return BSTEventResult::kOk;
    }
};

InputSwitchSink s_inputSwitchSink;

// BSInputDeviceManager queries, both "is the gamepad handler there and enabled":
// 443396 (1.7.104: 0x140CF97B0) also says yes on a Steam Deck; it drives button art, the cursor and look speed.
// 524132 (0x140CF9840) drives the map cursor.
TP_THIS_FUNCTION(TGamepadQuery, bool, BSInputDeviceManager);
TGamepadQuery* RealUsingGamepad = nullptr;
TGamepadQuery* RealGamepadEnabled = nullptr;

bool TP_MAKE_THISCALL(HookUsingGamepad, BSInputDeviceManager)
{
    return TiltedPhoques::ThisCall(RealUsingGamepad, apThis) && (!s_sinkRegistered || s_usingGamepad);
}

bool TP_MAKE_THISCALL(HookGamepadEnabled, BSInputDeviceManager)
{
    return TiltedPhoques::ThisCall(RealGamepadEnabled, apThis) && (!s_sinkRegistered || s_usingGamepad);
}

// Replaces aExpected at aAddress with aReplacement, only if the code is what we checked
bool PatchCode(uint8_t* apAddress, std::initializer_list<uint8_t> aExpected, std::initializer_list<uint8_t> aReplacement, const char* acpWhat) noexcept
{
    if (std::memcmp(apAddress, aExpected.begin(), aExpected.size()) != 0)
    {
        spdlog::error("Input switch: {} doesn't match this game version, left alone", acpWhat);
        return false;
    }
    size_t i = 0;
    for (uint8_t value : aReplacement)
        TiltedPhoques::Put<uint8_t>(apAddress + i++, value);
    return true;
}
} // namespace

void (*BSInputDeviceManager_PollInputDevices)(BSInputDeviceManager*, float) = nullptr;

void Hook_BSInputDeviceManager_PollInputDevices(BSInputDeviceManager* inputDeviceMgr, float afDelta)
{
    if (!BSGraphics::GetMainWindow()->IsForeground())
        return;

    // BSInputDeviceManager is the input event source (at offset 0): listen to it from the first poll on
    if (!s_sinkRegistered && inputDeviceMgr)
    {
        s_usingGamepad = TiltedPhoques::ThisCall(RealGamepadEnabled, inputDeviceMgr);
        reinterpret_cast<EventDispatcher<InputEvent*>*>(inputDeviceMgr)->RegisterSink(&s_inputSwitchSink);
        s_sinkRegistered = true;
        spdlog::info("Input switch: on, starting with the {}", s_usingGamepad ? "gamepad" : "keyboard and mouse");
    }

    BSInputDeviceManager_PollInputDevices(inputDeviceMgr, afDelta);
}

static TiltedPhoques::Initializer s_initInputDeviceManager(
    []()
    {
        const VersionDbPtr<void> pollInputDevices(68617);

        BSInputDeviceManager_PollInputDevices = static_cast<decltype(BSInputDeviceManager_PollInputDevices)>(pollInputDevices.GetPtr());

        TP_HOOK_IMMEDIATE(&BSInputDeviceManager_PollInputDevices, &Hook_BSInputDeviceManager_PollInputDevices);

        // Don't start ignoring the keyboard and mouse when a gamepad connects: ControlMap::MapToUserEvent stores the
        // connect event's flag in ControlMap+0x129 ("mov [rdi+129h], al", +0x7C in 1.7.104). It now sets al instead.
        VersionDbPtr<uint8_t> mapToUserEvent(68542);
        PatchCode(mapToUserEvent.Get() + 0x7C, {0x88, 0x87, 0x29, 0x01, 0x00, 0x00}, {0xB0, 0x00, 0x90, 0x90, 0x90, 0x90}, "the gamepad-connect patch");

        // Same at startup: the BSInputDeviceManager constructor sets that flag when a gamepad is there
        // ("mov cl, 1; jmp" at +0x345 in 1.7.104, ID 524129). Removing it falls through to "xor cl, cl".
        VersionDbPtr<uint8_t> inputManagerCtor(524129);
        PatchCode(inputManagerCtor.Get() + 0x345, {0xB1, 0x01, 0xEB, 0x02}, {0x90, 0x90, 0x90, 0x90}, "the startup patch");

        POINTER_SKYRIMSE(TGamepadQuery, s_usingGamepadQuery, 443396);
        POINTER_SKYRIMSE(TGamepadQuery, s_gamepadEnabledQuery, 524132);
        RealUsingGamepad = s_usingGamepadQuery.Get();
        RealGamepadEnabled = s_gamepadEnabledQuery.Get();
        TP_HOOK(&RealUsingGamepad, HookUsingGamepad);
        TP_HOOK(&RealGamepadEnabled, HookGamepadEnabled);
    });
