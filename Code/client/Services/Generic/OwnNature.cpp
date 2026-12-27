#include <TiltedOnlinePCH.h>

#include <Services/OwnNature.h>
#include <Services/PapyrusService.h>
#include <Services/QuestService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedWorldService.h>
#include <Services/TransportService.h>

#include <Forms/TESGlobal.h>
#include <Forms/TESQuest.h>
#include <Forms/TESRace.h>
#include <Games/Overrides.h>
#include <Games/TES.h>
#include <Messages/NotifyBlessing.h>
#include <Misc/GameVM.h>
#include <Misc/ScriptObjects.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <set>

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

namespace OwnNature
{
namespace
{
using Clock = std::chrono::steady_clock;
constexpr auto kSpell = static_cast<FormType>(22);

constexpr uint32_t kVampireQuest = 0xEAFD5;       // PlayerVampireQuest
constexpr uint32_t kCompanions = 0x4B2D9;         // C00
constexpr uint32_t kCureQuest = 0x5C625;          // VC01, Rising at Dawn
constexpr uint32_t kWerewolfCureQuest = 0xF6090;  // PlayerWerewolfCureQuest
constexpr uint32_t kFormQuests[] = {0x2BA16, 0x20071D0}; // the time as a werewolf or vampire lord
constexpr uint32_t kGameDaysPassed = 0x39;
constexpr uint32_t kVampireFaction = 0xC4DE0;
constexpr uint32_t kWerewolfFactions[] = {0x91822, 0x43594};
constexpr uint32_t kCrimeFactions = 0x26953;

constexpr uint32_t kVampireSkills = 0xF5B54; // every vampire has it
constexpr uint32_t kVampireDrain1 = 0x8D5BF; // to 0x8D5C2, by hunger
constexpr uint32_t kDiseases[] = {0xB8780, 0x20037E9};
constexpr uint32_t kDiseaseEffects[] = {0xB8778, 0x20037EC}; // what they do, with the script that turns someone
constexpr uint32_t kBeastForm = 0x92C48;
constexpr uint32_t kVampireLord = 0x200283B;

struct Value
{
    uint32_t Id;
    float Default;
    bool IsVampires; // otherwise the werewolves'
};
constexpr Value kValues[] = {
    {0xED06D, 0.f, true},    // PlayerIsVampire
    {0xF69CF, 0.f, true},    // VampireFeedReady
    {0x2014CBC, 0.f, true},  // DLC1VampireFeedStartTime
    {0x200E8D9, 0.f, true},  // DLC1VampireLordDisallow
    {0x20169DD, 0.f, true},  // DLC1VQ04BecameVamp
    {0x2015FC8, 0.f, true},  // DLC1VampireLevitateStateGlobal
    {0x2014199, 0.f, true},  // DLC1VampireChaliceStopDay
    {0x2014198, 0.f, true},  // DLC1VampireChaliceLevel
    {0x2017E90, 0.f, true},  // DLC1VampireTotalPerksEarned
    {0x200693B, 0.f, true},  // DLC1VampireBloodPoints
    {0x200693A, 5.f, true},  // DLC1VampireNextPerk
    {0x2006938, 0.f, true},  // DLC1VampirePerkPoints
    {0xED06C, 0.f, false},   // PlayerIsWerewolf
    {0x2017E91, 0.f, false}, // DLC1WerewolfTotalPerksEarned
    {0x200693D, 0.f, false}, // DLC1WerewolfFeedPoints
    {0x200693C, 5.f, false}, // DLC1WerewolfNextPerk
    {0x2006939, 0.f, false}, // DLC1WerewolfPerkPoints
};
constexpr size_t kIsVampire = 0, kFeedReady = 1, kIsWerewolf = 12;

// What the two make of someone, from Skyrim.esm and Dawnguard.esm
const std::set<uint32_t> kPowers{
    0x10F1EB, 0x10F1EA, 0x10F1E9, 0x10F1E8, 0x10F1E7, 0x2E1C3, 0xED099, 0xED09D, 0xED09E, 0xF5B54, 0xC1E8B, 0xED09A, 0xED09B, 0xED09C, 0x8D5BF, 0x8D5C0,
    0x8D5C1, 0x8D5C2, 0xED0A4, 0xED0A5, 0xED0A6, 0xED0A7, 0xED0A0, 0xED0A1, 0xED0A2, 0xED0A3, 0xED0A8, 0xED0A9, 0xED0AA, 0xED097, 0xC4DE2, 0xC4DE1, 0x88821,
    0x33976, 0x10FB30, 0xB8780, 0x200283B, 0x200283D, 0x20037E9, 0x2003577, 0x20038B6, 0x20038B7, 0x20038B8, 0x20038B9, 0x20038BA, 0x2005889, 0x20059A1,
    0x20029AC, 0x20068B1, 0x20068B2, 0x20068B4, 0x20068B6, 0x2007A36, 0x2007A37, 0x2007A38, 0x2007A39, 0x2007A3A, 0x2007A3B, 0x2007A3C, 0x2007A3D, 0x2007A3E,
    0x2007EB9, 0x2008E3D, 0x200BA54, 0x200E7AF, 0x200E7B1, 0x200E7C7, 0x200E7D2, 0x200E7DA, 0x200E7F8, 0x2010E04, 0x2010E12, 0x2010E18, 0x2012D15, 0x2012D18,
    0x2013EC8, 0x2013EC9, 0x2013ECA, 0x2013ECB, 0x201419B, 0x201462A, 0x2015FC7, 0x2019324, 0x2019326, 0x2019AD5, 0x2019AD6, 0x2019AD7,
    // werewolves
    0x92C48, 0xF5BA0, 0xF5BA1, 0xF8306, 0xF8208, 0x10F186, 0x10F187, 0x10F188, 0x10F189, 0x10F18A, 0x10C6E8, 0x10C6E9, 0x10C6EA, 0x10C6EB, 0x106396, 0xF3F0A,
    0xEC357, 0xE5F64, 0xA1A3E, 0x6B10E, 0xCF7A1, 0xCF7A0, 0xCF79D, 0xCF793, 0xCF792, 0xCF791, 0xCF78D, 0xCF78C, 0xCE217, 0xE5F68, 0xCF79B, 0xCF790, 0xCE218};

// Dawnguard: Harkon, Serana or another vampire bites whoever plays this
constexpr uint32_t kBitingQuests[] = {0x2002F65, 0x200284F, 0x2004C1C, 0x2004C3D};
constexpr auto kShieldFor = 150s;
constexpr auto kIsOver = 5s;         // the change has to hold for this long before it's undone
constexpr auto kOwnChoice = 10s;     // after talking to someone
constexpr auto kCheckInterval = 1s;
constexpr float kDayUntilTurned = 3.f;

// A Papyrus native, called the way the game does it
template <class TReturn, class TSelf, class... TArgs> TReturn Call(const char* acpScope, const char* acpName, TReturn aDefault, TSelf* apSelf, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpScope, acpName);
    if (!pFunction || !apSelf)
    {
        spdlog::error("No Papyrus function {}.{}, or nothing to call it on", acpScope, acpName);
        return aDefault;
    }
    return PapyrusFunction<TReturn, TSelf, TArgs...>(pFunction)(apSelf, std::move(aArgs)...);
}

template <class TSelf, class... TArgs> void CallVoid(const char* acpScope, const char* acpName, TSelf* apSelf, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpScope, acpName);
    if (!pFunction || !apSelf)
    {
        spdlog::error("No Papyrus function {}.{}, or nothing to call it on", acpScope, acpName);
        return;
    }
    const PapyrusFunction<void, TSelf, TArgs...> cFunction(pFunction);
    cFunction(apSelf, std::move(aArgs)...);
}

