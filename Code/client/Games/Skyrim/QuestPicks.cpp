#include <TiltedOnlinePCH.h>

// Quests that send the player to a random place or person (bounties, jobs for the guilds, Arniel's errands) pick it when
// they start, in each game on its own, so two players were sent to different dungeons. Here the picks come from a
// generator that both games start in the same place: from the quest, and the hour of the game it starts in. Each role starts
// it again, so a role that one game has to look at longer, or skips, doesn't change the ones after it.
// Which candidates there are still depends on what each game has loaded. When another game started the quest first, its picks
// are known (Expect) and taken over, before the quest puts things of its own there.

#include <QuestPicks.h>
#include <Forms/TESQuest.h>
#include <PlayerCharacter.h>
#include <Games/Skyrim/ExtraData/ExtraAliasInstanceArray.h>
#include <Forms/TESGlobal.h>
#include <TimeManager.h>
#include <Services/PartyService.h>
#include <World.h>

#include <map>
#include <mutex>

namespace
{
constexpr uint32_t kPlayer = 0x14;
constexpr uint32_t kFillType = 0x20; // in a role: 0 by conditions, 1 always the same, 3 from what started the quest, 4 made for it
constexpr uint16_t kCreated = 4;
constexpr auto kLocation = static_cast<FormType>(104);

struct Expected
{
    std::vector<QuestPicks::Pick> Picks;
    std::chrono::steady_clock::time_point Until;
};
std::mutex s_expectedLock;
std::map<uint32_t, Expected> s_expected; // by quest

thread_local const TESQuest* s_pQuest = nullptr; // being filled
thread_local const std::vector<QuestPicks::Pick>* s_pPicks = nullptr;
thread_local uint32_t s_seed = 0;
constexpr size_t kGeneratorSize = 0x9D0; // Mersenne twister: 624 numbers, where it is, whether it's seeded
thread_local uint8_t* s_pGenerator = nullptr;
thread_local uint32_t s_draws = 0;

using TGetGenerator = void*();
using TSeed = void(void* apGenerator, uint32_t aSeed);
TP_THIS_FUNCTION(TFillAliases, bool, TESQuest, void* apEvent, void* apUnk1, void* apUnk2);
// Look for who or what gets one role. The handle stands for nothing when there's nobody.
TP_THIS_FUNCTION(TFindReference, uint32_t*, TESQuest, uint32_t* apHandle, BGSBaseAlias* apAlias, void* apEvent, void* apTimeLimit, bool* apTimedOut);
TP_THIS_FUNCTION(TFindLocation, TESForm*, TESQuest, BGSBaseAlias* apAlias, void* apEvent);

TGetGenerator* RealGetGenerator = nullptr;
TSeed* Seed = nullptr;
TFillAliases* RealFillAliases = nullptr;
TFindReference* RealFindReference = nullptr;
TFindLocation* RealFindLocation = nullptr;

void* HookGetGenerator()
{
    s_draws += s_pGenerator != nullptr;
    return s_pGenerator ? s_pGenerator : RealGetGenerator();
}

uint32_t GetExpected(const BGSBaseAlias* apAlias) noexcept
{
    if (!s_pPicks)
        return 0;
    const auto it = std::find_if(s_pPicks->begin(), s_pPicks->end(), [apAlias](const auto& acPick) { return acPick.AliasId == apAlias->aliasId; });
    return it != s_pPicks->end() ? it->FormId : 0;
}

uint32_t* TP_MAKE_THISCALL(HookFindReference, TESQuest, uint32_t* apHandle, BGSBaseAlias* apAlias, void* apEvent, void* apTimeLimit, bool* apTimedOut)
{
    if (!apAlias || !s_pGenerator || s_pQuest != apThis)
        return TiltedPhoques::ThisCall(RealFindReference, apThis, apHandle, apAlias, apEvent, apTimeLimit, apTimedOut);

    const uint16_t cFill = *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(apAlias) + kFillType);
    const uint32_t cExpected = cFill != kCreated ? GetExpected(apAlias) : 0;
    if (cExpected && cExpected != kPlayer)
    {
        const auto* pReference = Cast<TESObjectREFR>(TESForm::GetById(cExpected));
        if (pReference && !pReference->IsDeleted())
        {
            *apHandle = pReference->GetHandle().handle.iBits;
            if (apTimedOut)
                *apTimedOut = false;
            spdlog::info("Quest {:X}: role {} is {:X}, like in the other games", apThis->formID, apAlias->aliasId, cExpected);
            return apHandle;
        }
        spdlog::info("Quest {:X}: role {} is {:X} in the other games, that isn't loaded here", apThis->formID, apAlias->aliasId, cExpected);
    }

