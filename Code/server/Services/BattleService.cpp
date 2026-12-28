#include <Services/BattleService.h>
#include <Services/WorldMemoryService.h>
#include <Services/WorldStoreService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <ChatMessageTypes.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyBattle.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/RequestBattle.h>
#include <Messages/RequestDeathStateChange.h>
#include <Setting.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <random>
#include <sstream>
#include <unordered_map>

namespace
{
Console::Setting bBattles{"Battles:bBattles", "Players can start battles for a city with the Jarl of Whiterun, as often as they like", false};
Console::Setting uRaiders{"Battles:uRaiders", "How many attackers come in one battle", 250u};
Console::Setting uRaidersAtOnce{"Battles:uRaidersAtOnce", "How many of them can be alive at the same time at most. Fewer when somebody's game gets slow. The others wait until some have died", 100u};
Console::Setting uGuards{"Battles:uGuards", "How many extra guards defend the city", 30u};
Console::Setting uMostMoving{"Battles:uMostMoving", "How many characters there can be around the city altogether. Above 128 the game leaves them standing in the air", 118u};
Console::Setting uAttackSoldiers{"Battles:uAttackSoldiers", "How many soldiers go with the players when they attack another city", 200u};
Console::Setting uAttackDefenders{"Battles:uAttackDefenders", "How many defend the city the players attack", 200u};
Console::Setting bOccupation{"Battles:bOccupation", "Raiders who win keep Whiterun until the players take it back. Off: they leave again", true};
Console::Setting uGarrison{"Battles:uGarrison", "How many of them stand guard in the city they hold", 16u};
Console::Setting uRiders{"Battles:uRiders", "How many of the Imperials come on a horse", 0u};
Console::Setting bChildrenDie{"Battles:bChildrenDie", "Raiders kill children too. Off: they run like everybody else and nobody can hurt them", false};
Console::Setting uGoldForEach{"Battles:uGoldForEach", "Gold for every person who was saved, for each player who was there", 100u};

const char* const kPlugin = "TogetherBattles.esp";
const char* const kSkyrim = "Skyrim.esm";
constexpr uint32_t kTamriel = 0x3C, kGold = 0xF;
// The bases in the plugin, by Battle::Kind (tools/battles/plugin.py)
constexpr uint32_t kImperials[] = {0x810, 0x811, 0x812, 0x813};
constexpr uint32_t kArgonians[] = {0x818, 0x819, 0x81A, 0x81B};
constexpr uint32_t kStormcloaks[] = {0x81C, 0x81D, 0x81E, 0x81F};
constexpr uint32_t kGuards[] = {0x820, 0x821, 0x820, 0x820};
constexpr uint32_t kSoldiers[] = {0x822, 0x823, 0x822, 0x822}; // of Whiterun, in front of another city
constexpr uint32_t kHoldingImperials[] = {0x8B0, 0x8B1, 0x8B2, 0x8B3};
constexpr uint32_t kHoldingArgonians[] = {0x8B4, 0x8B5, 0x8B6, 0x8B7};
constexpr uint32_t kFriendlyStormcloaks[] = {0x8B8, 0x8B9, 0x8B8, 0x8B8};
constexpr uint32_t kFriendlyImperials[] = {0x8BA, 0x8BB, 0x8BA, 0x8BA};
constexpr float kAround = 12000.f; // of a player: that's what their game moves
constexpr uint32_t kFarewells = 20;
constexpr double kRaidersLeave = 100.; // until the field is cleared and the garrison stands there

Battle::Spot ToSpot(const glm::vec3& acFrom) noexcept
{
    return {acFrom.x, acFrom.y, acFrom.z};
}

const uint32_t* HoldersOf(uint8_t aKind) noexcept
{
    return aKind == NotifyBattle::kStormcloaks ? kStormcloaks : aKind == NotifyBattle::kArgonians ? kHoldingArgonians : kHoldingImperials;
}

const uint32_t* AlliesOf(uint8_t aKind) noexcept
{
    return aKind == NotifyBattle::kStormcloaks ? kFriendlyStormcloaks : aKind == NotifyBattle::kImperials ? kFriendlyImperials : kSoldiers;
}

// 1 north, 2 north-east, all the way round to 8
uint8_t SideOf(const Battle::Spot& acFrom, const BattleGround::Point& acMiddle) noexcept
{
    constexpr double cEighth = 0.785398163;
    const double cAngle = std::atan2(static_cast<double>(acFrom.X) - acMiddle.X, static_cast<double>(acFrom.Y) - acMiddle.Y);
    return static_cast<uint8_t>((static_cast<int>(std::lround(cAngle / cEighth)) + 8) % 8 + 1);
}

const char* const kNames[] = {"imperials", "argonians", "stormcloaks", "whiterun"};
} // namespace

