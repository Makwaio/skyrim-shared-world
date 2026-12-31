#include <TiltedOnlinePCH.h>

#include <Games/References.h>
#include <Games/Overrides.h>
#include <Games/MemoryGuard.h>

#include <Services/WorldActorsService.h>
#include <Services/WorldMarksService.h>
#include <Services/GateService.h>
#include <Services/WorldDropsService.h>
#include <Services/NpcTalkService.h>
#include <World.h>
#include <Services/PapyrusService.h>
#include <Events/ActivateEvent.h>
#include <Services/ExecutionService.h>
#include <Services/PrisonService.h>
#include <Services/ShackleService.h>
#include <Events/InventoryChangeEvent.h>
#include <Events/ScriptAnimationEvent.h>
#include <Events/LockChangeEvent.h>

#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraSoul.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <ExtraData/ExtraWorn.h>
#include <ExtraData/ExtraWornLeft.h>
#include <Games/Skyrim/BelongingsAtOnce.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <EquipManager.h>
#include <DefaultObjectManager.h>
#include <BSAnimationGraphManager.h>
#include <Havok/BShkbAnimationGraph.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Havok/hkbVariableValueSet.h>
#include <Havok/hkbStateMachine.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESActorBase.h>

#include <Structs/AnimationGraphDescriptorManager.h>
#include <Structs/AnimationVariables.h>

extern const AnimationGraphDescriptor* BehaviorVarPatch(BSAnimationGraphManager* pManager, Actor* pActor);

namespace
{
// While our own code puts something into the player's bag. The game tells everybody about it before the call is over.
thread_local uint32_t s_givingItem = 0;

struct ScopedGiving
{
    explicit ScopedGiving(bool aIsPlayer) noexcept : IsPlayer(aIsPlayer) { s_givingItem += IsPlayer; }
    ~ScopedGiving() { s_givingItem -= IsPlayer; }
    ScopedGiving(const ScopedGiving&) = delete;
    ScopedGiving& operator=(const ScopedGiving&) = delete;
    const bool IsPlayer;
};

// AI updates run on job threads, so ownership is resolved when the runner hands the event to the main thread
void QueueReferenceInventoryChange(InventoryChangeEvent aEvent, TESObjectREFR* apTransferReference)
{
    aEvent.IsPlayerTransfer = apTransferReference && apTransferReference == PlayerCharacter::Get();
    World::Get().GetRunner().Trigger(std::move(aEvent));
}

// Descriptor indices are only valid for the behavior project they came from, and the same Actor can switch projects
// (e.g. Respawn() re-rolling a leveled hare into a fox), so recompute the descriptor whenever the project changes.
void UpdateGraphDescriptorHash(Actor* apActor, BSAnimationGraphManager* apManager, int aForceIndex) noexcept
{
    auto* pExtension = apActor->GetExtension();
    const auto cProjectKey = apManager->GetProjectKey(aForceIndex);
    if (pExtension->GraphDescriptorHash != 0 && pExtension->GraphDescriptorProjectKey == cProjectKey)
        return;

    const auto cPreviousHash = pExtension->GraphDescriptorHash;
    pExtension->GraphDescriptorHash = apManager->GetDescriptorKey(aForceIndex);
    pExtension->GraphDescriptorProjectKey = cProjectKey;

    if (cPreviousHash != 0)
        spdlog::info("Animation graph project of actor {:X} changed, graph descriptor {} -> {}", apActor->formID, cPreviousHash, pExtension->GraphDescriptorHash);
}
}

TP_THIS_FUNCTION(TActivate, bool, TESObjectREFR, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing);
TP_THIS_FUNCTION(TAddInventoryItem, void, TESObjectREFR, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner);
TP_THIS_FUNCTION(
    TRemoveInventoryItem, BSPointerHandle<TESObjectREFR>*, TESObjectREFR, BSPointerHandle<TESObjectREFR>* apResult, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, const NiPoint3* apRotate);
TP_THIS_FUNCTION(
    TTakeOut, BSPointerHandle<TESObjectREFR>*, ExtraContainerChanges::Data, BSPointerHandle<TESObjectREFR>* apResult, TESObjectREFR* apOwner, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef,
    const NiPoint3* apDropLoc, const NiPoint3* apRotate);
TP_THIS_FUNCTION(TTakeOffFarAway, bool, TESObjectREFR, TESBoundObject* apItem, int32_t aCount, ExtraDataList* apExtraList);
TP_THIS_FUNCTION(THasExtraFlag, bool, ExtraDataList);
TP_THIS_FUNCTION(TPlayAnimationAndWait, bool, void, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apAnimation, BSFixedString* apEventName);
TP_THIS_FUNCTION(TPlayAnimation, bool, void, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apEventName);
TP_THIS_FUNCTION(TRotate, void, TESObjectREFR, float aAngle);
TP_THIS_FUNCTION(TLockChange, void, TESObjectREFR);
TP_THIS_FUNCTION(TLaterRef, void*, void, void* apResult);
TP_THIS_FUNCTION(TSetLeveledCreature, void, TESObjectREFR, TESActorBase* apOriginalBase, TESActorBase* apTemplateBase);

static TActivate* RealActivate = nullptr;
static TAddInventoryItem* RealAddInventoryItem = nullptr;
static TRemoveInventoryItem* RealRemoveInventoryItem = nullptr;
static TTakeOut* RealTakeOut = nullptr;
static TTakeOffFarAway* RealTakeOffFarAway = nullptr;
static THasExtraFlag* RealHasExtraFlag = nullptr;
static TPlayAnimationAndWait* RealPlayAnimationAndWait = nullptr;
static TPlayAnimation* RealPlayAnimation = nullptr;
static TRotate* RealRotateX = nullptr;
static TRotate* RealRotateY = nullptr;
static TRotate* RealRotateZ = nullptr;
static TLockChange* RealLockChange = nullptr;
static TLaterRef* RealLaterDisable = nullptr;
static TLaterRef* RealLaterEnable = nullptr;
static TSetLeveledCreature* RealSetLeveledCreature = nullptr;

#ifdef SAVE_STUFF

#include <Games/Skyrim/SaveLoad.h>

void TESObjectREFR::Save_Reversed(const uint32_t aChangeFlags, Buffer::Writer& aWriter)
{
    TESForm::Save_Reversed(aChangeFlags, aWriter);

    if (aChangeFlags & CHANGE_REFR_BASEOBJECT)
    {
        // save baseForm->formID;
        // we don't because each player has it's own form id system
    }

    if (aChangeFlags & CHANGE_REFR_SCALE)
    {
        // So skyrim does some weird conversion shit here, we are going to do the same for now
        float fScale = scale;
        fScale /= 100.f;
        aWriter.WriteBytes((uint8_t*)&fScale, 4);
    }

    // So skyrim
    uint32_t extraFlags = 0xA6021C40;
    if (formType == Character)
        extraFlags = 0xA6061840;

    if (aChangeFlags & extraFlags)
    {
        // We have flags to save
    }

    if (aChangeFlags & (CHANGE_REFR_INVENTORY | CHANGE_REFR_LEVELED_INVENTORY))
    {
    }

    if (aChangeFlags & CHANGE_REFR_ANIMATION)
    {
        // do something with animations
        // get extradata 0x41
    }
}

#endif

ExtraTextDisplayData* ExtraTextDisplayData::Create(const char* acpName) noexcept
{
    // Made by hand like CommonLib does (ExtraTextDisplayData::SetName); the crashes it used to cause came from a fixed
    // address of another game version for its virtual table
    POINTER_SKYRIMSE(void*, s_vtable, 186855);
    auto* pText = static_cast<ExtraTextDisplayData*>(Memory::Allocate(sizeof(ExtraTextDisplayData)));
    std::memset(static_cast<void*>(pText), 0, sizeof(ExtraTextDisplayData));
    *reinterpret_cast<void**>(pText) = s_vtable.Get();
    new (&pText->DisplayName) BSFixedString(acpName);
    pText->usCustomNameLength = static_cast<uint16_t>(std::strlen(acpName));
    pText->iOwnerInstance = -2;
    pText->fTemperFactor = 1.f;
    return pText;
}

