#pragma once

#include "MagicEquipment.h"

using TiltedPhoques::Buffer;
using TiltedPhoques::String;
using TiltedPhoques::Vector;

struct Inventory
{
    struct EffectItem
    {
        float Magnitude{};
        int32_t Area{};
        int32_t Duration{};
        float RawCost{};
        GameId EffectId{};

        bool operator==(const EffectItem& acRhs) const noexcept
        {
            return Magnitude == acRhs.Magnitude && Area == acRhs.Area && Duration == acRhs.Duration && EffectId == acRhs.EffectId;
        }

        void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
        void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
    };

    struct EnchantmentData
    {
        bool IsWeapon{};
        Vector<EffectItem> Effects{};
    };

    struct Entry
    {
        GameId BaseId{};
        int32_t Count{};

        float ExtraCharge{};

        GameId ExtraEnchantId{};
        uint16_t ExtraEnchantCharge{};
        EnchantmentData EnchantData{};

        float ExtraHealth{};

        GameId ExtraPoisonId{};
        uint32_t ExtraPoisonCount{};
        Vector<EffectItem> PoisonEffects{}; // of a home-made poison, which only exists in the game it was made in

        int32_t ExtraSoulLevel{};

        String CustomName{}; // what the player called it at the enchanting table

        bool ExtraEnchantRemoveUnequip{};
        bool ExtraWorn{};
        bool ExtraWornLeft{};
        bool IsQuestItem{};

        bool operator==(const Entry& acRhs) const noexcept;
        bool operator!=(const Entry& acRhs) const noexcept;

        void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
        void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

        bool ContainsExtraData() const noexcept { return !IsExtraDataEquals(Entry{}); }

        // Home-made potions (mod id FFFFFFFF) go by their effects: every game numbers its own
        bool IsSameItem(const Entry& acRhs) const noexcept
        {
            if (BaseId.ModId != 0xFFFFFFFF || acRhs.BaseId.ModId != 0xFFFFFFFF || EnchantData.Effects.empty())
                return BaseId == acRhs.BaseId;
            return EnchantData.IsWeapon == acRhs.EnchantData.IsWeapon && EnchantData.Effects == acRhs.EnchantData.Effects;
        }

        bool IsSamePoison(const Entry& acRhs) const noexcept
        {
            if (ExtraPoisonId.ModId != 0xFFFFFFFF || acRhs.ExtraPoisonId.ModId != 0xFFFFFFFF || PoisonEffects.empty())
                return ExtraPoisonId == acRhs.ExtraPoisonId;
            return PoisonEffects == acRhs.PoisonEffects;
        }

        bool CanBeMerged(const Entry& acRhs) const noexcept { return IsSameItem(acRhs) && IsExtraDataEquals(acRhs); }

        bool IsExtraDataEquals(const Entry& acRhs) const noexcept
        {
            // TODO: the whole server side state thing is very flawed
            // since many of these things can and will change, like poison id or charge
            // or the fact that the enchant id can be temp
            return ExtraCharge == acRhs.ExtraCharge && ExtraEnchantId == acRhs.ExtraEnchantId && ExtraEnchantCharge == acRhs.ExtraEnchantCharge && ExtraEnchantRemoveUnequip == acRhs.ExtraEnchantRemoveUnequip && ExtraHealth == acRhs.ExtraHealth && IsSamePoison(acRhs) &&
                   ExtraPoisonCount == acRhs.ExtraPoisonCount && ExtraSoulLevel == acRhs.ExtraSoulLevel && ExtraWorn == acRhs.ExtraWorn && ExtraWornLeft == acRhs.ExtraWornLeft && IsQuestItem == acRhs.IsQuestItem && CustomName == acRhs.CustomName;
        }

        bool IsWorn() const noexcept { return ExtraWorn || ExtraWornLeft; }
    };

    bool operator==(const Inventory& acRhs) const noexcept;
    bool operator!=(const Inventory& acRhs) const noexcept;

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    std::optional<Entry> GetEntryById(GameId& aItemId) const noexcept;
    int32_t GetEntryCountById(GameId& aItemId) const noexcept;

    void RemoveByFilter(std::function<bool(const Entry&)> aFilter) noexcept;
    void AddOrRemoveEntry(const Entry& acEntry) noexcept;
    void UpdateEquipment(const Inventory& acNewInventory) noexcept;
    // Uniforms the game handed out more than once. acSlots: every piece of one outfit, and the parts of the body it covers.
    // Returns how many pieces went.
    uint32_t TakeOutSpares(const TiltedPhoques::Map<GameId, uint32_t>& acSlots) noexcept;
    bool ContainsQuestItems() const noexcept;

    Vector<Entry> Entries{};
    MagicEquipment CurrentMagicEquipment{};
};
