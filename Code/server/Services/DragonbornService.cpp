#include <Services/BattleService.h>
#include <Services/DragonbornService.h>
#include <Services/HandsService.h>
#include <Services/NpcTalkService.h>
#include <Services/ShackleService.h>
#include <Services/SquadService.h>
#include <Services/WorldMemoryService.h>
#include <Services/WorldStoreService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/CharacterRemoveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/NotifyBlessing.h>
#include <Messages/NotifyHealthChangeBroadcast.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/NotifyLetter.h>
#include <Messages/NotifyLockChange.h>
#include <Messages/NotifyMapUpdate.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/NotifyStep.h>
#include <Messages/PlayerRespawnRequest.h>
#include <Messages/RequestActionEvents.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/RequestEquipmentChanges.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/RequestQuestRewards.h>
#include <Messages/RequestSoul.h>
#include <Messages/SpellCastRequest.h>
#include <Messages/TeleportCommandResponse.h>
#include <Setting.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <httplib.h>
#include <sstream>
#include <thread>

namespace
{
Console::Setting bTripwires{"TalkingNpcs:bTripwires", "NPCs who hate somebody string cords over their way. Whoever walks into one falls", true};
Console::Setting bDragonborn{"TalkingNpcs:bDragonborn", "The Dragonborn lives in the world by himself, with his own mind", false};
Console::StringSetting sBuilder{"TalkingNpcs:sDragonbornBuilder", "The character he sends his ideas to", ""};

Console::Setting bWingsEveryDeath{"TalkingNpcs:bDragonbornWingsEveryDeath", "The Dragonborn comes back with wings and seven days of wrath after every death. Off: only after his first", false};
Console::Setting bForgivesInWrath{"TalkingNpcs:bDragonbornForgivesInWrath", "Whoever asks the Dragonborn for forgiveness can get it during his seven days of wrath too", true};

Console::Setting bQuests{"TalkingNpcs:bDragonbornQuests", "The Dragonborn does a quest of his own every week, and what he gets done in it counts for everybody", false};

constexpr auto kEvery = std::chrono::seconds(2);
const std::string kPlugin = "TogetherDragonborn.esp";
constexpr uint32_t kBody = 0x801, kMarker = 0x802, kFirstLetter = 0x820, kLetters = 30;

// Which book a letter is written in: his own, one from anybody else (from 1000000 on), or a diary (from 2000000 on)
uint32_t BookOf(uint32_t aLetter) noexcept
{
    return aLetter >= 2000000 ? 0x940 + aLetter % 10 : aLetter >= 1000000 ? 0x920 + aLetter % kLetters : kFirstLetter + aLetter % kLetters;
}
const std::string kHome = "TogetherDragonbornHome.esp";
constexpr uint32_t kOnShelf = 0x840, kCopies = 0x860, kBooks = 24; // what he wrote himself: the book in his hall, and the same one to give away
constexpr uint32_t kTradeChest = 0x5031; // whoever wants to trade lays their goods in there
constexpr uint32_t kLibraryDoor = 0x2022, kLibraryKey = 0x2030, kLootDoor = 0x2024, kChest = 0xD10; // the key to the loot room, 2031, stays with him
constexpr uint8_t kHardest = 255, kHard = 75; // 255: no pick opens it, only the key
constexpr auto kOpenFor = std::chrono::seconds(30), kChestOpenFor = std::chrono::seconds(120);
constexpr size_t kMostMoved = 500;
constexpr uint32_t kMadeInGame = 0xFFFFFFFF; // home-made potions, they are something else in every game
constexpr size_t kNews = 60, kLongest = 300; // of what he sees and hears between two questions
constexpr float kAround = 9000.f;            // whom he looks at when he hunts
constexpr size_t kMostAround = 40;
constexpr float kSees = 2800.f; // 40 metres
constexpr size_t kMostSeen = 16;
constexpr float kFellsWithin = 1500.f;
// What he has with him besides what he wears, and how many of each. Said by the helper every time, it only counts in the moment he dies
std::vector<std::pair<GameId, int32_t>> s_carries;
constexpr size_t kMostRaiders = 8;
constexpr uint64_t kToldAway = ~0ull;
constexpr auto kSlainFor = std::chrono::minutes(30);

std::vector<std::string> Split(const std::string& acText, char aBy) noexcept
{
    std::vector<std::string> parts;
    std::stringstream stream(acText);
    for (std::string part; std::getline(stream, part, aBy);)
        parts.push_back(part);
    return parts;
}

std::string Lower(std::string aText) noexcept
{
    std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return aText;
}

// Line ends travel as \n in two characters, in the answer and in the file
std::string Unescape(std::string aText) noexcept
{
    for (size_t at = 0; (at = aText.find("\\n", at)) != std::string::npos; ++at)
        aText.replace(at, 2, "\n");
    return aText;
}

std::string NameOf(const Player* apPlayer) noexcept
{
    std::string name(apPlayer->GetUsername().c_str(), apPlayer->GetUsername().size());
    std::replace(name.begin(), name.end(), '\t', ' ');
    return name;
}
} // namespace

DragonbornService::DragonbornService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&DragonbornService::OnUpdate>(this);
    m_deathConnection = aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&DragonbornService::OnDeath>(this);
    m_respawnConnection = aDispatcher.sink<PacketEvent<PlayerRespawnRequest>>().connect<&DragonbornService::OnRespawn>(this);
    m_spellConnection = aDispatcher.sink<PacketEvent<SpellCastRequest>>().connect<&DragonbornService::OnSpellCast>(this);
    m_equipConnection = aDispatcher.sink<PacketEvent<RequestEquipmentChanges>>().connect<&DragonbornService::OnEquip>(this);
    m_soulConnection = aDispatcher.sink<PacketEvent<RequestSoul>>().connect<&DragonbornService::OnSoul>(this);
    m_actionConnection = aDispatcher.sink<PacketEvent<RequestActionEvents>>().connect<&DragonbornService::OnActions>(this);
    m_itemConnection = aDispatcher.sink<PacketEvent<RequestInventoryChanges>>().connect<&DragonbornService::OnItemMoved>(this);
    m_lockConnection = aDispatcher.sink<PacketEvent<LockChangeRequest>>().connect<&DragonbornService::OnLock>(this);
    m_jailedConnection = aDispatcher.sink<JailedEvent>().connect<&DragonbornService::OnJailed>(this);
}

bool DragonbornService::IsHim(const std::string& acPlugin, uint32_t aBaseId) noexcept
{
    return aBaseId == kBody && Lower(acPlugin) == Lower(kPlugin);
}

bool DragonbornService::IsHisDoor(const std::string& acPlugin, uint32_t aBaseId) noexcept
{
    return (aBaseId == kLibraryDoor || aBaseId == kLootDoor || aBaseId == kChest) && Lower(acPlugin) == Lower(kHome);
}

std::string DragonbornService::TextOf(const GameId& acId) const noexcept
{
    std::string mod;
    return acId && WorldFiles::ModIdToName(m_world, acId.ModId, mod) ? fmt::format("{}|{:X}", mod, acId.BaseId) : std::string();
}

GameId DragonbornService::IdOf(const std::string& acText) const noexcept
{
    const auto cBar = acText.find('|');
    uint32_t modId = 0;
    if (cBar == std::string::npos || !WorldFiles::ModNameToId(m_world, acText.substr(0, cBar), modId))
        return {};
    return GameId(modId, static_cast<uint32_t>(std::strtoul(acText.c_str() + cBar + 1, nullptr, 16)));
}

std::optional<entt::entity> DragonbornService::FindBody() const noexcept
{
    const GameId cId = IdOf(fmt::format("{}|{:X}", kPlugin, kBody));
    if (!cId)
        return std::nullopt;
    for (const auto entity : m_world.view<FormIdComponent, CharacterComponent, MovementComponent, CellIdComponent, OwnerComponent>())
    {
        if (m_world.get<FormIdComponent>(entity).Id == cId)
            return entity;
    }
    return std::nullopt;
}

Player* DragonbornService::FindPlayer(const std::string& acName) const noexcept
{
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (NameOf(pPlayer) == acName)
            return pPlayer;
    }
    return nullptr;
}

// All of it lies with him, in every game
static void LayOut(World& aWorld, entt::entity aBody) noexcept
{
    if (!aWorld.all_of<InventoryComponent, OwnerComponent>(aBody))
        return;
    auto& content = aWorld.get<InventoryComponent>(aBody).Content;
    for (const auto& [cItem, cCount] : s_carries)
    {
        int32_t has = 0;
        for (const auto& entry : content.Entries)
            has += entry.BaseId == cItem ? entry.Count : 0;
        if (!cItem || has >= cCount)
            continue;
        Inventory::Entry entry{};
        entry.BaseId = cItem;
        entry.Count = cCount - has;
        content.AddOrRemoveEntry(entry);
        NotifyInventoryChanges notify{};
        notify.ServerId = World::ToInteger(aBody);
        notify.OwnershipEpoch = aWorld.get<OwnerComponent>(aBody).OwnershipEpoch;
        notify.Item = entry;
        if (!GameServer::Get()->SendToPlayersInRange(notify, aBody))
            spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
    }
    spdlog::info("The Dragonborn fell, {} kinds of things lie with him", s_carries.size());
    s_carries.clear();
}

void DragonbornService::OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    const auto cBody = FindBody();
    const auto cDead = static_cast<entt::entity>(packet.Id);
    if (const auto* pOwner = bDragonborn && packet.IsDead && packet.KillerId && m_world.valid(cDead) && (!cBody || *cBody != cDead) ? m_world.try_get<OwnerComponent>(cDead) : nullptr; pOwner && pOwner->IsCurrentOwner(acMessage.pPlayer, packet.OwnershipEpoch))
    {
        const auto* pDead = m_world.try_get<CharacterComponent>(cDead);
        if (!pDead || pDead->IsPlayer() || pDead->IsPlayerSummon())
            return;
        if (cBody && World::ToInteger(*cBody) == packet.KillerId && m_news.size() < kNews) // his own doing
            m_news.emplace_back("felled", WhoIs(cDead));
        for (const Player* pPlayer : m_world.GetPlayerManager())
        {
            if (!pPlayer->GetCharacter() || World::ToInteger(*pPlayer->GetCharacter()) != packet.KillerId)
                continue;
            m_slain[packet.Id] = std::chrono::steady_clock::now();
            See("slew", pPlayer, WhoIs(cDead) + ArmyOf(cDead));
        }
        return;
    }
    if (!packet.IsDead || !cBody || World::ToInteger(*cBody) != packet.Id || !m_world.get<OwnerComponent>(*cBody).IsCurrentOwner(acMessage.pPlayer, packet.OwnershipEpoch))
        return;
    m_killer.clear();
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (packet.KillerId && pPlayer->GetCharacter() && World::ToInteger(*pPlayer->GetCharacter()) == packet.KillerId)
            m_killer = NameOf(pPlayer);
    }
    LayOut(m_world, *cBody);
}

// With the death system a player who dies only falls down and never counts as dead, this is what comes after it
void DragonbornService::OnRespawn(const PacketEvent<PlayerRespawnRequest>& acMessage) noexcept
{
    if (bDragonborn && acMessage.pPlayer->GetCharacter())
        m_fell.push_back(NameOf(acMessage.pPlayer));
}

// The same thing over and over is one thing to him
void DragonbornService::See(const char* acpWhat, const Player* apPlayer, const std::string& acMore) noexcept
{
    if (!bDragonborn || m_news.size() >= kNews || acMore.empty() || !m_world.GetWorldStoreService().IsInWorld(apPlayer))
        return;
    std::pair<std::string, std::string> news{acpWhat, NameOf(apPlayer) + "\t" + acMore};
    if (std::find(m_news.begin(), m_news.end(), news) == m_news.end())
        m_news.push_back(std::move(news));
}

