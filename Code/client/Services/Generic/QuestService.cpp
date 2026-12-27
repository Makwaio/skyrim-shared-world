#include <TiltedOnlinePCH.h>

#include <Events/ConnectedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/PartyJoinedEvent.h>
#include <Events/PartyLeftEvent.h>
#include <Events/UpdateEvent.h>

#include <Services/BattleService.h>
#include <Services/QuestService.h>
#include <Services/OwnNature.h>
#include <Services/ImguiService.h>
#include <Services/OverlayService.h>
#include <Services/TransportService.h>

#include <OverlayApp.hpp>

#include <PlayerCharacter.h>
#include <QuestPicks.h>
#include <Forms/TESQuest.h>
#include <Games/TES.h>
#include <Games/Overrides.h>
#include <Games/ActorExtension.h>

#include <Events/EventDispatcher.h>

#include <Messages/RequestQuestUpdate.h>
#include <Messages/NotifyQuestUpdate.h>
#include <Messages/RequestQuestState.h>
#include <Messages/NotifyQuestState.h>
#include <Services/PapyrusService.h>
#include <Services/SceneLocks.h>
#include <Games/Skyrim/ExtraData/ExtraAliasInstanceArray.h>

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

static TESQuest* FindQuestByNameId(const String& name)
{
    auto& questRegistry = ModManager::Get()->quests;
    auto it = std::find_if(questRegistry.begin(), questRegistry.end(), [name](auto* it) { return std::strcmp(it->idName.AsAscii(), name.c_str()); });

    return it != questRegistry.end() ? *it : nullptr;
}

using HeldStages = QuestService::HeldStages;

static void ApplyHeldStages(TESQuest* apQuest, HeldStages& aHeld, size_t aCount) noexcept;
static void ReleaseStagesForWaitingPhases(TESQuest* apQuest, HeldStages& aHeld) noexcept;
static void ReleaseUncheckedStages(TESQuest* apQuest, HeldStages& aHeld) noexcept;
static void CollectRoles(World& aWorld, TESQuest* apQuest, bool aWithPlayer, Vector<QuestState::Role>& aRoles) noexcept;
static void FollowRoles(World& aWorld, TESQuest* apQuest, const Vector<QuestState::Role>& acRoles) noexcept;

QuestService::QuestService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_joinedConnection = aDispatcher.sink<ConnectedEvent>().connect<&QuestService::OnConnected>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&QuestService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&QuestService::OnDisconnected>(this);
    m_leftConnection = aDispatcher.sink<PartyLeftEvent>().connect<&QuestService::OnPartyLeft>(this);
    m_questUpdateConnection = aDispatcher.sink<NotifyQuestUpdate>().connect<&QuestService::OnQuestUpdate>(this);
    m_questStateConnection = aDispatcher.sink<NotifyQuestState>().connect<&QuestService::OnQuestState>(this);
    m_partyJoinedConnection = aDispatcher.sink<PartyJoinedEvent>().connect<&QuestService::OnPartyJoined>(this);

    // Game events:
    // Starts, stops and stages are sent from TESQuestStartStopEvent and TESQuestStageEvent, which fire while the quest
    // changes. Outside a party they only prompt the overlay.
    // TESQuestStageItemDoneEvent fires once for each of a stage's log entries, after its fragment has run. That's too
    // late to send on, but it tells when an applied held stage is done.
    // The scene, scene action, phase and dialogue line events are only logged, to follow scenes when debugging held
    // stages. OnUpdate explains why they can't trigger the release of held stages.

    auto* pEventList = EventDispatcherManager::Get();
    pEventList->questStartStopEvent.RegisterSink(this);
    pEventList->questStageEvent.RegisterSink(this);
    pEventList->questStageItemDoneEvent.RegisterSink(this);
    pEventList->sceneEvent.RegisterSink(this);
    pEventList->sceneActionEvent.RegisterSink(this);
    pEventList->scenePhaseEvent.RegisterSink(this);
    pEventList->topicInfoEvent.RegisterSink(this);
}

void QuestService::OnConnected(const ConnectedEvent&) noexcept
{
    // TODO: this should be followed with whatever the quest leader selected
    /*
    // deselect any active quests
    auto* pPlayer = PlayerCharacter::Get();
    for (auto& objective : pPlayer->objectives)
    {
        if (auto* pQuest = objective.instance->quest)
            pQuest->SetActive(false);
    }
    */
}

void QuestService::OnUpdate(const UpdateEvent&) noexcept
{
    SendReports();
    WatchScenes();
    SceneLocks::OnUpdate(m_world);

    if (m_heldStages.empty())
        return;

    // Checked every frame rather than on scene events: an action's done event fires before its fragment runs, and the
    // action only counts as complete afterwards, with no event of its own
    Vector<uint32_t> questFormIds;
    for (const auto& [questFormId, _] : m_heldStages)
        questFormIds.push_back(questFormId);

    for (uint32_t questFormId : questFormIds)
    {
        TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(questFormId));
        if (HeldStages* pHeld = GetHeldStages(questFormId, pQuest))
        {
            ReleaseStagesForWaitingPhases(pQuest, *pHeld);
            ReleaseUncheckedStages(pQuest, *pHeld);
            // Whatever it's waiting for isn't going to happen any more
            if (!pHeld->Stages.empty() && std::chrono::steady_clock::now() - pHeld->Since > 3min)
            {
                spdlog::info("Applying {} member quest stages for {:X} that were held for 3 minutes", pHeld->Stages.size(), questFormId);
                ApplyHeldStages(pQuest, *pHeld, pHeld->Stages.size());
            }
        }
    }
}

void QuestService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_reportAt.clear();
    m_reportAll = false;
    m_heldStages.clear();
}

void QuestService::OnPartyLeft(const PartyLeftEvent&) noexcept
{
    m_reportAt.clear();
    m_reportAll = false;
    m_heldStages.clear();
}

// What the server is told a quest is. It shares everything that can show in the journal: a misc quest counts when it has
// objectives, with or without a name (courier letters, rumours and dungeon notes have none), and so does a named quest the
// game leaves without a type (The Heart of Dibella). The rest are helpers every game runs on its own and go out as None,
// which the server keeps to itself.
TESQuest::Type QuestService::GetSharedType(TESQuest* apQuest) noexcept
{
    const bool cHasObjectives = !apQuest->objectives.Empty();
    if (apQuest->type == TESQuest::Type::Miscellaneous)
        return cHasObjectives ? TESQuest::Type::Miscellaneous : TESQuest::Type::None;
    if (apQuest->type == TESQuest::Type::None)
    {
        const char* cpName = apQuest->fullName.value.AsAscii();
        return cHasObjectives && cpName && *cpName ? TESQuest::Type::Miscellaneous : TESQuest::Type::None;
    }
    return apQuest->type;
}