TESObjectREFR* TESObjectREFR::GetByHandle(uint32_t aHandle) noexcept
{
    TESObjectREFR* pResult = nullptr;

    using TGetRefrByHandle = void(uint32_t & aHandle, TESObjectREFR * &apResult);

    POINTER_SKYRIMSE(TGetRefrByHandle, s_getRefrByHandle, 17201);

    s_getRefrByHandle.Get()(aHandle, pResult);

    if (pResult)
        pResult->handleRefObject.DecRefHandle();

    return pResult;
}

BSPointerHandle<TESObjectREFR> TESObjectREFR::GetHandle() const noexcept
{
    TP_THIS_FUNCTION(TGetHandle, BSPointerHandle<TESObjectREFR>, const TESObjectREFR, BSPointerHandle<TESObjectREFR>* apResult);
    POINTER_SKYRIMSE(TGetHandle, s_getHandle, 19846);

    BSPointerHandle<TESObjectREFR> result{};
    TiltedPhoques::ThisCall(s_getHandle, this, &result);

    return result;
}

uint32_t* TESObjectREFR::GetNullHandle() noexcept
{
    POINTER_SKYRIMSE(uint32_t, s_nullHandle, 400312);

    return s_nullHandle.Get();
}

void TESObjectREFR::SetRotation(float aX, float aY, float aZ) noexcept
{
    TiltedPhoques::ThisCall(RealRotateX, this, aX);
    TiltedPhoques::ThisCall(RealRotateY, this, aY);
    TiltedPhoques::ThisCall(RealRotateZ, this, aZ);
}

void TESObjectREFR::SetLeveledCreature(TESActorBase* apOriginalBase, TESActorBase* apTemplateA) noexcept
{
    TP_THIS_FUNCTION(TSetLeveledCreature, void, TESObjectREFR, TESActorBase*, TESActorBase*);
    POINTER_SKYRIMSE(TSetLeveledCreature, s_SetLeveledCreature, 20231);
    TiltedPhoques::ThisCall(s_SetLeveledCreature, this, apOriginalBase, apTemplateA);
}

using TiltedPhoques::Serialization;

void TESObjectREFR::SaveAnimationVariables(AnimationVariables& aVariables) const noexcept
{
    const auto spManager = animationGraphHolder.GetAnimationGraphManagerPtr();
    if (spManager)
    {
        BSAnimationGraphManager* pManager = spManager.get();
        BSSpinLockGuard _{pManager->lock};

        if (pManager->animationGraphIndex < pManager->animationGraphs.size)
        {
            auto* pActor = Cast<Actor>(this);
            if (!pActor)
                return;

            const BShkbAnimationGraph* pGraph = nullptr;

            if (pActor->formID == 0x14)
                pGraph = pManager->animationGraphs.Get(0);
            else
                pGraph = pManager->animationGraphs.Get(pManager->animationGraphIndex);

            if (!pGraph)
                return;

            if (!pGraph->behaviorGraph || !pGraph->behaviorGraph->stateMachine || !pGraph->behaviorGraph->stateMachine->name)
                return;

            // Force third person graph to be used on player
            UpdateGraphDescriptorHash(pActor, pManager, pActor->formID == 0x14 ? 0 : -1);
            auto* pExtendedActor = pActor->GetExtension();

            auto pDescriptor = AnimationGraphDescriptorManager::Get().GetDescriptor(pExtendedActor->GraphDescriptorHash);

            // Modded behavior check if descriptor wasn't found
            if (!pDescriptor)
                pDescriptor = BehaviorVarPatch(pManager, pActor);

            if (!pDescriptor)
                return;

            const auto* pVariableSet = pGraph->behaviorGraph->animationVariables;

            if (!pVariableSet)
                return;

            aVariables.Booleans.assign(pDescriptor->BooleanLookUpTable.size(), false);
            aVariables.Floats.assign(pDescriptor->FloatLookupTable.size(), 0.f);
            aVariables.Integers.assign(pDescriptor->IntegerLookupTable.size(), 0);

            for (size_t i = 0; i < pDescriptor->BooleanLookUpTable.size(); ++i)
            {
                const auto idx = pDescriptor->BooleanLookUpTable[i];

                if (pVariableSet->size > idx && pVariableSet->data[idx] != 0)
                    aVariables.Booleans[i] = true;
            }

            for (size_t i = 0; i < pDescriptor->FloatLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->FloatLookupTable[i];

                if (pVariableSet->size > idx)
                    aVariables.Floats[i] = *reinterpret_cast<float*>(&pVariableSet->data[idx]);
            }

            for (size_t i = 0; i < pDescriptor->IntegerLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->IntegerLookupTable[i];

                if (pVariableSet->size > idx)
                    aVariables.Integers[i] = *reinterpret_cast<uint32_t*>(&pVariableSet->data[idx]);
            }
        }
    }
}

void TESObjectREFR::LoadAnimationVariables(const AnimationVariables& aVariables) const noexcept
{
    const auto spManager = animationGraphHolder.GetAnimationGraphManagerPtr();
    if (spManager)
    {
        BSAnimationGraphManager* pManager = spManager.get();
        BSSpinLockGuard _{pManager->lock};

        if (pManager->animationGraphIndex < pManager->animationGraphs.size)
        {
            const auto* pGraph = pManager->animationGraphs.Get(pManager->animationGraphIndex);

            if (!pGraph)
                return;

            if (!pGraph->behaviorGraph || !pGraph->behaviorGraph->stateMachine || !pGraph->behaviorGraph->stateMachine->name)
                return;

            auto* pActor = Cast<Actor>(this);
            if (!pActor)
                return;

            UpdateGraphDescriptorHash(pActor, pManager, -1);
            auto* pExtendedActor = pActor->GetExtension();

            auto pDescriptor = AnimationGraphDescriptorManager::Get().GetDescriptor(pExtendedActor->GraphDescriptorHash);

            // Modded behavior check if descriptor wasn't found
            if (!pDescriptor)
                pDescriptor = BehaviorVarPatch(pManager, pActor);

            if (!pDescriptor)
                return;

            const auto* pBehaviorGraph = pGraph->behaviorGraph;
            const auto* pVariableSet = pBehaviorGraph->animationVariables;

            if (!pVariableSet)
                return;

            // Never write into a variable whose word is an index: a wrong descriptor would turn the synced value into an
            // out-of-bounds index that Havok reads later, when it copies the variable to a bound node.
            for (size_t i = 0; i < pDescriptor->BooleanLookUpTable.size(); ++i)
            {
                const auto idx = pDescriptor->BooleanLookUpTable[i];

                if (pVariableSet->size > idx && pBehaviorGraph->IsWordVariable(idx))
                {
                    pVariableSet->data[idx] = aVariables.Booleans.size() > i ? aVariables.Booleans[i] : false;
                }
            }

            for (size_t i = 0; i < pDescriptor->FloatLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->FloatLookupTable[i];

                if (pVariableSet->size > idx && pBehaviorGraph->IsWordVariable(idx))
                {
                    *reinterpret_cast<float*>(&pVariableSet->data[idx]) = aVariables.Floats.size() > i ? aVariables.Floats[i] : 0.f;
                }
            }

            for (size_t i = 0; i < pDescriptor->IntegerLookupTable.size(); ++i)
            {
                const auto idx = pDescriptor->IntegerLookupTable[i];

                if (pVariableSet->size > idx && pBehaviorGraph->IsWordVariable(idx))
                {
                    *reinterpret_cast<uint32_t*>(&pVariableSet->data[idx]) = aVariables.Integers.size() > i ? aVariables.Integers[i] : 0;
                }
            }
        }
    }
}

uint32_t TESObjectREFR::GetCellId() const noexcept
{
    if (!parentCell)
        return 0;

    const auto* pWorldSpace = parentCell->worldspace;

    return pWorldSpace != nullptr ? pWorldSpace->formID : parentCell->formID;
}

TESWorldSpace* TESObjectREFR::GetWorldSpace() const noexcept
{
    auto* pParentCell = GetParentCellEx();
    if (pParentCell && !(pParentCell->cellFlags & 1))
        return pParentCell->worldspace;

    return nullptr;
}

ExtraDataList* TESObjectREFR::GetExtraDataList() noexcept
{
    return &extraData;
}