void DragonbornService::Hear(const Player* apPlayer, const std::string& acText) noexcept
{
    std::string text = acText.substr(0, kLongest);
    std::replace_if(text.begin(), text.end(), [](unsigned char c) { return c < 32; }, ' ');
    const auto cStart = text.find_first_not_of(' ');
    if (cStart != std::string::npos && !std::strchr("!/@#", text[cStart]))
        See("heard", apPlayer, text);
}

void DragonbornService::OnSpellCast(const PacketEvent<SpellCastRequest>& acMessage) noexcept
{
    const auto cCharacter = acMessage.pPlayer->GetCharacter();
    if (cCharacter && World::ToInteger(*cCharacter) == acMessage.Packet.CasterId)
        See("cast", acMessage.pPlayer, TextOf(acMessage.Packet.SpellFormId));
}

void DragonbornService::OnEquip(const PacketEvent<RequestEquipmentChanges>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    const auto cCharacter = acMessage.pPlayer->GetCharacter();
    if (cCharacter && World::ToInteger(*cCharacter) == packet.ServerId && !packet.Unequip && !packet.IsSpell && !packet.IsShout && !packet.IsAmmo)
        See("takes", acMessage.pPlayer, TextOf(packet.ItemId));
}

// Somebody for the helper: server id, their own form, what they were made from, where, how healthy
std::string DragonbornService::WhoIs(entt::entity aEntity) const noexcept
{
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    const auto* pMovement = m_world.try_get<MovementComponent>(aEntity);
    std::string base;
    if (pCharacter)
        base = TextOf(pCharacter->LeveledNpcPickId.Id ? pCharacter->LeveledNpcPickId.Id : pCharacter->BaseId.Id);
    float health = 100.f, most = 100.f;
    if (const auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity))
    {
        const auto& now = pValues->CurrentActorValues.ActorValuesList;
        const auto& all = pValues->CurrentActorValues.ActorMaxValuesList;
        if (const auto it = now.find(24); it != now.end())
            health = it->second;
        if (const auto it = all.find(24); it != all.end())
            most = it->second;
    }
    const glm::vec3 cPosition = pMovement ? static_cast<const glm::vec3&>(pMovement->Position) : glm::vec3{};
    return fmt::format("{}\t{}\t{}\t{:.0f}\t{:.0f}\t{:.0f}\t{:.0f}\t{:.0f}", World::ToInteger(aEntity), pForm ? TextOf(pForm->Id) : std::string(), base, cPosition.x, cPosition.y, cPosition.z, health, most);
}

// Behind who somebody is: what they were made from and on which side they are, when they came for a battle about a city (BattleService). Nothing for anybody else
std::string DragonbornService::ArmyOf(entt::entity aEntity) const noexcept
{
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    return pCharacter && pCharacter->SpawnTag.ModId == NotifySpawnEnemies::kBattleTag ? fmt::format("\t{}\t{}", TextOf(pCharacter->BaseId.Id), BattleService::IsDefender(pCharacter->SpawnTag) ? 1 : 0) : std::string();
}

void DragonbornService::OnSoul(const PacketEvent<RequestSoul>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    m_natures[acMessage.pPlayer->GetConnectionId()] = packet.Nature;
    if (packet.What == RequestSoul::kServed)
    {
        std::string town(packet.Told.c_str(), std::min<size_t>(packet.Told.size(), 60));
        std::replace_if(town.begin(), town.end(), [](unsigned char c) { return c < 32; }, ' ');
        spdlog::info("{} served their sentence, {}", NameOf(acMessage.pPlayer), town);
        See("served", acMessage.pPlayer, town);
        return;
    }
    static constexpr const char* s_kinds[] = {"", "stole", "pocketed", "struck", "spared", "yielded", "cornered"};
    if (packet.What == RequestSoul::kNature || (packet.What >= std::size(s_kinds) && packet.What != RequestSoul::kStepped))
        return;
    const auto cWho = static_cast<entt::entity>(packet.Who);
    if (packet.What == RequestSoul::kStepped)
    {
        Stepped(acMessage.pPlayer, packet.Who, std::string(packet.Told.c_str(), std::min<size_t>(packet.Told.size(), 24)));
        return;
    }
    const bool cIsKnown = packet.Who && m_world.valid(cWho) && m_world.all_of<CharacterComponent>(cWho);
    std::string line = std::string(s_kinds[packet.What]) + "\t" + (cIsKnown ? WhoIs(cWho) + (packet.What == RequestSoul::kStruck ? ArmyOf(cWho) : std::string()) : std::string());
    if (packet.What == RequestSoul::kCornered) // two seconds are too long now
    {
        const auto cBody = FindBody();
        if (!cBody || cWho != *cBody || m_world.get<OwnerComponent>(*cBody).GetOwner() != acMessage.pPlayer)
            return;
        m_next = {};
    }
    if (packet.What == RequestSoul::kYielded)
    {
        std::string told(packet.Told.c_str(), std::min<size_t>(packet.Told.size(), 120));
        std::replace_if(told.begin(), told.end(), [](unsigned char c) { return c < 32 && c != '\t'; }, ' ');
        if (!cIsKnown || std::count(told.begin(), told.end(), '\t') != 2)
            return;
        line += "\t" + told;
    }
    See("did", acMessage.pPlayer, line);
}

// Somebody struck, and he was there before the blow. Every other game hears it at once, his mind with the next question
void DragonbornService::Stepped(const Player* apMover, uint32_t aAgainst, const std::string& acTold) noexcept
{
    const auto cBody = FindBody();
    const auto cPart = Split(acTold, '\t');
    if (!cBody || cPart.size() < 2)
        return;
    Player* const pOwner = m_world.get<OwnerComponent>(*cBody).GetOwner();
    const bool cIsBared = std::strtoul(cPart[1].c_str(), nullptr, 10) == NotifyStep::kBares;
    if (!pOwner || cIsBared == (pOwner == apMover))
        return;
    NotifyStep notify{};
    notify.Against = aAgainst;
    notify.For = static_cast<uint32_t>(std::strtoul(cPart[0].c_str(), nullptr, 10));
    notify.How = static_cast<uint8_t>(std::strtoul(cPart[1].c_str(), nullptr, 10));
    const auto cIsSomebody = [this](uint32_t aId) { return m_world.valid(static_cast<entt::entity>(aId)) && m_world.all_of<CharacterComponent>(static_cast<entt::entity>(aId)); };
    const bool cIsLulled = notify.How == NotifyStep::kLulls;
    if (notify.How == NotifyStep::kDrill || (notify.How > NotifyStep::kRefused && !cIsLulled && !cIsBared && notify.How != NotifyStep::kCalled) || !cIsSomebody(aAgainst) || (notify.For && !cIsSomebody(notify.For)))
        return;
    if (cIsBared) // his own game doesn't move that animal
    {
        pOwner->Send(notify);
        return;
    }
    if (cIsLulled)
        notify.Lasts = NotifyStep::kSleeps;
    if (!GameServer::Get()->SendToPlayersInRange(notify, *cBody, apMover))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
    const auto cWho = [this](uint32_t aId)
    {
        for (const Player* pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer->GetCharacter() && World::ToInteger(*pPlayer->GetCharacter()) == aId)
                return "player;" + NameOf(pPlayer);
        }
        std::string who = WhoIs(static_cast<entt::entity>(aId));
        std::replace(who.begin(), who.end(), '\t', ';');
        return who;
    };
    if (m_news.size() < kNews)
        m_news.emplace_back("stepped", fmt::format("{}\t{}\t{}", notify.How, cWho(aAgainst), notify.For ? cWho(notify.For) : std::string()));
}

// Something the helper decided about him and an NPC near him or a player: they strike at him so that he learns by it, he holds out his hand to them, or they sit down at his table
void DragonbornService::Drill(const std::string& acWith, uint8_t aLasts, uint8_t aHow) const noexcept
{
    const auto cBody = FindBody();
    const Player* pPlayer = FindPlayer(acWith);
    const auto cWith = pPlayer ? pPlayer->GetCharacter() : BodyOf(acWith);
    if (!cBody || !cWith)
        return;
    NotifyStep notify{};
    notify.Against = World::ToInteger(*cWith);
    notify.How = aHow;
    notify.Lasts = aLasts;
    if (!GameServer::Get()->SendToPlayersInRange(notify, *cBody))
        spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
    spdlog::info("The Dragonborn {} {} for {} s", aHow == NotifyStep::kDrill ? "practises with" : aHow == NotifyStep::kSits ? "has at his table" : "holds out his empty hand to", acWith, aLasts);
}

// Anything off somebody whom a player killed, by whoever
// How often he strikes and how often the players do, to set him right by. Only counted, nothing else
void DragonbornService::OnActions(const PacketEvent<RequestActionEvents>& acMessage) noexcept
{
    constexpr uint32_t cBlows[] = {0x13004, 0x13005, 0x13383, 0x2E2F6, 0x2E2F7}; // left, right, a hard one with the right, the left, with both
    const auto cHe = FindBody();
    for (const auto& [id, actions] : acMessage.Packet.Actions)
    {
        const auto cWho = static_cast<entt::entity>(id);
        const bool cIsHe = cHe && *cHe == cWho;
        if (!cIsHe && (!acMessage.pPlayer->GetCharacter() || *acMessage.pPlayer->GetCharacter() != cWho))
            continue;
        for (const auto& action : actions)
            if (std::find(std::begin(cBlows), std::end(cBlows), action.ActionId) != std::end(cBlows))
                ++m_swings[cIsHe ? "Dragonborn" : NameOf(acMessage.pPlayer)];
    }
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextCount)
        return;
    m_nextCount = cNow + std::chrono::seconds(30);
    std::string text;
    for (const auto& [name, count] : m_swings)
        text += fmt::format("{}{} {}", text.empty() ? "" : ", ", name, count);
    if (!text.empty())
        spdlog::info("Blows in the last half minute: {}", text);
    m_swings.clear();
}

void DragonbornService::OnItemMoved(const PacketEvent<RequestInventoryChanges>& acMessage) noexcept
{
    if (acMessage.Packet.Item.Count < 0 && m_slain.count(acMessage.Packet.ServerId))
        See("took", acMessage.pPlayer, std::to_string(acMessage.Packet.ServerId));

    const auto& item = acMessage.Packet.Item;
    const auto cEntity = static_cast<entt::entity>(acMessage.Packet.ServerId);
    if (!m_chest || !item.Count || acMessage.Packet.OwnershipEpoch || !m_world.valid(cEntity) || !m_world.all_of<FormIdComponent, ObjectComponent, InventoryComponent>(cEntity) || m_world.get<FormIdComponent>(cEntity).Id != IdOf(fmt::format("{}|{:X}", kHome, kChest)))
        return;
    const std::string cItem = item.BaseId.ModId == kMadeInGame || m_world.GetWorldMemoryService().IsOwnBeacon(item.BaseId) ? std::string() : TextOf(item.BaseId);
    if (cItem.empty() || m_moved.size() >= kMostMoved)
        return;
    auto& lies = (*m_chest)[cItem];
    const int32_t cCount = std::max(item.Count, -lies); // two can reach for the same thing
    lies += cCount;
    if (!lies)
        m_chest->erase(cItem);
    if (!cCount)
        return;
    m_moved.push_back({++m_lastMoved, NameOf(acMessage.pPlayer), cItem, cCount});
    spdlog::info("{} {} {} of {} {} the Dragonborn's chest", m_moved.back().Player, cCount < 0 ? "takes" : "puts", std::abs(cCount), cItem, cCount < 0 ? "out of" : "into");
}

