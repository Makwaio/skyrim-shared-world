#include <Games/References.h>
#include <Games/Skyrim/EquipManager.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <Misc/GameVM.h>
#include <DefaultObjectManager.h>
#include <Games/Skyrim/BelongingsAtOnce.h>
#include <Games/Skyrim/SharedDeath.h>
#include <Forms/TESNPC.h>
#include <Forms/BGSOutfit.h>
#include <Forms/TESObjectARMO.h>
#include <Components/TESLeveledList.h>
#include <Components/TESContainer.h>
#include <Forms/TESFaction.h>
#include <Forms/TESQuest.h>
#include <Components/TESActorBaseData.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <ExtraData/ExtraLeveledCreature.h>
#include <Games/Memory.h>
#include <Combat/CombatController.h>

#include <Events/HealthChangeEvent.h>
#include <Events/InventoryChangeEvent.h>
#include <Events/MountEvent.h>
#include <Events/DialogueEvent.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Events/HitEvent.h>
#include <Services/BattleService.h>
#include <Services/TrainingPartner.h>
#include <Services/DragonbornService.h>
#include <Services/ExecutionService.h>
#include <Services/NpcTalkService.h>
#include <Services/OwnCrimesService.h>
#include <Events/RemoveSpellEvent.h>

#include <Games/TES.h>
#include <World.h>
#include <Services/PapyrusService.h>

#include <Forms/ActorValueInfo.h>
#include <Forms/TESRace.h>

#include <Effects/ValueModifierEffect.h>
#include <Forms/EffectSetting.h>
#include <Magic/EffectItem.h>

#include <Games/Skyrim/Misc/InventoryEntry.h>
#include <Games/Skyrim/ExtraData/ExtraCount.h>
#include <Games/Misc/ActorKnowledge.h>

#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraOutfitItem.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraSoul.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <Forms/TESObjectCELL.h>

#include <Structs/Skyrim/AnimationGraphDescriptor_BHR_Master.h>

#include <Games/Overrides.h>
#include <Forms/AlchemyItem.h>
#include <Services/WorldDropsService.h>
#include <Games/Skyrim/BSAnimationGraphManager.h>
#include <Havok/hkbStateMachine.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Havok/bhkCharacterController.h>

#include <ModCompat/BehaviorVar.h>

namespace
{
// AI updates run on job threads, so ownership is resolved when the runner hands the event to the main thread
void QueueActorInventoryChange(InventoryChangeEvent aEvent, TESObjectREFR* apTransferReference = nullptr)
{
    aEvent.IsPlayerTransfer = apTransferReference && apTransferReference == PlayerCharacter::Get();
    World::Get().GetRunner().Trigger(std::move(aEvent));
}
}

#ifdef SAVE_STUFF

#include <Games/Skyrim/SaveLoad.h>
#include "Actor.h"

void Actor::Save_Reversed(const uint32_t aChangeFlags, Buffer::Writer& aWriter)
{
    BGSSaveFormBuffer buffer;

    Save(&buffer);

    AIProcess* pProcess = currentProcess;
    const int32_t handlerId = pProcess != nullptr ? pProcess->handlerId : -1;

    aWriter.WriteBytes((uint8_t*)&handlerId, 4); // TODO: is this needed ?
    aWriter.WriteBytes((uint8_t*)&flags1, 4);

    //     if (!handlerId
    //         && (uint8_t)AIProcess::GetBoolInSubStructure(pProcess))
    //     {
    //         Actor::SaveSkinFar(this);
    //     }

    TESObjectREFR::Save_Reversed(aChangeFlags, aWriter);

    if (pProcess)
        ; // Skyrim saves the process manager state, but we don't give a shit so skip !

    aWriter.WriteBytes((uint8_t*)&unk194, 4);
    aWriter.WriteBytes((uint8_t*)&headTrackingUpdateDelay, 4);
    aWriter.WriteBytes((uint8_t*)&unk9C, 4);
    // We skip 0x180 as it's not something we care about, some timer related data

    aWriter.WriteBytes((uint8_t*)&unk98, 4);
    // skip A8 - related to timers
    // skip AC - related to timers as well
    aWriter.WriteBytes((uint8_t*)&unkB0, 4);
    // skip E4 - never seen this used
    // skip E8 - same as E4
    aWriter.WriteBytes((uint8_t*)&unk84, 4);
    aWriter.WriteBytes((uint8_t*)&unkA4, 4);
    // skip baseForm->weight
    // skip 12C

    // Save actor state sub_6F0FB0
}

#endif

TP_THIS_FUNCTION(TRemoveSpell, bool, Actor, MagicItem*);
TP_THIS_FUNCTION(TCharacterConstructor, Actor*, Actor);
TP_THIS_FUNCTION(TCharacterConstructor2, Actor*, Actor, uint8_t aUnk);
TP_THIS_FUNCTION(TCharacterDestructor, Actor*, Actor);
TP_THIS_FUNCTION(TAddInventoryItem, void, Actor, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner);
TP_THIS_FUNCTION(TPickUpObject, void*, Actor, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2);
TP_THIS_FUNCTION(TDropObject, void*, Actor, void* apResult, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation);
TP_THIS_FUNCTION(TSetPosition, char, Actor, NiPoint3& acPosition);
TP_THIS_FUNCTION(TActorProcess, char, Actor, float aValue);

using TGetLocation = TESForm*(TESForm*);
static TGetLocation* FUNC_GetActorLocation;

TCharacterConstructor* RealCharacterConstructor;
TCharacterConstructor2* RealCharacterConstructor2;
TCharacterDestructor* RealCharacterDestructor;

static TRemoveSpell* RealRemoveSpell = nullptr;
static TAddInventoryItem* RealAddInventoryItem = nullptr;
static TPickUpObject* RealPickUpObject = nullptr;
static TDropObject* RealDropObject = nullptr;
static TSetPosition* RealSetPosition = nullptr;
static TActorProcess* RealActorProcess = nullptr;

float Actor::GetSpeed() noexcept
{
    static BSFixedString speedSampledStr("SpeedSampled");
    float speed = 0.f;
    animationGraphHolder.GetVariableFloat(&speedSampledStr, &speed);

    return speed;
}

void Actor::SetSpeed(float aSpeed) noexcept
{
    static BSFixedString speedSampledStr("SpeedSampled");
    animationGraphHolder.SetVariableFloat(&speedSampledStr, aSpeed);
}

TESNPC* Actor::GetLeveledPick() const noexcept
{
    const auto* pExtra = static_cast<ExtraLeveledCreature*>(extraData.GetByType(ExtraDataType::LeveledCreature));
    TESActorBase* pTemplate = pExtra ? pExtra->templateBase : nullptr;
    if (!pTemplate || pTemplate->formType != FormType::Npc || pTemplate->IsTemporary())
        return nullptr;

    return static_cast<TESNPC*>(pTemplate);
}

uint16_t Actor::GetLevel() const noexcept
{
    TP_THIS_FUNCTION(TGetLevel, uint16_t, const Actor);
    POINTER_SKYRIMSE(TGetLevel, s_getLevel, 37334);
    return TiltedPhoques::ThisCall(s_getLevel, this);
}

void Actor::ForcePosition(const NiPoint3& acPosition) noexcept
{
    ScopedReferencesOverride recursionGuard;

    bool updateController = true;
    if ((GetExtension()->IsRemote() || DragonbornService::IsCarried(this)) && currentProcess)
    {
        if (auto* pController = currentProcess->GetCharController())
        {
            // A newly created controller may be positioned before ActorProcess.
            // Both SetPositionImpl and the following velocity reset need a step
            updateController = pController->UpdateStepTiming();
        }
    }

    // With no usable step yet, update the reference/3D now; interpolation will
    // catch the controller up once physics timing becomes available
    SetPosition(acPosition, updateController);
}

void Actor::QueueUpdate() noexcept
{
    auto* pSetting = INISettingCollection::Get()->GetSetting("bUseFaceGenPreprocessedHeads:General");
    const auto originalValue = pSetting->data;
    pSetting->data = 0;

    TP_THIS_FUNCTION(TQueueUpdate, void, Actor, bool);
    POINTER_SKYRIMSE(TQueueUpdate, QueueUpdate, 40255);

    TiltedPhoques::ThisCall(QueueUpdate, this, true);

    pSetting->data = originalValue;
}

GamePtr<Actor> Actor::Create(TESNPC* apBaseForm) noexcept
{
    auto pActor = New();
    // Prevent saving
    pActor->SetSkipSaveFlag(true);
    pActor->GetExtension()->SetRemote(true);

    const auto pPlayer = static_cast<Actor*>(GetById(0x14));
    auto pCell = pPlayer->parentCell;
    const auto pWorldSpace = pPlayer->GetWorldSpace();

    pActor->SetLevelMod(4);
    pActor->MarkChanged(0x40000000);
    pActor->SetParentCell(pCell);
    pActor->SetObjectReference(apBaseForm);

    auto position = pPlayer->position;
    auto rotation = pPlayer->rotation;

    if (pCell && !(pCell->cellFlags & 1))
        pCell = nullptr;

    ModManager::Get()->Spawn(position, rotation, pCell, pWorldSpace, pActor);

    pActor->ForcePosition(position);

    pActor->GetMagicCaster(MagicSystem::CastingSource::LEFT_HAND);
    pActor->GetMagicCaster(MagicSystem::CastingSource::RIGHT_HAND);
    pActor->GetMagicCaster(MagicSystem::CastingSource::OTHER);

    pActor->flags &= 0xFFDFFFFF;

    return pActor;
}

GamePtr<Actor> Actor::Spawn(uint32_t aBaseFormId) noexcept
{
    TESNPC* pNpc = Cast<TESNPC>(TESForm::GetById(aBaseFormId));
    return Actor::Create(pNpc);
}

void Actor::SetLevelMod(uint32_t aLevel) noexcept
{
    TP_THIS_FUNCTION(TActorSetLevelMod, void, ExtraDataList, uint32_t);
    POINTER_SKYRIMSE(TActorSetLevelMod, realSetLevelMod, 11806);

    const auto pExtraDataList = &extraData;

    TiltedPhoques::ThisCall(realSetLevelMod, pExtraDataList, aLevel);
}

ActorExtension* Actor::GetExtension() noexcept
{
    if (AsExActor())
    {
        return static_cast<ActorExtension*>(AsExActor());
    }

    if (AsExPlayerCharacter())
    {
        return static_cast<ActorExtension*>(AsExPlayerCharacter());
    }

    return nullptr;
}

ExActor* Actor::AsExActor() noexcept
{
    if (formType == Type && this != PlayerCharacter::Get())
        return static_cast<ExActor*>(this);

    return nullptr;
}

ExPlayerCharacter* Actor::AsExPlayerCharacter() noexcept
{
    if (this == PlayerCharacter::Get())
        return static_cast<ExPlayerCharacter*>(this);

    return nullptr;
}

extern thread_local bool g_forceAnimation;

