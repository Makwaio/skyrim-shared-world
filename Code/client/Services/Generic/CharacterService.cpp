#include <Interface/LootWindow.h>
#include "Forms/TESObjectCELL.h"
#include "Forms/TESWorldSpace.h"
#include "Services/PapyrusService.h"
#include <Services/BattleService.h>
#include <Services/ShackleService.h>
#include <Services/WorldActorsService.h>
#include <Services/PartyService.h>

#include <Services/CharacterService.h>
#include <Services/FeetGuard.h>
#include <Services/InventoryService.h>
#include <Services/QuestService.h>
#include <Services/RiderService.h>
#include <Services/SpecialAttackService.h>
#include <Services/BrawlService.h>
#include <Services/SharedCharacter.h>
#include <Games/Skyrim/SharedDeath.h>
#include <Services/TransportService.h>

#include <Games/References.h>
#include <Games/Misc/SubtitleManager.h>

#include <Forms/TESNPC.h>
#include <Interface/UI.h>
#include <Forms/TESQuest.h>

#include <BranchInfo.h>
#include <Components.h>

#include <Systems/InterpolationSystem.h>
#include <Systems/AnimationSystem.h>
#include <Systems/CacheSystem.h>
#include <Systems/FaceGenSystem.h>
#include <Systems/LeveledNpcSystem.h>
#include <Systems/MovePace.h>
#include <Systems/OwnershipSystem.h>

#include <Events/ActorAddedEvent.h>
#include <Events/ActorRemovedEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/MountEvent.h>
#include <Events/InitPackageEvent.h>
#include <Events/BeastFormChangeEvent.h>
#include <Events/AddExperienceEvent.h>
#include <Events/DialogueEvent.h>
#include <Events/SubtitleEvent.h>
#include <Events/MoveActorEvent.h>
#include <Events/PartyJoinedEvent.h>

#include <Structs/ActionEvent.h>
#include <Messages/AssignCharacterRequest.h>
#include <Messages/AssignCharacterResponse.h>
#include <Messages/ServerReferencesMoveRequest.h>
#include <Messages/ClientReferencesMoveRequest.h>
#include <Messages/RequestActionEvents.h>
#include <Messages/NotifyActionEvents.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Messages/RequestFactionsChanges.h>
#include <Messages/NotifyFactionsChanges.h>
#include <Messages/NotifyRemoveCharacter.h>
#include <Messages/RequestOwnershipTransfer.h>
#include <Messages/NotifyOwnershipTransfer.h>
#include <Messages/RequestOwnershipClaim.h>
#include <Messages/RequestInventorySnapshot.h>
#include <Messages/MountRequest.h>
#include <Messages/NotifyMount.h>
#include <Messages/NewPackageRequest.h>
#include <Messages/NotifyNewPackage.h>
#include <Messages/RequestRespawn.h>
#include <Messages/NotifyRespawn.h>
#include <Messages/SyncExperienceRequest.h>
#include <Messages/NotifySyncExperience.h>
#include <Messages/DialogueRequest.h>
#include <Messages/NotifyDialogue.h>
#include <Messages/SubtitleRequest.h>
#include <Messages/NotifySubtitle.h>
#include <Messages/NotifyActorTeleport.h>

#include <World.h>
#include <Games/TES.h>
#include <AI/AIProcess.h>
#include <Components/BGSKeywordForm.h>
#include <Components/TESFullName.h>
#include <Misc/MiddleProcess.h>
#include <NetImmerse/NiNode.h>
#include <EquipManager.h>
#include <DefaultObjectManager.h>

CharacterService::CharacterService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_referenceAddedConnection = m_dispatcher.sink<ActorAddedEvent>().connect<&CharacterService::OnActorAdded>(this);
    m_referenceRemovedConnection = m_dispatcher.sink<ActorRemovedEvent>().connect<&CharacterService::OnActorRemoved>(this);

    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&CharacterService::OnUpdate>(this);
    m_actionConnection = m_dispatcher.sink<ActionEvent>().connect<&CharacterService::OnActionEvent>(this);

    m_connectedConnection = m_dispatcher.sink<ConnectedEvent>().connect<&CharacterService::OnConnected>(this);
    m_disconnectedConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&CharacterService::OnDisconnected>(this);

    m_assignCharacterConnection = m_dispatcher.sink<AssignCharacterResponse>().connect<&CharacterService::OnAssignCharacter>(this);
    m_characterSpawnConnection = m_dispatcher.sink<CharacterSpawnRequest>().connect<&CharacterService::OnCharacterSpawn>(this);
    m_referenceMovementSnapshotConnection = m_dispatcher.sink<ServerReferencesMoveRequest>().connect<&CharacterService::OnReferencesMoveRequest>(this);
    m_actionEventsConnection = m_dispatcher.sink<NotifyActionEvents>().connect<&CharacterService::OnNotifyActionEvents>(this);
    m_factionsConnection = m_dispatcher.sink<NotifyFactionsChanges>().connect<&CharacterService::OnFactionsChanges>(this);
    m_ownershipTransferConnection = m_dispatcher.sink<NotifyOwnershipTransfer>().connect<&CharacterService::OnOwnershipTransfer>(this);
    m_removeCharacterConnection = m_dispatcher.sink<NotifyRemoveCharacter>().connect<&CharacterService::OnRemoveCharacter>(this);

    m_mountConnection = m_dispatcher.sink<MountEvent>().connect<&CharacterService::OnMountEvent>(this);
    m_notifyMountConnection = m_dispatcher.sink<NotifyMount>().connect<&CharacterService::OnNotifyMount>(this);

    m_initPackageConnection = m_dispatcher.sink<InitPackageEvent>().connect<&CharacterService::OnInitPackageEvent>(this);
    m_newPackageConnection = m_dispatcher.sink<NotifyNewPackage>().connect<&CharacterService::OnNotifyNewPackage>(this);

    m_notifyRespawnConnection = m_dispatcher.sink<NotifyRespawn>().connect<&CharacterService::OnNotifyRespawn>(this);
    m_beastFormChangeConnection = m_dispatcher.sink<BeastFormChangeEvent>().connect<&CharacterService::OnBeastFormChange>(this);

    m_addExperienceEventConnection = m_dispatcher.sink<AddExperienceEvent>().connect<&CharacterService::OnAddExperienceEvent>(this);
    m_syncExperienceConnection = m_dispatcher.sink<NotifySyncExperience>().connect<&CharacterService::OnNotifySyncExperience>(this);

    m_dialogueEventConnection = m_dispatcher.sink<DialogueEvent>().connect<&CharacterService::OnDialogueEvent>(this);
    m_dialogueSyncConnection = m_dispatcher.sink<NotifyDialogue>().connect<&CharacterService::OnNotifyDialogue>(this);

    m_subtitleEventConnection = m_dispatcher.sink<SubtitleEvent>().connect<&CharacterService::OnSubtitleEvent>(this);
    m_subtitleSyncConnection = m_dispatcher.sink<NotifySubtitle>().connect<&CharacterService::OnNotifySubtitle>(this);

    m_actorTeleportConnection = m_dispatcher.sink<NotifyActorTeleport>().connect<&CharacterService::OnNotifyActorTeleport>(this);

    m_partyJoinedConnection = aDispatcher.sink<PartyJoinedEvent>().connect<&CharacterService::OnPartyJoinedEvent>(this);
}

// A deleted actor stays in its cell's list, and the game built it again when a player came back there: a copy of another
// player that just stands around (seen near Morthal, 26/12). What is disabled isn't built.
// Disabling only queues a task. Deleting right after it takes away what that task still needs, and the game crashes in
// MovementControllerNPC (26/12, a player walking out of the inn). So it's deleted once it's gone from the screen.
static std::map<uint32_t, std::chrono::steady_clock::time_point> s_beingRemoved;

static void RemoveForGood(Actor* apActor) noexcept
{
    if (!s_beingRemoved.try_emplace(apActor->formID, std::chrono::steady_clock::now()).second)
        return;
    if (!apActor->IsDisabled())
        apActor->DisableImpl();
}

static void ProcessBeingRemoved() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_beingRemoved.begin(); it != s_beingRemoved.end();)
    {
        const auto cFor = cNow - it->second;
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (pActor && pActor->IsTemporary() && !pActor->IsDeleted())
        {
            const bool cIsGone = pActor->IsDisabled() && !pActor->GetNiNode();
            if (cFor < 1s || (!cIsGone && cFor < 20s))
            {
                ++it;
                continue;
            }
            // Never hidden, which happens to those in a place that's no longer there. Nothing is queued for it by now.
            if (!cIsGone)
                spdlog::warn("Actor {:X} wasn't hidden after 20 seconds, deleting it anyway", it->first);
            pActor->Delete();
        }
        it = s_beingRemoved.erase(it);
    }
}

// Beds, bedrolls and coffins are furniture, only their names tell them from chairs
static bool IsAtBed(const Actor* apActor) noexcept
{
    const auto* pCell = apActor->parentCell;
    if (!pCell)
        return true; // when in doubt
    for (TESObjectREFR* pRef : pCell->GetRefsByFormTypes({static_cast<FormType>(40)}))
    {
        const auto* pName = pRef && pRef->baseForm ? Cast<TESFullName>(pRef->baseForm) : nullptr;
        const char* cpName = pName ? pName->value.AsAscii() : nullptr;
        if (!cpName || std::hypot(pRef->position.x - apActor->position.x, pRef->position.y - apActor->position.y) > 150.f || std::abs(pRef->position.z - apActor->position.z) > 100.f)
            continue;
        std::string name = cpName;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
        for (const char* cpBed : {"bed", "coffin", "hay", "hammock", "cot"})
        {
            if (name.find(cpBed) != std::string::npos)
                return true;
        }
    }
    return false;
}

static void ProcessSharedPoses() noexcept;
static void ProcessStandingBodies(World& aWorld) noexcept;

// On the way to drawing or putting away a weapon and staying there: the animation that would end it got lost while another
// game ran them. They'd stand in the middle of a fight and do nothing (a draugr in Volunruud, 27/12).
static void ProcessStuckWeapons() noexcept
{
    static std::unordered_map<uint32_t, std::pair<uint32_t, int>> s_seen; // By form id: the state and for how many seconds
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 1s;
    UI* pUI = UI::Get();
    if (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
    {
        s_seen.clear();
        return;
    }
    for (const auto view = World::Get().view<FormIdComponent, LocalComponent>(entt::exclude<ObjectComponent, PlayerComponent>); const auto entity : view)
    {
        const uint32_t cFormId = view.get<FormIdComponent>(entity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        const uint32_t cState = pActor && pActor != PlayerCharacter::Get() && pActor->GetNiNode() && !pActor->IsDead() && !pActor->actorState.IsInFurniture() ? pActor->actorState.GetWeaponState() : 0;
        if (cState == 0 || cState == 3)
        {
            s_seen.erase(cFormId);
            continue;
        }
        auto& [state, seconds] = s_seen[cFormId];
        seconds = state == cState ? seconds + 1 : 0;
        state = cState;
        if (seconds < 5)
            continue;
        s_seen.erase(cFormId);
        spdlog::info("Weapon of {:X} is stuck halfway (state {}), starting over, fighting {}", cFormId, cState, pActor->IsInCombat());
        static std::unordered_map<uint32_t, int> s_tries;
        pActor->actorState.ClearWeaponState();
        if (++s_tries[cFormId] > 1 && !RiderService::StaysUp(pActor)) // The animation itself hangs, a new draw alone does nothing
        {
            BSFixedString stand("IdleForceDefaultState");
            spdlog::info("Weapon of {:X}: animation from the start {}", cFormId, pActor->SendAnimationEvent(&stand));
        }
        if (pActor->IsInCombat())
            pActor->SetWeaponDrawnEx(true);
    }
}

// A weapon that is worn but has no model, neither in the hand nor put away: their things were set again while they were
// already there, and the game takes a worn weapon as shown (two draugr in Volunruud hit with bare air, 27/12).
static void ProcessUnseenWeapons() noexcept
{
    struct Unseen
    {
        int Seconds{};
        int Tries{};
        uint32_t PutOn{}; // Taken off a second ago, goes on again now
    };
    static std::unordered_map<uint32_t, Unseen> s_unseen;
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 1s;
    UI* pUI = UI::Get();
    if (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
        return;
    for (const auto view = World::Get().view<FormIdComponent>(entt::exclude<ObjectComponent>) /* friends as well */; const auto entity : view)
    {
        const uint32_t cFormId = view.get<FormIdComponent>(entity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        NiNode* pRoot = pActor && pActor != PlayerCharacter::Get() && !pActor->IsDead() ? static_cast<NiNode*>(pActor->GetNiNode()) : nullptr;
        const auto cIt = s_unseen.find(cFormId);
        if (cIt != s_unseen.end() && cIt->second.PutOn)
        {
            TESForm* pItem = TESForm::GetById(std::exchange(cIt->second.PutOn, 0));
            if (pRoot && pItem && pActor->IsItemInInventory(pItem->formID))
                EquipManager::Get()->Equip(pActor, pItem, nullptr, 1, DefaultObjectManager::Get().rightEquipSlot, false, true, false, false);
            continue;
        }
        const uint32_t cState = pRoot ? pActor->actorState.GetWeaponState() : 1;
        TESForm* pWeapon = cState == 0 || cState == 3 ? pActor->GetEquippedWeapon(1) : nullptr;
        if (!pWeapon || pWeapon->formType != FormType::Weapon)
        {
            if (cIt != s_unseen.end())
                cIt->second.Seconds = 0;
            continue;
        }
        bool hasHand = false;
        bool isSeen = false;
        for (const char* cpNode : {"WEAPON", "SHIELD", "WeaponBack", "WeaponSword", "WeaponAxe", "WeaponMace", "WeaponDagger", "WeaponBow"})
        {
            BSFixedString name(cpNode);
            auto* pNode = static_cast<NiNode*>(pRoot->GetByName(name));
            if (!pNode)
                continue;
            hasHand |= std::string_view(cpNode) == "WEAPON";
            for (uint16_t i = 0; i < pNode->children.length; ++i)
                isSeen |= pNode->children.data[i] != nullptr;
        }
        auto& unseen = s_unseen[cFormId];
        if (!hasHand || isSeen)
        {
            unseen = {};
            continue;
        }
        if (++unseen.Seconds < 4 || unseen.Tries >= 2)
            continue;
        unseen.Seconds = 0;
        ++unseen.Tries;
        spdlog::info("Weapon {:X} of {:X} can't be seen (state {}), putting it on again (try {})", pWeapon->formID, cFormId, cState, unseen.Tries);
        EquipManager::Get()->UnEquip(pActor, pWeapon, nullptr, 1, DefaultObjectManager::Get().rightEquipSlot, false, true, false, false, nullptr);
        unseen.PutOn = pWeapon->formID;
    }
}

// Who sits, sleeps or waits in a coffin in their owner's game
struct SharedPose
{
    bool IsInFurniture{}; // In their owner's game
    int Seconds{};        // Lying here although they aren't
    int Tries{};
};
static std::unordered_map<uint32_t, SharedPose> s_sharedPoses; // By form id
// Whoever this game runs can lose their body for a moment without going anywhere: they were moved, or built anew. Given back at once
// they went to the other game, which put its own copy where ours had been, lost its body for that and gave them back in turn. While
// their place is still loaded here they stay ours for a moment. Found again, the server simply says that they are.
struct Release
{
    RequestOwnershipTransfer Request{};
    std::chrono::steady_clock::time_point At{};
};
static std::unordered_map<uint32_t, Release> s_releases; // By form id
static std::set<uint32_t> s_hadAtDrop; // By form id: in this game when the connection went, and ever since
constexpr auto kStaysOurs = std::chrono::milliseconds(1500);

// Somebody who was in bed when their place loaded, and is then put where the server has them, keeps the sleeping pose at
// their desk (Malur Seloth, 26/12): the game itself knows they are up, only the animation doesn't.
static void ProcessStuckSleepers() noexcept
{
    struct Seen
    {
        NiPoint3 Position;
        int Lies{};
        int Tries{};
        bool WasInBed{};
        bool IsLogged{};
    };
    static std::unordered_map<uint32_t, Seen> s_seen;
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 1s;
    UI* pUI = UI::Get();
    if (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
    {
        s_seen.clear();
        return;
    }

    static const auto s_find = [](const char* acpName)
    {
        auto& service = World::Get().ctx().at<PapyrusService>();
        const void* pFunction = service.Get("Actor", acpName);
        return pFunction ? pFunction : service.Get("ObjectReference", acpName);
    };
    static const void* s_pSleepState = s_find("GetSleepState");
    if (!s_pSleepState)
        return;

    // Lying: the head no higher than the hips. In bed about 5, sitting and sneaking more than 30, in the game's own units.
    constexpr size_t kWorldHeight = 0xA8; // of a node
    static BSFixedString s_head("NPC Head [Head]"), s_hips("NPC Pelvis [Pelv]");
    for (const auto view = World::Get().view<FormIdComponent, LocalComponent>(entt::exclude<ObjectComponent, PlayerComponent>); const auto entity : view)
    {
        const uint32_t cFormId = view.get<FormIdComponent>(entity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        auto* pRoot = pActor && pActor != PlayerCharacter::Get() ? pActor->GetNiNode() : nullptr;
        const bool cIsUp = pRoot && !pActor->IsDead() && !pActor->IsDisabled() && !pActor->IsInCombat() && !pActor->actorState.IsKnockedDown() && !pActor->actorState.IsBleedingOut();
        const auto* pHead = cIsUp ? reinterpret_cast<const uint8_t*>(pRoot->GetByName(s_head)) : nullptr;
        const auto* pHips = cIsUp ? reinterpret_cast<const uint8_t*>(pRoot->GetByName(s_hips)) : nullptr;
        if (!pHead || !pHips)
        {
            s_seen.erase(cFormId);
            continue;
        }
        auto& seen = s_seen.try_emplace(cFormId, Seen{pActor->position}).first->second;
        const float cMoved = std::hypot(pActor->position.x - seen.Position.x, pActor->position.y - seen.Position.y);
        if (PapyrusFunction<int32_t, Actor>(s_pSleepState)(pActor) != 0)
        {
            seen = {pActor->position, 0, seen.Tries, true, false};
            continue;
        }
        const float cHeight = *reinterpret_cast<const float*>(pHead + kWorldHeight) - *reinterpret_cast<const float*>(pHips + kWorldHeight);
        const bool cLies = std::abs(cHeight) < 18.f && !BrawlService::IsInHands(pActor);
        if (cLies && !seen.IsLogged)
        {
            seen.IsLogged = true;
            spdlog::info("Actor {:X} lies there, head {:.0f} above the hips, asleep for the game: no", cFormId, cHeight);
        }
        if (!cLies)
        {
            seen.Lies = 0;
            seen.Position = pActor->position;
            continue;
        }
        // Wrong is only the pose for a bed, up in the air: no bed there, or they've gone away from where they lay
        const float cHips = *reinterpret_cast<const float*>(pHips + kWorldHeight) - pActor->position.z;
        if (cHips < 25.f)
            continue;
        const bool cIsWrong = cMoved > 60.f || !IsAtBed(pActor);
        if (!cIsWrong || ++seen.Lies < 5 || seen.Tries >= 3)
            continue;
        seen.Lies = 0;
        ++seen.Tries;
        BSFixedString leave("IdleBedExitStart"), stand("IdleForceDefaultState");
        const bool cLeaves = pActor->SendAnimationEvent(&leave);
        const bool cStands = pActor->SendAnimationEvent(&stand);
        spdlog::info("Actor {:X} is up but still lies there like in bed, getting it on its feet ({}): {} {}, hips {:.0f} up, moved {:.0f}", cFormId, seen.Tries, cLeaves, cStands, cHips, cMoved);
    }
}

static std::unordered_set<uint32_t> s_takenAway; // By server id: bodies this game has cleared away, others may still show them
static std::unordered_set<uint32_t> s_clearedBodies; // The same by form id, for as long as the game runs: asked to show one again it says no

// This game has cleared somebody away for good: Skyrim does it by itself with bodies when many lie around, the battles with soldiers, the
// riders with horses. Not when only their place isn't loaded any more, and not while a body is being carried somewhere.
static bool IsTakenAway(const uint32_t aFormId, const bool aWasDead) noexcept
{
    if (SharedCharacter::IsLoadingScreenUp())
        return false;
    const Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (aFormId >= 0xFF000000)
        return !pActor || pActor->IsDeleted() || pActor->IsDisabled();
    if (!pActor || !pActor->IsDisabled() || !(aWasDead || pActor->IsDead()))
        return false;
    const TESObjectCELL* pCell = pActor->GetParentCellEx();
    return pCell && pCell->IsAttached() && !World::Get().ctx().at<WorldActorsService>().IsLaying(aFormId);
}

void CharacterService::DeleteRemoteEntityComponents(entt::entity aEntity) const noexcept
{
    m_world.remove<FaceGenComponent, InterpolationComponent, RemoteAnimationComponent, RemoteComponent, CacheComponent, WaitingFor3D, PlayerComponent>(aEntity);
}

void CharacterService::DeclineOwnership(const uint32_t aServerId, const uint32_t aOwnershipEpoch) const noexcept
{
    RequestOwnershipTransfer request{};
    request.ServerId = aServerId;
    request.OwnershipEpoch = aOwnershipEpoch;
    request.Reason = OwnershipReleaseReason::DeclineGrant;
    m_transport.Send(request);
}

// Some belong where they are as a body, like the skeleton at 109620. Brought to life to match another game they come back dead, are found
// anew, and so on, 20 times a second (28/12). Three times in a minute is enough.
static bool ComesBackDead(const uint32_t aFormId) noexcept
{
    struct Tries
    {
        std::chrono::steady_clock::time_point Since{};
        uint32_t Count{};
    };
    static std::unordered_map<uint32_t, Tries> s_tries;
    const auto cNow = std::chrono::steady_clock::now();
    if (s_tries.size() > 4096)
        s_tries.clear();
    auto& tries = s_tries[aFormId];
    if (cNow - tries.Since > 60s)
        tries = {cNow, 0};
    if (++tries.Count == 4)
        spdlog::warn("Actor {:X} comes back dead every time, it stays like that", aFormId);
    return tries.Count > 3;
}

void CharacterService::ReconcileActorData(
    const entt::entity aEntity, Actor* apActor, const uint32_t aOwnershipEpoch, const ActorData& acActorData, const bool aApplyInventory, const bool aIsLocalOwner) noexcept
{
    if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(aEntity))
    {
        pWaitingFor3D->SpawnRequest.InitialActorValues = acActorData.InitialActorValues;
        pWaitingFor3D->SpawnRequest.InventoryContent = acActorData.InitialInventory;
        pWaitingFor3D->SpawnRequest.IsDead = acActorData.IsDead;
        pWaitingFor3D->SpawnRequest.IsWeaponDrawn = acActorData.IsWeaponDrawn;
        pWaitingFor3D->SpawnRequest.OwnershipEpoch = aOwnershipEpoch;
        // The server's inventory already contains them
        pWaitingFor3D->PendingEquipmentChanges.clear();
    }

    InventoryService::Expect(m_world, aEntity, acActorData.InitialInventory);
    if (aIsLocalOwner)
        m_world.get<RemoteInventoryComponent>(aEntity).CheckAt = std::chrono::steady_clock::now() + 300ms;

    if (!apActor)
        return;

    apActor->SetActorValues(acActorData.InitialActorValues);

    if (aApplyInventory)
    {
        const Inventory currentInventory = apActor->GetActorInventory();
        if (currentInventory.Entries != acActorData.InitialInventory.Entries || currentInventory.CurrentMagicEquipment != acActorData.InitialInventory.CurrentMagicEquipment)
        {
            if (apActor->GetNiNode() && !apActor->GetExtension()->IsPlayer())
                apActor->CorrectInventory(acActorData.InitialInventory);
            else
                apActor->SetActorInventory(acActorData.InitialInventory);
        }
    }

    if (aIsLocalOwner && acActorData.IsDead)
        SharedDeath::Expect(apActor->formID);

    if (apActor->IsDead() != acActorData.IsDead)
    {
        if (acActorData.IsDead)
        {
            spdlog::info("Killing actor {:X} to match server state, local owner: {}", apActor->formID, aIsLocalOwner);
            apActor->Kill();
        }
        // Respawn resets the reference, which re-rolls leveled actors and reloads their 3D. The owner would
        // rediscover it as a new actor, so keep the local death and let the death state sync report it.
        else if (aIsLocalOwner)
            spdlog::warn("Keeping actor {:X} dead although the server has it alive", apActor->formID);
        else if (!ComesBackDead(apActor->formID))
        {
            spdlog::info("Respawning actor {:X} to match server state", apActor->formID);
            apActor->Respawn();
        }
    }

    if (aIsLocalOwner)
    {
        // A remote draw correction may still be queued when an ownership grant arrives.
        m_weaponDrawUpdates.erase(apActor->formID);

        if (apActor->actorState.IsWeaponDrawn() != acActorData.IsWeaponDrawn)
            apActor->SetWeaponDrawnEx(acActorData.IsWeaponDrawn);
    }
    else
        m_weaponDrawUpdates[apActor->formID] = {acActorData.IsWeaponDrawn};
}

bool CharacterService::RequestOwnership(const uint32_t aFormId, const uint32_t aServerId, const entt::entity aEntity) const noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pActor)
    {
        spdlog::warn("Cannot request ownership of actor {:X} because its form {:X} is unavailable", aServerId, aFormId);
        return false;
    }

    ActorExtension* pExtension = pActor->GetExtension();
    if (pExtension->IsRemotePlayer())
    {
        spdlog::warn("Cannot request ownership of remote player actor {:X}", aServerId);
        return false;
    }

    if (pActor->IsPlayerSummon())
    {
        spdlog::warn("Cannot request ownership of remote player summon {:X}", aServerId);
        return false;
    }

    const auto* pRemoteComponent = m_world.try_get<RemoteComponent>(aEntity);
    if (!pRemoteComponent || pRemoteComponent->Id != aServerId || pRemoteComponent->OwnershipEpoch == 0)
        return false;

    RequestOwnershipClaim request;
    request.ServerId = aServerId;
    request.ExpectedOwnershipEpoch = pRemoteComponent->OwnershipEpoch;

    if (!m_transport.Send(request))
        return false;

    return true;
}

void CharacterService::DeleteTempActor(const uint32_t aFormId) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (pActor && ((pActor->formID & 0xFF000000) == 0xFF000000))
    {
        RemoveForGood(pActor);
        spdlog::info("\tDeleted actor {:X}", aFormId);
    }
}

// The game deletes a new body that it can't put where it belongs, and its number goes to the next one that is made. From then on the
// pointer is worth nothing.
static bool IsBodyGone(const Actor* apActor, const uint32_t aFormId) noexcept
{
    return TESForm::GetById(aFormId) != static_cast<const TESForm*>(apActor);
}

void CharacterService::OnActorAdded(const ActorAddedEvent& acEvent) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(acEvent.FormId));

    if (acEvent.FormId == 0x14)
    {
        pActor->GetExtension()->SetPlayer(true);
    }

    RemoveStandIn(acEvent.FormId);

    entt::entity entity;

    const auto view = m_world.view<RemoteComponent>();
    const auto it = std::find_if(
        std::begin(view), std::end(view),
        [&acEvent, view](entt::entity entity)
        {
            auto& remoteComponent = view.get<RemoteComponent>(entity);
            return remoteComponent.CachedRefId == acEvent.FormId;
        });

    if (it == std::end(view) && pActor && pActor->IsTemporary() && pActor->GetExtension()->IsRemotePlayer())
    {
        // Another player's body that came too late, they have another one by now. As an NPC it would run around next to them, naked
        const auto* pName = Cast<TESFullName>(pActor->baseForm);
        spdlog::warn("Body {:X} of {} belongs to nobody any more, removing it", acEvent.FormId, pName && pName->value.AsAscii() ? pName->value.AsAscii() : "someone");
        RemoveForGood(pActor);
        return;
    }

    if (it != std::end(view))
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(acEvent.FormId));
        pActor->GetExtension()->SetRemote(true);

        entity = *it;
    }
    else
        entity = m_world.create();

    m_world.emplace_or_replace<FormIdComponent>(entity, acEvent.FormId);
    m_world.emplace_or_replace<EarlyAnimationBufferComponent>(entity);

    ProcessNewEntity(entity);
}