// Delete() should only be used on temporaries
void TESObjectREFR::Delete() const noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Delete);

    s_pDelete(this);
}

void TESObjectREFR::Disable() const noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Disable, bool);

    // No fading out: until that is done the game holds on to the reference, also when it's gone by then (see Enable)
    s_pDisable(this, false);
}

// Not the script function: that one leaves the work to a task that keeps coming back until the thing has faded in, and
// crashes when it was unloaded in between (0x17E8A8 below 0xA427A0, extra enemies when walking on, 25/12)
void TESObjectREFR::Enable() const noexcept
{
    const_cast<TESObjectREFR*>(this)->EnableImpl();
}

// Skyrim: MoveTo() can fail, causing the object to be deleted
void TESObjectREFR::MoveTo(TESObjectCELL* apCell, const NiPoint3& acPosition) const noexcept
{
    ScopedReferencesOverride recursionGuard;

    TP_THIS_FUNCTION(TInternalMoveTo, bool, const TESObjectREFR, uint32_t*&, TESObjectCELL*, TESWorldSpace*, const NiPoint3&, const NiPoint3&);

    POINTER_SKYRIMSE(TInternalMoveTo, s_internalMoveTo, 56626);

    TiltedPhoques::ThisCall(s_internalMoveTo, this, GetNullHandle(), apCell, apCell->worldspace, acPosition, rotation);
}

void TESObjectREFR::PayGold(int32_t aAmount) noexcept
{
    ScopedInventoryOverride _;
    PayGoldToContainer(nullptr, aAmount);
}

void TESObjectREFR::PayGoldToContainer(TESObjectREFR* pContainer, int32_t aAmount) noexcept
{
    TP_THIS_FUNCTION(TPayGoldToContainer, void, TESObjectREFR, TESObjectREFR*, int32_t);
    POINTER_SKYRIMSE(TPayGoldToContainer, s_payGoldToContainer, 37511);
    TiltedPhoques::ThisCall(s_payGoldToContainer, this, pContainer, aAmount);
}

Lock* TESObjectREFR::GetLock() const noexcept
{
    TP_THIS_FUNCTION(TGetLock, Lock*, const TESObjectREFR);
    POINTER_SKYRIMSE(TGetLock, realGetLock, 20223);

    return TiltedPhoques::ThisCall(realGetLock, this);
}

Lock* TESObjectREFR::CreateLock() noexcept
{
    TP_THIS_FUNCTION(TCreateLock, Lock*, TESObjectREFR);
    POINTER_SKYRIMSE(TCreateLock, realCreateLock, 20221);

    return TiltedPhoques::ThisCall(realCreateLock, this);
}

void TESObjectREFR::LockChange() noexcept
{
    TiltedPhoques::ThisCall(RealLockChange, this);
}

const float TESObjectREFR::GetHeight() noexcept
{
    auto boundMax = GetBoundMax();
    return boundMax.z - GetBoundMin().z;
}

TESObjectREFR::OpenState TESObjectREFR::GetOpenState() noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(TESObjectREFR::OpenState, ObjectReference, GetOpenState);

    return s_pGetOpenState(this);
}

ExtraContainerChanges::Data* TESObjectREFR::GetContainerChanges() const noexcept
{
    TP_THIS_FUNCTION(TGetContainterChanges, ExtraContainerChanges::Data*, const TESObjectREFR);

    POINTER_SKYRIMSE(TGetContainterChanges, s_getContainerChangs, 16040);

    return TiltedPhoques::ThisCall(s_getContainerChangs, this);
}

void TESObjectREFR::RemoveAllItems() noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, RemoveAllItems, TESObjectREFR*, bool, bool);

    ScopedEquipOverride equipOverride;

    s_pRemoveAllItems(this, nullptr, false, true);
}

TESContainer* TESObjectREFR::GetContainer() const noexcept
{
    TP_THIS_FUNCTION(TGetContainer, TESContainer*, const TESObjectREFR);

    POINTER_SKYRIMSE(TGetContainer, s_getContainer, 19702);

    return TiltedPhoques::ThisCall(s_getContainer, this);
}

int64_t TESObjectREFR::GetItemCountInInventory(TESForm* apItem) const noexcept
{
    int64_t count = GetContainer()->GetItemCount(apItem);

    auto* pContainerChanges = GetContainerChanges()->entries;
    for (auto pChange : *pContainerChanges)
    {
        if (pChange && pChange->form)
        {
            if (pChange->form->formID == apItem->formID)
            {
                count += pChange->count;
                break;
            }
        }
    }

    return count;
}

TESObjectCELL* TESObjectREFR::GetParentCellEx() const noexcept
{
    return parentCell ? parentCell : GetSaveParentCell();
}

void TESObjectREFR::GetItemFromExtraData(Inventory::Entry& arEntry, ExtraDataList* apExtraDataList) noexcept
{
    auto& modSystem = World::Get().GetModSystem();

    if (ExtraCount* pExtraCount = Cast<ExtraCount>(apExtraDataList->GetByType(ExtraDataType::Count)))
    {
        arEntry.Count = pExtraCount->count;
    }

    if (ExtraCharge* pExtraCharge = Cast<ExtraCharge>(apExtraDataList->GetByType(ExtraDataType::Charge)))
    {
        arEntry.ExtraCharge = pExtraCharge->fCharge;
    }

    if (ExtraEnchantment* pExtraEnchantment = Cast<ExtraEnchantment>(apExtraDataList->GetByType(ExtraDataType::Enchantment)))
    {
        TP_ASSERT(pExtraEnchantment->pEnchantment, "Null enchantment in ExtraEnchantment");

        modSystem.GetServerModId(pExtraEnchantment->pEnchantment->formID, arEntry.ExtraEnchantId);

        if (pExtraEnchantment->pEnchantment->formID & 0xFF000000)
        {
            for (EffectItem* pEffectItem : pExtraEnchantment->pEnchantment->listOfEffects)
            {
                TP_ASSERT(pEffectItem, "pEffectItem is null.");
                if (!pEffectItem)
                    continue;

                Inventory::EffectItem effect;
                effect.Magnitude = pEffectItem->data.fMagnitude;
                effect.Area = pEffectItem->data.iArea;
                effect.Duration = pEffectItem->data.iDuration;
                effect.RawCost = pEffectItem->fRawCost;
                modSystem.GetServerModId(pEffectItem->pEffectSetting->formID, effect.EffectId);
                arEntry.EnchantData.Effects.push_back(effect);
            }

            uint32_t objectId = modSystem.GetGameId(arEntry.BaseId);
            TESForm* pObject = TESForm::GetById(objectId);
            if (pObject)
                arEntry.EnchantData.IsWeapon = pObject->formType == FormType::Weapon;
        }

        arEntry.ExtraEnchantCharge = pExtraEnchantment->usCharge;
        arEntry.ExtraEnchantRemoveUnequip = pExtraEnchantment->bRemoveOnUnequip;
    }

    if (ExtraHealth* pExtraHealth = Cast<ExtraHealth>(apExtraDataList->GetByType(ExtraDataType::Health)))
    {
        arEntry.ExtraHealth = pExtraHealth->fHealth;
    }

    if (ExtraPoison* pExtraPoison = Cast<ExtraPoison>(apExtraDataList->GetByType(ExtraDataType::Poison)))
    {
        TP_ASSERT(pExtraPoison->pPoison, "Null poison in ExtraPoison");
        if (pExtraPoison && pExtraPoison->pPoison)
        {
            modSystem.GetServerModId(pExtraPoison->pPoison->formID, arEntry.ExtraPoisonId);
            arEntry.ExtraPoisonCount = pExtraPoison->uiCount;
            if (pExtraPoison->pPoison->IsTemporary())
            {
                Inventory::Entry poison{};
                AlchemyItem::Describe(pExtraPoison->pPoison, poison);
                arEntry.PoisonEffects = poison.EnchantData.Effects;
            }
        }
    }

    if (ExtraSoul* pExtraSoul = Cast<ExtraSoul>(apExtraDataList->GetByType(ExtraDataType::Soul)))
    {
        arEntry.ExtraSoulLevel = (int32_t)pExtraSoul->cSoul;
    }

    // Only a name the player gave it (-2): for the rest the game puts one together itself ("Iron Sword (Fine)")
    if (const auto* pText = Cast<ExtraTextDisplayData>(apExtraDataList->GetByType(ExtraDataType::TextDisplayData)))
    {
        if (pText->iOwnerInstance == -2 && pText->DisplayName.AsAscii() && pText->usCustomNameLength > 0)
            arEntry.CustomName = std::string(pText->DisplayName.AsAscii()).substr(0, std::min<size_t>(pText->usCustomNameLength, 200)).c_str();
    }

    arEntry.ExtraWorn = apExtraDataList->Contains(ExtraDataType::Worn);
    arEntry.ExtraWornLeft = apExtraDataList->Contains(ExtraDataType::WornLeft);

    arEntry.IsQuestItem = apExtraDataList->HasQuestObjectAlias();
}