void Actor::SetWeaponDrawnEx(bool aDraw) noexcept
{
    spdlog::debug("Setting weapon drawn: {:X}:{}, current state: {}", formID, aDraw, actorState.IsWeaponDrawn());

    if (actorState.IsWeaponDrawn() == aDraw)
    {
        actorState.SetWeaponDrawn(!aDraw);

        spdlog::debug("Setting weapon drawn after update: {:X}:{}, current state: {}", formID, aDraw, actorState.IsWeaponDrawn());
    }

    g_forceAnimation = true;
    SetWeaponDrawn(aDraw);
    g_forceAnimation = false;
}
// In the copy of somebody another game runs, this game's mind wants to draw or to put away as well, often the other way round than
// their owner's. It isn't allowed the animation (HookPerformAction), and the game then writes down "wants to put it away" (4) or
// "wants to draw it" (1) although nothing moved. The weapon was out, counted as away, was drawn once more, which can't be done twice,
// and hung in 1: every tenth soldier in the battle for Windhelm did that for minutes (18:26 to 18:46, 27/12). Only we may do it.
TP_THIS_FUNCTION(TDrawWeapon, void, Actor, bool aDraw);
static TDrawWeapon* RealDrawWeapon = nullptr;

void TP_MAKE_THISCALL(HookDrawWeapon, Actor, bool aDraw)
{
    const ActorExtension* pExtension = apThis->GetExtension();
    if (pExtension && pExtension->IsRemote() && !g_forceAnimation)
        return;
    if (!aDraw && DragonbornService::HoldsSword(apThis))
        return;
    TiltedPhoques::ThisCall(RealDrawWeapon, apThis, aDraw);
}

static TiltedPhoques::Initializer s_drawWeaponHook(
    []()
    {
        POINTER_SKYRIMSE(TDrawWeapon, s_drawWeapon, 37279); // everybody but the player
        RealDrawWeapon = s_drawWeapon.Get();
        TP_HOOK(&RealDrawWeapon, HookDrawWeapon);
    });

static thread_local bool s_execInitPackage = false;

void Actor::SetPackage(TESPackage* apPackage) noexcept
{
    s_execInitPackage = true;
    PutCreatedPackage(apPackage);
    s_execInitPackage = false;
}

void Actor::SetPlayerRespawnMode(bool aSet) noexcept
{
    SetEssentialEx(aSet);
    // Makes the player go in an unrecoverable bleedout state
    SetNoBleedoutRecovery(aSet);

    if (formID != 0x14)
    {
        auto pPlayerFaction = Cast<TESFaction>(TESForm::GetById(0xDB1));
        SetFactionRank(pPlayerFaction, 1);
    }
}

void Actor::SetEssentialEx(bool aSet) noexcept
{
    SetEssential(aSet);
    TESNPC* pBase = Cast<TESNPC>(baseForm);
    if (pBase)
        pBase->actorData.SetEssential(aSet);
}

void Actor::SetNoBleedoutRecovery(bool aSet) noexcept
{
    TP_THIS_FUNCTION(TSetNoBleedoutRecovery, void, Actor, bool);
    POINTER_SKYRIMSE(TSetNoBleedoutRecovery, s_setNoBleedoutRecovery, 38533);
    TiltedPhoques::ThisCall(s_setNoBleedoutRecovery, this, aSet);
}

void Actor::DispelAllSpells(bool aNow) noexcept
{
    magicTarget.DispelAllSpells(aNow);
}

bool Actor::IsInCombat() const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsInCombat);
    return s_pIsInCombat(this);
}

Actor* Actor::GetCombatTarget() const noexcept
{
    PAPYRUS_FUNCTION(Actor*, Actor, GetCombatTarget);
    return s_pGetCombatTarget(this);
}

// TODO: this is a really hacky solution.
// The internal targeting system should be disabled instead.
void Actor::StartCombatEx(Actor* apTarget) noexcept
{
    if (GetCombatTarget() != apTarget)
    {
        StopCombat();
        StartCombat(apTarget);
    }
}

void Actor::SetCombatTargetEx(Actor* apTarget) noexcept
{
    if (pCombatController)
        pCombatController->SetTarget(apTarget);
}

void Actor::StartCombat(Actor* apTarget) noexcept
{
    PAPYRUS_FUNCTION(void, Actor, StartCombat, Actor*);
    s_pStartCombat(this, apTarget);
}

void Actor::StopCombat() noexcept
{
    PAPYRUS_FUNCTION(void, Actor, StopCombat);
    s_pStopCombat(this);
}

bool Actor::RemoveSpell(MagicItem* apSpell) noexcept
{
    if (!apSpell)
    {
        spdlog::error(__FUNCTION__ ": apSpell is null");
        return false;
    }
    // spdlog::info(__FUNCTION__ ": removing: {} from actor: {}", apSpell->formID, formID);
    return TiltedPhoques::ThisCall(RealRemoveSpell, this, apSpell);
}

bool Actor::HasPerk(uint32_t aPerkFormId) const noexcept
{
    return GetPerkRank(aPerkFormId) != 0;
}

uint8_t Actor::GetPerkRank(uint32_t aPerkFormId) const noexcept
{
    BGSPerk* pPerk = Cast<BGSPerk>(TESForm::GetById(aPerkFormId));
    if (!pPerk)
        return 0;

    TP_THIS_FUNCTION(TGetPerkRank, uint8_t, const Actor, BGSPerk*);
    POINTER_SKYRIMSE(TGetPerkRank, getPerkRank, 37698);

    return TiltedPhoques::ThisCall(getPerkRank, this, pPerk);
}

bool TP_MAKE_THISCALL(HookRemoveSpell, Actor, MagicItem* apSpell)
{
    bool result = TiltedPhoques::ThisCall(RealRemoveSpell, apThis, apSpell);
    if (apThis->GetExtension()->IsLocalPlayer() && result)
    {
        //spdlog::info(__FUNCTION__ ": spell: {}, ID: {} from local player", apSpell->GetName() , apSpell->formID);
       RemoveSpellEvent removalEvent;

        removalEvent.TargetId = apThis->formID;
        removalEvent.SpellId = apSpell->formID;
        World::Get().GetRunner().Trigger(removalEvent);
    }

    return result;
}

Actor* TP_MAKE_THISCALL(HookCharacterConstructor, Actor)
{
    TP_EMPTY_HOOK_PLACEHOLDER;

    TiltedPhoques::ThisCall(RealCharacterConstructor, apThis);

    return apThis;
}

Actor* TP_MAKE_THISCALL(HookCharacterConstructor2, Actor, uint8_t aUnk)
{
    TP_EMPTY_HOOK_PLACEHOLDER;

    TiltedPhoques::ThisCall(RealCharacterConstructor2, apThis, aUnk);

    return apThis;
}

Actor* TP_MAKE_THISCALL(HookCharacterDestructor, Actor)
{
    TP_EMPTY_HOOK_PLACEHOLDER;

    auto pExtension = apThis->GetExtension();

    if (pExtension)
    {
        pExtension->~ActorExtension();
    }

    TiltedPhoques::ThisCall(RealCharacterDestructor, apThis);

    return apThis;
}

GamePtr<Actor> Actor::New() noexcept
{
    auto* const pActor = Memory::Allocate<Actor>();

    TiltedPhoques::ThisCall(RealCharacterConstructor, pActor);

    return {pActor};
}

void Actor::InterruptCast(bool abRefund) noexcept
{
    TP_THIS_FUNCTION(TInterruptCast, void, Actor, bool abRefund);

    POINTER_SKYRIMSE(TInterruptCast, s_interruptCast, 38757);

    TiltedPhoques::ThisCall(s_interruptCast, this, abRefund);
}

TESForm* Actor::GetEquippedWeapon(uint32_t aSlotId) const noexcept
{
    if (currentProcess && currentProcess->middleProcess)
    {
        auto pMiddleProcess = currentProcess->middleProcess;

        if (aSlotId == 0 && pMiddleProcess->leftEquippedObject)
            return pMiddleProcess->leftEquippedObject->pObject;

        else if (aSlotId == 1 && pMiddleProcess->rightEquippedObject)
            return pMiddleProcess->rightEquippedObject->pObject;
    }

    return nullptr;
}

TESForm* Actor::GetEquippedAmmo() const noexcept
{
    if (currentProcess && currentProcess->middleProcess && currentProcess->middleProcess->ammoEquippedObject)
    {
        // TODO: rtti cast to check if is ammo object? or actually, just call AIProcess::GetCurrentAmmo()
        return currentProcess->middleProcess->ammoEquippedObject->pObject;
    }

    return nullptr;
}

// Get owner of a summon or raised corpse
Actor* Actor::GetCommandingActor() const noexcept
{
    if (currentProcess && currentProcess->middleProcess && currentProcess->middleProcess->commandingActor)
    {
        auto handle = currentProcess->middleProcess->commandingActor.handle;
        auto* pOwner = Cast<Actor>(TESObjectREFR::GetByHandle(handle.iBits));
        return pOwner;
    }

    return nullptr;
}

// Get owner of a summon or raised corpse
void Actor::SetCommandingActor(BSPointerHandle<TESObjectREFR> aCommandingActor) noexcept
{
    if (currentProcess && currentProcess->middleProcess)
    {
        currentProcess->middleProcess->commandingActor = aCommandingActor;
        flags2 |= ActorFlags::IS_COMMANDED_ACTOR;
    }
}

bool Actor::IsPlayerSummon() const noexcept
{
    const Actor* pCommandingActor = GetCommandingActor();
    return pCommandingActor && pCommandingActor->formID == 0x14;
}

TESForm* Actor::GetCurrentLocation()
{
    // we use the safe function which also
    // checks the form type
    return FUNC_GetActorLocation(this);
}

Factions Actor::GetFactions() const noexcept
{
    Factions result;

    auto& modSystem = World::Get().GetModSystem();

    auto* pNpc = Cast<TESNPC>(baseForm);
    if (pNpc)
    {
        auto& factions = pNpc->actorData.factions;

        for (auto i = 0u; i < factions.length; ++i)
        {
            Faction faction;

            modSystem.GetServerModId(factions[i].faction->formID, faction.Id);
            faction.Rank = factions[i].rank;

            result.NpcFactions.push_back(faction);
        }
    }

    auto* pChanges = Cast<ExtraFactionChanges>(extraData.GetByType(ExtraDataType::Faction));
    if (pChanges)
    {
        for (auto i = 0u; i < pChanges->entries.length; ++i)
        {
            Faction faction;

            modSystem.GetServerModId(pChanges->entries[i].faction->formID, faction.Id);
            faction.Rank = pChanges->entries[i].rank;

            result.ExtraFactions.push_back(faction);
        }
    }

    return result;
}

ActorValues Actor::GetEssentialActorValues() const noexcept
{
    ActorValues actorValues;

    int essentialValues[] = {ActorValueInfo::kHealth, ActorValueInfo::kStamina, ActorValueInfo::kMagicka};
    for (auto i : essentialValues)
    {
        float value = actorValueOwner.GetValue(i);
        actorValues.ActorValuesList.insert({i, value});
        float maxValue = actorValueOwner.GetPermanentValue(i);
        actorValues.ActorMaxValuesList.insert({i, maxValue});
    }

    return actorValues;
}

float Actor::GetActorValue(uint32_t aId) const noexcept
{
    return actorValueOwner.GetValue(aId);
}

