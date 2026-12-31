#include <TiltedOnlinePCH.h>

#include <Services/WhipClips.h>

#include <AI/AIProcess.h>
#include <BSAnimationGraphManager.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Havok/BShkbAnimationGraph.h>
#include <PlayerCharacter.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace
{
// TogetherWhips.esp: Iron, Steel, Silver, Orcish, Dwarven, Elven, Glass, Nordic, Stalhrim, Ebony, Daedric, Dragonbone,
// Skyforge, Dawnguard. TogetherRelics.esp 0x81A: the abyssal whip of the RuneScape gear
constexpr uint32_t kWhips[]{0x31BDDD, 0x31BDDE, 0x31BDE7, 0x31BDDF, 0x31BDE0, 0x31BDE1, 0x31BDDC, 0x31BDE2, 0x31BDE3, 0x31BDE4, 0x31BDE5, 0x31BDE6, 0x31BDE8, 0x31BDEA};
constexpr uint32_t kRelicWhip = 0x81A;

std::mutex s_lock;
std::unordered_set<const void*> s_holders; // hkbCharacter of every body with a whip in its right hand
bool s_isPlayerHolding = false;
std::atomic<bool> s_any{false};

struct Names
{
    int Count = 0;
    std::unordered_map<std::string, uint16_t> Whip; // "1hm_attackright.hkx" -> its place in the character's list
};
std::unordered_map<const void*, Names> s_names; // by hkbCharacterStringData

struct Swapped
{
    uint16_t Own;
    uint16_t Put;
};
std::unordered_map<const void*, Swapped> s_swapped; // by hkbClipGenerator

using TClip = void (*)(uint8_t*, void* const*);
TClip s_activate = nullptr;
TClip s_deactivate = nullptr;

const uint8_t* At(const uint8_t* apFrom, size_t aOffset) noexcept
{
    return apFrom ? *reinterpret_cast<const uint8_t* const*>(apFrom + aOffset) : nullptr;
}

// hkStringPtr: the lowest bit says who owns the text
const char* Text(const uint8_t* apFrom, size_t aOffset) noexcept
{
    return apFrom ? reinterpret_cast<const char*>(*reinterpret_cast<const uintptr_t*>(apFrom + aOffset) & ~static_cast<uintptr_t>(1)) : nullptr;
}

std::string Lower(const char* apText)
{
    std::string text(apText);
    std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return text;
}

// "animations\x.hkx" or "animations\male\x.hkx" -> "x.hkx"; anything from another folder -> empty
std::string Plain(const char* apName)
{
    if (!apName || _strnicmp(apName, "animations\\", 11) != 0)
        return {};
    std::string name = Lower(apName + 11);
    if (name.rfind("male\\", 0) == 0)
        name.erase(0, 5);
    else if (name.rfind("female\\", 0) == 0)
        name.erase(0, 7);
    return name.find('\\') == std::string::npos ? name : std::string{};
}

const Names& NamesOf(const uint8_t* apStrings) // s_lock is held
{
    const auto* pList = reinterpret_cast<const uint8_t* const*>(At(apStrings, 0x30));
    const int cCount = *reinterpret_cast<const int*>(apStrings + 0x38);
    Names& names = s_names[apStrings];
    if (names.Count == cCount)
        return names;
    names.Count = cCount;
    names.Whip.clear();
    constexpr char kFolder[] = "animations\\togetherwhip\\";
    for (int i = 0; pList && i < cCount && i < 0xFFFF; ++i)
    {
        const char* pName = reinterpret_cast<const char*>(reinterpret_cast<uintptr_t>(pList[i]) & ~static_cast<uintptr_t>(1));
        if (pName && _strnicmp(pName, kFolder, sizeof(kFolder) - 1) == 0)
            names.Whip[Lower(pName + sizeof(kFolder) - 1)] = static_cast<uint16_t>(i);
    }
    spdlog::info("whip: {} of {} animations of a character are whip moves", names.Whip.size(), cCount);
    return names;
}

void PutBack(uint8_t* apClip) noexcept // s_lock is held
{
    const auto it = s_swapped.find(apClip);
    if (it == s_swapped.end())
        return;
    auto& index = *reinterpret_cast<uint16_t*>(apClip + 0x70);
    if (index == it->second.Put)
        index = it->second.Own;
    s_swapped.erase(it);
}

void Swap(uint8_t* apClip, void* const* apContext) noexcept // s_lock is held
{
    const auto* pCharacter = static_cast<const uint8_t*>(apContext ? apContext[0] : nullptr);
    const uint8_t* pStrings = At(At(At(pCharacter, 0x50), 0x40), 0x98); // setup, data, stringData
    if (!pStrings)
        return;
    const char* pWho = Text(pStrings, 0xA0);
    if (!s_holders.contains(pCharacter) && !(s_isPlayerHolding && pWho && _stricmp(pWho, "FirstPerson") == 0))
        return;
    const std::string cName = Plain(Text(apClip, 0x48));
    if (cName.empty())
        return;
    const Names& names = NamesOf(pStrings);
    const auto it = names.Whip.find(cName);
    if (it == names.Whip.end())
        return;
    auto& index = *reinterpret_cast<uint16_t*>(apClip + 0x70);
    if (index == 0xFFFF || index == it->second)
        return;
    s_swapped[apClip] = {index, it->second};
    index = it->second;
}

void HookActivate(uint8_t* apClip, void* const* apContext)
{
    if (s_any.load(std::memory_order_relaxed))
    {
        std::scoped_lock _{s_lock};
        PutBack(apClip);
        Swap(apClip, apContext);
    }
    s_activate(apClip, apContext);
}

void HookDeactivate(uint8_t* apClip, void* const* apContext)
{
    s_deactivate(apClip, apContext);
    if (s_any.load(std::memory_order_relaxed))
    {
        std::scoped_lock _{s_lock};
        PutBack(apClip);
    }
}

// The table of hkbClipGenerator: 4 is Activate, 7 is Deactivate
void Install() noexcept
{
    POINTER_SKYRIMSE(void*, s_table, 226785);
    void** pTable = reinterpret_cast<void**>(s_table.Get());
    // The name the game's own type information gives the table has to be the right one, or nothing is touched
    const auto cBase = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto* pLocator = pTable ? static_cast<const uint32_t*>(pTable[-1]) : nullptr;
    const char* pName = pLocator ? reinterpret_cast<const char*>(cBase + pLocator[3] + 0x10) : nullptr;
    if (!pName || std::strcmp(pName, ".?AVhkbClipGenerator@@") != 0)
    {
        spdlog::warn("whip: the clip table is not where it was looked for ({}), whips swing like maces", pName ? pName : "nothing");
        return;
    }
    DWORD old = 0;
    if (!VirtualProtect(pTable, 8 * sizeof(void*), PAGE_READWRITE, &old))
        return;
    s_activate = reinterpret_cast<TClip>(pTable[4]);
    s_deactivate = reinterpret_cast<TClip>(pTable[7]);
    pTable[4] = reinterpret_cast<void*>(&HookActivate);
    pTable[7] = reinterpret_cast<void*>(&HookDeactivate);
    VirtualProtect(pTable, 8 * sizeof(void*), old, &old);
    spdlog::info("whip: moves ready");
}
} // namespace

