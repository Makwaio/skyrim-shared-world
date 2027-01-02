#include <TiltedOnlinePCH.h>

// Testing aid, does nothing for players: with STR_TESTDIR set, lines written to <dir>\cmd_<process id>.txt run as
// console commands, and "@state" writes what this game sees to <dir>\state_<process id>.txt

#include <EquipManager.h>
#include <World.h>
#include <OverlayApp.hpp>
#include <Services/MapHands.h>
#include <Services/RuinService.h>
#include <Services/BattleService.h>
#include <Services/HitFeel.h>
#include <Services/FeetGuard.h>
#include <Services/GateService.h>
#include <Services/GoreService.h>
#include <Services/ExecutionService.h>
#include <Services/OverlayService.h>
#include <Services/OwnNature.h>
#include <Forms/TESFaction.h>
#include <Services/SharedCharacter.h>
#include <Services/WorldDropsService.h>
#include <Services/TransportService.h>
#include <Services/NpcTalkService.h>
#include <Services/NpcWatchService.h>
#include <Services/ShackleService.h>
#include <Services/NpcMovesService.h>
#include <Services/SpecialAttackService.h>
#include <Services/BrawlService.h>
#include <Services/TakedownService.h>
#include <Services/RiderService.h>
#include <Services/TerritoryService.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Structs/BattleGround.h>
#include <Services/VoiceService.h>
#include <Services/ModKeys.h>
#include <Messages/SendChatMessageRequest.h>

#include <Components/TESFullName.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESNPC.h>
#include <Forms/TESQuest.h>
#include <Services/QuestService.h>
#include <Services/PapyrusService.h>
#include <Services/WorldMarksService.h>
#include <Forms/TESRace.h>
#include <Forms/TESWorldSpace.h>
#include <Camera/PlayerCamera.h>
#include <AI/Movement/PlayerControls.h>
#include <Interface/IMenu.h>
#include <Interface/UI.h>
#include <Games/Misc/MenuTopicManager.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Games/ActorExtension.h>
#include <Games/TES.h>
#include <Games/References.h>

#include <filesystem>
#include <fstream>
#include <sstream>

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

bool SaveForTest(const char* acpName) noexcept;
void WriteGpuWatch(const std::string& acPath) noexcept;
void TryGpuFree(int aStep) noexcept;
void ProcessKeyboard(uint16_t aKey, uint16_t aScanCode, cef_key_event_type_t aType, bool aE0, bool aE1);

namespace
{
const std::string& TestDir() noexcept
{
    static const std::string s_dir = []() {
        char buffer[512]{};
        const DWORD cSize = GetEnvironmentVariableA("STR_TESTDIR", buffer, sizeof(buffer));
        return std::string(buffer, cSize < sizeof(buffer) ? cSize : 0);
    }();
    return s_dir;
}

// A test game stays behind the other windows and never gets the focus, so it can't take the mouse from whoever uses the PC
decltype(&CreateWindowExA) RealCreateWindowExA = nullptr;
decltype(&ShowWindow) RealShowWindow = nullptr;
decltype(&SetForegroundWindow) RealSetForegroundWindow = nullptr;
decltype(&SetFocus) RealSetFocus = nullptr;

void StayBehind(HWND aWindow) noexcept
{
    SetWindowPos(aWindow, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

HWND WINAPI HookCreateWindowExA(DWORD aExStyle, LPCSTR apClass, LPCSTR apName, DWORD aStyle, int aX, int aY, int aWidth, int aHeight, HWND aParent, HMENU aMenu, HINSTANCE aInstance, LPVOID apParam)
{
    if (aParent)
        return RealCreateWindowExA(aExStyle, apClass, apName, aStyle, aX, aY, aWidth, aHeight, aParent, aMenu, aInstance, apParam);
    const HWND cWindow = RealCreateWindowExA(aExStyle | WS_EX_NOACTIVATE, apClass, apName, aStyle, aX, aY, aWidth, aHeight, aParent, aMenu, aInstance, apParam);
    if (cWindow)
        StayBehind(cWindow);
    return cWindow;
}

BOOL WINAPI HookShowWindow(HWND aWindow, int aShow)
{
    if (aShow == SW_HIDE || aShow == SW_MINIMIZE || (GetWindowLongPtrA(aWindow, GWL_STYLE) & WS_CHILD))
        return RealShowWindow(aWindow, aShow);
    const BOOL cResult = RealShowWindow(aWindow, SW_SHOWNOACTIVATE);
    StayBehind(aWindow);
    return cResult;
}

BOOL WINAPI HookSetForegroundWindow(HWND)
{
    return TRUE;
}

HWND WINAPI HookSetFocus(HWND)
{
    return nullptr;
}

TiltedPhoques::Initializer s_quietWindow([]() {
    if (TestDir().empty())
        return;
    RealCreateWindowExA = &CreateWindowExA;
    RealShowWindow = &ShowWindow;
    RealSetForegroundWindow = &SetForegroundWindow;
    RealSetFocus = &SetFocus;
    TP_HOOK_IMMEDIATE(&RealCreateWindowExA, HookCreateWindowExA);
    TP_HOOK_IMMEDIATE(&RealShowWindow, HookShowWindow);
    TP_HOOK_IMMEDIATE(&RealSetForegroundWindow, HookSetForegroundWindow);
    TP_HOOK_IMMEDIATE(&RealSetFocus, HookSetFocus);
});

std::string PathOf(const char* acpKind) noexcept
{
    return TestDir() + "\\" + acpKind + "_" + std::to_string(GetCurrentProcessId()) + ".txt";
}

void RunConsoleLine(const std::string& acLine) noexcept
{
    using TExecuteCommand = void(const FxDelegateArgs* apArgs);
    POINTER_SKYRIMSE(TExecuteCommand, s_executeCommand, 51084);
    GFxValue value{};
    value.type = GFxValue::kString;
    value.value.pString = acLine.c_str();
    alignas(16) char storage[sizeof(FxDelegateArgs)]{};
    auto& args = *reinterpret_cast<FxDelegateArgs*>(storage);
    args.pArgs = &value;
    args.numArgs = 1;
    s_executeCommand.Get()(&args);
}

// Whether a weapon hangs on this part of the body: the hand or the back
static bool Holds(Actor* apActor, const char* acpNode) noexcept
{
    BSFixedString name(acpNode);
    auto* pRoot = apActor->GetNiNode();
    auto* pNode = pRoot ? static_cast<NiNode*>(pRoot->GetByName(name)) : nullptr;
    for (uint16_t i = 0; pNode && i < pNode->children.length; ++i)
        if (pNode->children.data[i])
            return true;
    return false;
}

void WriteState() noexcept
{
    std::ofstream out(PathOf("state"), std::ios::trunc);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->baseForm)
    {
        out << "no player\n";
        return;
    }
    const auto line = [&](Actor* apActor, float aDistance)
    {
        const auto* pNpc = Cast<TESNPC>(apActor->baseForm);
        auto* pExtension = apActor->GetExtension();
        out << fmt::format("{:08X} {:08X} '{}' hp {:.0f}/{:.0f}{}{}{}{}{} at {:.0f} {:.0f} {:.0f} dist {:.0f}\n", apActor->formID, apActor->baseForm ? apActor->baseForm->formID : 0, pNpc && pNpc->fullName.value.AsAscii() ? pNpc->fullName.value.AsAscii() : "?",
                           apActor->GetActorValue(24), apActor->GetActorPermanentValue(24), apActor->IsDead() ? " dead" : apActor->actorState.IsKnockedDown() ? " down" : "", fmt::format(" weapon {} hand {} back {}", apActor->actorState.GetWeaponState(), Holds(apActor, "WEAPON"), Holds(apActor, "WeaponBack")), apActor->IsInCombat() ? fmt::format(" fighting {:X}", apActor->GetCombatTarget() ? apActor->GetCombatTarget()->formID : 0) : std::string(), pExtension && pExtension->IsRemote() ? " remote" : "",
                           pExtension && pExtension->IsPlayer() ? " player" : "", apActor->position.x, apActor->position.y, apActor->position.z, aDistance);
    };
    out << fmt::format("online {} cell {:08X} world {:08X} level {} gold {} race {:08X}\n", World::Get().GetTransport().IsOnline(), pPlayer->parentCell ? pPlayer->parentCell->formID : 0, pPlayer->GetWorldSpace() ? pPlayer->GetWorldSpace()->formID : 0, pPlayer->GetLevel(),
                       pPlayer->GetGoldAmount(), pPlayer->race ? pPlayer->race->formID : 0);
    line(pPlayer, 0);
    for (const auto& item : pPlayer->GetActorInventory().Entries)
    {
        if (item.ExtraPoisonCount)
            out << fmt::format("poisoned: {:X} x{} poison {} effects {} magnitude {}\n", item.BaseId.BaseId, item.Count, item.ExtraPoisonCount, item.PoisonEffects.size(), item.PoisonEffects.empty() ? 0.f : item.PoisonEffects[0].Magnitude);
        if (item.BaseId.ModId == 0xFFFFFFFF)
            out << fmt::format("home-made: x{} poison {} effects {}\n", item.Count, item.EnchantData.IsWeapon, item.EnchantData.Effects.size());
        if (!item.CustomName.empty())
            out << fmt::format("named: {:X} x{} '{}' health {} worn {}\n", item.BaseId.BaseId, item.Count, item.CustomName.c_str(), item.ExtraHealth, item.IsWorn());
    }
    out << fmt::format("followers {:X} {:X}\n", SharedCharacter::GetFollower(0), SharedCharacter::GetFollower(1));
    out << "menus:";
    for (const char* cpMenu : {"Console", "MapMenu", "InventoryMenu", "Journal Menu", "Loading Menu", "Main Menu", "MessageBoxMenu", "GiftMenu", "Dialogue Menu", "RaceSex Menu", "Fader Menu", "TweenMenu", "MagicMenu", "FavoritesMenu", "Sleep/Wait Menu", "ContainerMenu", "HUD Menu"})
    {
        if (UI::Get()->GetMenuOpen(BSFixedString(cpMenu)))
            out << " [" << cpMenu << "]";
    }
    out << " camera " << (PlayerCamera::Get() && PlayerCamera::Get()->currentState ? static_cast<int>(PlayerCamera::Get()->currentState->id) : -1) << "\n";
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || !pActor->baseForm)
            continue;
        const float cX = pActor->position.x - pPlayer->position.x, cY = pActor->position.y - pPlayer->position.y, cZ = pActor->position.z - pPlayer->position.z;
        line(pActor, std::sqrt(cX * cX + cY * cY + cZ * cZ));
    }
}