float Actor::GetActorPermanentValue(uint32_t aId) const noexcept
{
    return actorValueOwner.GetPermanentValue(aId);
}

void Actor::SetActorValue(uint32_t aId, float aValue) noexcept
{
    actorValueOwner.SetValue(aId, aValue);
}

void Actor::ForceActorValue(ActorValueOwner::ForceMode aMode, uint32_t aId, float aValue) noexcept
{
    float initialValue = aMode == ActorValueOwner::ForceMode::PERMANENT 
                         ? GetActorPermanentValue(aId)
                         : GetActorValue(aId);

    if (aValue == initialValue)
        return;

    // Less health at most takes the same off what is left, and whoever is badly hurt falls dead: a 286 of 3000 who may only have 600.
    // They keep what they have, up to the new most.
    if (aMode == ActorValueOwner::ForceMode::PERMANENT && aId == ActorValueInfo::kHealth && aValue > 0.f && aValue < initialValue && !IsDead())
    {
        const float cNow = GetActorValue(aId), cAfter = cNow - (initialValue - aValue), cKeeps = std::min(cNow, aValue);
        if (cNow > 0.f && cAfter < cKeeps)
            actorValueOwner.ForceCurrent(ActorValueOwner::ForceMode::DAMAGE, aId, cKeeps - cAfter);
    }

    actorValueOwner.ForceCurrent(aMode, aId, aValue - initialValue);
}

Inventory Actor::GetActorInventory() const noexcept
{
    Inventory inventory = GetInventory();

    inventory.CurrentMagicEquipment = GetMagicEquipment();

    return inventory;
}

MagicEquipment Actor::GetMagicEquipment() const noexcept
{
    MagicEquipment equipment;

    auto& modSystem = World::Get().GetModSystem();

    uint32_t mainId = magicItems[0] ? magicItems[0]->formID : 0;
    modSystem.GetServerModId(mainId, equipment.LeftHandSpell);

    uint32_t secondaryId = magicItems[1] ? magicItems[1]->formID : 0;
    modSystem.GetServerModId(secondaryId, equipment.RightHandSpell);

    uint32_t shoutId = equippedShout ? equippedShout->formID : 0;
    modSystem.GetServerModId(shoutId, equipment.Shout);

    return equipment;
}

Inventory Actor::GetEquipment() const noexcept
{
    Inventory inventory = GetInventory();
    inventory.RemoveByFilter([](const auto& entry) { return !entry.IsWorn(); });
    inventory.CurrentMagicEquipment = GetMagicEquipment();
    return inventory;
}

int32_t Actor::GetGoldAmount() const noexcept
{
    TP_THIS_FUNCTION(TGetGoldAmount, int32_t, const Actor);
    POINTER_SKYRIMSE(TGetGoldAmount, s_getGoldAmount, 37527);
    return TiltedPhoques::ThisCall(s_getGoldAmount, this);
}

void Actor::SetActorInventory(const Inventory& acInventory) noexcept
{
    spdlog::info("Setting inventory for actor {:X}", formID);

    // The UnEquipAll() that used to be here is redundant,
    // as RemoveAllItems() unequips every item if needed.
    // Placing this UnEquipAll() here seems to trigger a Skyrim bug/race.

    Inventory currentInventory = GetActorInventory();

    if (!this->GetExtension()->IsPlayer() && currentInventory.ContainsQuestItems())
        SetInventoryRetainingQuestItems(currentInventory, acInventory);
    else
        SetInventory(acInventory);

    MarkOutfit();
    SetMagicEquipment(acInventory.CurrentMagicEquipment);
}

namespace
{
// A piece of a loot list the way the game reads it (14751): the list's pointer points at the first one
struct LootPiece
{
    TESForm* pForm;
    uint16_t Count;
    uint16_t Level;
    uint32_t Pad;
    void* pExtra;
};
static_assert(sizeof(LootPiece) == 0x18);

// Whatever can come out of a form: itself, or everything in the loot list, and in the lists in there
void CollectPieces(const TESForm* apForm, std::set<const TESForm*>& aSeen, std::set<const TESForm*>& aPieces) noexcept
{
    if (!apForm || !aSeen.insert(apForm).second)
        return;
    if (apForm->formType != FormType::LeveledItem)
    {
        aPieces.insert(apForm);
        return;
    }
    const auto* pList = reinterpret_cast<const TESLeveledList*>(reinterpret_cast<const uint8_t*>(apForm) + 0x30);
    const auto* pPieces = reinterpret_cast<const LootPiece*>(pList->content);
    for (uint32_t i = 0; pPieces && i < pList->count; ++i)
        CollectPieces(pPieces[i].pForm, aSeen, aPieces);
}

std::set<const TESForm*> GetPieces(const BGSOutfit* apOutfit) noexcept
{
    std::set<const TESForm*> seen, pieces;
    for (uint32_t i = 0; apOutfit && apOutfit->outfitItems.data && i < apOutfit->outfitItems.length; ++i)
        CollectPieces(apOutfit->outfitItems.data[i], seen, pieces);
    return pieces;
}
} // namespace

// The game puts a mark on every piece of the uniform it hands out. When somebody loads and nothing they have is marked, they get a
// whole new uniform (418622, 19691, 16155). Our belongings from the server came without the mark, so guards got one more uniform
// each time, that went to the server as well, and after some days they carried six (28 guards in the world of 27/12). Which one of
// the six was on was another one in every game.
void Actor::MarkOutfit() noexcept
{
    const TESNPC* pNpc = Cast<TESNPC>(baseForm);
    if (!pNpc || GetExtension()->IsPlayer() || IsDead())
        return;

    ScopedInventoryOverride inventoryOverride;
    ScopedEquipOverride equipOverride;
    for (const BGSOutfit* pOutfit : {pNpc->defaultOutfit, pNpc->sleepOutfit})
    {
        if (!pOutfit)
            continue;
        const std::set<const TESForm*> cPieces = GetPieces(pOutfit);

        struct Found
        {
            TESForm* pForm;
            ExtraDataList* pList; // none: only plain ones
            bool IsWorn;
        };
        Vector<Found> found;
        uint32_t slots = 0;
        const auto* pChanges = GetContainerChanges();
        if (!pChanges || !pChanges->entries)
            return;
        for (auto* pEntry : *pChanges->entries)
        {
            if (!pEntry || !pEntry->form || !cPieces.count(pEntry->form))
                continue;
            const auto* pArmor = Cast<TESObjectARMO>(pEntry->form);
            Found piece{pEntry->form, nullptr, false};
            int32_t lists = 0;
            bool isMarked = false;
            if (pEntry->dataList)
            {
                for (ExtraDataList* pList : *pEntry->dataList)
                {
                    if (!pList)
                        continue;
                    ++lists;
                    if (const auto* pMark = static_cast<const ExtraOutfitItem*>(pList->GetByType(ExtraDataType::OutfitItem)))
                    {
                        isMarked |= pMark->outfitId == pOutfit->formID;
                        continue;
                    }
                    const bool cIsWorn = pList->Contains(ExtraDataType::Worn) || pList->Contains(ExtraDataType::WornLeft);
                    if (!piece.pList || (cIsWorn && !piece.IsWorn))
                    {
                        piece.pList = pList;
                        piece.IsWorn = cIsWorn;
                    }
                }
            }
            if (isMarked)
                slots |= pArmor ? pArmor->slotType : 0;
            else if (piece.pList || pEntry->count > lists)
                found.push_back(piece);
        }

        // What's on counts first, then one for every part of the body that has none yet
        std::stable_partition(found.begin(), found.end(), [](const Found& acPiece) { return acPiece.IsWorn; });
        for (const Found& cPiece : found)
        {
            if (const auto* pArmor = Cast<TESObjectARMO>(cPiece.pForm))
            {
                if (pArmor->slotType & slots)
                    continue;
                slots |= pArmor->slotType;
            }
            if (cPiece.pList)
            {
                cPiece.pList->SetOutfit(pOutfit);
                continue;
            }
            // One of the plain ones gets its own data, that takes a new piece
            auto* pObject = Cast<TESBoundObject>(cPiece.pForm);
            if (!pObject)
                continue;
            ExtraDataList* pList = ExtraDataList::New();
            pList->SetOutfit(pOutfit);
            RemoveItem(pObject, 1, ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            AddObjectToContainer(pObject, pList, 1, nullptr);
        }
    }
}

// Whole uniforms a nobody (guard, soldier, bandit) got more than once, see MarkOutfit. Only pieces of their own outfit, what a player
// may have left stays (Inventory::TakeOutSpares). People with a name keep everything.
uint32_t Actor::TakeOutSpares(Inventory& aInventory) noexcept
{
    constexpr uint32_t kUnique = 1 << 5;
    const TESNPC* pNpc = Cast<TESNPC>(baseForm);
    if (!pNpc || GetExtension()->IsPlayer() || IsDead() || pNpc->actorData.actorBaseFlags & kUnique)
        return 0;

    const ModSystem& modSystem = World::Get().GetModSystem();
    uint32_t taken = 0;
    for (const BGSOutfit* pOutfit : {pNpc->defaultOutfit, pNpc->sleepOutfit})
    {
        TiltedPhoques::Map<GameId, uint32_t> slots;
        for (const TESForm* pPiece : GetPieces(pOutfit))
        {
            GameId id{};
            const auto* pArmor = Cast<TESObjectARMO>(pPiece);
            if (pArmor && pArmor->slotType && modSystem.GetServerModId(pPiece->formID, id))
                slots[id] = pArmor->slotType;
        }
        taken += aInventory.TakeOutSpares(slots);
    }
    if (taken > 0)
        spdlog::info("Actor {:X} had {} pieces of its uniform too many, the game gave them out more than once", formID, taken);
    return taken;
}

// Setting everything anew takes the clothes off and puts them on again and the weapon away, in the middle of a fight because of one
// arrow. Here only the pieces that are too many or missing move, and only what isn't on, or shouldn't be, changes.
void Actor::CorrectInventory(const Inventory& acWanted) noexcept
{
    using Id = std::pair<uint32_t, uint32_t>;
    const auto cId = [](const Inventory::Entry& acEntry) { return Id{acEntry.BaseId.ModId, acEntry.BaseId.BaseId}; };
    // Home-made ones have another number in every game
    const auto cCounts = [](const Inventory::Entry& acEntry) { return acEntry.Count > 0 && !acEntry.IsQuestItem && acEntry.BaseId.ModId != std::numeric_limits<uint32_t>::max(); };
    // Plain ones are moved first, what's on last
    const auto cKind = [](const Inventory::Entry& acEntry) { return acEntry.IsWorn() ? 2 : acEntry.ContainsExtraData() ? 1 : 0; };

    const ModSystem& modSystem = World::Get().GetModSystem();
    const auto cObject = [&](const Id& acId) { return Cast<TESBoundObject>(TESForm::GetById(modSystem.GetGameId(GameId(acId.first, acId.second)))); };
    auto* pEquipManager = EquipManager::Get();
    const auto& objects = DefaultObjectManager::Get();
    ScopedInventoryOverride inventoryOverride;
    ScopedEquipOverride equipOverride;

    // By item and hand (true: the left one), how many
    const auto cWorn = [&](const Inventory& acInventory)
    {
        std::map<std::pair<Id, bool>, int32_t> worn;
        for (const auto& entry : acInventory.Entries)
        {
            if (!cCounts(entry))
                continue;
            if (entry.ExtraWorn)
                worn[{cId(entry), false}] = entry.Count;
            if (entry.ExtraWornLeft)
                worn[{cId(entry), true}] = entry.Count;
        }
        return worn;
    };
    const auto cWanted = cWorn(acWanted);
    const bool cIsAlive = !IsDead();
    if (cIsAlive)
    {
        for (const auto& [piece, count] : cWorn(GetInventory()))
        {
            if (TESBoundObject* pObject = cWanted.count(piece) ? nullptr : cObject(piece.first))
                pEquipManager->UnEquip(this, pObject, nullptr, count, piece.second ? objects.leftEquipSlot : objects.rightEquipSlot, false, true, false, false, nullptr);
        }
    }

    const Inventory cHere = GetInventory();
    std::map<Id, int32_t> missing; // below zero: too many
    for (const auto& entry : acWanted.Entries)
    {
        if (cCounts(entry))
            missing[cId(entry)] += entry.Count;
    }
    for (const auto& entry : cHere.Entries)
    {
        if (cCounts(entry))
            missing[cId(entry)] -= entry.Count;
    }
    for (const int kind : {0, 1, 2})
    {
        for (const auto& entry : cHere.Entries)
        {
            if (!cCounts(entry) || cKind(entry) != kind)
                continue;
            int32_t& left = missing[cId(entry)];
            TESBoundObject* pObject = left < 0 ? cObject(cId(entry)) : nullptr;
            if (!pObject)
                continue;
            int32_t gone = std::min(-left, entry.Count);
            left += gone;
            if (kind == 0 || pObject->formType == FormType::Ammo)
            {
                RemoveItem(pObject, gone, ITEM_REMOVE_REASON::kRemove, kind == 0 ? nullptr : FindExtraData(pObject, entry), nullptr);
                continue;
            }
            // Each has its own data
            for (; gone > 0; --gone)
            {
                ExtraDataList* pList = FindExtraData(pObject, entry);
                if (!pList)
                    break;
                RemoveItem(pObject, 1, ITEM_REMOVE_REASON::kRemove, pList, nullptr);
            }
        }
        for (const auto& entry : acWanted.Entries)
        {
            if (!cCounts(entry) || cKind(entry) != kind)
                continue;
            int32_t& left = missing[cId(entry)];
            if (left <= 0)
                continue;
            Inventory::Entry given = entry;
            given.Count = std::min(left, entry.Count);
            given.ExtraWorn = given.ExtraWornLeft = false;
            left -= given.Count;
            AddOrRemoveItem(given, true);
        }
    }

    if (cIsAlive)
    {
        const auto cOn = cWorn(GetInventory());
        for (const auto& [piece, count] : cWanted)
        {
            if (TESBoundObject* pObject = cOn.count(piece) ? nullptr : cObject(piece.first))
                pEquipManager->Equip(this, pObject, nullptr, count, piece.second ? objects.leftEquipSlot : objects.rightEquipSlot, false, true, false, false);
        }
    }
    DropStaleHands();
    MarkOutfit();
    if (cIsAlive && GetMagicEquipment() != acWanted.CurrentMagicEquipment)
        SetMagicEquipment(acWanted.CurrentMagicEquipment);
}
void Actor::SetMagicEquipment(const MagicEquipment& acEquipment) noexcept
{
    auto* pEquipManager = EquipManager::Get();
    auto& modSystem = World::Get().GetModSystem();

    if (acEquipment.LeftHandSpell)
    {
        uint32_t mainHandWeaponId = modSystem.GetGameId(acEquipment.LeftHandSpell);
        spdlog::debug("Setting left hand spell: {:X}", mainHandWeaponId);
        pEquipManager->EquipSpell(this, TESForm::GetById(mainHandWeaponId), 0);
    }

    if (acEquipment.RightHandSpell)
    {
        uint32_t secondaryHandWeaponId = modSystem.GetGameId(acEquipment.RightHandSpell);
        spdlog::debug("Setting right hand spell: {:X}", secondaryHandWeaponId);
        pEquipManager->EquipSpell(this, TESForm::GetById(secondaryHandWeaponId), 1);
    }

    if (acEquipment.Shout)
    {
        uint32_t shoutId = modSystem.GetGameId(acEquipment.Shout);
        spdlog::debug("Setting shout: {:X}", shoutId);
        pEquipManager->EquipShout(this, TESForm::GetById(shoutId));
    }
}

void Actor::SetActorValues(const ActorValues& acActorValues) noexcept
{
    // No health at all means the other game read them before they were made. Putting that on someone kills them, here only.
    const auto cMaxHealth = acActorValues.ActorMaxValuesList.find(ActorValueInfo::kHealth);
    const bool cSkipHealth = cMaxHealth != acActorValues.ActorMaxValuesList.end() && cMaxHealth->second <= 0.f;

    for (auto& value : acActorValues.ActorMaxValuesList)
    {
        if (!cSkipHealth || value.first != ActorValueInfo::kHealth)
            ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, value.first, value.second);
    }

    for (auto& value : acActorValues.ActorValuesList)
    {
        if (!cSkipHealth || value.first != ActorValueInfo::kHealth)
            ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, value.first, value.second);
    }
}