BattleService::BattleService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&BattleService::OnUpdate>(this);
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestBattle>>().connect<&BattleService::OnRequest>(this);
    m_deathConnection = aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&BattleService::OnDeath>(this);
}

double BattleService::Now() const noexcept
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_began).count();
}

GameId BattleService::IdOf(const char* acpPlugin, uint32_t aId) const noexcept
{
    uint32_t modId = 0;
    return WorldFiles::ModNameToId(m_world, acpPlugin, modId) ? GameId(modId, aId) : GameId{};
}

void BattleService::Say(const std::string& acText, const Player* apPlayer) const noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.ChatMessage = acText.c_str();
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if ((!apPlayer || pPlayer == apPlayer) && m_world.GetWorldStoreService().IsInWorld(pPlayer))
            pPlayer->Send(chat);
    }
}

bool BattleService::IsDone(entt::entity aEntity) const noexcept
{
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    return pCharacter && pCharacter->SpawnTag.ModId == NotifySpawnEnemies::kBattleTag && (pCharacter->IsDead() || (!m_battle.IsOn() && !(m_holder && pCharacter->SpawnTag.BaseId && Now() - m_ended >= kRaidersLeave)));
}

bool BattleService::IsVictim(entt::entity aEntity, bool aHasName) const noexcept
{
    const BattleGround* pGround = m_battle.GetGround();
    const auto* pForm = m_world.try_get<FormIdComponent>(aEntity);
    // Raiders who are still around when it's decided go on for a while
    if (!pGround || !pForm || (!m_battle.IsOn() && Now() - m_ended >= kRaidersLeave))
        return false;
    const auto cIsThem = [&](uint32_t aId) { return pForm->Id == IdOf(kSkyrim, aId); };
    if (std::any_of(pGround->People.begin(), pGround->People.end(), [&](const BattleGround::Person& acPerson) { return cIsThem(acPerson.Id); }) || std::any_of(pGround->Guards.begin(), pGround->Guards.end(), cIsThem))
        return true;
    const auto* pCell = m_world.try_get<CellIdComponent>(aEntity);
    const auto* pMovement = m_world.try_get<MovementComponent>(aEntity);
    if (!aHasName || !pCell || !pMovement)
        return false;
    if (!pCell->WorldSpaceId)
        return pCell->Cell && pCell->Cell == IdOf(kSkyrim, pGround->Inside.CellId);
    return (pCell->WorldSpaceId == IdOf(kSkyrim, kTamriel) || pCell->WorldSpaceId == IdOf(kSkyrim, pGround->WorldId)) && Battle::IsNear(*pGround, ToSpot(pMovement->Position));
}

GameId BattleService::WorldOf(uint8_t aCity, const GameId& acCityWorld) const noexcept
{
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    return acCityWorld == cTamriel ? cTamriel : IdOf(kSkyrim, BattleGround::All()[aCity].WorldId);
}