BSTEventResult QuestService::OnEvent(const TESQuestStartStopEvent* apEvent, const EventDispatcher<TESQuestStartStopEvent>*)
{
    m_world.GetRunner().Queue([this, formId = apEvent->formId]() { ReportSoon(formId); });
    if (!apEvent->started)
        QuestPicks::Forget(apEvent->formId);

    if (ScopedQuestOverride::IsOverriden())
        return BSTEventResult::kOk;

    // The quest only failed to start here (e.g. a required alias didn't fill), others may be running it
    if (apEvent->started && apEvent->failed)
        return BSTEventResult::kOk;

    if (!m_world.Get().GetPartyService().IsInParty())
    {
        if (apEvent->started)
            NotifyOverlayOfQuestUpdate(apEvent->formId);
        return BSTEventResult::kOk;
    }

    spdlog::info("Quest start/stop event: {:X}", apEvent->formId);

    if (TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(apEvent->formId)))
    {
        if (IsNonSyncableQuest(pQuest))
            return BSTEventResult::kOk;
     
        if (pQuest->type == TESQuest::Type::None || pQuest->type == TESQuest::Type::Miscellaneous)
        {
            // Perhaps redundant, but necessary. We need the logging and
            // the lambda coming up is queued and runs later
            GameId Id;
            auto& modSys = m_world.GetModSystem();
            if (modSys.GetServerModId(pQuest->formID, Id))
            {
                spdlog::info(__FUNCTION__ ": queuing type none/misc quest gameId {:X} questStage {} questStatus {} questType {} formId {:X} name {}",
                             Id.LogFormat(),  pQuest->currentStage, pQuest->IsStopped() ? RequestQuestUpdate::Stopped : RequestQuestUpdate::Started,
                             static_cast<std::underlying_type_t<TESQuest::Type>>(pQuest->type), 
                             pQuest->formID, pQuest->fullName.value.AsAscii());
            }
        }
        
        m_world.GetRunner().Queue(
            [&, formId = pQuest->formID, stageId = pQuest->currentStage, stopped = pQuest->IsStopped(), type = GetSharedType(pQuest)]()
            {
                // The start can come through later than the call. The others have it already.
                const auto startedIt = m_startedForOthers.find(formId);
                if (!stopped && startedIt != m_startedForOthers.end() && std::chrono::steady_clock::now() - startedIt->second < 15s)
                    return;
                GameId Id;
                auto& modSys = m_world.GetModSystem();
                if (modSys.GetServerModId(formId, Id))
                {
                    RequestQuestUpdate update;
                    update.Id = Id;
                    update.Stage = stageId;
                    update.Status = stopped ? RequestQuestUpdate::Stopped : RequestQuestUpdate::Started;
                    if (!stopped && type != TESQuest::Type::None)
                        CollectRoles(m_world, Cast<TESQuest>(TESForm::GetById(formId)), true, update.Roles);
                    update.ClientQuestType = static_cast<std::underlying_type_t<TESQuest::Type>>(type); 

                    m_world.GetTransport().Send(update);
                }
            });
    }

    return BSTEventResult::kOk;
}

BSTEventResult QuestService::OnEvent(const TESQuestStageEvent* apEvent, const EventDispatcher<TESQuestStageEvent>*)
{
    m_world.GetRunner().Queue([this, formId = apEvent->formId]() { ReportSoon(formId); });

    if (ScopedQuestOverride::IsOverriden())
        return BSTEventResult::kOk;

    if (!m_world.Get().GetPartyService().IsInParty())
    {
        NotifyOverlayOfQuestUpdate(apEvent->formId);
        return BSTEventResult::kOk;
    }

    m_world.GetRunner().Queue([formId = apEvent->formId]() { OwnNature::OnOwnStage(formId); });
    spdlog::info("Quest stage event: {:X}, stage: {}", apEvent->formId, apEvent->stageId);

    // there is no reason to even fetch the quest object, since the event provides everything already....
    if (TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(apEvent->formId)))
    {
        if (IsNonSyncableQuest(pQuest))
            return BSTEventResult::kOk;

        if (pQuest->type == TESQuest::Type::None || pQuest->type == TESQuest::Type::Miscellaneous)
        {
            // Perhaps redundant, but necessary. We need the logging and
            // the lambda coming up is queued and runs later
            GameId Id;
            auto& modSys = m_world.GetModSystem();
            if (modSys.GetServerModId(pQuest->formID, Id))
            {
                spdlog::info(__FUNCTION__ ": queuing type none/misc quest gameId {:X} questStage {} questStatus {} questType {} formId {:X} name {}",
                             Id.LogFormat(), pQuest->currentStage,
                             RequestQuestUpdate::StageUpdate,
                             static_cast<std::underlying_type_t<TESQuest::Type>>(pQuest->type),
                             pQuest->formID, pQuest->fullName.value.AsAscii());
            }
        }

        m_world.GetRunner().Queue(
            [&, formId = apEvent->formId, stageId = apEvent->stageId, type = GetSharedType(pQuest)]()
            {
                GameId Id;
                auto& modSys = m_world.GetModSystem();
                if (modSys.GetServerModId(formId, Id))
                {
                    RequestQuestUpdate update;
                    update.Id = Id;
                    update.Stage = stageId;
                    update.Status = RequestQuestUpdate::StageUpdate;
                    update.ClientQuestType = static_cast<std::underlying_type_t<TESQuest::Type>>(type);

                    m_world.GetTransport().Send(update);
                }
            });
    }

    return BSTEventResult::kOk;
}

BSTEventResult QuestService::OnEvent(const TESQuestStageItemDoneEvent* apEvent, const EventDispatcher<TESQuestStageItemDoneEvent>*)
{
    // Sent once the fragment of one of the stage's log entries has run, usually from a script thread
    m_world.GetRunner().Queue(
        [this, questFormId = apEvent->formId, stage = apEvent->stageId]()
        {
            auto it = m_heldStages.find(questFormId);
            if (it == m_heldStages.end())
                return;

            Vector<uint16_t>& pendingItems = it.value().PendingItems;
            auto itemIt = std::find(pendingItems.begin(), pendingItems.end(), stage);
            if (itemIt == pendingItems.end())
                return;

            pendingItems.erase(itemIt);
            spdlog::debug("Fragment of applied member quest stage {} for {:X} done, {} left", stage, questFormId, pendingItems.size());
        });

    return BSTEventResult::kOk;
}

BSTEventResult QuestService::OnEvent(const TESSceneEvent* apEvent, const EventDispatcher<TESSceneEvent>*)
{
    spdlog::debug("Scene {:X} {}", apEvent->sceneFormId, apEvent->type == 0 ? "begin" : "end");
    return BSTEventResult::kOk;
}

BSTEventResult QuestService::OnEvent(const TESSceneActionEvent* apEvent, const EventDispatcher<TESSceneActionEvent>*)
{
    spdlog::debug("Scene {:X} action {} done, quest: {:X}, alias: {}", apEvent->sceneFormId, apEvent->actionIndex, apEvent->questFormId, apEvent->aliasId);
    return BSTEventResult::kOk;
}