ExtraDataList* TESObjectREFR::GetExtraDataFromItem(const Inventory::Entry& arEntry) noexcept
{
    auto& modSystem = World::Get().GetModSystem();

    ExtraDataList* pExtraDataList = nullptr;

    if (!arEntry.ContainsExtraData())
        return pExtraDataList;

    pExtraDataList = ExtraDataList::New();

    if (arEntry.ExtraCharge > 0.f)
    {
        pExtraDataList->SetChargeData(arEntry.ExtraCharge);
    }

    if (arEntry.ExtraEnchantId != 0)
    {
        EnchantmentItem* pEnchantment = nullptr;
        if (arEntry.ExtraEnchantId.ModId == 0xFFFFFFFF)
        {
            pEnchantment = EnchantmentItem::Create(arEntry.EnchantData);
        }
        else
        {
            uint32_t enchantId = modSystem.GetGameId(arEntry.ExtraEnchantId);
            pEnchantment = Cast<EnchantmentItem>(TESForm::GetById(enchantId));
        }

        TP_ASSERT(pEnchantment, "No Enchantment created or found.");

        pExtraDataList->SetEnchantmentData(pEnchantment, arEntry.ExtraEnchantCharge, arEntry.ExtraEnchantRemoveUnequip);
    }

    if (arEntry.ExtraPoisonId != 0)
    {
        // A home-made one gets made again from its effects: the number it has in the other game means something else here
        AlchemyItem* pPoison = nullptr;
        if (arEntry.ExtraPoisonId.ModId == 0xFFFFFFFF)
        {
            Inventory::EnchantmentData poison{};
            poison.IsWeapon = true;
            poison.Effects = arEntry.PoisonEffects;
            if (!poison.Effects.empty())
                pPoison = AlchemyItem::Create(poison);
        }
        else
            pPoison = Cast<AlchemyItem>(TESForm::GetById(modSystem.GetGameId(arEntry.ExtraPoisonId)));
        if (pPoison)
        {
            pExtraDataList->SetPoison(pPoison, arEntry.ExtraPoisonCount);
        }
    }

    if (arEntry.ExtraHealth > 0.f)
    {
        pExtraDataList->SetHealth(arEntry.ExtraHealth);
    }

    if (arEntry.ExtraSoulLevel > 0 && arEntry.ExtraSoulLevel <= 5)
    {
        pExtraDataList->SetSoulData(static_cast<SOUL_LEVEL>(arEntry.ExtraSoulLevel));
    }

    if (arEntry.ExtraWorn)
    {
        pExtraDataList->SetWorn(false);
    }

    if (arEntry.ExtraWornLeft)
    {
        pExtraDataList->SetWorn(true);
    }

    if (!arEntry.CustomName.empty())
    {
        pExtraDataList->Add(ExtraDataType::TextDisplayData, ExtraTextDisplayData::Create(arEntry.CustomName.c_str()));
    }

    if (pExtraDataList->data == nullptr)
    {
        Memory::Delete(pExtraDataList->bitfield);
        Memory::Delete(pExtraDataList);
        pExtraDataList = nullptr;
    }

    return pExtraDataList;
}

ExtraDataList* TESObjectREFR::FindExtraData(const TESForm* apBase, const Inventory::Entry& acEntry) noexcept
{
    for (auto* pGameEntry : *GetContainerChanges()->entries)
    {
        if (!pGameEntry || pGameEntry->form != apBase || !pGameEntry->dataList)
            continue;
        for (ExtraDataList* pExtraDataList : *pGameEntry->dataList)
        {
            if (!pExtraDataList)
                continue;
            Inventory::Entry item{};
            GetItemFromExtraData(item, pExtraDataList);
            if (item.IsExtraDataEquals(acEntry))
                return pExtraDataList;
        }
    }
    return nullptr;
}

Inventory TESObjectREFR::GetInventory() const noexcept
{
    return GetInventory([](TESForm& aForm) { return true; });
}

Inventory TESObjectREFR::GetInventory(std::function<bool(TESForm&)> aFilter) const noexcept
{
    auto& modSystem = World::Get().GetModSystem();
    Inventory inventory{};

    if (TESContainer* pBaseContainer = GetContainer())
    {
        for (int i = 0; i < pBaseContainer->count; i++)
        {
            TESContainer::Entry* pGameEntry = pBaseContainer->entries[i];
            if (!pGameEntry || !pGameEntry->form)
            {
                spdlog::warn("Entry or form for inventory item is null.");
                continue;
            }

            // The loot list itself: the game already rolled it, and what came out is in the container changes. Sent along,
            // it would be rolled again in the other games, so every chest held something else for the second player.
            if (pGameEntry->form->formType == FormType::LeveledItem || !aFilter(*pGameEntry->form))
                continue;

            Inventory::Entry entry;
            modSystem.GetServerModId(pGameEntry->form->formID, entry.BaseId);
            entry.Count = pGameEntry->count;

            inventory.Entries.push_back(std::move(entry));
        }
    }

    Inventory extraInventory{};

    auto pExtraContChangesEntries = GetContainerChanges()->entries;
    for (auto pGameEntry : *pExtraContChangesEntries)
    {
        if (!pGameEntry)
            continue;

        if (!pGameEntry->form || pGameEntry->form->formType == FormType::LeveledItem || !aFilter(*pGameEntry->form))
            continue;

        Inventory::Entry entry{};
        modSystem.GetServerModId(pGameEntry->form->formID, entry.BaseId);
        entry.Count = pGameEntry->count;
        AlchemyItem::Describe(pGameEntry->form, entry);

        for (ExtraDataList* pExtraDataList : *pGameEntry->dataList)
        {
            if (!pExtraDataList)
                continue;

            Inventory::Entry innerEntry;
            innerEntry.BaseId = entry.BaseId;
            innerEntry.Count = 1;
            innerEntry.EnchantData = entry.EnchantData;

            GetItemFromExtraData(innerEntry, pExtraDataList);

            entry.Count -= innerEntry.Count;

            extraInventory.Entries.push_back(std::move(innerEntry));
        }

        if (entry.Count != 0)
            extraInventory.Entries.push_back(std::move(entry));
    }

    spdlog::debug("ExtraInventory count: {}", extraInventory.Entries.size());

    Inventory minimizedExtraInventory{};

    for (auto& entry : extraInventory.Entries)
    {
        auto duplicate = std::find_if(minimizedExtraInventory.Entries.begin(), minimizedExtraInventory.Entries.end(), [entry](const Inventory::Entry& newEntry) { return newEntry.CanBeMerged(entry); });

        if (duplicate == std::end(minimizedExtraInventory.Entries))
        {
            minimizedExtraInventory.Entries.push_back(entry);
            continue;
        }

        duplicate->Count += entry.Count;
    }

    spdlog::debug("MinExtraInventory count: {}", minimizedExtraInventory.Entries.size());

    for (auto& entry : minimizedExtraInventory.Entries)
    {
        if (entry.ContainsExtraData())
            continue;

        auto duplicate = std::find_if(inventory.Entries.begin(), inventory.Entries.end(), [entry](const Inventory::Entry& newEntry) { return newEntry.CanBeMerged(entry); });

        if (duplicate == std::end(inventory.Entries))
            continue;

        entry.Count += duplicate->Count;
        duplicate->Count = 0;
    }

    spdlog::debug("MinExtraInventory count after: {}", minimizedExtraInventory.Entries.size());

    inventory.Entries.insert(inventory.Entries.end(), minimizedExtraInventory.Entries.begin(), minimizedExtraInventory.Entries.end());

    spdlog::debug("Inventory count before: {}", inventory.Entries.size());

    inventory.RemoveByFilter([](const auto& entry) { return entry.Count == 0; });

    spdlog::debug("Inventory count after: {}", inventory.Entries.size());

    return inventory;
}