void Actor::SetFactions(const Factions& acFactions) noexcept
{
    RemoveFromAllFactions();

    auto& modSystem = World::Get().GetModSystem();

    for (auto& entry : acFactions.NpcFactions)
    {
        auto pForm = GetById(modSystem.GetGameId(entry.Id));
        auto pFaction = Cast<TESFaction>(pForm);
        if (pFaction)
        {
            SetFactionRank(pFaction, entry.Rank);
        }
    }

    for (auto& entry : acFactions.ExtraFactions)
    {
        auto pForm = GetById(modSystem.GetGameId(entry.Id));
        auto pFaction = Cast<TESFaction>(pForm);
        if (pFaction)
        {
            SetFactionRank(pFaction, entry.Rank);
        }
    }
}

void Actor::SetFactionRank(const TESFaction* apFaction, int8_t aRank) noexcept
{
    TP_THIS_FUNCTION(TSetFactionRankInternal, void, Actor, const TESFaction*, int8_t);

    POINTER_SKYRIMSE(TSetFactionRankInternal, s_setFactionRankInternal, 37677);

    TiltedPhoques::ThisCall(s_setFactionRankInternal, this, apFaction, aRank);
}

void Actor::SetPlayerTeammate(bool aSet) noexcept
{
    TP_THIS_FUNCTION(TSetPlayerTeammate, void, Actor, bool aSet, bool abCanDoFavor);
    POINTER_SKYRIMSE(TSetPlayerTeammate, setPlayerTeammate, 37717);
    return TiltedPhoques::ThisCall(setPlayerTeammate, this, aSet, true);
}

// What an actor holds is written down in their process too, with pointers to the item's extra data in the inventory. After
// their inventory got set again such a pointer can be left to data that is gone, and the game reads it at its next look at
// the weapon's enchantment: three crashes at login in one night (25/12, 0x17E8A8 below 0x6D9D50).
void Actor::DropStaleHands() noexcept
{
    MiddleProcess* pProcess = currentProcess ? currentProcess->middleProcess : nullptr;
    if (!pProcess)
        return;
    for (InventoryEntry* pHeld : {pProcess->leftEquippedObject, pProcess->rightEquippedObject, pProcess->ammoEquippedObject})
    {
        if (!pHeld || !pHeld->pObject || !pHeld->pExtraLists || !pHeld->pExtraLists->entry.data)
            continue;
        const auto* pChanges = GetContainerChanges();
        if (!pChanges || !pChanges->entries)
            return;
        ExtraDataList* pWorn = nullptr;
        for (auto* pNode = &pHeld->pExtraLists->entry; pNode; pNode = pNode->next)
        {
            if (!pNode->data)
                continue;
            bool there = false;
            for (auto* pEntry : *pChanges->entries)
            {
                if (!pEntry || pEntry->form != pHeld->pObject || !pEntry->dataList)
                    continue;
                for (ExtraDataList* pList : *pEntry->dataList)
                {
                    there |= pList == pNode->data;
                    const auto cWorn = pHeld == pProcess->leftEquippedObject ? ExtraDataType::WornLeft : ExtraDataType::Worn;
                    if (pList && pList->Contains(cWorn))
                        pWorn = pList;
                }
            }
            if (there)
                continue;
            spdlog::warn("Actor {:X} holds {:X} with extra data that is gone, {}", formID, pHeld->pObject->formID, pWorn ? "taking the worn one's" : "without it now");
            pNode->data = pWorn;
        }
    }
}

void Actor::UnEquipAll() noexcept
{
    EquipManager::Get()->UnequipAll(this);

    // Taken from skyrim's code shouts can be two form types apparently
    if (equippedShout && ((int)equippedShout->formType - 41) <= 1)
    {
        EquipManager::Get()->UnEquipShout(this, equippedShout);
        equippedShout = nullptr;
    }
}

void Actor::RemoveFromAllFactions() noexcept
{
    PAPYRUS_FUNCTION(void, Actor, RemoveFromAllFactions);

    s_pRemoveFromAllFactions(this);
}

TP_THIS_FUNCTION(TInitiateMountPackage, bool, Actor, Actor* apMount);
static TInitiateMountPackage* RealInitiateMountPackage = nullptr;

bool Actor::InitiateMountPackage(Actor* apMount) noexcept
{
    return TiltedPhoques::ThisCall(RealInitiateMountPackage, this, apMount);
}

void Actor::GenerateMagicCasters() noexcept
{
    using CS = MagicSystem::CastingSource;

    for (int i = 0; i < 4; i++)
    {
        if (casters[i] == nullptr)
            casters[i] = Cast<ActorMagicCaster>(GetMagicCaster(static_cast<CS>(i)));
    }
}

bool Actor::IsDead() const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsDead);

    return s_pIsDead(this);
}

// Everybody with a body like a player's has the keyword ActorTypeNPC: animals, trolls, giants, draugr and the like don't
bool Actor::IsBeast() const noexcept
{
    TESForm* pPerson = TESForm::GetById(0x13794);
    static PapyrusFunction<bool, TESForm, TESForm*> s_hasKeyword(World::Get().ctx().at<PapyrusService>().Get("Form", "HasKeyword"));
    return pPerson && !s_hasKeyword(static_cast<const TESForm*>(this), pPerson);
}
bool Actor::IsDragon() const noexcept
{
    const ActorExtension* pExtension = const_cast<Actor*>(this)->GetExtension();
    return BehaviorVar::IsDragon(pExtension->GraphDescriptorHash);
}

// KillImpl asks the base form and the quest roles once more who is essential or protected, right before it looks at that
TP_THIS_FUNCTION(TRefreshSafety, void, Actor);
static TRefreshSafety* RealRefreshSafety = nullptr;
static Actor* s_pBeingKilled = nullptr;

