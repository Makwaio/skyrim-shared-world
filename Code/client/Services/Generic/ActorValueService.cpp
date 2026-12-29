#include <TiltedOnlinePCH.h>

#include <Services/ActorValueService.h>
#include <World.h>
#include <Forms/ActorValueInfo.h>
#include <Services/BattleService.h>
#include <Services/PapyrusService.h>
#include <Games/References.h>
#include <Components.h>
#include <Systems/OwnershipSystem.h>
#include <Services/SharedCharacter.h>
#include <Games/Skyrim/SharedDeath.h>
#include <Forms/TESNPC.h>

#include <Events/UpdateEvent.h>
#include <Events/ActorRemovedEvent.h>
#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/HealthChangeEvent.h>

#include <Messages/NotifyActorValueChanges.h>
#include <Messages/RequestActorValueChanges.h>
#include <Messages/NotifyActorMaxValueChanges.h>
#include <Messages/RequestActorMaxValueChanges.h>
#include <Messages/NotifyHealthChangeBroadcast.h>
#include <Messages/RequestHealthChangeBroadcast.h>
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/RequestDeathStateChange.h>

#include <misc/ActorValueOwner.h>

ActorValueService::ActorValueService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
    , m_transport(aTransport)
{
    m_world.on_construct<LocalComponent>().connect<&ActorValueService::OnLocalComponentAdded>(this);
    m_dispatcher.sink<DisconnectedEvent>().connect<&ActorValueService::OnDisconnected>(this);
    m_dispatcher.sink<ActorRemovedEvent>().connect<&ActorValueService::OnActorRemoved>(this);
    m_dispatcher.sink<UpdateEvent>().connect<&ActorValueService::OnUpdate>(this);
    m_dispatcher.sink<NotifyActorValueChanges>().connect<&ActorValueService::OnActorValueChanges>(this);
    m_dispatcher.sink<NotifyActorMaxValueChanges>().connect<&ActorValueService::OnActorMaxValueChanges>(this);
    m_dispatcher.sink<HealthChangeEvent>().connect<&ActorValueService::OnHealthChange>(this);
    m_dispatcher.sink<NotifyHealthChangeBroadcast>().connect<&ActorValueService::OnHealthChangeBroadcast>(this);
    m_dispatcher.sink<NotifyDeathStateChange>().connect<&ActorValueService::OnDeathStateChange>(this);
}

namespace
{
// Health of others goes by the hits both games see. A hit that did nothing to its owner (just back up, a moment of not being
// hurt) or that got lost left it wrong until they were hurt again. The owner's own number wins once no hit is on its way.
struct OwnersHealth
{
    float Value{};
    bool IsKnown{};
    float PutTo{}; // what it was put right to the last time
    std::chrono::steady_clock::time_point LastHit{};
};
TiltedPhoques::Map<uint32_t, OwnersHealth> s_ownersHealth; // By server id
constexpr auto cQuietAfterHit = 3s;

void RememberHit(const uint32_t aServerId, const float aDelta) noexcept
{
    if (aDelta <= -1.f)
    {
        auto& health = s_ownersHealth[aServerId];
        health.LastHit = std::chrono::steady_clock::now();
        health.PutTo = 0.f;
    }
}

void MatchOwnersHealth() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    std::vector<uint32_t> gone;

