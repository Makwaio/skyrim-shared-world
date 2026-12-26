#include <TiltedOnlinePCH.h>

#include <Services/GoldDrops.h>
#include <Services/Generic/GoldTables.h>

#include <Games/TES.h>
#include <Forms/TESForm.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESLevItem.h>
#include <Components/TESContainer.h>

namespace GoldDrops
{
namespace
{
constexpr uint32_t kGoldId = 0xF;
constexpr uint32_t kMaxMultiplier = 20;

struct GoldEntry
{
    TESLeveledList::LEVELED_OBJECT* pEntry;
    uint16_t Count; // as the plugins have it
};
Vector<GoldEntry> s_entries;

struct ChestEntry
{
    TESContainer::Entry* pEntry;
    uint32_t Count;
};
Vector<ChestEntry> s_chestEntries;
uint32_t s_multiplier = 1;

void FindEntries() noexcept
{
    const TESForm* pGold = TESForm::GetById(kGoldId);
    if (!pGold)
        return;
    uint32_t lists = 0;
    for (const GoldList& list : kGoldLists)
    {
        Mod* pMod = ModManager::Get()->GetByName(list.Plugin);
        if (!pMod || !pMod->IsLoaded())
            continue;
        auto* pForm = TESForm::GetById(pMod->GetFormId(list.BaseId));
        if (!pForm || pForm->formType != FormType::LeveledItem)
            continue;
        auto* pList = static_cast<TESLeveledList*>(reinterpret_cast<TESLevItem*>(pForm));
        if (!pList->pLeveledListA)
            continue;
        ++lists;
        const uint8_t cCount = pList->unk10[2]; // entries, 0x12
        for (uint8_t i = 0; i < cCount; ++i)
        {
            auto& entry = pList->pLeveledListA[i];
            if (entry.pForm == pGold && entry.count != 0)
                s_entries.push_back({&entry, entry.count});
        }
    }
    for (const GoldList& chest : kGoldChests)
    {
        Mod* pMod = ModManager::Get()->GetByName(chest.Plugin);
        auto* pContainer = pMod && pMod->IsLoaded() ? Cast<TESContainer>(TESForm::GetById(pMod->GetFormId(chest.BaseId))) : nullptr;
        for (uint32_t i = 0; pContainer && i < pContainer->count; ++i)
        {
            auto* pEntry = pContainer->entries[i];
            if (pEntry && pEntry->form == pGold && pEntry->count > 0)
                s_chestEntries.push_back({pEntry, pEntry->count});
        }
    }
    spdlog::info("Gold drops: {} gold amounts in {} loot lists, {} in chests", s_entries.size(), lists, s_chestEntries.size());
}
} // namespace

void SetMultiplier(uint32_t aMultiplier) noexcept
{
    const uint32_t cMultiplier = std::clamp<uint32_t>(aMultiplier, 1, kMaxMultiplier);
    if (cMultiplier == s_multiplier)
        return;
    if (s_entries.empty())
        FindEntries();
    for (const GoldEntry& entry : s_entries)
        entry.pEntry->count = static_cast<uint16_t>(std::min<uint32_t>(entry.Count * cMultiplier, 0xFFFF));
    for (const ChestEntry& entry : s_chestEntries)
        entry.pEntry->count = entry.Count * cMultiplier;
    s_multiplier = cMultiplier;
    spdlog::info("Gold drops: x{}", cMultiplier);
}
} // namespace GoldDrops