Battle::View BattleService::Look(uint8_t aCity, const GameId& acCityWorld) const noexcept
{
    Battle::View view;
    const BattleGround& ground = BattleGround::All()[aCity];
    const GameId cTamriel = IdOf(kSkyrim, kTamriel), cClosedCity = IdOf(kSkyrim, ground.WorldId);
    view.IsCityOpen = acCityWorld == cTamriel;

    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cCharacter = pPlayer->GetCharacter();
        const auto* pMovement = cCharacter && m_world.valid(*cCharacter) ? m_world.try_get<MovementComponent>(*cCharacter) : nullptr;
        if (!pMovement || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
            continue;
        const GameId& world = pPlayer->GetCellComponent().WorldSpaceId;
        view.Players.push_back({pPlayer->GetId(), ToSpot(pMovement->Position), world && (world == cTamriel || world == cClosedCity), world && world == cClosedCity});
    }

    std::unordered_map<GameId, size_t> people;
    const GameId cAny = IdOf(kSkyrim, 0);
    view.People.resize(ground.People.size());
    for (size_t i = 0; i < ground.People.size(); ++i)
    {
        people.emplace(GameId(cAny.ModId, ground.People[i].Id), i);
        view.People[i].IsDead = m_world.GetWorldMemoryService().IsKilled("skyrim.esm", ground.People[i].Id);
    }

    for (const auto entity : m_world.view<CharacterComponent, MovementComponent, CellIdComponent, OwnerComponent>())
    {
        const auto& character = m_world.get<CharacterComponent>(entity);
        const auto& cell = m_world.get<CellIdComponent>(entity);
        const Battle::Spot cAt = ToSpot(m_world.get<MovementComponent>(entity).Position);
        const Player* pOwner = m_world.get<OwnerComponent>(entity).GetOwner();
        if (character.SpawnTag.ModId == NotifySpawnEnemies::kBattleTag)
        {
            view.Fighters.push_back({World::ToInteger(entity), character.SpawnTag.BaseId ? Battle::Side::kDefender : Battle::Side::kAttacker, cAt, character.IsDead(), pOwner ? pOwner->GetId() : 0});
            continue;
        }
        const bool cIsOutdoors = cell.WorldSpaceId && (cell.WorldSpaceId == cTamriel || cell.WorldSpaceId == cClosedCity);
        if (!character.IsDead() && cIsOutdoors && std::any_of(view.Players.begin(), view.Players.end(), [&](const Battle::Player& acPlayer) { return acPlayer.IsOutdoors && std::hypot(acPlayer.At.X - cAt.X, acPlayer.At.Y - cAt.Y) < kAround; }))
            ++view.Others;
        const auto* pForm = m_world.try_get<FormIdComponent>(entity);
        if (const auto it = pForm ? people.find(pForm->Id) : people.end(); it != people.end())
        {
            Battle::Dweller& dweller = view.People[it->second];
            dweller.IsHere = true;
            dweller.IsDead = dweller.IsDead || character.IsDead();
            dweller.IsOutdoors = cIsOutdoors;
            dweller.IsInside = cell.Cell && cell.Cell == IdOf(kSkyrim, ground.Inside.CellId);
            dweller.At = cAt;
        }
    }
    return view;
}

std::string BattleService::Start(uint8_t aWish, uint8_t aCity, uint8_t aKind, const GameId& acCityWorld) noexcept
{
    if (!bBattles)
        return "Battles for a city are turned off on this server.";
    if (m_battle.IsOn())
        return "There's a battle already.";
    if (!IdOf(kPlugin, 1))
        return "Nobody here has the soldiers for it (TogetherBattles.esp).";
    const bool cIsAttack = aWish == RequestBattle::kAttack;
    if (aCity >= BattleGround::All().size() || (!cIsAttack && aCity != 0)) // the players live in the first one
        return "Nobody has a plan for that city yet.";
    const BattleGround& ground = BattleGround::All()[aCity];
    if (aCity == 0 && cIsAttack != m_holder.has_value())
        return m_holder ? fmt::format("{} is in the hands of the enemy. It has to be taken back first.", ground.cpName) : fmt::format("Nobody holds {}.", ground.cpName);

    m_city = aCity;
    m_kind = !cIsAttack ? (aKind == NotifyBattle::kArgonians ? NotifyBattle::kArgonians : NotifyBattle::kImperials) : aCity == 0 ? *m_holder : static_cast<uint8_t>(NotifyBattle::kStormcloaks);
    // Nobody fights their own, and the Argonians are nobody's friends
    m_ally = (aKind == NotifyBattle::kStormcloaks || aKind == NotifyBattle::kImperials) && aKind != m_kind ? aKind : static_cast<uint8_t>(NotifyBattle::kWhiterun);
    m_cityWorld = WorldOf(aCity, acCityWorld);
    m_riders = 0;
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);

    Battle::Rules rules;
    rules.Attackers = std::clamp(uRaiders.value_as<uint32_t>(), 1u, 5000u);
    rules.AttackersAtOnce = std::max(uRaidersAtOnce.value_as<uint32_t>(), rules.PerGroup);
    rules.Defenders = uGuards.value_as<uint32_t>();
    rules.Movable = uMostMoving.value_as<uint32_t>();
    rules.AreWeAttacking = cIsAttack;
    rules.IsFromAllAround = !cIsAttack && m_kind == NotifyBattle::kArgonians;
    rules.SmallGroups = !cIsAttack && m_kind == NotifyBattle::kImperials ? uRiders.value_as<uint32_t>() : 0;
    if (cIsAttack)
    {
        // Two armies share the room that's there
        rules.Attackers = std::clamp(uAttackSoldiers.value_as<uint32_t>(), 1u, 5000u);
        rules.Defenders = std::clamp(uAttackDefenders.value_as<uint32_t>(), 1u, 5000u);
        rules.AttackersAtOnce = 40;
        rules.DefendersAtOnce = 60;
    }
    const Battle::View cView = Look(m_city, m_cityWorld);
    if (!cIsAttack && std::none_of(cView.Players.begin(), cView.Players.end(), [&](const Battle::Player& acPlayer) { return !acPlayer.IsOutdoors || Battle::IsNear(ground, acPlayer.At); }))
        return "Somebody has to be there.";
    m_started = Now();
    m_battle.Start(ground, rules, std::random_device{}(), m_started, cView);
    // Bodies and soldiers of the battle before aren't part of this one. A garrison is, for an army that takes the city back
    m_before.clear();
    for (const Battle::Fighter& fighter : cView.Fighters)
    {
        if (fighter.IsDead || !cIsAttack || aCity != 0 || fighter.Which == Battle::Side::kAttacker)
            m_before.insert(fighter.Id);
    }
    m_present.clear();
    m_gold.clear();
    m_farewells = kFarewells;
    spdlog::info("Battle: {} {} at {}, {} attackers, {} guards, {} of {} people are in it", rules.AreWeAttacking ? "attack on" : "defence of", ground.cpName, m_cityWorld == cTamriel ? "the open city" : "the closed city", rules.Attackers, rules.Defenders, ground.People.size() - m_battle.Count(Battle::Fate::kAway), ground.People.size());
    Tell();
    return {};
}