void CharacterService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    if (auto* pActor = Cast<Actor>(TESForm::GetById(acEvent.FormId)))
        pActor->GetExtension()->Reconciliation = ActorExtension::ReconciliationStage::None;

    m_pendingLeveledConforms.erase(acEvent.FormId);
    s_hadAtDrop.erase(acEvent.FormId);

    auto view = m_world.view<FormIdComponent>();
    const auto entityIt = std::find_if(view.begin(), view.end(), [view, formId = acEvent.FormId](auto aEntity) { return view.get<FormIdComponent>(aEntity).Id == formId; });

    if (entityIt == view.end())
    {
        spdlog::error("Actor to remove not found in form ids map {:X}", acEvent.FormId);
        return;
    }

    const auto cId = *entityIt;

    auto& formIdComponent = view.get<FormIdComponent>(cId);
    // The extra enemies, and those taken over from another player, only exist while someone is near them. The game would
    // keep them in the cell, unknown to the server, and they'd be there twice after coming back.
    if (auto* pActor = Cast<Actor>(TESForm::GetById(acEvent.FormId)); pActor && pActor->IsTemporary() && pActor->unk10 == 0xFFFF && !m_world.all_of<RemoteComponent>(cId) && !pActor->GetExtension()->IsPlayer())
        World::Get().GetRunner().Queue([formId = acEvent.FormId]() { CharacterService::DeleteTempActor(formId); });

    // Another game runs this body. Without a word the server would send it again, and it would stand there for a moment
    if (const auto* pRemote = m_world.try_get<RemoteComponent>(cId); pRemote && pRemote->IsDead && m_transport.IsOnline() && IsTakenAway(formIdComponent.Id, true))
    {
        s_takenAway.insert(pRemote->Id);
        if (formIdComponent.Id < 0xFF000000)
            s_clearedBodies.insert(formIdComponent.Id);
        RequestOwnershipTransfer request{};
        request.ServerId = pRemote->Id;
        request.OwnershipEpoch = pRemote->OwnershipEpoch;
        request.Reason = OwnershipReleaseReason::TakenAway;
        m_transport.Send(request);
        spdlog::info("Body {:X} is cleared away here, server id: {:X}", formIdComponent.Id, pRemote->Id);
    }
    CancelServerAssignment(*entityIt, formIdComponent.Id);

    m_world.remove<EarlyAnimationBufferComponent>(cId);

    if (m_world.all_of<FormIdComponent>(cId))
        m_world.remove<FormIdComponent>(cId);

    if (m_world.orphan(cId))
        m_world.destroy(cId);

    spdlog::info("Actor removed, form id: {:X}", acEvent.FormId);
}

// Somebody who goes straight up for seconds is floating away (29/12: a horse and two men into the sky). Stairs and hills
// go further forward than up, teleports are one step. Only those this game runs
static void LandTheFloating(World& aWorld) noexcept
{
    struct Climb
    {
        NiPoint3 Last{}, From{};
        uint32_t Steps{};
    };
    static std::unordered_map<uint32_t, Climb> s_climbs;
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 500ms;

    const auto cView = aWorld.view<LocalComponent, FormIdComponent>();
    for (const auto entity : cView)
    {
        const uint32_t cFormId = cView.get<FormIdComponent>(entity).Id;
        Actor* const pActor = Cast<Actor>(TESForm::GetById(cFormId));
        if (!pActor || pActor == PlayerCharacter::Get() || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsPlayer() || pActor->IsDisabled())
        {
            s_climbs.erase(cFormId);
            continue;
        }
        const NiPoint3 cAt = pActor->position;
        const auto [cIt, cIsNew] = s_climbs.try_emplace(cFormId, Climb{cAt, cAt, 0});
        if (cIsNew)
            continue;
        Climb& climb = cIt->second;
        const float cRise = cAt.z - climb.Last.z, cFlat = std::hypot(cAt.x - climb.Last.x, cAt.y - climb.Last.y);
        climb.Last = cAt;
        if (cRise > 15.f && cRise > cFlat)
            ++climb.Steps;
        else if (!(climb.Steps >= 6 && cRise > -15.f && cFlat < 100.f)) // still up there
        {
            climb = Climb{cAt, cAt, 0};
            continue;
        }
        if (climb.Steps < 6 || cAt.z - climb.From.z < 600.f)
            continue;
        const auto* pName = Cast<TESFullName>(pActor->baseForm);
        const char* cpName = pName && pName->value.AsAscii() ? pName->value.AsAscii() : "";
        if (std::strstr(cpName, "Dragon")) // dragons and the Dragonborn fly
            continue;
        spdlog::warn("Floating: {:X} {} went {:.0f} up, mounted {}, horse {}, dead {}: put back", cFormId, cpName, cAt.z - climb.From.z, pActor->actorState.flags1 >> 14 & 0xF, pActor->IsMount(), pActor->IsDead());
        pActor->ForcePosition(climb.From);
        climb = Climb{climb.From, climb.From, 0};
    }
}

void CharacterService::OnUpdate(const UpdateEvent& acUpdateEvent) noexcept
{
    RunSpawnUpdates();
    RunLocalUpdates();
    RunFactionsUpdates();
    RunRemoteUpdates();
    FeetGuard::Update();
    RunExperienceUpdates();
    ProcessLeveledConforms();
    ProcessNewlyOwned();
    // While this game stands still nobody in it draws a weapon, sits down or gets up. All of these would think they're stuck,
    // use up their tries for nothing and set them upright.
    static const BSFixedString s_loading("Loading Menu"); // they know about that one
    if (const UI* pUI = UI::Get(); pUI && pUI->IsGamePaused() && !pUI->GetMenuOpen(s_loading))
    {
        m_frozenFighters.clear();
        for (auto it = m_lyingDown.begin(); it != m_lyingDown.end(); ++it)
            it.value().Since = std::chrono::steady_clock::now();
    }
    else
    {
        ApplyCachedWeaponDraws(acUpdateEvent);
        ProcessLyingDown();
        ProcessStandingBodies(m_world);
        ProcessFrozenFighters();
        ProcessStuckSleepers();
        ProcessSharedPoses();
        SayPoses();
        LandTheFloating(m_world);
        ProcessStuckWeapons();
        ProcessUnseenWeapons();
    }
    CheckRemoteInventories();
    ProcessMissingSpawns();
    ProcessUnseenPlayers();
    ProcessBeingRemoved();
    ProcessLeftCopies();
    ProcessBounces();
}

void CharacterService::OnConnected(const ConnectedEvent& acConnectedEvent) const noexcept
{
    // Go through all the forms that were previously detected
    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    Vector<entt::entity> entities(view.begin(), view.end());

    for (auto entity : entities)
    {
        auto& formIdComponent = m_world.get<FormIdComponent>(entity);
        // Delete all temporary actors on connect
        if (formIdComponent.Id > 0xFF000000)
        {
            Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
            if (pActor)
                RemoveForGood(pActor);

            continue;
        }

        ProcessNewEntity(entity);
    }
}

void CharacterService::OnDisconnected(const DisconnectedEvent& acDisconnectedEvent) const noexcept
{
    // A game that stays open while the server starts again knows better where its people are than the server's notes from before
    s_hadAtDrop.clear();
    for (const auto view = m_world.view<FormIdComponent>(); const auto entity : view)
    {
        if (m_world.any_of<LocalComponent, RemoteComponent>(entity))
            s_hadAtDrop.insert(view.get<FormIdComponent>(entity).Id);
    }

    auto remoteView = m_world.view<FormIdComponent, RemoteComponent>();
    for (auto entity : remoteView)
    {
        auto& formIdComponent = remoteView.get<FormIdComponent>(entity);

        auto pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
            continue;

        if (pActor->GetExtension()->IsRemotePlayer())
            RemoveForGood(pActor);
        else
            pActor->GetExtension()->SetRemote(false);
    }

    m_world.clear<WaitingForAssignmentComponent, LocalComponent, RemoteComponent>();

    for (const auto& [formId, pickFormId] : m_pendingLeveledConforms)
    {
        if (auto* pActor = Cast<Actor>(TESForm::GetById(formId)))
        {
            auto& stage = pActor->GetExtension()->Reconciliation;
            // Don't leave the actor disabled if we disconnect before re-enabling it.
            if (stage == ActorExtension::ReconciliationStage::WaitingForDisable && !pActor->IsDeleted())
                pActor->EnableImpl();

            stage = ActorExtension::ReconciliationStage::None;
        }
    }

    m_pendingLeveledConforms.clear();
    m_newlyOwned.clear();
    s_sharedPoses.clear();
    s_releases.clear();
    s_takenAway.clear();
    m_deadThere.clear();
    m_missingSpawns.clear();
    m_standIns.clear();
}

// Moving someone rebuilds them, so the game finds them anew. Some, like Serana while a quest has her, count as nearby
// although their cell isn't, and were found, moved and lost again 13 times a second (26/12). They aren't moved again when
// they are already there, and when they still come and go they are left alone for a while.
namespace
{
struct Bounce
{
    std::chrono::steady_clock::time_point Since{};
    std::chrono::steady_clock::time_point HeldUntil{};
    uint32_t Count{};
};
std::unordered_map<uint32_t, Bounce> s_bounces;
constexpr auto kBounceWindow = std::chrono::seconds(10);
constexpr auto kHoldFor = std::chrono::seconds(60);
constexpr uint32_t kBounces = 4;

// Called when they go: should they stay as they are, without plans of their own?
bool IsBouncing(uint32_t aFormId) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    auto& bounce = s_bounces[aFormId];
    if (cNow < bounce.HeldUntil)
        return true;
    if (cNow - bounce.Since > kBounceWindow)
        bounce = {cNow, {}, 0};
    if (++bounce.Count < kBounces)
        return false;
    bounce.HeldUntil = cNow + kHoldFor;
    spdlog::info("{:X} came and went {} times, our game leaves them alone for a while", aFormId, bounce.Count);
    return true;
}

bool IsHeld(uint32_t aFormId) noexcept
{
    const auto it = s_bounces.find(aFormId);
    return it != s_bounces.end() && std::chrono::steady_clock::now() < it->second.HeldUntil;
}

bool IsAt(const Actor* apActor, const GameId& acWorldSpaceId, const GameId& acCellId, const glm::vec3& acPosition, float aWithin) noexcept
{
    const auto* pWorldSpace = apActor->GetWorldSpace();
    const auto* pCell = apActor->GetParentCellEx();
    const uint32_t cPlace = World::Get().GetModSystem().GetGameId(acWorldSpaceId ? acWorldSpaceId : acCellId);
    const uint32_t cIsIn = acWorldSpaceId ? (pWorldSpace ? pWorldSpace->formID : 0) : (pCell && !pWorldSpace ? pCell->formID : 0);
    return cPlace && cPlace == cIsIn && glm::distance(glm::vec3(apActor->position.x, apActor->position.y, apActor->position.z), acPosition) < aWithin;
}
} // namespace