    for (auto& [cId, _] : s_ownersHealth)
    {
        auto& health = s_ownersHealth[cId];
        if (cNow - health.LastHit < cQuietAfterHit)
            continue;

        Actor* pActor = Utils::GetByServerId<Actor>(cId);
        // Ours now, or not here anymore: the next owner tells again
        if (!pActor || !pActor->GetExtension()->IsRemote())
        {
            gone.push_back(cId);
            continue;
        }

        if (!health.IsKnown || health.Value <= 0.f || pActor->IsDead())
            continue;

        const float cHere = pActor->GetActorValue(ActorValueInfo::kHealth);
        if (std::abs(cHere - health.Value) <= 1.f)
        {
            health.PutTo = 0.f;
            continue;
        }

        if (std::abs(cHere - health.Value) > 20.f)
            spdlog::info("Health of {:X} is {:.0f} in its owner's game and {:.0f} here, putting it right", pActor->formID, health.Value, cHere);
        // Healing goes up to the most they can have here and no further. When it did nothing the last time, that most is lower than in
        // their owner's game (an effect this game hasn't got, or one that was never taken back), so that's what has to go up.
        const bool cIsFull = health.PutTo > 0.f && cHere < health.PutTo - 1.f && cHere < health.Value;
        if (cIsFull)
            spdlog::info("Health of {:X} doesn't get past {:.0f} here, more room for it", pActor->formID, cHere);
        pActor->ForceActorValue(cIsFull ? ActorValueOwner::ForceMode::TEMPORARY : ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, health.Value);
        health.PutTo = health.Value;
    }

    for (const uint32_t cId : gone)
        s_ownersHealth.erase(cId);
}
} // namespace

void ActorValueService::CreateActorValuesComponent(const entt::entity aEntity, Actor* apActor) noexcept
{
    auto& actorValuesComponent = m_world.emplace_or_replace<ActorValuesComponent>(aEntity);

    for (int i = 0; i < ActorValueInfo::kActorValueCount; i++)
    {
        float value = apActor->GetActorValue(i);
        actorValuesComponent.CurrentActorValues.ActorValuesList.insert({i, value});
        float maxValue = apActor->GetActorPermanentValue(i);
        actorValuesComponent.CurrentActorValues.ActorMaxValuesList.insert({i, maxValue});
    }
}

void ActorValueService::OnLocalComponentAdded(entt::registry& aRegistry, const entt::entity aEntity) noexcept
{
    const auto& formIdComponent = aRegistry.get<FormIdComponent>(aEntity);
    Actor* pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));

    if (pActor != NULL)
    {
        auto& localComponent = aRegistry.get<LocalComponent>(aEntity);
        localComponent.IsDead = pActor->IsDead();
        localComponent.IsWeaponDrawn = pActor->actorState.IsWeaponDrawn();
        CreateActorValuesComponent(aEntity, pActor);
    }
}

void ActorValueService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    // TODO: this crashes sometimes, no clue why
    m_world.clear<ActorValuesComponent>();
    s_ownersHealth.clear();
    m_oddDeaths.clear();
}

void ActorValueService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>();
    const uint32_t formId = acEvent.FormId;

    const auto it = std::find_if(
        std::begin(view), std::end(view),
        [view, formId](auto entity)
        {
            const auto& formIdComponent = view.get<FormIdComponent>(entity);

            return formIdComponent.Id == formId;
        });

    if (it != std::end(view))
        m_world.remove<ActorValuesComponent>(*it);
}

void ActorValueService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    RunSmallHealthUpdates();
    RunDeathStateUpdates();
    RunActorValuesUpdates();
}