Actor* Me() noexcept
{
    return PlayerCharacter::Get();
}

bool Has(uint32_t aSpellId) noexcept
{
    TESForm* pSpell = TESForm::GetById(aSpellId);
    return pSpell && Call<bool>("Actor", "HasSpell", false, Me(), pSpell);
}

float* GlobalOf(uint32_t aId) noexcept
{
    auto* pGlobal = reinterpret_cast<TESGlobal*>(TESForm::GetById(aId));
    return pGlobal ? &pGlobal->f : nullptr;
}

float Today() noexcept
{
    const float* pDays = GlobalOf(kGameDaysPassed);
    return pDays ? *pDays : 0.f;
}

TESQuest* Quest(uint32_t aId) noexcept
{
    return Cast<TESQuest>(TESForm::GetById(aId));
}

// ---- What scripts remember. Looked up by name in the script's own list, and only touched when it's of the right type.

BSScript::Variable* Find(ScriptObject& aObject, const char* acpName, BSScript::Variable::Type aType) noexcept
{
    const ScriptType* pType = aObject.pType;
    if (!pType || !pType->pData)
        return nullptr;
    const BSFixedString cName(acpName);
    struct Named
    {
        const char* Name;
        uint64_t Type;
    };
    const auto* pNames = reinterpret_cast<const Named*>(pType->pData + pType->UserFlagCount * sizeof(uint64_t));
    for (uint32_t i = 0; i < pType->VariableCount; ++i)
    {
        if (pNames[i].Name != cName.data)
            continue;
        return aObject.Variables[i].type == aType ? &aObject.Variables[i] : nullptr;
    }
    return nullptr;
}

