#include <Services/BattleService.h>
#include <Services/CharacterService.h>
#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/CharacterSpawnedEvent.h>
#include <Events/CharacterExteriorCellChangeEvent.h>
#include <Events/CharacterInteriorCellChangeEvent.h>
#include <Events/PlayerEnterWorldEvent.h>
#include <Events/UpdateEvent.h>
#include <Events/CharacterRemoveEvent.h>
#include <Events/OwnershipTransferEvent.h>

#include <Game/OwnerView.h>

#include <Messages/NotifySpawnEnemies.h>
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
#include <Messages/RequestGamePause.h>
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

#include <Setting.h>

namespace
{
constexpr auto kCrimeHold = std::chrono::seconds(30); // without hearing that they're still needed
constexpr auto kCrimeTurn = std::chrono::seconds(25);
constexpr float kLoadedAround = 7000.f; // from here on a game may not have them, and would say no

// The leader's game gets everybody it has loaded. Flying across the edge of what it had loaded, the Dragonborn was lost there after
// two seconds, belonged to nobody, was asked for by the other game and claimed by the leader again: 191 times in six minutes, each time
// built anew (14:34, 27/12). A game that keeps losing somebody leaves them to the others for a while. Lucia took longer for a round:
// she fled into the inn in the leader's game, came out of the door in the other one and was claimed again, every 7 seconds (20:10).
constexpr auto kHandBackWindow = std::chrono::seconds(45);
constexpr auto kLeftAloneFor = std::chrono::seconds(120);
constexpr uint32_t kHandBacks = 4;
struct HandBacks
{
    std::chrono::steady_clock::time_point Since{};
    std::chrono::steady_clock::time_point LeftUntil{};
    uint32_t Count{};
};
std::map<std::tuple<uint32_t, uint32_t, uint32_t>, HandBacks> s_handBacks; // Mod, form, player

void CountHandBack(uint32_t aPlayerId, const GameId& acFormId) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (s_handBacks.size() > 512)
        std::erase_if(s_handBacks, [cNow](const auto& acEntry) { return cNow > acEntry.second.LeftUntil && cNow - acEntry.second.Since > kHandBackWindow; });
    auto& entry = s_handBacks[{acFormId.ModId, acFormId.BaseId, aPlayerId}];
    if (cNow - entry.Since > kHandBackWindow)
    {
        entry.Since = cNow;
        entry.Count = 0;
    }
    if (++entry.Count < kHandBacks || cNow < entry.LeftUntil)
        return;
    entry.LeftUntil = cNow + kLeftAloneFor;
    spdlog::info("Player {:X} keeps losing {:x}:{:06x} ({} times), the others go first for a while", aPlayerId, acFormId.ModId, acFormId.BaseId, entry.Count);
}

std::map<uint32_t, std::set<uint32_t>> s_takenAwayBy; // A body's server id, the players whose games have cleared it away

void SendAgain(World& aWorld, Player* apPlayer, entt::entity aEntity) noexcept
{
    if (aWorld.GetCharacterService().HasTakenAway(apPlayer, aEntity))
        return;
    constexpr auto kBetween = std::chrono::seconds(4); // a game asks after 5 at the earliest
    static std::map<std::pair<uint32_t, uint32_t>, std::chrono::steady_clock::time_point> s_sentAgain; // Player, server id

    const auto view = aWorld.view<OwnerComponent, CharacterComponent, CellIdComponent, MovementComponent, AnimationComponent>();
    const auto it = view.find(aEntity);
    if (it == view.end() || !view.get<OwnerComponent>(*it).GetOwner() || view.get<OwnerComponent>(*it).GetOwner() == apPlayer)
        return;
    if (!view.get<CellIdComponent>(*it).IsInRange(apPlayer->GetCellComponent(), view.get<CharacterComponent>(*it).IsDragon()))
        return;

    const auto cNow = std::chrono::steady_clock::now();
    std::erase_if(s_sentAgain, [cNow](const auto& acEntry) { return cNow - acEntry.second > kBetween; });
    if (!s_sentAgain.try_emplace({apPlayer->GetId(), World::ToInteger(aEntity)}, cNow).second)
        return;

    CharacterSpawnRequest message;
    CharacterService::Serialize(aWorld, aEntity, &message);
    apPlayer->Send(message);
    spdlog::info("Player {:X} doesn't have {:x}:{:06x} ({:X}) although they're near, sending them again", apPlayer->GetId(), message.FormId.ModId, message.FormId.BaseId, message.ServerId);
}

bool IsLeftToOthers(uint32_t aPlayerId, const GameId& acFormId) noexcept
{
    const auto it = s_handBacks.find({acFormId.ModId, acFormId.BaseId, aPlayerId});
    return it != s_handBacks.end() && std::chrono::steady_clock::now() < it->second.LeftUntil;
}

// People at the edge of what the leader's game has loaded walk out of it after a few steps, are lost there, go to the other game, step
// back in and are claimed again (Olfina, four times in 25 s, 29/12). The game that has them closer keeps them until they come closer.
constexpr int32_t kOutermost = GridCellCoords::m_gridsToLoad / 2;
std::map<uint32_t, uint32_t> s_comesCloser; // Server id, the leader who wanted them

// How many map squares from the middle of what this player's game has loaded, -1 indoors or in another world
int32_t SquaresAway(const CellIdComponent& acOf, const CellIdComponent& acPlayer) noexcept
{
    if (acOf.IsInInteriorCell() || acOf.WorldSpaceId != acPlayer.WorldSpaceId)
        return -1;
    return std::max(std::abs(acOf.CenterCoords.X - acPlayer.CenterCoords.X), std::abs(acOf.CenterCoords.Y - acPlayer.CenterCoords.Y));
}
} // namespace
namespace
{
Console::Setting bEnableXpSync{"Gameplay:bEnableXpSync", "Syncs combat XP within the party", true};
}

CharacterService::CharacterService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&CharacterService::OnUpdate>(this))
    , m_interiorCellChangeEventConnection(aDispatcher.sink<CharacterInteriorCellChangeEvent>().connect<&CharacterService::OnCharacterInteriorCellChange>(this))
    , m_exteriorCellChangeEventConnection(aDispatcher.sink<CharacterExteriorCellChangeEvent>().connect<&CharacterService::OnCharacterExteriorCellChange>(this))
    , m_characterAssignRequestConnection(aDispatcher.sink<PacketEvent<AssignCharacterRequest>>().connect<&CharacterService::OnAssignCharacterRequest>(this))
    , m_transferOwnershipConnection(aDispatcher.sink<PacketEvent<RequestOwnershipTransfer>>().connect<&CharacterService::OnOwnershipTransferRequest>(this))
    , m_ownershipTransferEventConnection(aDispatcher.sink<OwnershipTransferEvent>().connect<&CharacterService::OnOwnershipTransferEvent>(this))
    , m_claimOwnershipConnection(aDispatcher.sink<PacketEvent<RequestOwnershipClaim>>().connect<&CharacterService::OnOwnershipClaimRequest>(this))
    , m_gamePauseConnection(aDispatcher.sink<PacketEvent<RequestGamePause>>().connect<&CharacterService::OnGamePause>(this))
    , m_removeCharacterConnection(aDispatcher.sink<CharacterRemoveEvent>().connect<&CharacterService::OnCharacterRemoveEvent>(this))
    , m_characterSpawnedConnection(aDispatcher.sink<CharacterSpawnedEvent>().connect<&CharacterService::OnCharacterSpawned>(this))
    , m_referenceMovementSnapshotConnection(aDispatcher.sink<PacketEvent<ClientReferencesMoveRequest>>().connect<&CharacterService::OnReferencesMoveRequest>(this))
    , m_actionEventsConnection(aDispatcher.sink<PacketEvent<RequestActionEvents>>().connect<&CharacterService::OnActionEventsRequest>(this))
    , m_factionsChangesConnection(aDispatcher.sink<PacketEvent<RequestFactionsChanges>>().connect<&CharacterService::OnFactionsChanges>(this))
    , m_mountConnection(aDispatcher.sink<PacketEvent<MountRequest>>().connect<&CharacterService::OnMountRequest>(this))
    , m_newPackageConnection(aDispatcher.sink<PacketEvent<NewPackageRequest>>().connect<&CharacterService::OnNewPackageRequest>(this))
    , m_requestRespawnConnection(aDispatcher.sink<PacketEvent<RequestRespawn>>().connect<&CharacterService::OnRequestRespawn>(this))
    , m_syncExperienceConnection(aDispatcher.sink<PacketEvent<SyncExperienceRequest>>().connect<&CharacterService::OnSyncExperienceRequest>(this))
    , m_dialogueConnection(aDispatcher.sink<PacketEvent<DialogueRequest>>().connect<&CharacterService::OnDialogueRequest>(this))
    , m_subtitleConnection(aDispatcher.sink<PacketEvent<SubtitleRequest>>().connect<&CharacterService::OnSubtitleRequest>(this))
{
}

