#include <Services/ObjectService.h>

#include <GameServer.h>
#include <World.h>
#include <Components.h>
#include <Services/WorldMemoryService.h>

#include <Events/PlayerLeaveCellEvent.h>

#include <Messages/ActivateRequest.h>
#include <Messages/NotifyActivate.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/NotifyLockChange.h>
#include <Messages/AssignObjectsRequest.h>
#include <Messages/AssignObjectsResponse.h>
#include <Messages/ScriptAnimationRequest.h>
#include <Messages/RequestModEffect.h>
#include <Messages/NotifyModEffect.h>
#include <Messages/NotifyScriptAnimation.h>

ObjectService::ObjectService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_leaveCellConnection = aDispatcher.sink<PlayerLeaveCellEvent>().connect<&ObjectService::OnPlayerLeaveCellEvent>(this);
    m_assignObjectConnection = aDispatcher.sink<PacketEvent<AssignObjectsRequest>>().connect<&ObjectService::OnAssignObjectsRequest>(this);
    m_activateConnection = aDispatcher.sink<PacketEvent<ActivateRequest>>().connect<&ObjectService::OnActivate>(this);
    m_lockChangeConnection = aDispatcher.sink<PacketEvent<LockChangeRequest>>().connect<&ObjectService::OnLockChange>(this);
    m_modEffectConnection = aDispatcher.sink<PacketEvent<RequestModEffect>>().connect<&ObjectService::OnModEffect>(this);
    m_scriptAnimationConnection = aDispatcher.sink<PacketEvent<ScriptAnimationRequest>>().connect<&ObjectService::OnScriptAnimationRequest>(this);
}

// TODO(cosideci): the cell handling of objects need to be revamped.
// We already store the location and worldspace of the mod through CellIdComponent.
// Clients need a message saying the entity was destroyed.
void ObjectService::OnPlayerLeaveCellEvent(const PlayerLeaveCellEvent& acEvent) noexcept
{
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer->GetCellComponent().Cell == acEvent.OldCell)
            return;
    }

    auto objectView = m_world.view<ObjectComponent, CellIdComponent>();
    Vector<entt::entity> toDestroy;

    for (auto entity : objectView)
    {
        const auto& cellIdComponent = objectView.get<CellIdComponent>(entity);

        if (cellIdComponent.Cell != acEvent.OldCell)
            continue;

        toDestroy.push_back(entity);
    }

    for (auto& entity : toDestroy)
    {
        m_world.GetWorldMemoryService().KeepObject(entity);
        m_world.destroy(entity);
    }
}

// NOTE: this whole system kinda relies on all objects in a cell being static.
// This is fine for containers and doors, but if this system is expanded, think of temporaries.
void ObjectService::OnAssignObjectsRequest(const PacketEvent<AssignObjectsRequest>& acMessage) noexcept
{
    auto view = m_world.view<FormIdComponent, ObjectComponent, InventoryComponent>();

    AssignObjectsResponse response;

    for (const ObjectData& object : acMessage.Packet.Objects)
    {
        const auto iter = std::find_if(
            std::begin(view), std::end(view),
            [view, id = object.Id](auto entity)
            {
                const auto& formIdComponent = view.get<FormIdComponent>(entity);
                return formIdComponent.Id == id;
            });

        const bool cRefill = m_world.GetWorldMemoryService().NeedsRefill(acMessage.pPlayer, object.Id, object.Refill);
        if (iter == std::end(view) && cRefill)
        {
            ObjectData objectData{};
            objectData.Id = object.Id;
            objectData.Refill = true;
            response.Objects.push_back(objectData);
            continue;
        }

        if (iter != std::end(view))
        {
            ObjectData objectData;
            objectData.ServerId = World::ToInteger(*iter);
            // Filled again by the only game that is here
            if (object.Refill && view.get<ObjectComponent>(*iter).pLastSender == acMessage.pPlayer)
            {
                view.get<ObjectComponent>(*iter).CurrentLockData = object.CurrentLockData;
                view.get<InventoryComponent>(*iter).Content = object.CurrentInventory;
                m_world.GetWorldMemoryService().DropOwnBeacons(view.get<InventoryComponent>(*iter).Content);
            }

            auto& formIdComponent = view.get<FormIdComponent>(*iter);
            objectData.Id = formIdComponent.Id;

            auto& objectComponent = view.get<ObjectComponent>(*iter);
            objectData.CurrentLockData = objectComponent.CurrentLockData;

            auto& inventoryComponent = view.get<InventoryComponent>(*iter);
            objectData.CurrentInventory = inventoryComponent.Content;

            objectData.IsSenderFirst = false;

            response.Objects.push_back(objectData);
        }
        else
        {
            const auto cEntity = m_world.create();

            m_world.emplace<FormIdComponent>(cEntity, object.Id);

            auto& objectComponent = m_world.emplace<ObjectComponent>(cEntity, acMessage.pPlayer);
            objectComponent.CurrentLockData = object.CurrentLockData;

            m_world.emplace<CellIdComponent>(cEntity, object.CellId, object.WorldSpaceId, object.CurrentCoords);
            auto& inventoryComp = m_world.emplace<InventoryComponent>(cEntity);
            inventoryComp.Content = object.CurrentInventory;
            m_world.GetWorldMemoryService().DropOwnBeacons(inventoryComp.Content);

            ObjectData objectData;
            objectData.Id = object.Id;
            objectData.ServerId = World::ToInteger(cEntity);
            // Everyone had left it: the server may remember what the last ones did here
            objectData.IsSenderFirst = !m_world.GetWorldMemoryService().RecallObject(acMessage.pPlayer, object.Id, objectComponent.CurrentLockData, inventoryComp.Content);
            if (!objectData.IsSenderFirst)
            {
                objectData.CurrentLockData = objectComponent.CurrentLockData;
                objectData.CurrentInventory = inventoryComp.Content;
            }

            response.Objects.push_back(objectData);
        }
    }

    if (!response.Objects.empty())
        acMessage.pPlayer->Send(response);
}