// Between two frames only, like WorldMarksService. apOwner: the quest it's on, or nullptr for the first script of that name
bool WithScript(const TESQuest* apOwner, const char* acpScript, const std::function<void(ScriptObject&)>& acVisit) noexcept
{
    auto* pVM = GameVM::Get() ? reinterpret_cast<uint8_t*>(GameVM::Get()->virtualMachine) : nullptr;
    auto* pPolicy = BSScript::IObjectHandlePolicy::Get();
    if (!pVM || !pPolicy)
        return false;
    constexpr uint32_t kQuest = 77;
    const uint64_t cHandle = apOwner ? pPolicy->GetHandleForObject(kQuest, apOwner) : 0;
    const BSFixedString cScript(acpScript);
    BSSpinLockGuard guard(*reinterpret_cast<BSSpinLock*>(pVM + kScriptTableLock));
    const auto* pTable = reinterpret_cast<const ScriptTable*>(pVM + kScriptTable);
    for (uint32_t i = 0; pTable->pEntries && i < pTable->Capacity; ++i)
    {
        const ScriptEntry& entry = pTable->pEntries[i];
        if (!entry.pNext || (apOwner && entry.Handle != cHandle) || entry.Count > 64)
            continue;
        for (uint32_t j = 0; j < entry.Count; ++j)
        {
            auto* pObject = reinterpret_cast<ScriptObject*>((entry.Count > 1 ? entry.pMany[j] : entry.Single) & ~1ull);
            if (!pObject || !pObject->pType || pObject->Handle != entry.Handle || pObject->pType->Name != cScript.data)
                continue;
            acVisit(*pObject);
            return true;
        }
    }
    return false;
}

template <class T> bool ReadScript(const TESQuest* apOwner, const char* acpScript, const char* acpName, BSScript::Variable::Type aType, T BSScript::Variable::Data::*apField, T& aOut) noexcept
{
    bool isDone = false;
    WithScript(apOwner, acpScript, [&](ScriptObject& aObject) {
        if (const auto* pVariable = Find(aObject, acpName, aType))
        {
            aOut = pVariable->data.*apField;
            isDone = true;
        }
    });
    return isDone;
}

template <class T> bool WriteScript(const TESQuest* apOwner, const char* acpScript, const char* acpName, BSScript::Variable::Type aType, T BSScript::Variable::Data::*apField, T aValue) noexcept
{
    bool isDone = false;
    WithScript(apOwner, acpScript, [&](ScriptObject& aObject) {
        if (auto* pVariable = Find(aObject, acpName, aType))
        {
            pVariable->data.*apField = aValue;
            isDone = true;
        }
    });
    return isDone;
}