void CharacterService::Serialize(World& aRegistry, entt::entity aEntity, CharacterSpawnRequest* apSpawnRequest) noexcept
{
    const auto& characterComponent = aRegistry.get<CharacterComponent>(aEntity);

    apSpawnRequest->ServerId = World::ToInteger(aEntity);
    apSpawnRequest->AppearanceBuffer = characterComponent.SaveBuffer;
    apSpawnRequest->ChangeFlags = characterComponent.ChangeFlags;
    apSpawnRequest->FaceTints = characterComponent.FaceTints;
    apSpawnRequest->FactionsContent = characterComponent.FactionsContent;
    // Brought back since: the game that brought them along only doesn't know yet, and nobody else may get a living one marked as dead
    const auto* pReference = aRegistry.try_get<FormIdComponent>(aEntity);
    apSpawnRequest->IsDead = characterComponent.IsDead() && !(pReference && aRegistry.GetWorldMemoryService().IsBroughtBack(pReference->Id));
    apSpawnRequest->IsPlayer = characterComponent.IsPlayer();
    apSpawnRequest->IsWeaponDrawn = characterComponent.IsWeaponDrawn();
    apSpawnRequest->IsPlayerSummon = characterComponent.IsPlayerSummon();
    apSpawnRequest->PlayerId = characterComponent.PlayerId;
    apSpawnRequest->Cuts = apSpawnRequest->IsDead ? characterComponent.Cuts : 0;

    const auto* pOwnerComponent = aRegistry.try_get<OwnerComponent>(aEntity);
    if (pOwnerComponent)
    {
        apSpawnRequest->OwnershipEpoch = pOwnerComponent->OwnershipEpoch;
    }

    const auto* pFormIdComponent = aRegistry.try_get<FormIdComponent>(aEntity);
    if (pFormIdComponent)
    {
        apSpawnRequest->FormId = pFormIdComponent->Id;
    }

    const auto* pInventoryComponent = aRegistry.try_get<InventoryComponent>(aEntity);
    if (pInventoryComponent)
    {
        apSpawnRequest->InventoryContent = pInventoryComponent->Content;
    }

    const auto* pActorValuesComponent = aRegistry.try_get<ActorValuesComponent>(aEntity);
    if (pActorValuesComponent)
    {
        apSpawnRequest->InitialActorValues = pActorValuesComponent->CurrentActorValues;
    }

    if (characterComponent.BaseId)
    {
        apSpawnRequest->BaseId = characterComponent.BaseId.Id;
    }

    if (characterComponent.LeveledNpcPickId)
    {
        apSpawnRequest->LeveledNpcPickId = characterComponent.LeveledNpcPickId.Id;
    }

    const auto* pMovementComponent = aRegistry.try_get<MovementComponent>(aEntity);
    if (pMovementComponent)
    {
        apSpawnRequest->Position = pMovementComponent->Position;
        apSpawnRequest->Rotation.x = pMovementComponent->Rotation.x;
        apSpawnRequest->Rotation.y = pMovementComponent->Rotation.z;
    }

    const auto* pCellIdComponent = aRegistry.try_get<CellIdComponent>(aEntity);
    if (pCellIdComponent)
    {
        apSpawnRequest->CellId = pCellIdComponent->Cell;
    }

    auto& animationComponent = aRegistry.get<AnimationComponent>(aEntity);
    apSpawnRequest->ActionsToReplay = animationComponent.ActionsReplayCache.FormRefinedReplayChain();
}

void CharacterService::OnUpdate(const UpdateEvent&) const noexcept
{
    ProcessFactionsChanges();

    // Somebody may have come by since, or closed their own map
    static std::chrono::steady_clock::time_point s_nextLook{};
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < s_nextLook)
        return;
    s_nextLook = cNow + std::chrono::seconds(1);
    KeepRiders();
    GiveCloserOnes();
    SweepBodies();
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer->IsPaused())
            HandOverIdle(pPlayer);
    }
}

void CharacterService::OnCharacterExteriorCellChange(const CharacterExteriorCellChangeEvent& acEvent) const noexcept
{
    CharacterSpawnRequest spawnMessage;
    Serialize(m_world, acEvent.Entity, &spawnMessage);

    NotifyRemoveCharacter removeMessage;
    removeMessage.ServerId = World::ToInteger(acEvent.Entity);

    for (auto pPlayer : m_world.GetPlayerManager())
    {
        if (acEvent.Owner == pPlayer)
            continue;

        if (pPlayer->GetCellComponent().WorldSpaceId != acEvent.WorldSpaceId || pPlayer->GetCellComponent().WorldSpaceId == acEvent.WorldSpaceId && !GridCellCoords::IsCellInGridCell(acEvent.CurrentCoords, pPlayer->GetCellComponent().CenterCoords, false))
        {
            pPlayer->Send(removeMessage);
        }
        else if (pPlayer->GetCellComponent().WorldSpaceId == acEvent.WorldSpaceId && GridCellCoords::IsCellInGridCell(acEvent.CurrentCoords, pPlayer->GetCellComponent().CenterCoords, false))
        {
            pPlayer->Send(spawnMessage);
        }
    }
}

void CharacterService::OnCharacterInteriorCellChange(const CharacterInteriorCellChangeEvent& acEvent) const noexcept
{
    CharacterSpawnRequest spawnMessage;
    Serialize(m_world, acEvent.Entity, &spawnMessage);

    NotifyRemoveCharacter removeMessage;
    removeMessage.ServerId = World::ToInteger(acEvent.Entity);

    for (auto pPlayer : m_world.GetPlayerManager())
    {
        if (acEvent.Owner == pPlayer)
            continue;

        if (acEvent.NewCell == pPlayer->GetCellComponent().Cell)
            pPlayer->Send(spawnMessage);
        else
            pPlayer->Send(removeMessage);
    }
}

void CharacterService::OnAssignCharacterRequest(const PacketEvent<AssignCharacterRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;
    const auto& refId = message.ReferenceId;

    const auto isPlayer = (refId.ModId == 0 && refId.BaseId == 0x14);
    const auto isCustom = isPlayer || refId.ModId == std::numeric_limits<uint32_t>::max();

    // Check if id is the player
    if (!isCustom)
    {
        // Look for the character
        auto view = m_world.view<FormIdComponent, ActorValuesComponent, CharacterComponent, MovementComponent, CellIdComponent, OwnerComponent, InventoryComponent>();

        const auto itor = std::find_if(
            std::begin(view), std::end(view),
            [view, refId](auto entity)
            {
                const auto& formIdComponent = view.get<FormIdComponent>(entity);

                return formIdComponent.Id == refId;
            });

        if (itor != std::end(view))
        {
            spdlog::debug("FormId: {:x}:{:x} is already managed", refId.ModId, refId.BaseId);
            // A game that asks for somebody has them again
            if (const auto taken = s_takenAwayBy.find(World::ToInteger(*itor)); taken != s_takenAwayBy.end())
                taken->second.erase(acMessage.pPlayer->GetId());

            auto& ownerComponent = view.get<OwnerComponent>(*itor);
            auto& characterComponent = view.get<CharacterComponent>(*itor);
            const bool isOwner = ownerComponent.GetOwner() == acMessage.pPlayer;
            const bool cComesAlong = !isOwner && ComesAlong(acMessage.pPlayer, *itor, message);
            const bool transferToLeader = !isOwner && !cComesAlong && CanClaimOwnership(acMessage.pPlayer, *itor, ownerComponent.OwnershipEpoch, OwnershipTransferReason::LeaderAssignment);

            if (!characterComponent.LeveledNpcPickId && message.LeveledNpcPickId != GameId{})
            {
                characterComponent.LeveledNpcPickId = FormIdComponent(message.LeveledNpcPickId);
                spdlog::debug(
                    "Stored previously unknown leveled NPC pick {:x}:{:x} for FormId {:x}:{:x}",
                    message.LeveledNpcPickId.ModId,
                    message.LeveledNpcPickId.BaseId,
                    refId.ModId,
                    refId.BaseId);
            }

            AssignCharacterResponse response{};
            response.Cookie = message.Cookie;
            response.Owner = isOwner;
            PopulateAssignmentResponse(*itor, response);
            acMessage.pPlayer->Send(response);

            // The assignment response establishes a remote component before the grant arrives.
            if (transferToLeader)
                TransferOwnership(acMessage.pPlayer, *itor, OwnershipTransferReason::LeaderAssignment);
            else if (cComesAlong)
                BringAlong(acMessage.pPlayer, *itor);

            return;
        }
    }

    // This entity has no owner create it
    CreateCharacter(acMessage);
}

