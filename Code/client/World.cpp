#include <TiltedOnlinePCH.h>

#include "World.h"

#include <Services/DiscoveryService.h>
#include <Services/InputService.h>
#include <Services/TransportService.h>
#include <Services/RunnerService.h>
#include <Services/ImguiService.h>
#include <Services/PapyrusService.h>
#include <Services/DiscordService.h>
#include <Services/ObjectService.h>
#include <Services/ModEffectService.h>
#include <Services/QuestService.h>
#include <Services/ActorValueService.h>
#include <Services/InventoryService.h>
#include <Services/MagicService.h>
#include <Services/CommandService.h>
#include <Services/CalendarService.h>
#include <Services/StringCacheService.h>
#include <Services/PlayerService.h>
#include <Services/CombatService.h>
#include <Services/WeatherService.h>
#include <Services/MapService.h>
#include <Services/SharedWorldService.h>
#include <Services/SharedMapService.h>
#include <Services/WorldActorsService.h>
#include <Services/WorldMarksService.h>
#include <Services/WorldDropsService.h>
#include <Services/WorldAreaService.h>
#include <Services/UpdateService.h>
#include <Services/DragonbornService.h>
#include <Services/HandsService.h>
#include <Services/BattleService.h>
#include <Services/GateService.h>
#include <Services/TerritoryService.h>
#include <Services/CompassService.h>
#include <Services/AroundService.h>
#include <Services/CityFloorService.h>
#include <Services/CombatMovesService.h>
#include <Services/NpcMovesService.h>
#include <Services/RiderService.h>
#include <Services/RuinService.h>
#include <Services/ShackleService.h>
#include <Services/PrisonService.h>
#include <Services/SpecialAttackService.h>
#include <Services/BrawlService.h>
#include <Services/TakedownService.h>
#include <Services/GoreService.h>
#include <Services/ExecutionService.h>
#include <Services/NpcTalkService.h>
#include <Services/NpcWatchService.h>
#include <Services/OwnCrimesService.h>
#include <Services/VoiceService.h>

#include <Events/PreUpdateEvent.h>
#include <Events/UpdateEvent.h>

#include <ModCompat/BehaviorVar.h>  

