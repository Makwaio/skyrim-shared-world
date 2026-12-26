#include <TiltedOnlinePCH.h>

// Quests that send the player to a random place or person (bounties, jobs for the guilds, Arniel's errands) pick it when
// they start, in each game on its own, so two players were sent to different dungeons. Here the picks come from a
// generator that both games start in the same place: from the quest, and the hour of the game it starts in.

#include <Forms/TESQuest.h>
#include <Forms/TESGlobal.h>
#include <TimeManager.h>
#include <Services/PartyService.h>
#include <World.h>

namespace
{
constexpr size_t kGeneratorSize = 0x9D0; // Mersenne twister: 624 numbers, where it is, whether it's seeded
thread_local uint8_t* s_pGenerator = nullptr;
thread_local uint32_t s_draws = 0;

using TGetGenerator = void*();
using TSeed = void(void* apGenerator, uint32_t aSeed);
TP_THIS_FUNCTION(TFillAliases, bool, TESQuest, void* apEvent, void* apUnk1, void* apUnk2);

TGetGenerator* RealGetGenerator = nullptr;
TSeed* Seed = nullptr;
TFillAliases* RealFillAliases = nullptr;

void* HookGetGenerator()
{
    s_draws += s_pGenerator != nullptr;
    return s_pGenerator ? s_pGenerator : RealGetGenerator();
}

bool TP_MAKE_THISCALL(HookFillAliases, TESQuest, void* apEvent, void* apUnk1, void* apUnk2)
{
    if (s_pGenerator || !World::Get().GetPartyService().IsInParty())
        return TiltedPhoques::ThisCall(RealFillAliases, apThis, apEvent, apUnk1, apUnk2);

    const TimeData* pTime = TimeData::Get();
    const float cHours = pTime && pTime->GameDaysPassed ? pTime->GameDaysPassed->f * 24.f : 0.f;
    const uint32_t cSeed = apThis->formID * 2654435761u ^ static_cast<uint32_t>(cHours) * 40503u;

    alignas(16) uint8_t generator[kGeneratorSize]{};
    Seed(generator, cSeed);
    s_pGenerator = generator;
    s_draws = 0;
    const bool cResult = TiltedPhoques::ThisCall(RealFillAliases, apThis, apEvent, apUnk1, apUnk2);
    s_pGenerator = nullptr;
    spdlog::debug("Quest {:X} picked its people and places, seed {:X}, drew {} numbers", apThis->formID, cSeed, s_draws);
    return cResult;
}

TiltedPhoques::Initializer s_questPicksHooks(
    []()
    {
        POINTER_SKYRIMSE(TGetGenerator, s_getGenerator, 14774);
        POINTER_SKYRIMSE(TSeed, s_seed, 68275);
        POINTER_SKYRIMSE(TFillAliases, s_fillAliases, 25048);

        RealGetGenerator = s_getGenerator.Get();
        Seed = s_seed.Get();
        RealFillAliases = s_fillAliases.Get();

        TP_HOOK(&RealGetGenerator, HookGetGenerator);
        TP_HOOK(&RealFillAliases, HookFillAliases);
    });
} // namespace