void CharacterService::OnOwnershipTransferRequest(const PacketEvent<RequestOwnershipTransfer>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;

    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent, MovementComponent>();
    const auto it = view.find(cEntity);
    if (it == view.end())
    {
        spdlog::debug("Ignored ownership release from player {:X} for missing actor {:X}", acMessage.pPlayer->GetId(), message.ServerId);
        return;
    }

    // Whoever runs it, that game doesn't have the body any more. One that lies out of its sight was only unloaded with the place
    if (message.Reason == OwnershipReleaseReason::TakenAway && view.get<CharacterComponent>(*it).IsDead() && !view.get<CharacterComponent>(*it).IsPlayer() &&
        acMessage.pPlayer->GetCellComponent().IsInRange(view.get<CellIdComponent>(*it), view.get<CharacterComponent>(*it).IsDragon()))
    {
        OnBodyTakenAway(acMessage.pPlayer, cEntity);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);
    if (ownerComponent.GetOwner() != acMessage.pPlayer || ownerComponent.OwnershipEpoch != message.OwnershipEpoch)
    {
        const uint32_t ownerId = ownerComponent.GetOwner() ? ownerComponent.GetOwner()->GetId() : 0;
        spdlog::debug(
            "Ignored ownership release from player {:X} for actor {:X}; current owner is {:X} and requested epoch {} does not match {}",
            acMessage.pPlayer->GetId(), message.ServerId, ownerId, message.OwnershipEpoch, ownerComponent.OwnershipEpoch);
        return;
    }

    const bool cIsDeclined = message.Reason == OwnershipReleaseReason::DeclineGrant;
    if (!cIsDeclined && message.Reason != OwnershipReleaseReason::Relinquish && message.Reason != OwnershipReleaseReason::TakenAway)
    {
        spdlog::warn("Ignored ownership release with invalid reason from player {:X} for actor {:X}", acMessage.pPlayer->GetId(), message.ServerId);
        return;
    }

    auto& characterComponent = view.get<CharacterComponent>(*it);
    if (characterComponent.IsPlayerSummon() || characterComponent.SpawnTag.ModId == NotifySpawnEnemies::kPartnerTag)
    {
        spdlog::info("Removing summon {:X} after player {:X} relinquished ownership", message.ServerId, acMessage.pPlayer->GetId());
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(message.ServerId));
        return;
    }

    // A horse nobody rides any more: the next game would only have it stand around
    if (message.Reason == OwnershipReleaseReason::TakenAway && characterComponent.IsMount() && !m_world.all_of<FormIdComponent>(cEntity))
    {
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(message.ServerId, true));
        return;
    }

    if (!cIsDeclined && m_world.ctx().at<BattleService>().IsDone(cEntity) && !m_world.ctx().at<BattleService>().StaysHere(cEntity))
    {
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(message.ServerId));
        return;
    }

    if (const auto* pForm = m_world.try_get<FormIdComponent>(cEntity))
        CountHandBack(acMessage.pPlayer->GetId(), pForm->Id);

    if (!cIsDeclined && (message.WorldSpaceId || message.CellId))
    {
        const auto* pFormIdComponent = m_world.try_get<FormIdComponent>(cEntity);
        if (pFormIdComponent)
        {
            NotifyActorTeleport notify{};
            notify.FormId = pFormIdComponent->Id;
            notify.WorldSpaceId = message.WorldSpaceId;
            notify.CellId = message.CellId;
            notify.Position = message.Position;

            GameServer::Get()->SendToPlayers(notify, acMessage.pPlayer);
        }

        auto& cellIdComponent = view.get<CellIdComponent>(*it);
        cellIdComponent.WorldSpaceId = message.WorldSpaceId;
        cellIdComponent.Cell = message.CellId;
        cellIdComponent.CenterCoords = GridCellCoords::CalculateGridCellCoords(message.Position);

        auto& movementComponent = view.get<MovementComponent>(*it);
        movementComponent.Position = message.Position;
    }

    // A normal release starts a fresh search. A declined grant continues the current
    // search, retaining failed candidates so unloaded clients cannot bounce ownership.
    if (!cIsDeclined)
        ownerComponent.InvalidOwners.clear();
    else
        ownerComponent.FollowAfter = std::chrono::steady_clock::now() + 45s;

    ownerComponent.InvalidOwners.push_back(acMessage.pPlayer);

    TransferToNextOwner(cEntity, OwnershipTransferReason::Relinquish);
}

bool CharacterService::HasTakenAway(const Player* apPlayer, const entt::entity aEntity) const noexcept
{
    const auto it = s_takenAwayBy.find(World::ToInteger(aEntity));
    if (it == s_takenAwayBy.end() || !apPlayer || !it->second.count(apPlayer->GetId()))
        return false;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    return pCharacter && pCharacter->IsDead(); // whoever is alive again belongs in every game
}

// Skyrim clears bodies away by itself when many lie around, and so do the battles. A body used to be handed on to the next game then, which
// stood it up, cleared it away as well and handed it back (guards of Dawnstar, 29/12 14:33). Now it goes for everybody.
void CharacterService::OnBodyTakenAway(Player* apPlayer, const entt::entity aEntity) const noexcept
{
    s_takenAwayBy[World::ToInteger(aEntity)].insert(apPlayer->GetId());
    if (TakeAwayUnwatched(aEntity))
        return;
    auto& owner = m_world.get<OwnerComponent>(aEntity);
    if (owner.GetOwner() != apPlayer)
        return;
    owner.InvalidOwners.clear();
    owner.InvalidOwners.push_back(apPlayer);
    TransferToNextOwner(aEntity, OwnershipTransferReason::Relinquish);
}

// Somebody whose game still shows the body stands next to it, maybe with a hand in its pockets, or has it in front of them: there it stays
bool CharacterService::TakeAwayUnwatched(const entt::entity aEntity) const noexcept
{
    constexpr float cBeside = 1500.f, cInSight = 5000.f;
    const auto* pLies = m_world.try_get<MovementComponent>(aEntity);
    const auto* pCell = m_world.try_get<CellIdComponent>(aEntity);
    if (!pLies || !pCell)
        return false;
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (HasTakenAway(pPlayer, aEntity) || !pPlayer->GetCellComponent().IsInRange(*pCell, false))
            continue;
        const auto cCharacter = pPlayer->GetCharacter();
        const auto* pStands = cCharacter && m_world.valid(*cCharacter) ? m_world.try_get<MovementComponent>(*cCharacter) : nullptr;
        if (!pStands)
            continue;
        const glm::vec3 cTo = glm::vec3(pLies->Position) - glm::vec3(pStands->Position);
        const float cAway = glm::length(cTo);
        // Rotation.z is the way they face: 0 is north, clockwise. In front of them: 70 degrees to each side
        if (cAway < cBeside || (cAway < cInSight && cTo.x * std::sin(pStands->Rotation.z) + cTo.y * std::cos(pStands->Rotation.z) > cAway * 0.34f))
            return false;
    }
    if (!m_world.GetWorldMemoryService().ClearAway(aEntity))
        return false;
    const uint32_t cId = World::ToInteger(aEntity);
    spdlog::info("Body {:X} is cleared away for everybody", cId);
    s_takenAwayBy.erase(cId);
    m_world.GetDispatcher().trigger(CharacterRemoveEvent(cId, true));
    return true;
}

void CharacterService::SweepBodies() const noexcept
{
    std::vector<uint32_t> ids;
    for (const auto& [id, players] : s_takenAwayBy)
        ids.push_back(id);
    for (const uint32_t cId : ids)
    {
        const auto cEntity = static_cast<entt::entity>(cId);
        const auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr;
        if (!pCharacter || !pCharacter->IsDead())
            s_takenAwayBy.erase(cId);
        else
            TakeAwayUnwatched(cEntity);
    }
}

void CharacterService::OnOwnershipTransferEvent(const OwnershipTransferEvent& acEvent) const noexcept
{
    // A disconnect starts a fresh search; previously unavailable clients may be ready now.
    const auto view = m_world.view<OwnerComponent>();
    if (const auto it = view.find(acEvent.Entity); it != view.end())
        view.get<OwnerComponent>(*it).InvalidOwners.clear();

    TransferToNextOwner(acEvent.Entity, OwnershipTransferReason::OwnerUnavailable);
}

void CharacterService::OnCharacterRemoveEvent(const CharacterRemoveEvent& acEvent) const noexcept
{
    m_world.GetWorldMemoryService().KeepBody(static_cast<entt::entity>(acEvent.ServerId));
    m_world.GetWorldMemoryService().KeepNpc(static_cast<entt::entity>(acEvent.ServerId));
    const auto view = m_world.view<OwnerComponent>();
    const auto it = view.find(static_cast<entt::entity>(acEvent.ServerId));
    if (it == view.end())
        return;

    GameServer::Get()->GetWorld().GetScriptService().HandleCharacterDestoy(*it);

    NotifyRemoveCharacter response;
    response.ServerId = acEvent.ServerId;
    response.IsTakenAway = acEvent.IsTakenAway;

    for (auto pPlayer : m_world.GetPlayerManager())
        pPlayer->Send(response);

    m_world.destroy(*it);
    spdlog::debug("Character destroyed {:X}", acEvent.ServerId);
}