BSTEventResult QuestService::OnEvent(const TESScenePhaseEvent* apEvent, const EventDispatcher<TESScenePhaseEvent>*)
{
    if (!spdlog::should_log(spdlog::level::debug))
        return BSTEventResult::kOk;

    BGSScene* pScene = Cast<BGSScene>(TESForm::GetById(apEvent->sceneFormId));
    if (!pScene)
        return BSTEventResult::kOk;

    // A phase without completion conditions ends once every action running in it is complete
    String actions;
    for (BGSSceneAction* pAction : pScene->actions)
    {
        if (!pAction || !pAction->IsInPhase(apEvent->phaseIndex))
            continue;

        constexpr std::array cTypeNames{"dialogue", "package", "timer"};
        const uint32_t cType = static_cast<uint32_t>(pAction->GetType());
        actions += spdlog::fmt_lib::format(
            " [{} {} alias {} {}]", pAction->GetIndex(), cType < cTypeNames.size() ? cTypeNames[cType] : "unknown", pAction->actorId,
            pAction->IsComplete() ? "complete" : "running");
    }

    spdlog::debug("Scene {:X} phase {} {}, actions:{}", apEvent->sceneFormId, apEvent->phaseIndex, apEvent->type == 0 ? "begin" : "end", actions);
    return BSTEventResult::kOk;
}

BSTEventResult QuestService::OnEvent(const TESTopicInfoEvent* apEvent, const EventDispatcher<TESTopicInfoEvent>*)
{
    spdlog::debug(
        "Dialogue line {:X} {}, speaker: {:X}", apEvent->uiTopicInfoFormID, apEvent->eType == 0 ? "begin" : "end", apEvent->pSpeakerRef ? apEvent->pSpeakerRef->formID : 0);
    if (apEvent->eType == 0)
        m_world.GetRunner().Queue([line = apEvent->uiTopicInfoFormID]() { BattleService::OnLine(line); });
    return BSTEventResult::kOk;
}

static bool Compare(TESConditionItem::OpCode aOpCode, float aLhs, float aRhs) noexcept
{
    switch (aOpCode)
    {
    case TESConditionItem::OpCode::kEqualTo: return aLhs == aRhs;
    case TESConditionItem::OpCode::kNotEqualTo: return aLhs != aRhs;
    case TESConditionItem::OpCode::kGreaterThan: return aLhs > aRhs;
    case TESConditionItem::OpCode::kGreaterThanOrEqualTo: return aLhs >= aRhs;
    case TESConditionItem::OpCode::kLessThan: return aLhs < aRhs;
    case TESConditionItem::OpCode::kLessThanOrEqualTo: return aLhs <= aRhs;
    default: return false;
    }
}

// Whether setting the stage turns a GetStage/GetStageDone check on the quest from false to true. With aOrChecksLater,
// also whether it changes the check's result at all, or the check is on the same or a later stage.
static bool IsCheckedByStage(const TESCondition& acConditions, TESQuest* apQuest, uint16_t aStage, bool aOrChecksLater) noexcept
{
    for (const TESConditionItem* pItem = acConditions.pHead; pItem; pItem = pItem->pNext)
    {
        if (pItem->UsesGlobal() || pItem->params[0] != apQuest)
            continue;

        const TESConditionItem::OpCode cOpCode = pItem->GetOpCode();
        float checkedStage = 0.f;
        bool before = false;
        bool after = false;
        if (pItem->function == TESConditionItem::kGetStage)
        {
            // Stages only go up, GetStage returns the highest one set
            checkedStage = pItem->comparisonValue;
            before = Compare(cOpCode, apQuest->currentStage, pItem->comparisonValue);
            after = Compare(cOpCode, std::max(apQuest->currentStage, aStage), pItem->comparisonValue);
        }
        else if (pItem->function == TESConditionItem::kGetStageDone)
        {
            const uint16_t cStage = static_cast<uint16_t>(reinterpret_cast<uintptr_t>(pItem->params[1]));
            checkedStage = cStage;
            if (cStage == aStage)
            {
                before = Compare(cOpCode, 0.f, pItem->comparisonValue);
                after = Compare(cOpCode, 1.f, pItem->comparisonValue);
            }
        }
        else
        {
            continue;
        }

        if (!before && after)
            return true;

        if (aOrChecksLater && (before != after || checkedStage >= aStage))
            return true;
    }

    return false;
}

// Whether the phase's own lines are done, so passing its completion conditions won't cut one off. Timers and packages
// don't hold such a phase back, and packages never complete on clients that don't own the NPC.
static bool IsPhaseWaitingOnConditions(BGSScene* apScene, uint32_t aPhaseIndex) noexcept
{
    for (BGSSceneAction* pAction : apScene->actions)
    {
        if (!pAction || !pAction->IsInPhase(aPhaseIndex))
            continue;

        if (pAction->GetType() != BGSSceneAction::Type::kDialogue || pAction->IsComplete() || pAction->Loops())
            continue;

        // The player's own lines wait for this player to answer, while a member may have answered instead
        if (apScene->owningQuest && apScene->owningQuest->GetAliasedRef(pAction->actorId) == PlayerCharacter::Get())
            continue;

        return false;
    }

    return true;
}

// Whether a phase the playing scenes have yet to finish checks the stage or a later one, or checks differently with it
// (a phase waiting on GetStage == N). Scenes that only end or repeat on it don't count (MQ105's sprint trial).
static bool IsCheckedByPlayingScene(TESQuest* apQuest, uint16_t aStage) noexcept
{
    // Shared world: a scene whose actors aren't around this player waits forever, so it can't be cut short either. The
    // stage has to come through now, or a player who is somewhere else never gets the end of the quest.
    const auto cIsSomewhereElse = [apQuest](const BGSScene* apScene)
    {
        bool others = false;
        for (const uint32_t alias : apScene->actorIds)
        {
            TESObjectREFR* pActor = apQuest->GetAliasedRef(alias);
            if (pActor == PlayerCharacter::Get())
                continue;
            if (pActor && pActor->GetNiNode())
                return false;
            others = true;
        }
        return others;
    };

    for (BGSScene* pScene : apQuest->scenes)
    {
        if (!pScene || !pScene->isPlaying || cIsSomewhereElse(pScene))
            continue;

        for (uint32_t i = pScene->GetNextPhaseIndex(); i < pScene->phases.length; ++i)
        {
            const BGSScenePhase* pPhase = pScene->phases[i];
            if (!pPhase)
                continue;

            // The running phase is past its start conditions
            const bool cIsRunning = pScene->currentPhaseIndex == i;
            if ((!cIsRunning && IsCheckedByStage(pPhase->startConditions, apQuest, aStage, true)) ||
                IsCheckedByStage(pPhase->completionConditions, apQuest, aStage, true))
            {
                return true;
            }
        }
    }

    return false;
}

