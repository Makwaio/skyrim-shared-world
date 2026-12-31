#pragma once

#include "TESForm.h"

struct TESPackage : TESForm
{
    enum Pace : uint8_t
    {
        kWalk,
        kJog,
        kRun,
        kFastWalk
    };

    uint32_t uiFlags;
    uint8_t ucType;
    uint8_t ucInterrupt;
    uint8_t ucPace; // Pace, of whoever is sent somewhere
    uint8_t unk27[0xD8 - 0x27];
    int32_t ePROCEDURE_TYPE;
    uint32_t uiRefCount;
};

static_assert(offsetof(TESPackage, ucPace) == 0x26);
static_assert(offsetof(TESPackage, ePROCEDURE_TYPE) == 0xD8);
static_assert(sizeof(TESPackage) == 0xE0);