// The game shows what he owns: whatever isn't in there yet goes in, whatever he used up is taken out, for everybody in the house
void DragonbornService::FillChest() noexcept
{
    const GameId cChest = IdOf(fmt::format("{}|{:X}", kHome, kChest));
    if (!m_chest || !cChest)
        return;
    for (const auto entity : m_world.view<FormIdComponent, ObjectComponent, InventoryComponent>())
    {
        if (m_world.get<FormIdComponent>(entity).Id != cChest)
            continue;
        auto& content = m_world.get<InventoryComponent>(entity).Content;
        content.RemoveByFilter([](const Inventory::Entry& acEntry) { return acEntry.Count <= 0; });
        const auto change = [&](Inventory::Entry aItem, int32_t aCount)
        {
            aItem.Count = aCount;
            content.AddOrRemoveEntry(aItem);
            NotifyInventoryChanges notify{};
            notify.ServerId = World::ToInteger(entity);
            notify.Item = aItem;
            if (!GameServer::Get()->SendToPlayersInRange(notify, entity))
                spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
        };
        std::map<std::string, int32_t> missing = *m_chest;
        const auto cEntries = content.Entries;
        for (const auto& entry : cEntries)
        {
            const std::string cItem = entry.BaseId.ModId == kMadeInGame || m_world.GetWorldMemoryService().IsOwnBeacon(entry.BaseId) ? std::string() : TextOf(entry.BaseId);
            if (cItem.empty())
                continue;
            const auto cIt = missing.find(cItem);
            const int32_t cWanted = cIt != missing.end() ? cIt->second : 0;
            const int32_t cStays = std::min(entry.Count, cWanted);
            if (cIt != missing.end())
                cIt->second -= cStays;
            if (cStays < entry.Count)
                change(entry, cStays - entry.Count);
        }
        for (const auto& [item, count] : missing)
        {
            Inventory::Entry entry{};
            entry.BaseId = IdOf(item);
            if (entry.BaseId && count > 0)
                change(entry, count);
        }
        return;
    }
}

void DragonbornService::Arm(const std::string& acWhom, const std::string& acItem) noexcept
{
    const GameId cWhom = IdOf(acWhom), cItem = IdOf(acItem);
    if (!cWhom || !cItem || m_news.size() >= kNews)
        return;
    for (const auto entity : m_world.view<FormIdComponent, CharacterComponent, InventoryComponent, OwnerComponent>())
    {
        const auto& character = m_world.get<CharacterComponent>(entity);
        if (m_world.get<FormIdComponent>(entity).Id != cWhom || character.IsPlayer() || character.IsDead())
            continue;
        auto& content = m_world.get<InventoryComponent>(entity).Content;
        const bool cHasIt = std::any_of(content.Entries.begin(), content.Entries.end(), [&](const Inventory::Entry& acEntry) { return acEntry.BaseId == cItem && acEntry.Count > 0; });
        if (!cHasIt)
        {
            NotifyInventoryChanges notify{};
            notify.ServerId = World::ToInteger(entity);
            notify.OwnershipEpoch = m_world.get<OwnerComponent>(entity).OwnershipEpoch;
            notify.Item.BaseId = cItem;
            notify.Item.Count = 1;
            notify.Item.ExtraWorn = true; // each game puts it on them
            content.AddOrRemoveEntry(notify.Item);
            if (!GameServer::Get()->SendToPlayersInRange(notify, entity))
                spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
        }
        spdlog::info("The Dragonborn gives {} {}{}", acWhom, acItem, cHasIt ? ", they had one already" : "");
        m_news.emplace_back("armed", acWhom + "\t" + acItem);
        return;
    }
}

// What is his comes back to him, out of the bag of whoever carries it, in every game. The helper keeps what he has
void DragonbornService::TakeBack(uint32_t aServerId, const std::string& acItem, const std::string& acWhom) noexcept
{
    const GameId cItem = IdOf(acItem);
    bool isTaken = false;
    const auto cEntity = static_cast<entt::entity>(aServerId);
    if (!cItem || cItem.ModId != m_state.Body.ModId) // nothing but what comes out of his own plugin
        spdlog::warn("The Dragonborn can't take {}, it was never his", acItem);
    else if (acWhom.rfind("drop ", 0) == 0) // somebody laid it down
        isTaken = m_world.GetWorldMemoryService().TakeDrop(static_cast<uint32_t>(std::strtoul(acWhom.c_str() + 5, nullptr, 16)), acItem);
    else if (acWhom.rfind("chest ", 0) == 0) // or hid it. His own chest has its own way
    {
        const auto cBar = acWhom.find('|');
        const std::string cPlugin = cBar != std::string::npos ? Lower(acWhom.substr(6, cBar - 6)) : std::string();
        isTaken = !cPlugin.empty() && cPlugin != Lower(kHome) && m_world.GetWorldMemoryService().TakeFromChest(cPlugin, static_cast<uint32_t>(std::strtoul(acWhom.c_str() + cBar + 1, nullptr, 16)), acItem);
    }
    else if (!aServerId) // no game has them
    {
        const auto cBar = acWhom.find('|');
        isTaken = cBar != std::string::npos && m_world.GetWorldMemoryService().TakeFromFar(Lower(acWhom.substr(0, cBar)), static_cast<uint32_t>(std::strtoul(acWhom.c_str() + cBar + 1, nullptr, 16)), acItem);
    }
    else if (m_world.valid(cEntity) && m_world.all_of<CharacterComponent, InventoryComponent, OwnerComponent>(cEntity))
    {
        const auto* pForm = m_world.try_get<FormIdComponent>(cEntity);
        auto& content = m_world.get<InventoryComponent>(cEntity).Content;
        if (m_world.get<CharacterComponent>(cEntity).IsPlayer() || (pForm && Lower(TextOf(pForm->Id)) == Lower(acWhom))) // a number is given to somebody else later
        {
            const auto cEntries = content.Entries;
            for (auto entry : cEntries)
            {
                if (entry.BaseId != cItem || entry.Count <= 0)
                    continue;
                entry.Count = -entry.Count;
                content.AddOrRemoveEntry(entry);
                NotifyInventoryChanges notify{};
                notify.ServerId = aServerId;
                notify.OwnershipEpoch = m_world.get<OwnerComponent>(cEntity).OwnershipEpoch;
                notify.Item = entry;
                notify.Item.ExtraWorn = notify.Item.ExtraWornLeft = false; // off with it, whether they wear it or not
                if (!GameServer::Get()->SendToPlayersInRange(notify, cEntity))
                    spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
                isTaken = true;
            }
        }
    }
    spdlog::info("The Dragonborn takes {} back from {:X} {}: {}", acItem, aServerId, acWhom, isTaken ? "he has it" : "it isn't there");
}

// Whoever wouldn't give it back and lost the fight. Their own game says that they are dead, as after any other blow
void DragonbornService::Fell(uint32_t aServerId) const noexcept
{
    const auto cEntity = static_cast<entt::entity>(aServerId);
    const auto cBody = FindBody();
    if (!cBody || cEntity == *cBody || !m_world.valid(cEntity) || !m_world.all_of<CharacterComponent, FormIdComponent, MovementComponent>(cEntity) || !m_world.all_of<MovementComponent>(*cBody))
        return;
    const auto& character = m_world.get<CharacterComponent>(cEntity);
    const float cFar = glm::distance(static_cast<const glm::vec3&>(m_world.get<MovementComponent>(cEntity).Position), static_cast<const glm::vec3&>(m_world.get<MovementComponent>(*cBody).Position));
    if (character.IsPlayer() || character.IsDead() || cFar > kFellsWithin || m_world.GetWorldStoreService().IsInQuest(m_world.get<FormIdComponent>(cEntity).Id))
        return;
    NotifyHealthChangeBroadcast notify{};
    notify.Id = aServerId;
    notify.DeltaHealth = -100000.f;
    GameServer::Get()->SendToPlayersInRange(notify, cEntity);
    spdlog::info("{:X} {} falls by the Dragonborn's hand", aServerId, TextOf(m_world.get<FormIdComponent>(cEntity).Id));
}

void DragonbornService::MarkOnMap(NotifyMapUpdate& aMap) const noexcept
{
    if (!bDragonborn || !m_mark)
        return;
    NotifyMapUpdate::PlayerSpot spot{};
    spot.Name = "Dragonborn";
    spot.MapWorld = IdOf("Skyrim.esm|3C");
    spot.Position = *m_mark;
    spot.IsDragonborn = true;
    spot.IsDangerous = (m_state.Looks & NotifyDragonborn::kWrath) != 0; // his seven days
    if (spot.MapWorld)
        aMap.Players.push_back(std::move(spot));
}

void DragonbornService::Bless(const std::string& acName, uint8_t aWhat, const GameId& acWeather) const noexcept
{
    NotifyBlessing notify{};
    notify.What = aWhat;
    notify.Weather = acWeather;
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (m_world.GetWorldStoreService().IsInWorld(pPlayer) && (acName.empty() || NameOf(pPlayer) == acName))
            pPlayer->Send(notify);
    }
}

void DragonbornService::OnJailed(const JailedEvent& acEvent) noexcept
{
    const auto it = m_ledOff.find(World::ToInteger(acEvent.Who));
    if (it == m_ledOff.end())
        return;
    m_news.emplace_back("jailed", fmt::format("{}\t{}", it->second, acEvent.City));
    m_ledOff.erase(it);
}

void DragonbornService::OnUpdate(const UpdateEvent&) noexcept
{
    auto& store = m_world.GetWorldStoreService();
    const auto cPort = NpcTalkService::HelperPort();
    if (!bDragonborn || !cPort || !store.IsEnabled())
    {
        if (!m_told.empty()) // turned off while he stood somewhere
        {
            m_mode.clear();
            Tell();
            m_told.clear();
        }
        m_mark.reset();
        return;
    }

    std::deque<std::string> answers;
    {
        std::lock_guard _(m_inbox->Lock);
        answers.swap(m_inbox->Answers);
    }
    for (const auto& answer : answers)
    {
        Read(answer);
        Tell();
    }

    TearWires();
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_next)
        return;
    m_next = cNow + kEvery;
    LoadLetters();
    LockAgain();
    FillChest();
    for (auto it = m_slain.begin(); it != m_slain.end();)
        it = cNow - it->second > kSlainFor ? m_slain.erase(it) : std::next(it);
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (!store.IsInWorld(pPlayer) || !pPlayer->GetCharacter())
            continue;
        const std::string cName = NameOf(pPlayer);
        const auto* pCharacter = m_world.try_get<CharacterComponent>(*pPlayer->GetCharacter());
        if (pCharacter && pCharacter->IsDead() && m_dead.insert(cName).second)
            m_fell.push_back(cName);
        else if (pCharacter && !pCharacter->IsDead())
            m_dead.erase(cName);
        if (m_hasMail.insert(pPlayer->GetConnectionId()).second)
        {
            for (const auto& letter : m_letters) // friends can read them too when they are handed on
                SendLetter(pPlayer, letter, false);
            for (const auto& [place, book] : m_books)
                SendBook(pPlayer, book);
            if (!m_homeEdition.empty())
                pPlayer->Send(m_home);
        }
    }
    Send(cPort);
}

// In a thread of its own, one question at a time
void DragonbornService::Ask(std::shared_ptr<Inbox> apInbox, uint16_t aPort, std::string aBody) noexcept
{
    httplib::Client client("127.0.0.1", aPort);
    client.set_connection_timeout(2);
    client.set_read_timeout(20);
    const auto cResult = client.Post("/dragonborn", aBody, "application/x-www-form-urlencoded");
    std::lock_guard _(apInbox->Lock);
    apInbox->IsBusy = false;
    apInbox->HasFailed = !cResult || cResult->status != 200;
    if (!apInbox->HasFailed)
        apInbox->Answers.push_back(cResult->body);
}