void QuestService::HoldStage(TESQuest* apQuest, uint16_t aStage) noexcept
{
    Vector<uint16_t>& stages = m_heldStages[apQuest->formID].Stages;
    auto it = std::lower_bound(stages.begin(), stages.end(), aStage);
    if (it == stages.end() || *it != aStage)
        stages.insert(it, aStage);

    spdlog::info("Holding member quest stage {} for {:X} until no playing scene of it checks it", aStage, apQuest->formID);
}

static void ApplyHeldStages(TESQuest* apQuest, HeldStages& aHeld, size_t aCount) noexcept
{
    ScopedQuestOverride _;
    SceneLocks::OnRemoteStage(World::Get());

    // In order, a later stage's scripts can rely on the earlier ones
    for (size_t i = 0; i < aCount; ++i)
    {
        // A scene the fragments start only plays once they've run, and the next stage may be what it waits on. Each log
        // entry reports when its fragment is done.
        const uint16_t cStage = aHeld.Stages[i];
        if (apQuest->ScriptSetStage(cStage))
            aHeld.PendingItems.insert(aHeld.PendingItems.end(), apQuest->GetStageItemCount(cStage), cStage);
    }

    aHeld.Stages.erase(aHeld.Stages.begin(), aHeld.Stages.begin() + aCount);
}

static void ReleaseStagesForWaitingPhases(TESQuest* apQuest, HeldStages& aHeld) noexcept
{
    // A phase whose own actions are done and whose completion conditions want a held stage only moves on with it.
    // Release up to the first stage that does it, the leader's scene then carries on at its own pace.
    for (BGSScene* pScene : apQuest->scenes)
    {
        if (aHeld.Stages.empty())
            break;

        if (!pScene || !pScene->isPlaying || pScene->currentPhaseIndex >= pScene->phases.length)
            continue;

        BGSScenePhase* pPhase = pScene->phases[pScene->currentPhaseIndex];
        if (!pPhase)
            continue;

        // Conditions first, they rarely mention a held stage and are cheaper than walking the phase's actions
        const auto cStageIt = std::find_if(
            aHeld.Stages.begin(), aHeld.Stages.end(),
            [&](uint16_t aStage) { return IsCheckedByStage(pPhase->completionConditions, apQuest, aStage, false); });
        if (cStageIt == aHeld.Stages.end() || !IsPhaseWaitingOnConditions(pScene, pScene->currentPhaseIndex))
            continue;

        spdlog::info(
            "Releasing held member quest stages for {:X} up to {}, scene {:X} phase {} waits on it", apQuest->formID, *cStageIt, pScene->formID,
            pScene->currentPhaseIndex);
        ApplyHeldStages(apQuest, aHeld, cStageIt - aHeld.Stages.begin() + 1);
    }
}

// Applies held stages in order while no playing scene checks the next one, e.g. once the scenes that did have ended.
// Waits for the fragments of the stages it applied first.
static void ReleaseUncheckedStages(TESQuest* apQuest, HeldStages& aHeld) noexcept
{
    while (!aHeld.Stages.empty() && aHeld.PendingItems.empty() && !IsCheckedByPlayingScene(apQuest, aHeld.Stages.front()))
    {
        spdlog::info("Applying held member quest stage {} for {:X}, no playing scene checks it", aHeld.Stages.front(), apQuest->formID);
        ApplyHeldStages(apQuest, aHeld, 1);
    }
}

HeldStages* QuestService::GetHeldStages(uint32_t aQuestFormId, TESQuest* apQuest) noexcept
{
    auto it = m_heldStages.find(aQuestFormId);
    if (it == m_heldStages.end())
        return nullptr;

    // Setting a stage on a stopped quest starts it again, and scenes also end because their quest stopped
    HeldStages& held = it.value();
    if (!apQuest || apQuest->IsStopped())
    {
        if (!held.Stages.empty())
            spdlog::info("Dropping held member quest stages for {:X}, quest stopped or missing", aQuestFormId);

        m_heldStages.erase(it);
        return nullptr;
    }

    // Reached by the leader's own scripts in the meantime
    std::erase_if(
        held.Stages,
        [apQuest](uint16_t aStage)
        {
            if (!apQuest->IsStageReached(aStage))
                return false;

            spdlog::info("Dropping held member quest stage {} for {:X}, already reached here", aStage, apQuest->formID);
            return true;
        });

    if (held.Stages.empty() && held.PendingItems.empty())
    {
        m_heldStages.erase(it);
        return nullptr;
    }

    return &held;
}

void QuestService::OnQuestUpdate(const NotifyQuestUpdate& aUpdate) noexcept
{
    ModSystem& modSystem = World::Get().GetModSystem();
    uint32_t formId = modSystem.GetGameId(aUpdate.Id);
    TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(formId));
    if (!pQuest)
    {
        spdlog::error("Failed to find quest, base id: {:X}, mod id: {:X}", aUpdate.Id.BaseId, aUpdate.Id.ModId);
        return;
    }

    if (IsNonSyncableQuest(pQuest))
        return;

    ReportSoon(formId);
    OwnNature::OnRemoteStage(formId);
    if (aUpdate.Status != NotifyQuestUpdate::Stopped)
        FollowRoles(m_world, pQuest, aUpdate.Roles);

    if (aUpdate.Status == NotifyQuestUpdate::StageUpdate && pQuest->IsStageReached(aUpdate.Stage))
    {
        spdlog::info("Remote quest {:X} already reached stage {}, current stage: {}", formId, aUpdate.Stage, pQuest->currentStage);
        return;
    }

    // A member stage the leader's playing scene checks can push it past its own scripts (a phase ending before its lines
    // and scripts ran), so hold it, and the stages after it, until the scene gets there or reaches it itself.
    const bool cIsLeaderStage = aUpdate.Status == NotifyQuestUpdate::StageUpdate && m_world.GetPartyService().IsLeader();
    HeldStages* pHeld = cIsLeaderStage || aUpdate.Status == NotifyQuestUpdate::Stopped ? GetHeldStages(formId, pQuest) : nullptr;
    if (cIsLeaderStage && (pHeld || IsCheckedByPlayingScene(pQuest, aUpdate.Stage)))
    {
        HoldStage(pQuest, aUpdate.Stage);
        return;
    }

    // The member reached the held stages before stopping the quest, and once it's stopped here they're dropped
    if (pHeld && !pHeld->Stages.empty())
    {
        spdlog::info("Applying {} held member quest stages for {:X} before it stops", pHeld->Stages.size(), formId);
        ApplyHeldStages(pQuest, *pHeld, pHeld->Stages.size());
    }

    if (pQuest->type == TESQuest::Type::None || pQuest->type == TESQuest::Type::Miscellaneous)
    {
        spdlog::info(__FUNCTION__ ": receiving type none/misc quest update gameId {:X} questStage {} questStatus {} questType {} formId {:X} name {}",
                     aUpdate.Id.LogFormat(), aUpdate.Stage, aUpdate.Status,
                     aUpdate.ClientQuestType, formId, pQuest->fullName.value.AsAscii());
    }

    // The quest events fire synchronously while the stage is set, don't send them back
    ScopedQuestOverride _;
    SceneLocks::OnRemoteStage(m_world);

    bool bResult = false;
    switch (aUpdate.Status)
    {
    case NotifyQuestUpdate::Started:
    {
        // Stage 0 counts as reached before it ever ran, and so does any stage from the last time a quest was done.
        // Setting it wouldn't start the quest. What's missing after that comes with the next NotifyQuestState.
        const bool cIsStopped = pQuest->IsStopped();
        if (bool started = false; cIsStopped && pQuest->IsStageReached(aUpdate.Stage))
            pQuest->EnsureQuestStarted(started, true);
        pQuest->ScriptSetStage(aUpdate.Stage);
        if (cIsStopped)
            pQuest->SetActive(true);
        bResult = true;
        spdlog::info("Remote quest started: {:X}, stage: {}", formId, aUpdate.Stage);
        break;
    }
    case NotifyQuestUpdate::StageUpdate:
        pQuest->ScriptSetStage(aUpdate.Stage);
        bResult = true;
        spdlog::info("Remote quest updated: {:X}, stage: {}", formId, aUpdate.Stage);
        break;
    case NotifyQuestUpdate::Stopped:
        bResult = StopQuest(formId);
        spdlog::info("Remote quest stopped: {:X}, stage: {}", formId, aUpdate.Stage);
        break;
    default: break;
    }

    if (!bResult)
        spdlog::error("Failed to update the client quest state, quest: {:X}, stage: {}, status: {}", formId, aUpdate.Stage, aUpdate.Status);
}