World::World()
    : m_runner(m_dispatcher)
    , m_transport(*this, m_dispatcher)
    , m_modSystem(m_dispatcher)
    , m_lastFrameTime{std::chrono::high_resolution_clock::now()}
{
    ctx().emplace<ImguiService>();
    ctx().emplace<DiscoveryService>(*this, m_dispatcher);
    ctx().emplace<OverlayService>(*this, m_transport, m_dispatcher);
    ctx().emplace<InputService>(ctx().at<OverlayService>());
    ctx().emplace<CharacterService>(*this, m_dispatcher, m_transport);
    ctx().emplace<DebugService>(m_dispatcher, *this, m_transport, ctx().at<ImguiService>());
    ctx().emplace<PapyrusService>(m_dispatcher);
    ctx().emplace<DiscordService>(m_dispatcher);
    ctx().emplace<ObjectService>(*this, m_dispatcher, m_transport);
    ctx().emplace<ModEffectService>(*this, m_dispatcher, m_transport);
    ctx().emplace<CalendarService>(*this, m_dispatcher, m_transport);
    ctx().emplace<QuestService>(*this, m_dispatcher);
    ctx().emplace<PartyService>(*this, m_dispatcher, m_transport);
    ctx().emplace<ActorValueService>(*this, m_dispatcher, m_transport);
    ctx().emplace<InventoryService>(*this, m_dispatcher, m_transport);
    ctx().emplace<MagicService>(*this, m_dispatcher, m_transport);
    ctx().emplace<CommandService>(*this, m_transport, m_dispatcher);
    ctx().emplace<PlayerService>(*this, m_dispatcher, m_transport);
    ctx().emplace<StringCacheService>(m_dispatcher);
    ctx().emplace<CombatService>(*this, m_transport, m_dispatcher);
    ctx().emplace<CombatMovesService>(*this, m_dispatcher, m_transport);
    ctx().emplace<GoreService>(*this, m_dispatcher, m_transport);
    ctx().emplace<ExecutionService>(*this, m_dispatcher, m_transport);
    ctx().emplace<SpecialAttackService>(*this, m_dispatcher, m_transport, ctx().at<ImguiService>());
    ctx().emplace<BrawlService>(*this, m_dispatcher, m_transport);
    ctx().emplace<TakedownService>(*this, m_dispatcher, m_transport);
    ctx().emplace<NpcMovesService>(*this, m_dispatcher, m_transport);
    ctx().emplace<RiderService>(*this, m_dispatcher, m_transport);
    ctx().emplace<RuinService>(*this, m_dispatcher, m_transport, ctx().at<ImguiService>());
    ctx().emplace<ShackleService>(*this, m_dispatcher, m_transport);
    ctx().emplace<PrisonService>(*this, m_dispatcher, m_transport);
    ctx().emplace<WeatherService>(*this, m_transport, m_dispatcher);
    ctx().emplace<MapService>(*this, m_dispatcher, m_transport);
    ctx().emplace<SharedWorldService>(*this, m_dispatcher, m_transport);
    ctx().emplace<SharedMapService>(*this, m_dispatcher, m_transport, ctx().at<ImguiService>());
    ctx().emplace<WorldActorsService>(*this, m_dispatcher, m_transport);
    ctx().emplace<WorldMarksService>(*this, m_dispatcher, m_transport);
    ctx().emplace<WorldDropsService>(*this, m_dispatcher, m_transport);
    ctx().emplace<WorldAreaService>(*this, m_dispatcher, m_transport);
    ctx().emplace<UpdateService>(m_dispatcher, m_transport, ctx().at<ImguiService>());
    ctx().emplace<OwnCrimesService>(*this, m_dispatcher, m_transport);
    ctx().emplace<NpcTalkService>(*this, m_dispatcher, m_transport, ctx().at<ImguiService>());
    ctx().emplace<DragonbornService>(*this, m_dispatcher, m_transport);
    ctx().emplace<HandsService>(*this, m_dispatcher, m_transport);
    ctx().emplace<GateService>(*this, m_dispatcher, m_transport, ctx().at<ImguiService>());
    ctx().emplace<BattleService>(*this, m_dispatcher, m_transport, ctx().at<ImguiService>());
    ctx().emplace<TerritoryService>(*this, m_dispatcher, m_transport, ctx().at<ImguiService>());
    ctx().emplace<CompassService>(*this, m_dispatcher, m_transport, ctx().at<ImguiService>());
    ctx().emplace<CityFloorService>(*this, m_dispatcher);
    ctx().emplace<AroundService>(*this, m_dispatcher, m_transport);
    ctx().emplace<NpcWatchService>(*this, m_dispatcher, m_transport); // after those it looks after
    ctx().emplace<VoiceService>(*this, m_dispatcher, m_transport, ctx().at<ImguiService>());

    BehaviorVar::Get()->Init();
}

World::~World() = default;

void World::Update() noexcept
{
    const auto cNow = std::chrono::high_resolution_clock::now();
    const auto cDelta = cNow - m_lastFrameTime;
    m_lastFrameTime = cNow;

    const auto cDeltaSeconds = std::chrono::duration_cast<std::chrono::duration<double>>(cDelta).count();

    m_dispatcher.trigger(PreUpdateEvent(cDeltaSeconds));

    // Force run this before so we get the tasks scheduled to run
    m_runner.OnUpdate(UpdateEvent(cDeltaSeconds));
    m_dispatcher.trigger(UpdateEvent(cDeltaSeconds));
}

RunnerService& World::GetRunner() noexcept
{
    return m_runner;
}

TransportService& World::GetTransport() noexcept
{
    return m_transport;
}

ModSystem& World::GetModSystem() noexcept
{
    return m_modSystem;
}

uint64_t World::GetTick() const noexcept
{
    return m_transport.GetClock().GetCurrentTick();
}

void World::Create() noexcept
{
    if (!entt::locator<World>::has_value())
    {
        entt::locator<World>::emplace();
    }
}

World& World::Get() noexcept
{
    return entt::locator<World>::value();
}
