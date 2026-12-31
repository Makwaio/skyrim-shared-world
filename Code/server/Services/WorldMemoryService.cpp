#include <Services/BattleService.h>
#include <Services/DragonbornService.h>
#include <Services/SlowReturn.h>
#include <Services/WorldMemoryService.h>
#include <Services/WorldStoreService.h>
#include <Services/WorldPeople.h>
#include <Services/WorldStartDead.h>
#include <Services/WorldTables.h>
#include <Services/RoamTables.h>

#include <GameServer.h>
#include <World.h>
#include <Components.h>

#include <Events/CharacterSpawnedEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/ActivateRequest.h>
#include <Messages/AssignObjectsResponse.h>
#include <Messages/LockChangeRequest.h>
#include <Messages/NotifyActorTeleport.h>
#include <Messages/NotifyActorsKilled.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/NotifyTradeItem.h>
#include <Messages/NotifyWorldAreas.h>
#include <Messages/NotifyWorldDrops.h>
#include <Messages/NotifyWorldMarks.h>
#include <Messages/RequestDeathStateChange.h>
#include <Messages/RequestInventoryChanges.h>
#include <Messages/RequestInventorySnapshot.h>
#include <Messages/RequestTradeItem.h>
#include <Messages/RequestWorldAreas.h>
#include <Messages/RequestWorldDrops.h>
#include <Messages/RequestWorldMarks.h>

#include <Setting.h>
#include <Structs/BattleLeader.h>
#include <Structs/CityGate.h>
#include <Structs/RestingPlaces.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace
{
Console::Setting uOutdoorEnemies{"Gameplay:uOutdoorEnemies", "How many enemies there are outdoors, in percent (100 to 300): 100 is the normal game, 200 twice as many. Never dragons", 200u};
Console::Setting uExtraEnemiesPerPlayer{"Gameplay:uExtraEnemiesPerPlayer", "How many more enemies there are indoors for each player after the first, in percent (0 to 100): 50 is half as many again for two and twice as many for three", 50u};

Console::Setting uReturnDays{"Gameplay:uReturnDays", "After how many in-game days people who were killed come back. 0 is the normal game, where those with a name of their own stay dead", 0u};
Console::Setting uVictimDays{"Battles:uVictimDays", "After how many in-game days people come back who were killed in a battle for their city, never later than Gameplay:uReturnDays. 0: like everybody else", 7u};

Console::Setting uVillagerReturnDays{"Gameplay:uVillagerReturnDays", "Killed villagers come back one by one, and a city, town or settlement that lost everybody is full again after this many in-game days. 0: like everybody else", 7u};
Console::Setting uVillagerLeastHours{"Gameplay:uVillagerLeastHours", "A killed villager stays dead for this many in-game hours at least", 24u};
Console::Setting bTidyTowns{"Gameplay:bTidyTowns", "The people of a town carry their dead to one place and bury them there after some days", true};
Console::Setting uBuryDays{"Gameplay:uBuryDays", "After how many in-game days the dead that were carried away are buried", 3u};
Console::Setting uEnemyReturnDays{"Gameplay:uEnemyReturnDays", "After how many in-game days killed people without a name of their own (bandits, draugr and the like, guards not) come back. 0 is like everybody else", 7u};
Console::Setting uRefillDays{"Gameplay:uRefillDays", "After how many in-game days looted containers fill up again. Never those of the game that stay empty, those of mods, or those a player has put something in. 0 is never", 7u};
Console::Setting uCreatureReturnDays{"Gameplay:uCreatureReturnDays", "After how many in-game days killed animals and creatures come back: wolves, deer, rabbits, trolls, giants, draugr, dragons and the like. 0: like people", 7u};

constexpr double kDaysOutdoors = 10.0; // when the game itself refills a place nobody went back to
constexpr double kDaysIndoors = 30.0;  // the same for a place that was cleared
constexpr size_t kMaxAreaChanges = 50000;
constexpr double kHealDays = 3.0 / 24.0;     // wounds are gone after this many hours
constexpr double kRoutineDays = 1.0 / 24.0;  // people are where they were left for this long, then they go by their day
constexpr auto kRecallTime = std::chrono::seconds(8);
constexpr double kRoamDays = 3.0;      // roaming groups move on after this
constexpr uint32_t kRoamTag = 0xFFFFFFF0; // NotifySpawnEnemies::Tag of a roaming group: this mod id and the spot
constexpr uint32_t kAsleep = 0x80000000;  // in kCrowdBase: the one it stands next to lies in wait
constexpr float kRoamDistance = 5000.f;   // never in plain sight
constexpr float kRoamApart = 6000.f;      // between two groups: a bear and bandits in one clump looked silly (24/12)
constexpr auto kRoamAgain = std::chrono::seconds(120); // the same spot: they go when a player walks through a door
constexpr auto kRoamPause = std::chrono::seconds(20); // between two groups for the same player, never a burst of them
constexpr uint32_t kCustom = std::numeric_limits<uint32_t>::max();

uint32_t Mix(uint32_t a, uint32_t b, uint32_t c = 0) noexcept
{
    uint64_t x = (static_cast<uint64_t>(a) << 32 | b) + 0x9E3779B97F4A7C15ull * (c + 1ull);
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return static_cast<uint32_t>(x ^ (x >> 31));
}

// Where a form is in one of the tables, if it is
template <size_t N> bool FindIn(const WorldTable (&acTables)[N], const std::pair<std::string, uint32_t>& acKey, size_t& aTable, size_t& aIndex) noexcept
{
    for (size_t i = 0; i < N; ++i)
    {
        if (_stricmp(acTables[i].Plugin, acKey.first.c_str()) != 0)
            continue;
        const uint32_t* pEnd = acTables[i].pIds + acTables[i].Count;
        const uint32_t* pFound = std::lower_bound(acTables[i].pIds, pEnd, acKey.second);
        if (pFound == pEnd || *pFound != acKey.second)
            return false;
        aTable = i;
        aIndex = static_cast<size_t>(pFound - acTables[i].pIds);
        return true;
    }
    return false;
}

template <size_t N> bool IsIn(const WorldTable (&acTables)[N], const std::pair<std::string, uint32_t>& acKey) noexcept
{
    size_t table, index;
    return FindIn(acTables, acKey, table, index);
}

Vector<std::string> Split(const std::string& acText, char aSeparator) noexcept
{
    Vector<std::string> parts;
    std::istringstream stream(acText);
    std::string part;
    while (std::getline(stream, part, aSeparator))
        parts.push_back(part);
    return parts;
}

uint32_t ToId(const std::string& acText) noexcept
{
    return static_cast<uint32_t>(std::strtoul(acText.c_str(), nullptr, 16));
}

int32_t ToInt(const std::string& acText) noexcept
{
    return static_cast<int32_t>(std::strtol(acText.c_str(), nullptr, 10));
}

float ToFloat(const std::string& acText) noexcept
{
    return std::strtof(acText.c_str(), nullptr);
}

// What roams at a spot in one period: the group, and how many of each of it
void PickGroup(uint32_t aSpot, uint32_t aPeriod, uint32_t (&aCounts)[2], const RoamGroup*& apGroup) noexcept
{
    uint32_t total = 0;
    for (const auto& group : kRoamGroups)
        total += group.Biome == kRoamSpots[aSpot].Biome ? group.Weight : 0;
    apGroup = nullptr;
    if (!total)
        return;
    uint32_t pick = Mix(aSpot, aPeriod, 1) % total;
    for (const auto& group : kRoamGroups)
    {
        if (group.Biome != kRoamSpots[aSpot].Biome)
            continue;
        if (pick < group.Weight)
        {
            apGroup = &group;
            break;
        }
        pick -= group.Weight;
    }
    for (uint32_t i = 0; apGroup && i < 2; ++i)
    {
        const auto& member = apGroup->Members[i];
        aCounts[i] = member.Base ? member.Min + Mix(aSpot, aPeriod, 2 + i) % (member.Max - member.Min + 1u) : 0;
    }
}
} // namespace

WorldMemoryService::WorldMemoryService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&WorldMemoryService::OnUpdate>(this);
    m_spawnConnection = aDispatcher.sink<CharacterSpawnedEvent>().connect<&WorldMemoryService::OnCharacterSpawned>(this);
    m_deathConnection = aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&WorldMemoryService::OnDeath>(this);
    m_itemConnection = aDispatcher.sink<PacketEvent<RequestInventoryChanges>>().connect<&WorldMemoryService::OnItemMoved>(this);
    m_snapshotConnection = aDispatcher.sink<PacketEvent<RequestInventorySnapshot>>().connect<&WorldMemoryService::OnSnapshot>(this);
    m_lockConnection = aDispatcher.sink<PacketEvent<LockChangeRequest>>().connect<&WorldMemoryService::OnLockChanged>(this);
    m_activateConnection = aDispatcher.sink<PacketEvent<ActivateRequest>>().connect<&WorldMemoryService::OnActivated>(this);
    m_tradeConnection = aDispatcher.sink<PacketEvent<RequestTradeItem>>().connect<&WorldMemoryService::OnTradeItem>(this);
    m_marksConnection = aDispatcher.sink<PacketEvent<RequestWorldMarks>>().connect<&WorldMemoryService::OnMarks>(this);
    m_dropsConnection = aDispatcher.sink<PacketEvent<RequestWorldDrops>>().connect<&WorldMemoryService::OnDrops>(this);
    m_areasConnection = aDispatcher.sink<PacketEvent<RequestWorldAreas>>().connect<&WorldMemoryService::OnAreas>(this);

    for (uint32_t i = 0; i < std::size(kRoamSpots); ++i)
    {
        if (kRoamSpots[i].World == 0 && CityGate::IsWalledIn(kRoamSpots[i].X, kRoamSpots[i].Y))
            continue; // within the walls of a town
        const auto cCoords = GridCellCoords::CalculateGridCellCoords(static_cast<float>(kRoamSpots[i].X), static_cast<float>(kRoamSpots[i].Y));
        m_spotsByCell[{kRoamSpots[i].World, cCoords.X, cCoords.Y}].push_back(i);
    }
    if (m_world.GetWorldStoreService().IsEnabled())
        Load();
}

std::optional<WorldMemoryService::Key> WorldMemoryService::KeyOf(const GameId& acId) const noexcept
{
    std::string name;
    if (!acId || acId.ModId >= kRoamTag || !WorldFiles::ModIdToName(m_world, acId.ModId, name))
        return std::nullopt;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return Key{name, acId.BaseId};
}

GameId WorldMemoryService::IdOf(uint32_t aTableId) const noexcept
{
    const uint32_t cPlugin = (aTableId & ~kAsleep) >> 24;
    uint32_t modId = 0;
    if (cPlugin >= std::size(kWorldPlugins) || !WorldFiles::ModNameToId(m_world, kWorldPlugins[cPlugin], modId))
        return GameId{};
    return GameId(modId, aTableId & 0xFFFFFF);
}

uint32_t WorldMemoryService::CountPlayers() const noexcept
{
    uint32_t count = 0;
    for (const Player* pPlayer : m_world.GetPlayerManager())
        count += m_world.GetWorldStoreService().IsInWorld(pPlayer) ? 1 : 0;
    return count;
}

// ---- Who was killed ---------------------------------------------------------------------------------------------

bool WorldMemoryService::IsOver(const Key& acKey, double aAge, bool aInterior, bool aObject) const noexcept
{
    if (aObject)
    {
        // Only the game's own containers that fill up in the game too, and never one a player has put something in
        const auto cRefill = uRefillDays.value_as<uint32_t>();
        const bool cOfTheGame = acKey.first == "skyrim.esm" || acKey.first == "dawnguard.esm" || acKey.first == "dragonborn.esm";
        return cRefill && cOfTheGame && m_age - aAge >= cRefill && !IsIn(kKeepChests, acKey) && !m_stored.count(acKey);
    }
    if (m_age - aAge < (aInterior ? kDaysIndoors : kDaysOutdoors))
        return false;
    return !IsIn(kNeverBack, acKey);
}

// People with a name of their own come back after some days, unless they died for a story. So do ordinary people and enemies
// outdoors. Ordinary ones indoors come back with the rest of the place.
bool WorldMemoryService::IsGuard(const Key& acKey) const noexcept
{
    static const std::set<uint32_t> s_guards = []() {
        std::set<uint32_t> guards;
        for (const BattleGround& ground : BattleGround::All())
            guards.insert(ground.Guards.begin(), ground.Guards.end());
        return guards;
    }();
    return acKey.first == "skyrim.esm" && s_guards.count(acKey.second);
}

bool WorldMemoryService::IsWatched(const KillRecord& acRecord) const noexcept
{
    if (!acRecord.HasPlace())
        return false;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto& cCell = pPlayer->GetCellComponent().Cell;
        if (cCell && !acRecord.Cell.empty() && FormText(cCell) == acRecord.Cell)
            return true;
    }
    return !acRecord.World.empty() && IsPlayerNear(acRecord.Position, 8000.f);
}

// Everybody who is dead, or those of one city, at once. Who died for a quest stays dead, and who lay there from the start.
uint32_t WorldMemoryService::RaiseAll(const std::string& acCity) noexcept
{
    std::set<uint32_t> city;
    if (!acCity.empty())
    {
        std::string text, line;
        if (!WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / ("people-" + acCity + ".txt"), text))
            return 0;
        std::istringstream lines(text);
        while (std::getline(lines, line))
        {
            std::istringstream fields(line);
            std::string who;
            fields >> who;
            city.insert(ToId(who) & 0xFFFFFF);
        }
    }
    std::set<Key> raised;
    for (auto it = m_kills.begin(); it != m_kills.end();)
    {
        const Key& key = it->first;
        if (it->second.Story || IsIn(kStartDead, key) || DragonbornService::IsHim(key.first, key.second) || (!acCity.empty() && !city.count(key.second)))
        {
            ++it;
            continue;
        }
        raised.insert(key);
        m_here.erase(key);
        m_revived.insert(key);
        it = m_kills.erase(it);
    }
    if (acCity.empty())
    {
        for (auto& [key, record] : m_objects)
            record.Age -= uRefillDays.value_as<uint32_t>() + 1; // what may fill up again does so now
        m_objectsDirty = true;
    }
    if (raised.empty())
        return 0;
    m_killsDirty = true;
    SaveKills();
    for (auto entity : m_world.view<CharacterComponent, OwnerComponent, FormIdComponent>())
    {
        Player* pOwner = m_world.get<OwnerComponent>(entity).GetOwner();
        const auto cKey = KeyOf(m_world.get<FormIdComponent>(entity).Id);
        if (pOwner && cKey && raised.count(*cKey))
            Remind(pOwner, entity);
    }
    return static_cast<uint32_t>(raised.size());
}

bool WorldMemoryService::IsStoryDeath(const std::string& acPlugin, uint32_t aId) const noexcept
{
    const auto it = m_kills.find({acPlugin, aId});
    return it != m_kills.end() && it->second.Story;
}

void WorldMemoryService::GiveTurns() noexcept
{
    const auto cDays = uVillagerReturnDays.value_as<uint32_t>();
    if (!cDays)
        return;
    std::map<uint8_t, double> last;
    std::vector<std::pair<uint8_t, std::map<Key, KillRecord>::iterator>> waiting;
    for (auto it = m_kills.begin(); it != m_kills.end(); ++it)
    {
        const auto& [key, record] = *it;
        const auto cHome = SlowReturn::Home(key.first, key.second);
        if (!cHome || record.Story || record.Found || IsIn(kStartDead, key) || DragonbornService::IsHim(key.first, key.second))
            continue;
        if (record.Turn > 0.)
            last[*cHome] = std::max(last[*cHome], record.Turn);
        // How long a side is without its leader is the war's business
        else if (std::ranges::none_of(BattleLeader::All(), [&](const BattleLeader& acLeader) { return acLeader.Id == key.second && key.first == acLeader.cpPlugin; }))
            waiting.emplace_back(*cHome, it);
    }
    std::stable_sort(waiting.begin(), waiting.end(), [](const auto& acOne, const auto& acOther) { return acOne.second->second.Age < acOther.second->second.Age; });
    for (auto& [home, it] : waiting)
    {
        it->second.Turn = last[home] = SlowReturn::Turn(home, m_age, last[home], cDays);
        m_killsDirty = true;
        spdlog::info("Shared world: {}:{:06x} of place {} is dead, their turn is in {:.2f} days", it->first.first, it->first.second, home, it->second.Turn - m_age);
    }
}