static int32_t Damage(TESObjectREFR* apObject) noexcept
{
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(int32_t, ObjectReference, GetCurrentDestructionStage);
    return s_pGetCurrentDestructionStage(apObject);
}

// What is lying around, standing open, picked and locked in the cell this player is in, to compare two games
void WriteRefs() noexcept
{
    std::ofstream out(PathOf("refs"), std::ios::trunc);
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell)
        return;
    out << fmt::format("cell {:08X}\n", pPlayer->parentCell->formID);
    std::string drops = fmt::format("sharing {}\n", WorldDropsService::IsSharing());
    World::Get().ctx().at<WorldDropsService>().Describe(drops);
    out << drops;
    Vector<FormType> types;
    for (const int cType : {24, 26, 27, 28, 29, 30, 31, 32, 33, 38, 39, 41, 42, 43, 45, 46, 52})
        types.push_back(static_cast<FormType>(cType));
    for (TESObjectREFR* pRef : pPlayer->parentCell->GetRefsByFormTypes(types))
    {
        const auto cType = static_cast<int>(pRef->baseForm->formType);
        const auto* pName = Cast<TESFullName>(pRef->baseForm);
        const Lock* pLock = pRef->GetLock();
        size_t items = 0;
        std::string list;
        int64_t count = 0;
        if (cType == 28 || cType == 43)
        {
            for (const auto& entry : pRef->GetInventory().Entries)
            {
                ++items;
                const auto cItem = World::Get().GetModSystem().GetGameId(entry.BaseId);
                const TESForm* pItem = TESForm::GetById(cItem);
                list += fmt::format(" {:X}:{}x{}{}", cItem, pItem ? static_cast<int>(pItem->formType) : -1, entry.Count, entry.ContainsExtraData() ? "+" : "");
                if (entry.ExtraPoisonCount)
                    list += fmt::format("(poison {} of {} effects)", entry.ExtraPoisonCount, entry.PoisonEffects.size());
                if (!entry.CustomName.empty())
                    list += fmt::format("({})", entry.CustomName.c_str());
                count += entry.Count;
            }
        }
        if (cType != 28 && cType != 43)
        {
            list = fmt::format(" base {:X} x", pRef->baseForm->formID);
            for (const BSExtraData* pExtra = pRef->extraData.data; pExtra; pExtra = pExtra->next)
                list += fmt::format("{:X},", static_cast<uint32_t>(pExtra->GetType()));
        }
        const Actor* pWho = cType == 43 ? Cast<Actor>(pRef) : nullptr;
        out << fmt::format("{:08X} t{} '{}' open {}{}{}{}{}{} items {}/{}{} at {:.0f} {:.0f} {:.0f}\n", pRef->formID, cType, pName && pName->value.AsAscii() ? pName->value.AsAscii() : "", static_cast<int>(pRef->GetOpenState()),
                           pLock ? (pLock->IsLocked() ? " locked" : " unlocked") : "", pRef->IsDisabled() ? " disabled" : "", pRef->IsDeleted() ? " deleted" : "", (pRef->flags & (1 << 13)) ? " harvested" : (cType == 24 && Damage(pRef) > 0) ? " damaged" : "", pWho && pWho->IsDead() ? " dead" : "", items, count, list, pRef->position.x,
                           pRef->position.y, pRef->position.z);
    }
}
// Every quest that has gone anywhere: running, its stages and its objectives, to compare two games
struct Alias // BGSBaseAlias
{
    virtual ~Alias();
    virtual void Load();
    virtual void Init();
    virtual const BSFixedString& GetTypeName();
    BSFixedString Name;
    TESQuest* pQuest;
    uint32_t Id;
};

