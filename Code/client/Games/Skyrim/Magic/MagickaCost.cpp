#include <TiltedOnlinePCH.h>

#include <Forms/MagicItem.h>

struct Actor;

// 31/12: all magic costs half of what it did, for everybody (the game asks here before and while anybody casts)
TP_THIS_FUNCTION(TCalculateMagickaCost, float, MagicItem, Actor* apCaster);
static TCalculateMagickaCost* RealCalculateMagickaCost = nullptr;

static float TP_MAKE_THISCALL(HookCalculateMagickaCost, MagicItem, Actor* apCaster)
{
    const float cCost = TiltedPhoques::ThisCall(RealCalculateMagickaCost, apThis, apCaster);
    const bool cIsSpell = static_cast<uint8_t>(apThis->formType) == 22;
    static int s_said = 0; // a handful of lines in the log, to see that it is at work
    if (cIsSpell && cCost > 0.f && s_said < 12)
        ++s_said, spdlog::info("Magicka cost of {:X}: {:.1f} instead of {:.1f}", apThis->formID, cCost * 0.5f, cCost);
    return cIsSpell ? cCost * 0.5f : cCost;
}

static TiltedPhoques::Initializer s_magickaCostHook(
    []()
    {
        POINTER_SKYRIMSE(TCalculateMagickaCost, calculateMagickaCost, 11321);

        RealCalculateMagickaCost = calculateMagickaCost.Get();

        TP_HOOK(&RealCalculateMagickaCost, HookCalculateMagickaCost);
    });
