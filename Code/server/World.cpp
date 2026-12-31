#include <World.h>
#include <Components.h>

#include <Services/CharacterService.h>
#include <Services/ObjectService.h>
#include <Services/QuestService.h>
#include <Services/ServerListService.h>
#include <Services/ActorValueService.h>
#include <Services/InventoryService.h>
#include <Services/MagicService.h>
#include <Services/OverlayService.h>
#include <Services/CommandService.h>
#include <Services/StringCacheService.h>
#include <Services/CombatService.h>
#include <Services/RuinService.h>
#include <Services/ShackleService.h>
#include <Services/PrisonService.h>
#include <Services/SpecialAttackService.h>
#include <Services/BrawlService.h>
#include <Services/TakedownService.h>
#include <Services/RelicService.h>
#include <Services/WeatherService.h>
#include <Services/ScriptService.h>
#include <Services/MapService.h>
#include <Services/WorldStoreService.h>
#include <Services/WorldMemoryService.h>
#include <Services/DragonbornService.h>
#include <Services/HandsService.h>
#include <Services/NpcTalkService.h>
#include <Services/AroundService.h>
#include <Services/GoreService.h>
#include <Services/ExecutionService.h>
#include <Services/BattleService.h>
#include <Services/SquadService.h>

#include <es_loader/ESLoader.h>

World::World()
{
    ctx().emplace<CharacterService>(*this, m_dispatcher);
    ctx().emplace<PlayerService>(*this, m_dispatcher);
    ctx().emplace<CalendarService>(*this, m_dispatcher);
    ctx().emplace<ObjectService>(*this, m_dispatcher);
    ctx().emplace<ModsComponent>();
    ctx().emplace<ServerListService>(*this, m_dispatcher);
    ctx().emplace<QuestService>(*this, m_dispatcher);
    ctx().emplace<PartyService>(*this, m_dispatcher);
    ctx().emplace<ActorValueService>(*this, m_dispatcher);
    ctx().emplace<InventoryService>(*this, m_dispatcher);
    ctx().emplace<MagicService>(*this, m_dispatcher);
    ctx().emplace<OverlayService>(*this, m_dispatcher);
    ctx().emplace<CommandService>(*this, m_dispatcher);
    ctx().emplace<StringCacheService>(*this, m_dispatcher);
    ctx().emplace<CombatService>(*this, m_dispatcher);
    ctx().emplace<ShackleService>(*this, m_dispatcher);
    ctx().emplace<PrisonService>(*this, m_dispatcher);
    ctx().emplace<GoreService>(*this, m_dispatcher);
    ctx().emplace<ExecutionService>(*this, m_dispatcher);
    ctx().emplace<SpecialAttackService>(*this, m_dispatcher);
    ctx().emplace<BrawlService>(*this, m_dispatcher);
    ctx().emplace<TakedownService>(*this, m_dispatcher);
    ctx().emplace<RelicService>(*this, m_dispatcher);
    ctx().emplace<WeatherService>(*this, m_dispatcher);
    ctx().emplace<MapService>(*this, m_dispatcher);
    ctx().emplace<WorldStoreService>(*this, m_dispatcher);
    ctx().emplace<WorldMemoryService>(*this, m_dispatcher);
    ctx().emplace<HandsService>(*this, m_dispatcher);
    ctx().emplace<NpcTalkService>(*this, m_dispatcher);
    ctx().emplace<DragonbornService>(*this, m_dispatcher);
    ctx().emplace<BattleService>(*this, m_dispatcher);
    ctx().emplace<SquadService>(*this, m_dispatcher);
    ctx().emplace<RuinService>(*this, m_dispatcher);
    ctx().emplace<AroundService>(*this, m_dispatcher);

    ESLoader::ESLoader loader;
    // emplace loaded mods into modscomponent.
    m_recordCollection = loader.BuildRecordCollection();
    for (const auto& it : loader.GetLoadOrder())
    {
        ctx().emplace<ModsComponent>().AddServerMod(it);
    }

    // late initialize the ScriptService to ensure all components are valid
    m_pScriptService = TiltedPhoques::MakeUnique<ScriptService>(*this, m_dispatcher);
}

World::~World()
{
    m_pScriptService.reset();
}