void WriteQuests() noexcept
{
    std::ofstream out(PathOf("quests"), std::ios::trunc);
    for (TESQuest* pQuest : ModManager::Get()->quests)
    {
        if (!pQuest || QuestService::GetSharedType(pQuest) == TESQuest::Type::None)
            continue;
        std::string stages, objectives;
        for (auto* pStage : pQuest->stages)
        {
            if (pStage && pStage->IsDone())
                stages += fmt::format("{},", pStage->stageIndex);
        }
        for (const auto* pObjective : pQuest->objectives)
        {
            if (pObjective && pObjective->state)
                objectives += fmt::format("{}:{},", pObjective->stageId, pObjective->state);
        }
        if (!pQuest->IsEnabled() && stages.empty())
            continue;
        std::string aliases;
        for (void* pEntry : pQuest->aliases)
        {
            auto* pAlias = static_cast<Alias*>(pEntry);
            if (!pAlias || !pQuest->IsEnabled())
                continue;
            const char* cpType = pAlias->GetTypeName().AsAscii();
            const bool cIsPlace = cpType && std::string_view(cpType) == "Loc";
            if (!cIsPlace) // a person or a thing
            {
                const auto* pRef = pQuest->GetAliasedRef(pAlias->Id);
                aliases += fmt::format("{}={:X},", pAlias->Id, pRef ? pRef->formID : 0);
            }
            else
            {
                using LocationAlias = Alias;
                PAPYRUS_FUNCTION(TESForm*, LocationAlias, GetLocation);
                const TESForm* pLocation = s_pGetLocation(pAlias);
                aliases += fmt::format("{}{}={:X},", pAlias->Id, cpType, pLocation ? pLocation->formID : 0);
            }
        }
        out << fmt::format("{:08X} {} '{}' stage {} {}{}{} done {} objectives {} aliases {}\n", pQuest->formID, pQuest->idName.AsAscii() ? pQuest->idName.AsAscii() : "", pQuest->fullName.value.AsAscii() ? pQuest->fullName.value.AsAscii() : "", pQuest->currentStage,
                           pQuest->IsEnabled() ? "running" : "stopped", (pQuest->flags & TESQuest::Completed) ? " completed" : "", (pQuest->flags & TESQuest::Failed) ? " failed" : "", stages, objectives, aliases);
    }
}
} // namespace

struct InputEvent;
extern InputEvent* (*g_testKeys)(InputEvent*);

// A key as the game's input gets to know it. Only the name says what it is for
struct HeldKey
{
    virtual ~HeldKey() = default;
    virtual bool HasIdCode() const { return true; }
    virtual const BSFixedString& UserEvent() const { return Name; }

    uint32_t Device = 0, Type = 0; // a button of the keyboard
    HeldKey* pNext = nullptr;
    BSFixedString Name{""};
    uint32_t IdCode = 0;
    uint32_t Pad = 0; // the game reads the value at 0x28
    float Value = 1.f, HeldFor = 0.f; // 0 when it's let go
};
static_assert(sizeof(HeldKey) == 0x30 && offsetof(HeldKey, Value) == 0x28);

struct Press
{
    HeldKey Key;
    float Seconds;
    std::chrono::steady_clock::time_point Since{};
};
static std::vector<std::unique_ptr<Press>> s_presses, s_letGo; // main thread only
static uint32_t s_inputs = 0;

