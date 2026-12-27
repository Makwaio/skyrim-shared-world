#pragma once

#include <Interface/UI.h>

// The windows that show what a body, a chest or a follower carries keep pointing at the items themselves. Taking everything out
// and putting it back while one is open leaves it reading items that are gone (crash of 26/12, looting a draugr).
inline bool IsLootWindowOpen() noexcept
{
    UI* pUI = UI::Get();
    return pUI && (pUI->GetMenuOpen(BSFixedString("ContainerMenu")) || pUI->GetMenuOpen(BSFixedString("BarterMenu")) || pUI->GetMenuOpen(BSFixedString("GiftMenu")));
}