void DragonbornService::Send(uint16_t aPort) noexcept
{
    {
        std::lock_guard _(m_inbox->Lock);
        if (m_inbox->IsBusy)
            return;
        m_inbox->IsBusy = true;
        if (!m_inbox->HasFailed) // what he was told last time he knows now, otherwise he's told again
        {
            m_fell.erase(m_fell.begin(), m_fell.begin() + m_askedFell);
            m_got.erase(m_got.begin(), m_got.begin() + m_askedGot);
            m_news.erase(m_news.begin(), m_news.begin() + m_askedNews);
        }
    }
    m_askedFell = m_fell.size();
    m_askedGot = m_got.size();
    m_askedNews = m_news.size();
    const auto& store = m_world.GetWorldStoreService();
    const auto& calendar = m_world.GetCalendarService();
    const auto [cDay, cMonth, cYear] = calendar.GetDate();
    const auto cWorld = store.WorldDir().u8string();
    httplib::Params params{{"world", std::string(cWorld.begin(), cWorld.end())}, {"days", fmt::format("{:.4f}", calendar.GetDays())}, {"day", std::to_string(cDay)}, {"month", std::to_string(cMonth + 1)}, {"dated", calendar.HasDate() ? "1" : "0"}, {"mail", "1"}, {"eats", "1"}, {"snaps", "1"}, {"builder", sBuilder.c_str()}, {"wings", bWingsEveryDeath ? "every" : "first"}, {"forgives", bForgivesInWrath ? "1" : "0"}, {"quests", bQuests ? "1" : "0"}};
    for (const auto& [who, pPlayer] : m_world.GetWorldMemoryService().AllFollowed()) // their own errands wait that long
        params.emplace("along", fmt::format("{}\t@{}", who, NameOf(pPlayer)));
    if (BattleService::RaisesWalls()) // then he may walk to the villages and raise their gates
        params.emplace("raises", "1");
    params.emplace("revives", "1"); // the line "revive" brings the dead back: plugin|id, all or city:name
    const auto where = [&](entt::entity aEntity)
    {
        const auto& cell = m_world.get<CellIdComponent>(aEntity);
        const auto& position = m_world.get<MovementComponent>(aEntity).Position;
        return fmt::format("{}\t{}\t{:.0f}\t{:.0f}\t{:.0f}", TextOf(cell.WorldSpaceId), TextOf(cell.Cell), position.x, position.y, position.z);
    };
    for (Player* pPlayer : m_world.GetPlayerManager()) // the weather, as the game that leads told it last
    {
        if (const auto* pParty = m_world.GetPartyService().GetPlayerParty(pPlayer); pParty && pParty->CachedWeather)
        {
            params.emplace("sky", TextOf(pParty->CachedWeather));
            break;
        }
    }
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (store.IsInWorld(pPlayer) && pPlayer->GetCharacter() && m_world.all_of<CellIdComponent, MovementComponent>(*pPlayer->GetCharacter()))
        {
            // Then how healthy they are, in percent, what they are, and whether they lie dead
            const auto cCharacter = *pPlayer->GetCharacter();
            float health = 100.f;
            if (const auto* pValues = m_world.try_get<ActorValuesComponent>(cCharacter))
            {
                const auto& now = pValues->CurrentActorValues.ActorValuesList;
                const auto& all = pValues->CurrentActorValues.ActorMaxValuesList;
                const auto cNowIt = now.find(24), cAllIt = all.find(24);
                if (cNowIt != now.end() && cAllIt != all.end() && cAllIt->second > 0.f)
                    health = std::clamp(cNowIt->second * 100.f / cAllIt->second, 0.f, 100.f);
            }
            const auto cNature = m_natures.find(pPlayer->GetConnectionId());
            params.emplace("player", fmt::format("{}\t{}\t{:.0f}\t{}\t{}", NameOf(pPlayer), where(cCharacter), health, cNature != m_natures.end() ? cNature->second : 0, m_dead.count(NameOf(pPlayer))));
        }
    }
    if (const auto cBody = FindBody())
    {
        const bool cIsDead = m_world.get<CharacterComponent>(*cBody).IsDead();
        float health = cIsDead ? 0.f : 600.f;
        if (const auto* pValues = m_world.try_get<ActorValuesComponent>(*cBody); pValues && !cIsDead)
        {
            if (const auto it = pValues->CurrentActorValues.ActorValuesList.find(24); it != pValues->CurrentActorValues.ActorValuesList.end())
                health = std::max(1.f, it->second);
        }
        params.emplace("body", fmt::format("{}\t{:.0f}\t{}\t{}", where(*cBody), health, m_mode == "hunt" ? 1 : 0, cIsDead ? m_killer : std::string()));
        if (m_state.Looks & NotifyDragonborn::kWrath && !cIsDead) // those around him, he knows by himself who of them is what
        {
            const auto& place = m_world.get<CellIdComponent>(*cBody);
            const glm::vec3 cHere = m_world.get<MovementComponent>(*cBody).Position;
            size_t count = 0;
            for (const auto entity : m_world.view<FormIdComponent, CharacterComponent, CellIdComponent, MovementComponent>())
            {
                const auto& character = m_world.get<CharacterComponent>(entity);
                const auto& cell = m_world.get<CellIdComponent>(entity);
                if (entity == *cBody || character.IsPlayer() || character.IsDead() || character.IsPlayerSummon() || cell.WorldSpaceId != place.WorldSpaceId || (!cell.WorldSpaceId && cell.Cell != place.Cell) ||
                    glm::distance(static_cast<const glm::vec3&>(m_world.get<MovementComponent>(entity).Position), cHere) > kAround || m_world.GetWorldStoreService().IsInQuest(m_world.get<FormIdComponent>(entity).Id))
                    continue;
                params.emplace("soul", WhoIs(entity));
                if (++count >= kMostAround)
                    break;
            }
        }
    }
    if (const auto cEyes = FindBody(); cEyes && !m_world.get<CharacterComponent>(*cEyes).IsDead()) // what he sees when he looks up
    {
        const auto& place = m_world.get<CellIdComponent>(*cEyes);
        const glm::vec3 cHere = m_world.get<MovementComponent>(*cEyes).Position;
        std::vector<std::pair<float, entt::entity>> sees;
        for (const auto entity : m_world.view<FormIdComponent, CharacterComponent, CellIdComponent, MovementComponent>())
        {
            const auto& cell = m_world.get<CellIdComponent>(entity);
            if (entity == *cEyes || m_world.get<CharacterComponent>(entity).IsPlayer() || cell.WorldSpaceId != place.WorldSpaceId || (!cell.WorldSpaceId && cell.Cell != place.Cell))
                continue;
            if (const float cFar = glm::distance(static_cast<const glm::vec3&>(m_world.get<MovementComponent>(entity).Position), cHere); cFar < kSees)
                sees.emplace_back(cFar, entity);
        }
        std::sort(sees.begin(), sees.end(), [](const auto& acLeft, const auto& acRight) { return acLeft.first < acRight.first; });
        for (size_t i = 0; i < std::min(sees.size(), kMostSeen); ++i)
        {
            const auto& character = m_world.get<CharacterComponent>(sees[i].second);
            params.emplace("near", WhoIs(sees[i].second) + "\t" + std::to_string((character.IsDead() ? 1 : 0) | (character.IsWeaponDrawn() ? 2 : 0)));
        }
    }
    // Who carries something that comes out of his plugin: he knows by himself what of it he misses
    params.emplace("claims", "2");
    params.emplace("flee", "1"); // nearly dead he can run
    params.emplace("imbues", "1"); // the games can put an enchantment into a piece somebody carries, and he can empty his chest for trade
    params.emplace("hands", "1"); // spells taken back while they are cast do no harm any more
    if (const auto cHim = FindBody())
        params.emplace("holding", m_world.ctx().at<HandsService>().IsHolding(*cHim) ? "1" : "0");
    params.emplace("small", "1"); // the empty hand, guests on chairs, things in rooms, and the new work for his hands
    params.emplace("chime", "1");   // the bell of a place at his people's word
    params.emplace("between", "1"); // the games know how he steps between a blow and whoever it's meant for
    params.emplace("callback", "1"); // and how he calls back a blow of his own
    params.emplace("arms", "1"); // he can give his friends armor
    params.emplace("gifts", "2"); // he can hand somebody what he made for them, teach a spell and take one back
    params.emplace("dyes", "1");  // and give a piece back as fine as it was, see QuestReward::kFine
    for (const auto& taken : m_world.GetWorldMemoryService().GetTaken()) // what somebody takes out of his house
    {
        if (std::chrono::steady_clock::now() - taken.At < std::chrono::minutes(1))
            params.emplace("robbed", fmt::format("{}\t{:06X}", taken.Player, taken.Id));
    }
    params.emplace("blows", "1"); // the games tell every blow against him, not only the first of a fight
    if (const GameId cHis = IdOf(fmt::format("{}|{:X}", kPlugin, kBody)))
    {
        const auto cHim = FindBody();
        for (const auto entity : m_world.view<CharacterComponent, InventoryComponent, CellIdComponent, MovementComponent>())
        {
            const auto& character = m_world.get<CharacterComponent>(entity);
            if ((cHim && entity == *cHim) || character.IsPlayerSummon())
                continue;
            std::string things;
            for (const auto& entry : m_world.get<InventoryComponent>(entity).Content.Entries)
            {
                if (entry.BaseId.ModId == cHis.ModId && entry.Count > 0)
                    things += fmt::format("{}{}*{}", things.empty() ? "" : ",", TextOf(entry.BaseId), entry.Count);
            }
            if (things.empty())
                continue;
            std::string player;
            if (character.IsPlayer())
            {
                for (const Player* pPlayer : m_world.GetPlayerManager())
                {
                    if (store.IsInWorld(pPlayer) && pPlayer->GetCharacter() == entity)
                        player = NameOf(pPlayer);
                }
                if (player.empty())
                    continue;
            }
            const auto& cell = m_world.get<CellIdComponent>(entity);
            params.emplace("gear", fmt::format("{}\t{}\t{}\t{}\t{}\t{}", player, character.IsDead() ? 1 : 0, things, TextOf(cell.WorldSpaceId), TextOf(cell.Cell), WhoIs(entity)));
        }
    }
    // Who storms a city or is on the way to one: how many, about where, and those next to him
    if (const GameId cArmy = IdOf("TogetherBattles.esp|800"))
    {
        const auto cHim = FindBody();
        const auto* pHim = cHim ? m_world.try_get<MovementComponent>(*cHim) : nullptr;
        std::vector<std::pair<float, entt::entity>> raiders;
        std::vector<glm::vec3> spots;
        std::string world;
        for (const auto entity : m_world.view<CharacterComponent, CellIdComponent, MovementComponent>())
        {
            const auto& character = m_world.get<CharacterComponent>(entity);
            const GameId& base = character.BaseId.Id;
            const auto cWho = character.SpawnTag.ModId == NotifySpawnEnemies::kBattleTag && base.ModId == cArmy.ModId ? BattleSide::WhoIs(base.BaseId) : std::nullopt;
            if (!cWho || cWho->Is != BattleSide::kRaider || character.IsDead())
                continue;
            const auto& cell = m_world.get<CellIdComponent>(entity);
            const glm::vec3 cPosition = static_cast<const glm::vec3&>(m_world.get<MovementComponent>(entity).Position);
            if (cell.WorldSpaceId)
            {
                world = TextOf(cell.WorldSpaceId);
                spots.push_back(cPosition);
            }
            if (pHim)
            {
                const auto& his = m_world.get<CellIdComponent>(*cHim);
                const float cFar = glm::distance(cPosition, static_cast<const glm::vec3&>(pHim->Position));
                if (cFar < kAround && (his.WorldSpaceId ? his.WorldSpaceId == cell.WorldSpaceId : his.Cell == cell.Cell))
                    raiders.emplace_back(cFar, entity);
            }
        }
        if (!spots.empty())
        {
            // The one in the middle of them: between two crowds there may be nobody
            glm::vec3 middle{};
            for (const auto& spot : spots)
                middle += spot / static_cast<float>(spots.size());
            const auto cAt = *std::min_element(spots.begin(), spots.end(), [&](const glm::vec3& a, const glm::vec3& b) { return glm::distance(a, middle) < glm::distance(b, middle); });
            params.emplace("war", fmt::format("{}\t{}\t{:.0f}\t{:.0f}\t{:.0f}", spots.size(), world, cAt.x, cAt.y, cAt.z));
        }
        std::sort(raiders.begin(), raiders.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < std::min(raiders.size(), kMostRaiders); ++i)
            params.emplace("raider", WhoIs(raiders[i].second));
    }
    if (const GameId cMeet = m_meet.empty() ? GameId{} : IdOf(m_meet)) // whoever he wants to talk to, where they really are
    {
        for (const auto entity : m_world.view<FormIdComponent, CharacterComponent, CellIdComponent, MovementComponent>())
        {
            if (m_world.get<FormIdComponent>(entity).Id != cMeet)
                continue;
            params.emplace("met", m_meet + "\t" + where(entity));
            break;
        }
    }
    m_world.ctx().at<BattleService>().Report(params);
    m_world.ctx().at<SquadService>().Report(params);
    params.emplace("tidies", "1");
    params.emplace("chested", fmt::format("{}:{}", m_run, m_lastMoved));
    for (const auto& moved : m_moved)
        params.emplace("chest", fmt::format("{}\t{}\t{}\t{}", moved.Number, moved.Player, moved.Item, moved.Count));
    for (const auto& name : m_fell)
        params.emplace("killed", name);
    for (auto it = m_ledOff.begin(); it != m_ledOff.end();) // cut loose on the way, or the guard fell
    {
        const auto cWho = static_cast<entt::entity>(it->first);
        if (!m_world.valid(cWho) || !m_world.ctx().at<ShackleService>().HolderOf(cWho))
        {
            m_news.emplace_back("free", it->second);
            it = m_ledOff.erase(it);
        }
        else
            ++it;
    }
    for (const auto& [what, more] : m_news)
        params.emplace(what, more);
    for (const auto entity : m_world.view<CharacterComponent, CellIdComponent, MovementComponent>())
    {
        const auto& character = m_world.get<CharacterComponent>(entity);
        if (character.IsDragon() && !character.IsDead())
            params.emplace("dragon", where(entity));
    }
    std::string got;
    for (const uint32_t cId : m_got)
        got += (got.empty() ? "" : ",") + std::to_string(cId);
    params.emplace("got", got);
    std::string shelf;
    for (const auto& [place, book] : m_books)
        shelf += (shelf.empty() ? "" : ",") + std::to_string(place) + ":" + book.Edition;
    params.emplace("shelf", shelf);
    params.emplace("home", m_homeEdition.empty() ? "-" : m_homeEdition); // it hears with that that the games know how
    params.emplace("things", m_thingsEdition.empty() ? "-" : m_thingsEdition);
    params.emplace("visits", NpcTalkService::CanVisit() ? "1" : "0");
    params.emplace("acts", "1");
    params.emplace("jails", "1"); // guards can walk people to jail
    params.emplace("wires", !bTripwires ? "0" : IdOf("TogetherWires.esp|88C") ? "2" : "1"); // 2: thin cords between pegs, 1: the game's own ropes
    params.emplace("serves", "1");
    params.emplace("leans", "1");
    params.emplace("beds", "1");
    std::thread(&DragonbornService::Ask, m_inbox, aPort, httplib::detail::params_to_query_str(params)).detach();
}

