#pragma once

#include "ExtraData.h"

#include <BSCore/BSAtomic.h>

struct TESQuest;

// Which quest aliases a reference or an inventory item fills. Checked on 1.7.104 in the function behind
// ExtraDataList::HasQuestObjectAlias (RVA 0x188780): it walks aliases under the lock and tests bit 2 of the flags.
struct BGSBaseAlias
{
    enum Flags : uint32_t
    {
        kQuestObject = 1 << 2,
    };

    virtual ~BGSBaseAlias() = 0;
    virtual void Load();
    virtual void InitItem();
    virtual const BSFixedString& GetTypeName(); // "Ref" or "Loc"

    void* pName;           // 0x08
    TESQuest* pOwningQuest; // 0x10
    uint32_t aliasId;      // 0x18
    uint32_t flags;        // 0x1C
};

static_assert(offsetof(BGSBaseAlias, flags) == 0x1C);

struct ExtraAliasInstanceArray : BSExtraData
{
    inline static constexpr auto eExtraData = ExtraDataType::AliasInstanceArray;

    struct Instance
    {
        TESQuest* pQuest;
        BGSBaseAlias* pAlias;
        void* pPackages;
    };

    GameArray<Instance*> aliases; // 0x10
    mutable BSReadWriteLock lock; // 0x28
};

static_assert(offsetof(ExtraAliasInstanceArray, aliases) == 0x10);
static_assert(offsetof(ExtraAliasInstanceArray, lock) == 0x28);

// An item in an inventory that is also a reference (quest items are): its aliases are on the reference
struct ExtraReferenceHandle : BSExtraData
{
    inline static constexpr auto eExtraData = ExtraDataType::ReferenceHandle;

    uint32_t handle; // 0x10
};

static_assert(offsetof(ExtraReferenceHandle, handle) == 0x10);