constexpr const char* kVampireScript = "PlayerVampireQuestScript";
constexpr const char* kCompanionsScript = "CompanionsHousekeepingScript";
constexpr const char* kDiseaseScript = "VampireDiseaseEffectScript";
constexpr const char* kStatus = "::VampireStatus_var";
constexpr const char* kLastFed = "::LastFeedTime_var";
constexpr const char* kBeastBlood = "::PlayerHasBeastBlood_var";
constexpr const char* kTurnsOn = "::VampireChangeTimer_var";
using Variable = BSScript::Variable;

// ----

struct Look // enough to see that someone turned, or was cured
{
    bool IsVampire{};
    bool IsWerewolf{};
    bool IsLord{};
    bool operator==(const Look& acOther) const noexcept { return IsVampire == acOther.IsVampire && IsWerewolf == acOther.IsWerewolf && IsLord == acOther.IsLord; }
};

Look LookAtMe() noexcept
{
    return {Has(kVampireSkills), Has(kBeastForm), Has(kVampireLord)};
}

struct Shield
{
    Clock::time_point Until{};
    Clock::time_point ChangedAt{};
    Look Before{};
    State Nature{};
    uint32_t RaceId{};
    std::set<uint32_t> Powers;
    bool IsRestoring{};
};
Shield s_shield;
Clock::time_point s_nextCheck{}, s_lastTalk{}, s_nextMatch{};
float s_turnsOn{}; // still to be written once the disease has started again
Clock::time_point s_turnsOnAt{};
int s_diseaseTries{};

// Having the spell isn't enough: the one from a vampire's bite only takes hold one time in ten
bool HasDiseaseEffect() noexcept
{
    return std::any_of(std::begin(kDiseaseEffects), std::end(kDiseaseEffects), [](uint32_t aId) {
        TESForm* pEffect = TESForm::GetById(aId);
        return pEffect && Call<bool>("Actor", "HasMagicEffect", false, Me(), pEffect);
    });
}

bool IsSick() noexcept
{
    return s_turnsOn > 0.f || HasDiseaseEffect();
}

void RemoveDiseases() noexcept
{
    for (const uint32_t cId : kDiseases)
    {
        TESForm* pDisease = TESForm::GetById(cId);
        if (!pDisease)
            continue;
        if (Has(cId))
            Call<bool>("Actor", "RemoveSpell", false, Me(), pDisease);
        Call<bool>("Actor", "DispelSpell", false, Me(), pDisease); // caught from a bite it isn't among the spells
    }
}

// Whoever was sick when they left still is, so it's tried until it takes hold
bool StartDisease() noexcept
{
    TESForm* pDisease = TESForm::GetById(kDiseases[1]); // the same illness, but this one always takes hold
    for (int i = 0; pDisease && i < 5 && !HasDiseaseEffect(); ++i)
    {
        RemoveDiseases();
        Call<bool>("Actor", "AddSpell", false, Me(), pDisease, false);
        ++s_diseaseTries;
    }
    return HasDiseaseEffect();
}

void ApplyCure(const State& acState) noexcept
{
    TESQuest* pQuest = Quest(kCureQuest);
    if (!pQuest)
        return;
    ScopedQuestOverride _;
    if (pQuest->IsStopped() == acState.IsCureRunning)
    {
        if (acState.IsCureRunning)
        {
            bool started = false;
            pQuest->EnsureQuestStarted(started, true);
            spdlog::info("Own nature: this player is looking for a cure, quest started {}", started);
        }
        else
        {
            QuestService::StopQuest(kCureQuest);
            spdlog::info("Own nature: the search for a cure was somebody else's");
        }
    }
    const std::set<uint16_t> cDone(acState.CureDone.begin(), acState.CureDone.end());
    for (TESQuest::Stage* pStage : pQuest->stages)
    {
        if (pStage)
            pStage->flags = cDone.count(pStage->stageIndex) ? pStage->flags | 1 : pStage->flags & ~1;
    }
    pQuest->currentStage = acState.CureStage;
    pQuest->flags = acState.IsCureCompleted ? pQuest->flags | TESQuest::Completed : pQuest->flags & ~TESQuest::Completed;
    if (acState.IsCureRunning)
    {
        for (const auto& [index, state] : acState.CureObjectives)
            pQuest->SetObjectiveState(index, state);
    }
}