// The lines are described in npcdragonborn.py, Life.tick
void DragonbornService::Read(const std::string& acAnswer) noexcept
{
    m_state = {};
    m_state.Body = IdOf(fmt::format("{}|{:X}", kPlugin, kBody));
    m_state.Marker = IdOf(fmt::format("{}|{:X}", kPlugin, kMarker));
    m_mode.clear();
    m_with.clear();
    m_mark.reset();
    bool hasChest = false;
    std::string meet, holds, held;
    for (const auto& line : Split(acAnswer, '\n'))
    {
        const auto cPart = Split(line, '\t');
        if (cPart.empty())
            continue;
        const std::string& what = cPart[0];
        if (m_world.ctx().at<BattleService>().Hear(cPart))
            continue;
        if (m_world.ctx().at<SquadService>().Hear(cPart))
            continue;
        if ((what == "at" || what == "go") && cPart.size() >= 6)
        {
            const glm::vec3 cPosition{std::strtof(cPart[3].c_str(), nullptr), std::strtof(cPart[4].c_str(), nullptr), std::strtof(cPart[5].c_str(), nullptr)};
            if (what == "at")
                m_at = {IdOf(cPart[1]), IdOf(cPart[2]), cPosition};
            (what == "at" ? m_state.At : m_state.Goal) = cPosition;
        }
        else if (what == "mode" && cPart.size() >= 2)
        {
            m_mode = cPart[1];
            m_with = cPart.size() > 2 ? cPart[2] : std::string();
        }
        else if (what == "jump")
            m_state.HasJump = true;
        else if (what == "shout" && cPart.size() >= 2)
            m_state.Shout = IdOf(cPart[1]);
        else if (what == "use" && cPart.size() >= 3)
        {
            static const std::map<std::string, uint8_t> s_works{{"forge", NotifyDragonborn::kForge},         {"anvil", NotifyDragonborn::kAnvil},     {"smelter", NotifyDragonborn::kSmelter}, {"rack", NotifyDragonborn::kRack},
                                                                {"wheel", NotifyDragonborn::kWheel},         {"bench", NotifyDragonborn::kBench},     {"chop", NotifyDragonborn::kChop},       {"mine", NotifyDragonborn::kMine},
                                                                {"enchanter", NotifyDragonborn::kEnchanter}, {"alchemy", NotifyDragonborn::kAlchemy}, {"cook", NotifyDragonborn::kCook},       {"hammer", NotifyDragonborn::kHammer},
                                                                {"mill", NotifyDragonborn::kMill},           {"pray", NotifyDragonborn::kPray},       {"farm", NotifyDragonborn::kFarm},       {"sweep", NotifyDragonborn::kSweep},
                                                                {"warm", NotifyDragonborn::kWarm},           {"look", NotifyDragonborn::kLook},       {"pick", NotifyDragonborn::kPick}, {"shelve", NotifyDragonborn::kShelve},
                                                                {"desk", NotifyDragonborn::kDesk},           {"eat", NotifyDragonborn::kEat},         {"drink", NotifyDragonborn::kDrink},
                                                                {"bed", NotifyDragonborn::kBed},             {"offer", NotifyDragonborn::kOffer},     {"setdown", NotifyDragonborn::kSetDown}, {"knot", NotifyDragonborn::kKnot},
                                                                {"dig", NotifyDragonborn::kDig},             {"kneel", NotifyDragonborn::kKneel},     {"lean", NotifyDragonborn::kLean},       {"serve", NotifyDragonborn::kServe},
                                                                {"stool", NotifyDragonborn::kStool}};
            const auto cWork = s_works.find(cPart[1]);
            m_state.Thing = cWork != s_works.end() ? IdOf(cPart[2]) : GameId{};
            m_state.Task = m_state.Thing ? cWork->second : static_cast<uint8_t>(NotifyDragonborn::kNoWork);
        }
        else if (what == "strike" && cPart.size() >= 2)
            m_state.Strike = IdOf(cPart[1]);
        else if (what == "looks" && cPart.size() >= 2)
            m_state.Looks = static_cast<uint16_t>(std::strtoul(cPart[1].c_str(), nullptr, 10));
        else if (what == "between" && cPart.size() >= 2) // how sure he is of it, then for whom he doesn't do it
        {
            m_state.Between = static_cast<uint8_t>(std::min(100ul, std::strtoul(cPart[1].c_str(), nullptr, 10)));
            for (size_t i = 2; i < cPart.size() && m_state.NotFor.size() < 32; ++i)
            {
                const Player* pNot = FindPlayer(cPart[i]);
                if (const auto cNot = pNot ? pNot->GetCharacter() : BodyOf(cPart[i]))
                    m_state.NotFor.push_back(World::ToInteger(*cNot));
            }
        }
        else if (what == "callback" && cPart.size() >= 2) // how surely he calls back a blow of his own
            m_state.Calls = static_cast<uint8_t>(std::min(100ul, std::strtoul(cPart[1].c_str(), nullptr, 10)));
        else if (what == "tries" && cPart.size() >= 2) // one blow at his post, to learn it
        {
            if (const auto cHim = FindBody())
            {
                NotifyStep notify{};
                notify.Against = World::ToInteger(*cHim);
                notify.How = NotifyStep::kTries;
                notify.For = cPart.size() > 2 ? std::strtoul(cPart[2].c_str(), nullptr, 10) % 360 : 360;
                notify.Lasts = static_cast<uint8_t>(std::min(2ul, std::strtoul(cPart[1].c_str(), nullptr, 10)));
                if (!GameServer::Get()->SendToPlayersInRange(notify, *cHim))
                    spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
            }
        }
        else if (what == "drill" && cPart.size() >= 3)
            Drill(cPart[1], static_cast<uint8_t>(std::min(120ul, std::strtoul(cPart[2].c_str(), nullptr, 10))), NotifyStep::kDrill);
        else if (what == "open" && cPart.size() >= 3) // to a player
            Drill(cPart[1], static_cast<uint8_t>(std::clamp(std::strtoul(cPart[2].c_str(), nullptr, 10), 2ul, 10ul)), NotifyStep::kOpenHand);
        else if (what == "seat" && cPart.size() >= 2)
            Drill(cPart[1], 0, NotifyStep::kSits);
        else if (what == "hand" && cPart.size() >= 2)
            m_state.Hand = cPart[1] == "1";
        else if (what == "high" && cPart.size() >= 2)
            m_state.Height = std::strtof(cPart[1].c_str(), nullptr);
        else if (what == "health" && cPart.size() >= 2)
            m_state.Health = std::strtof(cPart[1].c_str(), nullptr);
        else if (what == "might" && cPart.size() >= 4)
            m_state.Might = {std::strtof(cPart[1].c_str(), nullptr), std::strtof(cPart[2].c_str(), nullptr), std::strtof(cPart[3].c_str(), nullptr), std::strtof(cPart[cPart.size() > 4 ? 4 : 2].c_str(), nullptr), cPart.size() > 5 ? std::strtof(cPart[5].c_str(), nullptr) : 1.f};
        else if (what == "mark" && cPart.size() >= 4)
            m_mark = glm::vec3{std::strtof(cPart[1].c_str(), nullptr), std::strtof(cPart[2].c_str(), nullptr), std::strtof(cPart[3].c_str(), nullptr)};
        else if (what == "bless" && cPart.size() >= 3)
            Bless(cPart[1], static_cast<uint8_t>(std::strtoul(cPart[2].c_str(), nullptr, 10)), {});
        else if (what == "whisk" && cPart.size() >= 7) // he snapped his fingers, and they are there
        {
            if (Player* pPlayer = FindPlayer(cPart[1]))
            {
                TeleportCommandResponse response{};
                response.WorldSpaceId = IdOf(cPart[2]);
                response.CellId = IdOf(cPart[3]);
                response.Position.x = std::strtof(cPart[4].c_str(), nullptr);
                response.Position.y = std::strtof(cPart[5].c_str(), nullptr);
                response.Position.z = std::strtof(cPart[6].c_str(), nullptr);
                pPlayer->Send(response);
                spdlog::info("The Dragonborn snaps his fingers and moves {}", cPart[1]);
            }
        }
        else if (what == "raise" && cPart.size() >= 2) // the walls, gates and bell of a place stand
        {
            // His list counts the villages from 9, the war from kVillages. All other numbers agree
            const size_t cHis = std::strtoul(cPart[1].c_str(), nullptr, 10);
            m_world.ctx().at<BattleService>().RaiseWalls(cHis >= 9 && cHis <= 17 ? BattleRoad::kVillages + cHis - 9 : cHis);
        }
        else if (what == "chime" && cPart.size() >= 2) // the dusk bell of a place
            m_world.ctx().at<BattleService>().Chime(std::strtoul(cPart[1].c_str(), nullptr, 10));
        else if (what == "weather" && cPart.size() >= 2)
            Bless({}, 0, IdOf(cPart[1]));
        else if (what == "slay" && cPart.size() >= 3) // far from every player
        {
            const auto cBar = cPart[1].find('|');
            const bool cIsDone = cBar != std::string::npos && m_world.GetWorldMemoryService().KillFar(Lower(cPart[1].substr(0, cBar)), static_cast<uint32_t>(std::strtoul(cPart[1].c_str() + cBar + 1, nullptr, 16)), cPart[2] == "1" || cPart[2] == "2", bQuests && cPart[2] == "2");
            if (m_news.size() < kNews)
                m_news.emplace_back("slain", cPart[1] + (cIsDone ? "\t1" : "\t0"));
        }
        else if (what == "carries") // ids with *count behind them
        {
            s_carries.clear();
            for (size_t i = 1; i < cPart.size() && s_carries.size() < 24; ++i)
            {
                const auto cStar = cPart[i].find('*');
                if (const GameId cItem = IdOf(cPart[i].substr(0, cStar)))
                    s_carries.emplace_back(cItem, cStar == std::string::npos ? 1 : std::clamp(std::atoi(cPart[i].c_str() + cStar + 1), 1, 300));
            }
        }
        else if (what == "tidy" && cPart.size() >= 4) // back on the shelf
        {
            const auto cAt = Split(cPart[2], ' '), cTurn = Split(cPart[3], ' ');
            const auto cNumber = [](const std::string& acText) { return std::strtof(acText.c_str(), nullptr); };
            if (cAt.size() == 3 && cTurn.size() == 3 && m_world.GetWorldMemoryService().PutRight(kHome, static_cast<uint32_t>(std::strtoul(cPart[1].c_str(), nullptr, 16)), {cNumber(cAt[0]), cNumber(cAt[1]), cNumber(cAt[2])},
                                                                                                 {cNumber(cTurn[0]), cNumber(cTurn[1]), cNumber(cTurn[2])}))
                m_news.emplace_back("tidied", cPart[1]);
        }
        else if (what == "pick" && cPart.size() >= 2) // what somebody left lying in his house
        {
            int32_t count = 0;
            if (const std::string cItem = m_world.GetWorldMemoryService().TakeLeft(static_cast<uint32_t>(std::strtoul(cPart[1].c_str(), nullptr, 16)), kHome, count); !cItem.empty())
            {
                spdlog::info("The Dragonborn tidies up {} x{}", cItem, count);
                m_news.emplace_back("picked", cPart[1] + "\t" + cItem + "\t" + std::to_string(count));
            }
        }
        else if (what == "take" && cPart.size() >= 4)
            TakeBack(static_cast<uint32_t>(std::strtoul(cPart[1].c_str(), nullptr, 10)), cPart[2], cPart[3]);
        else if (what == "arm" && cPart.size() >= 3)
            Arm(cPart[1], cPart[2]);
        else if (what == "fell" && cPart.size() >= 2)
            Fell(static_cast<uint32_t>(std::strtoul(cPart[1].c_str(), nullptr, 10)));
        else if (what == "lay" && cPart.size() >= 7) // somebody carried this body there: plugin|id, cell, world, spot
        {
            const auto cBar = cPart[1].find('|');
            const auto cPlace = [](const std::string& acText) { return acText == "-" ? std::string() : acText; };
            const bool cLies = cBar != std::string::npos && m_world.GetWorldMemoryService().LayBody(Lower(cPart[1].substr(0, cBar)), static_cast<uint32_t>(std::strtoul(cPart[1].c_str() + cBar + 1, nullptr, 16)), cPlace(cPart[2]), cPlace(cPart[3]), {std::strtof(cPart[4].c_str(), nullptr), std::strtof(cPart[5].c_str(), nullptr), std::strtof(cPart[6].c_str(), nullptr)});
            if (m_news.size() < kNews)
                m_news.emplace_back("laid", cPart[1] + (cLies ? "\t1" : "\t0"));
        }
        else if (what == "revive" && cPart.size() >= 2 && (cPart[1] == "all" || cPart[1].rfind("city:", 0) == 0)) // everybody, or a city's
        {
            const uint32_t cCount = m_world.GetWorldMemoryService().RaiseAll(cPart[1] == "all" ? std::string() : Lower(cPart[1].substr(5)));
            spdlog::info("The Dragonborn raises {}: {} alive again", cPart[1], cCount);
            if (m_news.size() < kNews)
                m_news.emplace_back("raised", cPart[1] + "\t" + std::to_string(cCount));
        }
        else if (what == "revive" && cPart.size() >= 2) // from the dead, wherever they are
        {
            const auto cBar = cPart[1].find('|');
            const bool cIsUp = cBar != std::string::npos && !m_world.GetWorldMemoryService().IsStoryDeath(Lower(cPart[1].substr(0, cBar)), static_cast<uint32_t>(std::strtoul(cPart[1].c_str() + cBar + 1, nullptr, 16))) && m_world.GetWorldMemoryService().BringBack(Lower(cPart[1].substr(0, cBar)), static_cast<uint32_t>(std::strtoul(cPart[1].c_str() + cBar + 1, nullptr, 16)), true);
            spdlog::info("The Dragonborn raises {}: {}", cPart[1], cIsUp ? "alive again" : "they weren't dead");
            if (m_news.size() < kNews)
                m_news.emplace_back("raised", cPart[1] + (cIsUp ? "\t1" : "\t0"));
        }
        else if (what == "quest" && cPart.size() >= 4 && bQuests)
        {
            const auto cBar = cPart[1].find('|');
            if (cBar != std::string::npos)
                m_world.GetWorldStoreService().ReachStage(cPart[1].substr(0, cBar), static_cast<uint32_t>(std::strtoul(cPart[1].c_str() + cBar + 1, nullptr, 16)), static_cast<uint8_t>(std::strtoul(cPart[2].c_str(), nullptr, 10)), static_cast<uint16_t>(std::strtoul(cPart[3].c_str(), nullptr, 10)));
        }
        else if (what == "meet" && cPart.size() >= 2)
            meet = cPart[1];
        else if (what == "wear" || what == "spells")
        {
            for (size_t i = 1; i < cPart.size(); ++i)
            {
                const auto cStar = cPart[i].find('*');
                const GameId cId = IdOf(cPart[i].substr(0, cStar));
                if (!cId)
                    continue;
                (what == "wear" ? m_state.Worn : m_state.Spells).push_back(cId);
                if (what == "wear")
                    m_state.Fine.push_back(cStar == std::string::npos ? 0 : static_cast<uint8_t>(std::clamp(std::atoi(cPart[i].c_str() + cStar + 1), 0, 10)));
            }
        }
        else if (what == "say" && cPart.size() >= 3)
            SayAloud(cPart[1], cPart[2]);
        else if (what == "holds" && cPart.size() >= 3) // as long as he wants it, every time
        {
            holds = cPart[1];
            held = cPart[2];
        }
        else if (what == "act" && cPart.size() >= 3) // a movement of anybody's: key, what (NpcTalkService, IsGesture), whom they turn to
        {
            const auto cWho = BodyOf(cPart[1]);
            std::optional<entt::entity> to;
            if (cPart.size() >= 4 && cPart[3].rfind('@', 0) == 0) // a player
            {
                const Player* pPlayer = FindPlayer(cPart[3].substr(1));
                to = pPlayer ? pPlayer->GetCharacter() : std::nullopt;
            }
            else if (cPart.size() >= 4)
                to = BodyOf(cPart[3]);
            if (cWho && (to || cPart[2] != "fight"))
                m_world.ctx().at<NpcTalkService>().Gesture(*cWho, cPart[2], to ? World::ToInteger(*to) : 0);
        }
        else if (what == "jail" && cPart.size() >= 4) // a guard walks an NPC to jail: guard, prisoner, days
        {
            const auto cGuard = BodyOf(cPart[1]), cWho = BodyOf(cPart[2]);
            const auto* pWho = cWho ? m_world.try_get<CharacterComponent>(*cWho) : nullptr;
            const bool cGoes = cGuard && pWho && !pWho->IsPlayer() && m_world.ctx().at<ShackleService>().LeadOff(*cWho, *cGuard, static_cast<uint32_t>(std::clamp(std::atoi(cPart[3].c_str()), 1, 30)));
            if (cGoes)
                m_ledOff[World::ToInteger(*cWho)] = cPart[2];
            else if (m_news.size() < kNews)
                m_news.emplace_back("free", cPart[2]);
        }
        else if (what == "letter" && cPart.size() >= 5)
            Deliver({static_cast<uint32_t>(std::strtoul(cPart[1].c_str(), nullptr, 10)), cPart[2], cPart[3], cPart[4]});
        else if (what == "book" && cPart.size() >= 5)
            Shelve({static_cast<uint32_t>(std::strtoul(cPart[1].c_str(), nullptr, 10)), cPart[2], cPart[3], cPart[4]});
        else if (what == "settle" && cPart.size() >= 3) // an outlaw who lives at his farm from now on
            m_world.ctx().at<NpcTalkService>().Settle(cPart[1], cPart[2], true);
        else if (what == "visit" && cPart.size() >= 8) // a friend is at his farm: key, name, cell, world, spot, turn
        {
            const auto cPlace = [](const std::string& acText) { return acText == "-" ? std::string() : acText; };
            const bool cGoes = m_world.ctx().at<NpcTalkService>().Visit(cPart[1], cPart[2], cPlace(cPart[3]), cPlace(cPart[4]), {std::strtof(cPart[5].c_str(), nullptr), std::strtof(cPart[6].c_str(), nullptr), std::strtof(cPart[7].c_str(), nullptr)}, cPart.size() >= 9 ? std::strtof(cPart[8].c_str(), nullptr) : 0.f);
            if (!cGoes && m_news.size() < kNews)
                m_news.emplace_back("stays", cPart[1]);
        }
        else if (what == "visited" && cPart.size() >= 2) // and home again
            m_world.ctx().at<NpcTalkService>().EndVisit(cPart[1]);
        else if (what == "home" && cPart.size() >= 4)
            Furnish(cPart[1], cPart[2], cPart[3]);
        else if (what == "things" && cPart.size() >= 2)
            PutDown(cPart[1], cPart.size() >= 3 ? cPart[2] : "");
        else if (what == "wire" && cPart.size() >= 4 && bTripwires) // name, from, to, and who knows of it
        {
            const auto cSpot = [](const std::string& acText)
            {
                glm::vec3 spot{};
                static_cast<void>(std::sscanf(acText.c_str(), "%f,%f,%f", &spot.x, &spot.y, &spot.z));
                return spot;
            };
            std::set<std::string> knows;
            for (const auto& one : Split(cPart.size() >= 5 ? cPart[4] : "", ' '))
                knows.insert(one);
            std::set<std::string> falls;
            for (const auto& one : Split(cPart.size() >= 6 ? cPart[5] : "", ' '))
                falls.insert(one);
            m_wires.Set(cPart[1], cSpot(cPart[2]), cSpot(cPart[3]), std::move(knows), std::move(falls));
        }
        else if (what == "unwire" && cPart.size() >= 2)
            m_wires.Remove(cPart[1]);
        else if (what == "key" && cPart.size() >= 2)
            HandKey(cPart[1]);
        else if (what == "gift" && cPart.size() >= 6 && std::atof(cPart[5].c_str()) > 1.0) // a piece of theirs, back as fine as it was
            HandGift(cPart[1], cPart[2], cPart[3], std::clamp(static_cast<int>(std::lround(std::atof(cPart[5].c_str()) * 100.0)), 101, 2000), QuestReward::kFine);
        else if (what == "gift" && cPart.size() >= 4) // something he made for them
            HandGift(cPart[1], cPart[2], cPart[3], cPart.size() >= 5 ? std::clamp(std::atoi(cPart[4].c_str()), 1, 1000) : 1);
        else if (what == "teach" && cPart.size() >= 4) // a spell he knows
            HandGift(cPart[1], cPart[2], cPart[3], 1, QuestReward::kSpell);
        else if (what == "takeback" && cPart.size() >= 5) // what they stole from him
            HandGift(cPart[1], cPart[2], cPart[3], std::clamp(std::atoi(cPart[4].c_str()), 1, 1000), QuestReward::kTakeBack);
        else if (what == "imbue" && cPart.size() >= 4) // an enchantment for a piece of theirs
            HandGift(cPart[1], cPart[2], cPart[3], 1, QuestReward::kImbue);
        else if (what == "trade" && cPart.size() >= 2) // goods in the chest for trade at his place: all of this kind
        {
            const bool cIsTaken = m_world.GetWorldMemoryService().TakeFromChest(Lower(kHome), kTradeChest, cPart[1]);
            spdlog::info("The Dragonborn takes {} out of the chest for trade: {}", cPart[1], cIsTaken ? "he has it" : "it isn't there");
        }
        else if (what == "unlearn" && cPart.size() >= 3)
            HandSpells(cPart[1], cPart[2]);
        else if (what == "books" && cPart.size() >= 2) // they stand in his library again
        {
            std::vector<uint32_t> ids;
            for (const auto& cId : Split(cPart[1], ' '))
                ids.push_back(static_cast<uint32_t>(std::strtoul(cId.c_str(), nullptr, 16)));
            m_world.GetWorldMemoryService().PutBack(kHome, ids);
        }
        else if (what == "chest" && cPart.size() >= 2)
        {
            hasChest = true;
            const auto cRun = Split(cPart[1], ':');
            if (cRun.size() != 2 || cRun[0] != m_run)
                continue;
            const auto cCounted = static_cast<uint32_t>(std::strtoul(cRun[1].c_str(), nullptr, 10));
            m_moved.erase(std::remove_if(m_moved.begin(), m_moved.end(), [cCounted](const Moved& acMoved) { return acMoved.Number <= cCounted; }), m_moved.end());
            if (cCounted != m_lastMoved) // somebody was at it since the question
                continue;
            m_chest.emplace();
            for (size_t i = 2; i < cPart.size(); ++i)
            {
                const auto cStar = cPart[i].rfind('*');
                if (cStar != std::string::npos)
                    (*m_chest)[cPart[i].substr(0, cStar)] = std::atoi(cPart[i].c_str() + cStar + 1);
            }
        }
        else if (what == "copy" && cPart.size() >= 4)
            HandOver(static_cast<uint32_t>(std::strtoul(cPart[1].c_str(), nullptr, 10)), cPart[2], static_cast<uint32_t>(std::strtoul(cPart[3].c_str(), nullptr, 10)));
    }
    m_meet = std::move(meet);
    HoldHands(holds, held);
    if (!hasChest) // switched off, then it is a chest like any other
    {
        m_chest.reset();
        m_moved.clear();
    }
    static const std::map<std::string, uint8_t> s_modes{{"stay", NotifyDragonborn::kStay}, {"walk", NotifyDragonborn::kWalk}, {"sleep", NotifyDragonborn::kSleep}, {"follow", NotifyDragonborn::kFollow}, {"hunt", NotifyDragonborn::kHunt}, {"fly", NotifyDragonborn::kFly},
                                                        {"flee", 7}}; // kRunsAway in the client
    const auto cMode = s_modes.find(m_mode);
    m_state.Doing = cMode != s_modes.end() ? cMode->second : NotifyDragonborn::kAway;
    if (m_with.size() > 1 && m_with[0] == '#') // an NPC, by the server's own number
        m_state.PlayerServerId = static_cast<uint32_t>(std::strtoul(m_with.c_str() + 1, nullptr, 10));
    else if (const Player* pWith = m_with.empty() ? nullptr : FindPlayer(m_with); pWith && pWith->GetCharacter())
        m_state.PlayerServerId = World::ToInteger(*pWith->GetCharacter());
}