void QuestService::OnPartyJoined(const PartyJoinedEvent&) noexcept
{
    // Everything that's running, once this game has caught up with the world
    m_reportAll = true;
    m_reportAt.clear();
    m_reportAt[0] = std::chrono::steady_clock::now() + 40s;
}

void QuestService::ReportSoon(uint32_t aQuestFormId) noexcept
{
    if (m_world.GetPartyService().IsInParty())
        m_reportAt[aQuestFormId] = std::chrono::steady_clock::now() + 12s;
}

namespace
{
using ReferenceAlias = BGSBaseAlias;
using LocationAlias = BGSBaseAlias;

bool IsPlaceRole(BGSBaseAlias* apAlias) noexcept
{
    const char* cpType = apAlias->GetTypeName().AsAscii();
    return cpType && std::string_view(cpType) == "Loc";
}

TESForm* GetRole(TESQuest* apQuest, BGSBaseAlias* apAlias) noexcept
{
    if (!IsPlaceRole(apAlias))
        return apQuest->GetAliasedRef(apAlias->aliasId);
    PAPYRUS_FUNCTION(TESForm*, LocationAlias, GetLocation);
    return s_pGetLocation(apAlias);
}

// Not a player, and not something that only exists in this game
bool IsSharedRole(const TESForm* apForm) noexcept
{
    return apForm && apForm->formID != 0x14 && apForm->formID < 0xFF000000;
}

// Each player has their own follower
bool HasSharedRoles(const TESQuest* apQuest) noexcept
{
    constexpr uint32_t cFollowerQuest = 0x750BA;
    return apQuest->formID != cFollowerQuest;
}

// Something the quest made itself, like an item to look for, and put next to or into whoever has another role
struct OwnThing
{
    explicit OwnThing(const BGSBaseAlias* apAlias) noexcept
    {
        constexpr uint16_t kCreated = 4;
        const auto* pData = reinterpret_cast<const uint8_t*>(apAlias);
        IsOne = *reinterpret_cast<const uint16_t*>(pData + 0x20) == kCreated;
        const uint32_t cWhere = *reinterpret_cast<const uint32_t*>(pData + 0x30);
        Where = cWhere & 0x7FFFFFFF;
        Inside = cWhere >> 31;
    }

