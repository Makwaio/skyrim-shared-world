#include <TiltedOnlinePCH.h>
#include <Combat/CombatController.h>
#include <Games/References.h>
#include <PlayerCharacter.h>

// Where a bow or a spell has to point in a fight. The game looks up whose hand it is by their number and doesn't ask whether they're still
// there, so somebody who was taken away at that moment crashed it (0x6ADD27, on one of its other threads, while a mage of a hundred looked
// for cover in Whiterun, 29/12). There's no aim for them then, which is an answer the game knows
namespace
{
using TFindAim = bool(void*, void*);
TFindAim* RealFindAim = nullptr;

bool HookFindAim(void* apAim, void* apWhere)
{
    const auto* pFight = *reinterpret_cast<CombatController* const*>(static_cast<const uint8_t*>(apAim) + 0x28);
    if (!pFight)
        return false;
    static_assert(offsetof(CombatController, handleCount) == 0xC8 && offsetof(CombatController, pCachedAttacker) == 0xD0);
    const void* pWho = pFight->handleCount ? *reinterpret_cast<const void* const*>(&pFight->pCachedAttacker) : TESObjectREFR::GetByHandle(pFight->attackerHandle);
    return pWho && RealFindAim(apAim, apWhere);
}

TiltedPhoques::Initializer s_aimHook(
    []()
    {
        POINTER_SKYRIMSE(TFindAim, s_findAim, 44398);
        RealFindAim = s_findAim.Get();
        TP_HOOK(&RealFindAim, HookFindAim);
    });
} // namespace