// Two things the game keeps about beast blood besides the power itself
void MatchBeastBlood(const bool cIsWerewolf) noexcept
{
    bool isWritten = false;
    const TESQuest* pCompanions = Quest(kCompanions);
    if (pCompanions && ReadScript(pCompanions, kCompanionsScript, kBeastBlood, Variable::kBoolean, &Variable::Data::b, isWritten) && isWritten != cIsWerewolf)
    {
        WriteScript(pCompanions, kCompanionsScript, kBeastBlood, Variable::kBoolean, &Variable::Data::b, cIsWerewolf);
        spdlog::info("Own nature: beast blood {}, the quest said {}", cIsWerewolf, isWritten);
    }
    if (float* pValue = GlobalOf(kValues[kIsWerewolf].Id))
        *pValue = cIsWerewolf ? 1.f : 0.f;

    // Without it the fire in Ysgramor's tomb has no cure to offer
    TESQuest* pCure = Quest(kWerewolfCureQuest);
    if (cIsWerewolf && pCure && pCure->IsStopped())
    {
        ScopedQuestOverride _;
        for (TESQuest::Stage* pStage : pCure->stages)
        {
            if (pStage)
                pStage->flags &= ~1;
        }
        pCure->currentStage = 0;
        pCure->flags &= ~TESQuest::Completed;
        bool started = false;
        pCure->EnsureQuestStarted(started, true);
        spdlog::info("Own nature: a werewolf can be cured, quest started {}", started);
    }
}

void Restore() noexcept
{
    TESRace* pRace = Cast<TESRace>(TESForm::GetById(s_shield.RaceId));
    if (pRace && Me()->race != pRace)
        CallVoid("Actor", "SetRace", Me(), pRace);
    for (const uint32_t cId : kPowers)
    {
        TESForm* pForm = TESForm::GetById(cId);
        if (!pForm || pForm->formType != kSpell)
            continue;
        const bool cHad = s_shield.Powers.count(cId) != 0;
        if (Has(cId) == cHad)
            continue;
        if (cHad)
            Call<bool>("Actor", "AddSpell", false, Me(), pForm, false);
        else
            Call<bool>("Actor", "RemoveSpell", false, Me(), pForm);
    }
    Apply(s_shield.Nature, [](uint32_t aId) { return s_shield.Powers.count(aId) != 0; });
    spdlog::info("Own nature: somebody else's quest changed this player, undone");
}
} // namespace

uint8_t WhatAmI() noexcept
{
    if (!Me())
        return 0;
    return (Has(kVampireSkills) ? NotifyBlessing::kVampire : 0) | (Has(kBeastForm) ? NotifyBlessing::kWerewolf : 0) | (IsSick() ? NotifyBlessing::kDisease : 0);
}

// The game's own ways out, the stages that its cures end with
void Heal(uint8_t aWhat) noexcept
{
    const auto cEnd = [](uint32_t aQuest, uint16_t aStage)
    {
        TESQuest* pQuest = Quest(aQuest);
        if (!pQuest)
            return;
        ScopedQuestOverride _;
        for (TESQuest::Stage* pStage : pQuest->stages)
        {
            if (pStage && pStage->stageIndex == aStage)
                pStage->flags &= ~1;
        }
        pQuest->ScriptSetStage(aStage);
        s_shield = {}; // wanted, so nothing puts it back
        spdlog::info("Own nature: healed, {:X} is at stage {}", aQuest, aStage);
    };
    if (aWhat & NotifyBlessing::kDisease && IsSick())
    {
        RemoveDiseases();
        s_turnsOn = 0.f;
    }
    if (aWhat & NotifyBlessing::kVampire && Has(kVampireSkills))
        cEnd(kVampireQuest, 10);
    if (aWhat & NotifyBlessing::kWerewolf && Has(kBeastForm))
        cEnd(kWerewolfCureQuest, 100);
}