    Seed(s_pGenerator, s_seed ^ (apAlias->aliasId + 1) * 0x9E3779B1u);
    uint32_t* pResult = TiltedPhoques::ThisCall(RealFindReference, apThis, apHandle, apAlias, apEvent, apTimeLimit, apTimedOut);
    // "Whoever did it": here nobody did, and without this one the quest wouldn't start at all
    if (cExpected == kPlayer && pResult && !(apTimedOut && *apTimedOut) && !TESObjectREFR::GetByHandle(*pResult))
    {
        *pResult = PlayerCharacter::Get()->GetHandle().handle.iBits;
        spdlog::info("Quest {:X}: role {} is the player, like in the other games", apThis->formID, apAlias->aliasId);
    }
    return pResult;
}

TESForm* TP_MAKE_THISCALL(HookFindLocation, TESQuest, BGSBaseAlias* apAlias, void* apEvent)
{
    if (!apAlias || !s_pGenerator || s_pQuest != apThis)
        return TiltedPhoques::ThisCall(RealFindLocation, apThis, apAlias, apEvent);

    if (const uint32_t cExpected = GetExpected(apAlias))
    {
        TESForm* pLocation = TESForm::GetById(cExpected);
        if (pLocation && pLocation->formType == kLocation)
        {
            spdlog::info("Quest {:X}: place {} is {:X}, like in the other games", apThis->formID, apAlias->aliasId, cExpected);
            return pLocation;
        }
    }
    Seed(s_pGenerator, s_seed ^ (apAlias->aliasId + 1) * 0x9E3779B1u);
    return TiltedPhoques::ThisCall(RealFindLocation, apThis, apAlias, apEvent);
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
    std::vector<QuestPicks::Pick> picks;
    {
        std::scoped_lock lock(s_expectedLock);
        const auto it = s_expected.find(apThis->formID);
        if (it != s_expected.end() && std::chrono::steady_clock::now() < it->second.Until)
            picks = it->second.Picks; // stays, a quest with many roles is filled in several goes
    }
    s_pGenerator = generator;
    s_draws = 0;
    s_seed = cSeed;
    s_pQuest = apThis;
    s_pPicks = picks.empty() ? nullptr : &picks;
    const bool cResult = TiltedPhoques::ThisCall(RealFillAliases, apThis, apEvent, apUnk1, apUnk2);
    s_pPicks = nullptr;
    s_pQuest = nullptr;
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
        POINTER_SKYRIMSE(TFindReference, s_findReference, 25063);
        POINTER_SKYRIMSE(TFindLocation, s_findLocation, 25064);

        RealGetGenerator = s_getGenerator.Get();
        Seed = s_seed.Get();
        RealFillAliases = s_fillAliases.Get();
        RealFindReference = s_findReference.Get();
        RealFindLocation = s_findLocation.Get();

        TP_HOOK(&RealGetGenerator, HookGetGenerator);
        TP_HOOK(&RealFillAliases, HookFillAliases);
        TP_HOOK(&RealFindReference, HookFindReference);
        TP_HOOK(&RealFindLocation, HookFindLocation);
    });
} // namespace

void QuestPicks::Expect(uint32_t aQuestFormId, std::vector<Pick> aPicks) noexcept
{
    std::scoped_lock lock(s_expectedLock);
    s_expected[aQuestFormId] = {std::move(aPicks), std::chrono::steady_clock::now() + 30s};
}

void QuestPicks::Forget(uint32_t aQuestFormId) noexcept
{
    std::scoped_lock lock(s_expectedLock);
    s_expected.erase(aQuestFormId);
}