void TP_MAKE_THISCALL(HookRefreshSafety, Actor)
{
    TiltedPhoques::ThisCall(RealRefreshSafety, apThis);
    if (apThis == s_pBeingKilled)
        apThis->flags2 &= ~static_cast<uint32_t>(Actor::IS_PROTECTED);
}

static TiltedPhoques::Initializer s_refreshSafetyHook(
    []()
    {
        POINTER_SKYRIMSE(TRefreshSafety, s_refreshSafety, 37227);
        RealRefreshSafety = s_refreshSafety.Get();
        TP_HOOK(&RealRefreshSafety, HookRefreshSafety);
    });

void SharedDeath::DropDeferredKill(Actor* apActor) noexcept
{
    constexpr size_t kCounterAt = 0x2F8; // the same place KillImpl looks at (id 38619)
    if (!apActor->currentProcess || !apActor->currentProcess->middleProcess)
        return;
    auto& counter = *reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(apActor->currentProcess->middleProcess) + kCounterAt);
    if (counter)
        spdlog::warn("{:X} wasn't allowed to die yet ({})", apActor->formID, counter);
    counter = 0;
}

void SharedDeath::LayDown(Actor* apActor) noexcept
{
    TP_THIS_FUNCTION(TSetLifeState, void, Actor, uint32_t);
    POINTER_SKYRIMSE(TSetLifeState, s_setLifeState, 37612);
    constexpr uint32_t kDead = 2;

    if (apActor->GetExtension()->IsPlayer() || apActor->IsEssential())
        return;
    TiltedPhoques::ThisCall(s_setLifeState, apActor, kDead);
    if (apActor->currentProcess && apActor->GetNiNode())
        apActor->currentProcess->KnockExplosion(apActor, &apActor->position, 0.f);
}

void Actor::Kill() noexcept
{
    // Never kill players
    ActorExtension* pExtension = GetExtension();
    if (pExtension->IsPlayer() || TrainingPartner::IsOne(this))
        return;

    // Only a player can kill somebody who is protected, and this names nobody. They went down and got up again, dead in one game and
    // alive in the other. Whoever a quest needs still only goes down.
    const uint32_t cProtected = IsEssential() ? 0 : flags2 & ActorFlags::IS_PROTECTED;
    if (!IsEssential())
    {
        flags2 &= ~static_cast<uint32_t>(ActorFlags::IS_PROTECTED);
        // Gone down before: the game counts that as dead here and would do nothing
        constexpr uint32_t kDown = 7;
        if ((actorState.flags1 & ActorState::kLifeState) >> 21 == kDown)
            actorState.flags1 &= ~ActorState::kLifeState;
    }

    // TODO: these args are kind of bogus of course
    Actor* const pBefore = std::exchange(s_pBeingKilled, this);
    KillImpl(nullptr, 100.f, true, true);
    s_pBeingKilled = pBefore;
    flags2 |= cProtected;

    // Papyrus kill will not go through if it is queued by a kill move
    /*
    PAPYRUS_FUNCTION(void, Actor, Kill, void*);
    s_pKill(this, NULL);
    */
}

void Actor::Reset() noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Reset, int, TESObjectREFR*);

    s_pReset(this, 0, nullptr);
}

void Actor::MoveHome() noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, MoveToMyEditorLocation);

    s_pMoveToMyEditorLocation(this);
}

bool Actor::PlayIdle(TESIdleForm* apIdle) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, PlayIdle, TESIdleForm*);
    return s_pPlayIdle(this, apIdle);
}

void Actor::GetUp(bool aResetInventory) noexcept
{
    SharedDeath::s_orders.erase(formID);
    Resurrect(aResetInventory, GetNiNode() != nullptr);
}

void Actor::Respawn() noexcept
{
    GetUp();
    Reset();
}

bool Actor::IsVampireLord() const noexcept
{
    return race && race->formID == 0x200283A;
}

extern thread_local bool g_forceAnimation;

void Actor::FixVampireLordModel() noexcept
{
    TESBoundObject* pLordArmor = Cast<TESBoundObject>(TESForm::GetById(0x2011a84));
    if (!pLordArmor)
        return;

    {
        ScopedInventoryOverride _;
        AddObjectToContainer(pLordArmor, nullptr, 1, nullptr);
    }

    EquipManager::Get()->Equip(this, pLordArmor, nullptr, 1, nullptr, false, true, false, false);

    g_forceAnimation = true;

    BSFixedString str("isLevitating");
    uint32_t isLevitating = GetAnimationVariableInt(&str);
    spdlog::critical("isLevitating {}", isLevitating);

    // By default, a loaded vampire lord is not levitating.
    if (isLevitating)
    {
        BSFixedString levitation("LevitationToggle");
        SendAnimationEvent(&levitation);
    }

    // TODO: weapon draw code does not seem to take care of this
    //BSFixedString weapEquip("WeapEquip");
    //SendAnimationEvent(&weapEquip);

    g_forceAnimation = false;
}

char TP_MAKE_THISCALL(HookSetPosition, Actor, NiPoint3& aPosition)
{
    const auto pExtension = apThis ? apThis->GetExtension() : nullptr;
    const auto bIsRemote = pExtension && pExtension->IsRemote();

    if (bIsRemote && !ScopedReferencesOverride::IsOverriden())
        return 1;

    // Don't interfere with non actor references, or the player, or if we are calling our self
    if (apThis->formType != Actor::Type || apThis == PlayerCharacter::Get() || ScopedReferencesOverride::IsOverriden())
        return TiltedPhoques::ThisCall(RealSetPosition, apThis, aPosition);

    ScopedReferencesOverride recursionGuard;

    // It just works TM
    apThis->SetPosition(aPosition, false);

    return 1;
}

TP_THIS_FUNCTION(TForceState, void, Actor, const NiPoint3&, float, float, TESObjectCELL*, TESWorldSpace*, bool);
static TForceState* RealForceState = nullptr;

void TP_MAKE_THISCALL(HookForceState, Actor, const NiPoint3& acPosition, float aX, float aZ, TESObjectCELL* apCell, TESWorldSpace* apWorldSpace, bool aUnkBool)
{
    /*const auto pNpc = Cast<TESNPC>(apThis->baseForm);
    if (pNpc)
    {
        spdlog::info("For TESNPC: {}, spawn at {} {} {}", pNpc->fullName.value, apPosition->m_x, apPosition->m_y,
                     apPosition->m_z);
    }*/

    // if (apThis != PlayerCharacter::Get())
    //     return;

    return TiltedPhoques::ThisCall(RealForceState, apThis, acPosition, aX, aZ, apCell, apWorldSpace, aUnkBool);
}

TP_THIS_FUNCTION(TSpawnActorInWorld, bool, Actor);
static TSpawnActorInWorld* RealSpawnActorInWorld = nullptr;

// TODO: this isn't SpawnActorInWorld, this is TESObjectREFR::UpdateReference3D()
bool TP_MAKE_THISCALL(HookSpawnActorInWorld, Actor)
{
    const auto* pNpc = Cast<TESNPC>(apThis->baseForm);
    if (pNpc)
    {
        spdlog::info("Spawn Actor: {:X}, and NPC {}{}{}", apThis->formID, pNpc->fullName.value, apThis->IsDeleted() ? " (deleted)" : "", apThis->IsDisabled() ? " (disabled)" : "");
    }

    return TiltedPhoques::ThisCall(RealSpawnActorInWorld, apThis);
}

TP_THIS_FUNCTION(TDamageActor, bool, Actor, float aDamage, Actor* apHitter, bool aKillMove);
static TDamageActor* RealDamageActor = nullptr;

// TODO: this is flawed, since it does not account for invulnerable actors
bool TP_MAKE_THISCALL(HookDamageActor, Actor, float aDamage, Actor* apHitter, bool aKillMove)
{
    if (DragonbornService::IsPeace(apHitter, apThis))
        return false;
    if (ExecutionService::Refuses(apThis, apHitter)) // who waits for the block
        return false;
    DragonbornService::OnBlow(apHitter, apThis);
    aDamage = DragonbornService::Weigh(apHitter, apThis, aDamage);
    if (apHitter)
        aDamage = BattleService::HoldBack(apHitter->formID, apThis->formID, aDamage, apThis->GetActorValue(ActorValueInfo::kHealth));
    if (apHitter)
        World::Get().GetRunner().Trigger(HitEvent(apHitter->formID, apThis->formID));

    float realDamage = GameplayFormulas::CalculateRealDamage(apThis, aDamage, aKillMove);

    float currentHealth = apThis->GetActorValue(ActorValueInfo::kHealth);
    if (realDamage > 0.f && currentHealth > 0.f && currentHealth - realDamage < 1.f && (BattleService::IsUndying(apThis->formID) || TrainingPartner::IsOne(apThis)))
    {
        const float cKept = std::max(currentHealth - 1.f, 0.f); // Sovngarde Waits
        aDamage *= cKept / realDamage;
        realDamage = cKept;
        aKillMove = false;
    }
    if (realDamage > 0.f && apHitter && apThis == PlayerCharacter::Get())
    {
        BattleService::WasAttacked(apHitter);
        if (World::Get().GetServerSettings().PvpEnabled && apHitter->GetExtension() && apHitter->GetExtension()->IsRemotePlayer())
            BattleService::HitByPlayer(apHitter, currentHealth > 0.f && currentHealth - realDamage <= 0.f);
    }
    if (realDamage > 0.f && currentHealth > 0.f)
    {
        if (const float cThrough = BattleService::LeaderHolds(apThis, currentHealth, realDamage); cThrough < realDamage)
        {
            aDamage *= cThrough / realDamage;
            realDamage = cThrough;
            aKillMove = false;
        }
    }
    if (realDamage > 0.f && currentHealth > 0.f && currentHealth - realDamage < 1.f && BattleService::OnlyGoesDown(apThis, apHitter))
    {
        const float cKept = std::max(currentHealth - 1.f, 0.f);
        aDamage *= cKept / realDamage;
        realDamage = cKept;
        aKillMove = false;
        BattleService::WentDown(apThis);
    }
    bool wouldKill = (currentHealth - realDamage) <= 0.f;

    const auto* pExHittee = apThis->GetExtension();
    if (pExHittee->IsLocalPlayer())
    {
        if (!World::Get().GetServerSettings().PvpEnabled)
        {
            if (apHitter && apHitter->GetExtension()->IsRemotePlayer())
                return false;
        }
        if (OwnCrimesService::IsMeantForSomeoneElse(apHitter))
            return false;

        World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage));
        return TiltedPhoques::ThisCall(RealDamageActor, apThis, aDamage, apHitter, aKillMove);
    }
    else if (pExHittee->IsRemotePlayer())
    {
        return wouldKill;
    }

    if (apHitter)
    {
        const auto* pExHitter = apHitter->GetExtension();
        if (pExHitter->IsLocalPlayer())
        {
            World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage));
            return TiltedPhoques::ThisCall(RealDamageActor, apThis, aDamage, apHitter, aKillMove);
        }
        if (pExHitter->IsRemotePlayer())
        {
            return wouldKill;
        }
    }

    if (pExHittee->IsLocal())
    {
        World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, -realDamage));
        return TiltedPhoques::ThisCall(RealDamageActor, apThis, aDamage, apHitter, aKillMove);
    }
    else
    {
        return wouldKill;
    }
}