bool IsOwnPower(uint32_t aFormId) noexcept
{
    return kPowers.count(aFormId) != 0;
}

State MakeNone() noexcept
{
    State state{};
    state.IsKnown = true;
    for (const Value& value : kValues)
        state.Values.push_back(value.Default);
    return state;
}

State Capture() noexcept
{
    State state{};
    if (!Me())
        return state;
    state.IsKnown = true;
    if (Has(kVampireSkills))
    {
        const TESQuest* pQuest = Quest(kVampireQuest);
        ReadScript(pQuest, kVampireScript, kStatus, Variable::kInteger, &Variable::Data::i, state.VampireStatus);
        ReadScript(pQuest, kVampireScript, kLastFed, Variable::kFloat, &Variable::Data::f, state.LastFed);
    }
    if (IsSick())
    {
        state.TurnsOn = s_turnsOn;
        if (s_turnsOn <= 0.f)
            ReadScript(nullptr, kDiseaseScript, kTurnsOn, Variable::kFloat, &Variable::Data::f, state.TurnsOn);
        if (state.TurnsOn <= 0.f) // it only just started
            state.TurnsOn = Today() + kDayUntilTurned;
    }
    for (const Value& value : kValues)
    {
        const float* pValue = GlobalOf(value.Id);
        state.Values.push_back(pValue ? *pValue : value.Default);
    }
    if (TESQuest* pCure = Quest(kCureQuest))
    {
        state.IsCureRunning = !pCure->IsStopped();
        state.IsCureCompleted = (pCure->flags & TESQuest::Completed) != 0;
        state.CureStage = pCure->currentStage;
        for (TESQuest::Stage* pStage : pCure->stages)
        {
            if (pStage && pStage->IsDone())
                state.CureDone.push_back(pStage->stageIndex);
        }
        for (const TESQuest::Objective* pObjective : pCure->objectives)
        {
            if (pObjective && pObjective->state)
                state.CureObjectives.push_back({pObjective->stageId, pObjective->state});
        }
    }
    return state;
}