Inventory TESObjectREFR::GetArmor() const noexcept
{
    return GetInventory([](TESForm& aForm) { return aForm.formType == FormType::Armor; });
}

Inventory TESObjectREFR::GetWornArmor() const noexcept
{
    Inventory wornArmor = GetArmor();
    wornArmor.RemoveByFilter([](const auto& entry) { return !entry.IsWorn(); });
    return wornArmor;
}

bool TESObjectREFR::IsItemInInventory(uint32_t aFormID) const noexcept
{
    Inventory inventory = GetInventory([aFormID](TESForm& aForm) { return aForm.formID == aFormID; });
    return !inventory.Entries.empty();
}

void TESObjectREFR::SetInventory(const Inventory& aInventory) noexcept
{
    spdlog::debug("Setting inventory for {:X}", formID);

    ScopedInventoryOverride _;

    // The outfit stays on: without the game's own mark on it, the game hands out another one when the actor loads
    Vector<std::pair<GameId, int32_t>> stayed;
    if (formType == Actor::Type)
    {
        const ModSystem& modSystem = World::Get().GetModSystem();
        for (auto* pGameEntry : *GetContainerChanges()->entries)
        {
            if (!pGameEntry || !pGameEntry->form || !pGameEntry->dataList)
                continue;
            GameId id{};
            modSystem.GetServerModId(pGameEntry->form->formID, id);
            if (std::none_of(aInventory.Entries.begin(), aInventory.Entries.end(), [&](const Inventory::Entry& acEntry) { return acEntry.BaseId == id && acEntry.IsWorn(); }))
                continue;
            for (ExtraDataList* pExtraDataList : *pGameEntry->dataList)
            {
                if (pExtraDataList && pExtraDataList->Contains(ExtraDataType::OutfitItem) && pExtraDataList->Contains(ExtraDataType::Worn))
                {
                    stayed.push_back({id, 1});
                    break;
                }
            }
        }
    }
    if (stayed.empty())
        RemoveAllItems();
    const auto cOutfit = stayed;

    // That leaves some behind: the outfit, and what a quest gave to a follower. Added again each time, Lydia had one more
    // suit of armor and 48 more arrows after every door.
    for (Inventory::Entry& entry : GetInventory().Entries)
    {
        if (entry.IsWorn() && entry.Count == 1 && std::any_of(cOutfit.begin(), cOutfit.end(), [&](const auto& acPiece) { return acPiece.first == entry.BaseId; }))
            continue;
        if (entry.IsQuestItem)
        {
            stayed.push_back({entry.BaseId, entry.Count});
            continue;
        }
        entry.Count = -entry.Count;
        if (entry.Count < 0)
            AddOrRemoveItem(entry, true);
    }

    // Worn first, that's the piece of the outfit that stayed
    Vector<Inventory::Entry> entries = aInventory.Entries;
    std::stable_partition(entries.begin(), entries.end(), [](const Inventory::Entry& acEntry) { return acEntry.IsWorn(); });
    for (Inventory::Entry& entry : entries)
    {
        for (auto& [baseId, count] : stayed)
        {
            if (baseId != entry.BaseId || entry.Count <= 0)
                continue;
            const int32_t cSame = std::min(count, entry.Count);
            entry.Count -= cSame;
            count -= cSame;
        }
        if (entry.Count != 0)
            AddOrRemoveItem(entry, true);
    }
    if (Actor* pActor = Cast<Actor>(this))
        pActor->DropStaleHands();
}

Vector<uint32_t> TESObjectREFR::RemoveNonQuestItems(Inventory& aCurrentInventory) noexcept
{
    ScopedEquipOverride equipOverride_;

    Vector<uint32_t> questEntries{};

    auto& modSystem = World::Get().GetModSystem();

    for (auto& entry : aCurrentInventory.Entries)
    {
        if (entry.IsQuestItem)
        {
            uint32_t gameId = modSystem.GetGameId(entry.BaseId);
            questEntries.emplace_back(gameId);
            continue;
        }

        if (entry.Count <= 0)
            continue;

        entry.Count = -entry.Count;
        AddOrRemoveItem(entry, true);
    }

    return questEntries;
}

void TESObjectREFR::SetInventoryRetainingQuestItems(Inventory& aCurrentInventory, const Inventory& acSourceInventory) noexcept
{
    spdlog::debug("Setting inventory for {:X}", formID);

    ScopedInventoryOverride _;

    // Remove all non-quest items first
    Vector<uint32_t> questItemIds = RemoveNonQuestItems(aCurrentInventory);
    auto& modSystem = World::Get().GetModSystem();

    for (const auto& entry : acSourceInventory.Entries)
    {
        uint32_t gameId = modSystem.GetGameId(entry.BaseId);

        // If the item is not in the list of quest items, add it
        if (std::find(questItemIds.begin(), questItemIds.end(), gameId) == questItemIds.end())
        {
            if (entry.Count != 0)
                AddOrRemoveItem(entry, true);
        }
    }
}

bool IsGivingItem() noexcept
{
    return s_givingItem != 0;
}

void TESObjectREFR::AddOrRemoveItem(const Inventory::Entry& arEntry, bool aIsSettingInventory) noexcept
{
    const ScopedGiving cGiving(this == PlayerCharacter::Get());
    ModSystem& modSystem = World::Get().GetModSystem();

    uint32_t objectId = modSystem.GetGameId(arEntry.BaseId);
    TESBoundObject* pObject = Cast<TESBoundObject>(TESForm::GetById(objectId));
    if (arEntry.BaseId.ModId == std::numeric_limits<uint32_t>::max() && !arEntry.ExtraEnchantId && !arEntry.EnchantData.Effects.empty())
        pObject = AlchemyItem::Create(arEntry.EnchantData); // home-made, possibly in someone else's game
    if (!pObject)
    {
        spdlog::warn("{}: Object to add not found, {:X}:{:X}.", __FUNCTION__, arEntry.BaseId.ModId, arEntry.BaseId.BaseId);
        return;
    }
    // Contents kept by an older version still have loot lists in them
    if (aIsSettingInventory && pObject->formType == FormType::LeveledItem)
        return;

    // The player's own clothes go on the way the menu does it: this very piece (there may be more of the same), and not
    // forced, because the game never lets go of a forced one, not for other clothes either (25/12)
    if (this == PlayerCharacter::Get() && arEntry.Count > 0 && (arEntry.ExtraWorn || arEntry.ExtraWornLeft))
    {
        Inventory::Entry bare = arEntry;
        bare.ExtraWorn = bare.ExtraWornLeft = false;
        ExtraDataList* pBare = GetExtraDataFromItem(bare);
        AddObjectToContainer(pObject, pBare, arEntry.Count, nullptr);
        // Next to an equal one that's already there, the game only counts up and frees the list it was given (16053)
        if (pBare)
            pBare = FindExtraData(pObject, bare);
        const auto& objects = DefaultObjectManager::Get();
        EquipManager::Get()->Equip(PlayerCharacter::Get(), pObject, pBare, arEntry.Count, arEntry.ExtraWorn ? objects.rightEquipSlot : objects.leftEquipSlot, false, false, false, false);
        return;
    }

    ExtraDataList* pExtraDataList = GetExtraDataFromItem(arEntry);

    if (arEntry.Count > 0)
    {
        bool isWorn = false;
        bool isWornLeft = false;
        if (pExtraDataList)
        {
            isWorn = pExtraDataList->Contains(ExtraDataType::Worn);
            isWornLeft = pExtraDataList->Contains(ExtraDataType::WornLeft);
        }

        spdlog::debug("Adding item {:X}, count {}", pObject->formID, arEntry.Count);
        AddObjectToContainer(pObject, pExtraDataList, arEntry.Count, nullptr);

        // TODO: check Actor cast first?
        if (isWorn)
            EquipManager::Get()->Equip(Cast<Actor>(this), pObject, nullptr, arEntry.Count, DefaultObjectManager::Get().rightEquipSlot, false, true, false, false);
        else if (isWornLeft)
            EquipManager::Get()->Equip(Cast<Actor>(this), pObject, nullptr, arEntry.Count, DefaultObjectManager::Get().leftEquipSlot, false, true, false, false);
    }
    else if (arEntry.Count < 0)
    {
        spdlog::debug("Removing item {:X}, count {}", pObject->formID, -arEntry.Count);
        RemoveItem(pObject, -arEntry.Count, ITEM_REMOVE_REASON::kRemove, pExtraDataList, nullptr);
    }

    // TODO(cosideci): this is still flawed. Adding the refr to the quest leader is hard.
    // It is still recommended that the quest leader loots all quest items.
    if (arEntry.IsQuestItem && arEntry.Count > 0 && !aIsSettingInventory)
    {
        PlayerCharacter* pPlayer = PlayerCharacter::Get();

        if (!pPlayer->IsItemInInventory(objectId))
        {
            Actor* pActor = Cast<Actor>(this);
            if (pActor && pActor->GetExtension()->IsRemotePlayer())
                pPlayer->AddOrRemoveItem(arEntry);
        }
    }

    UpdateItemList(nullptr);
}