void BattleService::OnRequest(const PacketEvent<RequestBattle>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    if (!m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    if (packet.What == RequestBattle::kGiveUp)
        return; // only the server window ends it early
    if (packet.What == RequestBattle::kFrames)
    {
        m_battle.OnFrames(acMessage.pPlayer->GetId(), packet.Kind, Now());
        if (packet.City == 0 && packet.CityWorld) // the mod that opens it may have come since then
            m_heldWorld = WorldOf(0, packet.CityWorld);
        return;
    }
    if (const std::string cWhyNot = Start(packet.What, packet.City, packet.Kind, packet.CityWorld); !cWhyNot.empty())
        Say(cWhyNot, acMessage.pPlayer);
}

void BattleService::OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept
{
    const auto cEntity = static_cast<entt::entity>(acMessage.Packet.Id);
    const auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr;
    const auto* pOwner = pCharacter ? m_world.try_get<OwnerComponent>(cEntity) : nullptr;
    if (acMessage.Packet.IsDead && pOwner && pCharacter->SpawnTag.ModId == NotifySpawnEnemies::kBattleTag && !m_before.count(acMessage.Packet.Id) && pOwner->IsCurrentOwner(acMessage.pPlayer, acMessage.Packet.OwnershipEpoch))
        m_battle.OnDeath(acMessage.Packet.Id, pCharacter->SpawnTag.BaseId ? Battle::Side::kDefender : Battle::Side::kAttacker);
}

void BattleService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_next || !bBattles)
        return;
    m_next = cNow + 1s;
    if (!m_isLoaded)
        Load();
    if (!m_battle.IsOn())
    {
        // For a game that was loading, and to clear the field. After that only so that everybody can ask the Jarl
        const bool cIsNews = m_farewells != 0;
        if (cIsNews)
            --m_farewells;
        if ((cIsNews || ++m_quiet >= 10) && IdOf(kPlugin, 1))
        {
            m_quiet = 0;
            Tell();
        }
        KeepGarrison();
        return;
    }

    Battle::View view = Look(m_city, m_cityWorld);
    std::erase_if(view.Fighters, [&](const Battle::Fighter& acFighter) {
        if (!m_before.count(acFighter.Id))
            return false;
        view.Others += !acFighter.IsDead;
        return true;
    });
    const Battle::View& cView = view;
    for (const auto& player : cView.Players)
    {
        if (player.IsOutdoors && Battle::IsNear(*m_battle.GetGround(), player.At))
            ++m_present[player.Id];
    }
    const bool cIsAttack = m_battle.GetRules().AreWeAttacking;
    const uint32_t* const pAttackers = cIsAttack ? AlliesOf(m_ally) : m_kind == NotifyBattle::kArgonians ? kArgonians : kImperials;
    const uint32_t* const pDefenders = cIsAttack ? HoldersOf(m_kind) : kGuards;
    for (const auto& order : m_battle.Tick(Now(), cView))
        BringIn(order, order.Which == Battle::Side::kAttacker ? pAttackers : pDefenders, m_cityWorld);
    if (m_battle.IsOver())
        Finish();
    Tell();
}