void CharacterService::OnAssignCharacter(const AssignCharacterResponse& acMessage) noexcept
{
    spdlog::info("Received for cookie {:X}, server id {:X}", acMessage.Cookie, acMessage.ServerId);

    auto view = m_world.view<WaitingForAssignmentComponent>();
    const auto itor = std::find_if(std::begin(view), std::end(view), [view, cookie = acMessage.Cookie](auto entity) { return view.get<WaitingForAssignmentComponent>(entity).Cookie == cookie; });

    if (itor == std::end(view))
    {
        spdlog::warn("Never found requested cookie: {}", acMessage.Cookie);
        return;
    }

    const auto cEntity = *itor;
    const bool isCancelled = view.get<WaitingForAssignmentComponent>(cEntity).Cancelled;

    m_world.remove<WaitingForAssignmentComponent>(cEntity);
#if (!IS_MASTER)
    m_world.remove<ReplayedActionsDebugComponent>(cEntity);
#endif

    if (isCancelled)
    {
        if (acMessage.Owner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);

        if (m_world.valid(cEntity))
            m_world.destroy(cEntity);

        return;
    }

    if (acMessage.OwnershipEpoch == 0)
    {
        spdlog::warn("Ignored assignment for actor {:X} because the server returned an invalid ownership epoch", acMessage.ServerId);
        return;
    }

    const auto formIdComponent = m_world.try_get<FormIdComponent>(cEntity);
    if (!formIdComponent)
    {
        if (acMessage.Owner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);

        if (m_world.valid(cEntity))
            m_world.destroy(cEntity);

        spdlog::warn("Discarded assignment for actor {:X} because the local entity no longer has a form", acMessage.ServerId);
        return;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent->Id));
    if (!pActor)
    {
        if (acMessage.Owner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);

        spdlog::warn("Discarded assignment for actor {:X} because form {:X} is unavailable", acMessage.ServerId, formIdComponent->Id);
        m_world.destroy(cEntity);
        return;
    }

    // TODO: how could this possibly trigger?
    // it's kinda interfering with my WaitingFor3D code
    if (acMessage.PlayerId != 0)
        m_world.emplace_or_replace<PlayerComponent>(cEntity, acMessage.PlayerId);

    ActorData actorData{};
    actorData.InitialActorValues = acMessage.AllActorValues;
    actorData.InitialInventory = acMessage.CurrentInventory;
    actorData.IsDead = acMessage.IsDead;
    m_deadThere[pActor->formID] = acMessage.IsDead;
    actorData.IsWeaponDrawn = acMessage.IsWeaponDrawn;

    if (acMessage.Owner)
    {
        spdlog::info("Received local actor, form id: {:X}", pActor->formID);

        // We are the authority, and the server's data is only an echo of our own request snapshot, which can already be stale.
        // Applying it would e.g. Respawn() (Resurrect + Reset) an actor that was killed while the request was in flight,
        // which re-rolls leveled temporary actors, removes them, and makes them get rediscovered as new entities endlessly.
        // Any local change since the request (e.g. death) is picked up by the usual LocalComponent diffing instead.
        if (pActor->IsDead() != acMessage.IsDead)
            spdlog::info("Local actor {:X} death state changed while its assignment was in flight (server: {}, local: {}), keeping local state", pActor->formID, acMessage.IsDead, pActor->IsDead());

        m_weaponDrawUpdates.erase(pActor->formID);

        // Nobody was near it, but the server remembers how the last ones left it. Not while our own game counts as its owner,
        // or every step of this would be reported as a change.
        Inventory belongings = acMessage.Restored ? actorData.InitialInventory : pActor->GetActorInventory();
        const uint32_t cSpares = pActor->TakeOutSpares(belongings);
        if (cSpares && acMessage.Restored)
            actorData.InitialInventory = belongings;
        else if (cSpares)
        {
            pActor->GetExtension()->SetRemote(true);
            pActor->SetActorInventory(belongings);
        }
        else if (!acMessage.Restored)
            pActor->MarkOutfit();
        if (acMessage.Restored)
        {
            pActor->GetExtension()->SetRemote(true);
            ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, actorData, true, true);
            ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId);
            // Who was here all the while the connection was gone is where this game has them, the server's note is older (Gerdur, 29/12 13:47)
            if (s_hadAtDrop.erase(pActor->formID) && pActor->GetNiNode())
                spdlog::info("Actor {:X} stays where it is, this game had it while the connection was gone", pActor->formID);
            else
                PlaceLikeServer(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);
        }

        auto& localAnimationComponent = m_world.emplace_or_replace<LocalAnimationComponent>(cEntity);

        if (auto* pEarlyAnimComponent = m_world.try_get<EarlyAnimationBufferComponent>(cEntity))
        {
            for (const auto& action : pEarlyAnimComponent->Actions)
            {
                localAnimationComponent.Append(action);
            }
        }
        m_world.remove<EarlyAnimationBufferComponent>(cEntity);

        auto& localComponent = m_world.emplace_or_replace<LocalComponent>(cEntity, acMessage.ServerId, acMessage.OwnershipEpoch);
        localComponent.IsDead = acMessage.IsDead;
        localComponent.IsWeaponDrawn = acMessage.IsWeaponDrawn;
        pActor->GetExtension()->SetRemote(false);
        m_newlyOwned[pActor->formID] = std::chrono::steady_clock::now();

        // The hooks can't send inventory changes without a LocalComponent, so anything that changed while the request was
        // in flight (e.g. the outfit being equipped as the actor loads) is missing on the server. Send the whole inventory.
        const Inventory currentInventory = pActor->GetActorInventory();
        if (currentInventory.Entries != acMessage.CurrentInventory.Entries || currentInventory.CurrentMagicEquipment != acMessage.CurrentInventory.CurrentMagicEquipment)
        {
            spdlog::info("Inventory of local actor {:X} changed while its assignment was in flight, sending it to the server", pActor->formID);

            RequestInventorySnapshot request{};
            request.ServerId = acMessage.ServerId;
            request.OwnershipEpoch = acMessage.OwnershipEpoch;
            request.CurrentInventory = currentInventory;
            request.Spares = cSpares;
            m_transport.Send(request);
        }
    }
    else
    {
        spdlog::info("Received remote actor, form id: {:X}, isweapondrawn: {}", pActor->formID, acMessage.IsWeaponDrawn);

        m_world.emplace_or_replace<RemoteComponent>(cEntity, acMessage.ServerId, formIdComponent->Id, acMessage.OwnershipEpoch).IsDead = acMessage.IsDead;

        pActor->GetExtension()->SetRemote(true);

        m_world.remove<EarlyAnimationBufferComponent>(cEntity);
        InterpolationSystem::Setup(m_world, cEntity);
        AnimationSystem::Setup(m_world, cEntity);
        AnimationSystem::AddActionsForReplay(m_world.get<RemoteAnimationComponent>(cEntity), acMessage.ActionsToReplay);

#if (!IS_MASTER)
        m_world.emplace_or_replace<ReplayedActionsDebugComponent>(cEntity, acMessage.ActionsToReplay);
#endif

        ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, actorData, true, false);

        constexpr float kSamePlace = 150.f;
        const auto* pWorldSpace = pActor->GetWorldSpace();
        const auto* pCell = pActor->GetParentCellEx();
        const uint32_t cPlace = m_world.GetModSystem().GetGameId(acMessage.WorldSpaceId ? acMessage.WorldSpaceId : acMessage.CellId);
        const uint32_t cIsIn = acMessage.WorldSpaceId ? (pWorldSpace ? pWorldSpace->formID : 0) : (pCell ? pCell->formID : 0);
        const bool cIsThere = cPlace && cPlace == cIsIn && glm::distance(glm::vec3(pActor->position.x, pActor->position.y, pActor->position.z), glm::vec3(acMessage.Position.x, acMessage.Position.y, acMessage.Position.z)) < kSamePlace;
        if (!cIsThere && !IsHeld(pActor->formID))
            MoveActor(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);

        // The owner's leveled pick rides the assignment response for actors we discovered ourselves
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId);
    }
}

void CharacterService::OnCharacterSpawn(const CharacterSpawnRequest& acMessage) const noexcept
{
    if (acMessage.OwnershipEpoch == 0)
    {
        spdlog::warn("Ignored spawn for actor {:X} because the ownership epoch is invalid", acMessage.ServerId);
        return;
    }

    auto remoteView = m_world.view<RemoteComponent>();
    const auto remoteItor = std::find_if(std::begin(remoteView), std::end(remoteView), [remoteView, Id = acMessage.ServerId](auto entity) { return remoteView.get<RemoteComponent>(entity).Id == Id; });

    if (remoteItor != std::end(remoteView))
    {
        auto& remoteComponent = remoteView.get<RemoteComponent>(*remoteItor);
        if (acMessage.OwnershipEpoch <= remoteComponent.OwnershipEpoch)
        {
            spdlog::warn("Character with remote id {:X} is already spawned.", acMessage.ServerId);
            return;
        }

        // A transfer was missed, so the updates relayed since then were dropped as stale. Catch up from the spawn state.
        spdlog::info("Adopting ownership epoch {} for spawned actor {:X}, the transfer from epoch {} was missed", acMessage.OwnershipEpoch, acMessage.ServerId, remoteComponent.OwnershipEpoch);
        remoteComponent.OwnershipEpoch = acMessage.OwnershipEpoch;
        remoteComponent.IsDead = acMessage.IsDead;

        InventoryService::ApplyRemoteInventory(m_world, *remoteItor, acMessage.InventoryContent);

        if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(*remoteItor))
        {
            pWaitingFor3D->SpawnRequest.InitialActorValues = acMessage.InitialActorValues;
            pWaitingFor3D->SpawnRequest.IsDead = acMessage.IsDead;
            pWaitingFor3D->SpawnRequest.OwnershipEpoch = acMessage.OwnershipEpoch;
        }
        else if (const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(*remoteItor))
        {
            if (Actor* pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)))
            {
                pActor->SetActorValues(acMessage.InitialActorValues);
                if (!acMessage.IsPlayer && pActor->IsDead() != acMessage.IsDead)
                    acMessage.IsDead ? pActor->Kill() : pActor->Respawn();
            }
        }

        return;
    }

    Actor* pActor = nullptr;

    std::optional<entt::entity> entity;

    // Custom forms
    if (acMessage.FormId == GameId{})
    {
        TESNPC* pNpc = nullptr;

        entity = m_world.create();

        if (acMessage.BaseId != GameId{})
        {
            // Prefer the owner's resolved leveled pick over the lossy template base
            if (acMessage.LeveledNpcPickId != GameId{})
                pNpc = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.LeveledNpcPickId)));

            if (!pNpc)
                pNpc = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.BaseId)));

            if (!pNpc)
            {
                spdlog::error("Failed to retrieve NPC, it will not be spawned, possibly missing mod, base: {:X}:{:X}, form: {:X}:{:X}", acMessage.BaseId.BaseId, acMessage.BaseId.ModId, acMessage.FormId.BaseId, acMessage.FormId.ModId);
                return;
            }

            pNpc->Deserialize(acMessage.AppearanceBuffer, acMessage.ChangeFlags);
        }
        else
        {
            // Players and npcs with temporary ref ids and base ids (usually random events)
            pNpc = TESNPC::Create(acMessage.AppearanceBuffer, acMessage.ChangeFlags);
            FaceGenSystem::Setup(m_world, *entity, acMessage.FaceTints);
        }

        pActor = Actor::Create(pNpc);
        LeveledNpcSystem::KeepName(pActor, Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.BaseId))), acMessage.LeveledNpcPickId != GameId{} ? pNpc : nullptr);
    }
    else
    {
        const uint32_t cActorId = World::Get().GetModSystem().GetGameId(acMessage.FormId);

        auto waitingView = m_world.view<FormIdComponent, WaitingForAssignmentComponent>();
        const auto waitingItor = std::find_if(std::begin(waitingView), std::end(waitingView), [waitingView, cActorId](auto entity) { return waitingView.get<FormIdComponent>(entity).Id == cActorId; });

        if (waitingItor != std::end(waitingView))
        {
            spdlog::info("Character with form id {:X} already has a spawn request in progress.", cActorId);
            return;
        }

        auto* const pForm = TESForm::GetById(cActorId);
        pActor = Cast<Actor>(pForm);

        if (!pActor)
        {
            // In this game they're in a place that isn't loaded, or theirs is still on its way
            if (!pForm && !acMessage.IsPlayer)
            {
                spdlog::info("Actor {:X} isn't around in this game yet, server id: {:X}", cActorId, acMessage.ServerId);
                m_missingSpawns[acMessage.ServerId] = {acMessage, std::chrono::steady_clock::now() + 1500ms};
                return;
            }
            spdlog::error("Failed to retrieve Actor {:X}, it will not be spawned, possibly missing mod", cActorId);
            spdlog::error("\tForm : {:X}", pForm ? pForm->formID : 0);
            return;
        }

        // Moving an uninitialized reference crashes (e.g. null race); discovery will request its assignment once it loads
        if (pActor->IsStillLoading())
        {
            spdlog::info("Skipped spawn for actor {:X} because it is still loading, server id: {:X}", cActorId, acMessage.ServerId);
            return;
        }

        // A body this game has cleared away stays away: shown again it would stand there dead for a moment (Dawnstar, 29/12)
        if (s_clearedBodies.contains(cActorId))
        {
            if (acMessage.IsDead && pActor->IsDead() && pActor->IsDisabled())
            {
                s_takenAway.insert(acMessage.ServerId);
                RequestOwnershipTransfer request{};
                request.ServerId = acMessage.ServerId;
                request.OwnershipEpoch = acMessage.OwnershipEpoch;
                request.Reason = OwnershipReleaseReason::TakenAway;
                m_transport.Send(request);
                spdlog::info("Body {:X} stays cleared away here, server id: {:X}", cActorId, acMessage.ServerId);
                return;
            }
            s_clearedBodies.erase(cActorId); // alive again, or the game shows it by itself
        }

        const auto view = m_world.view<FormIdComponent>();
        const auto itor = std::find_if(std::begin(view), std::end(view), [cActorId, view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == cActorId; });

        if (itor != std::end(view))
            entity = *itor;
        else
            entity = m_world.create();
    }

    if (!pActor)
    {
        spdlog::error("Actor object {:X} could not be created.", acMessage.ServerId);
        return;
    }

    s_takenAway.erase(acMessage.ServerId);
    spdlog::info("CharacterSpawnRequest, server id: {:X}, form id: {:X}, dead: {}", acMessage.ServerId, pActor->formID, acMessage.IsDead);
    m_deadThere[pActor->formID] = acMessage.IsDead;

    // Pending reconciliation re-enables the actor after applying the owner's pick.
    if (pActor->IsDisabled() && pActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::WaitingForDisable)
    {
        spdlog::warn("Disabled actor is being re-enabled: {:X}", pActor->formID);
        pActor->EnableImpl();
    }

    pActor->GetExtension()->SetRemote(true);

    pActor->rotation.x = acMessage.Rotation.x;
    pActor->rotation.z = acMessage.Rotation.y;
    const uint32_t cBodyId = pActor->formID;
    pActor->MoveTo(PlayerCharacter::Get()->parentCell, acMessage.Position);
    if (acMessage.FormId == GameId{} && IsBodyGone(pActor, cBodyId))
    {
        spdlog::info("Body {:X} for server id {:X} can't stand there yet, they get one once that place is here", cBodyId, acMessage.ServerId);
        m_deadThere.erase(cBodyId);
        if (acMessage.IsPlayer)
            m_world.emplace_or_replace<PlayerComponent>(*entity, acMessage.PlayerId);
        m_world.emplace_or_replace<RemoteComponent>(*entity, acMessage.ServerId, 0u, acMessage.OwnershipEpoch).IsDead = acMessage.IsDead;
        InterpolationSystem::Setup(m_world, *entity).Position = acMessage.Position;
        AnimationSystem::Setup(m_world, *entity);
        m_world.emplace_or_replace<WaitingFor3D>(*entity, acMessage);
        AnimationSystem::AddActionsForReplay(m_world.get<RemoteAnimationComponent>(*entity), acMessage.ActionsToReplay);
        return;
    }
    pActor->SetActorValues(acMessage.InitialActorValues);

    pActor->GetExtension()->SetPlayer(acMessage.IsPlayer);
    if (acMessage.IsPlayer)
    {
        pActor->SetIgnoreFriendlyHit(true);
        pActor->SetPlayerRespawnMode();
        m_world.emplace_or_replace<PlayerComponent>(*entity, acMessage.PlayerId);
    }

    if (pActor->IsDead() != acMessage.IsDead)
        acMessage.IsDead ? pActor->Kill() : pActor->Respawn();

    spdlog::info("Spawn Request Is summon {}", acMessage.IsPlayerSummon);

    if (acMessage.IsPlayerSummon)
    {
        // Prevents remote summons agroing other players.
        pActor->SetCommandingActor(PlayerCharacter::Get()->GetHandle());
    }

    // Static references arrive with their own locally rolled leveled pick; conform to the owner's.
    if (acMessage.FormId != GameId{})
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId);

    m_world.emplace_or_replace<RemoteComponent>(*entity, acMessage.ServerId, pActor->formID, acMessage.OwnershipEpoch).IsDead = acMessage.IsDead;

    auto& interpolationComponent = InterpolationSystem::Setup(m_world, *entity);
    interpolationComponent.Position = acMessage.Position;

    AnimationSystem::Setup(m_world, *entity);

    m_world.emplace_or_replace<WaitingFor3D>(*entity, acMessage);

    auto& remoteAnimationComponent = m_world.get<RemoteAnimationComponent>(*entity);

    AnimationSystem::AddActionsForReplay(remoteAnimationComponent, acMessage.ActionsToReplay);

#if (!IS_MASTER)
    m_world.emplace_or_replace<ReplayedActionsDebugComponent>(*entity, acMessage.ActionsToReplay);
#endif
}

// Bodies of other players that nobody moves any more must be gone
void CharacterService::ProcessLeftCopies() noexcept
{
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 2s;

    const auto view = m_world.view<RemoteComponent>();
    for (const auto entity : view)
    {
        const uint32_t cFormId = view.get<RemoteComponent>(entity).CachedRefId;
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId)); pActor && pActor->IsTemporary() && pActor->GetExtension()->IsRemotePlayer())
            m_playerCopies[cFormId] = cNow;
    }
    for (auto it = m_playerCopies.begin(); it != m_playerCopies.end();)
    {
        if (cNow - it->second < 3s)
        {
            ++it;
            continue;
        }
        // The number may belong to something else by now
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (!pActor || !pActor->IsTemporary() || !pActor->GetExtension()->IsRemotePlayer())
        {
            it = m_playerCopies.erase(it);
            continue;
        }
        if (s_beingRemoved.contains(it->first))
        {
            ++it;
            continue;
        }
        if (pActor->GetNiNode() || !pActor->IsDisabled() || !pActor->IsDeleted())
        {
            const auto* pName = Cast<TESFullName>(pActor->baseForm);
            spdlog::warn("Copy of {} left behind, removing it: {:X}, shown {}, disabled {}, deleted {}", pName && pName->value.AsAscii() ? pName->value.AsAscii() : "someone", it->first, pActor->GetNiNode() != nullptr,
                         pActor->IsDisabled(), pActor->IsDeleted());
            RemoveForGood(pActor);
            it.value() = cNow + 1min; // hiding takes a moment
        }
        ++it;
    }
}

// An NPC another player sees can be somewhere else in this game: it followed someone out, or was moved when the place was last
// left. It used to be invisible here, while it could still hit this player. Something that looks the same takes its place.
void CharacterService::ProcessMissingSpawns() noexcept
{
    if (m_missingSpawns.empty())
        return;
    const auto cNow = std::chrono::steady_clock::now();
    Vector<CharacterSpawnRequest> due;
    for (auto it = m_missingSpawns.begin(); it != m_missingSpawns.end();)
    {
        if (cNow < it->second.At)
        {
            ++it;
            continue;
        }
        due.push_back(it->second.Message);
        it = m_missingSpawns.erase(it);
    }

    auto& modSystem = m_world.GetModSystem();
    for (auto& message : due)
    {
        const uint32_t cFormId = modSystem.GetGameId(message.FormId);
        const auto cEntity = Utils::FindEntityByServerId(message.ServerId);
        if (cFormId == 0 || (cEntity && m_world.any_of<LocalComponent, RemoteComponent>(*cEntity)))
            continue;
        if (TESForm::GetById(cFormId))
        {
            // It's here now. When it was found the usual way, that asked the server already.
            const auto view = m_world.view<FormIdComponent>();
            if (std::none_of(view.begin(), view.end(), [view, cFormId](auto aEntity) { return view.get<FormIdComponent>(aEntity).Id == cFormId; }))
                OnCharacterSpawn(message);
            continue;
        }

        const GameId cLooks = message.LeveledNpcPickId != GameId{} ? message.LeveledNpcPickId : message.BaseId;
        const auto* pNpc = cLooks != GameId{} ? Cast<TESNPC>(TESForm::GetById(modSystem.GetGameId(cLooks))) : nullptr;
        constexpr uint32_t kUnique = 1 << 5;
        if (!pNpc || (pNpc->actorData.actorBaseFlags & kUnique))
        {
            spdlog::warn("Actor {:X} isn't in this game and nothing can take its place, server id: {:X}", cFormId, message.ServerId);
            continue;
        }
        spdlog::info("Actor {:X} is somewhere else in this game, another {:X} takes its place, server id: {:X}", cFormId, pNpc->formID, message.ServerId);
        message.FormId = {};
        message.BaseId = cLooks;
        message.AppearanceBuffer.clear();
        message.ChangeFlags = 0;
        m_standIns[cFormId] = message.ServerId;
        OnCharacterSpawn(message);
    }
}

// The real one turned up
void CharacterService::RemoveStandIn(const uint32_t aFormId) noexcept
{
    const auto it = m_standIns.find(aFormId);
    if (it == m_standIns.end())
        return;
    const uint32_t cServerId = it->second;
    m_standIns.erase(it);
    const auto cEntity = Utils::FindEntityByServerId(cServerId);
    if (!cEntity || !m_world.any_of<LocalComponent, RemoteComponent>(*cEntity))
        return;
    const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(*cEntity);
    const uint32_t cStandIn = pFormIdComponent ? pFormIdComponent->Id : 0;
    if (cStandIn < 0xFF000000)
        return;
    spdlog::info("Actor {:X} is here now, removing {:X} that took its place", aFormId, cStandIn);
    if (m_world.all_of<LocalComponent>(*cEntity))
        CancelServerAssignment(*cEntity, cStandIn);
    else
        DeleteRemoteEntityComponents(*cEntity);
    DeleteTempActor(cStandIn);
}

namespace
{
// Weapons are drawn and put away by animation events. When one gets lost, a guard fights with an empty hand on the other
// screen for good, so what the owner's game says is compared as well.
struct WeaponCheck
{
    bool Wanted{};
    double Seconds{}; // How long it has been different
    int Tries{};
};
Map<uint32_t, WeaponCheck> s_weaponChecks; // By form id
constexpr double cWeaponDifferentFor = 3.0;
constexpr int cWeaponTries = 3;
} // namespace

namespace
{
// Somebody whose steps arrive and whom this game doesn't have: lost again right after they came, and the server sends nobody twice
struct Unknown
{
    std::chrono::steady_clock::time_point Since{};
    std::chrono::steady_clock::time_point Last{};
    std::chrono::steady_clock::time_point Next{};
    uint32_t Asked{};
};
std::unordered_map<uint32_t, Unknown> s_unknown; // By server id

// True when it's time to ask for them
bool IsMissing(uint32_t aServerId) noexcept
{
    constexpr auto cUntilAsking = 2s, cGap = 1s, cForget = 60s;

    const auto cNow = std::chrono::steady_clock::now();
    std::erase_if(s_unknown, [cNow](const auto& acEntry) { return cNow - acEntry.second.Last > cForget; });
    auto& unknown = s_unknown[aServerId];
    const UI* pUI = UI::Get();
    // While this game stands still nobody is built. And somebody who is only just being handed over is known again in a moment.
    if (cNow - unknown.Last > cGap || SharedCharacter::IsLoadingScreenUp() || (pUI && pUI->IsGamePaused()))
        unknown.Since = cNow;
    unknown.Last = cNow;
    if (cNow - unknown.Since < cUntilAsking || cNow < unknown.Next)
        return false;
    unknown.Next = cNow + std::min<std::chrono::seconds>(5s * (1 << std::min(unknown.Asked, 4u)), 60s);
    ++unknown.Asked;
    return true;
}
} // namespace