bool WorldMemoryService::IsBack(const Key& acKey, const KillRecord& acRecord) const noexcept
{
    if (DragonbornService::IsHim(acKey.first, acKey.second)) // on the third day
        return m_age - acRecord.Age >= 2.9;
    // A battle takes more people at once than a city can do without for that long
    const auto cReturn = uReturnDays.value_as<uint32_t>(), cVictims = acRecord.Victim ? uVictimDays.value_as<uint32_t>() : 0u;
    const uint32_t cDays = cVictims && (!cReturn || cVictims < cReturn) ? cVictims : cReturn;
    if (acRecord.Story)
        return false;
    if (acRecord.Turn > 0. && uVillagerReturnDays.value_as<uint32_t>())
        return SlowReturn::IsDue(m_age, acRecord.Turn, acRecord.Age, uVillagerLeastHours.value_as<uint32_t>() / 24.) && !IsWatched(acRecord); // nobody gets up in front of a player
    if (const uint32_t cBeastDays = acRecord.Beast ? uCreatureReturnDays.value_as<uint32_t>() : 0u; cBeastDays && !acRecord.Found && !IsIn(kStartDead, acKey))
        return m_age - acRecord.Age >= (cDays ? std::min(cDays, cBeastDays) : cBeastDays);
    // Everybody who was killed: people, bandits and creatures, in every place, also those the game itself never brings back (28/12)
    if (cDays && !acRecord.Found && !IsIn(kStartDead, acKey))
    {
        const auto cEnemy = uEnemyReturnDays.value_as<uint32_t>();
        if (cEnemy && cEnemy < cDays && !IsIn(kPeople, acKey) && !IsIn(kChildren, acKey) && !IsGuard(acKey))
            return m_age - acRecord.Age >= cEnemy && !IsWatched(acRecord); // nobody gets up in front of a player
        return m_age - acRecord.Age >= cDays;
    }
    return IsOver(acKey, acRecord.Age, acRecord.Interior, false);
}

std::optional<std::pair<std::string, glm::vec3>> WorldMemoryService::WhereLeft(const std::string& acPlugin, uint32_t aId) const noexcept
{
    const auto it = m_npcs.find({acPlugin, aId});
    if (it == m_npcs.end() || it->second.Interior || m_age - it->second.Age >= kDaysOutdoors)
        return std::nullopt;
    return std::pair{it->second.World, it->second.Position};
}

bool WorldMemoryService::IsKilled(const std::string& acPlugin, uint32_t aId) const noexcept
{
    const auto it = m_kills.find({acPlugin, aId});
    return it != m_kills.end() && !IsBack(it->first, it->second);
}

bool WorldMemoryService::DiedForStory(const std::string& acPlugin, uint32_t aId) const noexcept
{
    const auto it = m_kills.find({acPlugin, aId});
    return it != m_kills.end() && it->second.Story;
}

bool WorldMemoryService::KillFar(const std::string& acPlugin, uint32_t aId, bool aIsLair, bool aIsForQuest, bool aIsVictim) noexcept
{
    const Key cKey{acPlugin, aId};
    uint32_t modId = 0;
    if ((aIsLair ? IsIn(kNeverBack, cKey) || IsIn(kChildren, cKey) : !IsIn(kPeople, cKey)) || IsKilled(acPlugin, aId) || !WorldFiles::ModNameToId(m_world, acPlugin, modId) || (!aIsForQuest && m_world.GetWorldStoreService().IsInQuest(GameId(modId, aId))))
        return false;
    // In front of players it has to happen for real
    for (auto entity : m_world.view<CharacterComponent, FormIdComponent>())
    {
        if (KeyOf(m_world.get<FormIdComponent>(entity).Id) == cKey)
            return false;
    }
    m_kills[cKey] = {m_age, aIsLair};
    m_kills[cKey].Victim = aIsVictim;
    m_revived.erase(cKey);
    m_killsDirty = true;
    GiveTurns();
    return true;
}

bool WorldMemoryService::WasKilled(const GameId& acId, bool& aStrip) noexcept
{
    const auto cKey = KeyOf(acId);
    if (!cKey)
        return false;
    const auto it = m_kills.find(*cKey);
    if (it == m_kills.end())
        return false;
    if (DragonbornService::IsHim(cKey->first, cKey->second)) // his own mind knows when he is back, this would kill him again
    {
        m_kills.erase(it);
        m_killsDirty = true;
        return false;
    }
    if (IsBack(*cKey, it->second))
    {
        if (!it->second.Found && !IsIn(kStartDead, *cKey))
            m_revived.insert(*cKey); // some games, and the world save, may still have them dead
        m_kills.erase(it);
        m_killsDirty = true;
        return false;
    }
    // The body was looted when it happened. Whoever never comes back keeps what they carry, someone may need it.
    aStrip = !IsIn(kNeverBack, *cKey);
    return true;
}

