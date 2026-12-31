#include <TiltedOnlinePCH.h>

#include <Services/BrawlCombos.h>
#include <Services/ControlsMenu.h>
#include <Services/ModKeys.h>

#include <Games/Skyrim/Interface/IMenu.h>
#include <Games/Skyrim/Interface/MenuControls.h>
#include <Interface/UI.h>

#include <DInputHook.hpp>

#include <atomic>
#include <chrono>

// The game fills the list through a callback of the journal menu ("RequestInputMappings"). After it has, rows of our own are put at
// the end: their objects are made by calling it once more, so the game makes and frees them like its own. A click on a row of ours is
// ours from start to end, the game never remaps anything for it, so keys may be shared with the game's own.
// The movie is spoken to through its virtual table, slot numbers from powerof3's CommonLibSSE (RE/G/GFxMovie.h).
namespace
{
using Clock = std::chrono::steady_clock;

constexpr const char* kList = "_root.tgKeys";
constexpr const char* kPage = "_root.QuestJournalFader.Menu_mc.SystemFader.Page_mc";
constexpr uint32_t kFirstSortIndex = 1000;

// What the game's menus are told (RE/I/InputEvent.h, RE/B/ButtonEvent.h)
struct Press
{
    void* pSteps;
    uint32_t Device; // 0 keyboard, 1 mouse, 2 gamepad
    uint32_t Type;   // 0 for a button
    Press* pNext;
    void* pName;
    uint32_t Key, pad24;
    float Value;   // 0 when it's let go
    float HeldFor; // 0 when it was just pressed
};
static_assert(offsetof(Press, Key) == 0x20 && offsetof(Press, Value) == 0x28);

template <class TReturn, class... TArgs> TReturn Ask(void* apMovie, size_t aSlot, TArgs... aArgs) noexcept
{
    using TFunction = TReturn (*)(void*, TArgs...);
    return reinterpret_cast<TFunction>((*static_cast<void***>(apMovie))[aSlot])(apMovie, aArgs...);
}
bool SetVariable(void* apMovie, const std::string& acPath, const GFxValue& acValue) noexcept
{
    return Ask<bool, const char*, const GFxValue*, uint32_t>(apMovie, 0x10, acPath.c_str(), &acValue, 0);
}
// Only for numbers and yes or no: anything else would have to be let go of again
bool GetVariable(void* apMovie, const std::string& acPath, GFxValue& aValue) noexcept
{
    return Ask<bool, GFxValue*, const char*>(apMovie, 0x11, &aValue, acPath.c_str());
}
uint32_t SizeOf(void* apMovie, const char* acpPath) noexcept
{
    return Ask<uint32_t, const char*>(apMovie, 0x14, acpPath);
}
bool Invoke(void* apMovie, const std::string& acPath, const GFxValue* apArgs, uint32_t aCount) noexcept
{
    return Ask<bool, const char*, GFxValue*, const GFxValue*, uint32_t>(apMovie, 0x17, acPath.c_str(), nullptr, apArgs, aCount);
}

GFxValue Number(double aNumber) noexcept
{
    GFxValue value{};
    value.type = GFxValue::kNumber;
    value.value.number = aNumber;
    return value;
}
GFxValue Text(const char* acpText) noexcept
{
    GFxValue value{};
    value.type = GFxValue::kString;
    value.value.pString = acpText;
    return value;
}
GFxValue Yes(bool aIsYes) noexcept
{
    GFxValue value{};
    value.type = GFxValue::kBoolean;
    value.value.boolean = aIsYes;
    return value;
}

FxDelegateHandler::CallbackFn* RealRequest = nullptr;
FxDelegateHandler::CallbackFn* RealRemap = nullptr;
FxDelegateHandler::CallbackFn* RealReset = nullptr;
bool s_areHooked = false;

void* s_pMovie = nullptr; // of the journal that shows our rows, nullptr when none does
uint32_t s_first = 0;     // how many rows the game has
uint32_t s_ahead = 0;     // 1 with the row of the combos page before them, ours come after them
bool s_isPage = false, s_isPageStale = false;
uint32_t s_page = 0;
std::atomic<bool> s_isCapturing{false};
ModKeys::Action s_action{};
uint32_t s_spentDevice = 0, s_spentKey = 0; // the press that was taken: the menus hear nothing of the rest of it either
bool s_isSpent = false;

std::string RowPath(uint32_t aAction) noexcept
{
    return std::string(kList) + "." + std::to_string(s_ahead + s_first + aAction + (s_ahead && aAction > ModKeys::kTalk ? 1 : 0));
}

GFxValue ButtonOf(uint32_t aAction) noexcept
{
    const uint32_t cButton = ModKeys::Button(ModKeys::Code(static_cast<ModKeys::Action>(aAction)));
    return cButton ? Number(cButton) : GFxValue{}; // without one the list writes ???
}

void TellChatKey() noexcept
{
    constexpr unsigned long kRightControl = 0x9D;
    TiltedPhoques::DInputHook::Get().SetToggleKeys({ModKeys::Button(ModKeys::Code(ModKeys::kChat)), kRightControl});
}

// What the list draws is picked by name (quest_journal.swf, InputMappingList: "buttonName", then "buttonID" as a number when there is no picture)
std::string ArtOf(uint32_t aButton) noexcept
{
    static constexpr const char* s_keys[]{
        "",  "Esc", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Hyphen", "Equal", "Backspace", "Tab",                  // 0x00
        "Q", "W",   "E", "R", "T", "Y", "U", "I", "O", "P", "Bracketleft", "Bracketright", "Enter", "L-Ctrl", "A", "S",       // 0x10
        "D", "F",   "G", "H", "J", "K", "L", "Semicolon", "Quotesingle", "Tilde", "L-Shift", "Backslash", "Z", "X", "C", "V", // 0x20
        "B", "N",   "M", "Comma", "Period", "Slash", "R-Shift", "NumPadMult", "L-Alt", "Space", "CapsLock", "F1", "F2", "F3", "F4", "F5",
        "F6", "F7", "F8", "F9", "F10", "", "ScrollLock", "", "", "NumPad9", "NumPadMinus", "", "", "", "NumPadPlus", "", // 0x40
        "", "", "NumPad0", "NumPadDec", "", "", "", "F11", "F12"};                                                        // 0x50
    if (aButton < std::size(s_keys))
        return s_keys[aButton];
    if (aButton >= 256 && aButton < 264)
        return "Mouse" + std::to_string(aButton - 255);
    switch (aButton)
    {
    case 0x9D: return "R-Ctrl";
    case 0xB5: return "NumPadDivide";
    case 0xB8: return "R-Alt";
    case 0xC5: return "Pause";
    case 0xC7: return "Home";
    case 0xC8: return "Up";
    case 0xC9: return "PgUp";
    case 0xCB: return "Left";
    case 0xCD: return "Right";
    case 0xCF: return "End";
    case 0xD0: return "Down";
    case 0xD1: return "PgDn";
    case 0xD2: return "Insert";
    case 0xD3: return "Delete";
    default: return {};
    }
}

void SetButtons(void* apMovie) noexcept
{
    for (uint32_t i = 0; i < ModKeys::kCount; ++i)
    {
        const std::string cArt = ArtOf(ModKeys::Button(ModKeys::Code(static_cast<ModKeys::Action>(i))));
        SetVariable(apMovie, RowPath(i) + ".buttonName", Text(cArt.c_str()));
        SetVariable(apMovie, RowPath(i) + ".buttonID", ButtonOf(i));
    }
}

// The names the translation file knows them by: $tg_<this>
constexpr const char* s_texts[ModKeys::kCount]{"tg_special", "tg_weapon", "tg_claws", "tg_kick", "tg_uppercut", "tg_flip",  "tg_spin",    "tg_grab",    "tg_sweep",    "tg_palm",   "tg_body",    "tg_style",
                                               "tg_talk",    "tg_wheel",  "tg_wartable", "tg_map", "tg_hands",  "tg_handover", "tg_joint", "tg_shackle", "tg_chain",    "tg_chat",   "tg_update", "tg_partner", "tg_callyes", "tg_callno", "tg_backup"};

// The row that opens the combos page: the first of the list, whatever key it has been given
constexpr const char* kCombos = "tg_combos";
constexpr uint32_t kOwnRows = ModKeys::kCount + 2; // the keys, the combos page and the microphone's switch
bool s_isFlip = false, s_shownOpen = false; // what the two rows read now
const char* MicText() noexcept
{
    return ModKeys::IsMicOpen() ? "tg_mic_open" : "tg_mic_hold";
}
const char* TalkText() noexcept
{
    return ModKeys::IsMicOpen() ? "tg_mute" : "tg_talk";
}
std::string MicRow() noexcept
{
    return std::string(kList) + "." + std::to_string(s_ahead ? s_first + ModKeys::kTalk + 2 : s_first + ModKeys::kCount + 1);
}
std::string CombosRow() noexcept
{
    return std::string(kList) + "." + std::to_string(s_ahead ? 0 : s_first + ModKeys::kCount);
}
void SetCombosButton(void* apMovie) noexcept
{
    SetVariable(apMovie, CombosRow() + ".buttonName", Text("Enter"));
    SetVariable(apMovie, CombosRow() + ".buttonID", GFxValue{});
}

// The game's own request, kept to ask once more when the game has made the list anew
FxDelegateArgs s_request{};
GFxValue s_array{};

// Puts our rows behind the game's, which are all the list in _root.tgKeys has
bool AddRows(void* apMovie) noexcept
{
    const uint32_t cGame = SizeOf(apMovie, kList);
    uint32_t size = cGame;
    while (cGame && size < cGame + kOwnRows)
    {
        RealRequest(&s_request); // the game's own rows once more, to be made into ours
        const uint32_t cNow = SizeOf(apMovie, kList);
        if (cNow <= size)
            break;
        size = cNow;
    }
    if (size < cGame + kOwnRows)
    {
        spdlog::warn("Controls: no rows for the mod's keys, the game has {} of {}", cGame, size);
        return false;
    }
    const GFxValue cCut[]{Number(cGame + kOwnRows), Number(100000)};
    Invoke(apMovie, std::string(kList) + ".splice", cCut, 2);
    s_first = cGame;
    s_ahead = 0;
    bool isDone = true;
    for (uint32_t i = 0; i < ModKeys::kCount; ++i)
    {
        isDone &= SetVariable(apMovie, RowPath(i) + ".text", Text(s_texts[i]));
        isDone &= SetVariable(apMovie, RowPath(i) + ".sortIndex", Number(kFirstSortIndex + i));
    }
    SetButtons(apMovie);
    isDone &= SetVariable(apMovie, CombosRow() + ".text", Text(kCombos));
    // here the rows are still in the order they were made
    const std::string cMic = std::string(kList) + "." + std::to_string(cGame + ModKeys::kCount + 1);
    isDone &= SetVariable(apMovie, cMic + ".text", Text(MicText()));
    isDone &= SetVariable(apMovie, cMic + ".sortIndex", Number(kFirstSortIndex + ModKeys::kTalk + 0.5));
    isDone &= SetVariable(apMovie, cMic + ".buttonName", Text("Enter"));
    isDone &= SetVariable(apMovie, cMic + ".buttonID", GFxValue{});
    isDone &= SetVariable(apMovie, RowPath(ModKeys::kTalk) + ".text", Text(TalkText()));
    s_shownOpen = ModKeys::IsMicOpen();
    isDone &= SetVariable(apMovie, CombosRow() + ".sortIndex", Number(-1));
    SetCombosButton(apMovie);
    // Sorted here as the list sorts itself, so that the row numbers are known
    const GFxValue cBy[]{Text("sortIndex"), Number(16)}; // Array.NUMERIC
    Invoke(apMovie, std::string(kList) + ".sortOn", cBy, 2);
    GFxValue first{};
    s_ahead = GetVariable(apMovie, std::string(kList) + ".0.sortIndex", first) && first.GetType() == GFxValue::kNumber && first.value.number == -1 ? 1 : 0;
    spdlog::info("Controls: {} rows of the game and {} of the mod, {}, combos {}", cGame, static_cast<uint32_t>(ModKeys::kCount), isDone ? "all written" : "NOT all written", s_ahead ? "on top" : "at the end");
    return true;
}

#include "ComboPage.inl"

void HookRequest(const FxDelegateArgs* apArgs)
{
    RealRequest(apArgs);
    if (!apArgs || !apArgs->pMovieView || apArgs->GetArgCount() < 1 || (*apArgs)[0].GetType() != GFxValue::kArray)
        return spdlog::warn("Controls: the list isn't what it was");
    void* const pMovie = apArgs->pMovieView;
    s_pMovie = nullptr;
    if (!SetVariable(pMovie, kList, (*apArgs)[0]))
        return spdlog::warn("Controls: the list can't be held on to");
    // The array stays where it is as long as the menu has it, so the copy can be handed to the game again
    s_request = *apArgs;
    s_array = (*apArgs)[0];
    s_request.pArgs = &s_array;
    s_request.numArgs = 1;
    if (AddRows(pMovie))
        s_pMovie = pMovie;
}

void HookRemap(const FxDelegateArgs* apArgs)
{
    if (apArgs && apArgs->pMovieView && apArgs->GetArgCount() >= 1 && (*apArgs)[0].IsString())
    {
        const std::string_view cName = (*apArgs)[0].GetString();
        if (cName == kCombos)
        {
            s_pMovie = apArgs->pMovieView;
            s_isPage = s_isPageStale = true;
            s_page = 0;
            spdlog::info("Controls: the combos page");
            return;
        }
        if (cName == "tg_mic_open" || cName == "tg_mic_hold")
        {
            s_pMovie = apArgs->pMovieView;
            s_isFlip = true; // done at the next look, when the menu is through with the click
            return;
        }
        for (uint32_t i = 0; i < ModKeys::kCount; ++i)
        {
            if (cName == s_texts[i] || (i == ModKeys::kTalk && cName == "tg_mute"))
            {
                s_action = static_cast<ModKeys::Action>(i);
                s_pMovie = apArgs->pMovieView;
                s_isCapturing = true;
                spdlog::info("Controls: waits for the key of {}", s_texts[i]);
                return;
            }
        }
    }
    RealRemap(apArgs);
}

void HookReset(const FxDelegateArgs* apArgs)
{
    ModKeys::Reset();
    TellChatKey();
    RealReset(apArgs);
}

// Ends the waiting the way the game does: false writes "That button is reserved."
void Finish(void* apMovie, bool aIsTaken, const std::string& acWarning) noexcept
{
    s_isCapturing = false;
    // The menu would save the game's own keys on the way out because of it, though none of them changed
    GFxValue was{};
    const std::string cChanged = std::string(kPage) + ".bSettingsChanged";
    const bool cKnows = GetVariable(apMovie, cChanged, was) && was.GetType() == GFxValue::kBoolean;
    const GFxValue cTaken = Yes(aIsTaken);
    if (!Invoke(apMovie, std::string(kPage) + ".onFinishRemapMode", &cTaken, 1))
        spdlog::warn("Controls: the menu didn't take the end of it");
    if (cKnows)
        SetVariable(apMovie, cChanged, was);
    if (!acWarning.empty())
        SetVariable(apMovie, std::string(kPage) + ".ErrorText.text", Text(acWarning.c_str()));
}

void Take(uint32_t aDevice, uint32_t aKey) noexcept
{
    void* const pMovie = s_pMovie;
    const uint32_t cButton = aDevice == 1 ? 256 + aKey : aKey;
    s_isSpent = true, s_spentDevice = aDevice, s_spentKey = aKey;
    if (cButton == 0x01) // Esc: nothing changes
        return Finish(pMovie, true, {});
    int key = 0;
    if (cButton != 0xD3) // Delete: no key
    {
        key = ModKeys::FromButton(cButton);
        if (!key || ModKeys::IsNeeded(key))
            return Finish(pMovie, false, {});
        // These two are read where the mouse never comes
        if ((s_action == ModKeys::kWarTable || s_action == ModKeys::kChat) && aDevice == 1)
            return Finish(pMovie, false, {});
    }
    else if (s_action == ModKeys::kChat)
        return Finish(pMovie, false, {});
    ModKeys::Set(s_action, key);
    TellChatKey();
    SetButtons(pMovie);
    std::string warning;
    if (const std::string cOthers = key ? ModKeys::Shares(s_action) : std::string(); !cOthers.empty())
        warning = ModKeys::NameOf(key) + " is also: " + cOthers + ".";
    // The rows above are the game's own
    for (uint32_t i = s_ahead; key && warning.empty() && i < s_ahead + s_first; ++i)
    {
        GFxValue art{}; // mouse buttons are numbered like keys there, the picture's name tells them apart
        if (GetVariable(pMovie, std::string(kList) + "." + std::to_string(i) + ".buttonName", art) && art.IsString() && art.GetString() && ArtOf(cButton) == art.GetString())
            warning = ModKeys::NameOf(key) + (s_action <= ModKeys::kStyle ? " is also a key of Skyrim above. With fists or blades out the mod's fight keys win." : " is also a key of Skyrim above.");
    }
    Finish(pMovie, true, warning);
}

// The game's own remap writes into every row of the list: ours get their keys back
void KeepRows() noexcept
{
    static Clock::time_point s_next{};
    const auto cNow = Clock::now();
    if (!s_pMovie || s_isCapturing || s_isPage || cNow < s_next)
        return;
    s_next = cNow + std::chrono::milliseconds(150);
    const uint32_t cSize = SizeOf(s_pMovie, kList);
    // After one of its own rows got a new key the game makes the list anew, without ours
    if (cSize && cSize == s_first)
    {
        if (!AddRows(s_pMovie))
            s_pMovie = nullptr;
        else
            Invoke(s_pMovie, std::string(kPage) + ".MappingList.InvalidateData", nullptr, 0);
        return;
    }
    if (cSize != s_first + kOwnRows)
        return;
    bool isWrong = false;
    GFxValue given{};
    if (GetVariable(s_pMovie, CombosRow() + ".buttonID", given) && given.GetType() == GFxValue::kNumber)
        SetCombosButton(s_pMovie), isWrong = true;
    if (GFxValue mic{}; GetVariable(s_pMovie, MicRow() + ".buttonID", mic) && mic.GetType() == GFxValue::kNumber)
    {
        SetVariable(s_pMovie, MicRow() + ".buttonName", Text("Enter"));
        SetVariable(s_pMovie, MicRow() + ".buttonID", GFxValue{});
        isWrong = true;
    }
    if (s_shownOpen != ModKeys::IsMicOpen())
    {
        s_shownOpen = ModKeys::IsMicOpen();
        SetVariable(s_pMovie, MicRow() + ".text", Text(MicText()));
        SetVariable(s_pMovie, RowPath(ModKeys::kTalk) + ".text", Text(TalkText()));
        isWrong = true;
    }
    for (uint32_t i = 0; i < ModKeys::kCount; ++i)
    {
        GFxValue button{};
        const GFxValue cMeant = ButtonOf(i);
        const bool cHas = GetVariable(s_pMovie, RowPath(i) + ".buttonID", button) && button.GetType() == GFxValue::kNumber;
        isWrong |= cMeant.GetType() == GFxValue::kNumber ? !cHas || button.value.number != cMeant.value.number : cHas;
    }
    if (!isWrong)
        return;
    SetButtons(s_pMovie);
    Invoke(s_pMovie, std::string(kPage) + ".MappingList.UpdateList", nullptr, 0);
}

// Every callback the journal has, by name. Asking it again changes nothing
struct Collector : FxDelegateHandler::CallbackProcessor
{
    void Process(const void* apName, FxDelegateHandler::CallbackFn* apMethod) override
    {
        // GString: a pointer whose two lowest bits say where it lives, the letters 12 bytes in
        const char* const cpName = reinterpret_cast<const char*>((*static_cast<const uintptr_t*>(apName) & ~uintptr_t(3)) + 12);
        if (!std::strcmp(cpName, "RequestInputMappings"))
            RealRequest = apMethod;
        else if (!std::strcmp(cpName, "StartRemapMode"))
            RealRemap = apMethod;
        else if (!std::strcmp(cpName, "ResetControlsToDefaults"))
            RealReset = apMethod;
    }
};

// The system tab is a part of the journal menu and has calls of its own (RE/J/JournalMenu.h: systemTab at 0x98, Accept is its step 1)
constexpr size_t kSystemTab = 0x98;

void Register(void* apHandler, FxDelegateHandler::CallbackProcessor& aCollector) noexcept
{
    using TAccept = void (*)(void*, FxDelegateHandler::CallbackProcessor*);
    reinterpret_cast<TAccept>((*static_cast<void***>(apHandler))[1])(apHandler, &aCollector);
}

// A table of steps of the game's own, like the menu's. Another game version may have something else there
bool HasSteps(const void* apOf, const void* apLike) noexcept
{
    MEMORY_BASIC_INFORMATION there{}, known{};
    const void* const cpSteps = *static_cast<const void* const*>(apOf);
    return cpSteps && VirtualQuery(cpSteps, &there, sizeof(there)) && VirtualQuery(*static_cast<const void* const*>(apLike), &known, sizeof(known)) && there.AllocationBase == known.AllocationBase;
}

void HookJournal(IMenu* apMenu) noexcept
{
    s_areHooked = true;
    Collector collector;
    void* const pTab = reinterpret_cast<uint8_t*>(apMenu) + kSystemTab;
    if (HasSteps(pTab, apMenu))
        Register(pTab, collector);
    if (!RealRequest || !RealRemap || !RealReset)
        return spdlog::warn("Controls: the journal hasn't got the three calls, the mod's keys stay as they are");
    TP_HOOK_IMMEDIATE(&RealRequest, HookRequest);
    TP_HOOK_IMMEDIATE(&RealRemap, HookRemap);
    TP_HOOK_IMMEDIATE(&RealReset, HookReset);
    spdlog::info("Controls: the mod's keys go into the Controls list");
}

// A press while the combos page is open
void Turn(uint32_t aDevice, uint32_t aKey) noexcept
{
    const bool cIsKeys = aDevice == 0, cIsMouse = aDevice == 1, cIsPad = aDevice == 2;
    // Esc, Tab, right click, B and Start
    if ((cIsKeys && (aKey == 0x01 || aKey == 0x0F || aKey == 0x0E)) || (cIsMouse && aKey == 1) || (cIsPad && (aKey == 0x2000 || aKey == 0x0010)))
    {
        s_isPage = s_isPageStale = false;
        s_isSpent = true, s_spentDevice = aDevice, s_spentKey = aKey;
        RemovePage(s_pMovie);
        return Finish(s_pMovie, true, {});
    }
    uint32_t forward = 0x20, back = 0x1E; // D and A, or wherever walking right and left are
    for (const GameKey& cKey : s_gameKeys)
    {
        if (!std::strcmp(cKey.cpToken, "D") && cKey.Button)
            forward = cKey.Button;
        if (!std::strcmp(cKey.cpToken, "A") && cKey.Button)
            back = cKey.Button;
    }
    // wheel down is 9, wheel up 8
    if ((cIsKeys && (aKey == forward || aKey == 0xCD || aKey == 0x39 || aKey == 0x1C)) || (cIsMouse && (aKey == 0 || aKey == 9)) || (cIsPad && (aKey == 0x1000 || aKey == 0x0200)))
        ++s_page, s_isPageStale = true;
    else if ((cIsKeys && (aKey == back || aKey == 0xCB)) || (cIsMouse && aKey == 8) || (cIsPad && aKey == 0x0100))
        s_page = s_page ? s_page - 1 : static_cast<uint32_t>(Pages().size()) - 1, s_isPageStale = true;
}

void FlipMic() noexcept
{
    if (!s_isFlip || !s_pMovie)
        return;
    s_isFlip = false;
    ModKeys::SetMicOpen(!ModKeys::IsMicOpen());
    Finish(s_pMovie, true, {}); // KeepRows writes the two rows
}

void ShowPage() noexcept
{
    if (!s_isPage || !s_isPageStale || !s_pMovie)
        return;
    s_isPageStale = false;
    ReadGameKeys(s_pMovie);
    DrawPage(s_pMovie, s_page);
}

using TProcess = uint32_t(__fastcall*)(MenuControls*, Press* const*, void*);
TProcess RealProcess = nullptr;

uint32_t __fastcall HookProcess(MenuControls* apControls, Press* const* apEvents, void* apSource)
{
    static const BSFixedString* s_pJournal = new BSFixedString("Journal Menu");
    UI* const pUI = UI::Get();
    const bool cIsOpen = pUI && pUI->GetMenuOpen(*s_pJournal);
    if (!cIsOpen)
    {
        s_pMovie = nullptr;
        s_isCapturing = s_isPage = false;
    }
    else if (IMenu* const pMenu = pUI->FindMenuByName(*s_pJournal))
    {
        if (!s_areHooked)
            HookJournal(pMenu);
        else if (s_pMovie && pMenu->uiMovie != s_pMovie)
        {
            spdlog::info("Controls: another journal than the one with the rows");
            s_pMovie = nullptr;
            s_isCapturing = s_isPage = false;
        }
        else
            FlipMic(), KeepRows(), ShowPage();
    }

    if (!s_isCapturing && !s_isSpent && !s_isPage)
        return RealProcess(apControls, apEvents, apSource);

    std::vector<Press*> all, others;
    for (Press* pEvent = apEvents ? *apEvents : nullptr; pEvent; pEvent = pEvent->pNext)
    {
        all.push_back(pEvent);
        if (pEvent->Type != 0)
            others.push_back(pEvent);
        else if (s_isSpent && pEvent->Device == s_spentDevice && pEvent->Key == s_spentKey)
            s_isSpent = pEvent->Value != 0.f;
        else if (s_isPage)
        {
            if (pEvent->Value != 0.f && pEvent->HeldFor == 0.f)
                Turn(pEvent->Device, pEvent->Key);
        }
        else if (!s_isCapturing)
            others.push_back(pEvent);
        // a fresh press on the keyboard or one of the mouse's buttons, not its wheel
        else if (pEvent->Value != 0.f && pEvent->HeldFor == 0.f && (pEvent->Device == 0 || (pEvent->Device == 1 && pEvent->Key < 5)))
            Take(pEvent->Device, pEvent->Key);
    }
    // The menus get the list without the taken ones, everybody behind them has all of it again
    const auto cLink = [](const std::vector<Press*>& acList) {
        for (size_t i = 0; i < acList.size(); ++i)
            acList[i]->pNext = i + 1 < acList.size() ? acList[i + 1] : nullptr;
    };
    cLink(others);
    Press* const pFirst = others.empty() ? nullptr : others[0];
    const uint32_t cResult = RealProcess(apControls, &pFirst, apSource);
    cLink(all);
    return cResult;
}
} // namespace

namespace ControlsMenu
{
void Tick() noexcept
{
    constexpr size_t kProcess = 1;
    MenuControls* const pControls = RealProcess ? nullptr : MenuControls::GetInstance();
    if (!pControls)
        return;
    void** const pSteps = *reinterpret_cast<void***>(pControls);
    DWORD before = 0;
    if (!VirtualProtect(pSteps + kProcess, sizeof(void*), PAGE_READWRITE, &before))
        return;
    RealProcess = reinterpret_cast<TProcess>(pSteps[kProcess]);
    pSteps[kProcess] = reinterpret_cast<void*>(&HookProcess);
    VirtualProtect(pSteps + kProcess, sizeof(void*), before, &before);
}

bool IsCapturing() noexcept
{
    return s_isCapturing || s_isPage;
}
} // namespace ControlsMenu
