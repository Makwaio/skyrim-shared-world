#pragma once

#include "MagicItem.h"

#include <Structs/Inventory.h>

struct AlchemyItem : MagicItem
{
    // A potion or poison like one made at an alchemy table: the same effects always give the same form
    static AlchemyItem* Create(const Inventory::EnchantmentData& aData) noexcept;

    // Home-made ones only exist in the game they were made in, so their effects go along with the item
    // (Inventory::Entry::EnchantData, where IsWeapon means poison)
    static void Describe(TESForm* apForm, Inventory::Entry& arEntry) noexcept;

    [[nodiscard]] bool IsPoison() noexcept;
};