void ObjectService::OnActivate(const PacketEvent<ActivateRequest>& acMessage) const noexcept
{
    NotifyActivate notifyActivate;
    notifyActivate.Id = acMessage.Packet.Id;
    notifyActivate.ActivatorId = acMessage.Packet.ActivatorId;
    notifyActivate.PreActivationOpenState = acMessage.Packet.PreActivationOpenState;

    for (auto pPlayer : m_world.GetPlayerManager())
    {
        // Outdoors cells are only 58 metres wide: two players at the same door can be in different ones
        const auto& cSender = acMessage.pPlayer->GetCellComponent();
        const bool cNearby = !cSender.IsInInteriorCell() && pPlayer->GetCellComponent().IsInRange(cSender, false);
        if (pPlayer != acMessage.pPlayer && (cNearby || pPlayer->GetCellComponent().Cell == acMessage.Packet.CellId))
        {
            pPlayer->Send(notifyActivate);
        }
    }
}

void ObjectService::OnLockChange(const PacketEvent<LockChangeRequest>& acMessage) const noexcept
{
    NotifyLockChange notifyLockChange;
    notifyLockChange.Id = acMessage.Packet.Id;
    notifyLockChange.IsLocked = acMessage.Packet.IsLocked;
    notifyLockChange.LockLevel = acMessage.Packet.LockLevel;

    auto objectView = m_world.view<FormIdComponent, ObjectComponent>();

    const auto iter = std::find_if(
        std::begin(objectView), std::end(objectView),
        [objectView, id = acMessage.Packet.Id](auto entity)
        {
            const auto& formIdComponent = objectView.get<FormIdComponent>(entity);
            return formIdComponent.Id == id;
        });

    if (iter != std::end(objectView))
    {
        auto& objectComponent = objectView.get<ObjectComponent>(*iter);
        objectComponent.CurrentLockData.IsLocked = acMessage.Packet.IsLocked;
        objectComponent.CurrentLockData.LockLevel = acMessage.Packet.LockLevel;
    }

    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer == acMessage.pPlayer)
            continue;

        const auto& cSender = acMessage.pPlayer->GetCellComponent();
        const bool cNearby = !cSender.IsInInteriorCell() && pPlayer->GetCellComponent().IsInRange(cSender, false);
        if (cNearby || pPlayer->GetCellComponent().Cell == acMessage.Packet.CellId)
            pPlayer->Send(notifyLockChange);
    }
}

void ObjectService::OnModEffect(const PacketEvent<RequestModEffect>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    const auto cEntity = static_cast<entt::entity>(packet.ActorId);
    if (packet.What >= RequestModEffect::kKindMax || packet.Event.size() > 128 || !m_world.valid(cEntity))
        return;
    const auto* pOwner = m_world.try_get<OwnerComponent>(cEntity);
    if (!pOwner || pOwner->GetOwner() != acMessage.pPlayer)
        return;

    NotifyModEffect notify{};
    notify.ActorId = packet.ActorId;
    notify.What = packet.What;
    notify.Form = packet.Form;
    notify.Event = packet.Event;
    notify.Time = packet.Time;
    GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.pPlayer);
}

void ObjectService::OnScriptAnimationRequest(const PacketEvent<ScriptAnimationRequest>& acMessage) noexcept
{
    auto& packet = acMessage.Packet;

    NotifyScriptAnimation message{};
    message.FormID = packet.FormID;
    message.Animation = packet.Animation;
    message.EventName = packet.EventName;

    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        pPlayer->Send(message);
    }
}