void CharacterService::OnOwnershipClaimRequest(const PacketEvent<RequestOwnershipClaim>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;
    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    const auto cReason = message.ForCrime ? OwnershipTransferReason::Crime : OwnershipTransferReason::LeaderClaim;

    // A game that hears somebody's steps and doesn't have them asks, with a claim without an epoch. They're sent once more.
    if (!message.ForCrime && message.ExpectedOwnershipEpoch == 0)
    {
        SendAgain(m_world, acMessage.pPlayer, cEntity);
        return;
    }

    if (message.ForCrime)
    {
        auto* pOwner = m_world.try_get<OwnerComponent>(cEntity);
        if (pOwner && pOwner->GetOwner() == acMessage.pPlayer)
        {
            const auto cNow = std::chrono::steady_clock::now();
            if (cNow > pOwner->CrimeUntil)
                pOwner->CrimeSince = cNow;
            pOwner->CrimeUntil = cNow + kCrimeHold;
            return;
        }
    }

    if (!CanClaimOwnership(acMessage.pPlayer, cEntity, message.ExpectedOwnershipEpoch, cReason))
    {
        // A claim from an older epoch means the leader missed a transfer and would keep claiming with it.
        // Send it the current owner so it catches up and can claim again.
        const auto view = m_world.view<OwnerComponent, CharacterComponent>();
        const auto it = view.find(cEntity);
        if (it == view.end())
            return;

        const auto& ownerComponent = view.get<OwnerComponent>(*it);
        Player* const pOwner = ownerComponent.GetOwner();
        if (!pOwner || pOwner == acMessage.pPlayer || message.ExpectedOwnershipEpoch >= ownerComponent.OwnershipEpoch)
            return;

        NotifyOwnershipTransfer notify{};
        notify.ServerId = message.ServerId;
        notify.OwnerPlayerId = pOwner->GetId();
        notify.OwnershipEpoch = ownerComponent.OwnershipEpoch;
        notify.CurrentActorData = BuildActorData(cEntity);
        notify.LeveledNpcPickId = view.get<CharacterComponent>(*it).LeveledNpcPickId.Id;
        if (const auto* pMovement = m_world.try_get<MovementComponent>(cEntity))
            notify.Position = pMovement->Position;
        if (const auto* pCell = m_world.try_get<CellIdComponent>(cEntity))
        {
            notify.CellId = pCell->Cell;
            notify.WorldSpaceId = pCell->WorldSpaceId;
        }
        acMessage.pPlayer->Send(notify);
        return;
    }

    if (TransferOwnership(acMessage.pPlayer, cEntity, cReason) && message.ForCrime)
    {
        auto& owner = m_world.get<OwnerComponent>(cEntity);
        owner.CrimeSince = std::chrono::steady_clock::now();
        owner.CrimeUntil = owner.CrimeSince + kCrimeHold;
    }
}

void CharacterService::OnGamePause(const PacketEvent<RequestGamePause>& acMessage) const noexcept
{
    Player* const pPlayer = acMessage.pPlayer;
    if (pPlayer->IsPaused() != acMessage.Packet.IsPaused)
        spdlog::debug("The game of player {:X} {}, {} can do without it", pPlayer->GetId(), acMessage.Packet.IsPaused ? "stands still" : "goes on", acMessage.Packet.Idle.size());
    pPlayer->SetPaused(acMessage.Packet.IsPaused, acMessage.Packet.IsPaused ? acMessage.Packet.Idle : Vector<uint32_t>{});
    if (pPlayer->IsPaused())
        HandOverIdle(pPlayer);
}
void CharacterService::OnCharacterSpawned(const CharacterSpawnedEvent& acEvent) const noexcept
{
    CharacterSpawnRequest message;
    Serialize(m_world, acEvent.Entity, &message);

    const auto& ownerComp = m_world.get<OwnerComponent>(acEvent.Entity);
    if (!GameServer::Get()->SendToPlayersInRange(message, acEvent.Entity, ownerComp.GetOwner()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);

    GameServer::Get()->GetWorld().GetScriptService().HandleCharacterSpawn(acEvent.Entity);
}

void CharacterService::OnReferencesMoveRequest(const PacketEvent<ClientReferencesMoveRequest>& acMessage) const noexcept
{
    OwnerView<MovementComponent, CellIdComponent, CharacterComponent> view(m_world, acMessage.GetSender());

    auto& message = acMessage.Packet;

    // Relayed as soon as it arrives, with the owner's capture tick, so receivers can schedule it on the owner's timeline.
    // Snapshots can arrive out of order, receivers sort them out.
    Map<Player*, ServerReferencesMoveRequest> messages;

    for (auto& [id, movement] : message.Updates)
    {
        const auto entity = static_cast<entt::entity>(id);

        auto itor = view.find(entity);
        if (itor == std::end(view))
        {
            spdlog::debug("{:x} requested move of {:x} but does not exist", acMessage.pPlayer->GetConnectionId(), World::ToInteger(entity));
            continue;
        }

        auto& movementComponent = view.get<MovementComponent>(*itor);
        auto& cellIdComponent = view.get<CellIdComponent>(*itor);
        const auto& characterComponent = view.get<CharacterComponent>(*itor);

        movementComponent.Tick = message.Tick;
        movementComponent.Position = movement.Position;
        movementComponent.Rotation = glm::vec3(movement.Rotation.x, 0.f, movement.Rotation.y);
        movementComponent.Variables = movement.Variables;
        movementComponent.Direction = movement.Direction;

        cellIdComponent.Cell = movement.CellId;
        cellIdComponent.WorldSpaceId = movement.WorldSpaceId;
        cellIdComponent.CenterCoords = GridCellCoords::CalculateGridCellCoords(movement.Position.x, movement.Position.y);

        for (auto pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer == acMessage.pPlayer || !cellIdComponent.IsInRange(pPlayer->GetCellComponent(), characterComponent.IsDragon()))
                continue;

            auto& relay = messages[pPlayer];
            relay.Tick = message.Tick;
            relay.Updates[id] = movement;
        }
    }

    // Sent right away, Nagle would hold every relay back by up to 5 ms waiting for more to share the packet with
    for (auto& [pPlayer, relay] : messages)
        pPlayer->Send(relay, TiltedPhoques::kUnreliableNoNagle);
}

void CharacterService::OnActionEventsRequest(const PacketEvent<RequestActionEvents>& acMessage) const noexcept
{
    OwnerView<AnimationComponent> view(m_world, acMessage.GetSender());

    auto& message = acMessage.Packet;

    for (auto& [id, actions] : message.Actions)
    {
        const auto entity = static_cast<entt::entity>(id);

        auto itor = view.find(entity);
        if (itor == std::end(view))
        {
            spdlog::debug("{:x} requested actions of {:x} but does not exist", acMessage.pPlayer->GetConnectionId(), World::ToInteger(entity));
            continue;
        }

        NotifyActionEvents notify;
        auto& acceptedActions = notify.Actions[id];

        for (auto& action : actions)
        {
            auto [canceled, reason] = GameServer::Get()->GetWorld().GetScriptService().HandleCharacterMove(entity);
            if (!canceled)
                acceptedActions.push_back(action);
        }

        view.get<AnimationComponent>(*itor).ActionsReplayCache.AppendAll(actions);

        if (!acceptedActions.empty())
            GameServer::Get()->SendToPlayersInRange(notify, entity, acMessage.pPlayer);
    }
}

void CharacterService::OnFactionsChanges(const PacketEvent<RequestFactionsChanges>& acMessage) const noexcept
{
    OwnerView<CharacterComponent> view(m_world, acMessage.GetSender());

    auto& message = acMessage.Packet;

    for (auto& [id, factions] : message.Changes)
    {
        auto it = view.find(static_cast<entt::entity>(id));

        if (it == std::end(view) || view.get<OwnerComponent>(*it).GetOwner() != acMessage.pPlayer)
            continue;

        auto& characterComponent = view.get<CharacterComponent>(*it);
        characterComponent.FactionsContent = factions;
        characterComponent.SetDirtyFactions(true);
    }
}