void WorldMemoryService::OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept
{
    const auto cEntity = static_cast<entt::entity>(acMessage.Packet.Id);
    if (!m_world.valid(cEntity) || !m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(cEntity);
    const auto* pOwner = m_world.try_get<OwnerComponent>(cEntity);
    if (!pCharacter || !pOwner || pCharacter->IsPlayer() || !pOwner->IsCurrentOwner(acMessage.pPlayer, acMessage.Packet.OwnershipEpoch))
        return;

    if (pCharacter->SpawnTag.ModId == kRoamTag)
    {
        if (acMessage.Packet.IsDead && pCharacter->SpawnTag.BaseId < std::size(kRoamSpots))
        {
            const uint32_t cPeriod = RoamPeriod(pCharacter->SpawnTag.BaseId);
            RoamRecord& record = m_roamers[pCharacter->SpawnTag.BaseId];
            if (record.Period != cPeriod)
                record = {cPeriod, 0};
            ++record.Killed;
            m_killsDirty = true;
        }
        return;
    }

    const auto* pForm = m_world.try_get<FormIdComponent>(cEntity);
    const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
    if (!cKey)
        return; // made by the game for one visit
    if (DragonbornService::IsHim(cKey->first, cKey->second))
        return;
    m_changedBodies.insert(acMessage.Packet.Id);
    const auto it = m_kills.find(*cKey);
    if (!acMessage.Packet.IsDead)
    {
        if (it != m_kills.end())
        {
            m_kills.erase(it);
            m_killsDirty = true;
        }
        return;
    }
    // Brought back since, and the game that has just got them still shows the body: nobody killed them, so they get up there too
    if (!acMessage.Packet.KillerId && m_revived.count(*cKey) && std::chrono::steady_clock::now() - pOwner->Since < std::chrono::seconds(20))
    {
        spdlog::info("{} still has {}:{:06x} dead, they were brought back", acMessage.pPlayer->GetUsername().c_str(), cKey->first, cKey->second);
        NotifyActorsKilled notify{};
        notify.Actors.push_back({pForm->Id, false, false, {}, true});
        acMessage.pPlayer->Send(notify);
        return;
    }
    // Killed again to match the record: that doesn't make it any newer
    if (it != m_kills.end() && !IsBack(*cKey, it->second))
        return;
    const auto* pCell = m_world.try_get<CellIdComponent>(cEntity);
    const bool cHasName = IsIn(kPeople, *cKey) || IsIn(kChildren, *cKey);
    KillRecord& record = m_kills[*cKey] = {m_age, pCell && pCell->IsInInteriorCell()};
    record.Story = (cHasName || IsIn(kNeverBack, *cKey)) && m_world.GetWorldStoreService().IsInQuest(pForm->Id);
    record.Beast = acMessage.Packet.IsBeast;
    record.Victim = m_world.ctx().at<BattleService>().IsVictim(cEntity, cHasName);
    m_diedHere.insert(acMessage.Packet.Id);
    m_revived.erase(*cKey);
    m_here.erase(*cKey);
    m_killsDirty = true;
    GiveTurns();
}

bool WorldMemoryService::BringBack(const std::string& acPlugin, uint32_t aId, bool aIsHere) noexcept
{
    const Key cKey{acPlugin, aId};
    if (!m_kills.erase(cKey))
        return false;
    if (aIsHere)
        m_here.insert(cKey);
    else
        m_here.erase(cKey);
    m_revived.insert(cKey);
    m_killsDirty = true;
    for (auto entity : m_world.view<CharacterComponent, OwnerComponent, FormIdComponent>())
    {
        Player* pOwner = m_world.get<OwnerComponent>(entity).GetOwner();
        if (pOwner && KeyOf(m_world.get<FormIdComponent>(entity).Id) == cKey)
            Remind(pOwner, entity);
    }
    return true;
}

namespace
{
bool IsSame(const std::string& acLeft, const std::string& acRight) noexcept
{
    return acLeft.size() == acRight.size() && std::equal(acLeft.begin(), acLeft.end(), acRight.begin(), [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
}
}

bool WorldMemoryService::TakeDrop(uint32_t aId, const std::string& acItem) noexcept
{
    const auto it = m_drops.find(aId);
    if (it == m_drops.end() || it->second.Taken || !Resolve(it->second) || !IsSame(FormText(it->second.Drop.Item.BaseId), acItem))
        return false;
    it->second.Taken = true;
    it->second.Age = m_age;
    m_justTaken[aId] = std::chrono::steady_clock::now(); // whoever reaches for it in this moment is too late
    m_dropsDirty = true;
    WorldDrop gone{};
    gone.Id = aId;
    gone.Kind = WorldDrop::kGone;
    SendDrops({gone}, nullptr, nullptr);
    return true;
}

std::string WorldMemoryService::TakeLeft(uint32_t aId, const std::string& acPlugin, int32_t& aCount) noexcept
{
    const auto it = m_drops.find(aId);
    if (it == m_drops.end() || it->second.Taken || !Resolve(it->second))
        return {};
    const std::string cRoom = FormText(it->second.Drop.Cell), cItem = FormText(it->second.Drop.Item.BaseId);
    const auto cBar = cRoom.find('|');
    if (cBar == std::string::npos || cItem == "-" || !IsSame(cRoom.substr(0, cBar), acPlugin))
        return {};
    aCount = std::max(1, it->second.Drop.Item.Count);
    return TakeDrop(aId, cItem) ? cItem : std::string();
}

bool WorldMemoryService::PutRight(const std::string& acPlugin, uint32_t aId, const glm::vec3& acPosition, const glm::vec3& acRotation) noexcept
{
    uint32_t modId = 0;
    if (!WorldFiles::ModNameToId(m_world, acPlugin, modId))
        return false;
    for (auto& [place, record] : m_areas)
    {
        if (place.first.second != aId || place.second != AreaChange::kPlaceSlot || !IsSame(place.first.first, acPlugin))
            continue;
        for (int i = 0; i < 3; ++i)
        {
            record.Change.Position[i] = acPosition[i];
            record.Change.Rotation[i] = acRotation[i];
        }
        record.Age = m_age;
        record.By = 0;
        record.At = std::chrono::steady_clock::now(); // whoever still sees it on the floor in this moment is corrected
        m_areasDirty = true;
        AreaChange change = record.Change;
        change.Id = GameId(modId, aId);
        SendAreas({change}, nullptr, nullptr);
        return true;
    }
    return false;
}

bool WorldMemoryService::TakeFromChest(const std::string& acPlugin, uint32_t aId, const std::string& acItem) noexcept
{
    const Key cKey{acPlugin, aId};
    bool isTaken = false;
    // Out of the games that have the chest right now
    for (auto entity : m_world.view<ObjectComponent, FormIdComponent, InventoryComponent>())
    {
        if (KeyOf(m_world.get<FormIdComponent>(entity).Id) != cKey)
            continue;
        auto& content = m_world.get<InventoryComponent>(entity).Content;
        const auto cEntries = content.Entries;
        for (auto entry : cEntries)
        {
            if (entry.Count <= 0 || !IsSame(FormText(entry.BaseId), acItem))
                continue;
            entry.Count = -entry.Count;
            content.AddOrRemoveEntry(entry);
            NotifyInventoryChanges notify{};
            notify.ServerId = World::ToInteger(entity);
            notify.Item = entry;
            GameServer::Get()->SendToPlayersInRange(notify, entity);
            isTaken = true;
        }
    }
    // And out of what the world remembers of it
    if (const auto it = m_objects.find(cKey); it != m_objects.end())
    {
        ObjectRecord& record = it->second;
        if (!record.Lines.empty()) // as it is in the file, see TakeFromFar
        {
            std::string left;
            for (const auto& line : Split(record.Lines, '\n'))
            {
                const auto cFields = Split(line, '\t');
                if (cFields.size() > 1 && IsSame(cFields[1], acItem))
                    isTaken = m_objectsDirty = true;
                else if (!line.empty())
                    left += line + "\n";
            }
            record.Lines = std::move(left);
        }
        else
        {
            const size_t cBefore = record.Content.Entries.size();
            record.Content.RemoveByFilter([&](const Inventory::Entry& acEntry) { return IsSame(FormText(acEntry.BaseId), acItem); });
            if (record.Content.Entries.size() != cBefore)
                isTaken = m_objectsDirty = true;
        }
    }
    return isTaken;
}

bool WorldMemoryService::TakeFromFar(const std::string& acPlugin, uint32_t aId, const std::string& acItem) noexcept
{
    const Key cKey{acPlugin, aId};
    const auto it = m_npcs.find(cKey);
    if (it == m_npcs.end() || acItem.empty())
        return false;
    for (auto entity : m_world.view<CharacterComponent, FormIdComponent>())
    {
        if (KeyOf(m_world.get<FormIdComponent>(entity).Id) == cKey)
            return false; // somebody's game has them, there it has to happen for real
    }
    const auto cLower = [](std::string aText)
    {
        std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return aText;
    };
    const std::string cItem = cLower(acItem);
    NpcRecord& record = it->second;
    bool taken = false;
    if (!record.Lines.empty()) // as it is in the file: read in, whatever comes from a plugin that isn't known yet would be lost
    {
        std::string left;
        for (const auto& line : Split(record.Lines, '\n'))
        {
            const auto cFields = Split(line, '\t');
            if (cFields.size() > 1 && cLower(cFields[1]) == cItem)
                taken = true;
            else if (!line.empty())
                left += line + "\n";
        }
        record.Lines = std::move(left);
    }
    else
    {
        const size_t cBefore = record.Content.Entries.size();
        record.Content.RemoveByFilter([&](const Inventory::Entry& acEntry) { return cLower(FormText(acEntry.BaseId)) == cItem; });
        taken = record.Content.Entries.size() != cBefore;
    }
    if (!taken)
        return false;
    record.By = 0; // the game that had them last still has them with it
    m_npcsDirty = true;
    return true;
}

// The server window's /revive: someone who was killed is alive again for everybody
void WorldMemoryService::Revive(const std::string& acLine) noexcept
{
    auto out = spdlog::get("ConOut");
    std::istringstream stream(acLine);
    std::string id, plugin, where;
    stream >> id >> plugin >> where;
    if (id == "all") // "/revive all": everybody, everywhere
    {
        out->info("{} brought back", RaiseAll({}));
        return;
    }
    // "/revive city whiterun": everybody dead on world/people-whiterun.txt, at once
    if (id == "city")
    {
        std::string text, line;
        if (plugin.empty() || !WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / ("people-" + plugin + ".txt"), text))
        {
            out->error("/revive city <name>: there is no list world/people-<name>.txt");
            return;
        }
        std::istringstream lines(text);
        uint32_t count = 0;
        while (std::getline(lines, line))
        {
            std::istringstream fields(line);
            std::string who, from;
            fields >> who >> from;
            std::string lower = from;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (!from.empty() && m_kills.count({lower, ToId(who) & 0xFFFFFF}))
            {
                Revive(who + " " + from);
                ++count;
            }
        }
        out->info("{} brought back in {}", count, plugin);
        return;
    }
    const uint32_t cId = ToId(id) & 0xFFFFFF;
    if (!cId)
    {
        out->error("/revive <id> [plugin]     for example: /revive 01AA5C Skyrim.esm");
        return;
    }
    if (plugin.empty())
        plugin = "skyrim.esm";
    std::transform(plugin.begin(), plugin.end(), plugin.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const Key cKey{plugin, cId};
    const bool cKnown = m_kills.erase(cKey) != 0;
    m_revived.insert(cKey);
    if (where == "here")
        m_here.insert(cKey);
    else
        m_here.erase(cKey);
    SaveKills();
    out->info("{:06X} {} comes back when a player gets near ({})", cId, plugin, cKnown ? "they were on the list of the dead" : "they weren't on the list of the dead");

    for (auto entity : m_world.view<CharacterComponent, OwnerComponent, FormIdComponent>())
    {
        Player* pOwner = m_world.get<OwnerComponent>(entity).GetOwner();
        if (pOwner && KeyOf(m_world.get<FormIdComponent>(entity).Id) == cKey)
            Remind(pOwner, entity);
    }
}

bool WorldMemoryService::IsBroughtBack(const GameId& acId) const noexcept
{
    const auto cKey = KeyOf(acId);
    return cKey && m_revived.count(*cKey) && !m_kills.count(*cKey);
}

void WorldMemoryService::LiesFromStart(const entt::entity aEntity) noexcept
{
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    const auto* pCell = m_world.try_get<CellIdComponent>(aEntity);
    const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
    if (!cKey || IsIn(kPeople, *cKey) || DragonbornService::IsHim(cKey->first, cKey->second))
        return;
    m_revived.erase(*cKey);
    auto [it, isNew] = m_kills.try_emplace(*cKey);
    if (isNew)
        it->second = {m_age, pCell && pCell->IsInInteriorCell()};
    it->second.Found = true;
    m_killsDirty = true;
    spdlog::info("Shared world: {}:{:06x} is a body that lies there from the start", cKey->first, cKey->second);
}

bool WorldMemoryService::TellRevived(Player* apPlayer, const entt::entity aEntity) noexcept
{
    auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    if (!pCharacter || !pForm || pCharacter->IsPlayer() || !IsBroughtBack(pForm->Id))
        return false;
    pCharacter->SetDead(true); // as that game has it, and Remind sets it right again
    Remind(apPlayer, aEntity);
    return true;
}

// Someone's game loaded this NPC first and has it alive
void WorldMemoryService::Remind(Player* apPlayer, entt::entity aEntity) noexcept
{
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    if (!pCharacter || !pForm || pCharacter->IsPlayer())
        return;

    bool strip = false;
    if (WasKilled(pForm->Id, strip))
    {
        KillRecord& record = m_kills[*KeyOf(pForm->Id)];
        if (pCharacter->IsDead() && !record.HasBody && !record.Carried)
            return;
        if (!record.Lines.empty())
        {
            record.Body = ReadItems(record.Lines, true);
            record.Lines.clear();
        }
        // Their game rolls new loot for it: nothing of that is what's really there
        if (record.HasBody || strip)
            m_reminded[World::ToInteger(aEntity)] = std::chrono::steady_clock::now();
        NotifyActorsKilled notify{};
        notify.Actors.push_back({pForm->Id, strip, record.HasBody, record.Body});
        // One that died where its game saw it lies right already. Alive here, or carried away since: not
        if (!pCharacter->IsDead() || record.Carried)
            AddPlace(notify.Actors.back(), record);
        apPlayer->Send(notify);
        return;
    }
    if (!pCharacter->IsDead())
    {
        SendCompany(apPlayer, aEntity);
        return;
    }
    // Dead in the world save they loaded, but brought back since
    if (const auto cKey = KeyOf(pForm->Id); cKey && m_revived.count(*cKey))
    {
        NotifyActorsKilled notify{};
        notify.Actors.push_back({pForm->Id, false, false, {}, true, m_here.count(*cKey) != 0});
        // Every game that is in the world: another one keeps the body otherwise and brings it along dead later (the courier, 14:08, 28/12)
        apPlayer->Send(notify);
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (pPlayer != apPlayer && m_world.GetWorldStoreService().IsInWorld(pPlayer))
                pPlayer->Send(notify);
        }
        m_world.get<CharacterComponent>(aEntity).SetDead(false);
        constexpr uint32_t kHealth = 24;
        if (auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity))
        {
            auto& values = pValues->CurrentActorValues;
            const auto max = values.ActorMaxValuesList.find(kHealth);
            if (max != values.ActorMaxValuesList.end() && max->second > 0.f && values.ActorValuesList[kHealth] <= 0.f)
                values.ActorValuesList[kHealth] = max->second;
        }
    }
    // A body that lay there from the start. Every game rolls its own clothes and gold for it: what the first one has is
    // what's on it from now on, and what is taken from it stays gone.
    else if (const auto* pContent = m_world.try_get<InventoryComponent>(aEntity); cKey && pContent && !pContent->Content.Entries.empty() && pCharacter->SpawnTag.ModId != kRoamTag)
    {
        const auto* pCell = m_world.try_get<CellIdComponent>(aEntity);
        KillRecord& record = m_kills[*cKey];
        record = {m_age, pCell && pCell->IsInInteriorCell(), true, true};
        record.Body = pContent->Content;
        m_killsDirty = true;
    }
}

void WorldMemoryService::OnCharacterSpawned(const CharacterSpawnedEvent& acEvent) noexcept
{
    const auto* pOwner = m_world.try_get<OwnerComponent>(acEvent.Entity);
    if (pOwner && pOwner->GetOwner() && m_world.GetWorldStoreService().IsInWorld(pOwner->GetOwner()))
        Remind(pOwner->GetOwner(), acEvent.Entity);
}

void WorldMemoryService::OnPlayerInWorld(Player* apPlayer) noexcept
{
    // Their game asked for the NPCs and chests around them a moment before it was known to have the world
    Vector<entt::entity> characters;
    for (auto entity : m_world.view<CharacterComponent, OwnerComponent, FormIdComponent>())
    {
        if (m_world.get<OwnerComponent>(entity).GetOwner() == apPlayer)
            characters.push_back(entity);
    }
    for (auto entity : characters)
    {
        if (RecallNpc(apPlayer, entity))
            m_world.GetCharacterService().CorrectOwner(apPlayer, entity);
        Remind(apPlayer, entity);
    }

    AssignObjectsResponse response{};
    const auto cObjects = m_world.view<ObjectComponent, FormIdComponent, InventoryComponent, CellIdComponent>();
    for (auto entity : cObjects)
    {
        auto& object = cObjects.get<ObjectComponent>(entity);
        if (object.pLastSender != apPlayer)
            continue;
        const auto& formId = cObjects.get<FormIdComponent>(entity).Id;
        auto& content = cObjects.get<InventoryComponent>(entity).Content;
        ObjectData data{};
        if (NeedsRefill(apPlayer, formId, false))
        {
            data.Id = formId;
            data.Refill = true;
            response.Objects.push_back(data);
            continue;
        }
        if (!RecallObject(apPlayer, formId, object.CurrentLockData, content))
            continue;
        data.Id = formId;
        data.ServerId = World::ToInteger(entity);
        data.CurrentLockData = object.CurrentLockData;
        data.CurrentInventory = content;
        response.Objects.push_back(data);
    }
    if (!response.Objects.empty())
        apPlayer->Send(response);

    Vector<WorldMark> marks;
    for (const auto& [key, record] : m_marks)
    {
        uint32_t modId = 0;
        if (WorldFiles::ModNameToId(m_world, key.first, modId))
            marks.push_back({GameId(modId, key.second), record.Kind == WorldMark::kTurned ? static_cast<uint8_t>(WorldMark::kTurnedBefore) : record.Kind, record.Keep, record.Interior, record.Turns});
    }
    for (const auto& [key, record] : m_scripts)
    {
        uint32_t modId = 0;
        if (!record.Keep && m_age - record.Age >= (record.Interior ? kDaysIndoors : kDaysOutdoors))
            continue;
        if (WorldFiles::ModNameToId(m_world, key.first, modId))
            marks.push_back({GameId(modId, key.second), WorldMark::kScript, record.Keep, record.Interior, 0, {}, record.Count, record.State.c_str()});
    }
    for (const auto& [key, value] : m_values)
    {
        uint32_t modId = 0;
        if (WorldFiles::ModNameToId(m_world, key.first, modId))
            marks.push_back({GameId(modId, key.second), WorldMark::kValue, true, false, 0, {}, value});
    }
    for (const auto& [key, record] : m_rolls)
    {
        uint32_t modId = 0;
        const GameId cBase = FormFromText(record.Base);
        if (cBase && WorldFiles::ModNameToId(m_world, key.first, modId))
            marks.push_back({GameId(modId, key.second), WorldMark::kRolled, record.Keep, record.Interior, 0, cBase});
    }
    SendMarks(marks, apPlayer, nullptr);

    Vector<WorldDrop> drops;
    for (auto& [id, record] : m_drops)
    {
        if (!Resolve(record))
            continue;
        drops.push_back(record.Drop);
        drops.back().Kind = record.Taken ? WorldDrop::kWasThere : WorldDrop::kThere;
    }
    SendDrops(drops, apPlayer, nullptr);

    Vector<AreaChange> changes;
    for (const auto& [key, record] : m_areas)
    {
        uint32_t modId = 0;
        if (!WorldFiles::ModNameToId(m_world, key.first.first, modId))
            continue;
        changes.push_back(record.Change);
        changes.back().Id = GameId(modId, key.first.second);
    }
    SendAreas(changes, apPlayer, nullptr);
}

bool WorldMemoryService::WasJustPickedUp(const GameId& acForm) const noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    return std::any_of(m_justTaken.begin(), m_justTaken.end(), [&](const auto& acTaken) {
        const auto it = m_drops.find(acTaken.first);
        return it != m_drops.end() && it->second.Drop.Item.BaseId == acForm && cNow - acTaken.second < std::chrono::seconds(60);
    });
}

// ---- Places ---------------------------------------------------------------------------------------------------------

void WorldMemoryService::SendAreas(const Vector<AreaChange>& acChanges, const Player* apOnly, const Player* apExcept) const noexcept
{
    for (size_t i = 0; i < acChanges.size(); i += AreaChange::kPerMessage)
    {
        NotifyWorldAreas notify{};
        notify.Changes.assign(acChanges.begin() + i, acChanges.begin() + std::min(acChanges.size(), i + AreaChange::kPerMessage));
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if ((!apOnly || pPlayer == apOnly) && pPlayer != apExcept && m_world.GetWorldStoreService().IsInWorld(pPlayer))
                pPlayer->Send(notify);
        }
    }
}

void WorldMemoryService::OnAreas(const PacketEvent<RequestWorldAreas>& acMessage) noexcept
{
    if (!m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    const auto cNow = std::chrono::steady_clock::now();
    const uint64_t cPlayer = acMessage.pPlayer->GetConnectionId();
    Vector<AreaChange> changes, corrections;
    for (const auto& change : acMessage.Packet.Changes)
    {
        const auto cKey = KeyOf(change.Id);
        if (!cKey || change.Kind >= AreaChange::kForget)
            continue;
        const std::pair cPlace{*cKey, change.Slot()};
        const auto it = m_areas.find(cPlace);
        // Both saw it fall, each in their own way. The first one counts, also when two reports cross on the way here.
        if (it != m_areas.end() && it->second.By != cPlayer && cNow - it->second.At < std::chrono::seconds(change.Kind == AreaChange::kMoved ? 10 : 3))
        {
            corrections.push_back(it->second.Change);
            corrections.back().Id = change.Id;
            continue;
        }
        if (it == m_areas.end() && m_areas.size() >= kMaxAreaChanges)
            continue;
        AreaChange kept = change;
        kept.Id = {};
        m_areas[cPlace] = {m_age, kept, cPlayer, cNow};
        m_areasDirty = true;
        changes.push_back(change);
    }
    SendAreas(changes, nullptr, acMessage.pPlayer);
    SendAreas(corrections, acMessage.pPlayer, nullptr);
}

void WorldMemoryService::ExpireAreas() noexcept
{
    Vector<AreaChange> over;
    for (auto it = m_areas.begin(); it != m_areas.end();)
    {
        const auto& record = it->second;
        if (record.Change.Keep || m_age - record.Age < (record.Change.Interior ? kDaysIndoors : kDaysOutdoors))
        {
            ++it;
            continue;
        }
        AreaChange change{};
        change.Kind = AreaChange::kForget;
        uint32_t modId = 0;
        if (WorldFiles::ModNameToId(m_world, it->first.first.first, modId))
        {
            change.Id = GameId(modId, it->first.first.second);
            over.push_back(change);
        }
        it = m_areas.erase(it);
        m_areasDirty = true;
    }
    SendAreas(over, nullptr, nullptr);
}

void WorldMemoryService::SaveAreas() noexcept
{
    std::string text = "# Places that aren't how the game made them: plugin, id, in-game day of this world, indoors, never resets, what (0 moved, 1 gone, 2 appeared, 3 location cleared), position, rotation\n";
    for (const auto& [key, record] : m_areas)
    {
        const auto& change = record.Change;
        text += fmt::format("area\t{}\t{:06X}\t{:.4f}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", key.first.first, key.first.second, record.Age, change.Interior ? 1 : 0, change.Keep ? 1 : 0, change.Kind, change.Position[0], change.Position[1], change.Position[2], change.Rotation[0], change.Rotation[1], change.Rotation[2]);
    }
    m_areasDirty = !WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "areas.txt", text); // blocked by a program that reads it: again the next time
}

// ---- Things taken, plants picked, doors ---------------------------------------------------------------------------

void WorldMemoryService::SendMarks(const Vector<WorldMark>& acMarks, const Player* apOnly, const Player* apExcept) const noexcept
{
    for (size_t i = 0; i < acMarks.size(); i += 1000)
    {
        NotifyWorldMarks notify{};
        notify.Marks.assign(acMarks.begin() + i, acMarks.begin() + std::min(acMarks.size(), i + 1000));
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if ((!apOnly || pPlayer == apOnly) && pPlayer != apExcept && m_world.GetWorldStoreService().IsInWorld(pPlayer))
                pPlayer->Send(notify);
        }
    }
}

Player* WorldMemoryService::GetFollowed(const GameId& acId) const noexcept
{
    if (m_hired.empty())
        return nullptr;
    const auto cKey = KeyOf(acId);
    const auto it = cKey ? m_hired.find(*cKey) : m_hired.end();
    return it != m_hired.end() ? m_world.GetPlayerManager().GetByConnectionId(static_cast<ConnectionId_t>(it->second)) : nullptr;
}

std::vector<std::pair<std::string, Player*>> WorldMemoryService::AllFollowed() const noexcept
{
    std::vector<std::pair<std::string, Player*>> all;
    for (const auto& [key, connection] : m_hired)
    {
        if (Player* pPlayer = m_world.GetPlayerManager().GetByConnectionId(static_cast<ConnectionId_t>(connection)))
            all.emplace_back(fmt::format("{}:{:06x}", key.first, key.second), pPlayer);
    }
    return all;
}

