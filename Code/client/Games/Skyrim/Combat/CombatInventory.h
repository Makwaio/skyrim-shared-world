#pragma once

struct CombatController;

// Something an NPC can fight with. How well it does, and from where to where
struct CombatInventoryItem
{
    enum Type : uint32_t
    {
        kMelee = 1,
        kRanged = 2,
        kShield = 3,
        kMagic = 4,
        kShout = 5,
        kStaff = 6
    };

    // The tenth function of its table, which every kind has
    [[nodiscard]] Type GetType() const noexcept
    {
        using TGetType = Type(const CombatInventoryItem*);
        return (*reinterpret_cast<TGetType* const* const*>(this))[9](this);
    }

    void* pTable;
    uint32_t refCount;
    TESForm* pItem;
    float score; // new every second
    uint8_t unk1C[0x30 - 0x1C];
    union
    {
        float reach; // melee
        struct
        {
            float minRange, maxRange;
        } magic; // staffs too
        struct
        {
            TESForm* pAmmo;
            float minRange, maxRange;
        } ranged;
    };
};
static_assert(offsetof(CombatInventoryItem, score) == 0x18);
static_assert(offsetof(CombatInventoryItem, magic) == 0x30);
static_assert(offsetof(CombatInventoryItem, ranged.minRange) == 0x38);

struct CombatInventory
{
    CombatController* pController;
    GameArray<CombatInventoryItem*> items[7]; // the first one: everything that hurts somebody
    uint8_t unkB0[0x1B0 - 0xB0];
    float leastDistance, mostDistance; // to whoever they fight
    float maximumRange;
    uint8_t unk1BC[0x1C8 - 0x1BC];
};
static_assert(offsetof(CombatInventory, leastDistance) == 0x1B0);
static_assert(offsetof(CombatInventory, maximumRange) == 0x1B8);
static_assert(sizeof(CombatInventory) == 0x1C8);