static InputEvent* AddTestKeys(InputEvent* apFirst)
{
    ++s_inputs;
    s_letGo.clear();
    auto* pFirst = reinterpret_cast<HeldKey*>(apFirst);
    HeldKey** ppLast = &pFirst;
    while (*ppLast)
        ppLast = &(*ppLast)->pNext;
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_presses.begin(); it != s_presses.end();)
    {
        Press& press = **it;
        const bool cIsFirst = press.Since == std::chrono::steady_clock::time_point{};
        if (cIsFirst)
            press.Since = cNow;
        press.Key.HeldFor = std::chrono::duration<float>(cNow - press.Since).count(); // exactly 0 when it goes down
        press.Key.Value = press.Key.HeldFor < press.Seconds ? 1.f : 0.f;
        press.Key.pNext = nullptr;
        *ppLast = &press.Key;
        ppLast = &press.Key.pNext;
        if (cIsFirst || press.Key.Value == 0.f)
            spdlog::info("Key {} {} after {:.2f} s, input {}", press.Key.Name.AsAscii(), cIsFirst ? "down" : "up", press.Key.HeldFor, s_inputs);
        if (press.Key.Value != 0.f)
            ++it;
        else
        {
            s_letGo.push_back(std::move(*it)); // the game still reads it in this frame
            it = s_presses.erase(it);
        }
    }
    return reinterpret_cast<InputEvent*>(pFirst);
}
void UpdateTestCommands() noexcept
{
    if (TestDir().empty())
        return;
    // Without the window in front the game may read no keys. Then this gives it the test's
    if (g_testKeys)
        QueueMainLoopTask([]()
        {
            static uint32_t s_seen = 0;
            if (s_seen == s_inputs && PlayerControls::GetInstance())
            {
                using TProcess = uint32_t(PlayerControls*, InputEvent* const*, void*);
                POINTER_SKYRIMSE(TProcess, s_process, 42338);
                InputEvent* pNone = nullptr;
                s_process.Get()(PlayerControls::GetInstance(), &pNone, nullptr);
            }
            s_seen = s_inputs;
        });
    static std::chrono::steady_clock::time_point s_next{}, s_last{}, s_countedSince = std::chrono::steady_clock::now();
    static uint32_t s_frames = 0, s_slow = 0;
    static std::chrono::duration<float, std::milli> s_longest{};
    const auto cNow = std::chrono::steady_clock::now();
    if (s_last != std::chrono::steady_clock::time_point{})
    {
        const std::chrono::duration<float, std::milli> cTook = cNow - s_last;
        s_longest = std::max(s_longest, cTook);
        s_slow += cTook.count() > 50.f;
        ++s_frames;
    }
    s_last = cNow;
    if (cNow < s_next)
        return;
    s_next = cNow + std::chrono::milliseconds(300);

    const std::string cPath = PathOf("cmd");
    std::error_code ec;
    if (!std::filesystem::exists(cPath, ec))
        return;
    std::string text;
    {
        std::ifstream in(cPath);
        std::stringstream all;
        all << in.rdbuf();
        text = all.str();
    }
    if (text.find("@end") == std::string::npos)
        return; // still being written
    std::filesystem::remove(cPath, ec);
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
            line.pop_back();
        if (line.empty() || line == "@end")
            continue;
        spdlog::info("Test command: {}", line);
        if (line == "@state")
            QueueMainLoopTask([]() { WriteState(); });
        else if (line.rfind("@lie ", 0) == 0) // @lie <ref>: stays on the ground in this game until it is rebuilt
            QueueMainLoopTask([id = static_cast<uint32_t>(std::strtoul(line.c_str() + 5, nullptr, 16))]()
            {
                if (Actor* pActor = Cast<Actor>(TESForm::GetById(id)))
                    pActor->actorState.flags1 = (pActor->actorState.flags1 & ~(7u << 25)) | (2u << 25);
            });
        else if (line.rfind("@life ", 0) == 0) // @life <ref> <number>: a life state he shouldn't have
            QueueMainLoopTask([line]()
            {
                char* pEnd = nullptr;
                Actor* pActor = Cast<Actor>(TESForm::GetById(static_cast<uint32_t>(std::strtoul(line.c_str() + 6, &pEnd, 16))));
                if (pActor)
                    pActor->actorState.flags1 = (pActor->actorState.flags1 & ~ActorState::kLifeState) | (static_cast<uint32_t>(std::strtoul(pEnd, nullptr, 10)) & 0xF) << 21;
            });
        else if (line == "@feet 0" || line == "@feet 1" || line == "@feet 2" || line == "@feet 3") // whoever glides: 0 leave them, 1 put right, 2 and measure, 3 leave them and measure
            FeetGuard::Set(line.back() - '0');
        else if (line == "@lines 1" || line == "@lines 0") // whether those outside stand in rows
            BattleService::s_linesUp = line == "@lines 1";
        else if (line == "@gap 0" || line == "@gap 1" || line == "@gap 2" || line == "@gap 9") // tests, see s_gapWay
            BattleService::s_gapWay = line.back() - '0';
        else if (line == "@trace 1" || line == "@trace 0")
            BattleService::s_tracesGap = line.back() == '1';
        else if (line == "@push 0" || line == "@push 1" || line == "@push 2" || line == "@push 3") /* push61 */ // through a gap, and past those who have enough at them already
            BattleService::s_pushesOn = line.back() - '0';
        else if (line == "@hold 1" || line == "@hold 0") // whether those inside stay behind their shut gate
            BattleService::s_holdsGate = line == "@hold 1";
        else if (line == "@beside 1" || line == "@beside 0") // in front of a shut gate: do they turn to whoever stands beside them (TurnToBeside)
            BattleService::s_turnsToBeside = line == "@beside 1";
        else if (line == "@feet 0" || line == "@feet 1" || line == "@feet 2" || line == "@feet 3") // whoever glides: 0 leave them, 1 put right, 2 and measure, 3 leave them and measure
            FeetGuard::Set(line.back() - '0');
        else if (line == "@feel 1" || line == "@feel 0") // @feel 1: every blow and how it was shown, in the log
            HitFeel::Tell(line == "@feel 1");
        else if (line == "@quests")
            QueueMainLoopTask([]() { WriteQuests(); });
        else if (line.rfind("@av ", 0) == 0) // @av <ref> <number> <number>...: somebody's values, one line for each
            QueueMainLoopTask([line]()
            {
                char* pEnd = nullptr;
                Actor* pActor = Cast<Actor>(TESForm::GetById(static_cast<uint32_t>(std::strtoul(line.c_str() + 4, &pEnd, 16))));
                std::ofstream out(PathOf("av"), std::ios::trunc);
                while (pActor)
                {
                    char* pNext = nullptr;
                    const uint32_t cValue = static_cast<uint32_t>(std::strtoul(pEnd, &pNext, 10));
                    if (pNext == pEnd)
                        break;
                    pEnd = pNext;
                    out << cValue << " " << pActor->GetActorValue(cValue) << " of " << pActor->GetActorPermanentValue(cValue) << "\n";
                }
                out << "@end\n";
            });
        else if (line == "@battle") // the frame rate since the last time, and everybody in the battle
        {
            const float cSeconds = std::max(0.001f, std::chrono::duration<float>(cNow - s_countedSince).count());
            QueueMainLoopTask([frames = fmt::format("fps {:.1f} over {:.1f} s, longest frame {:.0f} ms, {} over 50 ms", static_cast<float>(s_frames) / cSeconds, cSeconds, s_longest.count(), s_slow)]()
            {
                const std::string cReport = World::Get().ctx().at<BattleService>().Report();
                std::ofstream out(PathOf("battle"), std::ios::trunc);
                out << frames << "\n" << cReport << "@end\n";
            });
            s_frames = s_slow = 0;
            s_longest = {};
            s_countedSince = cNow;
        }
        else if (line == "@ruins") // the houses and walls around that aren't as they were built
            spdlog::info("Test: ruins\n{}", World::Get().ctx().at<RuinService>().Describe());
        else if (line.rfind("@wheel ", 0) == 0) // @wheel <open, close, move x y, scroll n, click, go, next, state>: the command wheel
            World::Get().GetRunner().Queue([what = line.substr(7)]() { World::Get().ctx().at<BattleService>().TestWheel(what); });
        else if (line == "@refs")
            QueueMainLoopTask([]() { WriteRefs(); });
        else if (line.rfind("@take ", 0) == 0 || line.rfind("@put ", 0) == 0) // @take <container> <item> <count>, like the container menu does
        {
            QueueMainLoopTask(
                [line]()
                {
                    std::istringstream words(line);
                    std::string what, ref, item;
                    int32_t count = 1;
                    words >> what >> ref >> item >> count;
                    auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(std::strtoul(ref.c_str(), nullptr, 16)));
                    TESForm* pItem = TESForm::GetById(std::strtoul(item.c_str(), nullptr, 16));
                    TESObjectREFR* pFrom = what == "@take" ? pRef : PlayerCharacter::Get();
                    if (pRef && pItem)
                        pFrom->RemoveItem(static_cast<TESBoundObject*>(pItem), count, ITEM_REMOVE_REASON::kStoreInContainer, nullptr, what == "@take" ? PlayerCharacter::Get() : pRef);
                });
        }
        else if (line.rfind("@run ", 0) == 0) // @run <reference> <script function without arguments>
        {
            QueueMainLoopTask(
                [line]()
                {
                    std::istringstream words(line);
                    std::string what, ref, function;
                    words >> what >> ref >> function;
                    WorldMarksService::RunScript(Cast<TESObjectREFR>(TESForm::GetById(std::strtoul(ref.c_str(), nullptr, 16))), function.c_str());
                });
        }
        else if (line.rfind("@drink ", 0) == 0) // @drink <item>: straight to the function for it
            QueueMainLoopTask([cId = std::strtoul(line.c_str() + 7, nullptr, 16)]() {
                if (TESForm* pItem = TESForm::GetById(cId))
                    PlayerCharacter::Get()->DrinkPotion(static_cast<TESBoundObject*>(pItem), nullptr);
            });
        else if (line.rfind("@use ", 0) == 0) // @use <item>: eats, drinks or smokes it, or puts it on
            QueueMainLoopTask([cId = std::strtoul(line.c_str() + 5, nullptr, 16)]() {
                if (TESForm* pItem = TESForm::GetById(cId))
                    EquipManager::Get()->Equip(PlayerCharacter::Get(), pItem, nullptr, 1, nullptr, false, false, true, false);
            });
        else if (line.rfind("@draw ", 0) == 0) // @draw <1 or 0> [not for the others to see]: the player takes the weapon out or puts it away
            QueueMainLoopTask([cDraw = line[6] == '1', cSilent = line.size() > 7]() { cSilent ? PlayerCharacter::Get()->SetWeaponDrawnEx(cDraw) : PlayerCharacter::Get()->SetWeaponDrawn(cDraw); });
        else if (line == "@nature") // vampire, werewolf, sick, and the bounty in every hold
            QueueMainLoopTask([]() {
                const auto cState = OwnNature::Capture();
                auto& papyrus = World::Get().ctx().at<PapyrusService>();
                const void* pHas = papyrus.Get("Actor", "HasSpell");
                const void* pGold = papyrus.Get("Faction", "GetCrimeGold");
                std::string spells, gold;
                for (const uint32_t id : {0xB8780u, 0xF5B54u, 0x92C48u, 0x200283Bu})
                {
                    if (TESForm* pSpell = TESForm::GetById(id))
                        spells += fmt::format(" {:X}:{}", id, PapyrusFunction<bool, Actor, TESForm*>(pHas)(PlayerCharacter::Get(), pSpell));
                }
                if (TESForm* pEffect = TESForm::GetById(0xB8778))
                    spells += fmt::format(" sick {}", PapyrusFunction<bool, Actor, TESForm*>(papyrus.Get("Actor", "HasMagicEffect"))(PlayerCharacter::Get(), pEffect));
                for (const uint32_t id : {0x267EAu, 0x29DB0u, 0x2816Cu, 0x267E3u, 0x2816Bu, 0x2816Du, 0x2816Eu, 0x28170u, 0x2816Fu})
                {
                    auto* pFaction = Cast<TESFaction>(TESForm::GetById(id));
                    if (const int32_t cGold = pFaction ? PapyrusFunction<int32_t, TESFaction>(pGold)(pFaction) : 0)
                        gold += fmt::format(" {:X}:{}", id, cGold);
                }
                const auto* pRace = PlayerCharacter::Get()->race;
                spdlog::info("Nature: hunger {} fed {:.2f} turns {:.2f} race {:X}, cure running {} completed {} stage {}, spells{}, bounty{}", cState.VampireStatus, cState.LastFed, cState.TurnsOn, pRace ? pRace->formID : 0,
                             cState.IsCureRunning, cState.IsCureCompleted, cState.CureStage, spells, gold);
            });
        else if (line.rfind("@crime ", 0) == 0) // @crime <faction> <gold>
            QueueMainLoopTask([line]() {
                uint32_t id = 0;
                int32_t gold = 0;
                if (sscanf_s(line.c_str() + 7, "%x %d", &id, &gold) == 2)
                {
                    if (auto* pFaction = Cast<TESFaction>(TESForm::GetById(id)))
                        PapyrusFunction<void, TESFaction, int32_t>(World::Get().ctx().at<PapyrusService>().Get("Faction", "SetCrimeGold"))(pFaction, gold);
                }
            });
        else if (line == "@scripts") // what the scripts of traps and coffins say
            QueueMainLoopTask([]() {
                char path[512]{};
                GetEnvironmentVariableA("STR_TESTDIR", path, sizeof(path));
                std::ofstream(fmt::format("{}\\scripts_{}.txt", path, GetCurrentProcessId())) << WorldMarksService::DescribeScripts();
            });
        else if (line == "@purge") // models nothing uses any more
            QueueMainLoopTask([]() {
                using TPurge = void(bool);
                POINTER_SKYRIMSE(TPurge, s_purge, 76029);
                s_purge.Get()(true);
            });
        else if (line.rfind("@save ", 0) == 0) // the game as it is here, to compare with the other one
            QueueMainLoopTask([name = line.substr(6)]() { SaveForTest(name.c_str()); });
        else if (line == "@gpu") // textures and buffers that stay
            QueueMainLoopTask([]() { WriteGpuWatch(PathOf("gpu")); });
        else if (line.rfind("@gfree ", 0) == 0) // 1 flush, 2 unbind all, 3 trim
            QueueMainLoopTask([step = line.back() - 48]() { TryGpuFree(step); });
        else if (line.rfind("@named ", 0) == 0) // @named <item id> <name>: an item the player named
        {
            QueueMainLoopTask(
                [line]()
                {
                    const auto cSpace = line.find(' ', 7);
                    Inventory::Entry item{};
                    World::Get().GetModSystem().GetServerModId(std::strtoul(line.c_str() + 7, nullptr, 16), item.BaseId);
                    item.Count = 1;
                    item.ExtraHealth = 1.2f;
                    item.CustomName = line.substr(cSpace + 1).c_str();
                    PlayerCharacter::Get()->AddOrRemoveItem(item, true);
                });
        }
        else if (line.rfind("@poisoned ", 0) == 0 || line.rfind("@brew ", 0) == 0) // <weapon id> with a home-made poison on it, or the potion alone: @brew <0 potion, 1 poison>
        {
            QueueMainLoopTask(
                [line]()
                {
                    auto& modSystem = World::Get().GetModSystem();
                    Inventory::EffectItem effect{};
                    effect.Magnitude = 7.f;
                    effect.Duration = 3;
                    effect.RawCost = 11.f;
                    modSystem.GetServerModId(line.find("@brew 0") == 0 ? 0x3EB15 : 0x3EB42, effect.EffectId); // restore or damage health
                    Inventory::Entry item{};
                    item.Count = 1;
                    if (line[1] == 'p')
                    {
                        modSystem.GetServerModId(std::strtoul(line.c_str() + 10, nullptr, 16), item.BaseId);
                        item.ExtraPoisonId = GameId(0xFFFFFFFF, 1);
                        item.ExtraPoisonCount = 3;
                        item.PoisonEffects.push_back(effect);
                    }
                    else
                    {
                        item.BaseId = GameId(0xFFFFFFFF, 1);
                        item.Count = 2;
                        item.EnchantData.IsWeapon = line[6] == '1';
                        item.EnchantData.Effects.push_back(effect);
                    }
                    PlayerCharacter::Get()->AddOrRemoveItem(item, true);
                });
        }
        else if (line.rfind("@hire ", 0) == 0) // @hire <follower>, 0 for nobody
        {
            World::Get().GetRunner().Queue(
                [line]()
                {
                    SharedCharacter::Data data{};
                    data.Followers[0] = std::strtoul(line.c_str() + 6, nullptr, 16);
                    data.Followers[1] = SharedCharacter::GetFollower(1);
                    SharedCharacter::ApplyFollowers(data);
                });
        }
        else if (line.rfind("@chat ", 0) == 0)
        {
            SendChatMessageRequest request{};
            request.MessageType = kGlobalChat;
            request.ChatMessage = line.substr(6).c_str();
            World::Get().GetTransport().Send(request);
        }
        else if (line.rfind("@say ", 0) == 0) // @say <text>: to the NPC in front of this player
            World::Get().GetRunner().Queue([text = line.substr(5)]() { spdlog::info("Someone heard it: {}", World::Get().ctx().at<NpcTalkService>().Say(text)); });
        else if (line == "@puff" || line == "@pass") // the H key: a tap, or held down
            World::Get().GetRunner().Queue([isPuff = line == "@puff"]() { auto& talk = World::Get().ctx().at<NpcTalkService>(); isPuff ? talk.Puff() : talk.PassJoint(); });
        else if (line.rfind("@hand ", 0) == 0) // @hand <npc> <item> <count>: as if it was picked in the gift menu. @hand <npc>: the menu itself
        {
            unsigned npc = 0, item = 0;
            int count = 1;
            sscanf_s(line.c_str() + 6, "%x %x %d", &npc, &item, &count);
            World::Get().GetRunner().Queue([=]() { World::Get().ctx().at<NpcTalkService>().TestHand(npc, item, count); });
        }
        else if (line.rfind("@walk ", 0) == 0) // @walk <npc> <ref> <0 path, 1 offset, 2 stop> <speed>
        {
            unsigned npc = 0, target = 0;
            int how = 0;
            float speed = 0.5f;
            sscanf_s(line.c_str() + 6, "%x %x %d %f", &npc, &target, &how, &speed);
            World::Get().GetRunner().Queue([=]() { World::Get().ctx().at<NpcTalkService>().TestWalk(npc, target, how, speed); });
        }
        else if (line.rfind("@watch ", 0) == 0) // @watch fake <rule, 1 to 10 or W1 to W10> <npc>; @watch state <npc>; @watch on|off
            World::Get().GetRunner().Queue([what = line.substr(7)]() { World::Get().ctx().at<NpcWatchService>().Test(what); });
        else if (line.rfind("@body ", 0) == 0) // @body <npc> <look, revert, move, off, on, think or an animation event>
        {
            const auto cSpace = line.find(' ', 6);
            World::Get().GetRunner().Queue([id = static_cast<uint32_t>(std::strtoul(line.c_str() + 6, nullptr, 16)), what = cSpace == std::string::npos ? std::string("look") : line.substr(cSpace + 1)]()
                { World::Get().ctx().at<NpcTalkService>().TestBody(id, what); });
        }
        else if (line.rfind("@voice ", 0) == 0) // @voice <wav file>: as if it was said into the microphone
            World::Get().GetRunner().Queue([path = line.substr(7)]() { World::Get().ctx().at<VoiceService>().SendFile(path); });
        else if (line.rfind("@openmic ", 0) == 0) // @openmic on|off, or <wav file> [<wav file of what the PC plays>]: as if it was said near the open microphone
            World::Get().GetRunner().Queue([words = line.substr(9)]()
            {
                if (words == "on" || words == "off")
                    return ModKeys::SetMicOpen(words == "on");
                const size_t cAt = words.find(".wav ");
                World::Get().ctx().at<VoiceService>().OpenFile(words.substr(0, cAt == std::string::npos ? cAt : cAt + 4), cAt == std::string::npos ? std::string() : words.substr(cAt + 5));
            });
        else if (line.rfind("@key ", 0) == 0) // @key <virtual key, hex>: pressed and let go, in the F2 screen's own input code
            World::Get().GetRunner().Queue([key = static_cast<uint16_t>(std::strtoul(line.c_str() + 5, nullptr, 16))]()
            {
                const auto scan = static_cast<uint16_t>(MapVirtualKey(key, MAPVK_VK_TO_VSC));
                ProcessKeyboard(key, scan, KEYEVENT_KEYDOWN, false, false);
                if (key == VK_RETURN)
                    ProcessKeyboard(key, scan, KEYEVENT_CHAR, false, false);
                ProcessKeyboard(key, scan, KEYEVENT_KEYUP, false, false);
            });
        else if (line.rfind("@type ", 0) == 0) // @type <text>: letter by letter
            World::Get().GetRunner().Queue([text = line.substr(6)]()
            {
                for (const char c : text)
                    ProcessKeyboard(static_cast<uint8_t>(c), 0, KEYEVENT_CHAR, false, false);
            });
        else if (line == "@shackle" || line == "@shackle hold" || line == "@shackles") // the U key, a tap or held down; what there is, in the log
            QueueMainLoopTask([line]() { auto& shackles = World::Get().ctx().at<ShackleService>(); line == "@shackles" ? shackles.TestReport() : shackles.OnKey(line != "@shackle"); });
        else if (line.rfind("@cartseat ", 0) == 0) // @cartseat <0 to 5> <right> <ahead> <up> <degrees>: where somebody sits on a cart
        {
            uint32_t seat = 0;
            float right = 0.f, ahead = 0.f, up = 0.f, turn = 0.f;
            if (std::sscanf(line.c_str(), "@cartseat %u %f %f %f %f", &seat, &right, &ahead, &up, &turn) == 5)
                QueueMainLoopTask([=]() { World::Get().ctx().at<ShackleService>().TestSeat(seat, right, ahead, up, turn); });
        }
        else if (line.rfind("@dodge ", 0) == 0) // @dodge <-1 left to 1 right> <-1 back to 1 forward>: the sprint key while moving that way
            QueueMainLoopTask([line]()
            {
                struct Press { uint8_t pad0[0x28]{}; float Value{1.f}, HeldFor{}; } press{};
                float move[6]{};
                sscanf_s(line.c_str() + 7, "%f %f", &move[4], &move[5]);
                using TSprintKey = void(void*, const Press*, const float*);
                POINTER_SKYRIMSE(TSprintKey, s_sprintKey, 42432);
                s_sprintKey.Get()(nullptr, &press, move);
            });
        else if (line.rfind("@fist ", 0) == 0) // @fist <punch, punchheld, hook, round, kick, upper, flip, turn, grab, sweep, body, palm, special, a movement's name such as Spin, state>
            QueueMainLoopTask([what = line.substr(6)]() { World::Get().ctx().at<BrawlService>().Test(what); });
        else if (line.rfind("@fighter ", 0) == 0) // @fighter <npc>: fights as the thieves do, grabs, throws and finishes
            QueueMainLoopTask([what = line.substr(9)]() { World::Get().ctx().at<TakedownService>().MakeFighter(static_cast<uint32_t>(std::strtoul(what.c_str(), nullptr, 16))); });
        else if (line.rfind("@takedown ", 0) == 0) // @takedown <thief> [victim]: form ids, without a victim this player
            QueueMainLoopTask([what = line.substr(10)]()
            {
                char* pRest = nullptr;
                Actor* pWho = Cast<Actor>(TESForm::GetById(static_cast<uint32_t>(std::strtoul(what.c_str(), &pRest, 16))));
                const auto cVictim = static_cast<uint32_t>(std::strtoul(pRest, nullptr, 16));
                Actor* pVictim = cVictim ? Cast<Actor>(TESForm::GetById(cVictim)) : PlayerCharacter::Get();
                auto& takedowns = World::Get().ctx().at<TakedownService>();
                const bool cMay = pWho && pVictim && takedowns.CanTakeDown(pWho, pVictim);
                spdlog::info("Takedown: test, may {}, begins {}", cMay, cMay && takedowns.Start(pWho, pVictim));
            });
        else if (line == "@special" || line == "@specials" || line == "@specialfill") // the Y key; what there is, in the log; all the energy
            QueueMainLoopTask([line]()
            {
                auto& special = World::Get().ctx().at<SpecialAttackService>();
                line == "@special" ? special.OnKey() : line == "@specials" ? special.TestReport() : special.TestFill();
            });
        else if (line.rfind("@execute ", 0) == 0) // @execute <who dies> <who has the axe, 0 for a guard>: at the nearest city's block, on a test server
            QueueMainLoopTask([line]()
            {
                unsigned victim = 0, headsman = 0;
                if (sscanf_s(line.c_str() + 9, "%x %x", &victim, &headsman) >= 1)
                    World::Get().ctx().at<ExecutionService>().TestStart(victim, headsman);
            });
        else if (line == "@executions")
            QueueMainLoopTask([]() { World::Get().ctx().at<ExecutionService>().TestReport(); });
        else if (line == "@gore") // what there is, in the log
            QueueMainLoopTask([]() { World::Get().ctx().at<GoreService>().TestReport(); });
        else if (line.rfind("@cut ", 0) == 0) // @cut <who> <parts, a bit for each GoreCut::Part, in hex> <force 0 to 1>: comes off here only, 0 parts mends them
            QueueMainLoopTask([line]()
            {
                unsigned who = 0, parts = 0;
                float force = 0.6f;
                if (sscanf_s(line.c_str() + 5, "%x %x %f", &who, &parts, &force) >= 2)
                    World::Get().ctx().at<GoreService>().TestCut(who, static_cast<uint16_t>(parts), force);
            });
        else if (line.rfind("@npcjump ", 0) == 0) // @npcjump <npc>: at whoever they fight, or at this player
            QueueMainLoopTask([id = static_cast<uint32_t>(std::strtoul(line.c_str() + 9, nullptr, 16))]() { World::Get().ctx().at<NpcMovesService>().TestJump(id, false); });
        else if (line.rfind("@npcflip ", 0) == 0) // the same with a second jump and a front flip
            QueueMainLoopTask([id = static_cast<uint32_t>(std::strtoul(line.c_str() + 9, nullptr, 16))]() { World::Get().ctx().at<NpcMovesService>().TestJump(id, true); });
        else if (line.rfind("@arms ", 0) == 0) // @arms <npc>: what they can fight with, in the log every second. 0 for nobody
            NpcMovesService::TestArms(static_cast<uint32_t>(std::strtoul(line.c_str() + 6, nullptr, 16)));
        else if (line.rfind("@npcdodge ", 0) == 0) // @npcdodge <npc> <0 left, 1 right, 2 back>
            QueueMainLoopTask([line]()
            {
                unsigned npc = 0, way = 0;
                if (sscanf_s(line.c_str() + 10, "%x %u", &npc, &way) == 2)
                    World::Get().ctx().at<NpcMovesService>().TestDodge(npc, static_cast<uint8_t>(way));
            });
        else if (line.rfind("@favorite ", 0) == 0) // @favorite <1 to 8> <spell>: learns it and puts it on that key
            QueueMainLoopTask([line]()
            {
                unsigned slot = 0, spell = 0;
                TESForm* pSpell = sscanf_s(line.c_str() + 10, "%u %x", &slot, &spell) == 2 ? TESForm::GetById(spell) : nullptr;
                if (!pSpell || slot < 1 || slot > 8)
                    return;
                RunConsoleLine(fmt::format("player.addspell {:x}", spell));
                using TSetFavorite = void(void*, TESForm*);
                using TSetHotkey = void(void*, TESForm*, uint8_t);
                POINTER_SKYRIMSE(void*, s_favorites, 403337);
                POINTER_SKYRIMSE(TSetFavorite, s_setFavorite, 52004);
                POINTER_SKYRIMSE(TSetHotkey, s_setHotkey, 52009);
                s_setFavorite.Get()(*s_favorites.Get(), pSpell);
                s_setHotkey.Get()(*s_favorites.Get(), pSpell, static_cast<uint8_t>(slot - 1));
            });
        else if (line.rfind("@hotkey ", 0) == 0) // @hotkey <1 to 8>: a favorites hotkey
            QueueMainLoopTask([slot = static_cast<uint8_t>(line[8] - '1')]()
            {
                using TUseHotkey = bool(uint8_t, void*);
                POINTER_SKYRIMSE(TUseHotkey, s_useHotkey, 51543);
                spdlog::info("Hotkey {}: {}", slot + 1, s_useHotkey.Get()(slot, nullptr));
            });
        else if (line.rfind("@rider ", 0) == 0) // @rider <base> <count> [field]: come on horses from the closest field of Whiterun that's far enough, or that one
            QueueMainLoopTask([line]()
            {
                unsigned base = 0, count = 1;
                int field = -1;
                const bool cIsGiven = sscanf_s(line.c_str() + 7, "%x %u %d", &base, &count, &field) == 3;
                const auto& fields = BattleGround::All()[0].Fields;
                const NiPoint3 cHere = PlayerCharacter::Get()->position;
                const auto cAway = [&](size_t aField) { return std::hypot(static_cast<float>(fields[aField].X) - cHere.x, static_cast<float>(fields[aField].Y) - cHere.y); };
                for (size_t i = 0; !cIsGiven && i < fields.size(); ++i)
                {
                    if (cAway(i) > 2700.f && (field < 0 || cAway(i) < cAway(static_cast<size_t>(field))))
                        field = static_cast<int>(i);
                }
                const TESWorldSpace* pWorld = PlayerCharacter::Get()->GetWorldSpace();
                if (field < 0 || field >= static_cast<int>(fields.size()) || !pWorld)
                    return;
                NotifySpawnEnemies message{};
                message.Tag = GameId(NotifySpawnEnemies::kBattleTag, 0);
                World::Get().GetModSystem().GetServerModId(pWorld->formID, message.WorldSpaceId);
                message.Position = glm::vec3(fields[field].X, fields[field].Y, fields[field].Z);
                NotifySpawnEnemies::Member member{};
                World::Get().GetModSystem().GetServerModId(base, member.BaseId);
                member.Count = count;
                member.OnHorse = true;
                message.Members.push_back(member);
                spdlog::info("Riders: {} of {:X} from field {}, {:.0f} away", count, base, field, cAway(field));
                World::Get().GetDispatcher().trigger(message);
            });
        else if (line == "@gates") // the gates and rams around here, in the log
            QueueMainLoopTask([]() { spdlog::info("Gates: {}", World::Get().ctx().at<GateService>().Report()); });
        else if (line.rfind("@riders", 0) == 0) // @riders: what they do, in the log. @riders <0 to 2>: how they fight, see RiderService::Way
            QueueMainLoopTask([line]()
            {
                auto& riders = World::Get().ctx().at<RiderService>();
                if (line.size() > 8)
                    riders.SetWay(static_cast<RiderService::Way>(line[8] - '0'));
                spdlog::info("Riders: {}", riders.Report());
            });
        else if (line.rfind("@press ", 0) == 0) // @press <seconds> <Right Attack/Block, Left Attack/Block, Strafe Left, Strafe Right, Forward, Back, Sprint, Jump, Shout, Ready Weapon>
            QueueMainLoopTask([line]()
            {
                g_testKeys = &AddTestKeys;
                const auto cSpace = line.find(' ', 7);
                if (cSpace == std::string::npos)
                    return;
                auto pPress = std::make_unique<Press>();
                pPress->Key.Name.Set(line.substr(cSpace + 1).c_str());
                pPress->Seconds = std::strtof(line.c_str() + 7, nullptr);
                s_presses.push_back(std::move(pPress));
            });
        else if (line.rfind("@knocked ", 0) == 0) // @knocked <0 to 7>: this player counts as down, without a fall
            QueueMainLoopTask([state = std::strtoul(line.c_str() + 9, nullptr, 10)]() { PlayerCharacter::Get()->actorState.SetKnockState(state); });
        else if (line == "@view 1" || line == "@view 3") // first or third person
            QueueMainLoopTask([isFirst = line.back() == '1']() { isFirst ? PlayerCamera::Get()->ForceFirstPerson() : PlayerCamera::Get()->ForceThirdPerson(); });
        else if (line.rfind("@inv ", 0) == 0) // @inv <ref>: what it carries, in the log
            QueueMainLoopTask(
                [id = std::strtoul(line.c_str() + 5, nullptr, 16)]()
                {
                    auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(id));
                    if (!pRef)
                        return;
                    for (const auto& entry : pRef->GetInventory().Entries)
                    {
                        const uint32_t cItem = World::Get().GetModSystem().GetGameId(entry.BaseId);
                        const TESForm* pItem = TESForm::GetById(cItem);
                        spdlog::info("Inventory of {:X}: {:X} type {} count {}{}{}", id, cItem, pItem ? static_cast<int>(pItem->formType) : -1, entry.Count, entry.ExtraWorn ? " worn" : "", entry.ExtraWornLeft ? " worn left" : "");
                    }
                });
        else if (line.rfind("@territory ", 0) == 0) // on, off, owners <side of each city>, relations <0 to 2 for every pair>, choose [side], city or side <number> <people> <captives> <gold> <new soldiers> <soldiers> <most> <treasury>, threat <city> <side> <seconds>, calm, probe
            QueueMainLoopTask([line]() { World::Get().ctx().at<TerritoryService>().Test(line); });
        else if (line == "@leave") // out of the dialogue screen, as with Esc
            QueueMainLoopTask([]() { UI::Get()->CloseAllMenus(); });
        else if (line.rfind("@pick ", 0) == 0) // @pick <number>: that line of the open dialogue. -1: only what there is, in the log
            QueueMainLoopTask(
                [index = std::atoi(line.c_str() + 6)]()
                {
                    auto* pManager = MenuTopicManager::Get();
                    if (!pManager || !pManager->menuOpen || !pManager->pOptions)
                    {
                        spdlog::info("No dialogue is open");
                        return;
                    }
                    int i = 0;
                    for (auto* pOption : *pManager->pOptions)
                        spdlog::info("Line {}: {}, new {}", i++, pOption && pOption->text ? pOption->text : "", pOption ? reinterpret_cast<const uint8_t*>(pOption)[0x10] : 0);
                    if (index >= 0)
                        pManager->Choose(index, true);
                });
        else if (line.rfind("@maphands ", 0) == 0) // @maphands show map|table, away, stop <seconds>, say
            QueueMainLoopTask([line]() { MapHands::Test(line.substr(10)); });
        else if (line.rfind("@menu ", 0) == 0) // @menu <name> [close], for pictures of the map
            QueueMainLoopTask(
                [line]()
                {
                    std::istringstream words(line);
                    std::string what, name, close;
                    words >> what >> name >> close;
                    using TAddMessage = void(void*, const BSFixedString*, uint32_t, void*);
                    POINTER_SKYRIMSE(TAddMessage, addMessage, 13631);
                    POINTER_SKYRIMSE(void*, queue, 400445);
                    BSFixedString menu(name.c_str());
                    if (*queue.Get())
                        addMessage.Get()(*queue.Get(), &menu, close.empty() ? 1 : 3, nullptr);
                });
        else if (line.rfind("@goto ", 0) == 0) // @goto <cell id>, the way the teleport to a party member does it. "coc" can crash
        {
            if (auto* pCell = Cast<TESObjectCELL>(TESForm::GetById(std::strtoul(line.c_str() + 6, nullptr, 16))))
            {
                NiPoint3 position{}, rotation{};
                pCell->GetCOCPlacementInfo(&position, &rotation, true);
                PlayerCharacter::Get()->MoveTo(pCell, position);
            }
        }
        else
            QueueMainLoopTask([line]() { RunConsoleLine(line); });
    }
}