void WorldMemoryService::CheckFollowers() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (m_hired.empty() || cNow - m_followersCheckedAt < std::chrono::seconds(4))
        return;
    m_followersCheckedAt = cNow;
    std::vector<std::pair<entt::entity, Player*>> moves;
    for (const auto view = m_world.view<FormIdComponent, OwnerComponent, CharacterComponent>(); const auto entity : view)
    {
        Player* pFollowed = view.get<CharacterComponent>(entity).IsPlayer() ? nullptr : GetFollowed(view.get<FormIdComponent>(entity).Id);
        const auto& cOwner = view.get<OwnerComponent>(entity);
        if (!pFollowed || cOwner.GetOwner() == pFollowed || cNow < cOwner.FollowAfter)
            continue;
        // Too far away, and their game hasn't got them: it would say no, and they'd be gone for everyone
        const auto cBody = pFollowed->GetCharacter();
        const auto* pTheirs = cBody ? m_world.try_get<MovementComponent>(*cBody) : nullptr;
        const auto* pOwn = m_world.try_get<MovementComponent>(entity);
        if (!pTheirs || !pOwn || glm::distance(pTheirs->Position, pOwn->Position) < 7000.f)
            moves.emplace_back(entity, pFollowed);
    }
    for (const auto& [entity, pPlayer] : moves)
        m_world.GetCharacterService().GiveFollower(pPlayer, entity);
}

void WorldMemoryService::OnMarks(const PacketEvent<RequestWorldMarks>& acMessage) noexcept
{
    if (!m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    Vector<WorldMark> marks;
    for (const auto& mark : acMessage.Packet.Marks)
    {
        const auto cKey = KeyOf(mark.Id);
        if (!cKey || mark.Kind >= WorldMark::kTypeCount || mark.Kind == WorldMark::kBack || mark.Kind == WorldMark::kTurnedBefore)
            continue;
        if (mark.Kind == WorldMark::kUnlocked && DragonbornService::IsHisDoor(cKey->first, cKey->second)) // it locks itself again
            continue;
        if (mark.Kind == WorldMark::kHired || mark.Kind == WorldMark::kDismissed)
        {
            const uint64_t cPlayer = acMessage.pPlayer->GetConnectionId();
            const auto it = m_hired.find(*cKey);
            if (mark.Kind == WorldMark::kDismissed)
            {
                if (it != m_hired.end() && it->second == cPlayer)
                    m_hired.erase(it);
            }
            else if (it != m_hired.end() && it->second != cPlayer && m_world.GetPlayerManager().GetByConnectionId(static_cast<ConnectionId_t>(it->second)))
            {
                // One follower can't walk behind two players
                spdlog::info("Shared world: follower {:06X} is with another player already", cKey->second);
                SendMarks({{mark.Id, WorldMark::kDismissed}}, acMessage.pPlayer, nullptr);
            }
            else
                m_hired[*cKey] = cPlayer;
            continue;
        }
        if (mark.Kind == WorldMark::kRolled)
        {
            const auto it = m_rolls.find(*cKey);
            const GameId cKnown = it != m_rolls.end() ? FormFromText(it->second.Base) : GameId{};
            if (cKnown)
            {
                if (cKnown != mark.Base)
                    SendMarks({{mark.Id, WorldMark::kRolled, mark.Keep, mark.Interior, 0, cKnown}}, acMessage.pPlayer, nullptr);
                continue;
            }
            const std::string cText = mark.Base ? FormText(mark.Base) : "";
            if (!FormFromText(cText))
                continue;
            m_rolls[*cKey] = {m_age, mark.Interior, mark.Keep, cText};
            m_marksDirty = true;
            marks.push_back(mark);
            continue;
        }
        if (mark.Kind == WorldMark::kScript)
        {
            // To everyone as well, for the same reason as the numbers below
            const std::string cState = mark.State.c_str();
            if (cState.size() > 40 || !std::isfinite(mark.Value) || cState.find_first_of("\t\r\n") != std::string::npos)
                continue;
            m_scripts[*cKey] = {m_age, mark.Interior, mark.Keep, cState, mark.Value};
            m_marksDirty = true;
            SendMarks({mark}, nullptr, nullptr);
            continue;
        }
        if (mark.Kind == WorldMark::kValue)
        {
            // To everyone, also the one it came from: two games can change it at the same time, and then this order counts
            const auto it = m_values.find(*cKey);
            if (!std::isfinite(mark.Value) || (it != m_values.end() && it->second == mark.Value))
                continue;
            m_values[*cKey] = mark.Value;
            m_marksDirty = true;
            SendMarks({mark}, nullptr, nullptr);
            continue;
        }
        if (mark.Kind == WorldMark::kTurned)
        {
            // To everyone, also the one who turned it: this is how often it was, whoever did it
            auto& record = m_marks[*cKey];
            record = {m_age, mark.Kind, mark.Interior, mark.Keep, static_cast<uint8_t>((record.Turns + 1) % 3)};
            m_marksDirty = true;
            WorldMark turned = mark;
            turned.Turns = record.Turns;
            SendMarks({turned}, nullptr, nullptr);
            continue;
        }
        if (mark.Kind == WorldMark::kTaken && IsSame(cKey->first, "TogetherDragonbornHome.esp"))
        {
            const auto cNow = std::chrono::steady_clock::now();
            std::erase_if(m_taken, [cNow](const Taken& acTaken) { return cNow - acTaken.At > std::chrono::minutes(2); });
            if (m_taken.size() < 400)
                m_taken.push_back({std::string(acMessage.pPlayer->GetUsername().c_str()), cKey->first, cKey->second, cNow});
        }
        m_marks[*cKey] = {m_age, mark.Kind, mark.Interior, mark.Keep, mark.Turns};
        m_marksDirty = true;
        marks.push_back(mark);
    }
    if (!marks.empty())
        SendMarks(marks, nullptr, acMessage.pPlayer);
}

void WorldMemoryService::PutBack(const std::string& acPlugin, const std::vector<uint32_t>& acIds) noexcept
{
    Vector<WorldMark> back;
    uint32_t modId = 0;
    if (!WorldFiles::ModNameToId(m_world, acPlugin, modId))
        return;
    for (auto& [key, record] : m_marks)
    {
        if (record.Kind != WorldMark::kTaken || !IsSame(key.first, acPlugin) || std::find(acIds.begin(), acIds.end(), key.second) == acIds.end())
            continue;
        record.Kind = WorldMark::kBack;
        record.Age = m_age;
        back.push_back({GameId(modId, key.second), record.Kind, record.Keep, record.Interior});
    }
    if (back.empty())
        return;
    m_marksDirty = true;
    SendMarks(back, nullptr, nullptr);
    spdlog::info("Shared world: {} things of {} stand in their place again", back.size(), acPlugin);
}

// ---- Things dropped -------------------------------------------------------------------------------------------------

void WorldMemoryService::SendDrops(const Vector<WorldDrop>& acDrops, const Player* apOnly, const Player* apExcept) const noexcept
{
    for (size_t i = 0; i < acDrops.size(); i += 100)
    {
        NotifyWorldDrops notify{};
        notify.Drops.assign(acDrops.begin() + i, acDrops.begin() + std::min(acDrops.size(), i + 100));
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if ((!apOnly || pPlayer == apOnly) && pPlayer != apExcept && m_world.GetWorldStoreService().IsInWorld(pPlayer))
                pPlayer->Send(notify);
        }
    }
}

void WorldMemoryService::OnDrops(const PacketEvent<RequestWorldDrops>& acMessage) noexcept
{
    if (!m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    const auto cNow = std::chrono::steady_clock::now();
    std::erase_if(m_justTaken, [&](const auto& acTaken) { return cNow - acTaken.second > std::chrono::seconds(30); });
    Vector<WorldDrop> news;
    for (const auto& drop : acMessage.Packet.Drops)
    {
        if (drop.Kind == WorldDrop::kDropped)
        {
            if (!drop.Id || m_drops.count(drop.Id) || !drop.Cell == !drop.World || drop.Item.Count <= 0)
                continue;
            constexpr size_t kMost = 1500;
            if (m_drops.size() >= kMost)
            {
                // The oldest one stays where it is in each game, but is no longer kept the same
                m_drops.erase(std::min_element(m_drops.begin(), m_drops.end(), [](const auto& acA, const auto& acB) { return acA.second.Age < acB.second.Age; }));
            }
            m_drops[drop.Id] = {m_age, drop, {}};
            news.push_back(drop);
        }
        else if (drop.Kind == WorldDrop::kGone)
        {
            WorldDrop gone{};
            gone.Id = drop.Id;
            if (const auto it = m_drops.find(drop.Id); it != m_drops.end() && !it->second.Taken)
            {
                it->second.Taken = true;
                it->second.Age = m_age;
                m_justTaken[drop.Id] = cNow;
                gone.Kind = WorldDrop::kGone;
                news.push_back(gone);
            }
            else if (m_justTaken.count(drop.Id))
            {
                gone.Kind = WorldDrop::kTooLate;
                SendDrops({gone}, acMessage.pPlayer, nullptr);
            }
        }
    }
    if (news.empty())
        return;
    m_dropsDirty = true;
    SendDrops(news, nullptr, acMessage.pPlayer);
}

std::string WorldMemoryService::FormText(const GameId& acId) const noexcept
{
    std::string name;
    if (!acId || !WorldFiles::ModIdToName(m_world, acId.ModId, name))
        return "-";
    return fmt::format("{}|{:X}", name, acId.BaseId);
}

GameId WorldMemoryService::FormFromText(const std::string& acText) const noexcept
{
    const auto cBar = acText.find('|');
    uint32_t modId = 0;
    if (cBar == std::string::npos || !WorldFiles::ModNameToId(m_world, acText.substr(0, cBar), modId))
        return GameId{};
    return GameId(modId, ToId(acText.substr(cBar + 1)));
}

// A line of the file can only be read once a player with those plugins has been here
bool WorldMemoryService::Resolve(DropRecord& aRecord) const noexcept
{
    if (aRecord.Lines.empty())
        return true;
    const auto cEnd = aRecord.Lines.find('\n');
    const auto cFields = Split(aRecord.Lines.substr(0, cEnd), '\t');
    if (cFields.size() != 13 || cEnd == std::string::npos)
        return false;
    Inventory content = ReadItems(aRecord.Lines.substr(cEnd + 1));
    auto& drop = aRecord.Drop;
    drop.Cell = FormFromText(cFields[4]);
    drop.World = FormFromText(cFields[5]);
    drop.From = FormFromText(cFields[6]);
    if (content.Entries.empty() || !drop.Cell == !drop.World)
        return false;
    for (size_t i = 0; i < 3; ++i)
    {
        drop.Position[i] = ToFloat(cFields[7 + i]);
        drop.Rotation[i] = ToFloat(cFields[10 + i]);
    }
    drop.Item = content.Entries[0];
    aRecord.Lines.clear();
    return true;
}

void WorldMemoryService::SaveDrops() noexcept
{
    std::string text = "# Things on the ground that someone dropped: number, in-game day of this world, 1 in a player home + 2 picked up already, cell or worldspace, who had it, position, rotation, then the item\n";
    for (const auto& [id, record] : m_drops)
    {
        if (!record.Lines.empty())
        {
            text += record.Lines;
            continue;
        }
        const auto& drop = record.Drop;
        Inventory content{};
        content.Entries.push_back(drop.Item);
        const std::string cItem = WriteItems(content);
        if (cItem.empty())
            continue;
        text += fmt::format("drop\t{:X}\t{:.4f}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\n", id, record.Age, (drop.Keep ? 1 : 0) | (record.Taken ? 2 : 0), FormText(drop.Cell), FormText(drop.World), FormText(drop.From), drop.Position[0], drop.Position[1], drop.Position[2],
                            drop.Rotation[0], drop.Rotation[1], drop.Rotation[2]);
        text += cItem;
    }
    m_dropsDirty = !WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "drops.txt", text); // blocked by a program that reads it: again the next time
}

void WorldMemoryService::ExpireMarks() noexcept
{
    // The game cleans up a place when it resets
    Vector<WorldDrop> cleaned;
    for (auto it = m_drops.begin(); it != m_drops.end();)
    {
        // Three days are more than enough for every world save from before to be gone
        if (it->second.Taken && m_age - it->second.Age > 3.0)
        {
            it = m_drops.erase(it);
            m_dropsDirty = true;
            continue;
        }
        // What players put down stays. The weapons of the dead go when the place would be cleaned up.
        if (it->second.Taken || !Resolve(it->second) || !it->second.Drop.From || m_age - it->second.Age < (it->second.Drop.Cell ? kDaysIndoors : kDaysOutdoors))
        {
            ++it;
            continue;
        }
        WorldDrop gone{};
        gone.Id = it->first;
        gone.Kind = WorldDrop::kGone;
        cleaned.push_back(gone);
        it->second.Taken = true;
        it->second.Age = m_age;
        ++it;
        m_dropsDirty = true;
    }
    SendDrops(cleaned, nullptr, nullptr);

    // The game sets these up again by itself when a place resets
    if (std::erase_if(m_scripts, [&](const auto& acRecord) { return !acRecord.second.Keep && m_age - acRecord.second.Age >= (acRecord.second.Interior ? kDaysIndoors : kDaysOutdoors); }))
        m_marksDirty = true;

    Vector<WorldMark> back;
    for (auto it = m_marks.begin(); it != m_marks.end();)
    {
        auto& record = it->second;
        if (record.Keep || m_age - record.Age < (record.Interior ? kDaysIndoors : kDaysOutdoors))
        {
            ++it;
            continue;
        }
        m_marksDirty = true;
        // Doors go back to how each game has them. Things have to be put back in the games that took them away.
        if (record.Kind != WorldMark::kTaken && record.Kind != WorldMark::kHarvested && record.Kind != WorldMark::kMined)
        {
            it = m_marks.erase(it);
            continue;
        }
        record.Kind = WorldMark::kBack;
        record.Age = m_age;
        uint32_t modId = 0;
        if (WorldFiles::ModNameToId(m_world, it->first.first, modId))
            back.push_back({GameId(modId, it->first.second), record.Kind, record.Keep, record.Interior});
        ++it;
    }
    for (auto it = m_rolls.begin(); it != m_rolls.end();)
    {
        if (it->second.Keep || m_age - it->second.Age < (it->second.Interior ? kDaysIndoors : kDaysOutdoors))
        {
            ++it;
            continue;
        }
        uint32_t modId = 0;
        if (WorldFiles::ModNameToId(m_world, it->first.first, modId))
            back.push_back({GameId(modId, it->first.second), WorldMark::kRolled});
        it = m_rolls.erase(it);
        m_marksDirty = true;
    }
    SendMarks(back, nullptr, nullptr);
}

void WorldMemoryService::SaveMarks() noexcept
{
    std::string text = "# Things players changed: plugin, id, in-game day of this world, indoors, never comes back, what (0 back, 1 taken, 2 picked, 3 unlocked, 4 open, 5 closed, 6 pillar turned, 11 mined empty), for pillars how often, for gates 1 if a button moved it\n";
    for (const auto& [key, record] : m_marks)
        text += fmt::format("thing\t{}\t{:06X}\t{:.4f}\t{}\t{}\t{}\t{}\n", key.first, key.second, record.Age, record.Interior ? 1 : 0, record.Keep ? 1 : 0, record.Kind, record.Turns);
    for (const auto& [key, record] : m_rolls)
        text += fmt::format("roll\t{}\t{:06X}\t{:.4f}\t{}\t{}\t{}\n", key.first, key.second, record.Age, record.Interior ? 1 : 0, record.Keep ? 1 : 0, record.Base);
    for (const auto& [key, record] : m_scripts)
        text += fmt::format("script\t{}\t{:06X}\t{:.4f}\t{}\t{}\t{}\t{}\n", key.first, key.second, record.Age, record.Interior ? 1 : 0, record.Keep ? 1 : 0, record.State, record.Count);
    for (const auto& [key, value] : m_values)
        text += fmt::format("value\t{}\t{:06X}\t{}\n", key.first, key.second, value);
    m_marksDirty = !WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "things.txt", text); // blocked by a program that reads it: again the next time
}