TP_THIS_FUNCTION(TApplyActorEffect, void, ActiveEffect, Actor* apTarget, float aEffectValue, unsigned int unk1);
static TApplyActorEffect* RealApplyActorEffect = nullptr;

void TP_MAKE_THISCALL(HookApplyActorEffect, ActiveEffect, Actor* apTarget, float aEffectValue, unsigned int unk1)
{
    const auto* pValueModEffect = Cast<ValueModifierEffect>(apThis);

    if (pValueModEffect)
    {
        // An effect that is taken back at its end (a potion, a disease, a ring) changes the most, and heals nobody. The game adds it
        // and takes it off again with this same function. Others' games let only the less through, so every such effect that came and
        // went took a bit away for good: a friend went from 3000 to -100 in four minutes, healthy in their own game (14:57, 27/12).
        constexpr uint32_t kRecover = 1 << 1;
        const auto* pEffectItem = static_cast<const EffectItem*>(pValueModEffect->pEffect);
        const bool cIsTakenBack = pEffectItem && pEffectItem->pEffectSetting && (pEffectItem->pEffectSetting->flags & kRecover);

        if (pValueModEffect->actorValueIndex == ActorValueInfo::kHealth && aEffectValue > 0.0f && !cIsTakenBack)
        {
            if (apTarget && apTarget->GetExtension())
            {
                const auto pExTarget = apTarget->GetExtension();
                if (pExTarget->IsLocal())
                {
                    const float cBefore = apTarget->GetActorValue(ActorValueInfo::kHealth);
                    TiltedPhoques::ThisCall(RealApplyActorEffect, apThis, apTarget, aEffectValue, unk1);
                    if (const float cHealed = apTarget->GetActorValue(ActorValueInfo::kHealth) - cBefore; cHealed > 0.f)
                        World::Get().GetRunner().Trigger(HealthChangeEvent(apTarget->formID, cHealed));
                    return;
                }
                return;
            }
        }
    }

    return TiltedPhoques::ThisCall(RealApplyActorEffect, apThis, apTarget, aEffectValue, unk1);
}

TP_THIS_FUNCTION(TRegenAttributes, void*, Actor, int aId, float regenValue);
static TRegenAttributes* RealRegenAttributes = nullptr;

void* TP_MAKE_THISCALL(HookRegenAttributes, Actor, int aId, float aRegenValue)
{
    if (aId != ActorValueInfo::kHealth)
    {
        return TiltedPhoques::ThisCall(RealRegenAttributes, apThis, aId, aRegenValue);
    }

    const auto* pExTarget = apThis->GetExtension();
    if (pExTarget->IsRemote())
    {
        return 0;
    }

    // Somebody whose most is lowered, by an illness for instance, is healed all the time and doesn't get any better. The others' games
    // got it as healing: a friend who was ill had 2975, 3000, 2975 there, once a second for seven minutes (14:47, 27/12).
    const float cBefore = apThis->GetActorValue(ActorValueInfo::kHealth);
    void* pResult = TiltedPhoques::ThisCall(RealRegenAttributes, apThis, aId, aRegenValue);
    if (const float cHealed = apThis->GetActorValue(ActorValueInfo::kHealth) - cBefore; cHealed != 0.f)
        World::Get().GetRunner().Trigger(HealthChangeEvent(apThis->formID, cHealed));
    return pResult;
}

void TP_MAKE_THISCALL(HookAddInventoryItem, Actor, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner)
{
    // The arrow in somebody another game runs: that game counts it and tells us. Counted here as well, everybody who had been hit
    // carried one more in this game each time and was undressed and dressed again to put that right (142 and 175 people, 27/12).
    if (!ScopedInventoryOverride::IsOverriden() && apItem && !apExtraData && !apOldOwner && apItem->formType == FormType::Ammo && apThis->GetExtension()->IsRemote())
        return;
    if (!ScopedInventoryOverride::IsOverriden())
    {
        auto& modSystem = World::Get().GetModSystem();

        Inventory::Entry item{};
        modSystem.GetServerModId(apItem->formID, item.BaseId);
        item.Count = aCount;

        if (apExtraData)
            apThis->GetItemFromExtraData(item, apExtraData);

        QueueActorInventoryChange(InventoryChangeEvent(apThis->formID, std::move(item)), apOldOwner);
    }

    const BelongingsAtOnce cAtOnce(apThis, apItem, "adding");
    TiltedPhoques::ThisCall(RealAddInventoryItem, apThis, apItem, apExtraData, aCount, apOldOwner);
}

void* TP_MAKE_THISCALL(HookPickUpObject, Actor, TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2)
{
    if (!ScopedInventoryOverride::IsOverriden())
    {
        auto& modSystem = World::Get().GetModSystem();

        Inventory::Entry item{};
        modSystem.GetServerModId(apObject->baseForm->formID, item.BaseId);
        item.Count = aCount;
        AlchemyItem::Describe(apObject->baseForm, item);

        if (apObject->GetExtraDataList())
            apThis->GetItemFromExtraData(item, apObject->GetExtraDataList());

        // This is here so that objects that are picked up on both clients, aka non temps, are synced through activation sync.
        // The inventory change event should always be sent to the server, otherwise the server inventory won't be updated.
        bool shouldUpdateClients = apObject->IsTemporary() && !ScopedActivateOverride::IsOverriden();

        QueueActorInventoryChange(InventoryChangeEvent(apThis->formID, std::move(item), false, shouldUpdateClients));
    }

    return TiltedPhoques::ThisCall(RealPickUpObject, apThis, apObject, aCount, aUnk1, aUnk2);
}

void Actor::PickUpObject(TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2) noexcept
{
    TiltedPhoques::ThisCall(RealPickUpObject, this, apObject, aCount, aUnk1, aUnk2);
}

void* TP_MAKE_THISCALL(HookDropObject, Actor, void* apResult, TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation)
{
    // The game that runs this NPC drops it, and the others get it from there. Each used to drop its own, or none.
    const bool cSharing = WorldDropsService::IsSharing();
    if (cSharing && apThis->GetExtension()->IsRemote())
    {
        *static_cast<uint32_t*>(apResult) = 0;
        return apResult;
    }

    auto& modSystem = World::Get().GetModSystem();

    Inventory::Entry item{};
    modSystem.GetServerModId(apObject->formID, item.BaseId);
    AlchemyItem::Describe(apObject, item);

    if (apExtraData)
        apThis->GetItemFromExtraData(item, apExtraData);
    item.Count = -aCount;
    Inventory::Entry dropped = item;
    dropped.Count = aCount;

    QueueActorInventoryChange(InventoryChangeEvent(apThis->formID, std::move(item), true));

    ScopedInventoryOverride _;

    // Left to itself the game often forgets where the actor stands (24/12). The place goes in before the thing is
    // made: moved afterwards it hung in the air and nobody could pick it up (29/12)
    NiPoint3 position = apThis->position;
    position.x += 50.f * std::sin(apThis->rotation.z);
    position.y += 50.f * std::cos(apThis->rotation.z);
    position.z += 70.f;
    NiPoint3 rotation{};
    rotation.z = apThis->rotation.z;
    if (!apLocation)
    {
        apLocation = &position;
        if (!apRotation)
            apRotation = &rotation;
    }

    void* pResult = TiltedPhoques::ThisCall(RealDropObject, apThis, apResult, apObject, apExtraData, aCount, apLocation, apRotation);
    TESObjectREFR* pDropped = TESObjectREFR::GetByHandle(*static_cast<uint32_t*>(apResult));
    if (cSharing)
        WorldDropsService::Dropped(apThis, std::move(dropped), pDropped);
    return pResult;
}

void Actor::DropOrPickUpObject(const Inventory::Entry& arEntry, NiPoint3* apLocation, NiPoint3* apRotation) noexcept
{
    ExtraDataList* pExtraData = GetExtraDataFromItem(arEntry);

    ModSystem& modSystem = World::Get().GetModSystem();

    uint32_t objectId = modSystem.GetGameId(arEntry.BaseId);
    TESBoundObject* pObject = Cast<TESBoundObject>(TESForm::GetById(objectId));
    if (!pObject)
    {
        spdlog::warn("Object to drop not found, {:X}:{:X}.", arEntry.BaseId.ModId, arEntry.BaseId.BaseId);
        return;
    }

    if (arEntry.Count < 0)
        DropObject(pObject, pExtraData, -arEntry.Count, apLocation, apRotation);
    // TODO: pick up
}

uint32_t Actor::DropObject(TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation) noexcept
{
    spdlog::debug("Dropping object, form id: {:X}, count: {}, actor: {:X}", apObject->formID, aCount, formID);
    BSPointerHandle<TESObjectREFR> result{};
    TiltedPhoques::ThisCall(RealDropObject, this, &result, apObject, apExtraData, aCount, apLocation, apRotation);
    return result.handle.iBits;
}

TP_THIS_FUNCTION(TUpdateDetectionState, void, ActorKnowledge, void*);
static TUpdateDetectionState* RealUpdateDetectionState = nullptr;

void TP_MAKE_THISCALL(HookUpdateDetectionState, ActorKnowledge, void* apState)
{
    auto pOwner = TESObjectREFR::GetByHandle(apThis->hOwner);
    auto pTarget = TESObjectREFR::GetByHandle(apThis->hTarget);

    if (pOwner && pTarget)
    {
        auto pOwnerActor = Cast<Actor>(pOwner);
        auto pTargetActor = Cast<Actor>(pTarget);
        if (pOwnerActor && pTargetActor)
        {
            if (pOwnerActor->GetExtension()->IsRemotePlayer() && pTargetActor->GetExtension()->IsLocalPlayer())
            {
                spdlog::debug("Cancelling detection from remote player to local player, owner: {:X}, target: {:X}", pOwner->formID, pTarget->formID);
                return;
            }
        }
    }

    return TiltedPhoques::ThisCall(RealUpdateDetectionState, apThis, apState);
}

struct DialogueItem;

// TODO: This is an AIProcess function
TP_THIS_FUNCTION(TProcessResponse, uint64_t, void, DialogueItem* apVoice, Actor* apTalkingActor, Actor* apTalkedToActor);
static TProcessResponse* RealProcessResponse = nullptr;

uint64_t TP_MAKE_THISCALL(HookProcessResponse, void, DialogueItem* apVoice, Actor* apTalkingActor, Actor* apTalkedToActor)
{
    if (apTalkingActor)
    {
        if (apTalkingActor->GetExtension()->IsRemotePlayer())
            return 0;
    }
    return TiltedPhoques::ThisCall(RealProcessResponse, apThis, apVoice, apTalkingActor, apTalkedToActor);
}