void WhipClips::Update() noexcept
{
    static bool s_isInstalled = false;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    uint32_t ids[std::size(kWhips) + 1]{};
    size_t count = 0;
    if (const Mod* pMod = ModManager::Get()->GetByName("TogetherWhips.esp"); pMod && pMod->IsLoaded())
        for (const uint32_t cId : kWhips)
            ids[count++] = pMod->GetFormId(cId);
    if (const Mod* pMod = ModManager::Get()->GetByName("TogetherRelics.esp"); pMod && pMod->IsLoaded())
        ids[count++] = pMod->GetFormId(kRelicWhip);
    if (!count)
        return;
    if (!s_isInstalled)
    {
        s_isInstalled = true;
        Install();
    }
    if (!s_activate)
        return;

    std::unordered_set<const void*> holders;
    bool isPlayerHolding = false;
    auto look = [&](Actor* apActor)
    {
        const TESForm* pRight = apActor->GetEquippedWeapon(1);
        if (!pRight || std::find(ids, ids + count, pRight->formID) == ids + count)
            return;
        isPlayerHolding |= apActor == pPlayer;
        const auto spManager = apActor->animationGraphHolder.GetAnimationGraphManagerPtr();
        if (!spManager)
            return;
        BSAnimationGraphManager* pManager = spManager.get();
        BSSpinLockGuard _{pManager->lock};
        for (uint32_t i = 0; i < pManager->animationGraphs.size; ++i)
            if (BShkbAnimationGraph* pGraph = pManager->animationGraphs.Get(i))
                holders.insert(&pGraph->character);
    };
    look(pPlayer);
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != pPlayer && pActor->GetNiNode())
            look(pActor);
    }
    const bool cIsAny = !holders.empty() || isPlayerHolding;
    std::scoped_lock _{s_lock};
    s_holders.swap(holders);
    s_isPlayerHolding = isPlayerHolding;
    if (cIsAny)
        s_any.store(true, std::memory_order_relaxed); // stays on: clips that were swapped still have to be put back
}