void DragonbornService::HoldHands(const std::string& acWho, const std::string& acWhom) noexcept
{
    auto& hands = m_world.ctx().at<HandsService>();
    const auto cHim = FindBody();
    if (acWho.empty() || acWhom.empty())
    {
        if (std::exchange(m_isHandInHand, false) && cHim)
            hands.LetGo(*cHim);
        return;
    }
    const auto cBodyOf = [&](const std::string& acName) -> std::optional<entt::entity>
    {
        if (acName == "-")
            return cHim;
        if (acName[0] != '@')
            return BodyOf(acName);
        const Player* pPlayer = FindPlayer(acName.substr(1));
        return pPlayer && m_world.GetWorldStoreService().IsInWorld(pPlayer) ? pPlayer->GetCharacter() : std::nullopt;
    };
    const auto cWho = cBodyOf(acWho), cWhom = cBodyOf(acWhom);
    if (cWho && cWhom && hands.Take(*cWho, *cWhom))
        m_isHandInHand = true;
}

// The game that has his body moves him. When nobody has it, the first one he is near to brings him in, the others get him like every NPC.
void DragonbornService::Tell() noexcept
{
    if (m_mode == "dead") // he lies where he fell, the third day begins with a new body
        return;
    const auto& store = m_world.GetWorldStoreService();
    const CellIdComponent cPlace(m_at.Cell, m_at.World, GridCellCoords::CalculateGridCellCoords(m_at.Position.x, m_at.Position.y));
    auto body = FindBody();
    const Player* pMover = body ? m_world.get<OwnerComponent>(*body).GetOwner() : nullptr;
    const bool cIsCorpse = body && m_world.get<CharacterComponent>(*body).IsDead();
    // In another room or worldspace than he should be: the numbers of that place mean something else here
    const bool cIsElsewhere = body && (cPlace.WorldSpaceId ? m_world.get<CellIdComponent>(*body).WorldSpaceId != cPlace.WorldSpaceId : m_world.get<CellIdComponent>(*body).WorldSpaceId || m_world.get<CellIdComponent>(*body).Cell != cPlace.Cell);
    bool leaves = cIsCorpse || cIsElsewhere || (body && m_state.HasJump && pMover && !cPlace.IsInRange(pMover->GetCellComponent(), false));
    m_leaving = leaves ? m_leaving + 1 : 0;
    if (m_leaving > 4) // every game was told that he's gone, but one still holds on to his body
    {
        spdlog::info("The Dragonborn's old body is taken away");
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(World::ToInteger(*body)));
        body.reset();
        pMover = nullptr;
        leaves = false;
        m_leaving = 0;
    }
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (!store.IsInWorld(pPlayer) || !pPlayer->GetCharacter())
            continue;
        const bool cIsNear = !leaves && m_state.Doing != NotifyDragonborn::kAway && (body ? m_world.get<CellIdComponent>(*body) : cPlace).IsInRange(pPlayer->GetCellComponent(), false);
        if (!pMover && cIsNear)
            pMover = pPlayer;
        NotifyDragonborn notify = m_state;
        notify.Doing = cIsNear ? m_state.Doing : static_cast<uint8_t>(NotifyDragonborn::kAway);
        notify.IsMover = cIsNear && pPlayer == pMover;
        notify.Shout = notify.IsMover ? m_state.Shout : GameId{};
        notify.Strike = notify.IsMover || notify.Doing == NotifyDragonborn::kFly ? m_state.Strike : GameId{}; // in the air the others see him gather it
        const uint64_t cTells = notify.Doing | static_cast<uint64_t>(notify.Looks) << 8 | static_cast<uint64_t>(notify.Task) << 24 | static_cast<uint64_t>(notify.Thing.BaseId) << 32;
        auto& told = m_told[pPlayer->GetConnectionId()];
        if (!notify.IsMover && told == cTells && !notify.Strike && notify.Doing != NotifyDragonborn::kAway)
            continue;
        if (notify.Doing == NotifyDragonborn::kAway && told == kToldAway && !(leaves && pPlayer == pMover)) // whoever still has him hears it again
            continue;
        told = notify.Doing == NotifyDragonborn::kAway ? kToldAway : cTells;
        pPlayer->Send(notify);
    }
}