// The game asks twice for the line somebody is at: is there one, and which. Two threads speak for a soldier in a fight, and now and then the other
// one goes on to the next line between the two questions, where there is none: a crash (Riften, 30/12). The first answer holds, so no second question
static TiltedPhoques::Initializer s_askOnce(
    []()
    {
        // test rax, rax; je; (mov rcx, the talk; call for its line;) then what is done with the answer
        const auto cAskOnce = [](uint8_t* apCode, uint8_t aLoads, uint8_t aFrom, uint8_t aThen, uint8_t aWith)
        {
            if (apCode[-5] != 0x48 || apCode[-4] != 0x85 || apCode[-3] != 0xC0 || apCode[-2] != 0x74 || apCode[0] != 0x48 || apCode[1] != aLoads || apCode[2] != aFrom || apCode[3] != 0xE8 || apCode[8] != 0x48 || apCode[9] != aThen || apCode[10] != aWith)
            {
                spdlog::error("Spoken lines: the second question isn't where it should be, left alone");
                return;
            }
            for (size_t i = 0; i < 8; ++i)
                TiltedPhoques::Put<uint8_t>(apCode + i, 0x90);
        };
        const VersionDbPtr<uint8_t> cSays(39643);
        const VersionDbPtr<uint8_t> cSubtitle(37544);
        cAskOnce(cSays.Get() + 0xDC, 0x8B, 0x0E, 0x8B, 0x08);
        cAskOnce(cSubtitle.Get() + 0x79E, 0x8B, 0xCB, 0x8B, 0xC8);
    });

bool TP_MAKE_THISCALL(HookInitiateMountPackage, Actor, Actor* apMount)
{
    if (apMount && apThis->GetExtension()->IsLocal())
        World::Get().GetRunner().Trigger(MountEvent(apThis->formID, apMount->formID));

    return TiltedPhoques::ThisCall(RealInitiateMountPackage, apThis, apMount);
}

TP_THIS_FUNCTION(TUnequipObject, void, Actor, void* apUnk1, TESBoundObject* apObject, int32_t aUnk2, void* apUnk3);
static TUnequipObject* RealUnequipObject = nullptr;

void TP_MAKE_THISCALL(HookUnequipObject, Actor, void* apUnk1, TESBoundObject* apObject, int32_t aUnk2, void* apUnk3)
{
    TiltedPhoques::ThisCall(RealUnequipObject, apThis, apUnk1, apObject, aUnk2, apUnk3);
}

// Our settlements' own people speak with the game's recorded voices, each a little higher or lower, so that they don't
// sound like the same few people. The pitch comes from the person's own record, so every game hears the same.
static void ShiftVoice(Actor* apActor, Actor::SoundHandle* apHandle) noexcept
{
    static constexpr float cPitch[] = {0.94f, 1.05f, 0.97f, 1.03f, 0.95f, 1.06f, 0.96f, 1.04f};
    const Mod* pMod = ModManager::Get()->GetByName("TogetherSettlements.esp");
    if (!pMod || !pMod->IsLoaded() || !apActor->baseForm || !apHandle || apHandle->Id == 0xFFFFFFFF)
        return;
    const uint32_t cId = apActor->baseForm->formID;
    if (pMod->IsLite() || (cId >> 24) != pMod->GetId())
        return;
    // BSSoundHandle::SetFrequency
    TP_THIS_FUNCTION(TSetFrequency, bool, Actor::SoundHandle, float);
    POINTER_SKYRIMSE(TSetFrequency, s_setFrequency, 67627);
    TiltedPhoques::ThisCall(s_setFrequency, apHandle, cPitch[(cId & 0xFFF) % 8]);
}

// Returns a float in xmm0, 0 when nothing was played. Callers check it for -1.0 (lip file failed to load).
TP_THIS_FUNCTION(TSpeakSoundFunction, float, Actor, const char* apName, uint32_t* a3, uint32_t a4, uint32_t a5, uint32_t a6, uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14);
static TSpeakSoundFunction* RealSpeakSoundFunction = nullptr;

float TP_MAKE_THISCALL(HookSpeakSoundFunction, Actor, const char* apName, uint32_t* a3, uint32_t a4, uint32_t a5, uint32_t a6, uint64_t a7, uint64_t a8, uint64_t a9, bool a10, uint64_t a11, bool a12, bool a13, bool a14)
{
    spdlog::debug("a3: {:X}, a4: {}, a5: {}, a6: {}, a7: {}, a8: {:X}, a9: {:X}, a10: {}, a11: {:X}, a12: {}, a13: {}, a14: {}", (uint64_t)a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);

    MenuTopicManager::NoteLine(apThis->formID, apName);

    // The player having the conversation may not own this NPC. Ambient
    // speech still comes only from the actor's simulation owner.
    const bool cIsPlayerDialogue = MenuTopicManager::IsPlayerDialogueSpeaker(apThis);
    const bool cShouldSync = apThis->GetExtension()->IsLocal() || cIsPlayerDialogue;

    // Lines from a scene let other clients that play the same scene skip them, unless their copy is stuck in an earlier
    // phase. Menu dialogue always plays.
    BGSScene* pScene = cIsPlayerDialogue ? nullptr : apThis->GetCurrentScene();
    uint32_t sceneId = 0;
    uint32_t scenePhase = 0;
    if (pScene && pScene->isPlaying)
    {
        sceneId = pScene->formID;
        scenePhase = pScene->currentPhaseIndex;
    }

    if (!cIsPlayerDialogue && !sceneId && NpcTalkService::IsHushed(apThis))
    {
        spdlog::info("{:X} keeps the game's own words back", apThis->formID);
        return 0.f;
    }

    if (cShouldSync)
        World::Get().GetRunner().Trigger(DialogueEvent(apThis->formID, apName, sceneId, scenePhase));

    const float cResult = TiltedPhoques::ThisCall(RealSpeakSoundFunction, apThis, apName, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14);
    if (cResult > 0.f)
        ShiftVoice(apThis, reinterpret_cast<Actor::SoundHandle*>(a3));
    return cResult;
}

float Actor::SpeakSound(const char* pFile, SoundHandle* apHandle)
{
    if (!currentProcess || !pFile) // the game reads from it without looking
        return 0.f;
    static_assert(sizeof(SoundHandle) == 0xC);
    SoundHandle handle{};
    const float cResult = TiltedPhoques::ThisCall(RealSpeakSoundFunction, this, pFile, reinterpret_cast<uint32_t*>(&handle), 0, 0x32, 0, 0, 0, 0, 0, 0, 0, 1, 1);
    if (cResult > 0.f)
        ShiftVoice(this, &handle);
    if (apHandle)
        *apHandle = handle;
    return cResult;
}

void Actor::FadeSound(SoundHandle& aHandle, uint16_t aMilliseconds) noexcept
{
    if (aHandle.Id == 0xFFFFFFFF)
        return;
    // BSSoundHandle::FadeOutAndRelease
    TP_THIS_FUNCTION(TFadeOutAndRelease, bool, SoundHandle, uint16_t);
    POINTER_SKYRIMSE(TFadeOutAndRelease, s_fadeOutAndRelease, 67646);
    TiltedPhoques::ThisCall(s_fadeOutAndRelease, &aHandle, aMilliseconds);
    aHandle = {};
}

void Actor::SetMouth(float aOpen, float aRound) noexcept
{
    // BSFaceGenAnimationData: the shapes of the mouth that the console command mfg uses, at 0x80
    struct Keyframe
    {
        void* pVtable;
        uint32_t Type;
        float Timer;
        float* pValues;
        uint32_t Count;
        bool IsUpdated;
    };
    static_assert(sizeof(Keyframe) == 0x20);
    auto* pData = reinterpret_cast<uint8_t*>(GetFaceGenAnimationData());
    if (!pData)
        return;
    auto* pPhonemes = reinterpret_cast<Keyframe*>(pData + 0x80);
    if (!pPhonemes->pValues || pPhonemes->Count != 16)
        return;
    constexpr uint32_t kAah = 0, kOh = 11;
    pPhonemes->pValues[kAah] = aOpen * (1.f - aRound);
    pPhonemes->pValues[kOh] = aOpen * aRound;
    pPhonemes->IsUpdated = false;
}

char TP_MAKE_THISCALL(HookActorProcess, Actor, float aDeltaTime)
{
    // Suppress local movement for remote actors, but preserve controller timing.
    if (apThis->GetExtension()->IsRemote() || DragonbornService::IsCarried(apThis))
    {
        if (apThis->currentProcess)
        {
            if (auto* pController = apThis->currentProcess->GetCharController())
                pController->UpdateStepTiming(aDeltaTime);
        }
        return 0;
    }

    return TiltedPhoques::ThisCall(RealActorProcess, apThis, aDeltaTime);
}

TP_THIS_FUNCTION(TProcessTracking, void, Actor, float aDelta);
static TProcessTracking* RealProcessTracking = nullptr;

void TP_MAKE_THISCALL(HookProcessTracking, Actor, float aDelta)
{
    // See InterpolationSystem's `lookAt` logic
    if (apThis->GetExtension()->IsRemotePlayer())
        return;

    TiltedPhoques::ThisCall(RealProcessTracking, apThis, aDelta);
}

TP_THIS_FUNCTION(TAddDeathItems, void, Actor);
static TAddDeathItems* RealAddDeathItems = nullptr;

void TP_MAKE_THISCALL(HookAddDeathItems, Actor)
{
    if (apThis->GetExtension()->IsRemote())
        return;

    // The game only skips reanimated corpses. A summon vanishes when it dies, so its death items (a flame atronach's
    // fire salts) would only be synced to the server and the other players for a body nobody can loot.
    if (apThis->IsCommandedActor())
        return;

    TiltedPhoques::ThisCall(RealAddDeathItems, apThis);
}

TP_THIS_FUNCTION(TIsFleeing, bool, Actor);
static TIsFleeing* RealIsFleeing = nullptr;

bool TP_MAKE_THISCALL(HookIsFleeing, Actor)
{
    // TODO: Player or RemotePlayer? Can players be in fleeing mode in skyrim?
    // TODO: investigate why the flee flag is set at all on remote players sometimes.
    if (apThis->GetExtension()->IsPlayer())
        return false;
    
    return TiltedPhoques::ThisCall(RealIsFleeing, apThis);
}

// What an actor still has to put on or take off, once they've loaded (list at MiddleProcess + 0x188)
struct QueuedEquip
{
    QueuedEquip* pNext;
    TESForm* pItem;
    ExtraDataList* pExtraDataList;
};

TP_THIS_FUNCTION(TEquipQueued, void, AIProcess, Actor* apActor);
static TEquipQueued* RealEquipQueued = nullptr;

// Their things may have been replaced since then (SetInventory), and the item's data is gone with the old ones
void TP_MAKE_THISCALL(HookEquipQueued, AIProcess, Actor* apActor)
{
    auto* pFirst = apThis->middleProcess ? *reinterpret_cast<QueuedEquip**>(reinterpret_cast<uint8_t*>(apThis->middleProcess) + 0x188) : nullptr;
    for (QueuedEquip* pQueued = pFirst; pQueued && apActor; pQueued = pQueued->pNext)
    {
        if (!pQueued->pExtraDataList)
            continue;
        bool isThere = false;
        const auto* pChanges = apActor->GetContainerChanges();
        if (pChanges && pChanges->entries)
        {
            for (const auto* pEntry : *pChanges->entries)
            {
                if (!pEntry || pEntry->form != pQueued->pItem || !pEntry->dataList)
                    continue;
                for (const ExtraDataList* pExtraDataList : *pEntry->dataList)
                    isThere |= pExtraDataList == pQueued->pExtraDataList;
            }
        }
        if (!isThere)
        {
            spdlog::info("Actor {:X} was going to put on or take off {:X}, which has been replaced", apActor->formID, pQueued->pItem ? pQueued->pItem->formID : 0);
            pQueued->pExtraDataList = nullptr;
        }
    }
    TiltedPhoques::ThisCall(RealEquipQueued, apThis, apActor);
}