// ---- More enemies -----------------------------------------------------------------------------------------------

void WorldMemoryService::SendCompany(Player* apPlayer, entt::entity aEntity) noexcept
{
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    const auto* pCell = m_world.try_get<CellIdComponent>(aEntity);
    const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
    size_t table, index;
    if (!cKey || !pCell || !FindIn(kCrowd, *cKey, table, index))
        return;

    // Outdoors nobody gets company: that put them in clumps, and in towns with whatever walked by there. The extra ones
    // out there roam (UpdateRoamers), away from towns and from each other.
    if (!pCell->IsInInteriorCell())
        return;
    const uint32_t percent = std::min(uExtraEnemiesPerPlayer.value_as<uint32_t>(), 100u) * (std::max(CountPlayers(), 1u) - 1);
    // The same answer for a while, so walking out and in again doesn't change it
    const uint32_t cRoll = Mix(cKey->second, static_cast<uint32_t>(m_age / kRoamDays), 11) % 100;
    const uint32_t cCount = std::min(percent / 100 + (cRoll < percent % 100 ? 1u : 0u), 4u);
    if (!cCount)
        return;

    // Still there from before: someone else has them in their game
    for (auto entity : m_world.view<CharacterComponent>())
    {
        if (m_world.get<CharacterComponent>(entity).SpawnTag == pForm->Id)
            return;
    }

    const uint32_t cBase = kCrowdBase[table][index];
    NotifySpawnEnemies notify{};
    notify.Tag = pForm->Id;
    notify.NearId = pForm->Id;
    notify.WaitForCombat = (cBase & kAsleep) != 0;
    notify.Members.push_back({IdOf(cBase), cCount});
    if (notify.Members.front().BaseId)
        apPlayer->Send(notify);
}

uint32_t WorldMemoryService::RoamPeriod(uint32_t aSpot) const noexcept
{
    return static_cast<uint32_t>((m_age + (Mix(aSpot, 7) % 300) / 100.0) / kRoamDays);
}

void WorldMemoryService::UpdateRoamers() noexcept
{
    // Spots in a thousand. Being kept apart leaves about half of these.
    const uint32_t cShare = (std::clamp(uOutdoorEnemies.value_as<uint32_t>(), 100u, 300u) - 100) * 28 / 10;
    if (!cShare)
        return;
    const auto cNow = std::chrono::steady_clock::now();
    const GameId cWorlds[] = {IdOf(0x3C), IdOf(4u << 24 | 0x800)};

    std::set<uint32_t> present;
    for (auto entity : m_world.view<CharacterComponent>())
    {
        const auto& character = m_world.get<CharacterComponent>(entity);
        if (character.SpawnTag.ModId == kRoamTag && !character.IsDead())
            present.insert(character.SpawnTag.BaseId);
    }
    std::set<uint32_t> taken = present;
    for (const auto& [spot, at] : m_roamersAsked)
    {
        if (cNow - at < kRoamAgain)
            taken.insert(spot);
    }
    const auto cCrowded = [&](uint32_t aSpot) {
        return std::any_of(taken.begin(), taken.end(), [&](uint32_t aOther) {
            const auto &a = kRoamSpots[aSpot], &b = kRoamSpots[aOther];
            return aOther != aSpot && a.World == b.World && std::hypot(static_cast<float>(a.X - b.X), static_cast<float>(a.Y - b.Y)) < kRoamApart;
        });
    };

    struct Place
    {
        Player* pPlayer;
        int World;
        glm::vec3 Position;
        GridCellCoords Cell;
    };
    Vector<Place> places;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto& cell = pPlayer->GetCellComponent();
        const auto cCharacter = pPlayer->GetCharacter();
        if (!m_world.GetWorldStoreService().IsInWorld(pPlayer) || !cCharacter || cell.IsInInteriorCell())
            continue;
        const auto* pMovement = m_world.valid(*cCharacter) ? m_world.try_get<MovementComponent>(*cCharacter) : nullptr;
        for (int i = 0; pMovement && i < 2; ++i)
        {
            if (cWorlds[i] && cell.WorldSpaceId == cWorlds[i])
                places.push_back({pPlayer, i, pMovement->Position, GridCellCoords::CalculateGridCellCoords(pMovement->Position.x, pMovement->Position.y)});
        }
    }

    for (const auto& place : places)
    {
        auto& lastSent = m_roamSentAt[place.pPlayer->GetConnectionId()];
        for (int32_t i = 0; i < 25 && cNow - lastSent >= kRoamPause; ++i)
        {
            const auto cellIt = m_spotsByCell.find({static_cast<uint8_t>(place.World), place.Cell.X + i % 5 - 2, place.Cell.Y + i / 5 - 2});
            if (cellIt == m_spotsByCell.end())
                continue;
            for (const uint32_t spot : cellIt->second)
            {
                const uint32_t cPeriod = RoamPeriod(spot);
                if (Mix(spot, cPeriod) % 1000 >= cShare || present.count(spot))
                    continue;
                if (const auto askedIt = m_roamersAsked.find(spot); askedIt != m_roamersAsked.end() && cNow - askedIt->second < kRoamAgain)
                    continue;
                const glm::vec3 cSpot(static_cast<float>(kRoamSpots[spot].X), static_cast<float>(kRoamSpots[spot].Y), static_cast<float>(kRoamSpots[spot].Z));
                const bool cSeen = std::any_of(places.begin(), places.end(), [&](const Place& acOther) { return acOther.World == place.World && glm::distance(acOther.Position, cSpot) < kRoamDistance; });
                if (cSeen || cCrowded(spot))
                    continue;

                uint32_t killed = 0;
                if (const auto recordIt = m_roamers.find(spot); recordIt != m_roamers.end() && recordIt->second.Period == cPeriod)
                    killed = recordIt->second.Killed;
                uint32_t counts[2]{};
                const RoamGroup* pGroup = nullptr;
                PickGroup(spot, cPeriod, counts, pGroup);
                NotifySpawnEnemies notify{};
                notify.Tag = GameId(kRoamTag, spot);
                notify.WorldSpaceId = cWorlds[place.World];
                notify.Position = cSpot;
                for (uint32_t j = 0; pGroup && j < 2; ++j)
                {
                    const uint32_t cGone = std::min(killed, counts[j]);
                    killed -= cGone;
                    const GameId cBase = counts[j] > cGone ? IdOf(pGroup->Members[j].Base) : GameId{};
                    if (cBase)
                        notify.Members.push_back({cBase, counts[j] - cGone});
                }
                if (notify.Members.empty())
                    continue;
                m_roamersAsked[spot] = cNow;
                lastSent = cNow;
                place.pPlayer->Send(notify);
                spdlog::info("Shared world: roaming group at spot {} for {}", spot, place.pPlayer->GetUsername().c_str());
                break;
            }
        }
    }
}

// ---- Giving items to each other ---------------------------------------------------------------------------------

void WorldMemoryService::OnTradeItem(const PacketEvent<RequestTradeItem>& acMessage) noexcept
{
    const auto& message = acMessage.Packet;
    auto& store = m_world.GetWorldStoreService();
    if (message.Item.Count <= 0)
        return;

    // It already left the giver's bag, so whatever is wrong, it goes to somebody or back
    const bool cGiverInWorld = store.IsInWorld(acMessage.pPlayer);
    Player* pTarget = nullptr;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (cGiverInWorld && pPlayer != acMessage.pPlayer && pPlayer->GetCharacter() && World::ToInteger(*pPlayer->GetCharacter()) == message.TargetServerId && store.IsInWorld(pPlayer))
            pTarget = pPlayer;
    }

    NotifyTradeItem notify{};
    notify.Item = message.Item;
    notify.Returned = !pTarget;
    if (pTarget)
        notify.PlayerName = acMessage.pPlayer->GetUsername();
    (pTarget ? pTarget : acMessage.pPlayer)->Send(notify);
    const auto cKey = KeyOf(message.Item.BaseId);
    spdlog::info("Shared world: {} gave {} {}x {}:{:06X}{}", acMessage.pPlayer->GetUsername().c_str(), pTarget ? pTarget->GetUsername().c_str() : "nobody", message.Item.Count, cKey ? cKey->first : "?", message.Item.BaseId.BaseId,
                 pTarget ? "" : ", so it went back");
}

// ---- Chests -----------------------------------------------------------------------------------------------------

void WorldMemoryService::OnItemMoved(const PacketEvent<RequestInventoryChanges>& acMessage) noexcept
{
    const auto cEntity = static_cast<entt::entity>(acMessage.Packet.ServerId);
    if (!m_world.valid(cEntity) || !m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    if (m_world.all_of<ObjectComponent>(cEntity))
        m_changedObjects.insert(acMessage.Packet.ServerId);
    else if (m_world.all_of<CharacterComponent>(cEntity))
        m_changedBodies.insert(acMessage.Packet.ServerId);
    // What a player has put something in is theirs from then on: it never fills up anew, which would empty it first
    if (acMessage.Packet.Item.Count > 0 && m_world.all_of<ObjectComponent, FormIdComponent>(cEntity))
    {
        if (const auto cKey = KeyOf(m_world.get<FormIdComponent>(cEntity).Id); cKey && m_stored.insert(*cKey).second)
            m_objectsDirty = true;
    }
}

void WorldMemoryService::OnSnapshot(const PacketEvent<RequestInventorySnapshot>& acMessage) noexcept
{
    const auto cEntity = static_cast<entt::entity>(acMessage.Packet.ServerId);
    if (!m_world.valid(cEntity) || !m_world.all_of<CharacterComponent>(cEntity) || !m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    m_changedBodies.insert(acMessage.Packet.ServerId);
    // Whoever has it dead has made the body like the record now
    if (m_world.get<CharacterComponent>(cEntity).IsDead())
        m_reminded.erase(acMessage.Packet.ServerId);
}

// A body rolls down a slope or gets pushed around: where it lies is read again for as long as a game has it
void WorldMemoryService::KeepPlaces() noexcept
{
    constexpr float cMoved = 30.f;
    for (auto it = m_diedHere.begin(); it != m_diedHere.end();)
    {
        const auto cEntity = static_cast<entt::entity>(*it);
        const auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr;
        const auto* pForm = pCharacter ? m_world.try_get<FormIdComponent>(cEntity) : nullptr;
        const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
        const auto record = cKey ? m_kills.find(*cKey) : m_kills.end();
        if (record == m_kills.end() || !pCharacter->IsDead() || record->second.Carried)
        {
            it = m_diedHere.erase(it);
            continue;
        }
        ++it;
        const auto* pCell = m_world.try_get<CellIdComponent>(cEntity);
        const auto* pMovement = m_world.try_get<MovementComponent>(cEntity);
        if (!pCell || !pMovement)
            continue;
        const glm::vec3 cPosition = pMovement->Position;
        const std::string cCell = pCell->IsInInteriorCell() ? FormText(pCell->Cell) : std::string(), cWorld = pCell->IsInInteriorCell() ? std::string() : FormText(pCell->WorldSpaceId);
        if (cCell == "-" || cWorld == "-")
            continue;
        KillRecord& body = record->second;
        if (body.Cell == cCell && body.World == cWorld && glm::distance(body.Position, cPosition) < cMoved)
            continue;
        body.Cell = cCell;
        body.World = cWorld;
        body.Position = cPosition;
        m_killsDirty = true;
    }
}

void WorldMemoryService::AddPlace(NotifyActorsKilled::Entry& aEntry, const KillRecord& acRecord) const noexcept
{
    if (acRecord.Buried)
    {
        aEntry.HasPlace = true; // and nowhere
        return;
    }
    const GameId cCell = FormFromText(acRecord.Cell), cWorld = FormFromText(acRecord.World);
    if (!cCell && !cWorld)
        return;
    aEntry.HasPlace = true;
    aEntry.Cell = cCell;
    aEntry.World = cWorld;
    aEntry.Position = acRecord.Position;
}

bool WorldMemoryService::LayBody(const std::string& acPlugin, uint32_t aId, const std::string& acCell, const std::string& acWorld, const glm::vec3& acPosition) noexcept
{
    const Key cKey{acPlugin, aId};
    const auto it = m_kills.find(cKey);
    // Whoever lay there from the start, died in a quest or never comes back is part of a story: somebody may have to find them
    if (it == m_kills.end() || IsBack(cKey, it->second) || it->second.Found || it->second.Story || (IsIn(kNeverBack, cKey) && !IsIn(kPeople, cKey) && !IsIn(kChildren, cKey)) || DragonbornService::IsHim(acPlugin, aId))
        return false;
    if (!std::isfinite(acPosition.x) || !std::isfinite(acPosition.y) || !std::isfinite(acPosition.z) || acCell.empty() == acWorld.empty())
        return false;
    // Every body outdoors takes the place of a soldier
    if (!acWorld.empty() && m_world.ctx().at<BattleService>().IsBusyAround(acPosition.x, acPosition.y))
        return false;
    KillRecord& record = it->second;
    record.Cell = acCell;
    record.World = acWorld;
    record.Position = acPosition;
    record.Carried = true;
    m_killsDirty = true;
    for (auto& [player, known] : m_toldPlace)
        known.erase(cKey);

    record.CarriedAt = m_age;
    record.Buried = false;
    SendPlace(cKey, record);
    return true;
}

// To the games that have it loaded, near the old place or the new one
void WorldMemoryService::SendPlace(const Key& acKey, const KillRecord& acRecord) noexcept
{
    uint32_t modId = 0;
    if (!WorldFiles::ModNameToId(m_world, acKey.first, modId))
        return;
    NotifyActorsKilled notify{};
    notify.Actors.push_back({GameId(modId, acKey.second)});
    AddPlace(notify.Actors.back(), acRecord);
    if (!notify.Actors.back().HasPlace)
        return;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        if (m_world.GetWorldStoreService().IsInWorld(pPlayer))
            pPlayer->Send(notify);
    }
}

bool WorldMemoryService::IsPlayerNear(const glm::vec3& acPosition, float aReach) const noexcept
{
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cCharacter = pPlayer->GetCharacter();
        const auto* pMovement = cCharacter && m_world.valid(*cCharacter) ? m_world.try_get<MovementComponent>(*cCharacter) : nullptr;
        if (pMovement && !pPlayer->GetCellComponent().IsInInteriorCell() && glm::distance(glm::vec2(pMovement->Position), glm::vec2(acPosition)) < aReach)
            return true;
    }
    return false;
}

void WorldMemoryService::Bury(const Key& acKey, KillRecord& aRecord) noexcept
{
    spdlog::info("{}:{:06x} is buried", acKey.first, acKey.second);
    aRecord.Cell.clear();
    aRecord.World.clear();
    aRecord.Buried = aRecord.Carried = true;
    m_killsDirty = true;
    SendPlace(acKey, aRecord);
}

// A game has cleared this body away. True when it goes for everybody: whoever comes by later shouldn't find it there either. Not people with
// a name, their town carries them to its dead, and not who lay there from the start or belongs to a story: somebody may have to find them.
bool WorldMemoryService::ClearAway(const entt::entity aBody) noexcept
{
    const auto* pForm = m_world.try_get<FormIdComponent>(aBody);
    const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
    if (!cKey)
        return true; // a soldier or a robber, only there for this fight
    const auto it = m_kills.find(*cKey);
    if (it == m_kills.end() || DragonbornService::IsHim(cKey->first, cKey->second))
        return false;
    KillRecord& record = it->second;
    if (record.Buried)
        return true;
    if (record.Carried || record.Found || record.Story || IsIn(kPeople, *cKey) || IsIn(kChildren, *cKey))
        return false;
    Bury(*cKey, record);
    return true;
}