void ActorValueService::BroadcastActorValues() noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent, LocalComponent, ActorValuesComponent>();

    for (auto entity : view)
    {
        auto& formIdComponent = view.get<FormIdComponent>(entity);
        auto* pForm = TESForm::GetById(formIdComponent.Id);
        auto* pActor = Cast<Actor>(pForm);

        if (!pActor)
            continue;

        auto& localComponent = view.get<LocalComponent>(entity);
        auto& actorValuesComponent = view.get<ActorValuesComponent>(entity);

        RequestActorValueChanges requestValueChanges;
        requestValueChanges.Id = localComponent.Id;
        requestValueChanges.OwnershipEpoch = localComponent.OwnershipEpoch;
        RequestActorMaxValueChanges requestMaxValueChanges;
        requestMaxValueChanges.Id = localComponent.Id;
        requestMaxValueChanges.OwnershipEpoch = localComponent.OwnershipEpoch;

        bool isPlayer = pActor->GetExtension() && pActor->GetExtension()->IsPlayer();

        for (int i = 0; i < ActorValueInfo::kActorValueCount; i++)
        {
            if (isPlayer && i == ActorValueInfo::kDragonSouls)
                continue;

            // Not made yet: a random enemy that is just being swapped has no health at all for a moment
            if (!isPlayer && i == ActorValueInfo::kHealth && pActor->GetActorPermanentValue(i) <= 0.f)
                continue;

            float newValue = pActor->GetActorValue(i);
            float oldValue = actorValuesComponent.CurrentActorValues.ActorValuesList[i];
            if (newValue != oldValue)
            {
                requestValueChanges.Values.insert({i, newValue});
                actorValuesComponent.CurrentActorValues.ActorValuesList[i] = newValue;
            }

            float newMaxValue = pActor->GetActorPermanentValue(i);
            float oldMaxValue = actorValuesComponent.CurrentActorValues.ActorMaxValuesList[i];
            if (newMaxValue != oldMaxValue)
            {
                requestMaxValueChanges.Values.insert({i, newMaxValue});
                actorValuesComponent.CurrentActorValues.ActorMaxValuesList[i] = newMaxValue;
            }
        }

        if (requestValueChanges.Values.size() > 0)
        {
            m_transport.Send(requestValueChanges);
        }

        if (requestMaxValueChanges.Values.size() > 0)
        {
            m_transport.Send(requestMaxValueChanges);
        }
    }
}

void ActorValueService::OnHealthChange(const HealthChangeEvent& acEvent) noexcept
{
    if (!m_transport.IsConnected())
        return;

    auto view = m_world.view<FormIdComponent>();

    const auto hitteeIt = std::find_if(std::begin(view), std::end(view), [id = acEvent.HitteeId, view](entt::entity entity) { return view.get<FormIdComponent>(entity).Id == id; });

    if (hitteeIt == std::end(view))
    {
        spdlog::warn("Health change event form id component not found, form id: {:X}", acEvent.HitteeId);
        return;
    }

    std::optional<uint32_t> serverIdRes = Utils::GetServerId(*hitteeIt);
    if (!serverIdRes.has_value())
    {
        spdlog::error("{}: failed to find server id", __FUNCTION__);
        return;
    }

    uint32_t serverId = serverIdRes.value();
    RememberHit(serverId, acEvent.DeltaHealth);

    if (acEvent.DeltaHealth > -1.0f && acEvent.DeltaHealth < 1.0f)
    {
        if (m_smallHealthChanges.find(serverId) == m_smallHealthChanges.end())
            m_smallHealthChanges[serverId] = acEvent.DeltaHealth;
        else
            m_smallHealthChanges[serverId] += acEvent.DeltaHealth;
        return;
    }

    RequestHealthChangeBroadcast requestHealthChange;
    requestHealthChange.Id = serverId;
    requestHealthChange.DeltaHealth = acEvent.DeltaHealth;

    m_transport.Send(requestHealthChange);

    spdlog::debug("Sent out delta health through collection: {:X}:{:f}", serverId, acEvent.DeltaHealth);
}

void ActorValueService::RunSmallHealthUpdates() noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 250ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    if (!m_smallHealthChanges.empty())
    {
        for (auto& value : m_smallHealthChanges)
        {
            RequestHealthChangeBroadcast requestHealthChange;
            requestHealthChange.Id = value.first;
            requestHealthChange.DeltaHealth = value.second;

            m_transport.Send(requestHealthChange);

            spdlog::debug("Sent out delta health through timer, {:X}:{:f}", value.first, value.second);
        }

        m_smallHealthChanges.clear();
    }
}