void CharacterService::OnMountRequest(const PacketEvent<MountRequest>& acMessage) const noexcept
{
    const auto& message = acMessage.Packet;
    const entt::entity cRiderEntity = static_cast<entt::entity>(message.RiderId);
    const entt::entity cMountEntity = static_cast<entt::entity>(message.MountId);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto riderIt = view.find(cRiderEntity);
    const auto mountIt = view.find(cMountEntity);

    if (message.Kind == MountRequest::kGotOff && riderIt != view.end())
    {
        const auto& owner = view.get<OwnerComponent>(*riderIt);
        auto& rider = view.get<CharacterComponent>(*riderIt);
        if (owner.GetOwner() != acMessage.pPlayer || owner.OwnershipEpoch != message.RiderOwnershipEpoch || !rider.RidesOn)
            return;
        NotifyMount notify;
        notify.Kind = MountRequest::kGotOff;
        notify.RiderId = message.RiderId;
        notify.MountId = *rider.RidesOn;
        rider.RidesOn.reset();
        if (!GameServer::Get()->SendToPlayersInRange(notify, cRiderEntity, acMessage.GetSender()))
            spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
        return;
    }

    if (riderIt == view.end() || mountIt == view.end() || cRiderEntity == cMountEntity)
    {
        spdlog::debug("Rejected mount request from player {:X} because rider {:X} or mount {:X} is invalid", acMessage.pPlayer->GetId(), message.RiderId, message.MountId);
        return;
    }

    if (!view.get<CharacterComponent>(*mountIt).IsMount())
    {
        spdlog::warn("Rejected mount request from player {:X} because actor {:X} is not a mount", acMessage.pPlayer->GetId(), message.MountId);
        return;
    }

    const auto& riderOwner = view.get<OwnerComponent>(*riderIt);
    const auto& mountOwner = view.get<OwnerComponent>(*mountIt);
    if (riderOwner.GetOwner() != acMessage.pPlayer || riderOwner.OwnershipEpoch != message.RiderOwnershipEpoch || mountOwner.OwnershipEpoch != message.MountOwnershipEpoch)
    {
        spdlog::debug(
            "Rejected stale mount request from player {:X} for rider {:X} at epoch {} and mount {:X} at epoch {}; current epochs are {} and {}",
            acMessage.pPlayer->GetId(), message.RiderId, message.RiderOwnershipEpoch, message.MountId, message.MountOwnershipEpoch,
            riderOwner.OwnershipEpoch, mountOwner.OwnershipEpoch);
        return;
    }

    const auto& mountCell = view.get<CellIdComponent>(*mountIt);
    if (!acMessage.pPlayer->GetCellComponent().IsInRange(mountCell, view.get<CharacterComponent>(*mountIt).IsDragon()))
    {
        spdlog::debug("Rejected mount request from player {:X} because mount {:X} is out of range", acMessage.pPlayer->GetId(), message.MountId);
        return;
    }

    if (!TransferOwnership(acMessage.pPlayer, *mountIt, OwnershipTransferReason::Mount))
        return;

    if (message.Kind == MountRequest::kRides && !view.get<CharacterComponent>(*riderIt).IsPlayer())
    {
        view.get<CharacterComponent>(*riderIt).RidesOn = message.MountId; // KeepRiders tells the others
        return;
    }

    NotifyMount notify;
    notify.RiderId = message.RiderId;
    notify.MountId = message.MountId;

    if (!GameServer::Get()->SendToPlayersInRange(notify, cMountEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::OnNewPackageRequest(const PacketEvent<NewPackageRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    NotifyNewPackage notify;
    notify.ActorId = message.ActorId;
    notify.PackageId = message.PackageId;

    const entt::entity cEntity = static_cast<entt::entity>(message.ActorId);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::OnRequestRespawn(const PacketEvent<RequestRespawn>& acMessage) const noexcept
{
    auto view = m_world.view<OwnerComponent, CharacterComponent>();
    auto it = view.find(static_cast<entt::entity>(acMessage.Packet.ActorId));
    if (it == view.end())
    {
        spdlog::warn("No OwnerComponent found for actor id {:X}", acMessage.Packet.ActorId);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);

    // Replay cache needs to be cleared when a character respawns
    if (auto* pAnimationComponent = m_world.try_get<AnimationComponent>(*it))
        pAnimationComponent->ActionsReplayCache.Clear();

    if (ownerComponent.GetOwner() == acMessage.pPlayer)
    {
        if (!acMessage.Packet.AppearanceBuffer.empty())
        {
            auto& characterComponent = view.get<CharacterComponent>(*it);
            characterComponent.SaveBuffer = acMessage.Packet.AppearanceBuffer;
            characterComponent.ChangeFlags = acMessage.Packet.ChangeFlags;
        }

        NotifyRespawn notify;
        notify.ActorId = acMessage.Packet.ActorId;

        if (!GameServer::Get()->SendToPlayersInRange(notify, *it, acMessage.GetSender()))
            spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
    }
    else
    {
        CharacterSpawnRequest message;
        Serialize(m_world, *it, &message);

        acMessage.GetSender()->Send(message);
    }
}

void CharacterService::OnSyncExperienceRequest(const PacketEvent<SyncExperienceRequest>& acMessage) const noexcept
{
    if (!bEnableXpSync)
        return;

    NotifySyncExperience notify;
    notify.Experience = acMessage.Packet.Experience;

    const auto& partyComponent = acMessage.pPlayer->GetParty();
    GameServer::Get()->SendToParty(notify, partyComponent, acMessage.GetSender());
}

void CharacterService::OnDialogueRequest(const PacketEvent<DialogueRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    NotifyDialogue notify{};
    notify.ServerId = message.ServerId;
    notify.SoundFilename = message.SoundFilename;
    notify.SceneId = message.SceneId;
    notify.ScenePhase = message.ScenePhase;

    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::OnSubtitleRequest(const PacketEvent<SubtitleRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    NotifySubtitle notify{};
    notify.ServerId = message.ServerId;
    notify.Text = message.Text;
    notify.SceneId = message.SceneId;
    notify.ScenePhase = message.ScenePhase;

    const entt::entity cEntity = static_cast<entt::entity>(message.ServerId);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.GetSender()))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void CharacterService::CreateCharacter(const PacketEvent<AssignCharacterRequest>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    const auto gameId = message.ReferenceId;
    const auto baseId = message.FormId;

    const auto cEntity = m_world.create();
    const auto isTemporary = gameId.ModId == std::numeric_limits<uint32_t>::max();
    const auto isPlayer = (gameId.ModId == 0 && gameId.BaseId == 0x14);
    const auto isCustom = isPlayer || isTemporary;

    // For player characters and temporary forms
    if (!isCustom)
    {
        m_world.emplace<FormIdComponent>(cEntity, gameId.BaseId, gameId.ModId);
    }
    else if (baseId != GameId{} && !isTemporary)
    {
        m_world.destroy(cEntity);
        spdlog::warn("Unexpected NpcId, player {:x} might be forging packets", acMessage.pPlayer->GetConnectionId());
        return;
    }

    auto* const pServer = GameServer::Get();

    m_world.emplace<OwnerComponent>(cEntity, acMessage.pPlayer);

    auto& cellIdComponent = m_world.emplace<CellIdComponent>(cEntity, message.CellId);
    if (message.WorldSpaceId != GameId{})
    {
        cellIdComponent.WorldSpaceId = message.WorldSpaceId;
        cellIdComponent.CenterCoords = GridCellCoords::CalculateGridCellCoords(message.Position);
    }

    auto& characterComponent = m_world.emplace<CharacterComponent>(cEntity);
    characterComponent.ChangeFlags = message.ChangeFlags;
    characterComponent.SaveBuffer = std::move(message.AppearanceBuffer);
    characterComponent.BaseId = FormIdComponent(message.FormId);
    // Client-authoritative like BaseId; worst case a forged id changes which NPC identity renders.
    if (message.LeveledNpcPickId != GameId{})
        characterComponent.LeveledNpcPickId = FormIdComponent(message.LeveledNpcPickId);

    if (characterComponent.LeveledNpcPickId)
        spdlog::debug("Stored leveled NPC pick {:x}:{:x} for FormId {:x}:{:x}", message.LeveledNpcPickId.ModId, message.LeveledNpcPickId.BaseId, gameId.ModId, gameId.BaseId);
    characterComponent.FaceTints = message.FaceTints;
    characterComponent.FactionsContent = message.FactionsContent;
    characterComponent.SetDead(message.CurrentActorData.IsDead);
    characterComponent.SetPlayer(isPlayer);
    characterComponent.SetWeaponDrawn(message.CurrentActorData.IsWeaponDrawn);
    characterComponent.SetDragon(message.IsDragon);
    characterComponent.SetMount(message.IsMount);
    characterComponent.SetPlayerSummon(message.IsPlayerSummon);
    if (isTemporary)
        characterComponent.SpawnTag = message.SpawnTag;

    auto& inventoryComponent = m_world.emplace<InventoryComponent>(cEntity);
    inventoryComponent.Content = message.CurrentActorData.InitialInventory;

    auto& actorValuesComponent = m_world.emplace<ActorValuesComponent>(cEntity);
    actorValuesComponent.CurrentActorValues = message.CurrentActorData.InitialActorValues;

    spdlog::debug("FormId: {:x}:{:x} - NpcId: {:x}:{:x} assigned to {:x}", gameId.ModId, gameId.BaseId, baseId.ModId, baseId.BaseId, acMessage.pPlayer->GetConnectionId());

    auto& movementComponent = m_world.emplace<MovementComponent>(cEntity);
    movementComponent.Tick = pServer->GetTick();
    movementComponent.Position = message.Position;
    movementComponent.Rotation = {message.Rotation.x, 0.f, message.Rotation.y};

    m_world.emplace<AnimationComponent>(cEntity);

    // If this is a player character store a ref and trigger an event
    if (isPlayer)
    {
        const auto pPlayer = acMessage.pPlayer;

        pPlayer->SetCharacter(cEntity);
        pPlayer->GetQuestLogComponent().QuestContent = message.QuestContent;
        characterComponent.PlayerId = pPlayer->GetId();

        auto& dispatcher = m_world.GetDispatcher();
        dispatcher.trigger(PlayerEnterWorldEvent(pPlayer));
    }

    AssignCharacterResponse response{};
    response.Cookie = message.Cookie;
    response.Owner = true;
    // Nobody was near it: the last ones to see it decide what and where it is, not this game
    response.Restored = m_world.GetWorldMemoryService().RecallNpc(acMessage.pPlayer, cEntity);
    // How they sit there already. Not when they belong somewhere else and are put there now
    if (!message.LatestAction.EventName.empty() && message.LatestAction.State1 >> 14 & 0xF && glm::distance(glm::vec3(message.Position.x, message.Position.y, message.Position.z), m_world.get<MovementComponent>(cEntity).Position) < 150.f)
        m_world.get<AnimationComponent>(cEntity).ActionsReplayCache.AppendAll({message.LatestAction});
    PopulateAssignmentResponse(cEntity, response);

    pServer->Send(acMessage.pPlayer->GetConnectionId(), response);

    auto& dispatcher = m_world.GetDispatcher();
    dispatcher.trigger(CharacterSpawnedEvent(cEntity));
}

void CharacterService::PopulateAssignmentResponse(const entt::entity aEntity, AssignCharacterResponse& aResponse) const noexcept
{
    aResponse.ServerId = World::ToInteger(aEntity);

    if (const auto* pOwnerComponent = m_world.try_get<OwnerComponent>(aEntity))
        aResponse.OwnershipEpoch = pOwnerComponent->OwnershipEpoch;

    if (const auto* pActorValuesComponent = m_world.try_get<ActorValuesComponent>(aEntity))
        aResponse.AllActorValues = pActorValuesComponent->CurrentActorValues;

    if (const auto* pInventoryComponent = m_world.try_get<InventoryComponent>(aEntity))
        aResponse.CurrentInventory = pInventoryComponent->Content;

    if (const auto* pCharacterComponent = m_world.try_get<CharacterComponent>(aEntity))
    {
        aResponse.PlayerId = pCharacterComponent->PlayerId;
        aResponse.IsDead = pCharacterComponent->IsDead();
        aResponse.IsWeaponDrawn = pCharacterComponent->IsWeaponDrawn();
        aResponse.LeveledNpcPickId = pCharacterComponent->LeveledNpcPickId.Id;

        if (pCharacterComponent->LeveledNpcPickId)
        {
            spdlog::debug(
                "Including leveled NPC pick in assignment response for actor {:X}, pick: {:x}:{:x}, owner: {}, epoch: {}",
                aResponse.ServerId,
                aResponse.LeveledNpcPickId.ModId,
                aResponse.LeveledNpcPickId.BaseId,
                aResponse.Owner,
                aResponse.OwnershipEpoch);
        }
    }

    if (const auto* pMovementComponent = m_world.try_get<MovementComponent>(aEntity))
        aResponse.Position = pMovementComponent->Position;

    if (const auto* pCellIdComponent = m_world.try_get<CellIdComponent>(aEntity))
    {
        aResponse.CellId = pCellIdComponent->Cell;
        aResponse.WorldSpaceId = pCellIdComponent->WorldSpaceId;
    }

    if (auto* pAnimationComponent = m_world.try_get<AnimationComponent>(aEntity))
        aResponse.ActionsToReplay = pAnimationComponent->ActionsReplayCache.FormRefinedReplayChain();
}

const char* CharacterService::GetOwnershipTransferReasonName(const OwnershipTransferReason aReason) noexcept
{
    switch (aReason)
    {
    case OwnershipTransferReason::LeaderAssignment:
        return "party leader assignment";
    case OwnershipTransferReason::LeaderClaim:
        return "party leader claim";
    case OwnershipTransferReason::Crime:
        return "business with them";
    case OwnershipTransferReason::Mount:
        return "mounting";
    case OwnershipTransferReason::Relinquish:
        return "owner relinquished control";
    case OwnershipTransferReason::OwnerUnavailable:
        return "owner became unavailable";
    case OwnershipTransferReason::Follower:
        return "following them";
    case OwnershipTransferReason::Paused:
        return "owner's game stands still";
    }

    return "unknown reason";
}

bool CharacterService::CanClaimOwnership(Player* apPlayer, const entt::entity aEntity, const uint32_t aExpectedOwnershipEpoch, const OwnershipTransferReason aReason) const noexcept
{
    const uint32_t serverId = World::ToInteger(aEntity);
    const char* pReasonName = GetOwnershipTransferReasonName(aReason);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent, FormIdComponent>();
    const auto it = view.find(aEntity);
    if (it == view.end())
    {
        spdlog::debug("Rejected {} from player {:X} because actor {:X} is unavailable or temporary", pReasonName, apPlayer->GetId(), serverId);
        return false;
    }

    const auto& ownerComponent = view.get<OwnerComponent>(*it);
    const auto& characterComponent = view.get<CharacterComponent>(*it);
    const auto& cellIdComponent = view.get<CellIdComponent>(*it);
    Player* const pCurrentOwner = ownerComponent.GetOwner();
    const uint32_t currentOwnerId = pCurrentOwner ? pCurrentOwner->GetId() : 0;

    const auto reject = [&](const char* apReason)
    {
        spdlog::debug(
            "Rejected {} from player {:X} for actor {:X}: {} (requested epoch {}, current owner {:X}, current epoch {})",
            pReasonName, apPlayer->GetId(), serverId, apReason, aExpectedOwnershipEpoch, currentOwnerId, ownerComponent.OwnershipEpoch);
        return false;
    };

    if (aExpectedOwnershipEpoch == 0 || ownerComponent.OwnershipEpoch != aExpectedOwnershipEpoch)
        return reject("the ownership epoch is stale");

    if (!pCurrentOwner || pCurrentOwner == apPlayer)
        return reject("the player already owns the actor");

    if (characterComponent.IsMount() || characterComponent.IsPlayer())
        return reject("the actor cannot be claimed");

    if (apPlayer->IsPaused())
        return reject("the player's game stands still");

    if (!apPlayer->GetCellComponent().IsInRange(cellIdComponent, characterComponent.IsDragon()))
        return reject("the actor is out of range");

    // In anyone else's game a follower has a home to go to, and would leave
    const Player* const pFollowed = m_world.GetWorldMemoryService().GetFollowed(view.get<FormIdComponent>(*it).Id);
    if (pFollowed == apPlayer)
        return true;
    if (pFollowed && pFollowed->GetCellComponent().IsInRange(cellIdComponent, false))
        return reject("the actor follows another player");

    // Two players in trouble with the same guard take turns
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < ownerComponent.CrimeUntil && pCurrentOwner->GetCellComponent().IsInRange(cellIdComponent, false) && (aReason != OwnershipTransferReason::Crime || cNow - ownerComponent.CrimeSince < kCrimeTurn))
        return reject("the actor has business with its owner");
    if (aReason == OwnershipTransferReason::Crime)
        return true;

    if (IsLeftToOthers(apPlayer->GetId(), view.get<FormIdComponent>(*it).Id))
        return reject("the player's game keeps losing the actor");

    auto& partyService = m_world.GetPartyService();
    if (!partyService.IsPlayerInParty(apPlayer) || !partyService.IsPlayerLeader(apPlayer))
        return reject("the player is not the party leader");

    PartyService::Party* const pParty = partyService.GetPlayerParty(apPlayer);
    if (!pParty || std::find(pParty->Members.begin(), pParty->Members.end(), pCurrentOwner) == pParty->Members.end())
        return reject("the current owner is not in the party");

    if (aReason == OwnershipTransferReason::LeaderClaim && !characterComponent.IsDragon())
    {
        const int32_t cHere = SquaresAway(cellIdComponent, apPlayer->GetCellComponent());
        const int32_t cThere = SquaresAway(cellIdComponent, pCurrentOwner->GetCellComponent());
        if (cHere >= kOutermost && cThere >= 0 && cThere < cHere)
        {
            s_comesCloser[serverId] = apPlayer->GetId();
            return reject("the owner has them closer");
        }
    }

    return true;
}

// Once they are close to the leader too, that game gets them after all
void CharacterService::GiveCloserOnes() const noexcept
{
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    std::erase_if(s_comesCloser, [&](const auto& acEntry)
    {
        const entt::entity cEntity = static_cast<entt::entity>(acEntry.first);
        Player* const pLeader = m_world.GetPlayerManager().GetById(acEntry.second);
        const auto it = view.find(cEntity);
        if (!pLeader || it == view.end())
            return true;
        const auto& cOwner = view.get<OwnerComponent>(*it);
        const int32_t cAway = SquaresAway(view.get<CellIdComponent>(*it), pLeader->GetCellComponent());
        if (!cOwner.GetOwner() || cOwner.GetOwner() == pLeader || cAway < 0 || cAway > kOutermost) // out of sight: that game asks again
            return true;
        if (cAway >= kOutermost)
            return false;
        if (CanClaimOwnership(pLeader, cEntity, cOwner.OwnershipEpoch, OwnershipTransferReason::LeaderClaim))
            TransferOwnership(pLeader, cEntity, OwnershipTransferReason::LeaderClaim);
        return true;
    });
}

bool CharacterService::TransferOwnership(Player* apPlayer, const entt::entity aEntity, const OwnershipTransferReason aReason, const bool aResetInvalidOwners) const noexcept
{
    const char* pReasonName = GetOwnershipTransferReasonName(aReason);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(aEntity);
    if (!apPlayer || it == view.end())
    {
        spdlog::warn("Cannot transfer ownership of actor {:X} for {} because the target is invalid", World::ToInteger(aEntity), pReasonName);
        return false;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);
    Player* const pOldOwner = ownerComponent.GetOwner();
    if (pOldOwner == apPlayer)
        return true;

    const uint32_t oldOwnerId = pOldOwner ? pOldOwner->GetId() : 0;
    const uint32_t oldEpoch = ownerComponent.OwnershipEpoch;
    uint32_t newEpoch = oldEpoch + 1;
    if (newEpoch == 0)
        newEpoch = 1;

    NotifyOwnershipTransfer notify{};
    notify.ServerId = World::ToInteger(aEntity);
    notify.OwnerPlayerId = apPlayer->GetId();
    notify.OwnershipEpoch = newEpoch;
    notify.CurrentActorData = BuildActorData(aEntity);
    notify.LeveledNpcPickId = view.get<CharacterComponent>(*it).LeveledNpcPickId.Id;
    if (const auto* pMovement = m_world.try_get<MovementComponent>(aEntity))
        notify.Position = pMovement->Position;
    if (const auto* pCell = m_world.try_get<CellIdComponent>(aEntity))
    {
        notify.CellId = pCell->Cell;
        notify.WorldSpaceId = pCell->WorldSpaceId;
    }

    ownerComponent.SetOwner(apPlayer);
    ownerComponent.OwnershipEpoch = newEpoch;
    ownerComponent.Since = std::chrono::steady_clock::now();
    ownerComponent.CrimeSince = ownerComponent.CrimeUntil = {};
    if (aResetInvalidOwners)
        ownerComponent.InvalidOwners.clear();

    if (!GameServer::Get()->SendToPlayersInRange(notify, aEntity, pOldOwner))
        spdlog::error("Failed to broadcast ownership transfer for actor {:X}", notify.ServerId);

    // The former owner may already be out of range, so notify it directly as well.
    if (pOldOwner)
        pOldOwner->Send(notify);

    spdlog::debug(
        "Transferred ownership of actor {:X} from player {:X} to player {:X} for {} (epoch {} to {})",
        notify.ServerId, oldOwnerId, notify.OwnerPlayerId, pReasonName, oldEpoch, newEpoch);

    return true;
}

void CharacterService::CorrectOwner(Player* apPlayer, const entt::entity aEntity) const noexcept
{
    auto* pOwner = m_world.try_get<OwnerComponent>(aEntity);
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    if (!pOwner || !pCharacter || pOwner->GetOwner() != apPlayer)
        return;
    if (++pOwner->OwnershipEpoch == 0)
        pOwner->OwnershipEpoch = 1;
    NotifyOwnershipTransfer notify{};
    notify.ServerId = World::ToInteger(aEntity);
    notify.OwnerPlayerId = apPlayer->GetId();
    notify.OwnershipEpoch = pOwner->OwnershipEpoch;
    notify.CurrentActorData = BuildActorData(aEntity);
    notify.LeveledNpcPickId = pCharacter->LeveledNpcPickId.Id;
    if (const auto* pMovement = m_world.try_get<MovementComponent>(aEntity))
        notify.Position = pMovement->Position;
    if (const auto* pCell = m_world.try_get<CellIdComponent>(aEntity))
    {
        notify.CellId = pCell->Cell;
        notify.WorldSpaceId = pCell->WorldSpaceId;
    }
    if (!GameServer::Get()->SendToPlayersInRange(notify, aEntity, apPlayer))
        spdlog::error("Failed to broadcast the correction of actor {:X}", notify.ServerId);
    apPlayer->Send(notify);
}

void CharacterService::ForgetPose(const entt::entity aEntity) const noexcept
{
    if (auto* pAnimation = m_world.try_get<AnimationComponent>(aEntity))
        pAnimation->ActionsReplayCache.ForgetPose();
}

// The way somebody sits or lies, for a game that shows them standing there
bool CharacterService::PlayPose(Player* apPlayer, const entt::entity aEntity) const noexcept
{
    auto* pAnimation = m_world.try_get<AnimationComponent>(aEntity);
    if (!pAnimation || !pAnimation->ActionsReplayCache.HasPose())
        return false;
    NotifyActionEvents notify;
    auto& actions = notify.Actions[World::ToInteger(aEntity)];
    for (auto action : pAnimation->ActionsReplayCache.FormRefinedReplayChain().Actions)
    {
        action.Tick = 0; // right away
        actions.push_back(std::move(action));
    }
    apPlayer->Send(notify);
    return true;
}

void CharacterService::SendOnceMore(Player* apPlayer, const entt::entity aEntity) const noexcept
{
    SendAgain(m_world, apPlayer, aEntity);
}

bool CharacterService::Wake(Player* apPlayer, const entt::entity aEntity) const noexcept
{
    return TransferOwnership(apPlayer, aEntity, OwnershipTransferReason::OwnerUnavailable);
}

void CharacterService::PassOn(const entt::entity aEntity) const noexcept
{
    TransferToNextOwner(aEntity, OwnershipTransferReason::OwnerUnavailable);
}

// Their player's game has them in another place than the game that runs them: through a door with their player. From here on they are there.
// Whoever was told to wait stays where they are in that game too, and isn't asked for.
bool CharacterService::ComesAlong(Player* apPlayer, const entt::entity aEntity, const AssignCharacterRequest& acMessage) const noexcept
{
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    auto* pCell = m_world.try_get<CellIdComponent>(aEntity);
    auto* pMovement = m_world.try_get<MovementComponent>(aEntity);
    if (!pForm || !pCharacter || !pCell || !pMovement || pCharacter->IsPlayer() || pCharacter->IsMount() || pCharacter->IsDead() || apPlayer->IsPaused())
        return false;
    if (!acMessage.CellId || m_world.GetWorldMemoryService().GetFollowed(pForm->Id) != apPlayer)
        return false;
    if (acMessage.WorldSpaceId ? pCell->WorldSpaceId == acMessage.WorldSpaceId : !pCell->WorldSpaceId && pCell->Cell == acMessage.CellId)
        return false;
    CellIdComponent there = *pCell;
    there.Cell = acMessage.CellId;
    there.WorldSpaceId = acMessage.WorldSpaceId;
    there.CenterCoords = GridCellCoords::CalculateGridCellCoords(acMessage.Position);
    if (!there.IsInRange(apPlayer->GetCellComponent(), false))
        return false;
    spdlog::info("{:X} comes along with {} to {:X} at {:.0f} {:.0f} {:.0f}", pForm->Id.BaseId, apPlayer->GetUsername().c_str(), acMessage.CellId.BaseId, acMessage.Position.x, acMessage.Position.y, acMessage.Position.z);
    *pCell = there;
    pMovement->Position = acMessage.Position;
    return true;
}

void CharacterService::BringAlong(Player* apPlayer, const entt::entity aEntity) const noexcept
{
    if (!TransferOwnership(apPlayer, aEntity, OwnershipTransferReason::Follower))
        return;
    const auto& cCell = m_world.get<CellIdComponent>(aEntity);
    NotifyActorTeleport teleport{};
    teleport.FormId = m_world.get<FormIdComponent>(aEntity).Id;
    teleport.WorldSpaceId = cCell.WorldSpaceId;
    teleport.CellId = cCell.Cell;
    teleport.Position = m_world.get<MovementComponent>(aEntity).Position;
    NotifyRemoveCharacter remove{};
    remove.ServerId = World::ToInteger(aEntity);
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer == apPlayer || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
            continue;
        pPlayer->Send(teleport);
        if (cCell.IsInRange(pPlayer->GetCellComponent(), false))
            SendOnceMore(pPlayer, aEntity);
        else
            pPlayer->Send(remove);
    }
}

void CharacterService::GiveFollower(Player* apPlayer, const entt::entity aEntity) const noexcept
{
    const auto* pOwner = m_world.try_get<OwnerComponent>(aEntity);
    if (pOwner && CanClaimOwnership(apPlayer, aEntity, pOwner->OwnershipEpoch, OwnershipTransferReason::Follower))
        TransferOwnership(apPlayer, aEntity, OwnershipTransferReason::Follower);
}

void CharacterService::TransferToNextOwner(const entt::entity aEntity, const OwnershipTransferReason aReason) const noexcept
{
    const char* pReasonName = GetOwnershipTransferReasonName(aReason);
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    const auto it = view.find(aEntity);
    if (it == view.end())
    {
        spdlog::warn("Cannot select a new owner for actor {:X} after {} because the actor is missing", World::ToInteger(aEntity), pReasonName);
        return;
    }

    auto& ownerComponent = view.get<OwnerComponent>(*it);
    const auto& characterComponent = view.get<CharacterComponent>(*it);
    const auto& cellIdComponent = view.get<CellIdComponent>(*it);

    // A training partner goes with the player who called them
    if (characterComponent.SpawnTag.ModId == NotifySpawnEnemies::kPartnerTag)
    {
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(aEntity)));
        return;
    }

    // A game that stands still, or one that keeps losing them, only when there's no other, but better than nobody: then they'd be gone
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    for (const int cTurn : {0, 1, 2})
    {
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            const int cIsLater = pForm && IsLeftToOthers(pPlayer->GetId(), pForm->Id) ? 2 : pPlayer->IsPaused() ? 1 : 0;
            if (pPlayer == ownerComponent.GetOwner() || cIsLater != cTurn || HasTakenAway(pPlayer, aEntity))
                continue;

            if (std::find(ownerComponent.InvalidOwners.begin(), ownerComponent.InvalidOwners.end(), pPlayer) != ownerComponent.InvalidOwners.end())
                continue;

            if (!pPlayer->GetCellComponent().IsInRange(cellIdComponent, characterComponent.IsDragon()))
                continue;

            // Retain every owner that declined this handoff chain so the actor cannot bounce between unloaded clients.
            if (TransferOwnership(pPlayer, aEntity, aReason, false))
                return;
        }
    }

    // A soldier whose player has gone into a house waits for them, see BattleSleepers.inl
    if (m_world.ctx().at<BattleService>().StaysHere(aEntity))
    {
        ownerComponent.SetOwner(nullptr);
        ownerComponent.InvalidOwners.clear();
        return;
    }

    spdlog::debug("Removing actor {:X} after {} because no eligible owner remains", World::ToInteger(aEntity), pReasonName);
    m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(aEntity)));
}