// ---- A city that was lost --------------------------------------------------------------------------------------------------

void BattleService::SetHolder(std::optional<uint8_t> aHolder) noexcept
{
    if (m_holder == aHolder)
        return;
    const BattleGround& ground = BattleGround::All()[0];
    m_holder = aHolder;
    m_ended = Now();
    m_farewells = kFarewells;
    if (m_holder)
        m_heldWorld = m_cityWorld;
    else
    {
        // The guards the city had before
        uint32_t back = 0;
        for (const uint32_t cId : ground.Guards)
            back += m_world.GetWorldMemoryService().BringBack("skyrim.esm", cId);
        spdlog::info("Battle: {} of the guards of {} who had died come back", back, ground.cpName);
    }
    spdlog::info("Battle: {} is held by {} now", ground.cpName, m_holder ? kNames[*m_holder] : "its own people");
    Save();
}

void BattleService::KeepGarrison() noexcept
{
    if (!m_holder || Now() - m_ended < kRaidersLeave || !IdOf(kPlugin, 1))
        return;
    if (!m_heldWorld)
        m_heldWorld = m_isHeldOpen ? IdOf(kSkyrim, kTamriel) : WorldOf(0, {});
    const Battle::View cView = Look(0, m_heldWorld);
    const BattleGround& ground = BattleGround::All()[0];
    bool isAnyone = false, isInside = cView.IsCityOpen;
    for (const auto& player : cView.Players)
    {
        const bool cIsNear = player.IsOutdoors && Battle::IsNear(ground, player.At);
        isAnyone = isAnyone || cIsNear;
        isInside = isInside || (cIsNear && player.IsInCity);
    }
    // Nobody can see into a closed city from outside, there are only two pairs in front of the gate
    if (!isAnyone)
        return;
    if (const auto order = m_garrison.Garrison(ground, isInside ? uGarrison.value_as<uint32_t>() : 4u, Now(), cView))
        BringIn(*order, HoldersOf(*m_holder), m_heldWorld);
}

void BattleService::Load() noexcept
{
    if (!m_world.GetWorldStoreService().IsEnabled())
        return;
    m_isLoaded = true;
    std::string text;
    if (!WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / "battles.txt", text))
        return;
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream fields(line);
        std::string word, who, open;
        fields >> word >> who >> open;
        const auto it = std::find(std::begin(kNames), std::end(kNames), who);
        if (word != "held" || it == std::end(kNames))
            continue;
        m_holder = static_cast<uint8_t>(it - std::begin(kNames));
        m_isHeldOpen = open == "open";
        spdlog::info("Battle: {} is held by {}", BattleGround::All()[0].cpName, who);
    }
}

void BattleService::Save() const noexcept
{
    if (!m_world.GetWorldStoreService().IsEnabled())
        return;
    std::string text = "# Who took Whiterun in a raid and keeps it until the players take it back, and whether the city was open then\n";
    if (m_holder)
        text += fmt::format("held {} {}\n", kNames[*m_holder], m_heldWorld == IdOf(kSkyrim, kTamriel) ? "open" : "closed");
    WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "battles.txt", text);
}

// ----------------------------------------------------------------------------------------------------------------------------

void BattleService::BringIn(const Battle::Order& acOrder, const uint32_t* acpBases, const GameId& acCityWorld) noexcept
{
    NotifySpawnEnemies notify{};
    notify.Tag = GameId(NotifySpawnEnemies::kBattleTag, static_cast<uint32_t>(acOrder.Which));
    notify.WorldSpaceId = acOrder.IsInCity ? acCityWorld : IdOf(kSkyrim, kTamriel);
    notify.Position = glm::vec3(acOrder.At.X, acOrder.At.Y, acOrder.At.Z);
    for (const Battle::Kind kind : acOrder.Fighters)
    {
        const GameId cBase = IdOf(kPlugin, acpBases[static_cast<size_t>(kind)]);
        // The first ones of the Legion ride, where there's land to ride on
        const bool cOnHorse = acpBases == kImperials && kind == Battle::Kind::kSword && !acOrder.IsInCity && m_riders < uRiders.value_as<uint32_t>();
        m_riders += cOnHorse;
        const auto it = std::find_if(notify.Members.begin(), notify.Members.end(), [&](const auto& acMember) { return acMember.BaseId == cBase && acMember.OnHorse == cOnHorse; });
        if (it != notify.Members.end())
            ++it->Count;
        else
            notify.Members.push_back({cBase, 1, cOnHorse});
    }
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (pPlayer->GetId() == acOrder.PlayerId)
            pPlayer->Send(notify);
    }
}