namespace
{
// Somebody the others know as dead, whom this game has just taken over and still has on their feet
bool StillHasToDie(Actor* apActor) noexcept
{
    constexpr auto cNeededFor = 8s, cBetween = 1s, cBetweenLater = 10s;
    constexpr uint32_t cDropDeferred = 6, cLayDown = 15;

    const auto it = SharedDeath::s_orders.find(apActor->formID);
    if (it == SharedDeath::s_orders.end())
        return false;
    auto& order = it->second;
    const auto cNow = std::chrono::steady_clock::now();
    if (SharedCharacter::IsLoadingScreenUp() || !apActor->GetNiNode())
    {
        order.Since = cNow;
        return true;
    }
    // A quest of this player needs them, or magic got them up: then it's true that they live. Right after they were built everybody
    // immortal looks needed, who really is turns out within a few seconds.
    const bool cIsNeeded = apActor->IsEssential();
    if (apActor->IsCommandedActor() || (cIsNeeded && cNow - order.Since > cNeededFor))
    {
        spdlog::warn("{:X} is dead for everybody else and lives here (needed {}, raised {}, {} tries), telling them", apActor->formID, apActor->IsEssential(), apActor->IsCommandedActor(), order.Tries);
        SharedDeath::s_orders.erase(it);
        return false;
    }
    // While they are built anew there's nobody to kill
    if (cIsNeeded || cNow < order.Next || apActor->GetExtension()->Reconciliation != ActorExtension::ReconciliationStage::None)
        return true;
    ++order.Tries;
    order.Next = cNow + (order.Tries < cLayDown ? cBetween : cBetweenLater);
    spdlog::info("{:X} is dead for everybody else and still on their feet here, try {}", apActor->formID, order.Tries);
    if (order.Tries >= cDropDeferred)
        SharedDeath::DropDeferredKill(apActor);
    apActor->Kill();
    if (!apActor->IsDead() && order.Tries >= cLayDown)
    {
        spdlog::warn("{:X} can't be killed here, laying them down", apActor->formID);
        SharedDeath::LayDown(apActor);
    }
    const auto* pNpc = Cast<TESNPC>(apActor->baseForm);
    spdlog::info("{:X} {} (life {}, flags {:X}, base {:X})", apActor->formID, apActor->IsDead() ? "lies dead here too now" : "didn't die", (apActor->actorState.flags1 & ActorState::kLifeState) >> 21, apActor->flags2, pNpc ? pNpc->actorData.actorBaseFlags : 0);
    return true;
}
} // namespace

void ActorValueService::RunDeathStateUpdates() noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 250ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    auto localView = m_world.view<FormIdComponent, LocalComponent>();

    for (auto entity : localView)
    {
        const auto& formIdComponent = localView.get<FormIdComponent>(entity);
        Actor* const pActor = Cast<Actor>(TESForm::GetById(formIdComponent.Id));
        if (!pActor)
            continue;

        auto& localComponent = localView.get<LocalComponent>(entity);

        bool isDead = pActor->IsDead();
        // The server doesn't let a soldier of a battle get up any more
        if (!isDead && localComponent.IsDead && !SharedDeath::s_orders.contains(pActor->formID) && m_world.ctx().at<BattleService>().IsSoldier(pActor))
            SharedDeath::Expect(pActor->formID);
        if (!isDead && localComponent.IsDead && StillHasToDie(pActor))
            continue;
        if (isDead != localComponent.IsDead)
        {
            localComponent.IsDead = isDead;

            spdlog::info("Sending death state {} for local actor {:X}, server id: {:X}", isDead, pActor->formID, localComponent.Id);

            RequestDeathStateChange requestChange;
            requestChange.Id = localComponent.Id;
            requestChange.OwnershipEpoch = localComponent.OwnershipEpoch;
            requestChange.IsDead = isDead;
        requestChange.IsBeast = isDead && pActor->IsBeast();
            PAPYRUS_FUNCTION(Actor*, Actor, GetKiller);
            if (const Actor* pKiller = isDead ? s_pGetKiller(pActor) : nullptr)
            {
                const auto killers = m_world.view<FormIdComponent>(entt::exclude<ObjectComponent>);
                const auto killer = std::find_if(killers.begin(), killers.end(), [&](auto aEntity) { return killers.get<FormIdComponent>(aEntity).Id == pKiller->formID; });
                if (killer != killers.end())
                    requestChange.KillerId = Utils::GetServerId(*killer).value_or(0);
            }

            m_transport.Send(requestChange);
        }
    }

    // They have lain dead long enough not to be built anew any more: from now on getting up counts
    std::erase_if(
        SharedDeath::s_orders,
        [now](const auto& acEntry)
        {
            const auto* pActor = Cast<Actor>(TESForm::GetById(acEntry.first));
            return !pActor || (now - acEntry.second.Since > 2s && pActor->IsDead());
        });

    MatchOwnersDeaths();
}