// acKey: skyrim_esm_1a66e or skyrim.esm_1a66e
std::optional<entt::entity> DragonbornService::BodyOf(const std::string& acKey) const noexcept
{
    if (acKey.rfind("temp", 0) == 0 && acKey.find('_') == std::string::npos) // the key NpcTalkService gives somebody who only exists in the games
    {
        const auto cEntity = static_cast<entt::entity>(static_cast<uint32_t>(std::strtoul(acKey.c_str() + 4, nullptr, 16)));
        return m_world.valid(cEntity) && m_world.all_of<CharacterComponent>(cEntity) ? std::optional(cEntity) : std::nullopt;
    }
    const auto cUnder = acKey.rfind('_');
    if (cUnder == std::string::npos)
        return std::nullopt;
    std::string plugin = Lower(acKey.substr(0, cUnder)), mod;
    std::replace(plugin.begin(), plugin.end(), '.', '_');
    const auto cBase = std::strtoul(acKey.c_str() + cUnder + 1, nullptr, 16);
    for (const auto entity : m_world.view<FormIdComponent, CharacterComponent>())
    {
        const GameId& id = m_world.get<FormIdComponent>(entity).Id;
        if (id.BaseId != cBase || !WorldFiles::ModIdToName(m_world, id.ModId, mod))
            continue;
        mod = Lower(mod);
        std::replace(mod.begin(), mod.end(), '.', '_');
        if (mod == plugin)
            return entity;
    }
    return std::nullopt;
}

// Him, or whoever he talks to. Only when their body is there, and only whoever is close hears it.
void DragonbornService::SayAloud(const std::string& acKey, const std::string& acWords) const noexcept
{
    for (const auto entity : m_world.view<FormIdComponent, CharacterComponent>())
    {
        const GameId& id = m_world.get<FormIdComponent>(entity).Id;
        const auto cUnder = acKey.rfind('_');
        std::string mod;
        if (cUnder == std::string::npos || id.BaseId != std::strtoul(acKey.c_str() + cUnder + 1, nullptr, 16) || !WorldFiles::ModIdToName(m_world, id.ModId, mod))
            continue;
        mod = Lower(mod);
        std::replace(mod.begin(), mod.end(), '.', '_');
        if (mod != acKey.substr(0, cUnder))
            continue;
        NotifyNpcTalk notify{};
        notify.ServerId = World::ToInteger(entity);
        notify.Text = acWords.c_str();
        GameServer::Get()->SendToPlayersInRange(notify, entity);
        return;
    }
}

// The book goes into the bag the way /give does it, the text goes to everybody's game
void DragonbornService::Deliver(const Letter& acLetter) noexcept
{
    Player* pPlayer = FindPlayer(acLetter.To);
    const GameId cBook = IdOf(fmt::format("{}|{:X}", kPlugin, BookOf(acLetter.Id)));
    if (!pPlayer || !cBook || !m_world.GetWorldStoreService().IsInWorld(pPlayer) || std::find(m_got.begin(), m_got.end(), acLetter.Id) != m_got.end())
        return;
    m_letters.erase(std::remove_if(m_letters.begin(), m_letters.end(), [&](const Letter& acOld) { return BookOf(acOld.Id) == BookOf(acLetter.Id); }), m_letters.end());
    m_letters.push_back(acLetter);
    SaveLetters();
    for (const Player* pReader : m_world.GetPlayerManager())
        SendLetter(pReader, acLetter, pReader == pPlayer);
    m_world.GetWorldStoreService().GiveOne(pPlayer, cBook, acLetter.Id < 1000000 ? "Letter from the Dragonborn" : acLetter.Title);
    m_got.push_back(acLetter.Id);
    spdlog::info("A letter for {}: {}", acLetter.To, acLetter.Title);
}

