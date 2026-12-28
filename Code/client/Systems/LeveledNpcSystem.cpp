#include <TiltedOnlinePCH.h>

#include <Systems/LeveledNpcSystem.h>
#include <Actor.h>
#include <ExtraData/ExtraLeveledCreature.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/TESNPC.h>
#include <Misc/GarbageCollector.h>

bool LeveledNpcSystem::IsLeveledNpcBase(const TESNPC* apBase) noexcept
{
    if (!apBase || apBase->IsTemporary())
        return false;

    const TESForm* pTemplate = apBase->actorData.baseTemplateForm;
    return pTemplate && pTemplate->formType == FormType::LeveledCharacter;
}

TESNPC* LeveledNpcSystem::GetOriginalBase(const Actor* apActor) noexcept
{
    if (!apActor)
        return nullptr;

    const auto* pExtra = static_cast<ExtraLeveledCreature*>(apActor->extraData.GetByType(ExtraDataType::LeveledCreature));
    if (pExtra && pExtra->originalBase)
        return Cast<TESNPC>(pExtra->originalBase);

    auto* pBase = Cast<TESNPC>(apActor->baseForm);
    return IsLeveledNpcBase(pBase) ? pBase : nullptr;
}

void LeveledNpcSystem::KeepName(Actor* apActor, TESNPC* apOriginal, TESNPC* apPick) noexcept
{
    auto* pBase = apActor ? Cast<TESNPC>(apActor->baseForm) : nullptr;
    if (!pBase || !apPick || pBase == apOriginal || !IsLeveledNpcBase(apOriginal))
        return;

    // Only the game knows whose name counts, so it makes such a person once
    static TiltedPhoques::Map<uint64_t, TiltedPhoques::String> s_names;
    const auto [it, cNew] = s_names.try_emplace(static_cast<uint64_t>(apOriginal->formID) << 32 | apPick->formID);
    if (cNew)
        if (auto* pResolved = static_cast<TESNPC*>(TESActorBaseData::CreateTemplateActorBase(apOriginal, apPick)))
        {
            if (const char* pName = pResolved->fullName.value.AsAscii())
                it.value() = pName;
            if (pResolved != apOriginal && pResolved != apPick)
                GarbageCollector::Get()->Add(pResolved);
        }

    const char* pOwnName = pBase->fullName.value.AsAscii();
    if (it->second.empty() || (pOwnName && it->second == pOwnName) || apActor->extraData.Contains(ExtraDataType::TextDisplayData))
        return;
    apActor->extraData.Add(ExtraDataType::TextDisplayData, ExtraTextDisplayData::Create(it->second.c_str()));
    spdlog::info("{:X} is called {} like in the owner's game, not {}", apActor->formID, it->second.c_str(), pOwnName ? pOwnName : "");
}

bool LeveledNpcSystem::ApplyPick(Actor* apActor, TESNPC* apPick) noexcept
{
    if (!apPick)
        return false;

    // Skyrim resolves a leveled NPC by copying the original base, then
    // applying the pick according to that base's template flags. Using
    // the pick itself discards data such as a hold guard's name/outfit.
    auto* pOriginalBase = GetOriginalBase(apActor);
    auto* pResolvedBase = pOriginalBase ? TESActorBaseData::CreateTemplateActorBase(pOriginalBase, apPick) : nullptr;
    if (!pResolvedBase)
        return false;

    auto* pOldBase = Cast<TESNPC>(apActor->baseForm);
    apActor->SetLeveledCreature(pOriginalBase, apPick);
    apActor->SetObjectReference(pResolvedBase);

    // Match RecalcLeveledActor's disposal policy, but never dispose of
    // a static pick left by the old reconciliation implementation.
    if (pOldBase && pOldBase->IsTemporary() && pOldBase != pOriginalBase && pOldBase != apPick)
        GarbageCollector::Get()->Add(pOldBase);

    spdlog::info("Applied leveled NPC pick for actor {:X}, original base: {:X}, base: {:X}, pick: {:X}",
        apActor->formID, pOriginalBase->formID, pResolvedBase->formID, apPick->formID);
    return true;
}