// Another player who is near here for the server, but whose copy has no body in this game: it counts as spawned, so nothing would ever
// bring them back, and they're invisible (28/12 14:41). The copy goes, and the server is asked for a new one.
void CharacterService::ProcessUnseenPlayers() const noexcept
{
    struct Unseen
    {
        std::chrono::steady_clock::time_point Since{};
        std::chrono::steady_clock::time_point Seen{};
        uint32_t Tries{};
    };
    static std::unordered_map<uint32_t, Unseen> s_unseen; // By server id
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 500ms;
    const UI* pUI = UI::Get();
    if (!m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp() || (pUI && pUI->IsGamePaused()))
    {
        for (auto& [id, unseen] : s_unseen)
            unseen.Since = cNow;
        return;
    }
    std::erase_if(s_unseen, [cNow](const auto& acEntry) { return cNow - acEntry.second.Seen > 120s; });

    Vector<uint32_t> gone;
    const auto view = m_world.view<RemoteComponent, PlayerComponent>();
    for (const auto entity : view)
    {
        const uint32_t cServerId = view.get<RemoteComponent>(entity).Id;
        const auto* pFormId = m_world.try_get<FormIdComponent>(entity);
        Actor* pActor = pFormId ? Cast<Actor>(TESForm::GetById(pFormId->Id)) : nullptr;
        auto& unseen = s_unseen.try_emplace(cServerId, Unseen{cNow, cNow, 0}).first->second;
        if (cNow - unseen.Seen > 2s) // they were away meanwhile, the body has only just been asked for (28/12 16:49)
            unseen.Since = cNow;
        unseen.Seen = cNow;
        // Too far off for a body, the game has no ground there
        if (const auto* pInterpolation = m_world.try_get<InterpolationComponent>(entity); pInterpolation && PlayerCharacter::Get()->GetWorldSpace())
        {
            const TES* pTES = TES::Get();
            if (!GridCellCoords::IsCellInGridCell(GridCellCoords::CalculateGridCellCoords(pInterpolation->Position.x, pInterpolation->Position.y), GridCellCoords(pTES->centerGridX, pTES->centerGridY), false))
                unseen.Since = cNow;
        }
        if (pActor && pActor->GetNiNode() && !pActor->IsDisabled() && !pActor->IsDeleted())
        {
            unseen.Since = cNow;
            continue;
        }
        if (cNow - unseen.Since < std::min<std::chrono::seconds>(5s * (1 << std::min(unseen.Tries, 4u)), 60s))
            continue;
        unseen.Since = cNow;
        ++unseen.Tries;
        spdlog::warn("Player with server id {:X} has no body here (form {:X}, actor {}), asking for them again, try {}", cServerId, pFormId ? pFormId->Id : 0, pActor != nullptr, unseen.Tries);
        gone.push_back(cServerId);
    }
    for (const uint32_t cServerId : gone)
    {
        NotifyRemoveCharacter remove{};
        remove.ServerId = cServerId;
        OnRemoveCharacter(remove);
        RequestOwnershipClaim request{};
        request.ServerId = cServerId; // without an epoch it's a question
        m_transport.Send(request);
    }
}

void CharacterService::OnReferencesMoveRequest(const ServerReferencesMoveRequest& acMessage) const noexcept
{
    // When it came off the network, not when this frame got to it. Otherwise a long frame on our side would look like
    // network jitter and make every remote actor play further behind for seconds.
    const double cArrivalTime = m_transport.GetMessageReceiveTime();

    auto view = m_world.view<RemoteComponent, InterpolationComponent>();

    for (const auto& [serverId, movement] : acMessage.Updates)
    {
        auto itor = std::find_if(std::begin(view), std::end(view), [serverId = serverId, view](entt::entity entity) { return view.get<RemoteComponent>(entity).Id == serverId; });

        if (itor == std::end(view))
        {
            const auto cEntity = Utils::FindEntityByServerId(serverId);
            const bool cIsKnown = (cEntity && m_world.any_of<LocalComponent, RemoteComponent>(*cEntity)) || m_missingSpawns.find(serverId) != m_missingSpawns.end();
            if (!cIsKnown && !s_takenAway.contains(serverId) && IsMissing(serverId))
            {
                RequestOwnershipClaim request{};
                request.ServerId = serverId; // without an epoch it's a question
                m_transport.Send(request);
                spdlog::info("Server id {:X} moves near here and isn't in this game, asking for them (time {})", serverId, s_unknown[serverId].Asked);
            }
            continue;
        }

        auto& interpolationComponent = view.get<InterpolationComponent>(*itor);

        if (const auto* pFormId = m_world.try_get<FormIdComponent>(*itor))
        {
            s_weaponChecks[pFormId->Id].Wanted = movement.IsWeaponDrawn;
            auto& pose = s_sharedPoses[pFormId->Id];
            if (movement.IsInFurniture)
                pose.Tries = 0;
            pose.IsInFurniture = movement.IsInFurniture;
        }

        InterpolationComponent::TimePoint point;
        point.Tick = acMessage.Tick;
        point.Position = movement.Position;
        point.Rotation = {movement.Rotation.x, 0.f, movement.Rotation.y};
        point.Variables = movement.Variables;
        point.Direction = movement.Direction;
        point.HasLookAt = movement.HasLookAt;
        point.LookOffset = movement.LookOffset;

        InterpolationSystem::AddPoint(interpolationComponent, std::move(point), cArrivalTime);
    }
}

void CharacterService::OnNotifyActionEvents(const NotifyActionEvents& acMessage) const noexcept
{
    auto view = m_world.view<RemoteComponent, RemoteAnimationComponent>();

    for (const auto& [serverId, actions] : acMessage.Actions)
    {
        auto itor = std::find_if(std::begin(view), std::end(view), [serverId = serverId, view](entt::entity entity) { return view.get<RemoteComponent>(entity).Id == serverId; });

        if (itor == std::end(view))
            continue;

        auto& animationComponent = view.get<RemoteAnimationComponent>(*itor);

        // Played once the actor's playback clock reaches their tick, in step with its movement
        for (const auto& action : actions)
        {
            animationComponent.TimePoints.push_back(action);
        }
    }
}

void CharacterService::OnActionEvent(const ActionEvent& acActionEvent) const noexcept
{
    auto view = m_world.view<LocalAnimationComponent, FormIdComponent>();
    const auto itor = std::find_if(std::begin(view), std::end(view), [id = acActionEvent.ActorId, view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (itor != std::end(view))
    {
        auto& localComponent = view.get<LocalAnimationComponent>(*itor);

        localComponent.Append(acActionEvent);
    }
    else if (m_transport.IsOnline())
    {
        // A `LocalAnimationComponent` is not attached yet, but the actor already exists and is running animations

        auto view = m_world.view<FormIdComponent, EarlyAnimationBufferComponent>();
        const auto itor = std::find_if(std::begin(view), std::end(view), [id = acActionEvent.ActorId, view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == id; });

        if (itor != std::end(view))
        {
            view.get<EarlyAnimationBufferComponent>(*itor).Actions.push_back(acActionEvent);
        }
    }
}

void CharacterService::OnFactionsChanges(const NotifyFactionsChanges& acEvent) const noexcept
{
    auto view = m_world.view<RemoteComponent, FormIdComponent, CacheComponent>();

    for (const auto& [id, factions] : acEvent.Changes)
    {
        const auto itor = std::find_if(std::begin(view), std::end(view), [id = id, view](entt::entity entity) { return view.get<RemoteComponent>(entity).Id == id; });

        if (itor != std::end(view))
        {
            auto& formIdComponent = view.get<FormIdComponent>(*itor);

            auto* const pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
            if (!pActor)
                return;

            auto& cacheComponent = view.get<CacheComponent>(*itor);
            cacheComponent.FactionsContent = factions;

            pActor->SetFactions(cacheComponent.FactionsContent);
        }
    }
}

void CharacterService::OnOwnershipTransfer(const NotifyOwnershipTransfer& acMessage) noexcept
{
    if (acMessage.OwnershipEpoch == 0)
    {
        spdlog::warn("Ignored ownership update for actor {:X} because the epoch is invalid", acMessage.ServerId);
        return;
    }

    auto entity = Utils::FindEntityByServerId(acMessage.ServerId);
    if (entity && !m_world.any_of<LocalComponent, RemoteComponent>(*entity))
        entity.reset();

    const uint32_t currentEpoch = entity ? OwnershipSystem::GetOwnershipEpoch(m_world, *entity) : 0;

    if (currentEpoch != 0 && acMessage.OwnershipEpoch <= currentEpoch)
    {
        spdlog::debug("Ignored stale ownership update for actor {:X} at epoch {}; current epoch is {}", acMessage.ServerId, acMessage.OwnershipEpoch, currentEpoch);
        return;
    }

    const bool isLocalOwner = acMessage.OwnerPlayerId == m_transport.GetLocalPlayerId();
    if (!entity)
    {
        if (const auto it = m_missingSpawns.find(acMessage.ServerId); it != m_missingSpawns.end())
        {
            auto& spawn = it.value().Message;
            spawn.OwnershipEpoch = acMessage.OwnershipEpoch;
            spawn.InitialActorValues = acMessage.CurrentActorData.InitialActorValues;
            spawn.InventoryContent = acMessage.CurrentActorData.InitialInventory;
            spawn.IsDead = acMessage.CurrentActorData.IsDead;
            spawn.IsWeaponDrawn = acMessage.CurrentActorData.IsWeaponDrawn;
        }
        // A transfer does not contain enough form data to recreate an unknown actor. Decline so the server can try another loaded client.
        if (isLocalOwner)
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
        else
            spdlog::debug("Ignored ownership update for unknown actor {:X} at epoch {}", acMessage.ServerId, acMessage.OwnershipEpoch);
        return;
    }

    const entt::entity cEntity = *entity;
    const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(cEntity);
    Actor* pActor = pFormIdComponent ? Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)) : nullptr;

    // Preserve the accepted epoch's pick for actors that still need to be created.
    if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(cEntity))
        pWaitingFor3D->SpawnRequest.LeveledNpcPickId = acMessage.LeveledNpcPickId;

    if (isLocalOwner)
    {
        if (!pFormIdComponent || !pActor || !pActor->GetNiNode())
        {
            uint32_t cachedRefId = pFormIdComponent ? pFormIdComponent->Id : 0;
            if (const auto* pRemoteComponent = m_world.try_get<RemoteComponent>(cEntity))
                cachedRefId = pRemoteComponent->CachedRefId;

            if (pActor)
                pActor->GetExtension()->SetRemote(true);

            m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);
            if (m_world.all_of<RemoteComponent>(cEntity))
                m_world.get<RemoteComponent>(cEntity).OwnershipEpoch = acMessage.OwnershipEpoch;
            else if (cachedRefId != 0)
                m_world.emplace<RemoteComponent>(cEntity, acMessage.ServerId, cachedRefId, acMessage.OwnershipEpoch).IsDead = acMessage.CurrentActorData.IsDead;

            spdlog::warn("Declined ownership of actor {:X} at epoch {} because the actor is not ready", acMessage.ServerId, acMessage.OwnershipEpoch);
            DeclineOwnership(acMessage.ServerId, acMessage.OwnershipEpoch);
            return;
        }

        // Reconcile while hooks still treat the actor as remote/non-authoritative.
        pActor->GetExtension()->SetRemote(true);
        m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);
        m_world.emplace_or_replace<RemoteComponent>(cEntity, acMessage.ServerId, pFormIdComponent->Id, acMessage.OwnershipEpoch);

        ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, acMessage.CurrentActorData, true, true);
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId);
        PlaceLikeServer(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);

        DeleteRemoteEntityComponents(cEntity);
        CacheSystem::Setup(m_world, cEntity, pActor);
        m_world.emplace_or_replace<LocalAnimationComponent>(cEntity);
        auto& localComponent = m_world.emplace_or_replace<LocalComponent>(cEntity, acMessage.ServerId, acMessage.OwnershipEpoch);
        localComponent.IsDead = acMessage.CurrentActorData.IsDead;
        localComponent.IsWeaponDrawn = acMessage.CurrentActorData.IsWeaponDrawn;

        // LocalComponent is installed only after canonical reconciliation is complete.
        pActor->GetExtension()->SetRemote(false);
        m_newlyOwned[pActor->formID] = std::chrono::steady_clock::now();
        spdlog::info("Gained ownership of actor {:X} at epoch {}", acMessage.ServerId, acMessage.OwnershipEpoch);
        return;
    }

    if (pActor)
        pActor->GetExtension()->SetRemote(true);

    m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);

    if (pFormIdComponent)
    {
        m_world.emplace_or_replace<RemoteComponent>(cEntity, acMessage.ServerId, pFormIdComponent->Id, acMessage.OwnershipEpoch).IsDead = acMessage.CurrentActorData.IsDead;

        // The new owner carries on from its own, older view of the actor and stamps snapshots with its own clock, so the
        // previous owner's snapshots and timing estimates would only drag the actor back. Start over from where it is now.
        const auto* pOldInterpolationComponent = m_world.try_get<InterpolationComponent>(cEntity);
        const glm::vec3 cPosition = pActor ? pActor->position : (pOldInterpolationComponent ? pOldInterpolationComponent->Position : glm::vec3{});
        InterpolationSystem::Setup(m_world, cEntity).Position = cPosition;

        if (!m_world.all_of<RemoteAnimationComponent>(cEntity))
            AnimationSystem::Setup(m_world, cEntity);
    }
    else if (auto* pRemoteComponent = m_world.try_get<RemoteComponent>(cEntity))
    {
        pRemoteComponent->OwnershipEpoch = acMessage.OwnershipEpoch;
        pRemoteComponent->IsDead = acMessage.CurrentActorData.IsDead;
    }

    ReconcileActorData(cEntity, pActor, acMessage.OwnershipEpoch, acMessage.CurrentActorData, pActor && pActor->GetNiNode(), false);
    if (pActor)
        ApplyLeveledNpcPick(pActor, acMessage.LeveledNpcPickId);

    spdlog::info("Actor {:X} is now owned by player {:X} at epoch {}", acMessage.ServerId, acMessage.OwnerPlayerId, acMessage.OwnershipEpoch);

    // The leader owns every actor it has loaded. It gets here when an actor went to someone else while the leader wasn't
    // ready for it, or when a stale claim was answered with the current owner. Without 3D the grant would only be declined.
    if (pFormIdComponent && pActor && pActor->GetNiNode() && !m_world.all_of<WaitingFor3D>(cEntity))
        ProcessNewEntity(cEntity);
}

void CharacterService::OnRemoveCharacter(const NotifyRemoveCharacter& acMessage) const noexcept
{
    m_missingSpawns.erase(acMessage.ServerId);
    s_takenAway.erase(acMessage.ServerId);
    const auto entity = Utils::FindEntityByServerId(acMessage.ServerId);
    if (!entity || !m_world.any_of<LocalComponent, RemoteComponent>(*entity))
        return;

    const entt::entity cEntity = *entity;
    const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(cEntity);
    Actor* pActor = pFormIdComponent ? Cast<Actor>(TESForm::GetById(pFormIdComponent->Id)) : nullptr;
    if (const auto* pRemote = m_world.try_get<RemoteComponent>(cEntity); pRemote && !pFormIdComponent && pRemote->CachedRefId >= 0xFF000000)
    {
        // Its shape is still loading, so it isn't noted there yet. It would stay behind
        const auto forms = m_world.view<FormIdComponent>();
        Actor* pBody = Cast<Actor>(TESForm::GetById(pRemote->CachedRefId));
        if (pBody && pBody->GetExtension()->IsRemote() && std::none_of(forms.begin(), forms.end(), [&](const auto aOther) { return forms.get<FormIdComponent>(aOther).Id == pRemote->CachedRefId; }))
            pActor = pBody;
    }

    // The body goes for everybody. Asked for again it would be handed around forever
    if (acMessage.IsTakenAway)
    {
        spdlog::info("Server id {:X} is taken away for everybody, form id: {:X}", acMessage.ServerId, pActor ? pActor->formID : 0);
        if (m_world.all_of<LocalComponent>(cEntity))
            m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);
        else
            DeleteRemoteEntityComponents(cEntity);
        if (pActor && pActor->IsTemporary())
            CharacterService::DeleteTempActor(pActor->formID);
        else if (pActor)
        {
            pActor->GetExtension()->SetRemote(false);
            if (pActor->IsDead() && !pActor->IsDisabled())
                pActor->Disable();
        }
        return;
    }

    if (m_world.all_of<LocalComponent>(cEntity))
    {
        // The server only drops an actor once nobody accepts it, so we can still be holding it as local when our assignment
        // request was answered after we had declined the same grant. Streaming it under the old id would sync nothing.
        // A soldier the server doesn't need any more is really gone. Asked for again they'd be there twice, once here and once
        // wherever the army is by then. One this game took over from another has no tag here (232 stood around Whiterun when the
        // battle knew of 25, 29/12, 06:05).
        const bool cIsSoldier = pActor && pActor->IsTemporary() && (m_world.ctx().at<WorldActorsService>().GetSpawnTag(pActor->formID).ModId == NotifySpawnEnemies::kPartnerTag || m_world.ctx().at<WorldActorsService>().GetSpawnTag(pActor->formID).ModId == NotifySpawnEnemies::kCartTag || m_world.ctx().at<WorldActorsService>().GetSpawnTag(pActor->formID).ModId == NotifySpawnEnemies::kThiefTag || ShackleService::IsSeated(pActor) || NotifySpawnEnemies::IsOurs(m_world.ctx().at<WorldActorsService>().GetSpawnTag(pActor->formID)) || m_world.ctx().at<BattleService>().IsFromWar(pActor));
        if (!cIsSoldier)
            spdlog::warn("Server removed actor {:X} while it is still owned locally", acMessage.ServerId);
        m_world.remove<LocalAnimationComponent, LocalComponent>(cEntity);
        if (cIsSoldier)
        {
            CharacterService::DeleteTempActor(pActor->formID);
            pActor = nullptr;
        }
    }
    else
    {
        if (pActor && pActor->IsTemporary())
        {
            CharacterService::DeleteTempActor(pActor->formID);
            pActor = nullptr;
        }
        else if (pActor)
            pActor->GetExtension()->SetRemote(false);

        DeleteRemoteEntityComponents(cEntity);
    }

    // Nobody owns the actor on the server anymore, so if it is still loaded here, ask for it instead of running it unsynced.
    if (pActor && pActor->GetNiNode() && !pActor->GetExtension()->IsPlayer())
    {
        spdlog::info("Requesting assignment of actor {:X} after the server removed it, server id: {:X}", pActor->formID, acMessage.ServerId);
        ProcessNewEntity(cEntity);
    }
}

void CharacterService::OnNotifyRespawn(const NotifyRespawn& acMessage) const noexcept
{
    auto view = m_world.view<FormIdComponent, RemoteComponent>();
    const auto entityIt = std::find_if(view.begin(), view.end(), [view, id = acMessage.ActorId](auto aEntity) { return view.get<RemoteComponent>(aEntity).Id == id; });

    if (entityIt == view.end())
    {
        spdlog::error("Actor to respawn not found in: {:X}", acMessage.ActorId);
        return;
    }

    const auto cId = *entityIt;

    auto& formIdComponent = view.get<FormIdComponent>(cId);
    CancelServerAssignment(*entityIt, formIdComponent.Id);

    m_world.remove<EarlyAnimationBufferComponent>(cId);

    if (m_world.all_of<FormIdComponent>(cId))
        m_world.remove<FormIdComponent>(cId);

    if (m_world.orphan(cId))
        m_world.destroy(cId);

    RequestRespawn request;
    request.ActorId = acMessage.ActorId;

    m_transport.Send(request);
}

void CharacterService::OnBeastFormChange(const BeastFormChangeEvent& acEvent) const noexcept
{
    auto view = m_world.view<FormIdComponent>();

    const auto it = std::find_if(view.begin(), view.end(), [view](auto entity) { return view.get<FormIdComponent>(entity).Id == 0x14; });

    std::optional<uint32_t> serverIdRes = Utils::GetServerId(*it);
    if (!serverIdRes.has_value())
    {
        spdlog::error("{}: failed to find server id", __FUNCTION__);
        return;
    }

    uint32_t serverId = serverIdRes.value();

    RequestRespawn request;
    request.ActorId = serverId;

    Actor* pActor = Utils::GetByServerId<Actor>(serverId);
    if (!pActor)
    {
        spdlog::warn(__FUNCTION__ ": could not find actor for server id {:X}", serverId);
        return;
    }

    TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (!pNpc)
    {
        spdlog::warn(__FUNCTION__ ": could not find actor baseform for server id {:X}", serverId);
        return;
    }

    pNpc->Serialize(&request.AppearanceBuffer);
    request.ChangeFlags = pNpc->GetChangeFlags();

    m_transport.Send(request);
}