    bool IsOne{};
    uint32_t Where{}; // the role
    bool Inside{};    // in their inventory, or the container
};

struct RoleChange
{
    BGSBaseAlias* pAlias{};
    TESForm* pBefore{};
    TESForm* pTarget{};
};

struct ThingMove
{
    TESObjectREFR* pThing{};
    TESObjectREFR* pFrom{};
    TESObjectREFR* pTo{};
    bool Inside{};
};

// The same people and places as in the other games. Only what's filled here too: an empty one can be on purpose. All of
// them or none. What the quest has put there already comes along, unless somebody has it or is about to.
void CorrectRoles(World& aWorld, TESQuest* apQuest, const Vector<QuestState::Role>& acRoles) noexcept
{
    if (!HasSharedRoles(apQuest) || acRoles.empty())
        return;

    const char* cpWhyNot = nullptr;
    Vector<RoleChange> changes;
    Vector<std::pair<BGSBaseAlias*, TESObjectREFR*>> own;
    for (void* pEntry : apQuest->aliases)
    {
        auto* pAlias = static_cast<BGSBaseAlias*>(pEntry);
        TESForm* pCurrent = pAlias ? GetRole(apQuest, pAlias) : nullptr;
        if (!pCurrent)
            continue;
        if (pCurrent->formID >= 0xFF000000)
        {
            if (!IsPlaceRole(pAlias) && OwnThing(pAlias).IsOne)
                own.push_back({pAlias, Cast<TESObjectREFR>(pCurrent)});
            else
                cpWhyNot = "someone only this game has is in it";
            continue;
        }
        const auto roleIt = std::find_if(acRoles.begin(), acRoles.end(), [pAlias](const QuestState::Role& acRole) { return acRole.Index == pAlias->aliasId; });
        if (!IsSharedRole(pCurrent) || roleIt == acRoles.end())
            continue;
        const uint32_t cTargetId = aWorld.GetModSystem().GetGameId(roleIt->Target);
        if (cTargetId == pCurrent->formID || cTargetId == PlayerCharacter::Get()->formID)
            continue;
        TESForm* pTarget = TESForm::GetById(cTargetId);
        if (!pTarget || (!IsPlaceRole(pAlias) && !Cast<TESObjectREFR>(pTarget)))
            cpWhyNot = "it isn't loaded here";
        changes.push_back({pAlias, pCurrent, pTarget});
    }
    if (changes.empty())
        return;

    Vector<ThingMove> moves;
    for (const auto& [pAlias, pThing] : own)
    {
        const OwnThing cOwn(pAlias);
        const auto changeIt = std::find_if(changes.begin(), changes.end(), [&cOwn](const RoleChange& acChange) { return acChange.pAlias->aliasId == cOwn.Where; });
        if (changeIt == changes.end() || cpWhyNot || !pThing || pThing->IsDeleted())
            continue;
        const auto* pHeldBy = static_cast<const ExtraReferenceHandle*>(pThing->extraData.GetByType(ExtraDataType::ReferenceHandle));
        const TESObjectREFR* pHolder = pHeldBy ? TESObjectREFR::GetByHandle(pHeldBy->handle) : nullptr;
        auto* pFrom = Cast<TESObjectREFR>(changeIt->pBefore);
        const auto& cMine = PlayerCharacter::Get()->position;
        const float cX = pThing->position.x - cMine.x, cY = pThing->position.y - cMine.y, cZ = pThing->position.z - cMine.z;
        constexpr float kNear = 1500.f;
        if (cOwn.Inside ? pHolder != pFrom : pHolder != nullptr)
            cpWhyNot = "what belongs to it was taken already";
        else if (!cOwn.Inside && pThing->GetNiNode() && Cast<Actor>(pThing))
            cpWhyNot = "someone who belongs to it is around already";
        else if (!cOwn.Inside && pThing->GetNiNode() && cX * cX + cY * cY + cZ * cZ < kNear * kNear)
            cpWhyNot = "the player stands in front of it";
        else
            moves.push_back({pThing, pFrom, Cast<TESObjectREFR>(changeIt->pTarget), cOwn.Inside});
    }

    for (const auto& [pAlias, pBefore, pTarget] : changes)
    {
        if (cpWhyNot)
        {
            spdlog::info("Quest {:X}: role {} is someone or something else here, leaving it: {}", apQuest->formID, pAlias->aliasId, cpWhyNot);
            continue;
        }
        spdlog::info("Quest {:X}: role {} goes from {:X} to {:X}", apQuest->formID, pAlias->aliasId, pBefore->formID, pTarget->formID);
        if (IsPlaceRole(pAlias))
        {
            PAPYRUS_FUNCTION(void, LocationAlias, ForceLocationTo, TESForm*);
            s_pForceLocationTo(pAlias, pTarget);
        }
        else
        {
            PAPYRUS_FUNCTION(void, ReferenceAlias, ForceRefTo, TESObjectREFR*);
            s_pForceRefTo(pAlias, Cast<TESObjectREFR>(pTarget));
        }
    }
    if (cpWhyNot)
        return;
    for (const ThingMove& move : moves)
    {
        spdlog::info("Quest {:X}: {:X} comes along {} {:X}", apQuest->formID, move.pThing->formID, move.Inside ? "into" : "to", move.pTo->formID);
        using ObjectReference = TESObjectREFR;
        // Both are done by the game a moment later, in its own time
        if (move.Inside)
        {
            PAPYRUS_FUNCTION(void, ObjectReference, RemoveItem, TESForm*, int32_t, bool, TESObjectREFR*);
            s_pRemoveItem(move.pFrom, move.pThing, 1, true, move.pTo);
        }
        else
        {
            PAPYRUS_FUNCTION(void, ObjectReference, MoveTo, TESObjectREFR*, float, float, float, bool);
            s_pMoveTo(move.pThing, move.pTo, 0.f, 0.f, 0.f, true);
        }
    }
}
} // namespace

namespace
{
// The lines in the player's journal, of all quests, the newest first. It shows the first one it finds of a quest.
struct JournalLine
{
    void* pItem;
    JournalLine* pNext;

    [[nodiscard]] TESQuest* GetQuest() const noexcept { return *reinterpret_cast<TESQuest**>(static_cast<uint8_t*>(pItem) + 0x18); }

    static JournalLine* GetFirst() noexcept
    {
        constexpr uint32_t kLines = 0x580; // 1.7.104, right before the objectives
        static_assert(offsetof(PlayerCharacter, objectives) == kLines + sizeof(JournalLine));
        return reinterpret_cast<JournalLine*>(reinterpret_cast<uint8_t*>(PlayerCharacter::Get()) + kLines);
    }
};

std::optional<uint16_t> GetStageOfLine(TESQuest* apQuest, const void* apItem) noexcept
{
    for (TESQuest::Stage* pStage : apQuest->stages)
    {
        if (!pStage)
            continue;
        for (const void* pItem : pStage->items)
        {
            if (pItem == apItem)
                return pStage->stageIndex;
        }
    }
    return std::nullopt;
}

void ReadJournal(TESQuest* apQuest, Vector<uint16_t>& aStages) noexcept
{
    for (const JournalLine* pLine = JournalLine::GetFirst(); pLine; pLine = pLine->pNext)
    {
        if (!pLine->pItem || pLine->GetQuest() != apQuest)
            continue;
        const auto cStage = GetStageOfLine(apQuest, pLine->pItem);
        if (cStage && std::find(aStages.begin(), aStages.end(), *cStage) == aStages.end())
            aStages.push_back(*cStage);
    }
    std::reverse(aStages.begin(), aStages.end());
}

// Stages can reach a game in another order than they happened, and what's missing comes after everything else
void SortJournal(TESQuest* apQuest, const Vector<uint16_t>& acOrder) noexcept
{
    std::vector<JournalLine*> lines;
    std::vector<std::pair<ptrdiff_t, void*>> items;
    for (JournalLine* pLine = JournalLine::GetFirst(); pLine; pLine = pLine->pNext)
    {
        if (!pLine->pItem || pLine->GetQuest() != apQuest)
            continue;
        const auto cStage = GetStageOfLine(apQuest, pLine->pItem);
        const auto cIt = cStage ? std::find(acOrder.begin(), acOrder.end(), *cStage) : acOrder.end();
        lines.push_back(pLine);
        items.push_back({cIt == acOrder.end() ? -1 : cIt - acOrder.begin(), pLine->pItem});
    }
    if (lines.empty())
        return;
    std::stable_sort(items.begin(), items.end(), [](const auto& acLeft, const auto& acRight) { return acLeft.first > acRight.first; });
    const bool cChanged = lines.front()->pItem != items.front().second;
    for (size_t i = 0; i < lines.size(); ++i)
        lines[i]->pItem = items[i].second;
    if (cChanged)
        spdlog::info("Quest {:X}: the last line in the journal is the one of stage {} now", apQuest->formID, GetStageOfLine(apQuest, lines.front()->pItem).value_or(0));
}
} // namespace

static void CollectRoles(World& aWorld, TESQuest* apQuest, bool aWithPlayer, Vector<QuestState::Role>& aRoles) noexcept
{
    if (!apQuest || !HasSharedRoles(apQuest))
        return;
    for (void* pEntry : apQuest->aliases)
    {
        auto* pAlias = static_cast<BGSBaseAlias*>(pEntry);
        const TESForm* pTarget = pAlias ? GetRole(apQuest, pAlias) : nullptr;
        GameId target{};
        if ((IsSharedRole(pTarget) || (aWithPlayer && pTarget && pTarget == PlayerCharacter::Get())) && aWorld.GetModSystem().GetServerModId(pTarget->formID, target))
            aRoles.push_back({static_cast<uint16_t>(pAlias->aliasId), target});
    }
}

