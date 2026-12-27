#pragma once

#include "ExtraData.h"

struct ExtraOutfitItem : BSExtraData
{
    inline static constexpr auto eExtraData = ExtraDataType::OutfitItem;

    uint32_t outfitId; // form id, not a pointer (11647)
    uint32_t pad14;
};

static_assert(sizeof(ExtraOutfitItem) == 0x18);