bool WorldMemoryService::CarryAway(const Key& acKey, const glm::vec3& acFrom, const std::string& acBy) noexcept
{
    constexpr const char* cpTamriel = "Skyrim.esm|3C";
    constexpr float cSameSpot = 45.f;
    const RestingPlace* pPlace = bTidyTowns ? RestingPlace::Of(acFrom.x, acFrom.y) : nullptr;
    const auto it = m_kills.find(acKey);
    if (!pPlace || it == m_kills.end() || it->second.Carried)
        return false;

    const RestingPlace::Spot* pFree = nullptr;
    std::map<Key, KillRecord>::iterator oldest = m_kills.end();
    for (const auto& spot : pPlace->Spots)
    {
        const glm::vec2 cSpot(static_cast<float>(spot.X), static_cast<float>(spot.Y));
        const auto cTaken = std::find_if(m_kills.begin(), m_kills.end(), [&](const auto& acEntry) { return acEntry.second.Carried && !acEntry.second.Buried && glm::distance(glm::vec2(acEntry.second.Position), cSpot) < cSameSpot; });
        if (cTaken == m_kills.end())
        {
            pFree = &spot;
            break;
        }
        if (oldest == m_kills.end() || cTaken->second.CarriedAt < oldest->second.CarriedAt)
            oldest = cTaken;
    }
    const glm::vec3 cTo = pFree ? glm::vec3(static_cast<float>(pFree->X), static_cast<float>(pFree->Y), static_cast<float>(pFree->Z) + 12.f) : oldest->second.Position;
    if (!LayBody(acKey.first, acKey.second, {}, cpTamriel, cTo))
        return false;
    if (!pFree)
        Bury(oldest->first, oldest->second);
    it->second.By = acBy;
    spdlog::info("{}:{:06x} is carried to the dead of {} by {}", acKey.first, acKey.second, pPlace->Town, acBy.empty() ? "somebody nobody saw" : acBy);
    return true;
}

bool WorldMemoryService::CarryAway(entt::entity aBody, entt::entity aBearer) noexcept
{
    constexpr float cReach = 1200.f; // games don't agree to the foot where a body rolled
    if (!m_world.valid(aBody) || !m_world.valid(aBearer))
        return false;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aBody);
    const auto* pForm = m_world.try_get<FormIdComponent>(aBody);
    const auto* pFrom = m_world.try_get<MovementComponent>(aBody);
    const auto* pCell = m_world.try_get<CellIdComponent>(aBody);
    const auto* pBearer = m_world.try_get<MovementComponent>(aBearer);
    const auto* pBearerForm = m_world.try_get<FormIdComponent>(aBearer);
    const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
    if (!pCharacter || pCharacter->IsPlayer() || !pCharacter->IsDead() || !cKey || !pFrom || !pCell || pCell->IsInInteriorCell() || !pBearer || !pBearerForm || glm::distance(pFrom->Position, pBearer->Position) > cReach)
        return false;
    return CarryAway(*cKey, pFrom->Position, FormText(pBearerForm->Id));
}

void WorldMemoryService::TidyTowns() noexcept
{
    constexpr double cLeftLying = 0.3; // days, until somebody who knew them comes by
    constexpr float cSees = 5000.f;
    if (!bTidyTowns)
        return;
    for (auto& [key, record] : m_kills)
    {
        if (record.Buried || record.World.empty() || !IsSame(record.World, "Skyrim.esm|3C") || IsPlayerNear(record.Position, cSees))
            continue;
        if (record.Carried)
        {
            if (m_age - record.CarriedAt >= uBuryDays.value_as<uint32_t>())
                Bury(key, record);
        }
        // Only those with a name: what else lies there can be a bear or a dragon, and nobody was there to look
        else if (m_age - record.Age >= cLeftLying && IsIn(kPeople, key))
        {
            const RestingPlace* pPlace = RestingPlace::Of(record.Position.x, record.Position.y);
            if (pPlace && !IsPlayerNear(glm::vec3(static_cast<float>(pPlace->X), static_cast<float>(pPlace->Y), 0.f), cSees))
                CarryAway(key, record.Position, {});
        }
    }
}

// A game that never had the body loaded where it fell doesn't have it where it lies now either. Whoever comes near gets told
void WorldMemoryService::TellWhereTheyLie() noexcept
{
    constexpr float cNear = 9000.f, cGone = 14000.f; // told again after they were away
    constexpr size_t cAtOnce = 40;
    std::map<uint32_t, std::set<Key>> told;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cCharacter = pPlayer->GetCharacter();
        const auto* pMovement = cCharacter && m_world.valid(*cCharacter) ? m_world.try_get<MovementComponent>(*cCharacter) : nullptr;
        const auto& cell = pPlayer->GetCellComponent();
        if (!pMovement || !cell.Cell || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
            continue;
        const bool cInterior = cell.IsInInteriorCell();
        const GameId cHere = cInterior ? cell.Cell : cell.WorldSpaceId;
        auto& known = told[pPlayer->GetId()] = std::move(m_toldPlace[pPlayer->GetId()]);
        NotifyActorsKilled notify{};
        for (const auto& [key, record] : m_kills)
        {
            if (!record.Carried || record.Buried)
                continue;
            const bool cSame = FormFromText(cInterior ? record.Cell : record.World) == cHere;
            const float cDistance = cSame && !cInterior ? glm::distance(glm::vec2(pMovement->Position), glm::vec2(record.Position)) : 0.f;
            if (!cSame || cDistance > cGone)
            {
                known.erase(key);
                continue;
            }
            uint32_t modId = 0;
            if (cDistance > cNear || known.count(key) || notify.Actors.size() >= cAtOnce || IsBack(key, record) || !WorldFiles::ModNameToId(m_world, key.first, modId))
                continue;
            known.insert(key);
            notify.Actors.push_back({GameId(modId, key.second)});
            AddPlace(notify.Actors.back(), record);
            if (!notify.Actors.back().HasPlace)
                notify.Actors.pop_back();
        }
        if (!notify.Actors.empty())
            pPlayer->Send(notify);
    }
    m_toldPlace = std::move(told);
}

// The server window's /mend: somebody is stuck, floats, is sunk, lies there alive or has no shape. The games do it, see their Mend
void WorldMemoryService::Mend(const std::string& acLine) noexcept
{
    auto out = spdlog::get("ConOut");
    std::istringstream stream(acLine);
    std::string id, plugin;
    stream >> id >> plugin;
    const uint32_t cId = ToId(id);
    if (!cId || plugin.empty())
    {
        out->error("/mend <id> <plugin> [x y z]     or, for a player's body that belongs to nobody: /mend <FF......> <player>");
        return;
    }

    NotifyActorTeleport notify{};
    if (cId >= 0xFF000000)
    {
        notify.FormId = GameId(0xFFFFFFFF, cId);
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (std::string_view(pPlayer->GetUsername().c_str()) != plugin)
                continue;
            pPlayer->Send(notify);
            out->info("{:X}: told the game of {}", cId, plugin);
        }
        return;
    }

    glm::vec3 position{};
    stream >> position.x >> position.y >> position.z;
    const bool cIsMoved = !stream.fail();
    std::transform(plugin.begin(), plugin.end(), plugin.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const Key cKey{plugin, cId & 0xFFFFFF};
    for (auto entity : m_world.view<CharacterComponent, OwnerComponent, FormIdComponent>())
    {
        const GameId& cFormId = m_world.get<FormIdComponent>(entity).Id;
        if (KeyOf(cFormId) != cKey || m_world.get<CharacterComponent>(entity).IsPlayer())
            continue;
        notify.FormId = cFormId;
        if (cIsMoved)
        {
            notify.Position = position;
            if (Player* pOwner = m_world.get<OwnerComponent>(entity).GetOwner())
                pOwner->Send(notify);
        }
        else
            GameServer::Get()->SendToPlayers(notify);
        out->info("{} {}: {}", id, plugin, cIsMoved ? "gets put there" : "gets built anew");
        spdlog::info("Mending {} {}{}", id, plugin, cIsMoved ? fmt::format(", to {:.0f} {:.0f} {:.0f}", position.x, position.y, position.z) : "");
        return;
    }
    out->info("{} {}: nobody's game has them now", id, plugin);
}