void TESObjectREFR::UpdateItemList(TESForm* pUnkForm) noexcept
{
    TP_THIS_FUNCTION(TUpdateItemList, void, TESObjectREFR, TESForm*);
    POINTER_SKYRIMSE(TUpdateItemList, updateItemList, 52849);
    TiltedPhoques::ThisCall(updateItemList, this, pUnkForm);
}

bool TESObjectREFR::Activate(TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* aObjectToGet, int32_t aCount, char aDefaultProcessing) noexcept
{
    ScopedActivateOverride _;

    return TiltedPhoques::ThisCall(RealActivate, this, apActivator, aUnk1, aObjectToGet, aCount, aDefaultProcessing);
}

void TESObjectREFR::EnableImpl() noexcept
{
    TP_THIS_FUNCTION(TEnableImpl, void, TESObjectREFR, bool aResetInventory);

    POINTER_SKYRIMSE(TEnableImpl, s_enable, 19800);

    TiltedPhoques::ThisCall(s_enable, this, false);
}

uint32_t TESObjectREFR::GetAnimationVariableInt(BSFixedString* apVariableName) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(uint32_t, ObjectReference, GetAnimationVariableInt, BSFixedString*);

    return s_pGetAnimationVariableInt(this, apVariableName);
}

static thread_local bool s_cancelAnimationWaitEvent = false;

bool TESObjectREFR::PlayAnimationAndWait(BSFixedString* apAnimation, BSFixedString* apEventName) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(bool, ObjectReference, PlayAnimationAndWait, BSFixedString*, BSFixedString*);

    s_cancelAnimationWaitEvent = true;
    bool result = s_pPlayAnimationAndWait(this, apAnimation, apEventName);
    s_cancelAnimationWaitEvent = false;
    return result;
}

#define OBJECT_ANIM_SYNC 0

bool TP_MAKE_THISCALL(HookPlayAnimationAndWait, void, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apAnimation, BSFixedString* apEventName)
{
    spdlog::debug("Animation: {}, EventName: {}", apAnimation->AsAscii(), apEventName->AsAscii());

#if OBJECT_ANIM_SYNC
    if (!s_cancelAnimationWaitEvent && (apSelf->formID < 0xFF000000))
        World::Get().GetRunner().Trigger(ScriptAnimationEvent(apSelf->formID, apAnimation->AsAscii(), apEventName->AsAscii()));
#endif

    return TiltedPhoques::ThisCall(RealPlayAnimationAndWait, apThis, auiStackID, apSelf, apAnimation, apEventName);
}

static thread_local bool s_cancelAnimationEvent = false;

bool TESObjectREFR::PlayAnimation(BSFixedString* apEventName) noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(bool, ObjectReference, PlayAnimation, BSFixedString*);

    s_cancelAnimationEvent = true;
    bool result = s_pPlayAnimation(this, apEventName);
    s_cancelAnimationEvent = false;
    return result;
}

bool TESObjectREFR::SendAnimationEvent(BSFixedString* apEventName) noexcept
{
    return animationGraphHolder.SendAnimationEvent(apEventName);
}

bool TP_MAKE_THISCALL(HookPlayAnimation, void, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apEventName)
{
    spdlog::debug("EventName: {}", apEventName->AsAscii());

#if OBJECT_ANIM_SYNC
    if (!s_cancelAnimationEvent && (apSelf->formID < 0xFF000000))
        World::Get().GetRunner().Trigger(ScriptAnimationEvent(apSelf->formID, String{}, apEventName->AsAscii()));
#endif

    return TiltedPhoques::ThisCall(RealPlayAnimation, apThis, auiStackID, apSelf, apEventName);
}

bool TP_MAKE_THISCALL(HookActivate, TESObjectREFR, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing)
{
    Actor* pActivator = Cast<Actor>(apActivator);

    if (pActivator && pActivator == PlayerCharacter::Get())
    {
        // A jail's chest gives only their own things back. Nobody mounts with tied hands, and a cart's horse isn't ridden
        if (PrisonService::OnActivate(apThis))
            return true;
        if (const Actor* pTarget = Cast<Actor>(apThis); pTarget && pTarget->IsMount() && (ShackleService::IsSeated(pTarget) || ShackleService::IsBound(pActivator->formID)))
            return true;
    }

    // Somebody who is to die can be spared
    if (pActivator && pActivator == PlayerCharacter::Get() && ExecutionService::IsCondemned(apThis))
    {
        World::Get().GetRunner().Queue([cId = apThis->formID]() { World::Get().ctx().at<ExecutionService>().OnCondemned(cId); });
        return true;
    }

    // Hands bound by a patrol, and the officer listens: this is the last word (NpcSteel.inl)
    if (pActivator && pActivator == PlayerCharacter::Get() && NpcTalkService::HearsLastWord(apThis->formID))
    {
        World::Get().GetRunner().Queue([cId = apThis->formID]() { World::Get().ctx().at<NpcTalkService>().OnLastWord(cId); });
        return true;
    }

    // The block of a city isn't a seat, see ExecutionService
    if (pActivator && pActivator == PlayerCharacter::Get() && ExecutionService::IsBlock(apThis))
    {
        World::Get().GetRunner().Queue([]() { World::Get().ctx().at<ExecutionService>().OnBlock(); });
        return true;
    }

    // Shared world: another player can't be talked to, but they can be given things
    if (pActivator && pActivator == PlayerCharacter::Get() && apThis->formType == Actor::Type && static_cast<Actor*>(apThis)->GetExtension()->IsRemotePlayer())
    {
        World::Get().GetRunner().Queue([formId = apThis->formID]() { World::Get().ctx().at<WorldActorsService>().OpenGiveMenu(formId); });
        return true;
    }

    // The gates of cities are the guards' business
    if (const auto cAnswer = GateService::OnActivate(apThis, pActivator); cAnswer == GateService::Answer::kDone)
        return true;
    else if (cAnswer == GateService::Answer::kGame)
        return TiltedPhoques::ThisCall(RealActivate, apThis, apActivator, aUnk1, apObjectToGet, aCount, aDefaultProcessing);

    // Exclude books from activation since only reading them removes them from the cell
    // Note: Books are now unsynced 
    if (pActivator && pActivator == PlayerCharacter::Get() && apThis->baseForm->formType == FormType::Book && !apThis->IsTemporary())
        World::Get().GetRunner().Queue([formId = apThis->formID]() { World::Get().ctx().at<WorldMarksService>().OnBookOpened(formId); });
    if (pActivator && apThis->baseForm->formType != FormType::Book && !WorldMarksService::IsApplying())
    {
        auto openState = TESObjectREFR::kNone;
        // Doors, and activators: levers stay the way they were put
        if (apThis->baseForm->formType == FormType::Door || static_cast<int>(apThis->baseForm->formType) == 24)
            openState = apThis->GetOpenState();

        World::Get().GetRunner().Trigger(
            ActivateEvent(apThis, pActivator, apObjectToGet, aCount, aDefaultProcessing, aUnk1, openState)
        );
    }

    return TiltedPhoques::ThisCall(RealActivate, apThis, apActivator, aUnk1, apObjectToGet, aCount, aDefaultProcessing);
}