void Apply(const State& acState, const std::function<bool(uint32_t)>& acIsWanted) noexcept
{
    Actor* pMe = Me();
    TESQuest* pVampires = Quest(kVampireQuest);
    if (!pMe || !pVampires)
        return;

    const bool cIsVampire = acIsWanted(kVampireSkills);
    State state = acState;
    if (!state.IsKnown)
    {
        // From before this was kept: the powers tell. Points can't be told from the last holder's, so those who are one keep them.
        state = MakeNone();
        for (size_t i = 0; i < std::size(kValues); ++i)
        {
            const float* pValue = GlobalOf(kValues[i].Id);
            if (pValue && (kValues[i].IsVampires ? cIsVampire : acIsWanted(kBeastForm)))
                state.Values[i] = *pValue;
        }
        if (cIsVampire)
        {
            state.LastFed = Today();
            state.VampireStatus = 1;
        }
        else if (std::any_of(std::begin(kDiseases), std::end(kDiseases), acIsWanted))
            state.TurnsOn = Today() + kDayUntilTurned;
    }
    if (cIsVampire)
    {
        // What they can do and how hungry they are always go together
        for (uint32_t i = 0; i < 4; ++i)
        {
            if (acIsWanted(kVampireDrain1 + i))
                state.VampireStatus = static_cast<int32_t>(i) + 1;
        }
        state.VampireStatus = std::clamp(state.VampireStatus, 1, 4);
        if (!acState.IsKnown)
            state.LastFed = Today() - static_cast<float>(state.VampireStatus - 1);
    }
    else
        state.VampireStatus = 0;

    state.Values.resize(std::size(kValues));
    state.Values[kIsVampire] = cIsVampire ? 1.f : 0.f;
    state.Values[kFeedReady] = cIsVampire ? static_cast<float>(state.VampireStatus - 1) : 0.f;
    for (size_t i = 0; i < std::size(kValues); ++i)
    {
        if (float* pValue = GlobalOf(kValues[i].Id))
            *pValue = state.Values[i];
    }

    const bool cIsStatusSet = WriteScript(pVampires, kVampireScript, kStatus, Variable::kInteger, &Variable::Data::i, state.VampireStatus);
    const bool cIsFedSet = WriteScript(pVampires, kVampireScript, kLastFed, Variable::kFloat, &Variable::Data::f, state.LastFed);
    if (!cIsStatusSet || !cIsFedSet)
        spdlog::warn("Own nature: the vampire script isn't there or looks different, status {} last fed {}", cIsStatusSet, cIsFedSet);

    // The hunger gets worse by the clock, for vampires only
    CallVoid("Form", "UnregisterForUpdateGameTime", static_cast<TESForm*>(pVampires));
    if (cIsVampire && state.VampireStatus < 4)
        CallVoid("Form", "RegisterForUpdateGameTime", static_cast<TESForm*>(pVampires), 12.f);
    for (TESQuest::Stage* pStage : pVampires->stages) // being cured is a stage: it can happen to each of us
    {
        if (pStage && pStage->stageIndex == 10)
            pStage->flags &= ~1;
    }

    if (TESForm* pFaction = TESForm::GetById(kVampireFaction); pFaction && !cIsVampire)
        CallVoid("Actor", "RemoveFromFaction", pMe, pFaction);

    // The world was saved by someone in another shape: that was them, and so was everybody's anger about it
    bool wasBeast = false;
    for (const uint32_t cId : kFormQuests)
    {
        const TESQuest* pForm = Quest(cId);
        if (!pForm || pForm->IsStopped())
            continue;
        wasBeast = true;
        ScopedQuestOverride _;
        QuestService::StopQuest(cId);
    }
    if (wasBeast)
    {
        spdlog::info("Own nature: the world was saved by a werewolf or vampire lord, setting that right");
        CallVoid("Actor", "SetAttackActorOnSight", pMe, false);
        for (const uint32_t cId : kWerewolfFactions)
        {
            if (TESForm* pFaction = TESForm::GetById(cId))
                CallVoid("Actor", "RemoveFromFaction", pMe, pFaction);
        }
        TESForm* pList = TESForm::GetById(kCrimeFactions);
        const int32_t cCount = pList ? Call<int32_t>("FormList", "GetSize", 0, pList) : 0;
        for (int32_t i = 0; i < cCount; ++i)
        {
            if (TESForm* pFaction = Call<TESForm*>("FormList", "GetAt", nullptr, pList, i))
                CallVoid("Faction", "SetPlayerEnemy", pFaction, false);
        }
    }

    ApplyCure(state);
    MatchBeastBlood(acIsWanted(kBeastForm));
    s_nextMatch = Clock::now() + 15s;

    s_turnsOn = !cIsVampire && state.TurnsOn > 0.f ? std::min(state.TurnsOn, Today() + kDayUntilTurned) : 0.f;
    s_turnsOnAt = Clock::now() + 8s;
    s_diseaseTries = 0;
    if (s_turnsOn <= 0.f) // a spell without its effect, or one that took hold only now
        RemoveDiseases();
    spdlog::info("Own nature: vampire {} (hunger {}, last fed on day {:.2f}), werewolf {}, sick {} (turns on day {:.2f}), looking for a cure {}, known {}", cIsVampire, state.VampireStatus, state.LastFed, acIsWanted(kBeastForm),
                 s_turnsOn > 0.f, s_turnsOn, state.IsCureRunning, acState.IsKnown);
}