void WorldMemoryService::Lay(const std::string& acLine) noexcept
{
    auto out = spdlog::get("ConOut");
    std::istringstream stream(acLine);
    std::string id, plugin, cell, world;
    glm::vec3 position{};
    stream >> id >> plugin >> cell >> world >> position.x >> position.y >> position.z;
    if (stream.fail())
    {
        out->error("/lay <id> <plugin> <cell or -> <world or -> <x> <y> <z>     for example: /lay 01A66E Skyrim.esm - Skyrim.esm|3C 22100 -2900 -3400");
        return;
    }
    std::transform(plugin.begin(), plugin.end(), plugin.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const bool cIsDone = LayBody(plugin, ToId(id) & 0xFFFFFF, cell == "-" ? std::string() : cell, world == "-" ? std::string() : world, position);
    out->info("{} {} {}", id, plugin, cIsDone ? "lies there now" : "stays: not dead, part of a story, or there's a battle around that place");
}

void WorldMemoryService::KeepBody(entt::entity aEntity) noexcept
{
    if (m_diedHere.count(World::ToInteger(aEntity)))
        KeepPlaces();
    const uint32_t cId = World::ToInteger(aEntity);
    if (!m_changedBodies.erase(cId) || !m_world.valid(aEntity))
        return;
    if (const auto it = m_reminded.find(cId); it != m_reminded.end() && std::chrono::steady_clock::now() - it->second < std::chrono::seconds(30))
        return;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    const auto* pContent = m_world.try_get<InventoryComponent>(aEntity);
    const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
    if (!pCharacter || !pContent || !cKey || pCharacter->IsPlayer() || !pCharacter->IsDead())
        return;
    const auto it = m_kills.find(*cKey);
    if (it == m_kills.end())
        return;
    it->second.HasBody = true;
    it->second.Body = pContent->Content;
    it->second.Lines.clear();
    m_killsDirty = true;
}

void WorldMemoryService::OnLockChanged(const PacketEvent<LockChangeRequest>& acMessage) noexcept
{
    if (!m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    // Not the doors: those of shops and houses lock and unlock with the time of day
    for (auto entity : m_world.view<ObjectComponent, FormIdComponent, InventoryComponent>())
    {
        if (m_world.get<FormIdComponent>(entity).Id == acMessage.Packet.Id && !m_world.get<InventoryComponent>(entity).Content.Entries.empty())
            m_changedObjects.insert(World::ToInteger(entity));
    }
}

void WorldMemoryService::OnActivated(const PacketEvent<ActivateRequest>& acMessage) noexcept
{
    // Somebody looked into it: from now on that's what's in it, also when they took nothing. Each game rolls its own loot
    // otherwise. The ones that never refill have the same content in every world save.
    if (!m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    const auto cKey = KeyOf(acMessage.Packet.Id);
    if (!cKey || IsIn(kKeepChests, *cKey))
        return;
    for (auto entity : m_world.view<ObjectComponent, FormIdComponent, InventoryComponent>())
    {
        if (m_world.get<FormIdComponent>(entity).Id == acMessage.Packet.Id && !m_world.get<InventoryComponent>(entity).Content.Entries.empty())
            m_changedObjects.insert(World::ToInteger(entity));
    }
}

void WorldMemoryService::KeepObject(entt::entity aEntity) noexcept
{
    if (!m_changedObjects.erase(World::ToInteger(aEntity)) || !m_world.valid(aEntity))
        return;
    const auto* pObject = m_world.try_get<ObjectComponent>(aEntity);
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    const auto* pContent = m_world.try_get<InventoryComponent>(aEntity);
    const auto* pCell = m_world.try_get<CellIdComponent>(aEntity);
    const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
    if (!pObject || !pContent || !pCell || !cKey || IsIn(kShops, *cKey))
        return;
    ObjectRecord& record = m_objects[*cKey];
    record.Age = m_age;
    record.Interior = pCell->IsInInteriorCell();
    record.Lock = pObject->CurrentLockData;
    record.Content = pContent->Content;
    record.Lines.clear();
    m_objectsDirty = true;
}

void WorldMemoryService::KeepChanged() noexcept
{
    KeepPlaces();
    const std::set<uint32_t> cChanged = m_changedObjects;
    for (const uint32_t id : cChanged)
        KeepObject(static_cast<entt::entity>(id));
    m_changedObjects.clear();
    const std::set<uint32_t> cBodies = m_changedBodies;
    for (const uint32_t id : cBodies)
        KeepBody(static_cast<entt::entity>(id));
    m_changedBodies.clear();
    const auto cNow = std::chrono::steady_clock::now();
    std::erase_if(m_reminded, [&](const auto& acReminded) { return cNow - acReminded.second > std::chrono::seconds(30); });
}

bool WorldMemoryService::IsOwnBeacon(const GameId& acItem) const noexcept
{
    return KeyOf(acItem) == Key{"skyrim.esm", 0x4E4E6};
}

void WorldMemoryService::DropOwnBeacons(Inventory& aContent) const noexcept
{
    std::erase_if(aContent.Entries, [&](const auto& acItem) { return IsOwnBeacon(acItem.BaseId); });
}

bool WorldMemoryService::NeedsRefill(const Player* apPlayer, const GameId& acId, bool aDone) noexcept
{
    if (!m_world.GetWorldStoreService().IsInWorld(apPlayer))
        return false;
    const auto cKey = KeyOf(acId);
    const auto it = cKey ? m_objects.find(*cKey) : m_objects.end();
    if (it == m_objects.end() || !IsOver(*cKey, it->second.Age, it->second.Interior, true))
        return false;
    if (!aDone)
        return true;
    m_objects.erase(it);
    m_objectsDirty = true;
    return false;
}

bool WorldMemoryService::RecallObject(const Player* apPlayer, const GameId& acId, LockData& aLock, Inventory& aContent) noexcept
{
    if (!m_world.GetWorldStoreService().IsInWorld(apPlayer))
        return false;
    const auto cKey = KeyOf(acId);
    const auto it = cKey ? m_objects.find(*cKey) : m_objects.end();
    if (it == m_objects.end())
        return false;
    ObjectRecord& record = it->second;
    if (IsOver(*cKey, record.Age, record.Interior, true))
        return false; // NeedsRefill has those
    if (!record.Lines.empty())
    {
        record.Content = ReadItems(record.Lines);
        record.Lines.clear();
        DropOwnBeacons(record.Content);
    }
    record.Age = m_age;
    aLock = record.Lock;
    aContent = record.Content;
    return true;
}

// ---- Where everybody is -----------------------------------------------------------------------------------------
// A game that loads a place puts its NPCs where its own save and schedule have them, and rolls its own random enemies.
// The next player to come there has to find them the way the last ones left them.

static std::map<std::pair<uint32_t, uint32_t>, int32_t> CountItems(const Inventory& acContent) noexcept
{
    std::map<std::pair<uint32_t, uint32_t>, int32_t> counts;
    for (const auto& item : acContent.Entries)
        counts[{item.BaseId.ModId, item.BaseId.BaseId}] += item.Count;
    std::erase_if(counts, [](const auto& acItem) { return acItem.second == 0; });
    return counts;
}

void WorldMemoryService::KeepNpc(entt::entity aEntity) noexcept
{
    if (!m_world.valid(aEntity) || !m_world.GetWorldStoreService().IsEnabled())
        return;
    const uint32_t cId = World::ToInteger(aEntity);
    if (const auto it = m_recalled.find(cId); it != m_recalled.end())
    {
        const bool cBusy = std::chrono::steady_clock::now() - it->second < kRecallTime;
        m_recalled.erase(it);
        if (cBusy)
            return; // gone before its game had made it like the record
    }
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    const auto* pOwner = m_world.try_get<OwnerComponent>(aEntity);
    const auto* pCell = m_world.try_get<CellIdComponent>(aEntity);
    const auto* pMovement = m_world.try_get<MovementComponent>(aEntity);
    const auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity);
    const auto* pContent = m_world.try_get<InventoryComponent>(aEntity);
    const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
    if (cKey && DragonbornService::IsHim(cKey->first, cKey->second)) // his own mind keeps where he is and what he has
        return;
    if (!pCharacter || !pOwner || !pOwner->GetOwner() || !pCell || !pMovement || !pValues || !pContent || !cKey || pCharacter->IsPlayer() || pCharacter->IsPlayerSummon())
        return;
    if (!m_world.GetWorldStoreService().IsInWorld(pOwner->GetOwner()))
        return;
    m_npcsDirty = true;
    if (pCharacter->IsDead())
    {
        m_npcs.erase(*cKey); // kills.txt has those
        return;
    }
    // Alive without any health: read before the game had made them. The record from before is better.
    const auto cMaxHealth = pValues->CurrentActorValues.ActorMaxValuesList.find(24);
    if (cMaxHealth != pValues->CurrentActorValues.ActorMaxValuesList.end() && cMaxHealth->second <= 0.f)
        return;
    NpcRecord& record = m_npcs[*cKey];
    record.Age = m_age;
    record.By = pOwner->GetOwner()->GetConnectionId();
    record.Interior = pCell->IsInInteriorCell();
    record.Cell = FormText(pCell->Cell);
    record.World = FormText(pCell->WorldSpaceId);
    record.Pick = FormText(pCharacter->LeveledNpcPickId.Id);
    record.Position = pMovement->Position;
    record.Values = pValues->CurrentActorValues;
    // People: only once their things changed, a follower's new armor or something stolen from them. From then on for good.
    const auto cFirst = m_firstItems.find(cId);
    if (record.Pick != "-" || record.HasItems() || (cFirst != m_firstItems.end() && cFirst->second != CountItems(pContent->Content)))
    {
        record.Content = pContent->Content;
        record.Lines.clear();
    }
}

void WorldMemoryService::WentHome(const std::string& acPlugin, uint32_t aId) noexcept
{
    const auto it = m_npcs.find({acPlugin, aId});
    if (it == m_npcs.end())
        return;
    it->second.Age = std::min(it->second.Age, m_age - 2.0 * kRoutineDays);
    m_npcsDirty = true;
}

bool WorldMemoryService::RecallNpc(const Player* apPlayer, entt::entity aEntity) noexcept
{
    if (!m_world.GetWorldStoreService().IsInWorld(apPlayer))
        return false;
    auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    auto* pCell = m_world.try_get<CellIdComponent>(aEntity);
    auto* pMovement = m_world.try_get<MovementComponent>(aEntity);
    auto* pValues = m_world.try_get<ActorValuesComponent>(aEntity);
    auto* pContent = m_world.try_get<InventoryComponent>(aEntity);
    if (pContent)
        m_firstItems[World::ToInteger(aEntity)] = CountItems(pContent->Content);
    const auto cKey = pForm ? KeyOf(pForm->Id) : std::nullopt;
    const auto it = cKey ? m_npcs.find(*cKey) : m_npcs.end();
    if (it == m_npcs.end() || !pCharacter || !pCell || !pMovement || !pValues || !pContent)
        return false;
    NpcRecord& record = it->second;
    const double cGone = m_age - record.Age;
    const bool cForgotten = cGone >= (record.Interior ? kDaysIndoors : kDaysOutdoors);
    if (cForgotten && (record.Pick != "-" || !record.HasItems()))
    {
        m_npcs.erase(it);
        m_npcsDirty = true;
        return false;
    }
    bool strip = false;
    if (record.By == apPlayer->GetConnectionId() || pCharacter->IsDead() || pCharacter->IsPlayer() || GetFollowed(pForm->Id) || WasKilled(pForm->Id, strip))
        return false;
    // Putting it back can take it out of reach of the game that has it, which then finds it again where it was, and so on
    // (twice a second, 26/12). Once is enough, after that it is where that game has it.
    if (const auto last = m_lastRecall.find(*cKey); last != m_lastRecall.end() && last->second.second == apPlayer->GetConnectionId() && std::chrono::steady_clock::now() - last->second.first < std::chrono::seconds(30))
        return false;

    bool changed = false;
    // Random enemies: which one it is, what it wears and carries
    const GameId cPick = FormFromText(record.Pick);
    const bool cRandom = cPick && pCharacter->LeveledNpcPickId;
    if (cRandom)
    {
        if (!record.Lines.empty())
        {
            record.Content = ReadItems(record.Lines, true);
            record.Lines.clear();
        }
        if (pCharacter->LeveledNpcPickId.Id == cPick) // not in the file
            record.Content.CurrentMagicEquipment = pContent->Content.CurrentMagicEquipment;
        changed = pCharacter->LeveledNpcPickId.Id != cPick || pContent->Content.Entries != record.Content.Entries;
        pCharacter->LeveledNpcPickId = FormIdComponent(cPick);
        pContent->Content = record.Content;
    }
    else if (!cPick && !pCharacter->LeveledNpcPickId && record.HasItems())
    {
        if (!record.Lines.empty())
        {
            record.Content = ReadItems(record.Lines, true);
            record.Lines.clear();
        }
        if (CountItems(record.Content) != CountItems(pContent->Content))
        {
            record.Content.CurrentMagicEquipment = pContent->Content.CurrentMagicEquipment;
            pContent->Content = record.Content;
            changed = true;
        }
    }

    // Wounds heal while nobody looks
    constexpr uint32_t cHealth = 24;
    ActorValues values = record.Values; // the highest health too: people grow with the player whose game they are in
    const auto cWas = record.Values.ActorValuesList.find(cHealth);
    const auto cMax = values.ActorMaxValuesList.find(cHealth);
    if (!cForgotten && cWas != record.Values.ActorValuesList.end() && cMax != values.ActorMaxValuesList.end() && cMax->second > 0.f)
    {
        const float cHealed = cGone < kHealDays ? std::min(cWas->second, cMax->second) : cMax->second;
        const auto cHas = pValues->CurrentActorValues.ActorValuesList.find(cHealth);
        if (cHealed > 0.f)
        {
            changed |= cHas == pValues->CurrentActorValues.ActorValuesList.end() || std::abs(cHas->second - cHealed) > 1.f;
            values.ActorValuesList[cHealth] = cHealed;
            pValues->CurrentActorValues = values;
        }
    }

    // Where: people with a daily routine have gone on with it after a while. When the game has them somewhere else entirely
    // a quest may have put them there, and that counts.
    const bool cSamePlace = pCell->IsInInteriorCell() ? FormText(pCell->Cell) == record.Cell : FormText(pCell->WorldSpaceId) == record.World;
    const float cDistance = glm::distance(pMovement->Position, record.Position);
    if (!cForgotten && (cRandom || cGone < kRoutineDays) && cSamePlace && !pCharacter->IsMount() && cDistance > 64.f && (pCell->IsInInteriorCell() || cDistance < 8192.f))
    {
        pMovement->Position = record.Position;
        if (!pCell->IsInInteriorCell())
        {
            pCell->Cell = FormFromText(record.Cell);
            pCell->CenterCoords = GridCellCoords::CalculateGridCellCoords(record.Position.x, record.Position.y);
        }
        changed = true;
    }
    if (changed)
    {
        m_recalled[World::ToInteger(aEntity)] = std::chrono::steady_clock::now();
        m_lastRecall[*cKey] = {std::chrono::steady_clock::now(), apPlayer->GetConnectionId()};
        spdlog::info("Shared world: {} {:06X} is put back the way it was {:.3f} days ago: {:.0f} units away, same place {}, random {}", cKey->first, cKey->second, cGone, cDistance, cSamePlace, cRandom);
    }
    return changed;
}

void WorldMemoryService::SaveNpcs() noexcept
{
    // Those with someone near them now too, in case the server stops
    for (const auto view = m_world.view<OwnerComponent, FormIdComponent, CharacterComponent>(); const auto entity : view)
    {
        const auto it = m_recalled.find(World::ToInteger(entity));
        if (it != m_recalled.end() && std::chrono::steady_clock::now() - it->second < kRecallTime)
            continue;
        KeepNpc(entity);
    }
    std::erase_if(m_recalled, [this](const auto& acEntry) { return !m_world.valid(static_cast<entt::entity>(acEntry.first)); });
    std::erase_if(m_firstItems, [this](const auto& acEntry) { return !m_world.valid(static_cast<entt::entity>(acEntry.first)); });
    if (!m_npcsDirty)
        return;
    const auto cValues = [](const TiltedPhoques::Map<uint32_t, float>& acList)
    {
        std::string text;
        for (const auto& [id, value] : acList)
            text += fmt::format("{}{}:{}", text.empty() ? "" : ",", id, value);
        return text.empty() ? std::string("-") : text;
    };
    std::string text = "# Where the last player left people and enemies: plugin, id, in-game day of this world, indoors, cell, worldspace, position, which one a random enemy is, values, highest values, then what a random enemy carries\n";
    for (auto it = m_npcs.begin(); it != m_npcs.end();)
    {
        const auto& record = it->second;
        if (m_age - record.Age >= (record.Interior ? kDaysIndoors : kDaysOutdoors) && (record.Pick != "-" || !record.HasItems()))
        {
            it = m_npcs.erase(it);
            continue;
        }
        text += fmt::format("npc\t{}\t{:06X}\t{:.4f}\t{}\t{}\t{}\t{:.1f}\t{:.1f}\t{:.1f}\t{}\t{}\t{}\n", it->first.first, it->first.second, record.Age, record.Interior ? 1 : 0, record.Cell, record.World, record.Position.x, record.Position.y, record.Position.z,
                            record.Pick, cValues(record.Values.ActorValuesList), cValues(record.Values.ActorMaxValuesList));
        text += record.Lines.empty() ? WriteItems(record.Content) : record.Lines;
        ++it;
    }
    m_npcsDirty = !WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "npcs.txt", text); // blocked by a program that reads it: again the next time
}

// ---- Files ------------------------------------------------------------------------------------------------------

std::string WorldMemoryService::WriteItems(const Inventory& acContent) const noexcept
{
    const auto cForm = [this](const GameId& acId) -> std::string
    {
        if (!acId)
            return "-";
        std::string name = "*"; // made in the game: an enchantment comes with its effects
        if (acId.ModId != kCustom && !WorldFiles::ModIdToName(m_world, acId.ModId, name))
            return "-";
        return fmt::format("{}|{:X}", name, acId.BaseId);
    };

    std::string text;
    for (const auto& item : acContent.Entries)
    {
        // A home-made potion comes with its effects, every game can make it again from those
        const std::string cBase = cForm(item.BaseId);
        if (cBase == "-" || (item.BaseId.ModId == kCustom && item.EnchantData.Effects.empty()) || item.Count <= 0)
            continue;
        text += fmt::format("item\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}", cBase, item.Count, item.ExtraCharge, cForm(item.ExtraEnchantId), item.ExtraEnchantCharge, item.ExtraHealth, cForm(item.ExtraPoisonId), item.ExtraPoisonCount,
                            item.ExtraSoulLevel, (item.ExtraEnchantRemoveUnequip ? 1 : 0) | (item.IsQuestItem ? 2 : 0) | (item.EnchantData.IsWeapon ? 4 : 0) | (item.ExtraWorn ? 8 : 0) | (item.ExtraWornLeft ? 16 : 0));
        for (const auto& effect : item.EnchantData.Effects)
            text += fmt::format("\t{}/{}/{}/{}/{}", effect.Magnitude, effect.Area, effect.Duration, effect.RawCost, cForm(effect.EffectId));
        for (const auto& effect : item.PoisonEffects)
            text += fmt::format("\tpoison={}/{}/{}/{}/{}", effect.Magnitude, effect.Area, effect.Duration, effect.RawCost, cForm(effect.EffectId));
        if (!item.CustomName.empty())
        {
            std::string name(item.CustomName.c_str(), item.CustomName.size());
            std::replace_if(name.begin(), name.end(), [](char c) { return c == '\t' || c == '\n' || c == '\r'; }, ' ');
            text += "\tname=" + name;
        }
        text += "\n";
    }
    return text;
}

Inventory WorldMemoryService::ReadItems(const std::string& acLines, bool aWorn) const noexcept
{
    const auto cForm = [this](const std::string& acText) -> GameId
    {
        const auto cBar = acText.find('|');
        if (cBar == std::string::npos)
            return GameId{};
        const std::string cName = acText.substr(0, cBar);
        uint32_t modId = kCustom;
        if (cName != "*" && !WorldFiles::ModNameToId(m_world, cName, modId))
            return GameId{};
        return GameId(modId, ToId(acText.substr(cBar + 1)));
    };

    Inventory content{};
    for (const auto& line : Split(acLines, '\n'))
    {
        const auto cFields = Split(line, '\t');
        if (cFields.size() < 11)
            continue;
        Inventory::Entry item{};
        item.BaseId = cForm(cFields[1]);
        item.Count = ToInt(cFields[2]);
        if (!item.BaseId || item.Count <= 0)
            continue;
        item.ExtraCharge = ToFloat(cFields[3]);
        item.ExtraEnchantId = cForm(cFields[4]);
        item.ExtraEnchantCharge = static_cast<uint16_t>(ToInt(cFields[5]));
        item.ExtraHealth = ToFloat(cFields[6]);
        item.ExtraPoisonId = cForm(cFields[7]);
        item.ExtraPoisonCount = static_cast<uint32_t>(ToInt(cFields[8]));
        item.ExtraSoulLevel = ToInt(cFields[9]);
        const int32_t cFlags = ToInt(cFields[10]);
        item.ExtraEnchantRemoveUnequip = (cFlags & 1) != 0;
        item.IsQuestItem = (cFlags & 2) != 0;
        item.EnchantData.IsWeapon = (cFlags & 4) != 0;
        item.ExtraWorn = aWorn && (cFlags & 8) != 0;
        item.ExtraWornLeft = aWorn && (cFlags & 16) != 0;
        for (size_t i = 11; i < cFields.size(); ++i)
        {
            if (cFields[i].rfind("name=", 0) == 0)
            {
                item.CustomName = cFields[i].substr(5).c_str();
                continue;
            }
            const bool cPoison = cFields[i].rfind("poison=", 0) == 0;
            const auto cParts = Split(cPoison ? cFields[i].substr(7) : cFields[i], '/');
            if (cParts.size() < 5)
                continue;
            Inventory::EffectItem effect{};
            effect.Magnitude = ToFloat(cParts[0]);
            effect.Area = ToInt(cParts[1]);
            effect.Duration = ToInt(cParts[2]);
            effect.RawCost = ToFloat(cParts[3]);
            effect.EffectId = cForm(cParts[4]);
            (cPoison ? item.PoisonEffects : item.EnchantData.Effects).push_back(effect);
        }
        content.Entries.push_back(item);
    }
    return content;
}

void WorldMemoryService::Load() noexcept
{
    const auto cDir = m_world.GetWorldStoreService().WorldDir();
    std::string text;
    if (WorldFiles::Read(cDir / "kills.txt", text))
    {
        KillRecord* pRecord = nullptr;
        for (const auto& line : Split(text, '\n'))
        {
            if (line.rfind("item\t", 0) == 0)
            {
                if (pRecord)
                    pRecord->Lines += line + "\n";
                continue;
            }
            const auto cFields = Split(line, '\t');
            if (cFields.size() == 9 && cFields[0] == "lies")
            {
                if (pRecord)
                {
                    pRecord->Cell = cFields[1] == "-" ? std::string() : cFields[1];
                    pRecord->World = cFields[2] == "-" ? std::string() : cFields[2];
                    pRecord->Position = {std::strtof(cFields[3].c_str(), nullptr), std::strtof(cFields[4].c_str(), nullptr), std::strtof(cFields[5].c_str(), nullptr)};
                    pRecord->Carried = cFields[6] != "0";
                    pRecord->Buried = cFields[6] == "2";
                    pRecord->CarriedAt = std::strtod(cFields[7].c_str(), nullptr);
                    pRecord->By = cFields[8] == "-" ? std::string() : cFields[8];
                }
                continue;
            }
            if (cFields.size() == 2 && cFields[0] == "turn")
            {
                if (pRecord)
                    pRecord->Turn = std::strtod(cFields[1].c_str(), nullptr);
                continue;
            }
            pRecord = nullptr;
            if (cFields.size() == 2 && cFields[0] == "age")
                m_age = m_ageSaved = std::strtod(cFields[1].c_str(), nullptr);
            else if (cFields.size() >= 5 && cFields.size() <= 8 && cFields[0] == "npc")
            {
                pRecord = &m_kills[{cFields[1], ToId(cFields[2])}];
                *pRecord = {std::strtod(cFields[3].c_str(), nullptr), cFields[4] == "1", cFields.size() >= 6 && cFields[5] == "1", cFields.size() >= 7 && cFields[6] == "1", cFields.size() >= 7 && cFields[6] == "2", cFields.size() >= 7 && cFields[6] == "3"};
                pRecord->Beast = cFields.size() == 8 && cFields[7] == "1";
            }
            else if (cFields.size() == 3 && cFields[0] == "alive")
                m_revived.insert({cFields[1], ToId(cFields[2])});
            else if (cFields.size() == 4 && cFields[0] == "roam")
                m_roamers[static_cast<uint32_t>(ToInt(cFields[1]))] = {static_cast<uint32_t>(ToInt(cFields[2])), static_cast<uint32_t>(ToInt(cFields[3]))};
        }
        GiveTurns(); // from a world of before there were any
    }
    text.clear();
    if (WorldFiles::Read(cDir / "npcs.txt", text))
    {
        const auto cValues = [](const std::string& acText, TiltedPhoques::Map<uint32_t, float>& aList)
        {
            for (const auto& part : Split(acText, ','))
            {
                if (const auto cColon = part.find(':'); cColon != std::string::npos)
                    aList[static_cast<uint32_t>(ToInt(part.substr(0, cColon)))] = ToFloat(part.substr(cColon + 1));
            }
        };
        NpcRecord* pRecord = nullptr;
        for (const auto& line : Split(text, '\n'))
        {
            if (line.rfind("item\t", 0) == 0)
            {
                if (pRecord)
                    pRecord->Lines += line + "\n";
                continue;
            }
            pRecord = nullptr;
            const auto cFields = Split(line, '\t');
            if (cFields.size() != 13 || cFields[0] != "npc")
                continue;
            pRecord = &m_npcs[{cFields[1], ToId(cFields[2])}];
            pRecord->Age = std::strtod(cFields[3].c_str(), nullptr);
            pRecord->Interior = cFields[4] == "1";
            pRecord->Cell = cFields[5];
            pRecord->World = cFields[6];
            pRecord->Position = {ToFloat(cFields[7]), ToFloat(cFields[8]), ToFloat(cFields[9])};
            pRecord->Pick = cFields[10];
            cValues(cFields[11], pRecord->Values.ActorValuesList);
            cValues(cFields[12], pRecord->Values.ActorMaxValuesList);
        }
    }
    text.clear();
    if (WorldFiles::Read(cDir / "chests.txt", text))
    {
        ObjectRecord* pRecord = nullptr;
        for (const auto& line : Split(text, '\n'))
        {
            if (line.rfind("item\t", 0) == 0)
            {
                if (pRecord)
                    pRecord->Lines += line + "\n";
                continue;
            }
            pRecord = nullptr;
            const auto cFields = Split(line, '\t');
            if (cFields.size() == 3 && cFields[0] == "stored")
                m_stored.insert({cFields[1], ToId(cFields[2])});
            if (cFields.size() != 7 || cFields[0] != "chest")
                continue;
            pRecord = &m_objects[{cFields[1], ToId(cFields[2])}];
            pRecord->Age = std::strtod(cFields[3].c_str(), nullptr);
            pRecord->Interior = cFields[4] == "1";
            pRecord->Lock.IsLocked = cFields[5] == "1";
            pRecord->Lock.LockLevel = static_cast<uint8_t>(ToInt(cFields[6]));
        }
    }
    text.clear();
    if (WorldFiles::Read(cDir / "things.txt", text))
    {
        for (const auto& line : Split(text, '\n'))
        {
            const auto cFields = Split(line, '\t');
            if (cFields.size() == 4 && cFields[0] == "value")
                m_values[{cFields[1], ToId(cFields[2])}] = std::strtof(cFields[3].c_str(), nullptr);
            else if (cFields.size() == 8 && cFields[0] == "script")
                m_scripts[{cFields[1], ToId(cFields[2])}] = {std::strtod(cFields[3].c_str(), nullptr), cFields[4] == "1", cFields[5] == "1", cFields[6], std::strtof(cFields[7].c_str(), nullptr)};
            else if (cFields.size() == 7 && cFields[0] == "roll")
                m_rolls[{cFields[1], ToId(cFields[2])}] = {std::strtod(cFields[3].c_str(), nullptr), cFields[4] == "1", cFields[5] == "1", cFields[6]};
            else if ((cFields.size() == 7 || cFields.size() == 8) && cFields[0] == "thing" && ToInt(cFields[6]) >= 0 && ToInt(cFields[6]) < WorldMark::kTypeCount)
                m_marks[{cFields[1], ToId(cFields[2])}] = {std::strtod(cFields[3].c_str(), nullptr), static_cast<uint8_t>(ToInt(cFields[6])), cFields[4] == "1", cFields[5] == "1", static_cast<uint8_t>(cFields.size() == 8 ? ToInt(cFields[7]) % 3 : 0)};
        }
    }
    text.clear();
    if (WorldFiles::Read(cDir / "drops.txt", text))
    {
        DropRecord* pRecord = nullptr;
        for (const auto& line : Split(text, '\n'))
        {
            if (line.rfind("item\t", 0) == 0)
            {
                if (pRecord)
                    pRecord->Lines += line + "\n";
                continue;
            }
            pRecord = nullptr;
            const auto cFields = Split(line, '\t');
            if (cFields.size() != 13 || cFields[0] != "drop")
                continue;
            pRecord = &m_drops[ToId(cFields[1])];
            pRecord->Age = std::strtod(cFields[2].c_str(), nullptr);
            pRecord->Drop.Id = ToId(cFields[1]);
            pRecord->Drop.Keep = (ToInt(cFields[3]) & 1) != 0;
            pRecord->Taken = (ToInt(cFields[3]) & 2) != 0;
            pRecord->Lines = line + "\n";
        }
    }
    text.clear();
    if (WorldFiles::Read(cDir / "areas.txt", text))
    {
        for (const auto& line : Split(text, '\n'))
        {
            const auto cFields = Split(line, '\t');
            if (cFields.size() != 13 || cFields[0] != "area" || ToInt(cFields[6]) < 0 || ToInt(cFields[6]) >= AreaChange::kForget)
                continue;
            AreaRecord record{};
            record.Age = std::strtod(cFields[3].c_str(), nullptr);
            record.Change.Interior = cFields[4] == "1";
            record.Change.Keep = cFields[5] == "1";
            record.Change.Kind = static_cast<uint8_t>(ToInt(cFields[6]));
            for (size_t i = 0; i < 3; ++i)
            {
                record.Change.Position[i] = ToFloat(cFields[7 + i]);
                record.Change.Rotation[i] = ToFloat(cFields[10 + i]);
            }
            m_areas[{{cFields[1], ToId(cFields[2])}, record.Change.Slot()}] = record;
        }
    }
    spdlog::info("Shared world: {} things changed, {} lying around, {} changes in places", m_marks.size(), m_drops.size(), m_areas.size());
    spdlog::info("Shared world: {} killed, {} chests and {} people and enemies remembered, played {:.1f} in-game days", m_kills.size(), m_objects.size(), m_npcs.size(), m_age);
}

void WorldMemoryService::SaveKills() noexcept
{
    std::string text = "# Who was killed: plugin, id, in-game day of this world, indoors, whether what's on the body follows, whether it lay there from the start (1), died for a quest (2) or in a battle for their city (3). lies: cell, world and spot of the body, whether it was carried there (1) or is buried (2), when and by whom. turn: the day a villager comes back. Roaming groups: spot, period, how many are dead\n";
    text += fmt::format("age\t{:.4f}\n", m_age);
    for (auto it = m_kills.begin(); it != m_kills.end();)
    {
        if (IsBack(it->first, it->second))
        {
            if (!it->second.Found)
                m_revived.insert(it->first);
            it = m_kills.erase(it);
            continue;
        }
        text += fmt::format("npc\t{}\t{:06X}\t{:.4f}\t{}\t{}\t{}{}\n", it->first.first, it->first.second, it->second.Age, it->second.Interior ? 1 : 0, it->second.HasBody ? 1 : 0, it->second.Found ? 1 : it->second.Story ? 2 : it->second.Victim ? 3 : 0, it->second.Beast ? "\t1" : "");
        text += it->second.Lines.empty() ? WriteItems(it->second.Body) : it->second.Lines;
        if (it->second.HasPlace())
            text += fmt::format("lies\t{}\t{}\t{:.1f}\t{:.1f}\t{:.1f}\t{}\t{:.4f}\t{}\n", it->second.Cell.empty() ? "-" : it->second.Cell, it->second.World.empty() ? "-" : it->second.World, it->second.Position.x, it->second.Position.y, it->second.Position.z, it->second.Buried ? 2 : it->second.Carried ? 1 : 0, it->second.CarriedAt, it->second.By.empty() ? "-" : it->second.By);
        if (it->second.Turn > 0.)
            text += fmt::format("turn\t{:.4f}\n", it->second.Turn);
        ++it;
    }
    for (const auto& key : m_revived)
        text += fmt::format("alive\t{}\t{:06X}\n", key.first, key.second);
    for (auto it = m_roamers.begin(); it != m_roamers.end();)
    {
        if (it->first >= std::size(kRoamSpots) || it->second.Period != RoamPeriod(it->first))
        {
            it = m_roamers.erase(it);
            continue;
        }
        text += fmt::format("roam\t{}\t{}\t{}\n", it->first, it->second.Period, it->second.Killed);
        ++it;
    }
    m_killsDirty = !WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "kills.txt", text); // blocked by a program that reads it: again the next time
    m_ageSaved = m_age;
}