void ActorValueService::MatchOwnersDeaths() noexcept
{
    using namespace std::chrono_literals;
    // Longer than the owner takes to tell of a death, and than one of ours takes to get there and back
    constexpr auto cUntilDead = 1s, cUntilUp = 4s, cBetween = 8s;
    constexpr uint32_t cTries = 3;

    const auto cNow = std::chrono::steady_clock::now();
    std::set<uint32_t> odd;

    const auto view = m_world.view<FormIdComponent, RemoteComponent>(entt::exclude<ObjectComponent, PlayerComponent, WaitingFor3D>);
    for (const auto entity : view)
    {
        const auto& remote = view.get<RemoteComponent>(entity);
        Actor* const pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!pActor || !pActor->GetNiNode() || pActor->IsDeleted() || pActor->IsDisabled() || pActor->GetExtension()->IsPlayer() || !pActor->GetExtension()->IsRemote())
            continue;
        const bool cIsDead = pActor->IsDead();
        if (cIsDead == remote.IsDead)
            continue;

        // For a soldier of a battle the server takes our word, and the game that runs them hears it from there. In the first raid that
        // game answered 4 to 29 seconds late, and eight of them had been put on their feet again by then (13:37, 28/12)
        if (cIsDead && m_world.ctx().at<BattleService>().IsSoldier(pActor))
        {
            RequestDeathStateChange request;
            request.Id = remote.Id;
            request.OwnershipEpoch = remote.OwnershipEpoch;
            request.IsDead = true;
            request.IsBeast = pActor->IsBeast();
            m_transport.Send(request);
            view.get<RemoteComponent>(entity).IsDead = true;
            spdlog::info("{:X} was killed here and is run by another game, telling the server ({:X})", pActor->formID, remote.Id);
            continue;
        }

        odd.insert(remote.Id);
        auto& death = m_oddDeaths.try_emplace(remote.Id, OddDeath{cNow}).first->second;
        const auto cSince = cNow - death.Since;

        if (!cIsDead)
        {
            if (cSince < cUntilDead || cNow < death.Next || death.Tries >= cTries)
                continue;
            ++death.Tries;
            death.Next = cNow + cBetween;
            spdlog::info("{:X} is dead in its owner's game and not here, putting it right (try {})", pActor->formID, death.Tries);
            pActor->Kill();
            continue;
        }

        // The one we killed here had more health left over there than here. They die there too, unless a quest needs them.
        PAPYRUS_FUNCTION(Actor*, Actor, GetKiller);
        if (death.Told < 2 && cSince >= 500ms * (1 + 2 * death.Told) && s_pGetKiller(pActor) == PlayerCharacter::Get())
        {
            ++death.Told;
            const auto cHealth = s_ownersHealth.find(remote.Id);
            const float cLeft = cHealth != s_ownersHealth.end() && cHealth->second.IsKnown ? cHealth->second.Value : pActor->GetActorPermanentValue(ActorValueInfo::kHealth);
            RequestHealthChangeBroadcast request;
            request.Id = remote.Id;
            request.DeltaHealth = -(std::max(cLeft, 0.f) + 10.f);
            m_transport.Send(request);
            spdlog::info("{:X} was killed by this player and lives in its owner's game, telling it ({:.0f} health left there)", pActor->formID, cLeft);
        }

        if (cSince < cUntilUp || cNow < death.Next || death.Tries >= cTries)
            continue;
        ++death.Tries;
        death.Next = cNow + cBetween;
        spdlog::info("{:X} is alive in its owner's game and dead here, getting it up (try {})", pActor->formID, death.Tries);
        pActor->GetUp();
    }

    // Tries are only forgotten after a while: whoever something else kills again each time would go up and down for ever
    std::erase_if(m_oddDeaths, [&](const auto& acEntry) { return !odd.contains(acEntry.first) && cNow > acEntry.second.Next + 60s; });
    for (auto& [id, death] : m_oddDeaths)
        if (!odd.contains(id))
        {
            death.Since = cNow;
            death.Told = 0;
        }
}