void BattleService::Tell() noexcept
{
    const BattleGround* pGround = m_battle.GetGround();
    NotifyBattle notify{};
    notify.Holder = m_holder ? *m_holder + 1 : 0;
    notify.DoesJarlStay = m_world.GetWorldStoreService().IsInQuest(IdOf(kSkyrim, BattleGround::All()[0].Jarls.front()));
    if (!pGround) // none yet since the server started
    {
        for (const Player* pPlayer : m_world.GetPlayerManager())
        {
            if (m_world.GetWorldStoreService().IsInWorld(pPlayer))
                pPlayer->Send(notify);
        }
        return;
    }
    notify.State = static_cast<uint8_t>(m_battle.GetState());
    notify.City = m_city;
    notify.Kind = m_kind;
    notify.AreWeAttacking = m_battle.GetRules().AreWeAttacking;
    notify.CityWorld = m_cityWorld;
    notify.Attackers = m_battle.GetRules().Attackers;
    notify.AttackersLeft = m_battle.GetLeft(Battle::Side::kAttacker);
    notify.Defenders = m_battle.GetRules().Defenders;
    notify.DefendersLeft = m_battle.GetLeft(Battle::Side::kDefender);
    notify.Seconds = static_cast<uint32_t>(std::max(0., Now() - m_battle.GetSince()));
    for (const Battle::Fate fate : m_battle.GetPeople())
        notify.People.push_back(static_cast<uint8_t>(fate));
    notify.CanChildrenDie = bChildrenDie;
    notify.Ally = m_ally;
    notify.From = m_battle.GetRules().IsFromAllAround ? 0 : SideOf(m_battle.GetFrom(), pGround->Middle);
    notify.Hold = static_cast<uint8_t>(m_battle.GetHold() * 100.);

    // Whoever is closest to the middle has most of the houses in their game
    const Player* pHost = nullptr;
    float nearest = pGround->Reach;
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cCharacter = pPlayer->GetCharacter();
        const auto* pMovement = cCharacter && m_world.valid(*cCharacter) ? m_world.try_get<MovementComponent>(*cCharacter) : nullptr;
        if (!pMovement || !m_world.GetWorldStoreService().IsInWorld(pPlayer) || pPlayer->GetCellComponent().WorldSpaceId != m_cityWorld)
            continue;
        const float cAway = std::hypot(pMovement->Position.x - static_cast<float>(pGround->Middle.X), pMovement->Position.y - static_cast<float>(pGround->Middle.Y));
        if (cAway < nearest)
        {
            nearest = cAway;
            pHost = pPlayer;
        }
    }
    for (const Player* pPlayer : m_world.GetPlayerManager())
    {
        if (!m_world.GetWorldStoreService().IsInWorld(pPlayer))
            continue;
        notify.IsHost = pPlayer == pHost;
        const auto it = m_gold.find(pPlayer->GetId());
        notify.Gold = it == m_gold.end() ? 0 : it->second;
        pPlayer->Send(notify);
    }
}