// A fight that ends on one thread while it's joined on another leaves no controller here, and the game doesn't check
using TAddCombatTarget = void(CombatController* apController, Actor* apActor, Actor* apTarget);
static TAddCombatTarget* RealAddCombatTarget = nullptr;

static void HookAddCombatTarget(CombatController* apController, Actor* apActor, Actor* apTarget)
{
    if (apController && !OwnCrimesService::IsNoneOfTheirBusiness(apActor, apTarget))
        RealAddCombatTarget(apController, apActor, apTarget);
}

// The attack an actor is making, kept in HighProcess + 0x258 as a counted pointer (BGSAttackData: spell at 0x20)
struct AttackDataView
{
    uintptr_t pVtable;
    int32_t refCount;
    uint32_t pad0C;
    uint8_t unk10[0x10];
    uintptr_t* pAttackSpell;
};
static_assert(offsetof(AttackDataView, pAttackSpell) == 0x20);

static bool IsAttackDataUsable(const AttackDataView* apData) noexcept
{
    const auto cInGame = [](const uintptr_t aAddress) { return aAddress > 0x140000000 && aAddress < 0x148000000; };
    // Asked rather than tried with __try: the crash handler sees those first and ends the game
    const auto cReadable = [](const void* apMemory, const size_t aSize)
    {
        MEMORY_BASIC_INFORMATION info{};
        if (reinterpret_cast<uintptr_t>(apMemory) % 8 != 0 || VirtualQuery(apMemory, &info, sizeof(info)) == 0 || info.State != MEM_COMMIT || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
            return false;
        return reinterpret_cast<uintptr_t>(apMemory) + aSize <= reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize;
    };
    if (!cReadable(apData, sizeof(AttackDataView)) || !cInGame(apData->pVtable) || apData->refCount <= 0 || apData->refCount > 1000000)
        return false;
    return !apData->pAttackSpell || (cReadable(apData->pAttackSpell, sizeof(uintptr_t)) && cInGame(*apData->pAttackSpell));
}

TP_THIS_FUNCTION(TGetAttackData, AttackDataView**, Actor);
static TGetAttackData* RealGetAttackData = nullptr;

// The game doesn't check that the attack still exists, and with hits, animations and base changes on several threads it
// sometimes doesn't: the hit then casts the attack's spell from memory that's something else by now
AttackDataView** TP_MAKE_THISCALL(HookGetAttackData, Actor)
{
    AttackDataView** ppData = TiltedPhoques::ThisCall(RealGetAttackData, apThis);
    if (ppData && *ppData && !IsAttackDataUsable(*ppData))
    {
        spdlog::warn("Actor {:X}, base {:X}, was attacking with an attack that no longer exists", apThis->formID, apThis->baseForm ? apThis->baseForm->formID : 0);
        *ppData = nullptr;
    }
    return ppData;
}

// How much charge is left on what the player holds, asked every frame. Taking a weapon off the frame before can still have
// left the old pointer there, so look right before it gets used.
TP_THIS_FUNCTION(TGetHeldCharge, float, Actor, InventoryEntry* apHeld, uint32_t aLeft);
static TGetHeldCharge* RealGetHeldCharge = nullptr;

float TP_MAKE_THISCALL(HookGetHeldCharge, Actor, InventoryEntry* apHeld, uint32_t aLeft)
{
    if (apHeld)
        apThis->DropStaleHands();
    return TiltedPhoques::ThisCall(RealGetHeldCharge, apThis, apHeld, aLeft);
}

// The game puts this off, and by then the actor can be gone: deleted, with only that job still holding on to it. A new
// movement controller looks its actor up by form id, finds nobody and brings the game down (0x7964F2, 25/12 and 26/12).
TP_THIS_FUNCTION(TEnableMovement, void, Actor, bool);
static TEnableMovement* RealEnableMovement = nullptr;

void TP_MAKE_THISCALL(HookEnableMovement, Actor, bool aIsEnabled)
{
    const bool cHasController = *reinterpret_cast<void**>(reinterpret_cast<uint8_t*>(apThis) + 0x150) != nullptr;
    if (!cHasController && TESForm::GetById(apThis->formID) != apThis)
    {
        spdlog::warn("Actor {:X} is gone, it doesn't need to move any more", apThis->formID);
        return;
    }
    TiltedPhoques::ThisCall(RealEnableMovement, apThis, aIsEnabled);
}

static TiltedPhoques::Initializer s_actorHooks(
    []()
    {
        POINTER_SKYRIMSE(TActorProcess, s_actorProcess, 37356);
        POINTER_SKYRIMSE(TSetPosition, s_setPosition, 19790);
        POINTER_SKYRIMSE(TRemoveSpell, s_removeSpell, 38717);
        POINTER_SKYRIMSE(TCharacterConstructor, s_characterCtor, 40245);
        POINTER_SKYRIMSE(TCharacterConstructor2, s_characterCtor2, 40246);
        POINTER_SKYRIMSE(TCharacterDestructor, s_characterDtor, 37175);
        POINTER_SKYRIMSE(TGetLocation, s_GetActorLocation, 19812);
        POINTER_SKYRIMSE(TForceState, s_ForceState, 37313);
        POINTER_SKYRIMSE(TSpawnActorInWorld, s_SpawnActorInWorld, 19742);
        POINTER_SKYRIMSE(TDamageActor, s_damageActor, 37335);
        POINTER_SKYRIMSE(TApplyActorEffect, s_applyActorEffect, 35086);
        POINTER_SKYRIMSE(TRegenAttributes, s_regenAttributes, 37448);
        POINTER_SKYRIMSE(TAddInventoryItem, s_addInventoryItem, 37525);
        POINTER_SKYRIMSE(TPickUpObject, s_pickUpObject, 37521);
        POINTER_SKYRIMSE(TDropObject, s_dropObject, 40454);
        POINTER_SKYRIMSE(TUpdateDetectionState, s_updateDetectionState, 42704);
        POINTER_SKYRIMSE(TProcessResponse, s_processResponse, 39643);
        POINTER_SKYRIMSE(TInitiateMountPackage, s_initiateMountPackage, 37905);
        POINTER_SKYRIMSE(TUnequipObject, s_unequipObject, 37975);
        POINTER_SKYRIMSE(TSpeakSoundFunction, s_speakSoundFunction, 37542);
        POINTER_SKYRIMSE(TAddDeathItems, addDeathItems, 37198);
        POINTER_SKYRIMSE(TIsFleeing, isFleeing, 37577);
        POINTER_SKYRIMSE(TProcessTracking, s_processTracking, 38009);

        RealActorProcess = s_actorProcess.Get();
        RealSetPosition = s_setPosition.Get();
        RealRemoveSpell = s_removeSpell.Get();
        FUNC_GetActorLocation = s_GetActorLocation.Get();
        RealCharacterConstructor = s_characterCtor.Get();
        RealCharacterConstructor2 = s_characterCtor2.Get();
        RealForceState = s_ForceState.Get();
        RealSpawnActorInWorld = s_SpawnActorInWorld.Get();
        RealDamageActor = s_damageActor.Get();
        RealApplyActorEffect = s_applyActorEffect.Get();
        RealRegenAttributes = s_regenAttributes.Get();
        RealAddInventoryItem = s_addInventoryItem.Get();
        RealPickUpObject = s_pickUpObject.Get();
        RealDropObject = s_dropObject.Get();
        RealUpdateDetectionState = s_updateDetectionState.Get();
        RealProcessResponse = s_processResponse.Get();
        RealInitiateMountPackage = s_initiateMountPackage.Get();
        RealUnequipObject = s_unequipObject.Get();
        RealSpeakSoundFunction = s_speakSoundFunction.Get();
        RealAddDeathItems = addDeathItems.Get();
        RealIsFleeing = isFleeing.Get();
        RealProcessTracking = s_processTracking.Get();

        TP_HOOK(&RealActorProcess, HookActorProcess);
        TP_HOOK(&RealProcessTracking, HookProcessTracking);
        TP_HOOK(&RealSetPosition, HookSetPosition);
        TP_HOOK(&RealRemoveSpell, HookRemoveSpell);
        TP_HOOK(&RealCharacterConstructor, HookCharacterConstructor);
        TP_HOOK(&RealCharacterConstructor2, HookCharacterConstructor2);
        TP_HOOK(&RealForceState, HookForceState);
        TP_HOOK(&RealSpawnActorInWorld, HookSpawnActorInWorld);
        TP_HOOK(&RealDamageActor, HookDamageActor);
        TP_HOOK(&RealApplyActorEffect, HookApplyActorEffect);
        TP_HOOK(&RealRegenAttributes, HookRegenAttributes);
        TP_HOOK(&RealAddInventoryItem, HookAddInventoryItem);
        TP_HOOK(&RealPickUpObject, HookPickUpObject);
        TP_HOOK(&RealDropObject, HookDropObject);
        TP_HOOK(&RealUpdateDetectionState, HookUpdateDetectionState);
        TP_HOOK(&RealProcessResponse, HookProcessResponse);
        TP_HOOK(&RealInitiateMountPackage, HookInitiateMountPackage);
        TP_HOOK(&RealUnequipObject, HookUnequipObject);
        TP_HOOK(&RealSpeakSoundFunction, HookSpeakSoundFunction);
        TP_HOOK(&RealAddDeathItems, HookAddDeathItems);
        TP_HOOK(&RealIsFleeing, HookIsFleeing);

        POINTER_SKYRIMSE(TEquipQueued, s_equipQueued, 39814);
        RealEquipQueued = s_equipQueued.Get();
        TP_HOOK(&RealEquipQueued, HookEquipQueued);

        POINTER_SKYRIMSE(TAddCombatTarget, s_addCombatTarget, 39361);
        RealAddCombatTarget = s_addCombatTarget.Get();
        TP_HOOK(&RealAddCombatTarget, HookAddCombatTarget);

        POINTER_SKYRIMSE(TGetAttackData, s_getAttackData, 38578);
        RealGetAttackData = s_getAttackData.Get();
        TP_HOOK(&RealGetAttackData, HookGetAttackData);

        POINTER_SKYRIMSE(TGetHeldCharge, s_getHeldCharge, 38823);
        RealGetHeldCharge = s_getHeldCharge.Get();
        TP_HOOK(&RealGetHeldCharge, HookGetHeldCharge);

        POINTER_SKYRIMSE(TEnableMovement, s_enableMovement, 38065);
        RealEnableMovement = s_enableMovement.Get();
        TP_HOOK(&RealEnableMovement, HookEnableMovement);
    });
