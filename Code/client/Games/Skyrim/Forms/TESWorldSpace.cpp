#include "TESWorldSpace.h"

#include <TESObjectREFR.h>
#include <Games/TES.h>
#include <Forms/TESObjectCELL.h>

TESObjectCELL* TESWorldSpace::LoadCell(int32_t aXCoordinate, int32_t aYCoordinate) noexcept
{
    TP_THIS_FUNCTION(TLoadCell, TESObjectCELL*, TESWorldSpace, int32_t aXCoordinate, int32_t aYCoordinate);
    POINTER_SKYRIMSE(TLoadCell, s_loadCell, 20460);
    return TiltedPhoques::ThisCall(s_loadCell, this, aXCoordinate, aYCoordinate);
}

TESObjectCELL* TESWorldSpace::GetCellForMove(int32_t aXCoordinate, int32_t aYCoordinate) noexcept
{
    constexpr uint16_t kLoadedFromFile = 0x10; // what LoadCell itself looks at, 0x2C5C60
    TESObjectCELL* pCell = ModManager::Get()->GetCellFromCoordinates(aXCoordinate, aYCoordinate, this, false);
    if (pCell && (pCell->cellFlags & kLoadedFromFile))
        return pCell;

    TP_THIS_FUNCTION(TGetPersistentCell, TESObjectCELL*, TESWorldSpace);
    POINTER_SKYRIMSE(TGetPersistentCell, s_getPersistentCell, 20528);
    if (TESObjectCELL* pPersistent = TiltedPhoques::ThisCall(s_getPersistentCell, this); pPersistent && pPersistent->worldspace)
        return pPersistent;
    return LoadCell(aXCoordinate, aYCoordinate);
}
