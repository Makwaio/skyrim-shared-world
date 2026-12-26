#include <TiltedOnlinePCH.h>

// Testing aid, does nothing for players: with STR_TESTDIR set, lines written to <dir>\cmd_<process id>.txt run as
// console commands, and "@state" writes what this game sees to <dir>\state_<process id>.txt

#include <EquipManager.h>
#include <World.h>
#include <OverlayApp.hpp>
#include <Services/OverlayService.h>
#include <Services/SharedCharacter.h>
#include <Services/WorldDropsService.h>
#include <Services/TransportService.h>
#include <Services/NpcTalkService.h>
#include <Services/VoiceService.h>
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
#include <Interface/IMenu.h>
#include <Interface/UI.h>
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
                           apActor->GetActorValue(24), apActor->GetActorPermanentValue(24), apActor->IsDead() ? " dead" : "", fmt::format(" weapon {} hand {} back {}", apActor->actorState.GetWeaponState(), Holds(apActor, "WEAPON"), Holds(apActor, "WeaponBack")), apActor->IsInCombat() ? fmt::format(" fighting {:X}", apActor->GetCombatTarget() ? apActor->GetCombatTarget()->formID : 0) : std::string(), pExtension && pExtension->IsRemote() ? " remote" : "",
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

void UpdateTestCommands() noexcept
{
    if (TestDir().empty())
        return;
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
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
        else if (line == "@quests")
            QueueMainLoopTask([]() { WriteQuests(); });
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
        else if (line.rfind("@voice ", 0) == 0) // @voice <wav file>: as if it was said into the microphone
            World::Get().GetRunner().Queue([path = line.substr(7)]() { World::Get().ctx().at<VoiceService>().SendFile(path); });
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