void ActorValueService::RunActorValuesUpdates() noexcept
{
    static std::chrono::steady_clock::time_point lastSendTimePoint;
    constexpr auto cDelayBetweenUpdates = 1000ms;

    const auto now = std::chrono::steady_clock::now();
    if (now - lastSendTimePoint < cDelayBetweenUpdates)
        return;

    lastSendTimePoint = now;

    BroadcastActorValues();
    MatchOwnersHealth();
}

void ActorValueService::OnHealthChangeBroadcast(const NotifyHealthChangeBroadcast& acMessage) const noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(acMessage.Id);
    if (!pActor)
    {
        spdlog::error("{}: could not find actor server id {:X}", __FUNCTION__, acMessage.Id);
        return;
    }

    RememberHit(acMessage.Id, acMessage.DeltaHealth);

    const float newHealth = pActor->GetActorValue(ActorValueInfo::kHealth) + acMessage.DeltaHealth;
    pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, newHealth);

    const float health = pActor->GetActorValue(ActorValueInfo::kHealth);
    if (!pActor->IsDead() && health <= 0.f && acMessage.DeltaHealth < 0.f)
    {
        ActorExtension* pExtension = pActor->GetExtension();
        // Players should never be killed, and whoever a quest needs only goes down. Whoever another game looks after dies when that game
        // says so, a quarter of a second later at most: there they may only go down (nobody but a player can kill a follower), or have
        // more health left than here. They lay dead in this game then and went on fighting in the other.
        if (!pExtension->IsPlayer() && !pActor->IsEssential() && !pExtension->IsRemote())
            pActor->Kill();
    }

    // TODO(cosideci): find fix for player health sync so this can be used again
    /*
    if (pActor->GetExtension()->IsRemotePlayer())
        World::Get().GetOverlayService().SetPlayerHealthPercentage(pActor->formID);
    */
}

void ActorValueService::OnActorValueChanges(const NotifyActorValueChanges& acMessage) const noexcept
{
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    const auto* pFormIdComponent = entity ? m_world.try_get<FormIdComponent>(*entity) : nullptr;
    if (!pFormIdComponent)
        return;

    Actor* const pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id));

    if (!pActor)
        return;

    for (const auto& [key, value] : acMessage.Values)
    {
        if (key == ActorValueInfo::kHealth)
        {
            auto& health = s_ownersHealth[acMessage.Id];
            health.Value = value;
            health.IsKnown = true;
        }

        // Syncing dragon souls triggers "Dragon soul collected" event
        if (key == ActorValueInfo::kDragonSouls || key == ActorValueInfo::kHealth)
            continue;

        spdlog::debug("Actor value update, server ID: {:X}, key: {}, value: {}", acMessage.Id, key, value);

        if (key == ActorValueInfo::kStamina || key == ActorValueInfo::kMagicka || key == ActorValueInfo::kHealth)
        {
            pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, key, value);
            continue;
        }
        pActor->SetActorValue(key, value);
    }
}

