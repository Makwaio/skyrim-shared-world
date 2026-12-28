#include <Services/DragonbornService.h>
#include <Services/NpcTalkService.h>
#include <Services/WorldMemoryService.h>
#include <Services/WorldStoreService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/CharacterRemoveEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/NotifyBlessing.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/NotifyLetter.h>
#include <Messages/NotifyLockChange.h>
#include <Messages/NotifyMapUpdate.h>
#include <Messages/NotifyNpcTalk.h>
#include <Messages/PlayerRespawnRequest.h>
#include <Messages/RequestActionEvents.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/RequestEquipmentChanges.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/RequestSoul.h>
#include <Messages/SpellCastRequest.h>
#include <Setting.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <httplib.h>
#include <sstream>
#include <thread>

namespace
{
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
constexpr uint32_t kLibraryDoor = 0x804, kLibraryKey = 0x80F, kChest = 0xD10;
constexpr uint8_t kHardest = 100, kHard = 75;
constexpr auto kOpenFor = std::chrono::seconds(30), kChestOpenFor = std::chrono::seconds(120);
constexpr size_t kMostMoved = 500;
constexpr uint32_t kMadeInGame = 0xFFFFFFFF; // home-made potions, they are something else in every game
constexpr size_t kNews = 60, kLongest = 300; // of what he sees and hears between two questions
constexpr float kAround = 9000.f;            // whom he looks at when he hunts
constexpr size_t kMostAround = 40;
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
}

bool DragonbornService::IsHim(const std::string& acPlugin, uint32_t aBaseId) noexcept
{
    return aBaseId == kBody && Lower(acPlugin) == Lower(kPlugin);
}