void BattleService::Finish() noexcept
{
    const uint32_t cSaved = m_battle.Count(Battle::Fate::kSaved), cLost = m_battle.Count(Battle::Fate::kDead);
    static constexpr const char* s_ends[] = {"won", "lost", "left"};
    spdlog::info("Battle: {} after {:.0f} s, {} saved, {} dead, {} attackers and {} guards left", s_ends[static_cast<size_t>(m_battle.GetState()) - static_cast<size_t>(Battle::State::kWon)], Now() - m_started, cSaved, cLost, m_battle.GetLeft(Battle::Side::kAttacker), m_battle.GetLeft(Battle::Side::kDefender));
    if (m_city == 0 && bOccupation)
    {
        if (!m_battle.GetRules().AreWeAttacking && m_battle.GetState() == Battle::State::kLost)
            SetHolder(m_kind);
        else if (m_battle.GetRules().AreWeAttacking && m_battle.GetState() == Battle::State::kWon)
            SetHolder(std::nullopt);
    }
    m_ended = Now();
    m_farewells = kFarewells;
    if (m_battle.GetState() != Battle::State::kWon)
        return;
    uint32_t longest = 1;
    for (const auto& [id, seconds] : m_present)
        longest = std::max(longest, seconds);
    // Half of a city that lost nobody on top. An attack is worth as much as a city of thirty
    uint32_t gold = (m_battle.GetRules().AreWeAttacking ? 30u : cSaved) * uGoldForEach.value_as<uint32_t>();
    if (!m_battle.GetRules().AreWeAttacking && cLost == 0)
        gold += gold / 2;
    const GameId cGold = IdOf(kSkyrim, kGold);
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto it = m_present.find(pPlayer->GetId());
        if (it == m_present.end() || it->second * 3 < longest || !gold)
            continue;
        m_gold[pPlayer->GetId()] = gold;
        m_world.GetWorldStoreService().GiveOne(pPlayer, cGold, "Gold", static_cast<int32_t>(gold));
    }
}

void BattleService::Command(const std::string& acLine) noexcept
{
    const auto out = spdlog::get("ConOut");
    std::istringstream line(acLine);
    std::string wish;
    line >> wish;
    const auto cHas = [&](const char* acpWord) { return acLine.find(acpWord) != std::string::npos; };
    if (wish == "defend" || wish == "attack" || wish == "free")
    {
        // A game would know whether the city is open, this window doesn't
        const uint8_t cCity = wish == "attack";
        const uint8_t cAlly = cHas("legion") || cHas("imperial") ? NotifyBattle::kImperials : cHas("whiterun") || cCity ? NotifyBattle::kWhiterun : NotifyBattle::kStormcloaks;
        const GameId world = IdOf(kSkyrim, acLine.find("open") != std::string::npos ? kTamriel : BattleGround::All()[cCity].WorldId);
        const std::string cWhyNot = wish == "defend" ? Start(RequestBattle::kDefend, cCity, cHas("argonian") ? NotifyBattle::kArgonians : NotifyBattle::kImperials, world) : Start(RequestBattle::kAttack, cCity, cAlly, world);
        out->info(cWhyNot.empty() ? std::string("The battle begins") : cWhyNot);
    }
    else if (wish == "hold" && !m_battle.IsOn())
    {
        m_cityWorld = IdOf(kSkyrim, cHas("open") ? kTamriel : BattleGround::All()[0].WorldId);
        SetHolder(cHas("argonian") ? std::optional<uint8_t>(NotifyBattle::kArgonians) : cHas("nobody") ? std::nullopt : std::optional<uint8_t>(NotifyBattle::kImperials));
        out->info("Whiterun is held by {}", m_holder ? kNames[*m_holder] : "nobody");
    }
    else if (wish == "stop" && m_battle.IsOn())
    {
        m_battle.Stop();
        m_farewells = kFarewells;
        m_ended = Now();
        Tell();
        out->info("The battle is over");
    }
    else
    {
        const auto cCount = [&](Battle::Fate aFate) { return m_battle.Count(aFate); };
        out->info(
            "Battle: Whiterun is held by {}, share {:.2f}, top {:.0f} %, state {}, attackers left {} (standing {}), guards left {} (standing {}), people at home {}, running {}, safe {}, dead {}, not in it {}. /battle defend [imperials or argonians] [open], /battle attack [open], /battle free [stormcloaks, legion or whiterun] [open], /battle hold [imperials, argonians or nobody] [open], /battle stop", m_holder ? kNames[*m_holder] : "nobody", m_battle.GetShare(), m_battle.GetHold() * 100., static_cast<int>(m_battle.GetState()), m_battle.GetLeft(Battle::Side::kAttacker),
            m_battle.GetStanding(Battle::Side::kAttacker), m_battle.GetLeft(Battle::Side::kDefender), m_battle.GetStanding(Battle::Side::kDefender), cCount(Battle::Fate::kHome), cCount(Battle::Fate::kRunning), cCount(Battle::Fate::kSaved), cCount(Battle::Fate::kDead), cCount(Battle::Fate::kAway));
    }
}
