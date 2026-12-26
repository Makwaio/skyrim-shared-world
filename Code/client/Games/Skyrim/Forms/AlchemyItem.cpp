#include "AlchemyItem.h"

#include <Systems/ModSystem.h>
#include <Magic/EffectItem.h>
#include <World.h>
#include <Games/BGSCreatedObjectManager.h>

AlchemyItem* AlchemyItem::Create(const Inventory::EnchantmentData& aData) noexcept
{
    // BGSCreatedObjectManager, what the alchemy menu calls (1.7.104: 0x91FBDF and 0x91FBD1): (this, smart pointer out,
    // effects). The pointer starts out empty and takes a reference, which stays: the potion goes into a bag anyway.
    TP_THIS_FUNCTION(TAddPotion, void, void, AlchemyItem**, GameArray<EffectItem>*);
    POINTER_SKYRIMSE(TAddPotion, addPotion, 36167);
    POINTER_SKYRIMSE(TAddPotion, addPoison, 36168);

    const ModSystem& modSystem = World::Get().GetModSystem();
    GameArray<EffectItem> effects{};
    effects.Resize(aData.Effects.size());
    for (size_t i = 0; i < aData.Effects.size(); ++i)
    {
        const Inventory::EffectItem& effect = aData.Effects[i];
        EffectItem item{};
        item.data.fMagnitude = effect.Magnitude;
        item.data.iArea = effect.Area;
        item.data.iDuration = effect.Duration;
        item.fRawCost = effect.RawCost;
        item.pEffectSetting = Cast<EffectSetting>(TESForm::GetById(modSystem.GetGameId(effect.EffectId)));
        if (!item.pEffectSetting)
        {
            spdlog::error("Potion effect not found: {:X}:{:X}", effect.EffectId.ModId, effect.EffectId.BaseId);
            Memory::Free(effects.data);
            return nullptr;
        }
        effects[i] = item;
    }
    if (effects.Empty())
        return nullptr;

    AlchemyItem* pItem = nullptr;
    TiltedPhoques::ThisCall(aData.IsWeapon ? addPoison : addPotion, BGSCreatedObjectManager::Get(), &pItem, &effects);
    Memory::Free(effects.data);
    return pItem;
}

void AlchemyItem::Describe(TESForm* apForm, Inventory::Entry& arEntry) noexcept
{
    if (!apForm || !apForm->IsTemporary() || apForm->formType != FormType::Alchemy)
        return;
    auto* pPotion = static_cast<AlchemyItem*>(apForm);
    const ModSystem& modSystem = World::Get().GetModSystem();
    arEntry.EnchantData.Effects.clear();
    for (EffectItem* pEffect : pPotion->listOfEffects)
    {
        if (!pEffect || !pEffect->pEffectSetting)
            continue;
        Inventory::EffectItem effect{};
        effect.Magnitude = pEffect->data.fMagnitude;
        effect.Area = pEffect->data.iArea;
        effect.Duration = pEffect->data.iDuration;
        effect.RawCost = pEffect->fRawCost;
        modSystem.GetServerModId(pEffect->pEffectSetting->formID, effect.EffectId);
        arEntry.EnchantData.Effects.push_back(effect);
    }
    arEntry.EnchantData.IsWeapon = pPotion->IsPoison();
}

bool AlchemyItem::IsPoison() noexcept
{
    // 1.7.104: virtual function 0x61, the one BGSCreatedObjectManager asks which of its two lists a potion is in
    using TIsPoison = bool(__fastcall*)(AlchemyItem*);
    return (*reinterpret_cast<TIsPoison**>(this))[0x308 / 8](this);
}