void CharacterService::OnMountEvent(const MountEvent& acEvent) const noexcept
{
    auto view = m_world.view<FormIdComponent>();

    const auto riderIt = std::find_if(std::begin(view), std::end(view), [id = acEvent.RiderID, view](auto entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (riderIt == std::end(view))
    {
        spdlog::warn("Rider not found, form id: {:X}", acEvent.RiderID);
        return;
    }

    const entt::entity cRiderEntity = *riderIt;
    const auto* pRiderLocalComponent = m_world.try_get<LocalComponent>(cRiderEntity);
    if (!pRiderLocalComponent)
        return;

    const auto mountIt = std::find_if(std::begin(view), std::end(view), [id = acEvent.MountID, view](auto entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (mountIt == std::end(view))
    {
        spdlog::warn("Mount not found, form id: {:X}", acEvent.MountID);
        return;
    }

    const entt::entity cMountEntity = *mountIt;

    uint32_t mountServerId = 0;
    uint32_t mountOwnershipEpoch = 0;
    if (const auto* pMountLocalComponent = m_world.try_get<LocalComponent>(cMountEntity))
    {
        mountServerId = pMountLocalComponent->Id;
        mountOwnershipEpoch = pMountLocalComponent->OwnershipEpoch;
    }
    else if (const auto* pMountRemoteComponent = m_world.try_get<RemoteComponent>(cMountEntity))
    {
        mountServerId = pMountRemoteComponent->Id;
        mountOwnershipEpoch = pMountRemoteComponent->OwnershipEpoch;
    }
    else
        return;

    MountRequest request{};
    request.RiderId = pRiderLocalComponent->Id;
    request.RiderOwnershipEpoch = pRiderLocalComponent->OwnershipEpoch;
    request.MountId = mountServerId;
    request.MountOwnershipEpoch = mountOwnershipEpoch;

    m_transport.Send(request);
}

void CharacterService::OnNotifyMount(const NotifyMount& acMessage) const noexcept
{
    if (acMessage.Kind != MountRequest::kGetsOn)
        return; // see RiderService
    auto remoteView = m_world.view<RemoteComponent, FormIdComponent>();

    const auto riderIt = std::find_if(std::begin(remoteView), std::end(remoteView), [remoteView, Id = acMessage.RiderId](auto entity) { return remoteView.get<RemoteComponent>(entity).Id == Id; });

    if (riderIt == std::end(remoteView))
    {
        spdlog::warn("Rider with remote id {:X} not found.", acMessage.RiderId);
        return;
    }

    auto& riderFormIdComponent = remoteView.get<FormIdComponent>(*riderIt);
    TESForm* pRiderForm = TESForm::GetById(riderFormIdComponent.Id);
    Actor* pRider = Cast<Actor>(pRiderForm);
    if (!pRider)
        return;

    const auto mountIt = std::find_if(std::begin(remoteView), std::end(remoteView), [remoteView, Id = acMessage.MountId](auto entity) { return remoteView.get<RemoteComponent>(entity).Id == Id; });
    if (mountIt == std::end(remoteView))
    {
        spdlog::warn("Cannot apply mount update because mount {:X} is unavailable", acMessage.MountId);
        return;
    }

    const auto& mountFormIdComponent = remoteView.get<FormIdComponent>(*mountIt);
    Actor* pMount = Cast<Actor>(TESForm::GetById(mountFormIdComponent.Id));
    if (!pMount)
        return;

    pRider->InitiateMountPackage(pMount);
}

void CharacterService::OnInitPackageEvent(const InitPackageEvent& acEvent) const noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>();

    const auto actorIt = std::find_if(std::begin(view), std::end(view), [id = acEvent.ActorId, view](auto entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (actorIt == std::end(view))
        return;

    const entt::entity cActorEntity = *actorIt;

    std::optional<uint32_t> actorServerIdRes = Utils::GetServerId(cActorEntity);
    if (!actorServerIdRes.has_value())
    {
        spdlog::error("{}: failed to find server id", __FUNCTION__);
        return;
    }

    NewPackageRequest request;
    request.ActorId = actorServerIdRes.value();
    if (!m_world.GetModSystem().GetServerModId(acEvent.PackageId, request.PackageId.ModId, request.PackageId.BaseId))
        return;

    m_transport.Send(request);
}

void CharacterService::OnNotifyNewPackage(const NotifyNewPackage& acMessage) const noexcept
{
    auto remoteView = m_world.view<RemoteComponent, FormIdComponent>();
    const auto remoteIt = std::find_if(std::begin(remoteView), std::end(remoteView), [remoteView, Id = acMessage.ActorId](auto entity) { return remoteView.get<RemoteComponent>(entity).Id == Id; });

    if (remoteIt == std::end(remoteView))
    {
        spdlog::warn("Actor for package with remote id {:X} not found.", acMessage.ActorId);
        return;
    }

    auto formIdComponent = remoteView.get<FormIdComponent>(*remoteIt);

    const TESForm* pForm = TESForm::GetById(formIdComponent.Id);
    Actor* pActor = Cast<Actor>(pForm);

    const uint32_t cPackageFormId = World::Get().GetModSystem().GetGameId(acMessage.PackageId);
    const TESForm* pPackageForm = TESForm::GetById(cPackageFormId);
    if (!pPackageForm)
    {
        spdlog::warn("Actor package not found, base id: {:X}, mod id: {:X}", acMessage.PackageId.BaseId, acMessage.PackageId.ModId);
        return;
    }

    TESPackage* pPackage = Cast<TESPackage>(pPackageForm);

    pActor->SetPackage(pPackage);
}

void CharacterService::OnAddExperienceEvent(const AddExperienceEvent& acEvent) noexcept
{
    m_cachedExperience += acEvent.Experience;
}

void CharacterService::OnNotifySyncExperience(const NotifySyncExperience& acMessage) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();

    if (PlayerCharacter::LastUsedCombatSkill == -1)
        return;

    pPlayer->AddSkillExperience(PlayerCharacter::LastUsedCombatSkill, acMessage.Experience);
}

// Whether the phase waits on a package of an NPC remote here. Packages only complete on the client running the NPC's AI,
// so this copy of the scene can't get past the phase on its own.
static bool IsPhaseStuckOnRemotePackage(BGSScene* apScene, uint32_t aPhaseIndex) noexcept
{
    // A phase with completion conditions ends once they pass, even mid-action, so this copy catches up within milliseconds.
    const BGSScenePhase* pPhase = apScene->phases[aPhaseIndex];
    if (!pPhase || pPhase->HasCompletionConditions())
        return false;

    for (BGSSceneAction* pAction : apScene->actions)
    {
        if (!pAction || pAction->GetType() != BGSSceneAction::Type::kPackage || !pAction->BlocksPhase(aPhaseIndex))
            continue;

        Actor* pActor = Cast<Actor>(apScene->owningQuest ? apScene->owningQuest->GetAliasedRef(pAction->actorId) : nullptr);
        ActorExtension* pExtension = pActor ? pActor->GetExtension() : nullptr;
        if (pExtension && pExtension->IsRemote())
            return true;
    }

    return false;
}

// Whether the local copy of the line's scene voices it itself or already did, so the sender's would cut it off and end the
// phase early. A copy stuck in an earlier phase on a remote NPC's package never reaches the line, so it plays the sender's.
static bool IsLineVoicedByLocalScene(Actor* apActor, const GameId& acSceneId, uint32_t aScenePhase) noexcept
{
    BGSScene* pScene = apActor->GetCurrentScene();
    if (!acSceneId || !pScene || !pScene->isPlaying || pScene->formID != World::Get().GetModSystem().GetGameId(acSceneId))
        return false;

    // At or past the sender's phase. A phase index past the end means the scene is starting or ending here.
    const uint32_t cPhase = pScene->currentPhaseIndex;
    if (cPhase >= aScenePhase || cPhase >= pScene->phases.length)
        return true;

    return !IsPhaseStuckOnRemotePackage(pScene, cPhase);
}

void CharacterService::OnDialogueEvent(const DialogueEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    auto entityIt = std::find_if(view.begin(), view.end(), [view, formId = acEvent.ActorID](auto entity) { return view.get<FormIdComponent>(entity).Id == formId; });

    if (entityIt == view.end())
        return;

    auto serverIdRes = Utils::GetServerId(*entityIt);
    if (!serverIdRes)
    {
        spdlog::error("{}: server id not found for form id {:X}", __FUNCTION__, acEvent.ActorID);
        return;
    }

    DialogueRequest request{};
    request.ServerId = serverIdRes.value();
    request.SoundFilename = acEvent.VoiceFile;
    if (acEvent.SceneID && m_world.GetModSystem().GetServerModId(acEvent.SceneID, request.SceneId))
        request.ScenePhase = acEvent.ScenePhase;

    m_transport.Send(request);
}

void CharacterService::OnNotifyDialogue(const NotifyDialogue& acMessage) noexcept
{
    // A member can initiate dialogue with an NPC owned by this client.
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ServerId);
    if (!pActor)
        return;

    // Every client plays scenes itself, the local copy usually voices the line. Menu and other-scene lines still play.
    if (IsLineVoicedByLocalScene(pActor, acMessage.SceneId, acMessage.ScenePhase))
    {
        spdlog::info(
            "Skipping remote dialogue for actor {:X}, sender's phase {}, it plays the same scene {:X} here, file: {}", pActor->formID, acMessage.ScenePhase,
            pActor->GetCurrentScene()->formID, acMessage.SoundFilename);
        return;
    }

    pActor->StopCurrentDialogue(true);
    pActor->SpeakSound(acMessage.SoundFilename.c_str());
}

void CharacterService::OnSubtitleEvent(const SubtitleEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
    auto entityIt = std::find_if(view.begin(), view.end(), [view, formId = acEvent.SpeakerID](auto entity) { return view.get<FormIdComponent>(entity).Id == formId; });

    if (entityIt == view.end())
        return;

    auto serverIdRes = Utils::GetServerId(*entityIt);
    if (!serverIdRes)
    {
        spdlog::error("{}: server id not found for form id {:X}", __FUNCTION__, acEvent.SpeakerID);
        return;
    }

    SubtitleRequest request{};
    request.ServerId = serverIdRes.value();
    request.Text = acEvent.Text;
    request.TopicFormId = acEvent.TopicFormID;
    if (acEvent.SceneID && m_world.GetModSystem().GetServerModId(acEvent.SceneID, request.SceneId))
        request.ScenePhase = acEvent.ScenePhase;

    m_transport.Send(request);
}

void CharacterService::OnNotifySubtitle(const NotifySubtitle& acMessage) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.ServerId);
    if (!pActor)
        return;

    // The local copy of the scene shows its own subtitle, see OnNotifyDialogue. Only the actor's own voice line ending
    // hides a subtitle, so a remote one arriving after the local line has finished would stay on screen.
    if (IsLineVoicedByLocalScene(pActor, acMessage.SceneId, acMessage.ScenePhase))
        return;

    // This is only for fallout 4
    TESTopicInfo* pInfo = nullptr;
    pInfo = Cast<TESTopicInfo>(TESForm::GetById(acMessage.TopicFormId));

    SubtitleManager::Get()->ShowSubtitle(pActor, acMessage.Text.c_str(), pInfo);
}

// The server window's /mend: a teleport without a place. With this instead of a mod it's a number of this game
static constexpr uint32_t kStray = 0xFFFFFFFF;

static void Mend(World& aWorld, const NotifyActorTeleport& acMessage) noexcept
{
    const bool cIsStray = acMessage.FormId.ModId == kStray;
    const uint32_t cId = cIsStray ? acMessage.FormId.BaseId : aWorld.GetModSystem().GetGameId(acMessage.FormId);
    Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
    if (!pActor || pActor == PlayerCharacter::Get() || pActor->IsDeleted() || pActor->IsDisabled() || !pActor->GetNiNode())
        return;

    const auto cView = aWorld.view<FormIdComponent>();
    const auto cIt = std::find_if(cView.begin(), cView.end(), [&cView, cId](const auto aEntity) { return cView.get<FormIdComponent>(aEntity).Id == cId; });
    const bool cIsPlayer = pActor->GetExtension()->IsPlayer();
    if (cIsStray)
    {
        // Another player's body, and that player has another one: nothing knows this one as theirs
        if (!pActor->IsTemporary() || !pActor->GetExtension()->IsRemotePlayer() || (cIt != cView.end() && aWorld.any_of<PlayerComponent, RemoteComponent>(*cIt)))
        {
            spdlog::warn("Mending: {:X} belongs to somebody, it stays", cId);
            return;
        }
        spdlog::warn("Mending: body {:X} belongs to nobody, removing it", cId);
        RemoveForGood(pActor);
        return;
    }

    if (cIsPlayer || pActor->GetExtension()->IsRemotePlayer() || pActor->IsMount() || pActor->IsInCombat() || !pActor->parentCell || pActor->actorState.IsBleedingOut())
    {
        spdlog::info("Mending: {:X} is left alone, player {}, in a fight {}", cId, cIsPlayer, pActor->IsInCombat());
        return;
    }
    const NiPoint3 cFrom = pActor->position;
    const glm::vec3 cTo(acMessage.Position.x, acMessage.Position.y, acMessage.Position.z);
    const bool cIsMoved = cTo.x != 0.f || cTo.y != 0.f || cTo.z != 0.f;
    if (cIsMoved && glm::distance(cTo, glm::vec3(cFrom.x, cFrom.y, cFrom.z)) > 3000.f)
    {
        spdlog::warn("Mending: {:X} is somewhere else by now", cId);
        return;
    }
    NiPoint3 to = cFrom;
    if (cIsMoved)
    {
        to.x = cTo.x;
        to.y = cTo.y;
        to.z = cTo.z;
    }
    spdlog::info("Mending: {:X} from {:.0f} {:.0f} {:.0f} to {:.0f} {:.0f} {:.0f}", cId, cFrom.x, cFrom.y, cFrom.z, to.x, to.y, to.z);
    pActor->MoveTo(pActor->parentCell, to); // builds them anew, which also ends a pose that got stuck
}

void CharacterService::OnNotifyActorTeleport(const NotifyActorTeleport& acMessage) noexcept
{
    if (!acMessage.WorldSpaceId && !acMessage.CellId)
    {
        Mend(m_world, acMessage);
        return;
    }

    auto& modSystem = m_world.GetModSystem();

    const uint32_t cActorId = World::Get().GetModSystem().GetGameId(acMessage.FormId);
    Actor* pActor = Cast<Actor>(TESForm::GetById(cActorId));
    if (!pActor)
    {
        spdlog::error(__FUNCTION__ ": failed to retrieve actor to teleport.");
        return;
    }

    // Moving somebody builds them anew. An elk and a deer at the edge of what both games had loaded lost their bodies for that, were
    // given back, moved in the other game and lost there as well, twice a second for four minutes (13:41, 27/12). Whoever is there
    // already, or stands here close by, stays: whoever runs them next puts them right if they have to be.
    if (IsHeld(cActorId) || IsAt(pActor, acMessage.WorldSpaceId, acMessage.CellId, glm::vec3(acMessage.Position.x, acMessage.Position.y, acMessage.Position.z), pActor->GetNiNode() ? 1000.f : 100.f))
        return;

    MoveActor(pActor, acMessage.WorldSpaceId, acMessage.CellId, acMessage.Position);

    spdlog::info("Successfully teleported actor, form id: {:X}, world space: {:X}, cell: {:X}, position: ({}, {}, {})", pActor->formID, acMessage.WorldSpaceId.BaseId, acMessage.CellId.BaseId, acMessage.Position.x, acMessage.Position.y, acMessage.Position.z);
}

void CharacterService::OnPartyJoinedEvent(const PartyJoinedEvent& acEvent) noexcept
{
    // Takes ownership of all actors
    if (acEvent.IsLeader)
    {
        auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
        Vector<entt::entity> entities(view.begin(), view.end());

        for (auto entity : entities)
            ProcessNewEntity(entity);
    }
}

// An actor this game runs from now on goes on from where the server has it. Small differences are only the delay.
void CharacterService::PlaceLikeServer(Actor* apActor, const GameId& acWorldSpaceId, const GameId& acCellId, const Vector3_NetQuantize& acPosition) const noexcept
{
    const float cX = apActor->position.x - acPosition.x, cY = apActor->position.y - acPosition.y, cZ = apActor->position.z - acPosition.z;
    if ((!acWorldSpaceId && !acCellId) || cX * cX + cY * cY + cZ * cZ < 100.f * 100.f || apActor->IsMount() || BattleService::IsLedOut(apActor->formID) || IsHeld(apActor->formID))
        return;
    spdlog::info("Actor {:X} goes to where the server has it, {:.0f} units away", apActor->formID, std::sqrt(cX * cX + cY * cY + cZ * cZ));
    MoveActor(apActor, acWorldSpaceId, acCellId, acPosition);
}

bool CharacterService::PutThere(Actor* apActor, const GameId& acWorldSpaceId, const GameId& acCellId, const Vector3_NetQuantize& acPosition) const noexcept
{
    if ((!acWorldSpaceId && !acCellId) || IsHeld(apActor->formID) || BattleService::IsLedOut(apActor->formID))
        return false;
    MoveActor(apActor, acWorldSpaceId, acCellId, acPosition);
    return true;
}

bool CharacterService::BuildAnew(Actor* apActor) const noexcept
{
    if (!apActor->parentCell || IsHeld(apActor->formID) || BattleService::IsLedOut(apActor->formID))
        return false;
    const NiPoint3 cAt = apActor->position;
    apActor->MoveTo(apActor->parentCell, cAt); // also ends a pose that got stuck
    return true;
}

void CharacterService::MoveActor(const Actor* apActor, const GameId& acWorldSpaceId, const GameId& acCellId, const Vector3_NetQuantize& acPosition) const noexcept
{
    TESObjectCELL* pCell = nullptr;
    if (!acWorldSpaceId)
    {
        const uint32_t cCellId = m_world.GetModSystem().GetGameId(acCellId);
        pCell = Cast<TESObjectCELL>(TESForm::GetById(cCellId));
    }
    // In case of lazy-loading of exterior cells
    else
    {
        const uint32_t cWorldSpaceId = m_world.GetModSystem().GetGameId(acWorldSpaceId);
        TESWorldSpace* const pWorldSpace = Cast<TESWorldSpace>(TESForm::GetById(cWorldSpaceId));
        if (pWorldSpace)
        {
            GridCellCoords coordinates = GridCellCoords::CalculateGridCellCoords(acPosition);
            pCell = pWorldSpace->GetCellForMove(coordinates.X, coordinates.Y);
        }
    }

    if (!pCell)
    {
        spdlog::error(__FUNCTION__ ": failed to fetch cell to teleport, actor: {:X}, worldspace: {:X}, cell: {:X}, position: {}, {}, {}", apActor->formID, acWorldSpaceId.BaseId, acCellId.BaseId, acPosition.x, acPosition.y, acPosition.z);
        return;
    }

    apActor->MoveTo(pCell, acPosition);
}

void CharacterService::ProcessNewEntity(entt::entity aEntity) const noexcept
{
    if (!m_transport.IsOnline())
        return;

    auto& formIdComponent = m_world.get<FormIdComponent>(aEntity);

    Actor* const pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
    if (!pActor)
    {
        spdlog::warn(__FUNCTION__ ": actor for new entity not found, form id: {:X}", formIdComponent.Id);
        return;
    }

    if (auto* pRemoteComponent = m_world.try_get<RemoteComponent>(aEntity); pRemoteComponent)
    {
        // TODO(cosideci): don't just take all actors (i.e. from other parties),
        // maybe check it server side, add a variable to the request.
        if (m_world.GetPartyService().IsLeader() && !pActor->IsTemporary() && !pActor->IsMount())
        {
            spdlog::info("Sending ownership claim for actor {:X} with server id {:X}", pActor->formID, pRemoteComponent->Id);

            RequestOwnership(pActor->formID, pRemoteComponent->Id, aEntity);
        }
        else
            spdlog::info("New entity remotely managed, form id: {:X}, server id: {:X}", pActor->formID, pRemoteComponent->Id);

        return;
    }

    if (m_world.any_of<RemoteComponent, LocalComponent, WaitingForAssignmentComponent>(aEntity))
        return;

    CacheSystem::Setup(World::Get(), aEntity, pActor);

    RequestServerAssignment(aEntity);
}

// A stored world can carry the correction another player's game made to an enemy's health (see ProcessLeveledConforms), on
// top of a base that isn't the same any more: rabbits with -12 health, bandits twice as tough. An ordinary enemy's most
// health is its base; the few named ones a quest changed on purpose are only touched when it makes no sense at all.
static void RepairMaxValues(Actor* apActor) noexcept
{
    constexpr uint32_t kUnique = 1 << 5;
    const auto* pNpc = Cast<TESNPC>(apActor->baseForm);
    if (!pNpc || apActor->IsDead())
        return;
    for (uint32_t id : {ActorValueInfo::kHealth, ActorValueInfo::kMagicka, ActorValueInfo::kStamina})
    {
        const float cBase = apActor->actorValueOwner.GetBaseValue(id), cMax = apActor->GetActorPermanentValue(id);
        if (cBase <= 0.f || std::abs(cMax - cBase) < 0.5f)
            continue;
        if ((pNpc->actorData.actorBaseFlags & kUnique) && cMax > 0.f)
            continue;
        spdlog::info("Shared world: actor {:X} had at most {} of value {}, its base is {}", apActor->formID, cMax, id, cBase);
        apActor->ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, id, cBase);
    }
}