bool DragonbornService::IsHisDoor(const std::string& acPlugin, uint32_t aBaseId) noexcept
{
    return (aBaseId == kLibraryDoor || aBaseId == kChest) && Lower(acPlugin) == Lower(kHome);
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
            See("slew", pPlayer, WhoIs(cDead));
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

void DragonbornService::OnSoul(const PacketEvent<RequestSoul>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    m_natures[acMessage.pPlayer->GetConnectionId()] = packet.Nature;
    static constexpr const char* s_kinds[] = {"", "stole", "pocketed", "struck", "spared", "yielded"};
    if (packet.What == RequestSoul::kNature || packet.What >= std::size(s_kinds))
        return;
    const auto cWho = static_cast<entt::entity>(packet.Who);
    const bool cIsKnown = packet.Who && m_world.valid(cWho) && m_world.all_of<CharacterComponent>(cWho);
    std::string line = std::string(s_kinds[packet.What]) + "\t" + (cIsKnown ? WhoIs(cWho) : std::string());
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
    httplib::Params params{{"world", std::string(cWorld.begin(), cWorld.end())}, {"days", fmt::format("{:.4f}", calendar.GetDays())}, {"day", std::to_string(cDay)}, {"month", std::to_string(cMonth + 1)}, {"dated", calendar.HasDate() ? "1" : "0"}, {"mail", "1"}, {"eats", "1"}, {"builder", sBuilder.c_str()}, {"wings", bWingsEveryDeath ? "every" : "first"}, {"forgives", bForgivesInWrath ? "1" : "0"}, {"quests", bQuests ? "1" : "0"}};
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
    params.emplace("chested", fmt::format("{}:{}", m_run, m_lastMoved));
    for (const auto& moved : m_moved)
        params.emplace("chest", fmt::format("{}\t{}\t{}\t{}", moved.Number, moved.Player, moved.Item, moved.Count));
    for (const auto& name : m_fell)
        params.emplace("killed", name);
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
    std::string meet;
    for (const auto& line : Split(acAnswer, '\n'))
    {
        const auto cPart = Split(line, '\t');
        if (cPart.empty())
            continue;
        const std::string& what = cPart[0];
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
                                                                {"warm", NotifyDragonborn::kWarm},           {"look", NotifyDragonborn::kLook},       {"pick", NotifyDragonborn::kPick},
                                                                {"desk", NotifyDragonborn::kDesk},           {"eat", NotifyDragonborn::kEat},         {"drink", NotifyDragonborn::kDrink},
                                                                {"bed", NotifyDragonborn::kBed}};
            const auto cWork = s_works.find(cPart[1]);
            m_state.Thing = cWork != s_works.end() ? IdOf(cPart[2]) : GameId{};
            m_state.Task = m_state.Thing ? cWork->second : static_cast<uint8_t>(NotifyDragonborn::kNoWork);
        }
        else if (what == "strike" && cPart.size() >= 2)
            m_state.Strike = IdOf(cPart[1]);
        else if (what == "looks" && cPart.size() >= 2)
            m_state.Looks = static_cast<uint8_t>(std::strtoul(cPart[1].c_str(), nullptr, 10));
        else if (what == "high" && cPart.size() >= 2)
            m_state.Height = std::strtof(cPart[1].c_str(), nullptr);
        else if (what == "health" && cPart.size() >= 2)
            m_state.Health = std::strtof(cPart[1].c_str(), nullptr);
        else if (what == "might" && cPart.size() >= 4)
            m_state.Might = {std::strtof(cPart[1].c_str(), nullptr), std::strtof(cPart[2].c_str(), nullptr), std::strtof(cPart[3].c_str(), nullptr), std::strtof(cPart[cPart.size() > 4 ? 4 : 2].c_str(), nullptr)};
        else if (what == "mark" && cPart.size() >= 4)
            m_mark = glm::vec3{std::strtof(cPart[1].c_str(), nullptr), std::strtof(cPart[2].c_str(), nullptr), std::strtof(cPart[3].c_str(), nullptr)};
        else if (what == "bless" && cPart.size() >= 3)
            Bless(cPart[1], static_cast<uint8_t>(std::strtoul(cPart[2].c_str(), nullptr, 10)), {});
        else if (what == "weather" && cPart.size() >= 2)
            Bless({}, 0, IdOf(cPart[1]));
        else if (what == "slay" && cPart.size() >= 3) // far from every player
        {
            const auto cBar = cPart[1].find('|');
            const bool cIsDone = cBar != std::string::npos && m_world.GetWorldMemoryService().KillFar(Lower(cPart[1].substr(0, cBar)), static_cast<uint32_t>(std::strtoul(cPart[1].c_str() + cBar + 1, nullptr, 16)), cPart[2] == "1" || cPart[2] == "2", bQuests && cPart[2] == "2");
            if (m_news.size() < kNews)
                m_news.emplace_back("slain", cPart[1] + (cIsDone ? "\t1" : "\t0"));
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
        else if (what == "letter" && cPart.size() >= 5)
            Deliver({static_cast<uint32_t>(std::strtoul(cPart[1].c_str(), nullptr, 10)), cPart[2], cPart[3], cPart[4]});
        else if (what == "book" && cPart.size() >= 5)
            Shelve({static_cast<uint32_t>(std::strtoul(cPart[1].c_str(), nullptr, 10)), cPart[2], cPart[3], cPart[4]});
        else if (what == "settle" && cPart.size() >= 3) // an outlaw who lives at his farm from now on
            m_world.ctx().at<NpcTalkService>().Settle(cPart[1], cPart[2], true);
        else if (what == "home" && cPart.size() >= 4)
            Furnish(cPart[1], cPart[2], cPart[3]);
        else if (what == "things" && cPart.size() >= 2)
            PutDown(cPart[1], cPart.size() >= 3 ? cPart[2] : "");
        else if (what == "key" && cPart.size() >= 2)
            HandKey(cPart[1]);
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
    if (!hasChest) // switched off, then it is a chest like any other
    {
        m_chest.reset();
        m_moved.clear();
    }
    static const std::map<std::string, uint8_t> s_modes{{"stay", NotifyDragonborn::kStay}, {"walk", NotifyDragonborn::kWalk}, {"sleep", NotifyDragonborn::kSleep}, {"follow", NotifyDragonborn::kFollow}, {"hunt", NotifyDragonborn::kHunt}, {"fly", NotifyDragonborn::kFly}};
    const auto cMode = s_modes.find(m_mode);
    m_state.Doing = cMode != s_modes.end() ? cMode->second : NotifyDragonborn::kAway;
    if (m_with.size() > 1 && m_with[0] == '#') // an NPC, by the server's own number
        m_state.PlayerServerId = static_cast<uint32_t>(std::strtoul(m_with.c_str() + 1, nullptr, 10));
    else if (const Player* pWith = m_with.empty() ? nullptr : FindPlayer(m_with); pWith && pWith->GetCharacter())
        m_state.PlayerServerId = World::ToInteger(*pWith->GetCharacter());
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
        notify.Strike = notify.IsMover ? m_state.Strike : GameId{};
        const uint64_t cTells = notify.Doing | notify.Looks << 8 | static_cast<uint64_t>(notify.Task) << 16 | static_cast<uint64_t>(notify.Thing.BaseId) << 24;
        auto& told = m_told[pPlayer->GetConnectionId()];
        if (!notify.IsMover && told == cTells && notify.Doing != NotifyDragonborn::kAway)
            continue;
        if (notify.Doing == NotifyDragonborn::kAway && told == kToldAway && !(leaves && pPlayer == pMover)) // whoever still has him hears it again
            continue;
        told = notify.Doing == NotifyDragonborn::kAway ? kToldAway : cTells;
        pPlayer->Send(notify);
    }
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
void DragonbornService::PutDown(const std::string& acEdition, const std::string& acThings) noexcept
{
    m_home.Things.clear();
    bool known = true;
    for (const auto& one : Split(acThings, ';'))
    {
        const auto cPart = Split(one, ',');
        if (cPart.size() != 5)
            continue;
        NotifyHome::Thing thing{};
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

// With his key or with a pick: the door doesn't stay open for the next one
void DragonbornService::OnLock(const PacketEvent<LockChangeRequest>& acMessage) noexcept
{
    std::string mod;
    const uint32_t cWhich = acMessage.Packet.Id.BaseId;
    if ((cWhich != kLibraryDoor && cWhich != kChest) || acMessage.Packet.IsLocked || !WorldFiles::ModIdToName(m_world, acMessage.Packet.Id.ModId, mod) || !IsHisDoor(mod, cWhich))
        return;
    m_lockAt[cWhich] = std::chrono::steady_clock::now() + (cWhich == kChest ? kChestOpenFor : kOpenFor);
    spdlog::info("{} opened the Dragonborn's {}", NameOf(acMessage.pPlayer), cWhich == kChest ? "chest" : "library");
}

void DragonbornService::LockAgain() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    for (const uint32_t cWhich : {kLibraryDoor, kChest})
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