// What the quest is about in the other games: for when it starts here, or it did a moment ago and picked for itself
static void FollowRoles(World& aWorld, TESQuest* apQuest, const Vector<QuestState::Role>& acRoles) noexcept
{
    if (acRoles.empty() || !HasSharedRoles(apQuest))
        return;
    bool filled = false;
    for (void* pEntry : apQuest->aliases)
        filled |= pEntry && GetRole(apQuest, static_cast<BGSBaseAlias*>(pEntry));
    if (filled && !apQuest->IsStopped())
    {
        if (!(apQuest->flags & (TESQuest::Completed | TESQuest::Failed)))
            CorrectRoles(aWorld, apQuest, acRoles);
        return;
    }
    std::vector<QuestPicks::Pick> picks;
    for (const QuestState::Role& role : acRoles)
    {
        if (const uint32_t cFormId = aWorld.GetModSystem().GetGameId(role.Target))
            picks.push_back({role.Index, cFormId});
    }
    QuestPicks::Expect(apQuest->formID, std::move(picks));
}

void QuestService::WatchScenes() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextSceneCheck || !m_world.GetTransport().IsOnline())
        return;
    m_nextSceneCheck = cNow + 5s;

    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Map<uint32_t, WatchedScene> watched;
    for (TESQuest* pQuest : ModManager::Get()->quests)
    {
        if (!pQuest || pQuest->IsStopped())
            continue;
        for (BGSScene* pScene : pQuest->scenes)
        {
            if (!pScene || !pScene->isPlaying || pScene->currentPhaseIndex >= pScene->phases.length)
                continue;

            String actors;
            bool here = false;
            for (const uint32_t alias : pScene->actorIds)
            {
                TESObjectREFR* pRef = pQuest->GetAliasedRef(alias);
                Actor* pActor = Cast<Actor>(pRef);
                if (!pActor || pActor == pPlayer)
                    continue;
                here |= pActor->GetNiNode() != nullptr;
                const auto& cPos = pActor->position;
                actors += spdlog::fmt_lib::format(
                    " [{} {:X} {}{} at {:.0f} {:.0f} {:.0f}]", alias, pActor->formID, pActor->GetExtension()->IsRemote() ? "remote" : "local", pActor->GetNiNode() ? "" : " not loaded", cPos.x, cPos.y,
                    cPos.z);
            }
            if (!here)
                continue;

            WatchedScene entry{pScene->currentPhaseIndex, cNow, false};
            if (const auto it = m_watchedScenes.find(pScene->formID); it != m_watchedScenes.end() && it->second.Phase == entry.Phase)
                entry = it->second;
            if (!entry.Reported && cNow - entry.Since > 40s)
            {
                entry.Reported = true;
                String actions;
                for (BGSSceneAction* pAction : pScene->actions)
                {
                    if (pAction && pAction->IsInPhase(entry.Phase))
                        actions += spdlog::fmt_lib::format(" [{} type {} alias {} {}]", pAction->GetIndex(), static_cast<uint32_t>(pAction->GetType()), pAction->actorId, pAction->IsComplete() ? "complete" : pAction->IsRunning() ? "running" : "waiting");
                }
                const BGSScenePhase* pPhase = pScene->phases[entry.Phase];
                spdlog::warn(
                    "Scene {:X} of quest {:X} stage {} hasn't moved for 40 seconds: phase {}{}, actions:{}, actors:{}, player at {:.0f} {:.0f} {:.0f}", pScene->formID, pQuest->formID, pQuest->currentStage, entry.Phase,
                    pPhase && pPhase->HasCompletionConditions() ? " with conditions" : "", actions, actors, pPlayer->position.x, pPlayer->position.y, pPlayer->position.z);
            }
            watched[pScene->formID] = entry;
        }
    }
    m_watchedScenes = std::move(watched);
}

void QuestService::SendReports() noexcept
{
    if (m_reportAt.empty() || !m_world.GetTransport().IsOnline())
        return;

    const auto cNow = std::chrono::steady_clock::now();
    const auto dueIt = std::find_if(m_reportAt.begin(), m_reportAt.end(), [cNow](const auto& acEntry) { return acEntry.second <= cNow; });
    if (dueIt == m_reportAt.end())
        return;
    const uint32_t cFormId = dueIt->first;
    m_reportAt.erase(dueIt);

    if (cFormId == 0)
    {
        if (!std::exchange(m_reportAll, false))
            return;
        auto at = cNow;
        for (TESQuest* pQuest : ModManager::Get()->quests)
        {
            if (pQuest && !pQuest->IsStopped() && !IsNonSyncableQuest(pQuest) && GetSharedType(pQuest) != TESQuest::Type::None && !m_reportAt.contains(pQuest->formID))
                m_reportAt[pQuest->formID] = at += 100ms;
        }
        return;
    }

    if (m_heldStages.contains(cFormId))
    {
        ReportSoon(cFormId); // stages are waiting for a scene here
        return;
    }
    TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(cFormId));
    if (!pQuest || IsNonSyncableQuest(pQuest) || GetSharedType(pQuest) == TESQuest::Type::None)
        return;

    RequestQuestState request{};
    QuestState& state = request.State;
    if (!m_world.GetModSystem().GetServerModId(cFormId, state.Id))
        return;
    state.QuestType = static_cast<uint8_t>(GetSharedType(pQuest));
    state.Running = !pQuest->IsStopped();
    state.Completed = pQuest->flags & (TESQuest::Completed | TESQuest::Failed);
    for (TESQuest::Stage* pStage : pQuest->stages)
    {
        if (pStage && pStage->IsDone())
            state.Stages.push_back(pStage->stageIndex);
    }
    for (const TESQuest::Objective* pObjective : pQuest->objectives)
    {
        if (pObjective && pObjective->state)
            state.Objectives.push_back({pObjective->stageId, pObjective->state});
    }
    if (state.Running)
        CollectRoles(m_world, pQuest, false, state.Roles);
    ReadJournal(pQuest, state.Journal);
    m_world.GetTransport().Send(request);
}

