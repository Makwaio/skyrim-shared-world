#include <Components.h>
#include <Messages/RequestActorValueChanges.h>
#include <Messages/RequestActorMaxValueChanges.h>
#include <Messages/RequestHealthChangeBroadcast.h>
#include <Messages/RequestDeathStateChange.h>
#include <Services/ActorValueService.h>
#include <Services/GoreService.h>
#include <World.h>
#include <Services/BattleService.h>
#include <GameServer.h>
#include <Messages/NotifyActorValueChanges.h>
#include <Messages/NotifyActorMaxValueChanges.h>
#include <Messages/NotifyHealthChangeBroadcast.h>
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/NotifySpawnEnemies.h>

namespace
{
// Whoever runs them may be too far away to see them, and still has to hear of it
template <class T> void AlsoTellOwner(World& aWorld, const entt::entity aEntity, const T& acMessage, const Player* apSender) noexcept
{
    const auto* pOwner = aWorld.try_get<OwnerComponent>(aEntity);
    const auto* pCell = aWorld.try_get<CellIdComponent>(aEntity);
    Player* const pPlayer = pOwner ? pOwner->GetOwner() : nullptr;
    if (pPlayer && pCell && pPlayer != apSender && !pCell->IsInRange(pPlayer->GetCellComponent(), false))
        pPlayer->Send(acMessage);
}
} // namespace

ActorValueService::ActorValueService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateHealthConnection = aDispatcher.sink<PacketEvent<RequestActorValueChanges>>().connect<&ActorValueService::OnActorValueChanges>(this);
    m_updateMaxValueConnection = aDispatcher.sink<PacketEvent<RequestActorMaxValueChanges>>().connect<&ActorValueService::OnActorMaxValueChanges>(this);
    m_updateDeltaHealthConnection = aDispatcher.sink<PacketEvent<RequestHealthChangeBroadcast>>().connect<&ActorValueService::OnHealthChangeBroadcast>(this);
    m_deathStateConnection = aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&ActorValueService::OnDeathStateChange>(this);
}

void ActorValueService::OnActorValueChanges(const PacketEvent<RequestActorValueChanges>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    auto actorValuesView = m_world.view<ActorValuesComponent, OwnerComponent>();

    auto it = actorValuesView.find(static_cast<entt::entity>(message.Id));

    if (it == actorValuesView.end() || !actorValuesView.get<OwnerComponent>(*it).IsCurrentOwner(acMessage.pPlayer, message.OwnershipEpoch))
        return;

    auto& actorValuesComponent = actorValuesView.get<ActorValuesComponent>(*it);
    for (auto& [id, value] : message.Values)
    {
        actorValuesComponent.CurrentActorValues.ActorValuesList[id] = value;
    }

    NotifyActorValueChanges notify;
    notify.OwnershipEpoch = message.OwnershipEpoch;
    notify.Id = acMessage.Packet.Id;
    notify.Values = acMessage.Packet.Values;

    const entt::entity cEntity = static_cast<entt::entity>(message.Id);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void ActorValueService::OnActorMaxValueChanges(const PacketEvent<RequestActorMaxValueChanges>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    auto actorValuesView = m_world.view<ActorValuesComponent, OwnerComponent>();

    auto it = actorValuesView.find(static_cast<entt::entity>(message.Id));

    if (it == actorValuesView.end() || !actorValuesView.get<OwnerComponent>(*it).IsCurrentOwner(acMessage.pPlayer, message.OwnershipEpoch))
        return;

    auto& actorValuesComponent = actorValuesView.get<ActorValuesComponent>(*it);
    for (auto& [id, value] : message.Values)
    {
        actorValuesComponent.CurrentActorValues.ActorMaxValuesList[id] = value;
    }

    NotifyActorMaxValueChanges notify;
    notify.OwnershipEpoch = message.OwnershipEpoch;
    notify.Id = message.Id;
    notify.Values = message.Values;

    const entt::entity cEntity = static_cast<entt::entity>(message.Id);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void ActorValueService::OnHealthChangeBroadcast(const PacketEvent<RequestHealthChangeBroadcast>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    // TODO(cosideci): should server side health not be updated?
    auto actorValuesView = m_world.view<ActorValuesComponent, OwnerComponent>();

    auto it = actorValuesView.find(static_cast<entt::entity>(message.Id));

    if (it != actorValuesView.end())
    {
        auto& actorValuesComponent = actorValuesView.get<ActorValuesComponent>(*it);
        auto currentHealth = actorValuesComponent.CurrentActorValues.ActorValuesList[24];
        // A hit is negative. It was subtracted here, so whoever came later got someone healthier than before the hit
        actorValuesComponent.CurrentActorValues.ActorValuesList[24] = currentHealth > 0.f ? std::max(currentHealth + message.DeltaHealth, 1.f) : currentHealth; // Dying is told by the owner
    }

    if (message.DeltaHealth < 0.f) // the Dragonborn hears of it when it's one of his
        m_world.ctx().at<BattleService>().Hurt(static_cast<entt::entity>(message.Id));

    NotifyHealthChangeBroadcast notify;
    notify.Id = message.Id;
    notify.DeltaHealth = message.DeltaHealth;

    const entt::entity cEntity = static_cast<entt::entity>(message.Id);
    if (m_world.valid(cEntity))
        AlsoTellOwner(m_world, cEntity, notify, acMessage.pPlayer);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}

void ActorValueService::OnDeathStateChange(const PacketEvent<RequestDeathStateChange>& acMessage) const noexcept
{
    auto& message = acMessage.Packet;

    auto characterView = m_world.view<CharacterComponent, OwnerComponent>();

    const auto it = characterView.find(static_cast<entt::entity>(message.Id));

    if (it == characterView.end())
        return;

    const auto& ownerComponent = characterView.get<OwnerComponent>(*it);
    auto& characterComponent = characterView.get<CharacterComponent>(*it);
    // Whoever kills a soldier of a battle is believed: the game that runs them may only find out much later. And nobody of them gets up
    const bool cIsSoldier = characterComponent.SpawnTag.ModId == NotifySpawnEnemies::kBattleTag;
    if (!ownerComponent.IsCurrentOwner(acMessage.pPlayer, message.OwnershipEpoch) && !(cIsSoldier && message.IsDead && !characterComponent.IsDead()))
        return;
    if (cIsSoldier && !message.IsDead)
        return;
    // Up again. The next game to load it would otherwise get the health of the body, and have it fall over once more.
    if (!message.IsDead && characterComponent.IsDead())
    {
        constexpr uint32_t kHealth = 24;
        if (auto* pValues = m_world.try_get<ActorValuesComponent>(*it))
        {
            auto& values = pValues->CurrentActorValues;
            const auto max = values.ActorMaxValuesList.find(kHealth);
            if (max != values.ActorMaxValuesList.end() && max->second > 0.f && values.ActorValuesList[kHealth] <= 0.f)
                values.ActorValuesList[kHealth] = max->second;
        }
    }
    characterComponent.SetDead(message.IsDead);
    m_world.ctx().at<GoreService>().OnDeath(*it, message.IsDead);
    spdlog::debug("Updating death state {:x}:{}", message.Id, message.IsDead);

    NotifyDeathStateChange notify;
    notify.OwnershipEpoch = ownerComponent.OwnershipEpoch;
    notify.Id = message.Id;
    notify.IsDead = message.IsDead;

    const entt::entity cEntity = static_cast<entt::entity>(message.Id);
    AlsoTellOwner(m_world, cEntity, notify, acMessage.pPlayer);
    if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity, acMessage.pPlayer))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
}
