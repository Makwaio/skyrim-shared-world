
#include <Services/ModKeys.h>
#include "AI/Movement/PlayerControls.h"

#include <Games/Skyrim/Interface/UI.h>
#include <Services/BrawlService.h>
#include <Services/PrisonService.h>
#include <Services/ShackleService.h>

struct InputEvent;

#include <Misc/BSFixedString.h>
#include <atomic>
#include <cstring>
#include <utility>
#include <vector>
#include <string_view>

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
// The eight favorites hotkeys that are down, a bit for each
std::atomic<uint32_t> g_hotkeys{0};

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
        constexpr std::string_view cHotkey = "Hotkey";
        const std::string_view cName(cpName);
        if (cName.size() != cHotkey.size() + 1 || !cName.starts_with(cHotkey) || cName.back() < '1' || cName.back() > '8')
            continue;
        const uint32_t cSlot = 1u << (cName.back() - '1');
        if (pButton->Value != 0.f)
            g_hotkeys |= cSlot;
        else
            g_hotkeys &= ~cSlot;
    }
}
// Keys a test holds, see TestCommands.cpp. Gives back the first event, with the test's after the real ones
InputEvent* (*g_testKeys)(InputEvent*) = nullptr;
// Chains (ShackleService): F ties the chain in the hand, so the game doesn't hear of it then; a tap of E is only counted
std::atomic<bool> g_chainWantsF{false};
std::atomic<uint32_t> g_chainF{0}, g_chainE{0};
static std::vector<std::pair<Button**, Button*>> s_chainCut;
static InputEvent* SiftChain(InputEvent* apFirst) noexcept
{
    const uint32_t cChain = ModKeys::Button(ModKeys::Code(ModKeys::kChain));
    const uint32_t cDevice = cChain >= 256 ? 1 : 0, cKey = cChain & 0xFF;
    static bool s_swallows = false;
    static Button* s_pFirst = nullptr;
    s_pFirst = reinterpret_cast<Button*>(apFirst);
    Button** ppLink = &s_pFirst;
    while (Button* pButton = *ppLink)
    {
        bool isOurs = false;
        if (pButton->Type == 0 && cChain && pButton->Device == cDevice && pButton->IdCode == cKey)
        {
            if (pButton->Value != 0.f && pButton->HeldFor == 0.f)
            {
                s_swallows = g_chainWantsF;
                if (s_swallows)
                    ++g_chainF;
            }
            isOurs = s_swallows; // the game hears of the key from its first moment to its last, or not at all
        }
        else if (pButton->Type == 0 && pButton->Value == 0.f && pButton->HeldFor < 0.5f)
        {
            const char* cpName = pButton->Name.AsAscii();
            if (cpName && !std::strcmp(cpName, "Activate"))
                ++g_chainE;
        }
        if (isOurs)
        {
            s_chainCut.emplace_back(ppLink, pButton);
            *ppLink = pButton->pNext;
        }
        else
            ppLink = &pButton->pNext;
    }
    return reinterpret_cast<InputEvent*>(s_pFirst);
}
static void PutChainBack() noexcept
{
    for (auto it = s_chainCut.rbegin(); it != s_chainCut.rend(); ++it)
        *it->first = it->second;
    s_chainCut.clear();
}
// Tied hands draw nothing and hit nothing, ankles in irons neither jump nor run: the game doesn't hear of those buttons
static std::vector<std::pair<Button**, Button*>> s_boundCut;
static InputEvent* SiftBound(InputEvent* apFirst) noexcept
{
    const bool cHands = ShackleService::IsBound(0x14), cFeet = PrisonService::IsChained();
    static Button* s_pFirst = nullptr;
    s_pFirst = reinterpret_cast<Button*>(apFirst);
    if (!cHands && !cFeet)
        return apFirst;
    if (cHands)
        g_attackButtons = 0;
    Button** ppLink = &s_pFirst;
    while (Button* pButton = *ppLink)
    {
        const char* cpName = pButton->Type == 0 ? pButton->Name.AsAscii() : nullptr;
        const std::string_view cName(cpName ? cpName : "");
        const bool cIsCut = (cHands && (cName == "Right Attack/Block" || cName == "Left Attack/Block" || cName == "Ready Weapon" || cName == "Favorites" || cName.starts_with("Hotkey"))) ||
                            (cFeet && (cName == "Jump" || cName == "Sprint"));
        if (cIsCut)
        {
            s_boundCut.emplace_back(ppLink, pButton);
            *ppLink = pButton->pNext;
        }
        else
            ppLink = &pButton->pNext;
    }
    return reinterpret_cast<InputEvent*>(s_pFirst);
}
static void PutBoundBack() noexcept
{
    for (auto it = s_boundCut.rbegin(); it != s_boundCut.rend(); ++it)
        *it->first = it->second;
    s_boundCut.clear();
}
// While the fists are up the attack buttons are theirs: the game gets the list without them, whoever reads it next gets all of it
static uint32_t ProcessSifted(PlayerControls* apThis, InputEvent* apFirst, void* apSource) noexcept
{
    InputEvent* pFirst = BrawlService::Sift(SiftChain(SiftBound(apFirst)));
    const uint32_t cResult = TiltedPhoques::ThisCall(RealProcessInputEvent, apThis, &pFirst, apSource);
    BrawlService::PutBack();
    PutChainBack();
    PutBoundBack();
    return cResult;
}

static uint32_t TP_MAKE_THISCALL(HookProcessInputEvent, PlayerControls, InputEvent* const* apEvents, void* apSource)
{
    UI* pUI = UI::Get();
    if (pUI && UI::ShouldUnpauseMenus() && pUI->IsUnpausedMenuOpen())
    {
        g_attackButtons = 0;
        g_hotkeys = 0;
        InputEvent* pNoEvents = nullptr;
        return TiltedPhoques::ThisCall(RealProcessInputEvent, apThis, &pNoEvents, apSource);
    }

    if (g_testKeys)
    {
        InputEvent* pFirst = g_testKeys(apEvents ? *apEvents : nullptr);
        NoteAttackButtons(pFirst);
        return ProcessSifted(apThis, pFirst, apSource);
    }

    NoteAttackButtons(apEvents ? *apEvents : nullptr);
    return ProcessSifted(apThis, apEvents ? *apEvents : nullptr, apSource);
}

static TiltedPhoques::Initializer s_playerControlsHooks(
    []()
    {
        POINTER_SKYRIMSE(TProcessInputEvent, s_processInputEvent, 42338);

        RealProcessInputEvent = s_processInputEvent.Get();

        TP_HOOK(&RealProcessInputEvent, HookProcessInputEvent);
    });