void OnRemoteStage(uint32_t aQuestFormId) noexcept
{
    if (std::find(std::begin(kBitingQuests), std::end(kBitingQuests), aQuestFormId) == std::end(kBitingQuests) || !SharedCharacter::CanCapture())
        return;
    const auto cNow = Clock::now();
    if (cNow > s_shield.Until)
    {
        s_shield = {};
        s_shield.Before = LookAtMe();
        s_shield.Nature = Capture();
        s_shield.RaceId = Me()->race->formID;
        for (const uint32_t cId : kPowers)
        {
            const TESForm* pForm = TESForm::GetById(cId);
            if (pForm && pForm->formType == kSpell && Has(cId))
                s_shield.Powers.insert(cId);
        }
        spdlog::info("Own nature: somebody else plays quest {:X} on, this player stays what they are", aQuestFormId);
    }
    s_shield.Until = cNow + kShieldFor;
}

void OnOwnStage(uint32_t aQuestFormId) noexcept
{
    const auto cNow = Clock::now();
    if (cNow > s_shield.Until || cNow - s_lastTalk > kOwnChoice || std::find(std::begin(kBitingQuests), std::end(kBitingQuests), aQuestFormId) == std::end(kBitingQuests))
        return;
    spdlog::info("Own nature: this player plays quest {:X} on, what happens is their choice", aQuestFormId);
    s_shield = {};
}

void OnUpdate() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < s_nextCheck || !World::Get().GetTransport().IsOnline() || !Me())
        return;
    s_nextCheck = cNow + kCheckInterval;
    if (SharedCharacter::IsMenuOpen("Dialogue Menu"))
        s_lastTalk = cNow;
    if (!SharedCharacter::CanCapture() || !World::Get().ctx().at<SharedWorldService>().IsPlaying())
        return;

    if (s_turnsOn > 0.f && Has(kBeastForm) && s_diseaseTries >= 3 && !HasDiseaseEffect())
    {
        spdlog::info("Own nature: a werewolf doesn't stay ill, no more tries");
        RemoveDiseases();
        s_turnsOn = 0.f;
    }
    else if (s_turnsOn > 0.f && !HasDiseaseEffect() && s_diseaseTries < 30)
    {
        if (StartDisease())
            spdlog::info("Own nature: the disease took hold again after {} tries", s_diseaseTries);
        s_turnsOnAt = cNow + 8s; // its script sets the day itself first
    }
    else if (s_turnsOn > 0.f && cNow >= s_turnsOnAt)
    {
        const bool cIsSet = WriteScript<float>(nullptr, kDiseaseScript, kTurnsOn, Variable::kFloat, &Variable::Data::f, s_turnsOn);
        spdlog::info("Own nature: the disease goes on where it was, turns on day {:.2f}: {}", s_turnsOn, cIsSet);
        s_turnsOn = 0.f;
    }

    if (cNow < s_shield.Until || s_shield.ChangedAt != Clock::time_point{})
    {
        const TESQuest* pCure = Quest(kCureQuest);
        const Look cLook = LookAtMe();
        // Only being cured counts: whoever was cured once stays at that stage
        const bool cIsOwnCure = pCure && pCure->currentStage >= 185 && s_shield.Before.IsVampire && !cLook.IsVampire;
        if (s_shield.IsRestoring || cIsOwnCure || cLook == s_shield.Before)
            s_shield.ChangedAt = {};
        else if (s_shield.ChangedAt == Clock::time_point{})
            s_shield.ChangedAt = cNow;
        else if (cNow - s_shield.ChangedAt > kIsOver)
        {
            s_shield.IsRestoring = true;
            QueueMainLoopTask([]() {
                if (Me() && s_shield.IsRestoring)
                    Restore();
                s_shield.ChangedAt = {};
                s_shield.IsRestoring = false;
            });
        }
        return;
    }

    if (cNow >= s_nextMatch)
    {
        s_nextMatch = cNow + 5s;
        MatchBeastBlood(Has(kBeastForm));
    }
}

void Reset() noexcept
{
    s_shield = {};
    s_turnsOn = 0.f;
}
} // namespace OwnNature