void TP_MAKE_THISCALL(HookAddInventoryItem, TESObjectREFR, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner)
{
    if (!ScopedInventoryOverride::IsOverriden())
    {
        auto& modSystem = World::Get().GetModSystem();

        Inventory::Entry item{};
        modSystem.GetServerModId(apItem->formID, item.BaseId);
        item.Count = aCount;
        AlchemyItem::Describe(apItem, item);

        if (apExtraData)
            apThis->GetItemFromExtraData(item, apExtraData);

        QueueReferenceInventoryChange(InventoryChangeEvent(apThis->formID, std::move(item)), apOldOwner);
    }

    spdlog::debug("Adding inventory item {:X} to {:X}", apItem->formID, apThis->formID);

    const BelongingsAtOnce cAtOnce(apThis, apItem, "adding");
    TiltedPhoques::ThisCall(RealAddInventoryItem, apThis, apItem, apExtraData, aCount, apOldOwner);
}

BSPointerHandle<TESObjectREFR>*
TP_MAKE_THISCALL(HookRemoveInventoryItem, TESObjectREFR, BSPointerHandle<TESObjectREFR>* apResult, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, const NiPoint3* apRotate)
{
    // Onto the ground, and not through Actor::DropObject (that one sets the override, see HookDropObject)
    Actor* pDropper = aReason == ITEM_REMOVE_REASON::kDropping && !apMoveToRef && !ScopedInventoryOverride::IsOverriden() ? Cast<Actor>(apThis) : nullptr;
    if (pDropper && !WorldDropsService::IsSharing())
        pDropper = nullptr;
    if (pDropper && pDropper->GetExtension()->IsRemote())
    {
        apResult->handle.iBits = 0;
        return apResult;
    }
    Inventory::Entry dropped{};

    if (!ScopedInventoryOverride::IsOverriden())
    {
        auto& modSystem = World::Get().GetModSystem();

        Inventory::Entry item{};
        modSystem.GetServerModId(apItem->formID, item.BaseId);
        AlchemyItem::Describe(apItem, item);

        if (apExtraList)
        {
            ScopedExtraDataOverride _;
            apThis->GetItemFromExtraData(item, apExtraList);
        }

        item.Count = -aCount;
        dropped = item;
        dropped.Count = aCount;

        if (apMoveToRef && aCount > 0 && apThis == PlayerCharacter::Get() && apMoveToRef->formType == Actor::Type && static_cast<Actor*>(apMoveToRef)->GetExtension()->IsRemotePlayer())
            World::Get().GetRunner().Queue([formId = apMoveToRef->formID, item]() { World::Get().ctx().at<WorldActorsService>().OnItemGiven(formId, item); });
        else if (apMoveToRef && aCount > 0 && apThis == PlayerCharacter::Get() && apMoveToRef->formType == Actor::Type) // an NPC
            World::Get().GetRunner().Queue([formId = apMoveToRef->formID, itemId = apItem->formID, dropped]() { World::Get().ctx().at<NpcTalkService>().OnHanded(formId, itemId, dropped); });

        QueueReferenceInventoryChange(InventoryChangeEvent(apThis->formID, std::move(item)), apMoveToRef);
    }

    spdlog::debug("Removing inventory item {:X} from {:X}", apItem->formID, apThis->formID);

    ScopedEquipOverride _;

    const BelongingsAtOnce cAtOnce(apThis, apItem, "taking");
    auto* pResult = TiltedPhoques::ThisCall(RealRemoveInventoryItem, apThis, apResult, apItem, aCount, aReason, apExtraList, apMoveToRef, apDropLoc, apRotate);
    if (pDropper)
        WorldDropsService::Dropped(pDropper, std::move(dropped), TESObjectREFR::GetByHandle(apResult->handle.iBits));
    return pResult;
}

namespace
{
// The extra data that went away in the middle of a removal. Only while that removal runs, the address can be somebody else's later.
thread_local const ExtraDataList* s_pTakenOffAndGone = nullptr;
thread_local uint32_t s_removalsRunning = 0;

struct RemovalRuns
{
    RemovalRuns() noexcept { ++s_removalsRunning; }
    ~RemovalRuns() noexcept
    {
        if (--s_removalsRunning == 0)
            s_pTakenOffAndGone = nullptr;
    }
};

// Only compares addresses, the extra data itself may be gone already
bool IsStillWithItem(const TESObjectREFR* apOwner, const TESForm* apItem, const ExtraDataList* apExtraList) noexcept
{
    constexpr uint32_t kMostNodes = 100'000;

    const auto* pChanges = apOwner->GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return false;
    for (const auto* pGameEntry : *pChanges->entries)
    {
        if (!pGameEntry || pGameEntry->form != apItem || !pGameEntry->dataList)
            continue;
        uint32_t nodes = 0;
        for (const auto* pNode = &pGameEntry->dataList->entry; pNode && ++nodes < kMostNodes; pNode = pNode->next)
        {
            if (pNode->data == apExtraList)
                return true;
        }
    }
    return false;
}
} // namespace

// Takes something off somebody who is far away. Skyrim always says "its extra data is still there" here, even when taking it off
// deleted it, and the removal around it then deletes it once more ("freed twice: 32 bytes", 28/12 10:41).
bool TP_MAKE_THISCALL(HookTakeOffFarAway, TESObjectREFR, TESBoundObject* apItem, int32_t aCount, ExtraDataList* apExtraList)
{
    // Where the removal takes "false" for "it's gone". At the other place it would leave the item where it is.
    static const VersionDbPtr<uint8_t> s_removal(16059);
    const bool cTakesAnswer = static_cast<const uint8_t*>(_ReturnAddress()) == static_cast<const uint8_t*>(s_removal.GetPtr()) + 0x2844;

    const bool cWasThere = apExtraList && IsStillWithItem(apThis, apItem, apExtraList);
    const bool cResult = TiltedPhoques::ThisCall(RealTakeOffFarAway, apThis, apItem, aCount, apExtraList);
    if (!cWasThere || IsStillWithItem(apThis, apItem, apExtraList))
        return cResult;

    static std::atomic<uint32_t> s_count{0};
    if (const uint32_t cCount = ++s_count; cCount <= 10 || cCount % 100 == 0)
        spdlog::info("Taking {:X} off {:X} deleted its extra data, Skyrim would have done that twice ({} so far)", apItem->formID, apThis->formID, cCount);
    s_pTakenOffAndGone = apExtraList;
    return cTakesAnswer ? false : cResult;
}