void ActorValueService::OnActorMaxValueChanges(const NotifyActorMaxValueChanges& acMessage) const noexcept
{
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    const auto* pFormIdComponent = entity ? m_world.try_get<FormIdComponent>(*entity) : nullptr;
    if (!pFormIdComponent)
        return;

    Actor* pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id));

    if (!pActor)
        return;

    for (const auto& [key, value] : acMessage.Values)
    {
        if (key == ActorValueInfo::kDragonSouls)
            continue;

        if (key == ActorValueInfo::kHealth && value <= 0.f)
            continue;

        spdlog::debug("Actor max value update, server ID: {:X}, key: {}, value: {}", acMessage.Id, key, value);

        pActor->ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, key, value);
    }
}

void ActorValueService::OnDeathStateChange(const NotifyDeathStateChange& acMessage) const noexcept
{
    // One this game runs, killed in another one: a soldier of a battle, for nobody else the server believes that
    if (acMessage.IsDead)
    {
        const auto cOwn = m_world.view<FormIdComponent, LocalComponent>();
        for (const auto cEntity : cOwn)
        {
            auto& local = cOwn.get<LocalComponent>(cEntity);
            if (local.Id != acMessage.Id)
                continue;
            Actor* pOwn = Cast<Actor>(TESForm::GetById(cOwn.get<FormIdComponent>(cEntity).Id));
            if (!pOwn || local.IsDead || pOwn == PlayerCharacter::Get() || pOwn->GetExtension()->IsPlayer())
                return;
            spdlog::info("{:X} was killed in another game, server id: {:X}", pOwn->formID, acMessage.Id);
            local.IsDead = true;
            if (!pOwn->IsDead())
            {
                SharedDeath::Expect(pOwn->formID); // until it's true here
                pOwn->Kill();
            }
            return;
        }
    }

    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Id, acMessage.OwnershipEpoch);
    if (entity)
    {
        if (auto* pRemote = m_world.try_get<RemoteComponent>(*entity))
            pRemote->IsDead = acMessage.IsDead;

        // Whoever is still being built becomes what their spawn message says once they stand there, and that was written before they died
        if (auto* pWaitingFor3D = m_world.try_get<WaitingFor3D>(*entity); pWaitingFor3D && !pWaitingFor3D->SpawnRequest.IsPlayer)
        {
            pWaitingFor3D->SpawnRequest.IsDead = acMessage.IsDead;
            spdlog::info("Death state {} for server id {:X} came while they were being built, kept for later", acMessage.IsDead, acMessage.Id);
        }
    }

    const auto* pFormIdComponent = entity ? m_world.try_get<FormIdComponent>(*entity) : nullptr;
    if (!pFormIdComponent)
    {
        if (entity)
            return;

        const auto cEntity = Utils::FindEntityByServerId(acMessage.Id);
        spdlog::info(
            "Dropped death state {} for server id {:X} at epoch {}, entity found: {}, has form id: {}, waiting for 3D: {}", acMessage.IsDead, acMessage.Id, acMessage.OwnershipEpoch,
            cEntity.has_value(), cEntity && m_world.all_of<FormIdComponent>(*cEntity), cEntity && m_world.all_of<WaitingFor3D>(*cEntity));
        return;
    }

    Actor* pActor = Cast<Actor>(TESForm::GetById(pFormIdComponent->Id));

    if (!pActor)
        return;

    ActorExtension* pExtension = pActor->GetExtension();
    // Players should never be killed
    if (pExtension->IsPlayer())
        return;

    if (pActor->IsDead() != acMessage.IsDead)
    {
        spdlog::info("Applying death state {} to remote actor {:X}, server id: {:X}", acMessage.IsDead, pActor->formID, acMessage.Id);
        acMessage.IsDead ? pActor->Kill() : pActor->Respawn();
    }
}