void CharacterService::RequestServerAssignment(const entt::entity aEntity) const noexcept
{
    if (!m_transport.IsOnline())
        return;

    static uint32_t sCookieSeed = 0;

    const auto& formIdComponent = m_world.get<FormIdComponent>(aEntity);

    auto* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
    if (!pActor)
        return;

    TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (!pNpc)
        return;

    AssignCharacterRequest message{};

    message.Cookie = sCookieSeed;

    if (!m_world.GetModSystem().GetServerModId(formIdComponent.Id, message.ReferenceId))
    {
        spdlog::error("Server reference id not found for form id {:X}", formIdComponent.Id);
        return;
    }

    if (!m_world.GetModSystem().GetServerModId(pActor->parentCell->formID, message.CellId))
    {
        spdlog::error("Server cell id not found for cell id {:X}", pActor->parentCell->formID);
        return;
    }

    if (const auto pWorldSpace = pActor->GetWorldSpace())
    {
        if (!m_world.GetModSystem().GetServerModId(pWorldSpace->formID, message.WorldSpaceId))
            return;
    }

    message.Position = pActor->position;
    message.Rotation.x = pActor->rotation.x;
    message.Rotation.y = pActor->rotation.z;

    // Serialize the base form
    const auto isPlayer = (formIdComponent.Id == 0x14);
    const auto isTemporary = pActor->formID >= 0xFF000000;

    if (isPlayer)
    {
        pNpc->MarkChanged(0x2000800);
    }

    const auto changeFlags = pNpc->GetChangeFlags();

    if (isPlayer || changeFlags != 0)
    {
        message.ChangeFlags = changeFlags;
        pNpc->Serialize(&message.AppearanceBuffer);
    }

    if (isPlayer)
    {
        auto& entries = message.FaceTints.Entries;

        const auto& tints = PlayerCharacter::Get()->GetTints();

        entries.resize(tints.length);

        for (auto i = 0u; i < tints.length; ++i)
        {
            entries[i].Alpha = tints[i]->alpha;
            entries[i].Color = tints[i]->color;
            entries[i].Type = tints[i]->type;

            if (tints[i]->texture)
                entries[i].Name = tints[i]->texture->name.AsAscii();
        }
    }

    if (isPlayer)
    {
        auto& questLog = message.QuestContent.Entries;
        auto& modSystem = m_world.GetModSystem();

        for (const auto& objective : PlayerCharacter::Get()->objectives)
        {
            auto* pQuest = objective.instance->quest;
            if (!pQuest)
                continue;

            if (!QuestService::IsNonSyncableQuest(pQuest))
            {
                GameId id{};

                if (modSystem.GetServerModId(pQuest->formID, id))
                {
                    auto& entry = questLog.emplace_back();
                    entry.Stage = pQuest->currentStage;
                    entry.Id = id;
                }
            }
        }

        // remove duplicates
        const auto ip = std::unique(questLog.begin(), questLog.end());
        questLog.resize(std::distance(questLog.begin(), ip));
    }

    if (!isPlayer)
        RepairMaxValues(pActor);
    message.CurrentActorData = BuildActorData(pActor);

    message.FactionsContent = pActor->GetFactions();
    message.IsDragon = pActor->IsDragon();
    message.IsMount = pActor->IsMount();
    message.IsPlayerSummon = pActor->GetCommandingActor() && pActor->GetCommandingActor()->formID == 0x14;

    if (const TESNPC* pPick = pActor->GetLeveledPick())
    {
        const uint32_t pickFormId = pPick->formID;
        if (m_world.GetModSystem().GetServerModId(pickFormId, message.LeveledNpcPickId))
            spdlog::info("Captured leveled NPC pick {:X} for actor {:X} (base {:X})", pickFormId, pActor->formID, pNpc->formID);
        else
            spdlog::warn("Leveled NPC pick {:X} has no server id, identity sync skipped", pickFormId);
    }
    else if (pNpc->IsTemporary())
    {
        spdlog::info("No leveled pick recoverable for temp base {:X} (actor {:X}), identity sync unavailable", pNpc->formID, pActor->formID);
    }

    // Who they are, not whose face they have. The others make them from the pick, and take the name from here.
    TESNPC* const pOriginal = isTemporary && message.LeveledNpcPickId != GameId{} ? LeveledNpcSystem::GetOriginalBase(pActor) : nullptr;
    if (pOriginal && !pOriginal->IsTemporary())
        pNpc = pOriginal;
    else if (pNpc->IsTemporary())
        pNpc = pNpc->GetTemplateBase();

    if (isTemporary)
    {
        if (pNpc && !m_world.GetModSystem().GetServerModId(pNpc->formID, message.FormId))
        {
            spdlog::error("Server NPC form id not found for form id {:X}", pNpc->formID);
            return;
        }
    }
    else if (!isPlayer && pNpc && !pNpc->IsTemporary())
        m_world.GetModSystem().GetServerModId(pNpc->formID, message.FormId); // who it is, for games that don't have it loaded

    if (isTemporary)
        message.SpawnTag = m_world.ctx().at<WorldActorsService>().GetSpawnTag(formIdComponent.Id);

    // Serialize actions
    auto* const pExtension = pActor->GetExtension();

    // How they sit matters more than what they do there
    message.LatestAction = pActor->actorState.IsInFurniture() && !pExtension->PoseAnimation.EventName.empty() ? pExtension->PoseAnimation : pExtension->LatestAnimation;
    pActor->SaveAnimationVariables(message.LatestAction.Variables);

    spdlog::info("Request id: {:X}, cookie: {:X}, entity: {:X}", formIdComponent.Id, sCookieSeed, to_integral(aEntity));
    if (s_releases.erase(formIdComponent.Id))
        spdlog::info("{:X} is back before they were given back", formIdComponent.Id);

    if (m_transport.Send(message))
    {
        m_world.emplace<WaitingForAssignmentComponent>(aEntity, sCookieSeed);

        sCookieSeed++;
    }
}

void CharacterService::ProcessBounces() const noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = s_releases.begin(); it != s_releases.end();)
    {
        if (cNow - it->second.At < kStaysOurs)
        {
            ++it;
            continue;
        }
        spdlog::info("{:X} didn't come back, giving them back, server id: {:X}", it->first, it->second.Request.ServerId);
        m_transport.Send(it->second.Request);
        it = s_releases.erase(it);
    }
    for (auto it = s_bounces.begin(); it != s_bounces.end();)
    {
        const bool cWasHeld = it->second.HeldUntil != std::chrono::steady_clock::time_point{};
        if (cNow < it->second.HeldUntil || cNow - it->second.Since < kBounceWindow)
        {
            ++it;
            continue;
        }
        const auto cView = m_world.view<FormIdComponent>();
        const bool cIsKnown = std::any_of(cView.begin(), cView.end(), [&](auto aEntity) { return cView.get<FormIdComponent>(aEntity).Id == it->first; });
        if (cWasHeld && !cIsKnown)
        {
            if (Actor* pActor = Cast<Actor>(TESForm::GetById(it->first)))
                pActor->GetExtension()->SetRemote(false);
        }
        it = s_bounces.erase(it);
    }
}

void CharacterService::CancelServerAssignment(const entt::entity aEntity, const uint32_t aFormId) const noexcept
{
    if (m_world.all_of<RemoteComponent>(aEntity))
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));

        if (pActor)
        {
            if (pActor->IsTemporary())
            {
                spdlog::info("Temporary Remote Deleted {:X}", aFormId);
                RemoveForGood(pActor);
            }
            else if (!IsBouncing(aFormId))
            {
                pActor->GetExtension()->SetRemote(false);
            }
        }

        DeleteRemoteEntityComponents(aEntity);

        return;
    }

    // Keep the cookie until the server response arrives so awarded ownership can be relinquished.
    if (m_world.all_of<WaitingForAssignmentComponent>(aEntity))
    {
        auto& waitingComponent = m_world.get<WaitingForAssignmentComponent>(aEntity);
        waitingComponent.Cancelled = true;
        return;
    }

    if (m_world.all_of<LocalComponent>(aEntity))
    {
        auto& localComponent = m_world.get<LocalComponent>(aEntity);

        RequestOwnershipTransfer request{};
        request.ServerId = localComponent.Id;
        request.OwnershipEpoch = localComponent.OwnershipEpoch;
        const bool cIsTakenAway = IsTakenAway(aFormId, localComponent.IsDead);
        request.Reason = cIsTakenAway ? OwnershipReleaseReason::TakenAway : OwnershipReleaseReason::Relinquish;
        if (cIsTakenAway && localComponent.IsDead)
        {
            s_takenAway.insert(localComponent.Id);
            if (aFormId < 0xFF000000)
                s_clearedBodies.insert(aFormId);
        }
        bool isStillHere = false;
        IsBouncing(aFormId); // counts for the ones this game runs too

        if (Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId)))
        {
            if (!pActor->IsTemporary())
            {
                const TESObjectCELL* pPlace = pActor->GetParentCellEx();
                isStillHere = pPlace && pPlace->IsAttached() && !pActor->IsDeleted() && !pActor->IsDisabled();
                auto& modSystem = m_world.GetModSystem();

                if (TESWorldSpace* pWorldSpace = pActor->GetWorldSpace())
                {
                    if (!modSystem.GetServerModId(pWorldSpace->formID, request.WorldSpaceId))
                        spdlog::error("World space id not found, despite having a world space, {:X}", pWorldSpace->formID);
                }

                if (TESObjectCELL* pCell = pActor->GetParentCellEx())
                {
                    if (!modSystem.GetServerModId(pCell->formID, request.CellId))
                        spdlog::error("Cell id not found, despite having a cell, {:X}", pCell->formID);
                }

                request.Position = pActor->position;
            }
        }

        spdlog::info(
            "Transferring ownership of local actor, server id: {:X}, epoch: {}, worldspace: {:X}, cell: {:X}, position: "
            "({}, {}, {}){}",
            request.ServerId, request.OwnershipEpoch, request.WorldSpaceId.BaseId, request.CellId.BaseId, request.Position.x, request.Position.y, request.Position.z, cIsTakenAway ? ", cleared away here" : "");

        if (isStillHere)
            s_releases[aFormId] = {request, std::chrono::steady_clock::now()};
        else
            m_transport.Send(request);

        m_world.remove<LocalAnimationComponent, LocalComponent>(aEntity);
    }
}

Actor* CharacterService::CreateCharacterForEntity(entt::entity aEntity) const noexcept
{
    auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(aEntity);
    auto* pInterpolationComponent = m_world.try_get<InterpolationComponent>(aEntity);

    if (!pWaitingFor3D || !pInterpolationComponent)
    {
        spdlog::error(__FUNCTION__ ": could not find WaitingFor3D or InterpolationComponent");
        return nullptr;
    }

    auto& acMessage = pWaitingFor3D->SpawnRequest;

    Actor* pActor = nullptr;

    // Custom forms
    if (acMessage.FormId == GameId{})
    {
        TESNPC* pNpc = nullptr;

        if (acMessage.BaseId != GameId{})
        {
            // Prefer the owner's resolved leveled pick over the lossy template base
            if (acMessage.LeveledNpcPickId != GameId{})
                pNpc = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.LeveledNpcPickId)));

            if (!pNpc)
                pNpc = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.BaseId)));

            if (!pNpc)
            {
                spdlog::error("Failed to retrieve NPC, it will not be spawned, possibly missing mod");
                return nullptr;
            }

            pNpc->Deserialize(acMessage.AppearanceBuffer, acMessage.ChangeFlags);
        }
        else
        {
            pNpc = TESNPC::Create(acMessage.AppearanceBuffer, acMessage.ChangeFlags);
            FaceGenSystem::Setup(m_world, aEntity, acMessage.FaceTints);
        }

        pActor = Actor::Create(pNpc);
        LeveledNpcSystem::KeepName(pActor, Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.BaseId))), acMessage.LeveledNpcPickId != GameId{} ? pNpc : nullptr);
    }

    auto& remoteComponent = m_world.get<RemoteComponent>(aEntity);

    if (!pActor)
    {
        spdlog::error(__FUNCTION__ ": could not spawn actor for remote server id {:X}.", remoteComponent.Id);
        return nullptr;
    }

    pActor->GetExtension()->SetRemote(true);
    pActor->rotation.x = acMessage.Rotation.x;
    pActor->rotation.z = acMessage.Rotation.y;
    const uint32_t cBodyId = pActor->formID;
    pActor->MoveTo(PlayerCharacter::Get()->parentCell, pInterpolationComponent->Position);
    if (acMessage.FormId == GameId{} && IsBodyGone(pActor, cBodyId))
    {
        spdlog::info("Body {:X} for server id {:X} can't stand there yet", cBodyId, remoteComponent.Id);
        return nullptr;
    }
    pActor->SetActorValues(acMessage.InitialActorValues);

    pActor->GetExtension()->SetPlayer(acMessage.IsPlayer);
    if (acMessage.IsPlayer)
    {
        pActor->SetIgnoreFriendlyHit(true);
        pActor->SetPlayerRespawnMode();
        m_world.emplace_or_replace<PlayerComponent>(aEntity, acMessage.PlayerId);
    }

    if (pActor->IsDead() != acMessage.IsDead)
        acMessage.IsDead ? pActor->Kill() : pActor->Respawn();

    spdlog::info("Spawned character for entity, server id: {:X}", remoteComponent.Id);

    return pActor;
}

ActorData CharacterService::BuildActorData(Actor* apActor) const noexcept
{
    ActorData actorData{};
    actorData.InitialActorValues = apActor->GetEssentialActorValues();
    actorData.InitialInventory = apActor->GetActorInventory();
    actorData.IsDead = apActor->IsDead();
    actorData.IsWeaponDrawn = apActor->actorState.IsWeaponFullyDrawn();

    return actorData;
}

void CharacterService::ApplyLeveledNpcPick(Actor* apActor, const GameId& acPickId) const noexcept
{
    if (acPickId == GameId{})
        return;

    TESNPC* pBase = Cast<TESNPC>(apActor->baseForm);
    if (!pBase)
        return;

    if (!LeveledNpcSystem::GetOriginalBase(apActor))
        {
        spdlog::warn("Leveled pick {:x}:{:x} received for actor {:X} without an original leveled base, keeping local base", acPickId.ModId, acPickId.BaseId, apActor->formID);
            return;
        }

    const uint32_t cPickId = World::Get().GetModSystem().GetGameId(acPickId);
    if (cPickId == 0)
    {
        spdlog::warn("Leveled NPC pick {:X}:{:X} not resolvable, possibly missing mod, keeping local pick", acPickId.ModId, acPickId.BaseId);
        return;
    }

    TESNPC* pPick = Cast<TESNPC>(TESForm::GetById(cPickId));
    if (!pPick)
    {
        spdlog::warn("Leveled NPC pick {:X} is not an NPC, keeping local pick", cPickId);
        return;
    }

    const TESNPC* pLocalPick = apActor->GetLeveledPick();
    const uint32_t localPickId = pLocalPick ? pLocalPick->formID : 0;

    // Even a pick matching the current base must supersede pending work.
    if (pBase->IsTemporary() && localPickId == cPickId && m_pendingLeveledConforms.find(apActor->formID) == m_pendingLeveledConforms.end())
    {
        spdlog::info("Leveled actor {:X} already matches owner's pick {:X}", apActor->formID, cPickId);
        return;
    }

    spdlog::info("Queued leveled NPC reconciliation for actor {:X}, base: {:X}, local pick: {:X}, owner's pick: {:X}",
        apActor->formID, pBase->formID, localPickId, cPickId);

    // Defer reference changes to the service update: cell attach may still own the actor here.
    // Queueing to the runner from a drained task would re-lock its drain mutex.
    // Preserve the stage when a newer pick arrives during a disable or rebuild.
    m_pendingLeveledConforms[apActor->formID] = cPickId;
}