// The game's removal never ends when an item has an empty node in its list of extra data: it turns back to the start there, still
// looking for the list it was told to take (a guard's arrows, 27/12 19:51)
BSPointerHandle<TESObjectREFR>*
TP_MAKE_THISCALL(HookTakeOut, ExtraContainerChanges::Data, BSPointerHandle<TESObjectREFR>* apResult, TESObjectREFR* apOwner, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, const NiPoint3* apRotate)
{
    constexpr uint32_t kMostNodes = 100'000; // more than that is a circle

    if (apExtraList && apExtraList == s_pTakenOffAndGone)
        apExtraList = nullptr;
    const RemovalRuns cRuns;

    // Extra data that was deleted before. Skyrim would see that there's nothing in it, take it off the item's list, delete it once
    // more ("freed twice: 32 bytes", 28/12 12:41) and go on as if it had been given none.
    ExtraDataList* const pGone = MemoryGuard::WasFreed(apExtraList) ? apExtraList : nullptr;
    if (pGone)
    {
        MemoryGuard::NoteUse(pGone, "taking out");
        static std::atomic<uint32_t> s_count{0};
        if (const uint32_t cCount = ++s_count; cCount <= 10 || cCount % 100 == 0)
            spdlog::info("Taking {} of {:X} out of {:X} (reason {}): its extra data was gone already ({} so far)", aCount, apItem ? apItem->formID : 0, apOwner ? apOwner->formID : 0, static_cast<int>(aReason), cCount);
        apExtraList = nullptr;
    }

    if (apThis->entries)
    {
        for (auto* pGameEntry : *apThis->entries)
        {
            if (!pGameEntry || pGameEntry->form != apItem || !pGameEntry->dataList)
                continue;

            // The empty ones aren't freed: sixteen bytes, and somebody else may be looking at them
            auto& first = pGameEntry->dataList->entry;
            uint32_t empty = 0, nodes = 0;
            if (pGone)
            {
                uint32_t looked = 0;
                for (auto* pNode = &first; pNode && ++looked < kMostNodes; pNode = pNode->next)
                {
                    if (pNode->data == pGone)
                        pNode->data = nullptr; // goes with the empty ones
                }
            }
            for (auto* pNode = &first; pNode->next;)
            {
                if (++nodes > kMostNodes)
                {
                    pNode->next = nullptr;
                    spdlog::error("The extra data of item {:X} went round in a circle, cut", apItem->formID);
                }
                else if (pNode->next->data)
                    pNode = pNode->next;
                else
                {
                    pNode->next = pNode->next->next;
                    ++empty;
                }
            }
            if (!first.data && first.next)
            {
                const auto cNext = *first.next;
                first = cNext;
                ++empty;
            }
            if (empty)
                spdlog::warn("Took {} empty nodes out of the extra data of item {:X} of {:X}, the game would never have got done with it", empty, apItem->formID, apOwner ? apOwner->formID : 0);
        }
    }

    return TiltedPhoques::ThisCall(RealTakeOut, apThis, apResult, apOwner, apItem, aCount, aReason, apExtraList, apMoveToRef, apDropLoc, apRotate);
}

// The game asks this of the torch in somebody's hand without looking whether it has any extra data (Whiterun, 27/12 22:31)
bool TP_MAKE_THISCALL(HookHasExtraFlag, ExtraDataList)
{
    return apThis && TiltedPhoques::ThisCall(RealHasExtraFlag, apThis);
}

void TP_MAKE_THISCALL(HookRotateX, TESObjectREFR, float aAngle)
{
    if (apThis->formType == Actor::Type)
    {
        const auto pActor = static_cast<Actor*>(apThis);
        // We don't allow remotes to move
        if (pActor->GetExtension()->IsRemote())
            return;
    }

    return TiltedPhoques::ThisCall(RealRotateX, apThis, aAngle);
}

void TP_MAKE_THISCALL(HookRotateY, TESObjectREFR, float aAngle)
{
    if (apThis->formType == Actor::Type)
    {
        const auto pActor = static_cast<Actor*>(apThis);
        // We don't allow remotes to move
        if (pActor->GetExtension()->IsRemote())
            return;
    }

    return TiltedPhoques::ThisCall(RealRotateY, apThis, aAngle);
}

void TP_MAKE_THISCALL(HookRotateZ, TESObjectREFR, float aAngle)
{
    if (apThis->formType == Actor::Type)
    {
        const auto pActor = static_cast<Actor*>(apThis);
        // We don't allow remotes to move
        if (pActor->GetExtension()->IsRemote())
            return;
    }

    return TiltedPhoques::ThisCall(RealRotateZ, apThis, aAngle);
}

void TP_MAKE_THISCALL(HookLockChange, TESObjectREFR)
{
    TiltedPhoques::ThisCall(RealLockChange, apThis);
    const auto* pLock = apThis->GetLock();
    if(pLock)
        World::Get().GetRunner().Trigger(LockChangeEvent(apThis->formID, pLock->IsLocked(), pLock->lockLevel));
    else
        World::Get().GetRunner().Trigger(LockChangeEvent(apThis->formID, false, 0));
}

// Scripts' Disable and Enable are done a moment later, and until then the game only keeps the number of the thing. Numbers of
// things made for a moment are given out again: a package that got one was "disabled" (0x140A42BE6, 30/12)
static void ForgetIfGone(void* apLater) noexcept
{
    auto& rFormId = *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(apLater) + 0x14);
    TESForm* pForm = rFormId ? TESForm::GetById(rFormId) : nullptr;
    if (!pForm || Cast<TESObjectREFR>(pForm))
        return;
    spdlog::warn("{:X} was to be shown or hidden, but the number belongs to something else now", rFormId);
    rFormId = 0;
}

void* TP_MAKE_THISCALL(HookLaterDisable, void, void* apResult)
{
    ForgetIfGone(apThis);
    return TiltedPhoques::ThisCall(RealLaterDisable, apThis, apResult);
}

void* TP_MAKE_THISCALL(HookLaterEnable, void, void* apResult)
{
    ForgetIfGone(apThis);
    return TiltedPhoques::ThisCall(RealLaterEnable, apThis, apResult);
}

static TiltedPhoques::Initializer s_objectReferencesHooks(
    []()
    {
        POINTER_SKYRIMSE(TLockChange, s_lockChange, 19512);
        POINTER_SKYRIMSE(TLaterRef, s_laterDisable, 56113);
        POINTER_SKYRIMSE(TLaterRef, s_laterEnable, 56110);
        // POINTER_SKYRIMSE(TSetLeveledCreature, s_SetLeveledCreature, 20231);
        POINTER_SKYRIMSE(TRotate, s_rotateX, 19787);
        POINTER_SKYRIMSE(TRotate, s_rotateY, 19788);
        POINTER_SKYRIMSE(TRotate, s_rotateZ, 19789);
        POINTER_SKYRIMSE(TActivate, s_activate, 19796);
        POINTER_SKYRIMSE(TAddInventoryItem, s_addInventoryItem, 19708);
        POINTER_SKYRIMSE(TRemoveInventoryItem, s_removeInventoryItem, 19689);
        POINTER_SKYRIMSE(TTakeOut, s_takeOut, 16059);
        POINTER_SKYRIMSE(TTakeOffFarAway, s_takeOffFarAway, 19694);
        POINTER_SKYRIMSE(THasExtraFlag, s_hasExtraFlag, 11699);
        POINTER_SKYRIMSE(TPlayAnimationAndWait, s_playAnimationAndWait, 56206);
        POINTER_SKYRIMSE(TPlayAnimation, s_playAnimation, 56205);

        RealLockChange = s_lockChange.Get();
        RealLaterDisable = s_laterDisable.Get();
        RealLaterEnable = s_laterEnable.Get();
        // RealSetLeveledCreature = s_SetLeveledCreature.Get();
        RealRotateX = s_rotateX.Get();
        RealRotateY = s_rotateY.Get();
        RealRotateZ = s_rotateZ.Get();
        RealActivate = s_activate.Get();
        RealAddInventoryItem = s_addInventoryItem.Get();
        RealRemoveInventoryItem = s_removeInventoryItem.Get();
        RealTakeOut = s_takeOut.Get();
        RealTakeOffFarAway = s_takeOffFarAway.Get();
        RealHasExtraFlag = s_hasExtraFlag.Get();
        RealPlayAnimationAndWait = s_playAnimationAndWait.Get();
        RealPlayAnimation = s_playAnimation.Get();

        TP_HOOK(&RealLockChange, HookLockChange);
        TP_HOOK(&RealLaterDisable, HookLaterDisable);
        TP_HOOK(&RealLaterEnable, HookLaterEnable);
        // TP_HOOK(&RealSetLeveledCreature, HookSetLeveledCreature);
        TP_HOOK(&RealRotateX, HookRotateX);
        TP_HOOK(&RealRotateY, HookRotateY);
        TP_HOOK(&RealRotateZ, HookRotateZ);
        TP_HOOK(&RealActivate, HookActivate);
        TP_HOOK(&RealAddInventoryItem, HookAddInventoryItem);
        TP_HOOK(&RealRemoveInventoryItem, HookRemoveInventoryItem);
        TP_HOOK(&RealTakeOut, HookTakeOut);
        TP_HOOK(&RealTakeOffFarAway, HookTakeOffFarAway);
        TP_HOOK(&RealHasExtraFlag, HookHasExtraFlag);
        TP_HOOK(&RealPlayAnimationAndWait, HookPlayAnimationAndWait);
        TP_HOOK(&RealPlayAnimation, HookPlayAnimation);
    });