void QuestService::OnQuestState(const NotifyQuestState& acMessage) noexcept
{
    const QuestState& cState = acMessage.State;
    const uint32_t cFormId = m_world.GetModSystem().GetGameId(cState.Id);
    TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(cFormId));
    if (!pQuest || IsNonSyncableQuest(pQuest))
        return;
    if (acMessage.JournalOnly)
    {
        QueueMainLoopTask([cFormId, cOrder = cState.Stages]() {
            if (TESQuest* pSorted = Cast<TESQuest>(TESForm::GetById(cFormId)))
                SortJournal(pSorted, cOrder);
        });
        return;
    }
    if (std::any_of(cState.Stages.begin(), cState.Stages.end(), [pQuest](const uint16_t aStage) { return aStage && !pQuest->IsStageReached(aStage); }))
        OwnNature::OnRemoteStage(cFormId);
    if (pQuest->IsStopped())
    {
        if (cState.Running)
        {
            spdlog::info("Quest {:X} runs for the others, starting it", cFormId);
            ScopedQuestOverride _;
            SceneLocks::OnRemoteStage(m_world);
            m_startedForOthers[cFormId] = std::chrono::steady_clock::now();
            FollowRoles(m_world, pQuest, cState.Roles);
            bool started = false;
            pQuest->EnsureQuestStarted(started, true);
            ReportSoon(cFormId);
        }
        else if (!cState.Stages.empty() && !(pQuest->flags & (TESQuest::Completed | TESQuest::Failed)) && !pQuest->IsStageReached(cState.Stages.back()))
        {
            // The saved world is from before it was done. It stops with the next report, if it doesn't by itself.
            spdlog::info("Quest {:X} was done after this world was saved, catching up with {} stages", cFormId, cState.Stages.size());
            ScopedQuestOverride _;
            SceneLocks::OnRemoteStage(m_world);
            for (const uint16_t cStage : cState.Stages)
                pQuest->ScriptSetStage(cStage);
            ReportSoon(cFormId);
        }
        return;
    }

    Vector<uint16_t> missing;
    for (const uint16_t cStage : cState.Stages)
    {
        if (cStage && !pQuest->IsStageReached(cStage))
            missing.push_back(cStage);
    }

    if (!cState.Running)
    {
        spdlog::info("Quest {:X} is over, catching up with {} stages", cFormId, missing.size());
        ScopedQuestOverride _;
        SceneLocks::OnRemoteStage(m_world);
        for (const uint16_t cStage : missing)
            pQuest->ScriptSetStage(cStage);
        StopQuest(cFormId);
        return;
    }
    if (pQuest->flags & (TESQuest::Completed | TESQuest::Failed))
        return;

    CorrectRoles(m_world, pQuest, cState.Roles);

    if (!missing.empty())
    {
        spdlog::info("Quest {:X} is behind here, catching up with {} stages", cFormId, missing.size());
        for (const uint16_t cStage : missing)
        {
            NotifyQuestUpdate update{};
            update.Id = cState.Id;
            update.Stage = cStage;
            update.Status = NotifyQuestUpdate::StageUpdate;
            update.ClientQuestType = cState.QuestType;
            OnQuestUpdate(update);
        }
        ReportSoon(cFormId); // the stages' own scripts come first, then the journal
        return;
    }

    for (const QuestState::Objective& objective : cState.Objectives)
    {
        for (const TESQuest::Objective* pObjective : pQuest->objectives)
        {
            if (!pObjective || pObjective->stageId != objective.Index || objective.GetRank() <= QuestState::Objective{objective.Index, pObjective->state}.GetRank())
                continue;
            spdlog::info("Quest {:X}: objective {} goes from {} to {}", cFormId, objective.Index, pObjective->state, objective.State);
            pQuest->SetObjectiveState(objective.Index, objective.State);
            break;
        }
    }
    ReportSoon(cFormId);
}

void QuestService::NotifyOverlayOfQuestUpdate(uint32_t aFormId) noexcept
{
    if (!m_world.GetTransport().IsOnline())
        return;

    // Nobody around to party with, or the invite toast already prompts the player to join one.
    const auto remotePlayerView = m_world.view<PlayerComponent, RemoteComponent>();
    if (m_world.GetPartyService().HasPendingInvitations() || remotePlayerView.begin() == remotePlayerView.end())
        return;

    TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(aFormId));
    if (!pQuest || IsNonSyncableQuest(pQuest))
        return;

    // Hidden background quests and minor misc tasks are too noisy to prompt about
    if (pQuest->type == TESQuest::Type::None || pQuest->type == TESQuest::Type::Miscellaneous)
        return;

    m_world.GetOverlayService().GetOverlayApp()->ExecuteAsync("questUpdated");
}

bool QuestService::StopQuest(uint32_t aformId)
{
    TESQuest* pQuest = Cast<TESQuest>(TESForm::GetById(aformId));
    if (pQuest)
    {
        pQuest->SetActive(false);
        pQuest->SetStopped();
        return true;
    }

    return false;
}

static constexpr std::array kNonSyncableQuestIds = std::to_array<uint32_t>({
    0x2BA16,   // Werewolf transformation quest
    0x20071D0, // Vampire transformation quest
    0x3AC44,   // MS13BleakFallsBarrowLeverScene
    // 0xFE014801,  // Unknown dynamic ID, kept as note, maybe lookup correct ID this game?
    0xF2593, // Skill experience quest
    // Each player's own business
    0x10D9F4, // JailQuest: serving a sentence
    0x105A60, // TutorialEnchanting
    0x10557C, // TutorialAlchemy
    0x105385, // TutorialBlacksmithing
    0xDBA41, // DialogueTutorial
    0x4B869, // WIGamesHideAndSeek: games with children
    0xAE004, // WIGamesTag
    0x21382, // RelationshipMarriageFIN: being married
    0x750BA, // DialogueFollower: followers
    0x74793, // RelationshipMarriage: courting
    0x3004291, // BYOHRelationshipAdoptable: adoption
    0x201909F, // DLC1VampireTutorial
    0x200697C, // DLC1Surgery
    // Being a vampire or a werewolf, see OwnNature
    0xEAFD5,   // PlayerVampireQuest: hunger, and getting cured
    0xF6090,   // PlayerWerewolfCureQuest
    0xAEBFE,   // C03Rampage: the first time as a werewolf, for whoever drinks the blood
    0x200588C, // DLC1VampireTurn
    0x2014CB9, // DLC1VampireFeedBystander
    0x2008E3B, // DLC1VampireSleep
    0x20071D2, // DLC1VampireLordTracking
    0x5C625,   // VC01, Rising at Dawn: a cure for whoever asks for it
    0xAD7AD,   // WICommentDiseased
});

bool QuestService::IsNonSyncableQuest(TESQuest* apQuest)
{
    // Quests with no quest stages are never synced. Most TESQues::Type:: quests should
    // be synced, including Type::None and Type::Miscellaneous, but there are a few
    // known exceptions that should be excluded that are in the table.
    return    apQuest->stages.Empty() 
           || std::find(kNonSyncableQuestIds.begin(), kNonSyncableQuestIds.end(), apQuest->formID) != kNonSyncableQuestIds.end();
}

void QuestService::DebugDumpQuests()
{
    auto& quests = ModManager::Get()->quests;
    for (TESQuest* pQuest : quests)
        spdlog::info("{:X}|{}|{}|{}", pQuest->formID, (uint8_t)pQuest->type, pQuest->priority, pQuest->idName.AsAscii());
}