void CharacterService::ProcessLeveledConforms() noexcept
{
    using ReconciliationStage = ActorExtension::ReconciliationStage;

    if (m_pendingLeveledConforms.empty())
        return;

    // Never touch references while the loading screen is up - the cell attach
    // owns them and mutating mid-stream crashes the loader
    UI* pUI = UI::Get();
    if (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
        return;

    for (auto it = m_pendingLeveledConforms.begin(); it != m_pendingLeveledConforms.end();)
    {
        const uint32_t cPickFormId = it->second;

        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        TESNPC* pPick = Cast<TESNPC>(TESForm::GetById(cPickFormId));
        if (!pActor || pActor->IsDeleted() || !pPick)
        {
            if (pActor)
                pActor->GetExtension()->Reconciliation = ReconciliationStage::None;

            it = m_pendingLeveledConforms.erase(it);
            continue;
        }

        auto& stage = pActor->GetExtension()->Reconciliation;
        if (stage == ReconciliationStage::WaitingFor3D)
        {
            const auto* pCell = pActor->GetParentCellEx();
            if (!pCell || !pCell->IsAttached())
            {
                spdlog::info("Abandoning leveled NPC reconciliation for actor {:X} because its cell is not attached, pick: {:X}, cell state: {}, disabled: {}",
                    it->first, cPickFormId, pCell ? static_cast<int>(pCell->cellState) : -1, pActor->IsDisabled());
                stage = ReconciliationStage::None;
                it = m_pendingLeveledConforms.erase(it);
                continue;
            }

            if (pActor->IsDisabled() || !pActor->GetNiNode())
            {
                ++it;
                continue;
            }

            if (pActor->baseForm && pActor->baseForm->IsTemporary() && pActor->GetLeveledPick() == pPick)
            {
                spdlog::info("Completed leveled NPC reconciliation for actor {:X}, base: {:X}, pick: {:X}", it->first, pActor->baseForm->formID, cPickFormId);
                if (const auto cValues = m_leveledConformValues.find(it->first); cValues != m_leveledConformValues.end())
                {
                    const auto cMaxHealth = cValues->second.ActorMaxValuesList.find(ActorValueInfo::kHealth);
                    if (cMaxHealth != cValues->second.ActorMaxValuesList.end() && std::abs(pActor->GetActorPermanentValue(ActorValueInfo::kHealth) - cMaxHealth->second) > 0.5f)
                        pActor->SetActorValues(cValues->second);
                    // Rebuilt as the body it was in this game's own save. Bodies can have health left, so that alone says nothing.
                    const auto cDead = m_deadThere.find(it->first);
                    const auto cHealth = cValues->second.ActorValuesList.find(ActorValueInfo::kHealth);
                    if (pActor->IsDead() && cDead != m_deadThere.end() && !cDead->second && cHealth != cValues->second.ActorValuesList.end() && cHealth->second > 0.f)
                    {
                        spdlog::info("Actor {:X} is alive for the others, getting it up", it->first);
                        pActor->GetUp();
                    }
                    m_leveledConformValues.erase(cValues);
                }
                stage = ReconciliationStage::None;
                it = m_pendingLeveledConforms.erase(it);
                continue;
            }

            // A newer pick arrived during the rebuild; start its disable now.
            stage = ReconciliationStage::None;
        }

        if (stage == ReconciliationStage::WaitingForDisable)
        {
            if (!pActor->IsDisabled() || pActor->GetNiNode())
            {
                spdlog::debug("Waiting for leveled actor {:X} to finish disabling before applying pick {:X}, disabled: {}, has 3D: {}",
                    it->first, cPickFormId, pActor->IsDisabled(), pActor->GetNiNode() != nullptr);
                ++it;
                continue;
            }

            // Its health is the owner's, kept as a difference to the base it has now: on another base the same difference makes
            // a rabbit with -12 health or a bandit with twice as much, and the world save would keep that
            const ActorValues cValues = pActor->GetEssentialActorValues();
            if (!LeveledNpcSystem::ApplyPick(pActor, pPick))
            {
                spdlog::warn("Could not rebuild leveled actor {:X} from its original base and pick {:X}, keeping local base", it->first, cPickFormId);
            pActor->EnableImpl();
                stage = ReconciliationStage::None;
                it = m_pendingLeveledConforms.erase(it);
                continue;
            }

            pActor->SetActorValues(cValues);
            m_leveledConformValues[it->first] = cValues;

            // Recompute the graph descriptor after changing picks; stale variable indices can cause out-of-bounds writes.
            pActor->GetExtension()->GraphDescriptorHash = 0;

            // Enable can return before the rebuilt 3D is available to discovery.
            stage = ReconciliationStage::WaitingFor3D;
            pActor->EnableImpl();
            spdlog::info("Re-enabled conformed leveled actor {:X}, base: {:X}, pick: {:X}, waiting for 3D",
                it->first, pActor->baseForm->formID, cPickFormId);
            ++it;
            continue;
        }

        if (!pActor->loadedState && !LeveledNpcSystem::IsLeveledNpcBase(Cast<TESNPC>(pActor->baseForm)))
        {
            // Wait for distant actors to load 3D; newer picks replace pending work and disconnects clear it.
            // Unresolved shells bypass this wait because they need a pick before they can load a model.
            ++it;
            continue;
        }

        // DisableImpl() is asynchronous: it only queues a request to disable this actor.
        // Wait for the disabled flag and old 3D removal before changing the base.
        pActor->DisableImpl();
        stage = ReconciliationStage::WaitingForDisable;
        ++it;
    }
}

// Someone sitting, in bed or in a coffin: another game only shares the pose. Once this game runs them it thinks they're
// standing, and they'd stay frozen like that, or keep the pose while they go about and fight (26/12). On their feet they
// go back to it by themselves.
static bool IsLyingPose(Actor* apActor, float& aHead, float& aHips) noexcept
{
    static BSFixedString s_head("NPC Head [Head]"), s_hips("NPC Pelvis [Pelv]");
    constexpr size_t kWorldHeight = 0xA8; // of a node
    auto* pRoot = apActor->GetNiNode();
    const auto* pHead = pRoot ? reinterpret_cast<const uint8_t*>(pRoot->GetByName(s_head)) : nullptr;
    const auto* pHips = pRoot ? reinterpret_cast<const uint8_t*>(pRoot->GetByName(s_hips)) : nullptr;
    if (!pHead || !pHips)
        return false;
    aHead = *reinterpret_cast<const float*>(pHead + kWorldHeight) - apActor->position.z;
    aHips = *reinterpret_cast<const float*>(pHips + kWorldHeight) - apActor->position.z;
    return std::abs(aHead - aHips) < 18.f;
}

// Somebody killed to match the server and then rebuilt on their owner's pick gets a new body that stands there, dead (the Icerunner,
// 28/12 14:30). Only who was seen alive or was rebuilt counts: some bodies hang or sit where they do on purpose.
static void ProcessStandingBodies(World& aWorld) noexcept
{
    struct Body
    {
        std::chrono::steady_clock::time_point Since{};
        uint32_t Tries{};
    };
    constexpr uint32_t kTries = 3;
    constexpr float kUpright = 75.f, kOverHips = 30.f;
    static std::unordered_map<uint32_t, Body> s_known;
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 500ms;
    if (UI* pUI = UI::Get(); pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
        return;
    if (s_known.size() > 4096)
        s_known.clear();

    for (const auto view = aWorld.view<FormIdComponent>(entt::exclude<ObjectComponent, PlayerComponent>); const auto entity : view)
    {
        const uint32_t cFormId = view.get<FormIdComponent>(entity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        if (!pActor || pActor == PlayerCharacter::Get() || !pActor->GetNiNode() || pActor->IsDeleted() || pActor->IsDisabled() || pActor->GetExtension()->IsPlayer())
            continue;
        const bool cIsRebuilt = pActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None;
        if (!pActor->IsDead() || cIsRebuilt)
        {
            s_known[cFormId] = {cNow, 0};
            continue;
        }
        auto it = s_known.find(cFormId);
        if (it == s_known.end())
        {
            const Mod* pMod = ModManager::Get()->GetByName("TogetherDragonborn.esp"); // he can come into a game dead, and never hangs anywhere on purpose
            if (!pMod || !pMod->IsLoaded() || cFormId != pMod->GetFormId(0x801))
                continue;
            it = s_known.emplace(cFormId, Body{cNow, 0}).first;
        }
        float head = 0.f, hips = 0.f;
        static_cast<void>(IsLyingPose(pActor, head, hips));
        if (head < kUpright || head - hips < kOverHips || it->second.Tries >= kTries)
        {
            it->second.Since = cNow;
            continue;
        }
        if (cNow - it->second.Since < 3s) // whoever dies right now is still falling
            continue;
        it->second.Since = cNow;
        ++it->second.Tries;
        spdlog::warn("Dead actor {:X} stands (head {:.0f}, hips {:.0f}), laying it down, try {}", cFormId, head, hips, it->second.Tries);
        pActor->actorState.SetKnockState(0); // a fall doesn't start in any other state
        SharedDeath::LayDown(pActor);
    }
}

static void LeaveSharedPose(Actor* apActor, const char* acpWhy, const bool aStartOver = false) noexcept
{
    float head = 0.f, hips = 0.f;
    static_cast<void>(IsLyingPose(apActor, head, hips));
    // People know this one. For everybody else their animations start over, which says it failed and works.
    BSFixedString stand("IdleForceDefaultState");
    const bool cStands = apActor->SendAnimationEvent(&stand);
    if (!cStands || (aStartOver && apActor->animationGraphHolder.IsReady()))
        apActor->animationGraphHolder.RevertAnimationGraphManager();
    spdlog::info("Actor {:X} leaves a shared pose, {}: head {:.0f}, hips {:.0f}, stands up {}", apActor->formID, acpWhy, head, hips, cStands);
}

static TESObjectREFR* SeatOf(const Actor* apActor) noexcept
{
    const auto* pMiddle = apActor->currentProcess ? apActor->currentProcess->middleProcess : nullptr;
    return pMiddle && pMiddle->occupiedFurniture ? TESObjectREFR::GetByHandle(pMiddle->occupiedFurniture.handle.iBits) : nullptr;
}

// How the game puts somebody there at once. Its own list, the idles below ActivateRootChar in Skyrim.esm, goes by the furniture's keywords.
// Empty: a chair or bed like any other. No value: something special that isn't in the list
static std::optional<std::string_view> SeatEvent(const TESObjectREFR* apSeat) noexcept
{
    struct Seat
    {
        uint32_t Keyword;
        const char* pEvent;
    };
    static constexpr Seat s_seats[] = {
        {0x103443, "IdleCartTravelDriverEnterInstant"}, {0x103444, "IdleCartTravelPlayerEnterInstant"}, {0x88106, "IdleCounterEnterInstant"},      {0xF5078, "IdleBarCounterEnterInstant"},
        {0x74EC7, "IdleStoolEnterInstant"},             {0x9B9A9, "IdleTableEnterInstant"},             {0xC4EF2, "IdleLeanTableEnterInstant"},    {0x10651B, "IdleJarlChairEnterInstant"},
        {0xEAA4B, "IdleWriteTableChairEnterInstant"},   {0xEA33C, "IdleWriteTableStandingEnterInstant"}, {0x10ACA9, "IdleWriteLedgerEnterInstant"}, {0xBFB07, "IdleWallSoldierEnterInstant"},
        {0x72DFB, "IdleWoodChopEnterInstant"},          {0x88107, "IdleMillLoadEnterInstant"},          {0x9C6DE, "IdleGrainMillEnterInstant"},    {0x9C6C3, "IdleSmelterEnterInstant"},
        {0x88108, "IdleSharpeningWheelEnterInstant"},   {0xEB60B, "IdleBlackSmithEnterInstant"},        {0x727A0, "IdleTanningEnterInstant"},      {0x2A40B, "IdleAlchemyEnterInstant"},
        {0x1010B2, "IdleCookingPotEnterInstant"},       {0x68ADA, "IdleCookingSpitEnterInstant"},       {0xA82C3, "IdlePickaxeEnterInstant"},      {0x613A9, "IdlePickaxeTableEnterInstant"},
        {0x613A8, "IdlePickaxeFloorEnterInstant"},      {0xC4329, "IdleHammerTableEnterInstant"},       {0xC432A, "IdleHammerWallEnterInstant"},   {0x10528C, "IdleTG03UseMeadBarrelEnterInstant"},
        {0xC4EFC, "IdleSitCrossLeggedEnterInstant"},    {0xC4826, "IdleSitLedgeEnterInstant"},          {0xC482F, "IdleLayDownEnterInstant"},      {0xC481F, "IdleShackleWallEnterInstant"},
        {0xE8E4F, "IdleKneelingEnterInstant"},          {0xF11F0, "IdleBlessingKneelEnterInstant"},     {0xF11E8, "IdlePrayCrouchedEnterInstant"}, {0xF688E, "IdleGreybeardMeditateEnterInstant"},
        {0xEF94F, "IdleCowerEnterInstant"},             {0xA19E0, "IdleBoundKneesEnterInstant"},        {0xE4AD6, "IdleBedRollLeftEnterInstant"},  {0xEFC73, "IdleSearchChestEnterInstant"},
        {0xEFC72, "IdleSearchTableEnterInstant"},
    };
    constexpr uint32_t kWallLean = 0x52FF5, kRailLean = 0x70EA1, kSpecial = 0x6E9C7;
    const TESForm* const cpBase = apSeat ? apSeat->baseForm : nullptr;
    if (!cpBase)
        return std::nullopt;
    if (cpBase->formID == kWallLean || cpBase->formID == kRailLean)
        return cpBase->formID == kWallLean ? "IdleWallLeanEnterInstant" : "IdleRailLeanEnterInstant";
    const auto* const cpKeywords = Cast<BGSKeywordForm>(const_cast<TESForm*>(cpBase));
    bool isSpecial = false;
    for (uint32_t i = 0; cpKeywords && cpKeywords->keywords && i < cpKeywords->count; ++i)
    {
        const auto* pKeyword = reinterpret_cast<const TESForm*>(cpKeywords->keywords[i]);
        if (!pKeyword)
            continue;
        isSpecial |= pKeyword->formID == kSpecial;
        for (const Seat& cSeat : s_seats)
        {
            if (cSeat.Keyword == pKeyword->formID)
                return cSeat.pEvent;
        }
    }
    return isSpecial ? std::nullopt : std::optional<std::string_view>{""};
}

// The game puts people on their chair by itself while a place loads, without a word that could be passed on. In the other games they
// stand on it then, until they do something else there (Idolaf, 136 s). So this game says how they sit.
bool CharacterService::SayPose(Actor* apActor) const noexcept
{
    const uint32_t cSeat = apActor->actorState.flags1 >> 14 & 0xF; // 3 sits, 7 lies in bed
    if ((cSeat != 3 && cSeat != 7) || !apActor->GetNiNode() || !apActor->GetExtension() || apActor->GetExtension()->IsRemote())
        return false;
    const auto cView = m_world.view<LocalAnimationComponent, FormIdComponent>();
    const auto cEntity = std::find_if(cView.begin(), cView.end(), [&](const entt::entity aEntity) { return cView.get<FormIdComponent>(aEntity).Id == apActor->formID; });
    if (cEntity == cView.end())
        return false;

    ActionEvent action = apActor->GetExtension()->PoseAnimation;
    if (action.EventName.empty())
    {
        float head = 0.f, hips = 0.f;
        const bool cLies = IsLyingPose(apActor, head, hips);
        const auto cKnown = SeatEvent(SeatOf(apActor));
        if (cKnown && !cKnown->empty())
            action.EventName = String(cKnown->data());
        else
        {
            if (cSeat == 3 && !cLies && hips >= head * 0.5f)
                return false; // something special, that can't be guessed
            static const void* s_pIsChild = World::Get().ctx().at<PapyrusService>().Get("Actor", "IsChild");
            const bool cIsChild = s_pIsChild && PapyrusFunction<bool, Actor>(s_pIsChild)(apActor);
            action.EventName = String(cSeat == 7 ? "IdleBedLeftEnterInstant" : cLies ? "IdleLayDownEnterInstant" : cIsChild ? "IdleChairCHILDEnterInstant" : "IdleChairEnterInstant");
        }
        action.TargetEventName = action.EventName;
    }
    action.State1 = apActor->actorState.flags1;
    action.State2 = apActor->actorState.flags2;
    action.ActorId = apActor->formID;
    action.Tick = m_world.GetTick();
    apActor->SaveAnimationVariables(action.Variables);
    cView.get<LocalAnimationComponent>(*cEntity).Append(action);
    spdlog::info("Actor {:X} sits here (state {}), the others are told: {}", apActor->formID, cSeat, action.EventName.c_str());
    return true;
}

// Whoever the game has put on a seat without a word, once for every time they sit
void CharacterService::SayPoses() const noexcept
{
    static std::chrono::steady_clock::time_point s_next{};
    static std::unordered_map<uint32_t, uint32_t> s_said; // server id, the seat
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 1s;
    if (!m_transport.IsOnline())
        return s_said.clear();
    const auto cView = m_world.view<LocalComponent, LocalAnimationComponent, FormIdComponent>();
    for (const auto entity : cView)
    {
        Actor* const pActor = Cast<Actor>(TESForm::GetById(cView.get<FormIdComponent>(entity).Id));
        if (!pActor || pActor == PlayerCharacter::Get() || !pActor->GetNiNode() || !pActor->GetExtension() || pActor->GetExtension()->IsPlayer() || pActor->IsDead() || pActor->IsDisabled())
            continue;
        const uint32_t cId = cView.get<LocalComponent>(entity).Id, cSeat = pActor->actorState.flags1 >> 14 & 0xF;
        if (cSeat != 3 && cSeat != 7)
        {
            s_said.erase(cId);
            continue;
        }
        const TESObjectREFR* const cpSeat = SeatOf(pActor);
        const uint32_t cSeatId = cpSeat ? cpSeat->formID : 0;
        if (const auto cIt = s_said.find(cId); cIt != s_said.end() && cIt->second == cSeatId)
            continue;
        s_said[cId] = cSeatId;
        if (pActor->GetExtension()->PoseAnimation.EventName.empty() && !SayPose(pActor))
            spdlog::info("Actor {:X} is on {:X} (base {:X}), nobody knows how", pActor->formID, cSeatId, cpSeat && cpSeat->baseForm ? cpSeat->baseForm->formID : 0);
    }
}

void CharacterService::StandUp(Actor* apActor) const noexcept
{
    // Who really has a chair in this game doesn't get up for an animation. Built anew they let go of it
    static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_told;
    const auto cNow = std::chrono::steady_clock::now();
    auto& told = s_told[apActor->formID];
    const bool cIsAgain = cNow - told < 30s;
    if (apActor->parentCell && (apActor->actorState.IsInFurniture() || cIsAgain))
        apActor->MoveTo(apActor->parentCell, apActor->position);
    told = cNow;
    LeaveSharedPose(apActor, cIsAgain ? "the server has them another way, again" : "the server has them another way", cIsAgain);
    apActor->actorState.flags1 &= ~(0xFu << 14);
}

// The other way round: up in their owner's game, but the end of the pose got lost here
static void ProcessSharedPoses() noexcept
{
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 1s;
    for (auto& [id, pose] : s_sharedPoses)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(id));
        float head = 0.f, hips = 0.f;
        if (!pActor || pose.IsInFurniture || !pActor->GetNiNode() || !pActor->GetExtension() || !pActor->GetExtension()->IsRemote() || pActor->IsDead() || pActor->IsDisabled() || pActor->actorState.IsKnockedDown() ||
            pActor->actorState.IsBleedingOut() || !IsLyingPose(pActor, head, hips))
        {
            pose.Seconds = 0;
            continue;
        }
        if (++pose.Seconds < 4 || pose.Tries >= 3)
            continue;
        pose.Seconds = 0;
        ++pose.Tries;
        LeaveSharedPose(pActor, "their owner has them on their feet");
    }
}

// While another game ran an NPC, this one only put that game's packages on it, without what comes with them. It would go on
// with such a copy, and a scene waiting for the NPC would wait forever (Borri bowing at High Hrothgar, 24/12). So it chooses
// again once this game runs it.
void CharacterService::ProcessNewlyOwned() noexcept
{

    if (m_newlyOwned.empty())
        return;
    UI* pUI = UI::Get();
    if (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
        return;
    const auto cNow = std::chrono::steady_clock::now();
    for (auto it = m_newlyOwned.begin(); it != m_newlyOwned.end();)
    {
        if (cNow - it->second < 1500ms)
        {
            ++it;
            continue;
        }
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (pActor && pActor != PlayerCharacter::Get() && pActor->GetNiNode() && !pActor->IsDead() && !pActor->IsDisabled() && !pActor->GetExtension()->IsRemote() && !pActor->GetExtension()->IsPlayer() &&
            !pActor->actorState.IsInFurniture() && !pActor->actorState.IsKnockedDown() && !pActor->actorState.IsBleedingOut())
        {
            const auto poseIt = s_sharedPoses.find(it->first);
            float head = 0.f, hips = 0.f;
            const bool cLies = IsLyingPose(pActor, head, hips);
            if ((poseIt != s_sharedPoses.end() && poseIt->second.IsInFurniture) || cLies || hips < head * 0.5f) // the last one is sitting
                LeaveSharedPose(pActor, "this game runs them now");
        }
        else if (pActor && pActor != PlayerCharacter::Get() && !pActor->IsDead() && !pActor->IsDisabled() && pActor->actorState.IsInFurniture() && pActor->GetExtension() && !pActor->GetExtension()->IsPlayer() &&
                 pActor->GetExtension()->PoseAnimation.EventName.empty())
            SayPose(pActor);
        s_sharedPoses.erase(it->first);
        if (pActor && pActor != PlayerCharacter::Get() && pActor->GetNiNode() && !pActor->IsDeleted() && !pActor->IsDisabled() && !pActor->IsDead() && !pActor->IsInCombat() && !pActor->GetExtension()->IsRemote() &&
            !pActor->GetExtension()->IsPlayer() && pActor->GetExtension()->Reconciliation == ActorExtension::ReconciliationStage::None)
            SharedCharacter::Reconsider(pActor);
        it = m_newlyOwned.erase(it);
    }
}

// Being thrown down isn't shared, and getting up can fail in one game: the NPC then lies there for one player and stands for
// the others (Faralda, 26/12). Nobody lies on the ground for this long, so it's put on its feet again.
void CharacterService::ProcessLyingDown() noexcept
{
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 500ms;
    UI* pUI = UI::Get();
    if (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
        return;

    constexpr uint32_t cParalysis = 53;
    for (auto it = m_lyingDown.begin(); it != m_lyingDown.end(); ++it)
        it.value().IsSeen = false;
    for (const auto view = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent, PlayerComponent>); const auto entity : view)
    {
        const uint32_t cFormId = view.get<FormIdComponent>(entity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        if (!pActor || pActor == PlayerCharacter::Get() || !pActor->GetNiNode() || pActor->IsDeleted() || pActor->IsDisabled() || pActor->IsDead() || pActor->GetExtension()->IsPlayer() ||
            pActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None)
            continue;
        if (!pActor->actorState.IsKnockedDown() || pActor->GetActorValue(cParalysis) > 0.f || BrawlService::IsInHands(pActor))
            continue;
        const auto [it, first] = m_lyingDown.try_emplace(cFormId, LyingDown{cNow});
        it.value().IsSeen = true;
    }

    for (auto it = m_lyingDown.begin(); it != m_lyingDown.end();)
    {
        LyingDown& entry = it.value();
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (!pActor || pActor->IsDeleted())
        {
            it = m_lyingDown.erase(it);
            continue;
        }
        // Hidden for a moment isn't gone: DiscoveryService keeps whoever has one of these
        auto& cStandsUp = pActor->GetExtension()->Reconciliation;
        if (!entry.IsHidden && entry.Tries && cStandsUp == ActorExtension::ReconciliationStage::WaitingFor3D && (cNow - entry.Since > 10s || (pActor->GetNiNode() && cNow - entry.Since > 1s)))
            cStandsUp = ActorExtension::ReconciliationStage::None;
        if (entry.IsHidden)
        {
            if (pActor->IsDisabled() && !pActor->GetNiNode())
            {
                pActor->EnableImpl();
                entry.IsHidden = false;
                entry.Since = cNow;
                cStandsUp = ActorExtension::ReconciliationStage::WaitingFor3D;
            }
            else if (!pActor->IsDisabled() && cNow - entry.Since > 10s) // something else did
            {
                entry.IsHidden = false;
                cStandsUp = ActorExtension::ReconciliationStage::None;
            }
            ++it;
            continue;
        }
        if (!entry.IsSeen)
        {
            // Up again. Kept for a while so that one that never manages isn't rebuilt forever.
            if (!entry.Tries || cNow - entry.Since > 5min)
                it = m_lyingDown.erase(it);
            else
                ++it;
            continue;
        }
        if (cNow - entry.Since > 12s && entry.Tries < 3)
        {
            ++entry.Tries;
            entry.Since = cNow;
            entry.IsHidden = true;
            spdlog::info("Actor {:X} has been on the ground for 12 seconds, putting it on its feet ({})", it->first, entry.Tries);
            cStandsUp = ActorExtension::ReconciliationStage::WaitingForDisable;
            pActor->DisableImpl();
        }
        ++it;
    }
}

// An NPC taken over from another game can still be in the middle of what it did there, like warming its hands. This game
// doesn't know, so it never ends that: the NPC wants to fight, but stands there without a weapon (Whiterun's guards, 26/12).
void CharacterService::ProcessFrozenFighters() noexcept
{
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 500ms;
    UI* pUI = UI::Get();
    if (pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu")))
        return;

    for (const auto view = m_world.view<FormIdComponent, LocalComponent>(entt::exclude<ObjectComponent, PlayerComponent>); const auto entity : view)
    {
        const uint32_t cFormId = view.get<FormIdComponent>(entity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        if (!pActor || pActor == PlayerCharacter::Get() || !pActor->GetNiNode() || pActor->IsDead() || pActor->IsDisabled() || !pActor->IsInCombat() || !pActor->GetCombatTarget() ||
            pActor->actorState.GetWeaponState() != 0 || pActor->actorState.IsKnockedDown() || SpecialAttackService::IsFrozen(pActor) || BrawlService::IsInHands(pActor))
        {
            m_frozenFighters.erase(cFormId);
            continue;
        }
        const auto [it, isNew] = m_frozenFighters.try_emplace(cFormId, FrozenFighter{cNow, pActor->position});
        FrozenFighter& entry = it.value();
        if (isNew || glm::distance<3, float, glm::packed_highp>(pActor->position, entry.Position) > 30.f)
        {
            entry.Since = cNow;
            entry.Position = pActor->position;
            continue;
        }
        if (cNow - entry.Since < 4s || entry.Tries >= 3)
            continue;
        entry.Since = cNow;
        ++entry.Tries;
        BSFixedString name("IdleForceDefaultState");
        const bool cIsDone = pActor->SendAnimationEvent(&name);
        spdlog::info("Actor {:X} is in a fight but stood still for 4 seconds, waking it up ({}): {}", cFormId, entry.Tries, cIsDone);
    }
}

void CharacterService::CheckRemoteInventories() noexcept
{
    static std::chrono::steady_clock::time_point s_next{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_next)
        return;
    s_next = cNow + 100ms;
    UI* pUI = UI::Get();
    if ((pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu"))) || IsLootWindowOpen())
        return;

    const auto cCount = [](const Inventory& acInventory, const bool aWorn)
    {
        std::map<std::pair<uint32_t, uint32_t>, int32_t> counts;
        for (const auto& entry : acInventory.Entries)
        {
            // Home-made ones have another number in every game
            if (entry.Count > 0 && !entry.IsQuestItem && entry.BaseId.ModId != std::numeric_limits<uint32_t>::max() && (!aWorn || entry.IsWorn()))
                counts[{entry.BaseId.ModId, entry.BaseId.BaseId}] += aWorn ? 1 : entry.Count;
        }
        return counts;
    };
    const auto cDiffer = [&](const Inventory& acHere, const Inventory& acThere, const bool aWorn)
    {
        auto here = cCount(acHere, aWorn), there = cCount(acThere, aWorn);
        for (const auto& entry : there)
            here.try_emplace(entry.first, 0);
        std::string text;
        int left = 6;
        for (const auto& [id, count] : here)
        {
            const auto it = there.find(id);
            const int32_t cThere = it != there.end() ? it->second : 0;
            if (count != cThere && left-- > 0)
                text += fmt::format(" {:X}:{:X} {} instead of {}{},", id.first, id.second, count, cThere, aWorn ? " worn" : "");
        }
        return text;
    };

    Vector<entt::entity> settled;
    const auto cLocalView = m_world.view<RemoteInventoryComponent, LocalComponent, FormIdComponent>();
    for (auto entity : cLocalView)
    {
        auto& expected = cLocalView.get<RemoteInventoryComponent>(entity);
        const uint32_t cFormId = cLocalView.get<FormIdComponent>(entity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        const bool cPending = m_pendingLeveledConforms.find(cFormId) != m_pendingLeveledConforms.end();
        if (pActor && (cPending || !pActor->GetNiNode()))
        {
            expected.CheckAt = cNow + 300ms;
            if (cNow - expected.Since > (cPending ? 30s : 10s))
                settled.push_back(entity);
            continue;
        }
        if (pActor && cNow < expected.CheckAt)
            continue;
        settled.push_back(entity);
        if (pActor && cCount(pActor->GetActorInventory(), false) != cCount(expected.Content, false))
        {
            spdlog::info("Actor {:X}, just taken over, doesn't carry what it did, putting that right:{}", cFormId, cDiffer(pActor->GetActorInventory(), expected.Content, false));
            pActor->CorrectInventory(expected.Content);
        }
        // What they put on in the meantime wasn't told to anybody
        if (const Inventory cHas = pActor ? pActor->GetActorInventory() : Inventory{}; pActor && cCount(cHas, true) != cCount(expected.Content, true))
        {
            const auto& local = cLocalView.get<LocalComponent>(entity);
            RequestInventorySnapshot request{};
            request.ServerId = local.Id;
            request.OwnershipEpoch = local.OwnershipEpoch;
            request.CurrentInventory = cHas;
            m_transport.Send(request);
        }
    }
    for (auto entity : settled)
        m_world.remove<RemoteInventoryComponent>(entity);

    uint32_t checked = 0;
    auto view = m_world.view<RemoteInventoryComponent, RemoteComponent, FormIdComponent>(entt::exclude<WaitingFor3D, PlayerComponent>);
    for (auto entity : view)
    {
        auto& expected = view.get<RemoteInventoryComponent>(entity);
        if (cNow < expected.CheckAt)
            continue;
        const uint32_t cFormId = view.get<FormIdComponent>(entity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        if (!pActor || !pActor->GetNiNode() || m_pendingLeveledConforms.find(cFormId) != m_pendingLeveledConforms.end())
        {
            expected.CheckAt = cNow + 2s;
            expected.Tries = 0;
            continue;
        }
        if (++checked > 3)
            break;
        expected.CheckAt = cNow + 5s;
        if (expected.Tries >= 3)
            continue;
        const Inventory cCurrent = pActor->GetActorInventory();
        if (cCount(cCurrent, false) == cCount(expected.Content, false) && (pActor->IsDead() || cCount(cCurrent, true) == cCount(expected.Content, true)))
        {
            expected.Tries = 0;
            continue;
        }
        ++expected.Tries;
        expected.CheckAt = cNow + 2s;
        if (++expected.Corrected <= 10)
            spdlog::info("Actor {:X} doesn't carry what it does in its owner's game, putting that right ({}):{}{}", cFormId, expected.Tries, cDiffer(cCurrent, expected.Content, false), cDiffer(cCurrent, expected.Content, true));
        // Everything anew only when twice wasn't enough
        if (expected.Tries < 3)
            pActor->CorrectInventory(expected.Content);
        else
            pActor->SetActorInventory(expected.Content);
    }
}

void CharacterService::RunLocalUpdates() const noexcept
{
    // Remote clients show actors about one snapshot interval late, so players, mounts and actors in combat get every snapshot
    // and the rest every few, see MovePace. Assumes 60+ fps: 30ms keeps 60 fps gaps at two frames, with 33ms most were three (~25 Hz).
    constexpr auto cDelayBetweenSnapshots = 30ms;
    constexpr float cCloseToPlayer = 1500.f;
    // Movement is unreliable, keeping each message around a single packet (~120 bytes per humanoid) means a lost packet
    // only drops a few actors
    constexpr size_t cMaxActorsPerMovementMessage = 8;

    static std::chrono::steady_clock::time_point lastSnapshotTimePoint;
    static MovePace s_pace;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSnapshotTimePoint < cDelayBetweenSnapshots)
        return;

    lastSnapshotTimePoint = now;

    Vector<NiPoint3> others;
    for (const auto view = m_world.view<FormIdComponent, RemoteComponent, PlayerComponent>(); const auto entity : view)
    {
        if (const auto* pOther = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id)))
            others.push_back(pOther->position);
    }
    const auto cKindOf = [&others](Actor* apActor, const bool aIsPlayer)
    {
        if (aIsPlayer || apActor->IsMount())
            return MovePace::kAlways;
        if (!apActor->IsInCombat())
            return MovePace::kCalm;
        const bool cIsClose = std::any_of(others.begin(), others.end(), [apActor](const NiPoint3& acOther) {
            const float cX = acOther.x - apActor->position.x, cY = acOther.y - apActor->position.y;
            return cX * cX + cY * cY < cCloseToPlayer * cCloseToPlayer;
        });
        return cIsClose ? MovePace::kClose : MovePace::kFighting;
    };

    RequestActionEvents actionsMessage;

    ClientReferencesMoveRequest movementMessage;
    movementMessage.Tick = m_transport.GetClock().GetCurrentTick();

    const auto* pPlayer = PlayerCharacter::Get();
    auto animatedLocalView = m_world.view<LocalComponent, LocalAnimationComponent, FormIdComponent>();

    for (auto entity : animatedLocalView)
    {
        auto& localComponent = animatedLocalView.get<LocalComponent>(entity);
        auto& animationComponent = animatedLocalView.get<LocalAnimationComponent>(entity);
        auto& formIdComponent = animatedLocalView.get<FormIdComponent>(entity);

        auto* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
            continue;

        // Remote clients play actions on the same timeline as movement, by the time playback reaches an action it waits
        // for the snapshot after it anyway, so sending actions along with that snapshot doesn't delay them
        AnimationSystem::SerializeActions(actionsMessage, localComponent, animationComponent);

        if (!s_pace.IsDue(cKindOf(pActor, pActor == pPlayer), localComponent.Id))
            continue;

        if (movementMessage.Updates.size() == cMaxActorsPerMovementMessage)
        {
            m_transport.Send(movementMessage, TiltedPhoques::kUnreliable);
            movementMessage.Updates.clear();
        }

        AnimationSystem::SerializeMovement(m_world, pActor, movementMessage.Updates[localComponent.Id]);
    }

    s_pace.Next();

    if (!actionsMessage.Actions.empty())
        m_transport.Send(actionsMessage);

    // NoNagle on the last message sends everything queued this frame right away, in as few packets as possible
    if (!movementMessage.Updates.empty())
        m_transport.Send(movementMessage, TiltedPhoques::kUnreliableNoNagle);
}

void CharacterService::RunRemoteUpdates() noexcept
{
    // Each remote actor is played back on its owner's timeline, only as far behind as its snapshots need, see PlaybackClock.
    // Playback can only rely on snapshots that have been handled, so it runs on the time they were last picked up at.
    const double cNow = m_transport.GetLastPollTime();

    // Interpolation has to keep running even if the actor is not in view, otherwise we will never know if we need to spawn it
    auto interpolatedEntities = m_world.view<RemoteComponent, InterpolationComponent>();

    for (auto entity : interpolatedEntities)
    {
        auto* pFormIdComponent = m_world.try_get<FormIdComponent>(entity);
        auto& interpolationComponent = interpolatedEntities.get<InterpolationComponent>(entity);

        Actor* pActor = nullptr;
        if (pFormIdComponent)
        {
            auto* pForm = TESForm::GetById(pFormIdComponent->Id);
            pActor = Cast<Actor>(pForm);
        }

        InterpolationSystem::Update(pActor, interpolationComponent, cNow);
    }

    auto animatedView = m_world.view<RemoteComponent, RemoteAnimationComponent, InterpolationComponent, FormIdComponent>();

    for (auto entity : animatedView)
    {
        auto& animationComponent = animatedView.get<RemoteAnimationComponent>(entity);
        auto& formIdComponent = animatedView.get<FormIdComponent>(entity);

        auto* pForm = TESForm::GetById(formIdComponent.Id);
        auto* pActor = Cast<Actor>(pForm);
        if (!pActor)
            continue;

        // Actions run on the clock the interpolation pass above just advanced, so the body and its animations stay in step
        const auto cTick = InterpolationSystem::GetPlaybackTick(animatedView.get<InterpolationComponent>(entity));

        AnimationSystem::Update(m_world, pActor, animationComponent, cTick);
    }

    auto facegenView = m_world.view<FormIdComponent, FaceGenComponent>();

    for (auto entity : facegenView)
    {
        auto& formIdComponent = facegenView.get<FormIdComponent>(entity);
        auto& faceGenComponent = facegenView.get<FaceGenComponent>(entity);

        const auto* pForm = TESForm::GetById(formIdComponent.Id);
        auto* pActor = Cast<Actor>(pForm);
        if (!pActor)
            continue;

        FaceGenSystem::Update(m_world, pActor, faceGenComponent);
    }

    auto waitingView = m_world.view<FormIdComponent, WaitingFor3D>();

    Vector<entt::entity> readyEntities;
    for (auto entity : waitingView)
    {
        auto& formIdComponent = waitingView.get<FormIdComponent>(entity);
        auto& waitingFor3D = waitingView.get<WaitingFor3D>(entity);

        Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor || !pActor->GetNiNode())
            continue;

        // By now, the actor has materialized in the world and is ready for further setup

        pActor->SetActorInventory(waitingFor3D.SpawnRequest.InventoryContent);
        InventoryService::Expect(m_world, entity, waitingFor3D.SpawnRequest.InventoryContent);
        pActor->SetFactions(waitingFor3D.SpawnRequest.FactionsContent);

        const auto& inventoryEntries = waitingFor3D.SpawnRequest.InventoryContent.Entries;
        for (const auto& change : waitingFor3D.PendingEquipmentChanges)
        {
            // Items removed again before the 3D loaded are gone from the inventory, don't equip them back
            const bool isInventoryItem = !change.IsSpell && !change.IsShout;
            if (isInventoryItem && std::none_of(inventoryEntries.begin(), inventoryEntries.end(), [&change](const auto& acEntry) { return acEntry.BaseId == change.ItemId && acEntry.Count > 0; }))
                continue;

            InventoryService::ApplyEquipmentChange(pActor, change);
        }

        if (!waitingFor3D.SpawnRequest.ActionsToReplay.Actions.empty())
        {
            pActor->LoadAnimationVariables(waitingFor3D.SpawnRequest.ActionsToReplay.Actions[0].Variables);
        }

        m_weaponDrawUpdates[pActor->formID] = {waitingFor3D.SpawnRequest.IsWeaponDrawn};

        if (pActor->IsDead() != waitingFor3D.SpawnRequest.IsDead)
            waitingFor3D.SpawnRequest.IsDead ? pActor->Kill() : pActor->Respawn();

        if (pActor->IsVampireLord())
            pActor->FixVampireLordModel();

        readyEntities.push_back(entity);

        spdlog::info("Applied 3D for actor, form id: {:X}, dead: {}", pActor->formID, pActor->IsDead());
    }

    for (auto entity : readyEntities)
    {
        m_world.remove<WaitingFor3D>(entity);

        // Reprocess the remote actor now that an ownership grant can be accepted without immediately declining it.
        ProcessNewEntity(entity);
    }
}

void CharacterService::RunFactionsUpdates() const noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenSnapshots = 2000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenSnapshots)
        return;

    lastSendTimePoint = now;

    RequestFactionsChanges message;

    auto factionedActors = m_world.view<LocalComponent, CacheComponent, FormIdComponent>();
    for (auto entity : factionedActors)
    {
        auto& formIdComponent = factionedActors.get<FormIdComponent>(entity);
        auto& localComponent = factionedActors.get<LocalComponent>(entity);
        auto& cacheComponent = factionedActors.get<CacheComponent>(entity);

        const auto* pForm = TESForm::GetById(formIdComponent.Id);
        const auto* pActor = Cast<Actor>(pForm);
        if (!pActor)
            continue;

        // Check if cached factions and current factions are identical
        auto factions = pActor->GetFactions();

        if (cacheComponent.FactionsContent == factions)
            continue;

        cacheComponent.FactionsContent = factions;

        // If not send the current factions and replace the cached factions
        message.Changes[localComponent.Id] = factions;
    }

    if (!message.Changes.empty())
        m_transport.Send(message);
}

void CharacterService::RunSpawnUpdates() const noexcept
{
    auto invisibleView = m_world.view<RemoteComponent, InterpolationComponent, RemoteAnimationComponent, WaitingFor3D>(entt::exclude<FormIdComponent>);
    Vector<entt::entity> entities(invisibleView.begin(), invisibleView.end());

    for (const auto entity : entities)
    {
        auto& remoteComponent = m_world.get<RemoteComponent>(entity);
        auto& interpolationComponent = m_world.get<InterpolationComponent>(entity);

        if (const auto pWorldSpace = PlayerCharacter::Get()->GetWorldSpace())
        {
            float characterX = interpolationComponent.Position.x;
            float characterY = interpolationComponent.Position.y;
            const auto characterCoords = GridCellCoords::CalculateGridCellCoords(characterX, characterY);
            const TES* pTES = TES::Get();
            const auto playerCoords = GridCellCoords(pTES->centerGridX, pTES->centerGridY);

            // TODO(cosideci): IsDragon probably shouldn't be straight up false here.
            if (GridCellCoords::IsCellInGridCell(characterCoords, playerCoords, false))
            {
                auto* pActor = Cast<Actor>(TESForm::GetById(remoteComponent.CachedRefId));
                // The number of a deleted body may belong to somebody else by now, who would be pushed around in their place
                if (pActor && pActor->IsTemporary())
                {
                    const auto forms = m_world.view<FormIdComponent>();
                    if (std::any_of(forms.begin(), forms.end(), [&](const auto aOther) { return forms.get<FormIdComponent>(aOther).Id == remoteComponent.CachedRefId; }))
                    {
                        spdlog::warn("Server id {:X} had the body {:X} that belongs to someone else, they get their own", remoteComponent.Id, remoteComponent.CachedRefId);
                        remoteComponent.CachedRefId = 0;
                        pActor = nullptr;
                    }
                }
                if (!pActor)
                {
                    static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_nextBody; // By server id
                    const auto cNow = std::chrono::steady_clock::now();
                    auto& next = s_nextBody[remoteComponent.Id];
                    if (cNow < next)
                        continue;
                    next = cNow + 250ms;
                    pActor = CreateCharacterForEntity(entity);
                    if (!pActor)
                        continue;

                    remoteComponent.CachedRefId = pActor->formID;
                }

                pActor->MoveTo(PlayerCharacter::Get()->parentCell, interpolationComponent.Position);
            }
        }
    }
}

void CharacterService::RunExperienceUpdates() noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenSnapshots = 1000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenSnapshots)
        return;

    lastSendTimePoint = now;

    if (m_cachedExperience == 0.f)
        return;

    if (!World::Get().GetPartyService().IsInParty())
        return;

    SyncExperienceRequest message;
    message.Experience = m_cachedExperience;

    m_cachedExperience = 0.f;

    m_transport.Send(message);

    spdlog::debug("Sending over experience {}", message.Experience);
}

void CharacterService::ApplyCachedWeaponDraws(const UpdateEvent& acUpdateEvent) noexcept
{
    std::vector<uint32_t> toRemove{};

    for (auto& [cId, _] : s_weaponChecks)
    {
        auto& check = s_weaponChecks[cId];
        Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
        if (!pActor || !pActor->GetExtension()->IsRemote())
        {
            toRemove.push_back(cId);
            continue;
        }

        // 4 is out as well: this game sees no reason for it and wants it put away, but only the owner's game may do that. It was
        // taken for put away, so it was drawn once more, came out, was wanted away again and so on, every few seconds (the
        // Dragonborn fighting somebody in the other game, 15:03, 27/12).
        const uint32_t cIs = pActor->actorState.GetWeaponState();
        if (check.Wanted ? cIs == 3 || cIs == 4 : cIs != 3)
        {
            check.Seconds = 0.0;
            check.Tries = 0;
            continue;
        }

        if (check.Tries >= cWeaponTries || pActor->IsDead() || pActor->actorState.IsBleedingOut() || !pActor->GetNiNode() || m_weaponDrawUpdates.contains(cId))
            continue;

        check.Seconds += acUpdateEvent.Delta;
        // Longer apart with every try, in case this one just can't
        if (check.Seconds < cWeaponDifferentFor * (1 + 2 * check.Tries))
            continue;

        check.Seconds = 0.0;
        check.Tries++;
        spdlog::info("Weapon of {:X} is {} in its owner's game, putting it right (try {}), state {} here", cId, check.Wanted ? "drawn" : "put away", check.Tries, cIs);
        if (const uint32_t cState = pActor->actorState.GetWeaponState(); cState != 0 && cState != 3 && !pActor->actorState.IsInFurniture())
        {
            pActor->actorState.ClearWeaponState();
            BSFixedString stand("IdleForceDefaultState");
            if (check.Tries > 1)
                spdlog::info("Weapon of {:X} hangs in state {}, animation from the start {}", cId, cState, pActor->SendAnimationEvent(&stand));
        }
        m_weaponDrawUpdates[cId] = {check.Wanted};
    }

    for (uint32_t id : toRemove)
        s_weaponChecks.erase(id);
    toRemove.clear();

    for (auto& [cId, _] : m_weaponDrawUpdates)
    {
        auto& data = m_weaponDrawUpdates[cId];

        data.m_timer += acUpdateEvent.Delta;

        // Remote actors get 2 passes because Skyrim's weapon drawing is the most finnicky thing in existence.
        double maxTime = data.m_isFirstPass ? 0.5 : 2.0;
        if (data.m_timer <= maxTime)
            continue;

        Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
        if (!pActor || !pActor->GetExtension()->IsRemote())
        {
            toRemove.push_back(cId);
            continue;
        }

        // It is put away already. Doing it once more would leave it stuck on its way back, and drawing it later wouldn't show.
        // The same goes for the second pass on one that is out by now or on its way: drawing starts over, the animation has nothing
        // left to do, and it never counts as drawn. Repaired again every five seconds (10:37, 27/12).
        const uint32_t cState = pActor->actorState.GetWeaponState();
        const bool cIsOut = !data.m_isFirstPass && cState >= 1 && cState <= 4;
        if (data.m_drawWeapon ? !cIsOut : cState != 0)
            pActor->SetWeaponDrawnEx(data.m_drawWeapon);

        if (!data.m_isFirstPass)
            toRemove.push_back(cId);

        data.m_isFirstPass = false;
    }

    for (uint32_t id : toRemove)
        m_weaponDrawUpdates.erase(id);
}