void DragonbornService::SendLetter(const Player* apPlayer, const Letter& acLetter, bool aIsNew) const noexcept
{
    NotifyLetter notify{};
    notify.Book = IdOf(fmt::format("{}|{:X}", kPlugin, BookOf(acLetter.Id)));
    notify.Title = acLetter.Title.c_str();
    notify.Text = Unescape(acLetter.Text).c_str();
    notify.IsNew = aIsNew;
    apPlayer->Send(notify);
}

void DragonbornService::Shelve(const Book& acBook) noexcept
{
    if (acBook.Place >= kBooks)
        return;
    m_books[acBook.Place] = acBook;
    for (const Player* pReader : m_world.GetPlayerManager())
        SendBook(pReader, acBook);
    spdlog::info("A book by the Dragonborn, place {}: {}", acBook.Place, acBook.Title);
}

void DragonbornService::SendBook(const Player* apPlayer, const Book& acBook) const noexcept
{
    for (const uint32_t cFirst : {kOnShelf, kCopies})
    {
        NotifyLetter notify{};
        notify.Book = IdOf(fmt::format("{}|{:X}", kHome, cFirst + acBook.Place));
        notify.Title = acBook.Title.c_str();
        notify.Text = Unescape(acBook.Text).c_str();
        if (notify.Book)
            apPlayer->Send(notify);
    }
}

void DragonbornService::Furnish(const std::string& acEdition, const std::string& acShown, const std::string& acHidden) noexcept
{
    const auto cThings = m_home.Things; // those have a line of their own
    m_home = {};
    m_home.Things = cThings;
    m_homeEdition = acEdition;
    bool known = true;
    const auto cRead = [&](const std::string& acList, TiltedPhoques::Vector<GameId>& aOut)
    {
        for (const auto& id : Split(acList, ','))
        {
            if (id.empty())
                continue;
            if (const GameId cId = IdOf(fmt::format("{}|{}", kHome, id)))
                aOut.push_back(cId);
            else
                known = false;
        }
    };
    cRead(acShown, m_home.Shown);
    cRead(acHidden, m_home.Hidden);
    if (!known) // nobody with his farm has been here since the server started: the helper says it again
    {
        m_home = {};
        m_home.Things = cThings;
        m_homeEdition.clear();
        return;
    }
    for (const Player* pPlayer : m_world.GetPlayerManager())
        if (m_hasMail.count(pPlayer->GetConnectionId()))
            pPlayer->Send(m_home);
    spdlog::info("The Dragonborn's house: {} pieces of his own, {} old ones put away", m_home.Shown.size(), m_home.Hidden.size());
}

// All of them that stand there now, "plugin|id,x,y,z,degrees;..."
// Somebody walked into a cord: every game sees them fall, and the helper hears of it with the next question, which comes at once
void DragonbornService::TearWires() noexcept
{
    if (!bTripwires)
        m_wires.Clear();
    for (const auto& one : m_wires.Update(m_world))
    {
        NotifyNpcTalk fall{};
        fall.ServerId = World::ToInteger(one.Who);
        fall.Action = one.IsPlayer ? "fall 20 6" : "fall 20 5";
        GameServer::Get()->SendToPlayersInRange(fall, one.Who);
        std::string who, mod;
        for (const Player* pPlayer : m_world.GetPlayerManager())
            if (pPlayer->GetCharacter() && *pPlayer->GetCharacter() == one.Who)
                who = "@" + NameOf(pPlayer);
        if (const auto* pForm = m_world.try_get<FormIdComponent>(one.Who); who.empty() && pForm && WorldFiles::ModIdToName(m_world, pForm->Id.ModId, mod))
            who = fmt::format("{}_{:x}", Lower(mod), pForm->Id.BaseId);
        spdlog::info("{} walks into the cord {}", who, one.Wire);
        if (m_news.size() < kNews)
            m_news.emplace_back("tripped", one.Wire + "\t" + who);
        m_next = {};
    }
}

void DragonbornService::PutDown(const std::string& acEdition, const std::string& acThings) noexcept
{
    m_home.Things.clear();
    bool known = true;
    for (const auto& one : Split(acThings, ';'))
    {
        const auto cPart = Split(one, ',');
        if (cPart.size() != 5 && cPart.size() != 6)
            continue;
        NotifyHome::Thing thing{};
        if (cPart.size() == 6 && !(thing.Room = IdOf(cPart[5])))
        {
            known = false;
            continue;
        }
        thing.Base = IdOf(cPart[0]);
        if (!thing.Base)
        {
            known = false; // nobody who has it was here since the server started: the helper says it again
            continue;
        }
        thing.At.x = std::strtof(cPart[1].c_str(), nullptr);
        thing.At.y = std::strtof(cPart[2].c_str(), nullptr);
        thing.At.z = std::strtof(cPart[3].c_str(), nullptr);
        thing.Turn = static_cast<uint16_t>(std::strtoul(cPart[4].c_str(), nullptr, 10) % 360);
        m_home.Things.push_back(thing);
    }
    m_thingsEdition = known ? acEdition : "";
    if (!known)
        return;
    for (const Player* pPlayer : m_world.GetPlayerManager())
        if (m_hasMail.count(pPlayer->GetConnectionId()))
            pPlayer->Send(m_home);
    spdlog::info("Things of the Dragonborn outside: {}", m_home.Things.size());
}

// A copy of one of his books. It counts as a letter: the helper waits for its number
void DragonbornService::HandOver(uint32_t aLetter, const std::string& acTo, uint32_t aPlace) noexcept
{
    Player* pPlayer = FindPlayer(acTo);
    const auto cBook = m_books.find(aPlace);
    const GameId cId = IdOf(fmt::format("{}|{:X}", kHome, kCopies + aPlace));
    if (!pPlayer || cBook == m_books.end() || !cId || !m_world.GetWorldStoreService().IsInWorld(pPlayer) || std::find(m_got.begin(), m_got.end(), aLetter) != m_got.end())
        return;
    m_world.GetWorldStoreService().GiveOne(pPlayer, cId, cBook->second.Title);
    m_got.push_back(aLetter);
    spdlog::info("The Dragonborn gives {} a copy of {}", acTo, cBook->second.Title);
}

// To somebody who earned his trust. Whether they may come in is up to him, not to the key: the helper knows whom he gave one
void DragonbornService::HandKey(const std::string& acTo) const noexcept
{
    Player* pPlayer = FindPlayer(acTo);
    const GameId cKey = IdOf(fmt::format("{}|{:X}", kHome, kLibraryKey));
    if (!pPlayer || !cKey || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
        return;
    m_world.GetWorldStoreService().GiveOne(pPlayer, cKey, "Key to the Dragonborn's Library");
    spdlog::info("The Dragonborn gives {} the key to his library", acTo);
}

// What he forged for somebody who brought him the metal for it. It is theirs like anything else they own
void DragonbornService::HandGift(const std::string& acTo, const std::string& acWhat, const std::string& acName, int32_t aCount, uint8_t aKind) const noexcept
{
    Player* pPlayer = FindPlayer(acTo);
    const GameId cId = IdOf(acWhat);
    if (!pPlayer || !cId || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
        return spdlog::warn("The Dragonborn can't give {} his {} ({})", acTo, acName, acWhat);
    m_world.GetWorldStoreService().GiveOne(pPlayer, cId, acName, aCount, aKind);
    spdlog::info("The Dragonborn {} {}: {} x{}", aKind == QuestReward::kTakeBack ? "takes back from" : aKind == QuestReward::kSpell ? "teaches" : aKind == QuestReward::kImbue ? "enchants for" : "gives", acTo, acName, aCount);
}

// What somebody read in the books they stole from him: all of it leaves their head at once
void DragonbornService::HandSpells(const std::string& acFrom, const std::string& acList) const noexcept
{
    Player* pPlayer = FindPlayer(acFrom);
    if (!pPlayer || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
        return;
    size_t count = 0;
    for (const auto& cSpell : Split(acList, ','))
    {
        const GameId cId = IdOf(cSpell);
        if (!cId || ++count > 300)
            continue;
        m_world.GetWorldStoreService().GiveOne(pPlayer, cId, "spell", 1, QuestReward::kUnlearn);
    }
    spdlog::info("The Dragonborn takes {} spells back from {}", count, acFrom);
}

// With his key or with a pick: the door doesn't stay open for the next one
void DragonbornService::OnLock(const PacketEvent<LockChangeRequest>& acMessage) noexcept
{
    std::string mod;
    const uint32_t cWhich = acMessage.Packet.Id.BaseId;
    if ((cWhich != kLibraryDoor && cWhich != kLootDoor && cWhich != kChest) || acMessage.Packet.IsLocked || !WorldFiles::ModIdToName(m_world, acMessage.Packet.Id.ModId, mod) || !IsHisDoor(mod, cWhich))
        return;
    m_lockAt[cWhich] = std::chrono::steady_clock::now() + (cWhich == kChest ? kChestOpenFor : kOpenFor);
    spdlog::info("{} opened the Dragonborn's {}", NameOf(acMessage.pPlayer), cWhich == kChest ? "chest" : cWhich == kLootDoor ? "loot room" : "library");
}

void DragonbornService::LockAgain() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (const uint32_t cWhich : {kLibraryDoor, kLootDoor, kChest})
    {
        NotifyLockChange notify{};
        notify.Id = IdOf(fmt::format("{}|{:X}", kHome, cWhich));
        notify.IsLocked = true;
        notify.LockLevel = cWhich == kChest ? kHard : kHardest;
        if (!notify.Id)
            continue;
        ObjectComponent* pObject = nullptr;
        for (const auto entity : m_world.view<FormIdComponent, ObjectComponent>())
        {
            if (m_world.get<FormIdComponent>(entity).Id == notify.Id)
                pObject = &m_world.get<ObjectComponent>(entity);
        }
        const auto cIt = m_lockAt.find(cWhich);
        if (cIt == m_lockAt.end()) // left open by those who were here last
        {
            if (pObject && !pObject->CurrentLockData.IsLocked)
                m_lockAt[cWhich] = cNow + kOpenFor;
            continue;
        }
        if (cNow < cIt->second)
            continue;
        m_lockAt.erase(cIt);
        if (pObject)
        {
            pObject->CurrentLockData.IsLocked = true;
            pObject->CurrentLockData.LockLevel = notify.LockLevel;
        }
        for (const Player* pPlayer : m_world.GetPlayerManager())
            pPlayer->Send(notify);
    }
}

void DragonbornService::LoadLetters() noexcept
{
    if (std::exchange(m_hasLetters, true))
        return;
    std::ifstream file(m_world.GetWorldStoreService().WorldDir() / "npcs" / "dragonborn" / "mail.txt");
    for (std::string line; std::getline(file, line);)
    {
        if (const auto cPart = Split(line, '\t'); cPart.size() >= 4)
            m_letters.push_back({static_cast<uint32_t>(std::strtoul(cPart[0].c_str(), nullptr, 10)), cPart[1], cPart[2], cPart[3]});
    }
}

void DragonbornService::SaveLetters() const noexcept
{
    const auto cFolder = m_world.GetWorldStoreService().WorldDir() / "npcs" / "dragonborn";
    std::error_code error;
    std::filesystem::create_directories(cFolder, error);
    {
        std::ofstream file(cFolder / "mail.new", std::ios::trunc);
        for (const auto& letter : m_letters)
            file << letter.Id << '\t' << letter.To << '\t' << letter.Title << '\t' << letter.Text << '\n';
    }
    std::filesystem::rename(cFolder / "mail.new", cFolder / "mail.txt", error);
    if (error)
        spdlog::error("The Dragonborn's letters can't be saved: {}", error.message());
}