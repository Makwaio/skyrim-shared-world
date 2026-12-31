#include <Services/RelicService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Services/BossTables.h>
#include <Services/WorldStoreService.h>

#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/RequestDeathStateChange.h>

#include <console/Setting.h>

#include <algorithm>
#include <sstream>

namespace
{
Console::Setting uRelicChance{"Gameplay:uRelicChance", "How many of a hundred bosses, dragon priests and dragons have a weapon of the gods with them (0: none). After four without one the next one has it", 25u};

constexpr const char* kPlugin = "TogetherRelics.esp";
constexpr uint32_t kMostWithout = 4;

// The dragon and granite weapons aren't among them: those are forged, not found
struct Relic
{
    uint32_t Id;
    const char* cpName;
};
constexpr Relic kRelics[] = {
    {0x810, "Armadyl Godsword"}, {0x811, "Bandos Godsword"}, {0x812, "Saradomin Godsword"}, {0x813, "Zamorak Godsword"},
    {0x814, "Ancient Godsword"}, {0x818, "Dragon Claws"},    {0x819, "Dark Bow"},           {0x882, "Spell Tome: Ice Barrage"},
    {0x81A, "Abyssal Whip"},
};
} // namespace

RelicService::RelicService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_deathConnection = aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&RelicService::OnDeath>(this);
}

void RelicService::Load() noexcept
{
    m_isLoaded = true;
    std::string text;
    if (!WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / "relics.txt", text))
        return;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream fields(line);
        std::string word, id;
        fields >> word;
        if (word == "without")
            fields >> m_without;
        else if (word == "found" && fields >> id)
            fields >> m_found[static_cast<uint32_t>(std::strtoul(id.c_str(), nullptr, 16))];
    }
}

void RelicService::Save() const noexcept
{
    std::string text = fmt::format("# How often the bosses had each weapon of the gods, and how many in a row had none\nwithout {}\n", m_without);
    for (const Relic& cRelic : kRelics)
    {
        if (const auto cIt = m_found.find(cRelic.Id); cIt != m_found.end())
            text += fmt::format("found {:X} {} {}\n", cRelic.Id, cIt->second, cRelic.cpName);
    }
    WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "relics.txt", text);
}

bool RelicService::IsBoss(entt::entity aEntity) const noexcept
{
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    if (!pCharacter || pCharacter->IsPlayer() || pCharacter->IsPlayerSummon())
        return false;
    const auto cIsIn = [&](const auto& acTables, const GameId& acId)
    {
        std::string plugin;
        return acId && WorldFiles::ModIdToName(m_world, acId.ModId, plugin) && std::any_of(std::begin(acTables), std::end(acTables),
            [&](const WorldTable& acTable) { return _stricmp(acTable.Plugin, plugin.c_str()) == 0 && std::binary_search(acTable.pIds, acTable.pIds + acTable.Count, acId.BaseId); });
    };
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    return pCharacter->IsDragon() || cIsIn(kDragons, pCharacter->BaseId.Id) || cIsIn(kDragons, pCharacter->LeveledNpcPickId.Id) || (pForm && cIsIn(kBosses, pForm->Id));
}

void RelicService::OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept
{
    const uint32_t cChance = uRelicChance.value_as<uint32_t>();
    const auto cEntity = static_cast<entt::entity>(acMessage.Packet.Id);
    uint32_t mod = 0;
    if (!cChance || !acMessage.Packet.IsDead || !m_world.valid(cEntity) || !IsBoss(cEntity))
        return;
    const auto* pOwner = m_world.try_get<OwnerComponent>(cEntity);
    auto* pInventory = m_world.try_get<InventoryComponent>(cEntity);
    // Without a killer it's an old body that a game shows dead again
    const bool cIsKilled = acMessage.Packet.KillerId != 0;
    const bool cIsOwners = pOwner && pInventory && pOwner->IsCurrentOwner(acMessage.pPlayer, acMessage.Packet.OwnershipEpoch);
    const bool cIsInWorld = m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer);
    if (!cIsKilled || !cIsOwners || !cIsInWorld || !WorldFiles::ModNameToId(m_world, kPlugin, mod))
    {
        spdlog::info("Relics: boss {:X} is dead, nothing for that (killer {:X}, told by its owner {}, in the world {})", acMessage.Packet.Id, acMessage.Packet.KillerId, cIsOwners, cIsInWorld);
        return;
    }
    const auto cNow = std::chrono::steady_clock::now();
    std::erase_if(m_seen, [&](const auto& acOne) { return cNow - acOne.second > std::chrono::minutes(10); });
    if (!m_seen.emplace(cEntity, cNow).second)
        return;

    if (!m_isLoaded)
        Load();
    const bool cIsLucky = m_without >= kMostWithout || std::uniform_int_distribution<uint32_t>(0, 99)(m_random) < cChance;
    if (!cIsLucky)
    {
        ++m_without;
        spdlog::info("Relics: boss {:X} had none, {} in a row", acMessage.Packet.Id, m_without);
        return Save();
    }
    uint32_t least = UINT32_MAX;
    std::vector<const Relic*> choice;
    for (const Relic& cRelic : kRelics)
    {
        const uint32_t cFound = m_found[cRelic.Id];
        if (cFound < least)
        {
            least = cFound;
            choice.clear();
        }
        if (cFound == least)
            choice.push_back(&cRelic);
    }
    const Relic& cRelic = *choice[std::uniform_int_distribution<size_t>(0, choice.size() - 1)(m_random)];
    ++m_found[cRelic.Id];
    m_without = 0;
    Save();

    NotifyInventoryChanges notify{};
    notify.ServerId = acMessage.Packet.Id;
    notify.OwnershipEpoch = pOwner->OwnershipEpoch;
    notify.Item.BaseId = GameId(mod, cRelic.Id);
    notify.Item.Count = cRelic.Id == 0x818 ? 2 : 1; // a claw for each hand
    pInventory->Content.AddOrRemoveEntry(notify.Item);
    GameServer::Get()->SendToPlayersInRange(notify, cEntity);

    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.ChatMessage = fmt::format("Something of the old gods lies on the body: {}", cRelic.cpName).c_str();
    GameServer::Get()->SendToPlayersInRange(chat, cEntity);
    spdlog::info("Relics: boss {:X} of {} had {}", acMessage.Packet.Id, acMessage.pPlayer->GetUsername().c_str(), cRelic.cpName);
}