void WorldMemoryService::SaveObjects() noexcept
{
    std::string text = "# Chests someone changed: plugin, id, in-game day of this world, indoors, locked, lock level, then what's in it\n";
    for (const auto& [key, record] : m_objects)
    {
        text += fmt::format("chest\t{}\t{:06X}\t{:.4f}\t{}\t{}\t{}\n", key.first, key.second, record.Age, record.Interior ? 1 : 0, record.Lock.IsLocked ? 1 : 0, record.Lock.LockLevel);
        text += record.Lines.empty() ? WriteItems(record.Content) : record.Lines;
    }
    for (const auto& key : m_stored)
        text += fmt::format("stored\t{}\t{:06X}\n", key.first, key.second);
    m_objectsDirty = !WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "chests.txt", text); // blocked by a program that reads it: again the next time
}

// Whose days are over is back, whether anybody loads them or not: a body the game cleared away is never loaded again
void WorldMemoryService::ExpireKills() noexcept
{
    std::erase_if(
        m_kills,
        [&](const auto& acKill)
        {
            if (acKill.second.Found || IsIn(kStartDead, acKill.first) || DragonbornService::IsHim(acKill.first.first, acKill.first.second) || !IsBack(acKill.first, acKill.second))
                return false;
            m_revived.insert(acKill.first);
            m_killsDirty = true;
            return true;
        });
}

// The game carries the bodies of some people away, to a place nobody ever gets near. Then nobody loaded them, and they stayed
// dead after their days were over (Hulda, 27/12). So every game hears who is back, wherever the body is.
void WorldMemoryService::TellWhoIsBack() noexcept
{
    // A city's guards have no names, but who died in front of the gate is missing there all the same
    static const std::set<uint32_t> s_guards = []() {
        std::set<uint32_t> guards;
        for (const BattleGround& ground : BattleGround::All())
            guards.insert(ground.Guards.begin(), ground.Guards.end());
        return guards;
    }();
    const auto cIsTold = [](const Key& acKey) { return IsIn(kPeople, acKey) || IsIn(kChildren, acKey) || (acKey.first == "skyrim.esm" && s_guards.count(acKey.second)); };
    std::map<uint32_t, std::set<Key>> told;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        auto& known = told[pPlayer->GetId()] = std::move(m_toldBack[pPlayer->GetId()]);
        if (!pPlayer->GetCharacter() || !pPlayer->GetCellComponent().Cell)
            continue;
        std::erase_if(known, [&](const Key& acKey) { return !m_revived.count(acKey); });
        NotifyActorsKilled notify{};
        for (const Key& key : m_revived)
        {
            uint32_t modId = 0;
            if (notify.Actors.size() >= 100 || known.count(key) || !WorldFiles::ModNameToId(m_world, key.first, modId))
                continue;
            known.insert(key);
            notify.Actors.push_back({GameId(modId, key.second), false, false, {}, true, m_here.count(key) != 0, !cIsTold(key)});
        }
        if (!notify.Actors.empty())
            pPlayer->Send(notify);
    }
    m_toldBack = std::move(told);
}

void WorldMemoryService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_world.GetWorldStoreService().IsEnabled())
        return;
    const bool cPlaying = CountPlayers() > 0;
    CheckFollowers();
    const float cDay = m_world.GetCalendarService().GetDays();
    // Waiting and fast travel skip a day at most. More than that is a player who joined with a later date.
    if (cPlaying && m_lastDay >= 0.f && cDay > m_lastDay && cDay - m_lastDay < 1.5f)
        m_age += static_cast<double>(cDay) - m_lastDay;
    m_lastDay = cPlaying ? cDay : -1.f;

    const auto cNow = std::chrono::steady_clock::now();
    if (cPlaying && cNow - m_roamAt > std::chrono::seconds(3))
    {
        m_roamAt = cNow;
        UpdateRoamers();
    }
    if (cNow - m_keepAt > std::chrono::seconds(5))
    {
        m_keepAt = cNow;
        KeepChanged();
        if (m_objectsDirty)
            SaveObjects();
        if (cNow - m_expireAt > std::chrono::seconds(60))
        {
            m_expireAt = cNow;
            ExpireMarks();
            ExpireAreas();
            ExpireKills();
        }
        if (m_areasDirty)
            SaveAreas();
        if (m_dropsDirty)
            SaveDrops();
        if (m_marksDirty)
            SaveMarks();
        if (m_killsDirty || m_age - m_ageSaved > 0.01)
            SaveKills();
        TellWhoIsBack();
        TellWhereTheyLie();
        if (cPlaying && cNow - m_tidyAt > std::chrono::seconds(60))
        {
            m_tidyAt = cNow;
            TidyTowns();
        }
        if (cNow - m_npcsSavedAt > std::chrono::seconds(60))
        {
            m_npcsSavedAt = cNow;
            SaveNpcs();
        }
    }
}