// Whoever comes by later has to see them up there too, and a rider who goes on in another player's game takes the horse along
void CharacterService::KeepRiders() const noexcept
{
    static uint32_t s_look = 0;
    if (++s_look % 2) // every two seconds
        return;
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent>();
    for (const auto entity : view)
    {
        auto& rider = view.get<CharacterComponent>(entity);
        if (!rider.RidesOn)
            continue;
        const auto mountIt = view.find(static_cast<entt::entity>(*rider.RidesOn));
        Player* pOwner = view.get<OwnerComponent>(entity).GetOwner();
        if (mountIt == view.end() || rider.IsDead() || view.get<CharacterComponent>(*mountIt).IsDead())
        {
            rider.RidesOn.reset(); // every game sees that by itself
            continue;
        }
        if (!pOwner)
            continue;
        if (view.get<OwnerComponent>(*mountIt).GetOwner() != pOwner)
            TransferOwnership(pOwner, *mountIt, OwnershipTransferReason::Mount);

        NotifyMount notify;
        notify.Kind = MountRequest::kRides;
        notify.RiderId = World::ToInteger(entity);
        notify.MountId = *rider.RidesOn;
        if (!GameServer::Get()->SendToPlayersInRange(notify, entity, pOwner))
            spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
    }
}
// Whoever this player's game runs and can do without it goes on in the game of the closest other player. Nobody is taken away:
// with no one close they stay where they are, and a game that hasn't got them gives them back (then not again for a while).
void CharacterService::HandOverIdle(Player* apFrom) const noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    const auto view = m_world.view<OwnerComponent, CharacterComponent, CellIdComponent, MovementComponent>();
    size_t count = 0;
    for (const uint32_t cServerId : apFrom->GetIdle())
    {
        const auto it = view.find(static_cast<entt::entity>(cServerId));
        if (it == view.end())
            continue;
        const auto& owner = view.get<OwnerComponent>(*it);
        const auto& character = view.get<CharacterComponent>(*it);
        const auto& cell = view.get<CellIdComponent>(*it);
        if (owner.GetOwner() != apFrom || cNow < owner.FollowAfter || character.IsPlayer() || character.IsPlayerSummon() || character.IsMount() || character.IsDead())
            continue;
        // They have to be able to come back
        if (!apFrom->GetCellComponent().IsInRange(cell, character.IsDragon()))
            continue;

        const auto* pForm = m_world.try_get<FormIdComponent>(*it);
        const Player* pFollowed = pForm ? m_world.GetWorldMemoryService().GetFollowed(pForm->Id) : nullptr;
        if (pFollowed && pFollowed != apFrom && !pFollowed->GetCellComponent().IsInRange(cell, false))
            pFollowed = nullptr;

        Player* pBest = nullptr;
        float best = kLoadedAround;
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer == apFrom || pPlayer->IsPaused() || (pFollowed && pPlayer != pFollowed) || !pPlayer->GetCellComponent().IsInRange(cell, character.IsDragon()) || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
                continue;
            const auto cBody = pPlayer->GetCharacter();
            const auto* pMovement = cBody ? m_world.try_get<MovementComponent>(*cBody) : nullptr;
            const float cDistance = pMovement ? glm::distance(pMovement->Position, view.get<MovementComponent>(*it).Position) : best;
            if (cDistance < best)
            {
                best = cDistance;
                pBest = pPlayer;
            }
        }
        if (pBest && TransferOwnership(pBest, *it, OwnershipTransferReason::Paused))
            ++count;
    }
    if (count)
        spdlog::info("The game of player {:X} stands still, {} of {} go on in somebody else's", apFrom->GetId(), count, apFrom->GetIdle().size());
}
ActorData CharacterService::BuildActorData(const entt::entity acEntity) const noexcept
{
    ActorData actorData{};

    const auto* pActorValuesComponent = m_world.try_get<ActorValuesComponent>(acEntity);
    if (pActorValuesComponent)
    {
        actorData.InitialActorValues = pActorValuesComponent->CurrentActorValues;
    }

    const auto* pInventoryComponent = m_world.try_get<InventoryComponent>(acEntity);
    if (pInventoryComponent)
    {
        actorData.InitialInventory = pInventoryComponent->Content;
    }

    actorData.IsDead = false;
    const auto* pCharacterComponent = m_world.try_get<CharacterComponent>(acEntity);
    if (pCharacterComponent)
    {
        actorData.IsDead = pCharacterComponent->IsDead();
        actorData.IsWeaponDrawn = pCharacterComponent->IsWeaponDrawn();
    }

    return actorData;
}

void CharacterService::ProcessFactionsChanges() const noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenSnapshots = 2000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenSnapshots)
        return;

    lastSendTimePoint = now;

    const auto characterView = m_world.view<CellIdComponent, CharacterComponent, OwnerComponent>();

    TiltedPhoques::Map<Player*, NotifyFactionsChanges> messages;

    for (auto entity : characterView)
    {
        auto& characterComponent = characterView.get<CharacterComponent>(entity);
        auto& cellIdComponent = characterView.get<CellIdComponent>(entity);
        auto& ownerComponent = characterView.get<OwnerComponent>(entity);

        // If we have nothing new to send skip this
        if (!characterComponent.IsDirtyFactions())
            continue;

        for (auto pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer == ownerComponent.GetOwner())
                continue;

            if (!cellIdComponent.IsInRange(pPlayer->GetCellComponent(), characterComponent.IsDragon()))
                continue;

            auto& message = messages[pPlayer];
            auto& change = message.Changes[World::ToInteger(entity)];

            change = characterComponent.FactionsContent;
        }

        characterComponent.SetDirtyFactions(false);
    }

    for (auto [pPlayer, message] : messages)
    {
        if (!message.Changes.empty())
            pPlayer->Send(message);
    }
}
