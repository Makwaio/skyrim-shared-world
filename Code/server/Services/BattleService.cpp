#include <Services/BattleService.h>
#include <Messages/NotifyHealthChangeBroadcast.h>

void InstallCrashNote(); // Code/server/CrashNote.cpp
#include <Services/WorldMemoryService.h>
#include <Services/WorldStoreService.h>
#include <Services/CalendarService.h>

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/CharacterRemoveEvent.h>
#include <Events/OwnershipTransferEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/RequestBattle.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/TeleportCommandResponse.h>
#include "CaptiveGround.h"
#include <ChatMessageTypes.h>
#include <Messages/RequestDeathStateChange.h>
#include <Setting.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <random>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace
{
Console::Setting bBattles{"Battles:bBattles", "The peoples of Skyrim fight for its cities", false};
Console::StringSetting sCities{"Battles:sCities", "The cities they attack, with commas between them, or all", "Whiterun"};
Console::Setting fFightersPerHour{"Battles:fFightersPerHour", "How many fighters every side trains in an hour of the game", 1.f};
Console::Setting uArmy{"Battles:uArmy", "With so many of them they set out to attack somebody", 50u};
Console::Setting uArmyPerCity{"Battles:uArmyPerCity", "And with so many more for every city they have won", 10u};
Console::Setting bBarracks{"Battles:bBarracks", "Soldiers come out of the houses of every city, village and camp one after the other, wait outside of it and march from there. Off: every side trains its fighters wherever it is, and all of them go together", true};
Console::Setting fBarracksEvery{"Battles:fBarracksEvery", "Seconds of play for one soldier from each barracks", 20.f};
Console::StringSetting sBarracks{"Battles:sBarracks", "How many barracks there are in a walled city, in Falkreath, Morthal, Dawnstar and Winterhold, and at home of whoever comes from outside of Skyrim or out of the Reach. A village and every other camp has one", "3 1 3"};
Console::Setting uBarracksMost{"Battles:uBarracksMost", "So many wait at one place at most, and leave it at once", 250u};
Console::Setting uBarracksFewest{"Battles:uBarracksFewest", "And with fewer nobody marches", 50u};
Console::Setting uRaidsAtOnce{"Battles:uRaidsAtOnce", "How many places one side can attack at the same time", 5u};
Console::Setting fBarracksPrice{"Battles:fBarracksPrice", "Gold for a soldier from a barracks in the first gear. Without gold nobody comes", 2.f};
Console::Setting uWaitingAtOnce{"Battles:uWaitingAtOnce", "How many of those who wait outside of a city can walk around one player at the same time", 40u};
Console::Setting bWarMoney{"Battles:bWarMoney", "Fighters and better gear cost gold, and whoever lives in a city pays taxes for it. Off: every side trains as fast as the others", true};
Console::Setting fFasterPerCity{"Battles:fFasterPerCity", "Without the money: how much faster they train fighters for every city they have won. 0.25 is a quarter", 0.25f};
Console::Setting fTaxPerHead{"Battles:fTaxPerHead", "Gold that everybody in a city pays in a day of the game", 12.f};
Console::Setting fLeastGold{"Battles:fLeastGold", "Gold that a side has at least in an hour of the game, as long as it has any place", 125.f};
Console::Setting fFighterCosts{"Battles:fFighterCosts", "Gold for a new fighter in the first gear", 125.f};
Console::Setting fMostPerHour{"Battles:fMostPerHour", "How many fighters a side can train in an hour of the game at most, however rich it is", 3.f};
Console::Setting fLootDays{"Battles:fLootDays", "How many days of taxes are found in a city that is taken", 5.f};
Console::StringSetting sGearCosts{"Battles:sGearCosts", "Gold for the second, third and fourth step of the gear", "4000 12000 30000"};
Console::Setting bCaptives{"Battles:bCaptives", "Soldiers who have lost give up, and people are taken away on the roads. They work for whoever has them, and players can free them", true};
Console::Setting bCaptivesLed{"Battles:bCaptivesLed", "Captive soldiers don't stay in a city that was only just taken: guards lead them along the road to where the ruler of that side sits, and whoever beats the guards sets them free", false};
Console::Setting fCaptiveEarns{"Battles:fCaptiveEarns", "Gold that a captive earns in a day of the game", 12.f};
Console::Setting uCaptiveDays{"Battles:uCaptiveDays", "After so many days of the game whoever has a name is home again", 30u};
Console::Setting bAllies{"Battles:bAllies", "Two sides with the same enemies can become friends by themselves, help each other and strike back for each other. Off: only what players do changes that", true};
Console::Setting bPayWagons{"Battles:bPayWagons", "Taxes go to the ruler's city on the road every morning, with guards. Off: they are there at once", true};
Console::Setting uCityGuards{"Battles:uCityGuards", "How many soldiers defend a city besides the fighters who are at home", 20u};
Console::Setting uWarnedGuards{"Battles:uWarnedGuards", "How many more when somebody warned them in time", 10u};
Console::Setting bNeutralsWake{"Battles:bNeutralsWake", "Those who keep out of the war train fighters after they were attacked. Off: only when somebody talks them into it", true};
Console::Setting uTruceDays{"Battles:uTruceDays", "How many days of the game a truce lasts", 30u};
Console::Setting uRulerAfterHours{"Battles:uRulerAfterHours", "How many hours of the game after a city has fallen it gets its new ruler", 24u};
Console::Setting uRaidersAtOnce{"Battles:uRaidersAtOnce", "How many attackers can be alive in a city at the same time at most. Fewer when somebody's game gets slow. The others wait until some have died", 60u};
Console::Setting uMostMoving{"Battles:uMostMoving", "How many characters there can be around the city altogether, dead or alive. Above 128 the game leaves them standing in the air", 118u};
Console::Setting uGarrison{"Battles:uGarrison", "How many soldiers stand guard in a city that was taken, at the same time", 16u};
Console::Setting uRiders{"Battles:uRiders", "How many of the Imperials come on a horse. It's whole groups of five, the first ones", 0u};
Console::Setting bChildrenDie{"Battles:bChildrenDie", "Raiders kill children too. Off: they run like everybody else and nobody can hurt them", false};
Console::Setting uMarchPace{"Battles:uMarchPace", "How far an army walks in a second while no player sees it", 110u};
Console::Setting uMarchersAtOnce{"Battles:uMarchersAtOnce", "How many of an army on its way can walk around one player at the same time", 50u};
Console::Setting uSiege{"Battles:uSiege", "How many seconds they fight for a city when no player is there", 480u};
Console::Setting uPatrols{"Battles:uPatrols", "How many patrols a large city has on the roads around it. The smaller ones have fewer", 3u};
Console::Setting bWarCouriers{"Battles:bWarCouriers", "What a ruler or the war table orders gets to the men by courier, and they go when he is there. Off: they go at once", true};
Console::Setting bWarGathering{"Battles:bWarGathering", "Before an attack the men of a leader who plans meet at one place and their commanders hold a council", true};
Console::Setting bBarracksBySize{"Battles:bBarracksBySize", "A place keeps only as many soldiers as fit its size", true};
Console::Setting bWarCouncil{"Battles:bWarCouncil", "Rulers send scouts and wait for a good chance before they attack, send a few men for the gold of an enemy's farms, and a part of a beaten army comes home", false};
Console::Setting bNewsTravels{"Battles:bNewsTravels", "A city only hears of an army when one of the patrol that saw it gets there. He can be stopped on the way. Off: at once", true};
Console::Setting uPatrolMen{"Battles:uPatrolMen", "And how many soldiers walk in one of them", 4u};
Console::Setting uGoldForEach{"Battles:uGoldForEach", "Gold for every person who was saved, for each player who was there", 100u};

const char* const kPlugin = "TogetherBattles.esp"; // Tools/battles/plugin.py
const char* const kSkyrim = "Skyrim.esm";
constexpr uint32_t kTamriel = 0x3C, kGold = 0xF;
constexpr float kAround = 12000.f; // of a player: that's what their game moves
constexpr double kStaysOver = 120.;    // seconds that the end of a battle is told, and that raiders who are left count as part of it
constexpr double kRaidersLeave = 100.; // until the field is cleared and the garrison stands there
constexpr float kMeetsArmy = 15000.f, kLosesArmy = 18000.f; // whoever is that close to one of them has some in their game
constexpr float kFindsGold = 6000.f;                        // from the place where the guards of the taxes fell
constexpr float kSeesArmy = 6000.f;                         // and knows of it from here on
constexpr float kPersonSees = 4000.f;
constexpr double kFromTheWalls = 120.;                   // seconds before they're there somebody sees them from the city
constexpr double kLastBit = 8000.;                       // of the road tells from which side they come
constexpr float kOutskirts = 3000.f;                     // further out than the battle itself
constexpr float kNobodyLooks = 3500.f;
constexpr float kDiesInCity = 0.3f, kDiesInRaid = 0.08f; // each of the people, when nobody was there to save them
constexpr double kTellsEvery = 10., kFightsEvery = 2.;
constexpr double kLeaderComes = 20.;           // seconds a game has to bring one in
constexpr uint32_t kNeedCaptain = 10;                 // defenders who have one
constexpr uint32_t kWasThere = 60, kHasFought = 30; // seconds in a battle, and with a weapon in their hand
constexpr size_t kRecruits = 12;  // in one city, whom players have won
constexpr size_t kAnswers = 60;   // of each kind that are remembered

Battle::Spot ToSpot(const glm::vec3& acFrom) noexcept
{
    return {acFrom.x, acFrom.y, acFrom.z};
}

float Flat(const Battle::Spot& acA, const Battle::Spot& acB) noexcept
{
    return std::hypot(acA.X - acB.X, acA.Y - acB.Y);
}

std::string Lower(std::string aText) noexcept
{
    std::transform(aText.begin(), aText.end(), aText.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
    return aText;
}

// 1 north, 2 north-east, all the way round to 8
uint8_t DirectionOf(const Battle::Spot& acFrom, const BattleGround::Point& acMiddle) noexcept
{
    constexpr double cEighth = 0.785398163;
    const double cAngle = std::atan2(static_cast<double>(acFrom.X) - acMiddle.X, static_cast<double>(acFrom.Y) - acMiddle.Y);
    return static_cast<uint8_t>((static_cast<int>(std::lround(cAngle / cEighth)) + 8) % 8 + 1);
}

// SpawnTag.BaseId of a soldier. The last bit is 1 for a defender, before that there's the number of the city, or for somebody who
// came on foot those of the army and of their group in it
constexpr uint32_t kFirstMarcher = 1u << 11, kGroups = 1u << 10;

GameId TagOf(uint8_t aCity, Battle::Side aSide) noexcept
{
    return GameId(NotifySpawnEnemies::kBattleTag, aCity << 1 | static_cast<uint32_t>(aSide));
}

GameId TagOf(uint32_t aArmyId, uint32_t aGroup, bool aIsDefender) noexcept
{
    return GameId(NotifySpawnEnemies::kBattleTag, (aArmyId * kGroups + aGroup % kGroups + 1) << 1 | static_cast<uint32_t>(aIsDefender));
}

bool IsMarcher(const GameId& acTag) noexcept
{
    return acTag.BaseId >= kFirstMarcher;
}

uint32_t ArmyIdOf(const GameId& acTag) noexcept
{
    return ((acTag.BaseId >> 1) - 1) / kGroups;
}

// The others watch the roads, they never have a part in a battle for a city
bool IsPatrol(const GameId& acTag) noexcept
{
    return IsMarcher(acTag) && ArmyIdOf(acTag) >= Patrols::kFirstId && ArmyIdOf(acTag) < Musters::kFirstId;
}

// They wait outside of a place, and fight for it when somebody comes
bool IsWaiting(const GameId& acTag) noexcept
{
    return IsMarcher(acTag) && ArmyIdOf(acTag) >= Musters::kFirstId;
}

uint32_t GroupOf(const GameId& acTag) noexcept
{
    return ((acTag.BaseId >> 1) - 1) % kGroups;
}

const char* NameOf(War::State aState) noexcept
{
    static constexpr const char* s_states[] = {"march", "march", "siege", "held", "lost"}; // one that fights on the way is still marching
    return s_states[static_cast<size_t>(aState)];
}

const char* NameOf(War::Purpose aPurpose) noexcept
{
    static constexpr const char* s_purposes[] = {"attack", "help", "home", "attack"}; // the last one goes to meet an army
    return s_purposes[static_cast<size_t>(aPurpose)];
}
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

// The name an NPC has for the helper, and back
std::string BattleService::KeyOf(const GameId& acId) const noexcept
{
    std::string mod;
    return acId && WorldFiles::ModIdToName(m_world, acId.ModId, mod) ? fmt::format("{}_{:x}", mod, acId.BaseId) : std::string();
}

std::optional<GameId> BattleService::FormOf(const std::string& acKey) const noexcept
{
    const auto cUnder = acKey.rfind('_');
    if (cUnder == std::string::npos)
        return std::nullopt;
    std::string mod = acKey.substr(0, cUnder);
    if (const auto cDot = mod.rfind("_es"); cDot != std::string::npos && cDot + 4 == mod.size())
        mod[cDot] = '.';
    const GameId cId = IdOf(mod.c_str(), static_cast<uint32_t>(std::strtoul(acKey.c_str() + cUnder + 1, nullptr, 16)));
    return cId ? std::optional(cId) : std::nullopt;
}

GameId BattleService::WorldOf(uint8_t aCity) const noexcept
{
    const auto it = m_areOpen.find(aCity);
    return IdOf(kSkyrim, it != m_areOpen.end() && it->second ? kTamriel : BattleGround::All()[aCity].WorldId);
}

const BattleService::Clash* BattleService::FindClash(uint8_t aCity) const noexcept
{
    const auto it = m_clashes.find(aCity);
    return it == m_clashes.end() ? nullptr : &it->second;
}

const War::Army* BattleService::ArmyOf(const GameId& acTag) const noexcept
{
    return IsMarcher(acTag) ? m_war.Find(ArmyIdOf(acTag)) : nullptr;
}

std::optional<uint8_t> BattleService::CityOf(const Someone& acSoldier) const noexcept
{
    const auto& grounds = BattleGround::All();
    if (!IsMarcher(acSoldier.Tag))
        return static_cast<uint8_t>(std::min<size_t>(acSoldier.Tag.BaseId >> 1, grounds.size() - 1));
    if (const War::Army* pArmy = ArmyOf(acSoldier.Tag); IsPatrol(acSoldier.Tag) || (pArmy && pArmy->Is == War::State::kMarch) || m_musters.Find(ArmyIdOf(acSoldier.Tag)))
        return std::nullopt;
    const auto it = std::find_if(grounds.begin(), grounds.end(), [&](const BattleGround& acGround) { return Battle::IsNear(acGround, acSoldier.At); });
    return it == grounds.end() ? std::nullopt : std::optional(static_cast<uint8_t>(it - grounds.begin()));
}

BattleService::Someone BattleService::See(entt::entity aEntity) const noexcept
{
    Someone someone;
    someone.Id = World::ToInteger(aEntity);
    if (const auto* pMovement = m_world.try_get<MovementComponent>(aEntity))
        someone.At = ToSpot(pMovement->Position);
    if (const auto* pForm = m_world.try_get<FormIdComponent>(aEntity))
        someone.Form = pForm->Id;
    if (const auto* pCell = m_world.try_get<CellIdComponent>(aEntity))
    {
        someone.World = pCell->WorldSpaceId;
        someone.Cell = pCell->Cell;
    }
    if (const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity))
    {
        someone.Tag = pCharacter->SpawnTag;
        someone.IsSoldier = pCharacter->SpawnTag.ModId == NotifySpawnEnemies::kBattleTag;
        someone.IsDead = pCharacter->IsDead();
        someone.IsPlayer = pCharacter->IsPlayer();
        const auto cWho = someone.IsSoldier && pCharacter->BaseId.Id.ModId == IdOf(kPlugin, 0).ModId ? BattleSide::WhoIs(pCharacter->BaseId.Id.BaseId) : std::nullopt;
        someone.Kind = cWho && cWho->Is < BattleSide::kRuler ? cWho->Kind : uint8_t{0};
        someone.IsLed = cWho && cWho->Is == BattleSide::kPrisoner;
        const auto cGaveUp = pCharacter->SpawnTag.ModId == NotifySpawnEnemies::kCaptiveTag ? BattleSide::WhoIs(pCharacter->BaseId.Id.BaseId) : std::nullopt;
        someone.Fought = cGaveUp && cGaveUp->Is < BattleSide::kRuler;
    }
    if (const auto* pOwner = m_world.try_get<OwnerComponent>(aEntity); pOwner && pOwner->GetOwner())
        someone.OwnerId = pOwner->GetOwner()->GetId();
    return someone;
}

bool BattleService::IsDone(const Someone& acSoldier) const noexcept
{
    if (acSoldier.IsDead)
        return true;
    if (IsPatrol(acSoldier.Tag))
    {
        const Patrols::Patrol* pPatrol = m_patrols.Find(ArmyIdOf(acSoldier.Tag));
        return !pPatrol || !pPatrol->Walk.IsOn();
    }
    if (IsWaiting(acSoldier.Tag))
    {
        if (const Musters::Crowd* pCrowd = m_musters.Find(ArmyIdOf(acSoldier.Tag)))
            return !pCrowd->Walk.IsOn();
        const auto cFought = CityOf(acSoldier);
        const Clash* pFought = cFought ? FindClash(*cFought) : nullptr;
        return !pFought || !pFought->Fight.IsOn();
    }
    if (const War::Army* pArmy = ArmyOf(acSoldier.Tag); pArmy && pArmy->Is == War::State::kMarch)
        return false;
    const auto cCity = CityOf(acSoldier);
    if (!cCity)
        return true;
    const Clash* pClash = FindClash(*cCity);
    if (pClash && pClash->Fight.IsOn())
        return false;
    const bool cIsNeeded = m_war.IsTaken(*cCity) || (*cCity < BattleGround::All().size() && m_war.At(*cCity).Again >= 1.);
    return !IsDefender(acSoldier.Tag) || !cIsNeeded || (pClash && Now() - pClash->Ended < kRaidersLeave);
}

bool BattleService::IsDone(entt::entity aEntity) const noexcept
{
    const Someone cWho = See(aEntity);
    return cWho.IsSoldier && IsDone(cWho);
}

bool BattleService::IsBusy(entt::entity aEntity) const noexcept
{
    const Someone cWho = See(aEntity);
    if (!cWho.IsSoldier)
        return false;
    // Friends on the road have an ear for whoever stops them
    if (const War::Army* pArmy = ArmyOf(cWho.Tag); pArmy && (pArmy->Is == War::State::kSiege || (pArmy->Is == War::State::kMarch && !pArmy->IsFriend)))
        return true;
    const auto cCity = CityOf(cWho);
    const Clash* pClash = cCity ? FindClash(*cCity) : nullptr;
    return pClash && pClash->Fight.IsOn();
}

bool BattleService::IsBusyAround(float aX, float aY) const noexcept
{
    const auto& grounds = BattleGround::All();
    const auto cIsNear = [&](float aAtX, float aAtY) { return std::hypot(aAtX - aX, aAtY - aY) < grounds[0].Reach; };
    for (const auto& [city, clash] : m_clashes)
    {
        if (clash.Fight.IsOn() && cIsNear(static_cast<float>(grounds[city].Middle.X), static_cast<float>(grounds[city].Middle.Y)))
            return true;
    }
    return std::any_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) {
        if (acArmy.Is != War::State::kMarch || acArmy.Waits > 0. || !acArmy.Walk.IsOn())
            return false;
        const auto cHead = acArmy.Walk.GetRoad().At(acArmy.Walk.GetWay());
        return cIsNear(cHead.X, cHead.Y);
    });
}

bool BattleService::IsVictim(entt::entity aEntity, bool aHasName) const noexcept
{
    const Someone cWho = See(aEntity);
    if (!cWho.Form)
        return false;
    for (const auto& [city, clash] : m_clashes)
    {
        // Raiders who are still around when it's decided go on for a while
        if (!clash.Fight.IsOn() && Now() - clash.Ended >= kRaidersLeave)
            continue;
        const BattleGround& ground = BattleGround::All()[city];
        const auto cIsThem = [&](uint32_t aId) { return cWho.Form == IdOf(kSkyrim, aId); };
        if (std::any_of(ground.People.begin(), ground.People.end(), [&](const BattleGround::Person& acPerson) { return cIsThem(acPerson.Id); }) || std::any_of(ground.Guards.begin(), ground.Guards.end(), cIsThem))
            return true;
        if (!aHasName)
            continue;
        if (cWho.World ? (cWho.World == IdOf(kSkyrim, kTamriel) || cWho.World == IdOf(kSkyrim, ground.WorldId)) && Battle::IsNear(ground, cWho.At) : cWho.Cell && cWho.Cell == IdOf(kSkyrim, ground.Inside.CellId))
            return true;
    }
    return false;
}

// ---- Every second ----------------------------------------------------------------------------------------------------------

void BattleService::ReadRules() noexcept
{
    War::Rules rules;
    rules.Trains = std::clamp(fFightersPerHour.as_float(), 0.f, 1000.f);
    rules.Muster = std::clamp(uArmy.value_as<uint32_t>(), 5u, 1000u);
    rules.PerCity = std::min(uArmyPerCity.value_as<uint32_t>(), 200u);
    rules.Faster = std::clamp(fFasterPerCity.as_float(), 0.f, 10.f);
    rules.Guards = std::clamp(uCityGuards.value_as<uint32_t>(), 1u, 500u);
    rules.Warned = std::min(uWarnedGuards.value_as<uint32_t>(), 500u);
    rules.WakesUp = bNeutralsWake;
    rules.Truce = uTruceDays.value_as<uint32_t>() * 24.;
    rules.RulerAfter = uRulerAfterHours.value_as<uint32_t>();
    rules.RulerKey = [this](uint8_t aSide, uint8_t aNumber) { return KeyOf(IdOf(kPlugin, BattleSide::RefOf(aSide, aNumber))); };
    rules.Riders = uRiders.value_as<uint32_t>();
    rules.Road.Pace = std::clamp(uMarchPace.value_as<uint32_t>(), 10u, 5000u);
    rules.Road.AtOnce = std::max(uMarchersAtOnce.value_as<uint32_t>(), rules.Road.PerGroup);
    rules.Road.Movable = uMostMoving.value_as<uint32_t>();
    rules.HasWagons = bPayWagons;
    rules.Allies.IsOn = bAllies;
    rules.Rulers.IsOn = bWarCouncil;
    rules.OrdersRide = bWarCouriers;
    rules.Councils = bWarGathering;
    rules.Posts.BySize = bBarracksBySize;
    rules.Prison.IsOn = bCaptives;
    rules.Prison.AreLed = bCaptivesLed;
    rules.Prison.PerHead = std::clamp(fCaptiveEarns.as_float(), 0.f, 10000.f);
    rules.Prison.HomeAfter = std::clamp(uCaptiveDays.value_as<uint32_t>(), 1u, 1000u) * 24.;
    rules.Money.IsOn = bWarMoney;
    rules.Money.PerHead = std::clamp(fTaxPerHead.as_float(), 0.f, 10000.f);
    rules.Money.Least = std::clamp(fLeastGold.as_float(), 0.f, 100000.f);
    rules.Money.Fighter = std::clamp(fFighterCosts.as_float(), 1.f, 100000.f);
    rules.Money.Fastest = std::clamp(fMostPerHour.as_float(), 0.f, 1000.f);
    rules.Money.LootDays = std::clamp(fLootDays.as_float(), 0.f, 100.f);
    std::string costs = sGearCosts.c_str();
    std::replace(costs.begin(), costs.end(), ',', ' ');
    std::istringstream steps(costs);
    double cost = 0.;
    for (size_t i = 1; i < rules.Money.Steps.size() && steps >> cost; ++i)
        rules.Money.Steps[i].Costs = std::clamp(cost, 0., 1e7);
    std::string open = Lower(sCities.c_str());
    std::replace(open.begin(), open.end(), ',', ' ');
    std::istringstream words(open);
    rules.IsOpen.assign(BattleGround::All().size(), false);
    for (std::string word; words >> word;)
    {
        for (size_t i = 0; i < rules.IsOpen.size(); ++i)
            rules.IsOpen[i] = rules.IsOpen[i] || word == "all" || BattleGround::Find(word) == i;
    }
    if (bBarracks)
    {
        // The numbers of npc-ideas-chatgpt/next/war-barracks.md
        rules.Posts.IsOn = true;
        rules.Posts.Every = std::clamp(fBarracksEvery.as_float(), 0.5f, 3600.f);
        std::istringstream each(sBarracks.c_str());
        for (uint32_t* pCount : {&rules.Posts.City, &rules.Posts.Town, &rules.Posts.Home})
        {
            if (uint32_t count = 0; each >> count)
                *pCount = std::min(count, 20u);
        }
        rules.Posts.Most = std::clamp(uBarracksMost.value_as<uint32_t>(), 10u, 1000u);
        rules.Posts.Enough = std::clamp(uBarracksFewest.value_as<uint32_t>(), 5u, rules.Posts.Most);
        rules.Posts.Raids = std::clamp(uRaidsAtOnce.value_as<uint32_t>(), 1u, 20u);
        rules.Money.Fighter = std::clamp(fBarracksPrice.as_float(), 0.01f, 100000.f);
        rules.Money.Start = 500.;
        rules.Money.Keeps = 600.; // room for what is held back for the walls
        rules.Walls = 1.35;
        rules.Rulers.IsOn = true;
        rules.Rulers.Scouts = 4;
        rules.Rulers.Dares = 0.35; // 40, 50 or 60 of 100, depending on the ruler
        rules.Rulers.Careful = 0.5;
        rules.Rulers.Old = 5.;
        rules.Rulers.Looks = 4.;
    }
    m_war.SetRules(rules);
    March::Rules waiting = rules.Road;
    waiting.AtOnce = std::max(uWaitingAtOnce.value_as<uint32_t>(), 1u);
    m_musters.SetRules(waiting);
    Patrols::Rules patrols;
    patrols.PerCity = std::min(uPatrols.value_as<uint32_t>(), 20u);
    patrols.Men = std::min(uPatrolMen.value_as<uint32_t>(), 10u);
    patrols.Road = rules.Road;
    patrols.NewsTravels = bNewsTravels;
    m_patrols.SetRules(patrols);
}

void BattleService::LookAround() noexcept
{
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    m_everybody.clear();
    for (const auto entity : m_world.view<CharacterComponent, MovementComponent, CellIdComponent, OwnerComponent>())
        m_everybody.push_back(See(entity));

    std::unordered_set<GameId> worlds{cTamriel};
    for (const BattleGround& ground : BattleGround::All())
        worlds.insert(IdOf(kSkyrim, ground.WorldId));
    std::vector<Watcher> players;
    std::map<uint32_t, Battle::Spot> outdoors;
    for (Player* pPlayer : m_world.GetPlayerManager())
    {
        const auto cCharacter = pPlayer->GetCharacter();
        const auto* pMovement = cCharacter && m_world.valid(*cCharacter) ? m_world.try_get<MovementComponent>(*cCharacter) : nullptr;
        if (!pMovement || !m_world.GetWorldStoreService().IsInWorld(pPlayer))
            continue;
        Watcher player;
        player.pPlayer = pPlayer;
        player.Id = pPlayer->GetId();
        player.Name = Lower(std::string(pPlayer->GetUsername().c_str(), pPlayer->GetUsername().size()));
        player.Account = m_world.GetWorldStoreService().AccountOf(pPlayer);
        player.World = pPlayer->GetCellComponent().WorldSpaceId;
        player.Cell = pPlayer->GetCellComponent().Cell;
        player.At = player.Here = ToSpot(pMovement->Position);
        // A house tells nothing about the city it's in, so whoever goes in is still where they were outside
        const auto cBefore = m_outdoors.find(player.Id);
        if (!player.World)
            player.At = cBefore != m_outdoors.end() ? cBefore->second : Battle::Spot{1e9f, 1e9f, 0.f};
        else if (!worlds.count(player.World))
            player.At = {1e9f, 1e9f, 0.f};
        if (player.At.X < 1e8f)
            outdoors.emplace(player.Id, player.At);
        if (const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Id == player.Id; }); it != m_players.end())
            std::copy(std::begin(it->Escort), std::end(it->Escort), std::begin(player.Escort));
        players.push_back(std::move(player));
    }
    m_players = std::move(players);
    m_outdoors = std::move(outdoors);
    std::erase_if(m_told, [&](const auto& acEntry) { return std::none_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Id == acEntry.first; }); });
}

bool BattleService::IsAround(const Watcher& acPlayer, uint8_t aCity) const noexcept
{
    const BattleGround& ground = BattleGround::All()[aCity];
    if (!acPlayer.World && acPlayer.Cell && acPlayer.Cell == IdOf(kSkyrim, ground.Inside.CellId))
        return true;
    return Flat(acPlayer.At, {static_cast<float>(ground.Middle.X), static_cast<float>(ground.Middle.Y), 0.f}) < ground.Reach + kOutskirts;
}

bool BattleService::IsAnyoneAround(uint8_t aCity) const noexcept
{
    return std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return IsAround(acPlayer, aCity); });
}

// A night in bed counts, a world from another day doesn't
void BattleService::PassTime() noexcept
{
    const auto& calendar = m_world.GetCalendarService();
    const double cToday = calendar.HasDate() ? calendar.GetDaysPassed() : -1.;
    m_war.SetClock(calendar.GetHour(), calendar.GetTimeScale());
    const double cPassed = m_lastDay >= 0. && cToday > m_lastDay && cToday - m_lastDay < 1.5 ? cToday - m_lastDay : 0.;
    m_lastDay = cToday;
    if (cPassed <= 0.)
        return;
    // Nobody vanishes in front of a player
    for (const auto& [city, people] : m_mayTake)
    {
        std::vector<Captives::Captive> outside = people;
        std::erase_if(outside, [&](const Captives::Captive& acPerson) { return BodyOf(acPerson); });
        m_war.SetOutside(city, std::move(outside));
    }
    m_war.Pass(cPassed * 24.);
    m_patrols.Pass(cPassed * 24.);
}

void BattleService::OnUpdate(const UpdateEvent&) noexcept
{
    InstallCrashNote();
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_next || !bBattles || !IdOf(kPlugin, 1))
        return;
    m_next = cNow + 1s;
    ReadRules();
    if (!m_isLoaded)
        Load();
    WatchSoldiers();
    LookAround();
    if (!m_players.empty()) // the calendar goes on without players, the war doesn't
    {
        PassTime();
        WatchArmies();
        for (uint8_t city = 0; city < BattleGround::All().size(); ++city)
            WatchCity(city);
        WatchCommanders();
        m_war.Tick(1.);
        CallTheirMen();
        TellCommanders();
        std::vector<Player*> screens;
        for (const Watcher& watcher : m_players)
            screens.push_back(watcher.pPlayer);
        m_table.Tick(m_war, screens);
        SaveIn(60.);
    }
    else
        m_lastDay = -1.;
    WatchOwners();
    for (uint8_t city = 0; city < BattleGround::All().size(); ++city)
        KeepGarrison(city);
    KeepCaptives();
    Sweep();
    for (const std::string& news : m_war.TakeNews())
    {
        spdlog::info("War: {}", news);
        SaveIn(1.);
    }
    for (const std::string& news : m_patrols.TakeNews())
        spdlog::info("War: {}", news);
    if (Now() >= m_saveAt)
    {
        m_saveAt = 1e300;
        Save();
    }
    Tell();
}

void BattleService::OnRequest(const PacketEvent<RequestBattle>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    if (packet.City >= BattleGround::All().size() || !m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    if (const auto it = m_clashes.find(packet.City); it != m_clashes.end())
        it->second.Fight.OnFrames(acMessage.pPlayer->GetId(), packet.Frames, Now());
    else if (packet.CityWorld) // the mod that opens it may have come since then
        m_areOpen[packet.City] = packet.CityWorld == IdOf(kSkyrim, kTamriel);
}

void BattleService::OnDeath(const PacketEvent<RequestDeathStateChange>& acMessage) noexcept
{
    const auto cEntity = static_cast<entt::entity>(acMessage.Packet.Id);
    const auto* pOwner = m_world.valid(cEntity) ? m_world.try_get<OwnerComponent>(cEntity) : nullptr;
    if (!acMessage.Packet.IsDead || !pOwner || !pOwner->IsCurrentOwner(acMessage.pPlayer, acMessage.Packet.OwnershipEpoch))
        return;
    const Someone cWho = See(cEntity);
    if (cWho.IsSoldier)
        return FallsOut(cWho);
    // Somebody of a city was killed by a player, and no war is fought there: that's murder
    const auto cKiller = static_cast<entt::entity>(acMessage.Packet.KillerId);
    const auto* pKiller = acMessage.Packet.KillerId && m_world.valid(cKiller) ? m_world.try_get<CharacterComponent>(cKiller) : nullptr;
    if (!pKiller || !pKiller->IsPlayer())
        return;
    const auto& grounds = BattleGround::All();
    for (size_t city = 0; city < grounds.size(); ++city)
    {
        const auto& people = grounds[city].People;
        if (m_clashes.count(static_cast<uint8_t>(city)) || std::none_of(people.begin(), people.end(), [&](const auto& acPerson) { return IdOf(kSkyrim, acPerson.Id) == cWho.Form; }))
            continue;
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (!pPlayer->GetCharacter() || *pPlayer->GetCharacter() != cKiller || !m_murdered.insert(cWho.Form.BaseId).second)
                continue;
            std::string name = pPlayer->GetUsername().c_str();
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
            const auto cLost = m_war.OnMurder(city, name);
            if (!cLost)
                continue;
            const uint8_t cSide = m_war.At(city).Owner;
            NotifyChatMessageBroadcast chat{};
            chat.MessageType = kSystemMessage;
            chat.PlayerName = "World";
            chat.ChatMessage = fmt::format("That was murder. {} of {} lost {:.0f} gold by it, and they think worse of you.", grounds[city].cpName, BattleSide::All()[cSide].cpName, *cLost).c_str();
            pPlayer->Send(chat);
            spdlog::info("War: {} murdered {:X} of {}, {:.0f} gold lost", name, cWho.Form.BaseId, grounds[city].cpName, *cLost);
            SaveIn(1.);
        }
        return;
    }
}

void BattleService::FallsOut(const Someone& acWho) noexcept
{
    const Someone& cWho = acWho;
    if (IsPatrol(cWho.Tag))
    {
        Patrols::Patrol* pPatrol = m_patrols.Find(ArmyIdOf(cWho.Tag));
        if (!pPatrol)
            return;
        const uint32_t cBefore = pPatrol->Walk.GetAlive();
        pPatrol->Walk.OnDeath(cWho.Id, GroupOf(cWho.Tag), cWho.Kind);
        if (pPatrol->Walk.GetAlive() < cBefore && cWho.IsLed)
        {
            if (const std::string cKey = m_patrols.LoseCaptive(*pPatrol); !cKey.empty())
                m_war.GetCaptives().Forget(cKey, Captives::Reason::kDied);
        }
        return;
    }
    if (Musters::Crowd* pCrowd = IsWaiting(cWho.Tag) ? m_musters.Find(ArmyIdOf(cWho.Tag)) : nullptr)
    {
        pCrowd->Walk.OnDeath(cWho.Id, GroupOf(cWho.Tag), cWho.Kind);
        return;
    }
    if (War::Army* pArmy = IsMarcher(cWho.Tag) ? m_war.Find(ArmyIdOf(cWho.Tag)) : nullptr; pArmy && pArmy->Is == War::State::kMarch)
    {
        pArmy->Walk.OnDeath(cWho.Id, GroupOf(cWho.Tag), cWho.Kind);
        return;
    }
    const auto cCity = CityOf(cWho);
    if (!cCity)
        return;
    const Battle::Side cSide = IsDefender(cWho.Tag) ? Battle::Side::kDefender : Battle::Side::kAttacker;
    const auto it = m_clashes.find(*cCity);
    if (it != m_clashes.end() && it->second.Fight.IsOn())
    {
        Clash& clash = it->second;
        if (clash.Before.count(cWho.Id))
            return;
        clash.Fight.OnDeath(cWho.Id, cSide);
        const bool cIsLord = cWho.Kind == BattleSide::kLord;
        const auto cLeader = std::find_if(clash.Leaders.begin(), clash.Leaders.end(), [&](const Clash::Leader& acLeader) { return acLeader.Left && acLeader.Which == cSide && (cIsLord ? acLeader.Kind == BattleSide::kLord : BattleSide::IsCaptain(acLeader.Kind) && BattleSide::IsCaptain(cWho.Kind)); });
        if (cLeader == clash.Leaders.end() || !clash.DeadLeaders.insert(cWho.Id).second)
            return;
        --cLeader->Left;
        for (War::Army& army : m_war.GetArmies())
        {
            if (cSide != Battle::Side::kAttacker || army.To != *cCity || army.Is != War::State::kSiege || !(cIsLord ? army.Walk.HasLord() : army.Walk.CountCaptains() != 0))
                continue;
            cIsLord ? army.Walk.LoseLord() : army.Walk.LoseCaptain();
            break;
        }
        spdlog::info("Battle: a {} of the {} at {} is dead", cIsLord ? "lord" : "captain", cSide == Battle::Side::kAttacker ? "attackers" : "defenders", BattleGround::All()[*cCity].cpName);
    }
    else if (cSide == Battle::Side::kDefender && !IsDone(cWho) && m_war.OnGuardDead(*cCity)) // the last of a garrison
        SaveIn(1.);
}

// A game that loads, stands still or has lost one of the soldiers says nothing about them any more, and for everybody else they stand
// there like a statue. Somebody else's game goes on with them then. With nobody else there the server waits longer, then they're
// gone and others come in their place
void BattleService::WatchSoldiers() noexcept
{
    constexpr double kSilent = 4., kSilentAlone = 30., kForgets = 30.;
    constexpr uint32_t kMostMoves = 3;
    std::map<uint32_t, Word> words;
    for (const Player* pPlayer : m_world.GetPlayerManager())
        words[pPlayer->GetId()] = {0, Now(), Now()};
    for (const auto entity : m_world.view<MovementComponent, OwnerComponent>())
    {
        const Player* pOwner = m_world.get<OwnerComponent>(entity).GetOwner();
        if (const auto it = pOwner ? words.find(pOwner->GetId()) : words.end(); it != words.end())
            it->second.Tick = std::max(it->second.Tick, m_world.get<MovementComponent>(entity).Tick);
    }
    // Only a newer word is one: with somebody taken over from another game its clock can come along, which goes ahead a little
    for (auto& [id, word] : words)
    {
        const auto it = m_words.find(id);
        if (it == m_words.end())
            continue;
        if (Answers(id))
            word.Since = it->second.Since;
        if (word.Tick <= it->second.Tick)
            word.At = it->second.At;
    }
    m_words = std::move(words);

    std::map<uint32_t, Heard> heard;
    std::vector<std::pair<entt::entity, bool>> lost;
    for (const auto entity : m_world.view<CharacterComponent, MovementComponent, CellIdComponent, OwnerComponent>())
    {
        const auto& character = m_world.get<CharacterComponent>(entity);
        const Player* pOwner = m_world.get<OwnerComponent>(entity).GetOwner();
        if (!NotifySpawnEnemies::IsOurs(character.SpawnTag) || character.IsDead() || !pOwner)
            continue;
        const uint32_t cId = World::ToInteger(entity);
        Heard entry{m_world.get<MovementComponent>(entity).Tick, pOwner->GetId(), 0, Now(), 0.};
        if (const auto it = m_heard.find(cId); it != m_heard.end())
        {
            if (it->second.Tick == entry.Tick && it->second.OwnerId == entry.OwnerId)
                entry.At = it->second.At;
            if (Now() - it->second.MovedAt < kForgets)
            {
                entry.Moves = it->second.Moves;
                entry.MovedAt = it->second.MovedAt;
            }
        }
        // Once a game goes on after it stood still, everybody in it gets a moment to be heard of again
        const bool cIsHung = !Answers(pOwner->GetId());
        const auto cWord = m_words.find(pOwner->GetId());
        const double cSilent = Now() - (cIsHung || cWord == m_words.end() ? entry.At : std::max(entry.At, cWord->second.Since));
        if (cSilent >= kSilent)
        {
            const auto& cell = m_world.get<CellIdComponent>(entity);
            bool isAnyone = false;
            for (const Player* pPlayer : m_world.GetPlayerManager())
                isAnyone = isAnyone || (pPlayer != pOwner && !pPlayer->IsPaused() && Answers(pPlayer->GetId()) && cell.IsInRange(pPlayer->GetCellComponent(), false));
            // All of that game stands still: they're still there, and go on with it if nobody else can take them. Given up here
            // they'd come back as somebody new every few seconds (273 times in three minutes, 29/12, 06:01)
            if (cIsHung ? isAnyone && entry.Moves < kMostMoves : isAnyone || cSilent >= kSilentAlone)
            {
                spdlog::info("Battle: nothing heard of {:X} for {:.0f} s from player {:X}, {}", cId, cSilent, pOwner->GetId(), entry.Moves < kMostMoves && isAnyone ? "somebody else goes on with them" : "they're gone");
                lost.emplace_back(entity, entry.Moves < kMostMoves && isAnyone);
                entry.At = entry.MovedAt = Now();
                ++entry.Moves;
            }
        }
        heard.emplace(cId, entry);
    }
    m_heard = std::move(heard);
    for (const auto& [entity, isHandedOn] : lost)
    {
        if (isHandedOn)
            m_world.GetDispatcher().trigger(OwnershipTransferEvent(entity));
        else
            TakeAway(World::ToInteger(entity));
    }
}

bool BattleService::Answers(uint32_t aPlayerId) const noexcept
{
    const auto it = m_words.find(aPlayerId);
    return it == m_words.end() || Now() - it->second.At < 3.;
}

void BattleService::TakeAway(uint32_t aId) noexcept
{
    const auto cEntity = static_cast<entt::entity>(aId);
    const auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr;
    const std::optional<uint32_t> cHorse = pCharacter ? pCharacter->RidesOn : std::nullopt;
    m_world.GetDispatcher().trigger(CharacterRemoveEvent(aId));
    if (cHorse && m_world.valid(static_cast<entt::entity>(*cHorse)))
        m_world.GetDispatcher().trigger(CharacterRemoveEvent(*cHorse));
}

void BattleService::Sweep() noexcept
{
    for (const Someone& someone : m_everybody)
    {
        if (someone.IsSoldier && !someone.IsDead && m_world.valid(static_cast<entt::entity>(someone.Id)) && IsDone(someone) &&
            std::none_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return Flat(acPlayer.At, someone.At) < kNobodyLooks; }))
            TakeAway(someone.Id);
    }
}

// ---- Armies on their way ---------------------------------------------------------------------------------------------------

// One of enemies, one of friends and two patrols at the same time are as many as a game can show. Whoever has one keeps it
void BattleService::ChooseEscorts() noexcept
{
    using Army = NotifyBattle::Army;
    for (Watcher& player : m_players)
    {
        const bool cIsBusy = std::any_of(m_clashes.begin(), m_clashes.end(), [&](const auto& acEntry) { return acEntry.second.Fight.IsOn() && IsAround(player, acEntry.first); });
        for (uint8_t column = 0; column < Army::kColumns; ++column)
        {
            auto& escort = player.Escort[column];
            if (column >= Army::kPatrol)
            {
                const auto cIsHere = [&](const Patrols::Patrol& acPatrol, float aReach) { return !cIsBusy && acPatrol.Waits <= 0. && acPatrol.Walk.IsOn() && acPatrol.Walk.IsNear(player.At, aReach); };
                const auto cIsWaiting = [&](const Musters::Crowd& acCrowd, float aReach) { return !cIsBusy && acCrowd.Walk.IsOn() && acCrowd.Walk.IsNear(player.At, aReach); };
                if (const Patrols::Patrol* pPatrol = escort ? m_patrols.Find(*escort) : nullptr; pPatrol && cIsHere(*pPatrol, kLosesArmy))
                    continue;
                if (const Musters::Crowd* pCrowd = escort ? m_musters.Find(*escort) : nullptr; pCrowd && cIsWaiting(*pCrowd, kLosesArmy))
                    continue;
                const auto& patrols = m_patrols.All();
                const auto& crowds = m_musters.All();
                const auto& other = player.Escort[Army::kPatrol + Army::kPatrolToo - column];
                // One of the two is for those who wait outside of a city, if there are any
                const auto wait = std::find_if(crowds.begin(), crowds.end(), [&](const Musters::Crowd& acCrowd) { return other != acCrowd.Id && cIsWaiting(acCrowd, kMeetsArmy); });
                if (wait != crowds.end() && !(other && m_musters.Find(*other)))
                {
                    escort = wait->Id;
                    continue;
                }
                const auto it = std::find_if(patrols.begin(), patrols.end(), [&](const Patrols::Patrol& acPatrol) { return other != acPatrol.Id && cIsHere(acPatrol, kMeetsArmy); });
                escort = it == patrols.end() ? std::nullopt : std::optional(it->Id);
                continue;
            }
            const auto cIsHere = [&](const War::Army& acArmy, float aReach) { return !cIsBusy && acArmy.IsFriend == (column == Army::kFriends) && acArmy.Is == War::State::kMarch && acArmy.Waits <= 0. && !acArmy.Walk.AreHiding() && acArmy.Walk.IsNear(player.At, aReach); };
            if (const War::Army* pArmy = escort ? m_war.Find(*escort) : nullptr; pArmy && cIsHere(*pArmy, kLosesArmy))
                continue;
            const auto& armies = m_war.GetArmies();
            const auto it = std::find_if(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return cIsHere(acArmy, kMeetsArmy); });
            escort = it == armies.end() ? std::nullopt : std::optional(it->Id);
            if (escort)
                spdlog::info("War: player {:X} is close to {} {} on the way to {}, {:.0f} % of it behind them", player.Id, it->Walk.GetAlive(), BattleSide::All()[it->Side].cpMen, War::NameOf(it->To), 100. * it->Walk.GetWay() / it->Walk.GetRoad().GetLength());
        }
    }
}

March::View BattleService::LookAt(uint32_t aId, uint8_t aColumn, uint8_t aOther) const noexcept
{
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    March::View view;
    for (const Watcher& watcher : m_players)
    {
        if (watcher.Escort[aColumn] != aId && watcher.Escort[aOther] != aId)
            continue;
        March::Player player{};
        player.Id = watcher.Id;
        player.At = watcher.At;
        player.IsOutdoors = watcher.World == cTamriel;
        view.Players.push_back(player);
    }
    for (const Someone& someone : m_everybody)
    {
        if (someone.IsSoldier && IsMarcher(someone.Tag) && ArmyIdOf(someone.Tag) == aId)
            view.Bodies.push_back({someone.Id, GroupOf(someone.Tag), someone.At, someone.IsDead, someone.OwnerId, someone.Kind});
        else if (someone.World == cTamriel)
        {
            for (March::Player& player : view.Players)
                player.Others += player.IsOutdoors && Flat(player.At, someone.At) < kAround;
        }
    }
    return view;
}

void BattleService::Bring(const March::Step& acStep, uint32_t aId, uint8_t aSide, uint8_t aGear, BattleSide::Role aRole, bool aIsDefender, const Patrols::Patrol* apLeads) noexcept
{
    // The captives of a column that have no body yet
    std::vector<std::string> led = apLeads ? apLeads->Captives : std::vector<std::string>{};
    if (!led.empty() && !acStep.Orders.empty())
    {
        const auto cHere = std::count_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.IsSoldier && !acOne.IsDead && IsMarcher(acOne.Tag) && ArmyIdOf(acOne.Tag) == aId && acOne.IsLed; });
        led.resize(led.size() - std::min(led.size(), static_cast<size_t>(cHere)));
    }
    for (const uint32_t cId : acStep.Gone)
        TakeAway(cId);
    for (const March::Order& order : acStep.Orders)
    {
        std::vector<std::pair<uint32_t, bool>> soldiers;
        for (const uint8_t cKind : order.Soldiers)
        {
            // A guard in front, then they, then the other guards
            const Captives::Captive* pCaptive = led.empty() || soldiers.empty() ? nullptr : m_war.GetCaptives().Find(led.back());
            soldiers.emplace_back(pCaptive ? BattleSide::IdOf(pCaptive->Side, BattleSide::kPrisoner, LooksOf(*pCaptive)) : BattleSide::IdOf(aSide, aRole, cKind, aGear), order.AreRiding);
            if (soldiers.size() > 1 && !led.empty())
                led.pop_back();
        }
        BringIn(order.PlayerId, order.At, IdOf(kSkyrim, kTamriel), TagOf(aId, order.Group, aIsDefender), soldiers);
    }
}

void BattleService::WalkPatrol(Patrols::Patrol& aPatrol) noexcept
{
    const March::View cView = LookAt(aPatrol.Id, NotifyBattle::Army::kPatrol, NotifyBattle::Army::kPatrolToo);
    Bring(aPatrol.Walk.Tick(Now(), cView), aPatrol.Id, aPatrol.Side, m_war.GearOf(aPatrol.Side), BattleSide::kHolder, true, &aPatrol);
}

void BattleService::WatchCommanders() noexcept
{
    std::map<std::string, BattleRoad::Place> here;
    for (const auto& [account, side] : m_war.GetCommanders())
    {
        for (const Watcher& player : m_players)
        {
            if (player.pPlayer && m_world.GetWorldStoreService().IsOnList(player.pPlayer, account.c_str()))
                here[account] = {player.At.X, player.At.Y, player.At.Z};
        }
    }
    m_war.SetPresent(std::move(here));
}

void BattleService::TellCommanders() noexcept
{
    for (const War::Word& word : m_war.TakeWords())
    {
        for (const Watcher& player : m_players)
        {
            if (!player.pPlayer || !m_world.GetWorldStoreService().IsOnList(player.pPlayer, word.To.c_str()))
                continue;
            NotifyChatMessageBroadcast chat{};
            chat.MessageType = kSystemMessage;
            chat.PlayerName = "Courier";
            chat.ChatMessage = word.Text.c_str();
            player.pPlayer->Send(chat);
            spdlog::info("War: a courier tells {}: {}", word.To, word.Text);
        }
    }
    // Whoever stands at the place where they meet hears it
    for (const War::Briefing& briefing : m_war.TakeBriefings())
    {
        const auto cMiddle = War::MiddleOf(briefing.Place);
        if (!cMiddle)
            continue;
        for (const Watcher& player : m_players)
        {
            if (!player.pPlayer || Flat(player.At, {static_cast<float>(cMiddle->X), static_cast<float>(cMiddle->Y), 0.f}) > 9000.f)
                continue;
            for (const std::string& line : briefing.Lines)
            {
                NotifyChatMessageBroadcast chat{};
                chat.MessageType = kSystemMessage;
                chat.PlayerName = "Commander";
                chat.ChatMessage = line.c_str();
                player.pPlayer->Send(chat);
            }
        }
        spdlog::info("War: the commanders of {} hold council at {} before they march on {}", BattleSide::All()[briefing.Side].cpName, War::NameOf(briefing.Place), War::NameOf(briefing.Goal));
    }
}

// He says it himself, so every game around hears it the same way
void BattleService::CallTheirMen() noexcept
{
    for (const War::Callout& call : m_war.TakeCallouts())
    {
        for (const Watcher& player : m_players)
        {
            if (!player.pPlayer || !player.pPlayer->GetCharacter() || !m_world.GetWorldStoreService().IsOnList(player.pPlayer, call.Who.c_str()))
                continue;
            NotifyChatMessageBroadcast chat{};
            chat.MessageType = kLocalChat;
            chat.PlayerName = player.pPlayer->GetUsername();
            chat.ChatMessage = fmt::format("{} of you join me", call.Men).c_str();
            GameServer::Get()->SendToPlayersInRange(chat, *player.pPlayer->GetCharacter());
            spdlog::info("War: {} leads {} men now", call.Who, call.Men);
        }
    }
}

// Those who wait outside until there are enough of them
void BattleService::WalkCrowds() noexcept
{
    std::vector<Battle::Spot> players;
    for (const Watcher& player : m_players)
    {
        if (player.World == IdOf(kSkyrim, kTamriel))
            players.push_back(player.At);
    }
    for (const auto& [city, clash] : m_clashes)
    {
        if (clash.Fight.IsOn())
            m_musters.Disband(city);
    }
    m_musters.Tick(m_war, players);
    for (Musters::Crowd& crowd : m_musters.All())
    {
        const March::View cView = LookAt(crowd.Id, NotifyBattle::Army::kPatrol, NotifyBattle::Army::kPatrolToo);
        Bring(crowd.Walk.Tick(Now(), cView), crowd.Id, crowd.Side, m_war.GearOf(crowd.Side), BattleSide::kHolder, true);
    }
}

void BattleService::WalkArmy(War::Army& aArmy) noexcept
{
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    const March::View cView = LookAt(aArmy.Id, aArmy.IsFriend, aArmy.IsFriend);
    aArmy.Near.clear();
    for (const Watcher& watcher : m_players)
    {
        if (watcher.Escort[aArmy.IsFriend] != aArmy.Id)
            continue;
        aArmy.Near.insert(watcher.Id);
        if (watcher.World != cTamriel || aArmy.Walk.AreHiding() || !aArmy.Walk.IsNear(watcher.At, kSeesArmy))
            continue;
        if (aArmy.Told.insert(watcher.Name).second)
            SaveIn(5.);
        if (aArmy.SeenBy.insert("@" + watcher.Name).second)
            AddFact("sees", fmt::format("{}\t@{}", aArmy.Id, watcher.Name));
    }
    // Whoever lives there and looks that way
    for (const Someone& someone : m_everybody)
    {
        if (cView.Bodies.empty() || someone.IsSoldier || someone.IsPlayer || someone.IsDead || someone.World != cTamriel ||
            std::none_of(cView.Bodies.begin(), cView.Bodies.end(), [&](const March::Body& acBody) { return !acBody.IsDead && Flat(acBody.At, someone.At) < kPersonSees; }))
            continue;
        if (const std::string cKey = KeyOf(someone.Form); !cKey.empty() && aArmy.SeenBy.insert(cKey).second)
            AddFact("sees", fmt::format("{}\t{}", aArmy.Id, cKey));
    }
    aArmy.Walk.Hide(m_war.IsHiding(aArmy));
    Bring(aArmy.Walk.Tick(Now(), cView), aArmy.Id, aArmy.Side, m_war.GetTreasury().IsOn() ? aArmy.Gear : uint8_t{}, aArmy.IsFriend ? BattleSide::kFriend : BattleSide::kRaider, aArmy.Why != War::Purpose::kAttack);
}

void BattleService::Arrive(War::Army& aArmy) noexcept
{
    const uint32_t cSoldiers = aArmy.Walk.GetAlive();
    const bool cAreAttacking = m_war.Arrive(aArmy);
    const auto it = aArmy.To < BattleGround::All().size() ? m_clashes.find(static_cast<uint8_t>(aArmy.To)) : m_clashes.end();
    const bool cAreHelping = !cAreAttacking && aArmy.Why == War::Purpose::kHelp && aArmy.Is == War::State::kHeld;
    if (it == m_clashes.end() || !it->second.Fight.IsOn() || (!cAreAttacking && !cAreHelping))
        return;
    Clash& clash = it->second;
    const bool cIsOurAttack = clash.Fight.GetRules().AreWeAttacking;
    const BattleSide::Role cDefends = clash.Defenders.empty() ? BattleSide::kFriend : clash.Defenders.front().Is;
    clash.Fight.Join(cAreAttacking ? Battle::Side::kAttacker : Battle::Side::kDefender, cSoldiers);
    (cAreAttacking ? clash.Attackers : clash.Defenders).push_back({aArmy.Side, !cAreAttacking ? cDefends : cIsOurAttack ? BattleSide::kFriend : BattleSide::kRaider, cSoldiers});
}

void BattleService::WatchArmies() noexcept
{
    ChooseEscorts();
    for (War::Army& army : m_war.GetArmies())
    {
        if (army.Is != War::State::kMarch || army.Waits > 0.)
            continue;
        WalkArmy(army);
        if (army.Why == War::Purpose::kAttack && army.To < BattleGround::All().size() && m_war.At(army.To).Warned < 0. && m_war.TimeOf(army) < kFromTheWalls)
            m_war.Warn(army.To);
        if (army.Walk.IsThere())
            Arrive(army);
    }
    for (Patrols::Patrol& patrol : m_patrols.All())
    {
        if (patrol.Waits <= 0.)
            WalkPatrol(patrol);
    }
    WalkCrowds();
    m_patrols.Tick(m_war, 1.);
    // Somebody watches how one of them runs off
    for (const Patrols::Runner& runner : m_patrols.TakeRunners())
    {
        const auto it = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.IsSoldier && !acOne.IsDead && IsMarcher(acOne.Tag) && ArmyIdOf(acOne.Tag) == runner.From && GroupOf(acOne.Tag) == runner.Group; });
        const auto cEntity = it == m_everybody.end() ? entt::entity{entt::null} : static_cast<entt::entity>(it->Id);
        if (auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr)
            pCharacter->SpawnTag = TagOf(runner.Id, 0, true);
    }
    // Whoever is where the guards of captives fell has set them free
    for (const Patrols::Rescue& rescue : m_patrols.TakeRescues())
    {
        const Watcher* pSaver = nullptr;
        for (const Watcher& player : m_players)
        {
            if (!rescue.By && player.World == IdOf(kSkyrim, kTamriel) && Flat(player.At, {rescue.Last.X, rescue.Last.Y, 0.f}) < (pSaver ? Flat(pSaver->At, {rescue.Last.X, rescue.Last.Y, 0.f}) : kFindsGold))
                pSaver = &player;
        }
        for (const std::string& key : rescue.Keys)
        {
            if (Captives::Captive* pCaptive = m_war.GetCaptives().Find(key); pCaptive && pSaver)
                pCaptive->Player = pSaver->Name;
            LetGo(key);
        }
    }
    // Whoever is where the guards of the taxes fell shares what they had
    for (const Patrols::Wagon& wagon : m_patrols.TakeSpoils())
    {
        std::vector<const Watcher*> finders;
        for (const Watcher& player : m_players)
        {
            if (player.World == IdOf(kSkyrim, kTamriel) && Flat(player.At, {wagon.Last.X, wagon.Last.Y, 0.f}) < kFindsGold)
                finders.push_back(&player);
        }
        for (const Watcher* pFinder : finders)
            m_world.GetWorldStoreService().GiveOne(pFinder->pPlayer, IdOf(kSkyrim, kGold), "Gold", static_cast<int32_t>(wagon.Gold / static_cast<double>(finders.size())));
        SaveIn(1.);
    }
}

// ---- What happens at a city ------------------------------------------------------------------------------------------------

// They stand in front of it. With a player there it's a battle, otherwise they fight it out by themselves, and somebody can still
// come in the middle of it
void BattleService::WatchCity(uint8_t aCity) noexcept
{
    const auto it = m_clashes.find(aCity);
    if (it != m_clashes.end() && it->second.Fight.IsOn())
    {
        Continue(it->second);
        return;
    }
    if (it != m_clashes.end() && Now() - it->second.Ended > kStaysOver)
        m_clashes.erase(it);
    if (m_war.CountAttackers(aCity) && IsAnyoneAround(aCity))
    {
        Begin(aCity);
        return;
    }
    const double cLasts = std::max(uSiege.value_as<uint32_t>(), 1u);
    m_war.Fight(aCity, 1., cLasts);
    if (const auto& fight = m_war.At(aCity).Fight; fight && fight->Since >= cLasts)
        Settle(aCity);
}

Battle::View BattleService::Look(uint8_t aCity) const noexcept
{
    Battle::View view;
    const BattleGround& ground = BattleGround::All()[aCity];
    const GameId cTamriel = IdOf(kSkyrim, kTamriel), cClosedCity = IdOf(kSkyrim, ground.WorldId);
    view.IsCityOpen = WorldOf(aCity) == cTamriel;
    for (const Watcher& player : m_players)
    {
        if (IsAround(player, aCity))
            view.Players.push_back({player.Id, player.At, player.World && (player.World == cTamriel || player.World == cClosedCity), player.World && player.World == cClosedCity && cClosedCity != cTamriel, Answers(player.Id)});
    }

    std::unordered_map<GameId, size_t> people;
    view.People.resize(ground.People.size());
    for (size_t i = 0; i < ground.People.size(); ++i)
    {
        people.emplace(IdOf(kSkyrim, ground.People[i].Id), i);
        view.People[i].IsDead = m_world.GetWorldMemoryService().IsKilled("skyrim.esm", ground.People[i].Id);
    }

    for (const Someone& someone : m_everybody)
    {
        if (someone.IsSoldier && CityOf(someone) == aCity)
        {
            view.Fighters.push_back({someone.Id, IsDefender(someone.Tag) ? Battle::Side::kDefender : Battle::Side::kAttacker, someone.At, someone.IsDead, someone.OwnerId});
            continue;
        }
        const bool cIsOutdoors = someone.World && (someone.World == cTamriel || someone.World == cClosedCity);
        if (cIsOutdoors && std::any_of(view.Players.begin(), view.Players.end(), [&](const Battle::Player& acPlayer) { return acPlayer.IsOutdoors && Flat(acPlayer.At, someone.At) < kAround; }))
            ++view.Others;
        if (const auto it = people.find(someone.Form); it != people.end())
        {
            Battle::Dweller& dweller = view.People[it->second];
            dweller.IsHere = true;
            dweller.IsDead = dweller.IsDead || someone.IsDead;
            dweller.IsOutdoors = cIsOutdoors;
            dweller.IsInside = someone.Cell && someone.Cell == IdOf(kSkyrim, ground.Inside.CellId);
            dweller.At = someone.At;
        }
    }
    return view;
}

void BattleService::Begin(uint8_t aCity) noexcept
{
    const BattleGround& ground = BattleGround::All()[aCity];
    const auto [cAttackers, cDefenders] = m_war.CountLeft(aCity, std::max(uSiege.value_as<uint32_t>(), 1u));
    War::City& city = m_war.At(aCity);
    city.Fight.reset();
    Clash& clash = m_clashes[aCity] = Clash{};
    clash.City = aCity;

    uint32_t captains = 0, lords = 0;
    Battle::Rules rules;
    rules.AreWeAttacking = std::any_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.To == aCity && acArmy.Is == War::State::kSiege && acArmy.IsFriend; });
    for (const War::Army& army : m_war.GetArmies())
    {
        if (army.To != aCity || army.Is != War::State::kSiege)
            continue;
        if (clash.Attackers.empty())
        {
            rules.Attacks = army.For;
            clash.Side = army.Side;
            clash.ArmyId = army.Id;
            const BattleRoad& road = army.Walk.GetRoad();
            const auto cPlace = road.At(std::max(0., road.GetLength() - kLastBit));
            rules.From = Battle::Spot{cPlace.X, cPlace.Y, cPlace.Z};
        }
        clash.Attackers.push_back({army.Side, rules.AreWeAttacking ? BattleSide::kFriend : BattleSide::kRaider, army.Left.value_or(army.Walk.GetAlive())});
        clash.Riders += rules.AreWeAttacking ? 0 : army.Walk.CountUnseenRiders();
        captains += army.Walk.CountCaptains();
        lords += army.Walk.HasLord();
        for (const Watcher& player : m_players) // whoever has seen them on the road knows where they went
        {
            if (army.Told.count(player.Name))
                clash.Told.insert(player.Id);
        }
    }
    // Their helpers are the same to the game, or they'd fight each other
    const BattleSide::Role cDefends = m_war.IsTaken(aCity) ? BattleSide::kHolder : rules.AreWeAttacking ? BattleSide::kFoe : BattleSide::kFriend;
    clash.Defenders.push_back({city.Owner, cDefends, m_war.GuardsOf(aCity)});
    for (const War::Guest& guest : city.Guests)
        clash.Defenders.push_back({guest.Side, cDefends, guest.Count});

    rules.IsSplit = captains >= 2;
    clash.Leaders = {{BattleSide::kCaptain, Battle::Side::kAttacker, captains}, {BattleSide::kLord, Battle::Side::kAttacker, lords}, {BattleSide::kCaptain, Battle::Side::kDefender, cDefenders < kNeedCaptain ? 0 : std::max((cDefenders + BattleSide::kPlatoon / 2) / BattleSide::kPlatoon, 1u)}};

    rules.Attackers = std::max(cAttackers, 1u);
    rules.AttackersAtOnce = std::max(uRaidersAtOnce.value_as<uint32_t>(), rules.PerGroup);
    rules.Defenders = std::max(cDefenders - std::min(cDefenders, m_war.VolunteersOf(aCity)), 1u); // those have a body of their own
    rules.DefendersAtOnce = std::max(rules.DefendersAtOnce, rules.AreWeAttacking ? rules.AttackersAtOnce / 2 : 0u);
    rules.Movable = uMostMoving.value_as<uint32_t>();
    rules.SmallGroups = clash.Riders;
    rules.Call = 15.; // everybody on the walls has seen them come
    if (m_war.GetRules().Posts.IsOn)
    {
        for (const BattleGround::Point& spot : BattleMuster::FlagsAt(aCity, m_war.CountFlags(aCity)))
            rules.Flags.push_back({static_cast<float>(spot.X), static_cast<float>(spot.Y), static_cast<float>(spot.Z)});
        const auto cPoles = m_war.FlagsAt(aCity);
        rules.Poles.assign(cPoles.begin(), cPoles.end());
        rules.Owns = city.Owner;
        rules.Flag = m_war.GetRules().Battles.Flags;
    }
    const Battle::View cView = Look(aCity);
    clash.Began = Now();
    clash.Fight.Start(ground, rules, static_cast<uint32_t>(m_random()), clash.Began, cView);
    // Bodies and raiders of the battle before aren't part of this one. A garrison is, and whoever walked here with their own feet
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || CityOf(someone) != aCity)
            continue;
        const War::Army* pArmy = ArmyOf(someone.Tag);
        if (someone.IsDead || (!IsDefender(someone.Tag) && !(pArmy && pArmy->Is == War::State::kSiege)))
            clash.Before.insert(someone.Id);
    }
    for (size_t i = 0; i < ground.People.size(); ++i)
    {
        const auto it = city.People.find(KeyOf(IdOf(kSkyrim, ground.People[i].Id)));
        if (it != city.People.end() && War::IsVolunteer(it->first, it->second))
            clash.Fight.Arm(i);
    }
    spdlog::info("Battle: {} {}, {}, {} {} and {} defenders, {} of {} people are in it", rules.AreWeAttacking ? "attack on" : "defence of", ground.cpName, cView.IsCityOpen ? "an open city" : "a closed city", rules.Attackers, BattleSide::All()[clash.Side].cpMen, rules.Defenders, ground.People.size() - clash.Fight.Count(Battle::Fate::kAway), ground.People.size());
}

std::pair<uint8_t, BattleSide::Role> BattleService::PickSide(const std::vector<Share>& acShares) noexcept
{
    uint32_t all = 0;
    for (const Share& share : acShares)
        all += share.Count;
    uint32_t left = all ? static_cast<uint32_t>(m_random()) % all : 0;
    for (const Share& share : acShares)
    {
        if (left < share.Count)
            return {share.Side, share.Is};
        left -= share.Count;
    }
    return acShares.empty() ? std::pair<uint8_t, BattleSide::Role>{} : std::pair{acShares.front().Side, acShares.front().Is};
}

void BattleService::Continue(Clash& aClash) noexcept
{
    if (!m_war.IsStormed(aClash.City))
    {
        spdlog::info("Battle: they stop fighting at {}, there is peace", BattleGround::All()[aClash.City].cpName);
        aClash.Fight.Stop();
        aClash.Ended = Now();
        return;
    }
    Battle::View view = Look(aClash.City);
    std::erase_if(view.Fighters, [&](const Battle::Fighter& acFighter) {
        if (!aClash.Before.count(acFighter.Id))
            return false;
        ++view.Others;
        return true;
    });
    for (const auto& player : view.Players)
    {
        if (player.IsOutdoors && Battle::IsNear(*aClash.Fight.GetGround(), player.At))
        {
            ++aClash.Present[player.Id];
            const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Id == player.Id; });
            const auto cCharacter = it == m_players.end() ? std::nullopt : it->pPlayer->GetCharacter();
            const auto* pCharacter = cCharacter && m_world.valid(*cCharacter) ? m_world.try_get<CharacterComponent>(*cCharacter) : nullptr;
            aClash.Armed[player.Id] += pCharacter && pCharacter->IsWeaponDrawn();
        }
        aClash.Told.insert(player.Id);
    }
    const auto cOrders = aClash.Fight.Tick(Now(), view);
    if (const auto cTooMany = aClash.Fight.GetTooMany(view); !cTooMany.empty())
    {
        spdlog::info("Battle: {} soldiers too many at {}, taken away", cTooMany.size(), BattleGround::All()[aClash.City].cpName);
        for (const uint32_t cId : cTooMany)
            TakeAway(cId);
    }
    for (const auto& order : cOrders)
    {
        std::vector<std::pair<uint32_t, bool>> soldiers;
        const auto& shares = order.Which == Battle::Side::kAttacker ? aClash.Attackers : aClash.Defenders;
        for (const uint32_t cRoll : order.Fighters)
        {
            if (const auto cLeader = shares.empty() ? std::nullopt : NextLeader(aClash, order.Which))
            {
                // Lords only come with one side, a captain is of whoever is there first
                const auto it = std::find_if(shares.begin(), shares.end(), [&](const Share& acShare) { return *cLeader != BattleSide::kLord || BattleSide::All()[acShare.Side].IsNocturnal; });
                const Share& share = it == shares.end() ? shares.front() : *it;
                soldiers.emplace_back(BattleSide::IdOf(share.Side, share.Is, static_cast<uint8_t>(*cLeader | (cRoll % 2 ? BattleSide::kBetter : 0)), m_war.GearOf(share.Side)), false);
                continue;
            }
            const auto [cSide, cRole] = PickSide(shares);
            uint8_t kind = KindOf(cRoll, cSide);
            // The first ones of the Legion ride, where there's land to ride on, and shoot from up there
            const bool cRides = order.Which == Battle::Side::kAttacker && aClash.Riders && !cSide && !order.IsInCity;
            aClash.Riders -= cRides;
            if (cRides)
                kind = static_cast<uint8_t>(BattleSide::kBow | (kind & BattleSide::kBetter));
            soldiers.emplace_back(BattleSide::IdOf(cSide, cRole, kind, m_war.GearOf(cSide)), cRides);
        }
        BringIn(order.PlayerId, order.At, order.IsInCity ? WorldOf(aClash.City) : IdOf(kSkyrim, kTamriel), TagOf(aClash.City, order.Which), soldiers);
    }
    if (aClash.Fight.IsOn())
        WatchWhoYields(aClash, view);
    m_war.SetLeft(aClash.City, aClash.Fight.GetLeft(Battle::Side::kAttacker));
    if (const auto& poles = aClash.Fight.GetPoles(); aClash.Fight.IsOn() && !poles.empty())
    {
        m_war.SetFlags(aClash.City, poles);
        const Battle::Rules& rules = aClash.Fight.GetRules();
        if (!aClash.IsAlarm && std::any_of(poles.begin(), poles.end() - 1, [&](const Flagpole& acPole) { return acPole.Side != rules.Owns || (acPole.Raises == rules.Attacks && acPole.Up >= 0.025); }))
        {
            aClash.IsAlarm = true;
            m_war.RaiseAlarm(aClash.City);
        }
    }
    if (aClash.Fight.IsOver())
        Finish(aClash);
}

// They come with the first ones, and again when the game that had one let go of him
std::optional<uint8_t> BattleService::NextLeader(Clash& aClash, Battle::Side aSide) const noexcept
{
    for (Clash::Leader& leader : aClash.Leaders)
    {
        if (leader.Which != aSide || !leader.Left || Now() < leader.Next)
            continue;
        const auto cStanding = std::count_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acSomeone) {
            const bool cIsOne = leader.Kind == BattleSide::kLord ? acSomeone.Kind == BattleSide::kLord : BattleSide::IsCaptain(acSomeone.Kind);
            return cIsOne && acSomeone.IsSoldier && !acSomeone.IsDead && CityOf(acSomeone) == aClash.City && IsDefender(acSomeone.Tag) == (aSide == Battle::Side::kDefender) && !aClash.Before.count(acSomeone.Id);
        });
        if (cStanding >= leader.Left)
            continue;
        leader.Next = Now() + kLeaderComes;
        return leader.Kind;
    }
    return std::nullopt;
}

uint8_t BattleService::KindOf(uint32_t aRoll, uint8_t aSide) const noexcept
{
    return aRoll % BattleSide::kBattalion < BattleSide::kElites ? BattleSide::EliteOf(aRoll / BattleSide::kBattalion) : BattleSide::KindOf(aRoll, BattleSide::All()[aSide].HasMages, static_cast<float>(m_war.BetterOf(aSide)));
}

void BattleService::Finish(Clash& aClash) noexcept
{
    const uint32_t cSaved = aClash.Fight.Count(Battle::Fate::kSaved), cLost = aClash.Fight.Count(Battle::Fate::kDead);
    const bool cIsOurAttack = aClash.Fight.GetRules().AreWeAttacking;
    const auto cState = aClash.Fight.GetState();
    const BattleGround& ground = BattleGround::All()[aClash.City];
    uint32_t attackers = aClash.Fight.GetLeft(Battle::Side::kAttacker), defenders = aClash.Fight.GetLeft(Battle::Side::kDefender) + aClash.Fight.Count(Battle::Fate::kFights);
    static constexpr const char* s_ends[] = {"won", "lost", "left"};
    spdlog::info("Battle: {} is {} after {:.0f} s, {} saved, {} dead, {} attackers and {} defenders left", ground.cpName, s_ends[static_cast<size_t>(cState) - static_cast<size_t>(Battle::State::kWon)], Now() - aClash.Began, cSaved, cLost, attackers, defenders);
    aClash.Ended = Now();
    std::string fell;
    for (size_t i = 0; i < aClash.Fight.GetPeople().size(); ++i)
    {
        if (aClash.Fight.GetPeople()[i] == Battle::Fate::kDead)
            fell += "\t" + KeyOf(IdOf(kSkyrim, ground.People[i].Id));
    }
    if (!fell.empty())
        AddFact("fell", std::to_string(aClash.ArmyId) + fell);
    // Whether somebody kept their word
    for (const Watcher& player : m_players)
    {
        for (auto& [_, deal] : m_war.GetDeals())
        {
            if (deal.Is != War::Deal::Step::kMarches || deal.City != aClash.City || deal.Player != player.Name)
                continue;
            deal.WasThere = deal.WasThere || aClash.Present[player.Id] >= kWasThere;
            deal.HasFought = deal.HasFought || aClash.Armed[player.Id] >= kHasFought;
        }
    }
    if (cState == Battle::State::kLeft && !IsAnyoneAround(aClash.City)) // everybody has gone in the middle of it: they go on without them
    {
        m_war.Resume(aClash.City, attackers, defenders);
        return;
    }
    bool hasFallen = (cState == Battle::State::kWon) == cIsOurAttack;
    if (cState == Battle::State::kLeft)
    {
        const March::Outcome cEnds = m_war.Decide(aClash.City, attackers, defenders);
        hasFallen = cEnds.HasFallen;
        attackers = cEnds.AttackersLeft;
        defenders = cEnds.DefendersLeft;
    }
    m_war.Conclude(aClash.City, aClash.Side, hasFallen, attackers, defenders);
    Judge(aClash.City, hasFallen);
    if (cState != Battle::State::kWon)
        return;

    uint32_t longest = 1;
    for (const auto& [id, seconds] : aClash.Present)
        longest = std::max(longest, seconds);
    // Half of a city that lost nobody on top. An attack is worth as much as a city of thirty
    uint32_t gold = (cIsOurAttack ? 30u : cSaved) * uGoldForEach.value_as<uint32_t>();
    if (!cIsOurAttack && cLost == 0)
        gold += gold / 2;
    const GameId cGold = IdOf(kSkyrim, kGold);
    for (const Watcher& player : m_players)
    {
        const auto it = aClash.Present.find(player.Id);
        if (it == aClash.Present.end() || it->second * 3 < longest || !gold)
            continue;
        aClash.Gold[player.Id] = gold;
        m_world.GetWorldStoreService().GiveOne(player.pPlayer, cGold, "Gold", static_cast<int32_t>(gold));
    }
}

void BattleService::Settle(uint8_t aCity) noexcept
{
    const War::Siege cFight = *m_war.At(aCity).Fight;
    const BattleGround& ground = BattleGround::All()[aCity];
    std::uniform_real_distribution<float> luck(0.f, 1.f);
    std::string fell;
    uint32_t dead = 0;
    for (const auto& person : ground.People)
    {
        if (person.IsChild || luck(m_random) >= (cFight.Ends.HasFallen ? kDiesInCity : kDiesInRaid) || !m_world.GetWorldMemoryService().KillFar("skyrim.esm", person.Id, false, false, true))
            continue;
        ++dead;
        fell += "\t" + KeyOf(IdOf(kSkyrim, person.Id));
    }
    spdlog::info("Battle: {} {} without any player, {} people died", ground.cpName, cFight.Ends.HasFallen ? "has fallen" : "has held", dead);
    const auto& armies = m_war.GetArmies();
    const auto cArmy = std::find_if(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return acArmy.To == aCity && acArmy.Is == War::State::kSiege; });
    if (cArmy != armies.end() && !fell.empty())
        AddFact("fell", std::to_string(cArmy->Id) + fell);
    const uint8_t cBefore = m_war.At(aCity).Owner;
    m_war.Conclude(aCity, cFight.Side, cFight.Ends.HasFallen, cFight.Ends.AttackersLeft, cFight.Ends.DefendersLeft);
    m_war.GiveUp(aCity, m_war.At(aCity).Owner, cFight.Ends.HasFallen ? cBefore : cFight.Side, cFight.Ends.HasFallen ? cFight.Defenders : cFight.Attackers);
    Judge(aCity, cFight.Ends.HasFallen);
}

// Whoever lost it, its own guards come back with their city
void BattleService::WatchOwners() noexcept
{
    const auto& grounds = BattleGround::All();
    if (m_owners.empty())
    {
        for (const War::City& city : m_war.GetCities())
            m_owners.push_back(city.Owner);
    }
    for (uint8_t i = 0; i < grounds.size(); ++i)
    {
        if (std::exchange(m_owners[i], m_war.At(i).Owner) == m_war.At(i).Owner || m_war.IsTaken(i))
            continue;
        uint32_t back = 0;
        for (const uint32_t cId : grounds[i].Guards)
            back += m_world.GetWorldMemoryService().BringBack("skyrim.esm", cId);
        spdlog::info("Battle: {} of the guards of {} who had died come back", back, grounds[i].cpName);
    }
}

void BattleService::KeepGarrison(uint8_t aCity) noexcept
{
    const Clash* pClash = FindClash(aCity);
    const bool cIsTaken = m_war.IsTaken(aCity);
    const auto cAgain = static_cast<uint32_t>(m_war.At(aCity).Again);
    if ((!cIsTaken && !cAgain) || (pClash && (pClash->Fight.IsOn() || Now() - pClash->Ended < kRaidersLeave)) || !IsAnyoneAround(aCity))
        return;
    const Battle::View cView = Look(aCity);
    const BattleGround& ground = BattleGround::All()[aCity];
    bool isInside = cView.IsCityOpen;
    for (const auto& player : cView.Players)
        isInside = isInside || player.IsInCity;
    // Nobody can see into a closed city from outside, there are only two pairs in front of the gate
    // Where the city's own people still stand, only the extra guards come. A city that was taken has its garrison doubled
    const uint32_t cAtOnce = isInside ? uGarrison.value_as<uint32_t>() : 4u;
    const uint32_t cMost = cIsTaken ? std::min(cAtOnce * (cAgain ? 2 : 1), static_cast<uint32_t>(m_war.At(aCity).Guards) + cAgain) : std::min(cAtOnce, cAgain);
    const auto cOrder = m_garrisons[aCity].Garrison(ground, cMost, Now(), cView);
    if (!cOrder)
        return;
    const uint8_t cOwner = m_war.At(aCity).Owner;
    std::vector<std::pair<uint32_t, bool>> soldiers;
    for (const uint32_t cRoll : cOrder->Fighters)
        soldiers.emplace_back(BattleSide::IdOf(cOwner, BattleSide::kHolder, KindOf(cRoll, cOwner), m_war.GearOf(cOwner)), false);
    BringIn(cOrder->PlayerId, cOrder->At, cOrder->IsInCity ? WorldOf(aCity) : IdOf(kSkyrim, kTamriel), TagOf(aCity, cOrder->Which), soldiers);
}

void BattleService::BringIn(uint32_t aPlayerId, const Battle::Spot& acAt, const GameId& acWorld, const GameId& acTag, const std::vector<std::pair<uint32_t, bool>>& acSoldiers) noexcept
{
    NotifySpawnEnemies notify{};
    notify.Tag = acTag;
    notify.WorldSpaceId = acWorld;
    notify.Position = glm::vec3(acAt.X, acAt.Y, acAt.Z);
    for (const auto& [id, isRiding] : acSoldiers)
    {
        const GameId cBase = IdOf(kPlugin, id);
        const bool cOnHorse = isRiding;
        const auto it = std::find_if(notify.Members.begin(), notify.Members.end(), [&](const auto& acMember) { return acMember.BaseId == cBase && acMember.OnHorse == cOnHorse; });
        if (it != notify.Members.end())
            ++it->Count;
        else
            notify.Members.push_back({cBase, 1, cOnHorse});
    }
    for (const Watcher& player : m_players)
    {
        if (player.Id == aPlayerId && Answers(player.Id)) // or all of them come at once when it goes on, again and again
            player.pPlayer->Send(notify);
    }
}

// ---- What the players hear of it -------------------------------------------------------------------------------------------

// Nobody hears of a battle until they're around, and then until it's over
void BattleService::TellBattle(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept
{
    const Clash* pClash = nullptr;
    for (const auto& [city, clash] : m_clashes)
    {
        if (!clash.Told.count(acPlayer.Id))
            continue;
        const auto cWeight = [&](const Clash& acClash) { return acClash.Fight.IsOn() * 2 + IsAround(acPlayer, acClash.City); };
        if (!pClash || cWeight(clash) > cWeight(*pClash))
            pClash = &clash;
    }
    if (!pClash)
        return;
    const Battle& fight = pClash->Fight;
    const BattleGround& ground = BattleGround::All()[pClash->City];
    aNotify.State = static_cast<uint8_t>(fight.GetState());
    aNotify.City = pClash->City;
    aNotify.Side = pClash->Side;
    aNotify.AreWeAttacking = fight.GetRules().AreWeAttacking;
    aNotify.CityWorld = WorldOf(pClash->City);
    aNotify.Attackers = fight.GetRules().Attackers;
    aNotify.AttackersLeft = fight.GetLeft(Battle::Side::kAttacker);
    aNotify.Defenders = fight.GetRules().Defenders;
    aNotify.DefendersLeft = fight.GetLeft(Battle::Side::kDefender);
    aNotify.Seconds = static_cast<uint32_t>(std::max(0., Now() - fight.GetSince()));
    for (const Battle::Fate fate : fight.GetPeople())
        aNotify.People.push_back(static_cast<uint8_t>(fate));
    aNotify.CanChildrenDie = bChildrenDie;
    aNotify.From = DirectionOf(fight.GetFrom(), ground.Middle);
    aNotify.Hold = static_cast<uint8_t>(fight.GetHold() * 100.);
    const auto it = pClash->Gold.find(acPlayer.Id);
    aNotify.Gold = it == pClash->Gold.end() ? 0 : it->second;
    // Whoever is closest to the middle has most of the houses in their game
    const Watcher* pHost = nullptr;
    const auto cAway = [&](const Watcher& acWho) { return Flat(acWho.At, {static_cast<float>(ground.Middle.X), static_cast<float>(ground.Middle.Y), 0.f}); };
    for (const Watcher& player : m_players)
    {
        if (player.World == aNotify.CityWorld && cAway(player) < (pHost ? cAway(*pHost) : ground.Reach))
            pHost = &player;
    }
    aNotify.IsHost = pHost && pHost->Id == acPlayer.Id;
    if (!fight.IsOn())
        return;
    for (const auto& [key, fighter] : m_war.At(pClash->City).People)
    {
        const auto cWho = War::IsVolunteer(key, fighter) ? FormOf(key) : std::nullopt;
        if (!cWho)
            continue;
        const auto cBar = fighter.Weapon.find('|');
        aNotify.Volunteers.push_back({*cWho, cBar == std::string::npos ? GameId{} : IdOf(fighter.Weapon.substr(0, cBar).c_str(), static_cast<uint32_t>(std::strtoul(fighter.Weapon.c_str() + cBar + 1, nullptr, 16)))});
    }
}

namespace
{
// What every leader is after, when the war can say it
template <class TWar> TiltedPhoques::Vector<NotifyBattle::Wish> WishesOfAll(const TWar& acWar) noexcept
{
    TiltedPhoques::Vector<NotifyBattle::Wish> wishes;
    if constexpr (requires { acWar.WishesOf(uint8_t{}); })
    {
        for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
        {
            for (const auto& wish : acWar.WishesOf(side))
            {
                if (wishes.size() < 120)
                    wishes.push_back({side, static_cast<uint8_t>(wish.What), wish.Place < BattleRoad::kPlaces ? static_cast<uint8_t>(wish.Place) : uint8_t{0xFF}});
            }
        }
    }
    return wishes;
}
} // namespace

// What the map says about the cities and the sides
void BattleService::CountWorth() noexcept
{
    constexpr double kCountsEvery = 60.;
    TiltedPhoques::Vector<uint8_t> owners;
    for (const War::City& city : m_war.GetCities())
        owners.push_back(city.Owner);
    for (size_t place = BattleRoad::kVillages; m_war.HasVillages() && place < BattleRoad::kPlaces; ++place)
    {
        const War::City* const pVillage = m_war.TownAt(place);
        owners.push_back(pVillage ? pVillage->Owner : uint8_t{0xFF});
    }
    if (Now() - m_worthAt < kCountsEvery && owners == m_worthOwners && m_worthVersion)
        return;
    m_worthOwners = std::move(owners);
    m_worthAt = Now();
    ++m_worthVersion;
    const auto& grounds = BattleGround::All();
    const bool cHasBarracks = m_war.GetRules().Posts.IsOn;
    m_cityWorth.assign(grounds.size(), {});
    m_sideWorth.assign(BattleSide::All().size(), {});
    for (size_t i = 0; i < grounds.size(); ++i)
    {
        NotifyBattle::Worth& worth = m_cityWorth[i];
        const Captives& captives = m_war.GetCaptives();
        worth.Captives = captives.CountAt(i);
        uint32_t folk = grounds[i].Folk; // those of its villages count there
        for (size_t place = BattleRoad::kVillages; m_war.HasVillages() && place < BattleRoad::kPlaces; ++place)
        {
            if (const BattleMuster* const pVillage = BattleMuster::At(place); pVillage && pVillage->City == i)
                folk -= std::min(folk, pVillage->Folk);
        }
        worth.People = folk - std::min(folk, captives.CountAway(i)) + worth.Captives;
        worth.Flags = m_war.CountFlags(i);
        worth.Soldiers = static_cast<uint32_t>(m_war.At(i).Guards);
        worth.MostSoldiers = m_war.GetRules().Guards;
        NotifyBattle::Worth& side = m_sideWorth[m_war.At(i).Owner];
        side.People += worth.People;
        side.Captives += worth.Captives;
        side.Soldiers += worth.Soldiers;
        side.MostSoldiers += worth.MostSoldiers;
        if (cHasBarracks) // of a side they're counted below, all at once
        {
            worth.Soldiers += static_cast<uint32_t>(m_war.ReadyAt(i));
            worth.MostSoldiers += m_war.GetRules().Posts.Most;
        }
        if (!bWarMoney)
            continue;
        worth.GoldPerDay = static_cast<uint32_t>(std::lround(24. * (m_war.TaxOf(i) + captives.EarnAt(i))));
        side.GoldPerDay += worth.GoldPerDay;
    }
    // The villages and farms behind them, as in Owners: each has its own people, gold and soldiers
    for (size_t place = BattleRoad::kVillages; m_war.HasVillages() && place < BattleRoad::kPlaces; ++place)
    {
        NotifyBattle::Worth& worth = m_cityWorth.emplace_back();
        const BattleMuster* const pVillage = BattleMuster::At(place);
        const War::City* const pTown = pVillage ? m_war.TownAt(place) : nullptr;
        if (!pTown || pTown->Owner >= m_sideWorth.size())
            continue;
        const Captives& captives = m_war.GetCaptives();
        const auto& posts = m_war.GetRules().Posts;
        const bool cIsFarm = place >= BattleRoad::kFarms && place < BattleRoad::kTowns; // it feeds only a few
        worth.Captives = captives.CountAt(place);
        worth.People = pVillage->Folk + worth.Captives;
        worth.Soldiers = m_war.CountDefenders(place);
        worth.MostSoldiers = std::min(std::min(posts.Village, posts.Most), cIsFarm ? 6 + 2 * pVillage->Folk : posts.Village);
        worth.Flags = m_war.CountFlags(place);
        NotifyBattle::Worth& side = m_sideWorth[pTown->Owner];
        side.People += worth.People;
        side.Captives += worth.Captives;
        if (!bWarMoney)
            continue;
        worth.GoldPerDay = static_cast<uint32_t>(std::lround(24. * (m_war.TaxOf(place) + captives.EarnAt(place))));
        side.GoldPerDay += worth.GoldPerDay;
    }
    m_treasury.assign(bWarMoney ? m_sideWorth.size() : 0, 0);
    for (uint8_t side = 0; side < m_sideWorth.size(); ++side)
    {
        const War::Camp& camp = m_war.GetCamps()[side];
        NotifyBattle::Worth& worth = m_sideWorth[side];
        worth.Soldiers += static_cast<uint32_t>(m_war.ReadyOf(side));
        worth.MostSoldiers = cHasBarracks ? 0 : worth.MostSoldiers + m_war.MusterOf(side);
        if (camp.IsAwake && !m_war.IsBeaten(side))
            worth.SoldiersPerDay = static_cast<uint32_t>(std::lround(24. * m_war.RateOf(side)));
        if (!bWarMoney || m_war.IsBeaten(side))
            continue;
        if (camp.IsAwake)
            worth.GoldPerDay = std::max(worth.GoldPerDay, static_cast<uint32_t>(std::lround(24. * m_war.HomeGold(side))));
        worth.Gear = m_war.GearOf(side) + 1u;
        m_treasury[side] = static_cast<uint32_t>(std::lround(m_war.GetTreasury().Of(side).Chest));
    }
    for (const War::Army& army : m_war.GetArmies())
        m_sideWorth[army.Side].Soldiers += army.Walk.GetAlive();
    // A city's share of what its side trains
    for (size_t i = 0; i < grounds.size(); ++i)
    {
        const NotifyBattle::Worth& side = m_sideWorth[m_war.At(i).Owner];
        if (cHasBarracks)
            m_cityWorth[i].SoldiersPerDay = side.SoldiersPerDay ? static_cast<uint32_t>(std::lround(24. * m_war.PerMinute(i) * 60. / std::max(m_world.GetCalendarService().GetTimeScale(), 0.01f))) : 0;
        else if (side.People)
            m_cityWorth[i].SoldiersPerDay = static_cast<uint32_t>(std::lround(static_cast<double>(side.SoldiersPerDay) * m_cityWorth[i].People / side.People));
    }
    for (size_t i = grounds.size(); cHasBarracks && i < m_cityWorth.size(); ++i)
    {
        const size_t cPlace = BattleRoad::kVillages + i - grounds.size();
        const auto cHolder = m_war.HolderOf(cPlace);
        if (cHolder && *cHolder < m_sideWorth.size() && m_sideWorth[*cHolder].SoldiersPerDay)
            m_cityWorth[i].SoldiersPerDay = static_cast<uint32_t>(std::lround(24. * m_war.PerMinute(cPlace) * 60. / std::max(m_world.GetCalendarService().GetTimeScale(), 0.01f)));
    }
    m_wishes = WishesOfAll(m_war);
}

// All cities, whoever is known to come for them, and who is still alive there
TiltedPhoques::Vector<NotifyBattle::Fight> BattleService::FightsFor(const Watcher& acPlayer) const noexcept
{
    TiltedPhoques::Vector<NotifyBattle::Fight> fights;
    for (size_t city = 0; city < BattleRoad::kPlaces; ++city)
    {
        // Of the villages only those this player knows an army goes to
        if (city >= BattleGround::All().size() && (!m_war.TownAt(city) || std::none_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.To == city && acArmy.Why == War::Purpose::kAttack && acArmy.Is <= War::State::kSiege && acArmy.Told.count(acPlayer.Name); })))
            continue;
        const Clash* pClash = FindClash(static_cast<uint8_t>(city));
        const bool cIsHere = pClash && pClash->Fight.IsOn();
        const bool cKnowsIt = cIsHere && pClash->Told.count(acPlayer.Id);
        const auto cIsKnown = [&](const War::Army& acArmy) {
            if (cIsHere && acArmy.Is == War::State::kSiege)
                return false; // the battle knows better
            const auto cIsAttack = [&](const War::Army& acOther) { return acOther.To == city && acOther.Why == War::Purpose::kAttack && acOther.Is <= War::State::kSiege && acOther.Told.count(acPlayer.Name); };
            // Whoever knows what is coming hears who else is on the way
            return acArmy.Why == War::Purpose::kAttack ? cIsAttack(acArmy) || acArmy.Side != acArmy.For : cKnowsIt || std::any_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), cIsAttack);
        };
        NotifyBattle::Fight& fight = fights.emplace_back();
        fight.City = static_cast<uint8_t>(city);
        std::vector<War::Party> parties = m_war.PartiesAt(city, cIsKnown, std::max(uSiege.value_as<uint32_t>(), 1u));
        // Those who only came along are nobody's secret when the others aren't
        if (!cKnowsIt && std::none_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.To == city && acArmy.Why == War::Purpose::kAttack && acArmy.Is <= War::State::kSiege && acArmy.Told.count(acPlayer.Name); }))
            std::erase_if(parties, [](const War::Party& acParty) { return acParty.IsAttacking || acParty.Seconds > 0.; });
        if (cKnowsIt)
        {
            std::vector<War::Party> here;
            const auto cCount = [&](const std::vector<Share>& acShares, Battle::Side aSide) {
                uint32_t all = 0;
                for (const Share& share : acShares)
                    all += share.Count;
                for (const Share& share : acShares)
                {
                    const auto cLeft = static_cast<uint32_t>(std::lround(static_cast<double>(share.Count) * std::min(pClash->Fight.GetLeft(aSide), all) / std::max(all, 1u)));
                    const bool cAttacks = aSide == Battle::Side::kAttacker;
                    const auto it = std::find_if(here.begin(), here.end(), [&](const War::Party& acParty) { return acParty.Side == share.Side && acParty.IsAttacking == cAttacks; });
                    if (it == here.end())
                        here.push_back({share.Side, cAttacks, cLeft, share.Count, 0.});
                    else
                    {
                        it->Soldiers += cLeft;
                        it->Sent += share.Count;
                    }
                }
            };
            cCount(pClash->Attackers, Battle::Side::kAttacker);
            cCount(pClash->Defenders, Battle::Side::kDefender);
            for (const War::Party& party : parties)
            {
                if (party.Seconds > 0.)
                    here.push_back(party);
            }
            std::stable_sort(here.begin(), here.end(), [](const War::Party& acA, const War::Party& acB) { return acA.IsAttacking > acB.IsAttacking; });
            parties = std::move(here);
        }
        for (const War::Party& party : parties)
            fight.Troops.push_back({party.Side, party.IsAttacking, party.Soldiers, party.Sent, static_cast<uint32_t>(std::ceil(party.Seconds))});
    }
    return fights;
}

void BattleService::Tell() noexcept
{
    const auto cSides = static_cast<uint8_t>(BattleSide::All().size());
    TiltedPhoques::Vector<uint8_t> relations;
    TiltedPhoques::Vector<int8_t> feelings;
    TiltedPhoques::Vector<NotifyBattle::Called> names;
    for (uint8_t one = 0; one < cSides; ++one)
    {
        for (uint8_t other = one + 1; other < cSides; ++other)
        {
            relations.push_back(static_cast<uint8_t>(m_war.GetRelation(one, other)));
            feelings.push_back(static_cast<int8_t>(std::lround(m_war.GetFeelings(one, other))));
        }
        if (BattleSide::All()[one].Decides)
        {
            const War::Called cCalled = m_war.CalledOf(one);
            names.push_back({one, cCalled.Name.c_str(), cCalled.People.c_str()});
        }
    }
    if (relations != m_relations || feelings != m_feelings || !(names == m_names) || m_war.GetStandings() != m_standings)
    {
        m_relations = std::move(relations);
        m_feelings = std::move(feelings);
        m_names = std::move(names);
        m_standings = m_war.GetStandings();
        ++m_relationsVersion;
    }
    CountWorth();
    for (const Watcher& player : m_players)
    {
        NotifyBattle notify{};
        TellBattle(notify, player);
        TellFlags(notify, player);
        for (const Someone& someone : m_everybody)
        {
            // Those in rags never were anybody's enemy
            if (someone.Tag.ModId == NotifySpawnEnemies::kCaptiveTag && !someone.IsDead && someone.Fought && someone.World == player.World && Flat(someone.At, player.At) < kAround)
                notify.Captives.push_back({someone.Id, m_yielded.count(someone.Tag.BaseId) != 0});
        }
        for (uint8_t column = 0; column < NotifyBattle::Army::kColumns; ++column)
        {
            const auto& escort = player.Escort[column];
            const War::Army* pArmy = escort ? m_war.Find(*escort) : nullptr;
            if (pArmy && pArmy->Is == War::State::kMarch)
                notify.Armies.push_back({pArmy->Side, column, static_cast<uint8_t>(pArmy->From), static_cast<uint8_t>(pArmy->To), pArmy->Walk.GetAlive(), {}});
            if (const Patrols::Patrol* pPatrol = escort ? m_patrols.Find(*escort) : nullptr; pPatrol && pPatrol->Walk.IsOn())
                notify.Armies.push_back({pPatrol->Side, column, static_cast<uint8_t>(pPatrol->IsBack ? pPatrol->To : pPatrol->City), static_cast<uint8_t>(pPatrol->IsBack ? pPatrol->City : pPatrol->To), pPatrol->Walk.GetAlive(), {}});
            else if (const Musters::Crowd* pCrowd = escort ? m_musters.Find(*escort) : nullptr; pCrowd && pCrowd->Walk.IsOn())
                notify.Armies.push_back({pCrowd->Side, column, static_cast<uint8_t>(pCrowd->GetFrom()), static_cast<uint8_t>(pCrowd->GetTo()), pCrowd->Walk.GetAlive(), {}});
            else
                continue;
            for (const Someone& someone : m_everybody)
            {
                if (someone.IsSoldier && !someone.IsDead && IsMarcher(someone.Tag) && ArmyIdOf(someone.Tag) == *escort)
                    notify.Armies.back().Members.push_back(someone.Id);
            }
        }
        notify.Sworn = static_cast<uint8_t>(m_table.SideOf(player.Account)); // 0xFF for nobody
        for (const War::City& city : m_war.GetCities())
            notify.Owners.push_back(city.Owner);
        // And the villages behind them, in the order of their places: the map paints the land of each
        for (size_t place = BattleRoad::kVillages; m_war.HasVillages() && place < BattleRoad::kPlaces; ++place)
        {
            const War::City* pVillage = m_war.TownAt(place);
            notify.Owners.push_back(pVillage ? pVillage->Owner : uint8_t{0xFF});
        }
        for (const War::Army& army : m_war.GetArmies())
        {
            // Villages and camps are warned of as cities are. The bits for what is fought for are the cities' alone
            if (army.Why != War::Purpose::kAttack || army.Is > War::State::kSiege || !army.Told.count(player.Name))
                continue;
            notify.Threats.push_back({static_cast<uint8_t>(army.To), army.Side, static_cast<uint32_t>(m_war.TimeOf(army))});
            if (army.Is == War::State::kSiege && army.To < BattleGround::All().size())
                notify.Contested |= static_cast<uint16_t>(1u << army.To);
        }
        for (const auto& [city, clash] : m_clashes)
        {
            if (clash.Fight.IsOn() && clash.Told.count(player.Id))
                notify.Contested |= static_cast<uint16_t>(1u << city);
        }
        // The way every army has come and where it goes, for everybody until the ways are known to work (29/12), then only the own side's
        for (const War::Army& army : m_war.GetArmies())
        {
            if (army.Why != War::Purpose::kAttack || army.Is == War::State::kLost)
                continue;
            NotifyBattle::Trail trail;
            trail.Side = army.Side;
            const auto cAdd = [&](size_t aPlace) {
                if (aPlace >= BattleRoad::kPlaces)
                    return; // where they set out from isn't known
                const bool cTook = std::find(army.Took.begin(), army.Took.end(), aPlace) != army.Took.end();
                const auto cByte = static_cast<uint8_t>(aPlace | (cTook ? NotifyBattle::Trail::kTaken : 0));
                if (trail.Places.empty() || (trail.Places.back() & ~NotifyBattle::Trail::kTaken) != static_cast<int>(aPlace))
                    trail.Places.push_back(cByte);
            };
            cAdd(army.Start);
            for (const auto cPlace : army.Trail)
                cAdd(cPlace);
            cAdd(army.From);
            cAdd(army.To);
            if (army.Then < BattleRoad::kPlaces && army.Then != army.To)
                trail.Ahead.push_back(static_cast<uint8_t>(army.Then));
            const double cLength = army.Walk.GetRoad().GetLength();
            const bool cIsThere = army.Is != War::State::kMarch || cLength <= 0.;
            trail.Done = cIsThere ? 1000u : static_cast<uint32_t>(std::clamp(army.Walk.GetWay() / cLength, 0., 1.) * 1000.);
            notify.Trails.push_back(std::move(trail));
        }

        Told& told = m_told[player.Id];
        if (Now() - told.FightsAt >= kFightsEvery)
        {
            notify.Fights = FightsFor(player);
            TiltedPhoques::Vector<NotifyBattle::Fight> still = notify.Fights;
            bool isOnTheWay = false;
            for (NotifyBattle::Fight& fight : still)
            {
                for (NotifyBattle::Troop& troop : fight.Troops)
                    isOnTheWay = std::exchange(troop.Seconds, troop.Seconds ? 1u : 0u) || isOnTheWay;
            }
            if (still == told.Fights && !(isOnTheWay && Now() - told.FightsAt >= kTellsEvery))
                notify.Fights.clear();
            else
            {
                told.Fights = std::move(still);
                told.FightsAt = Now();
            }
        }
        const auto cWhatMatters = [](NotifyBattle aFrom) {
            aFrom.Seconds = 0;
            aFrom.Relations.clear();
            aFrom.Feelings.clear();
            aFrom.Names.clear();
            aFrom.Standings.clear();
            aFrom.CityWorth.clear();
            aFrom.SideWorth.clear();
            aFrom.Treasury.clear();
            aFrom.Wishes.clear();
            aFrom.Fights.clear();
            for (auto& threat : aFrom.Threats)
                threat.Seconds = 0;
            for (auto& trail : aFrom.Trails)
                trail.Done = 0; // they walk all the time, that alone is no news
            return aFrom;
        };
        const bool cIsNews = !(cWhatMatters(notify) == told.Last) || told.Relations != m_relationsVersion || told.Worth != m_worthVersion || !notify.Fights.empty();
        const bool cIsBusy = notify.State == static_cast<uint8_t>(Battle::State::kCalled) || notify.State == static_cast<uint8_t>(Battle::State::kFight) || !notify.Armies.empty();
        if (!cIsNews && !cIsBusy && Now() - told.At < kTellsEvery)
            continue;
        if (std::exchange(told.Relations, m_relationsVersion) != m_relationsVersion)
        {
            notify.Relations = m_relations;
            notify.Feelings = m_feelings;
            notify.Names = m_names;
            for (const auto& [who, value] : m_standings)
            {
                if (who.second == player.Name)
                    notify.Standings.push_back({who.first, value});
            }
        }
        if (std::exchange(told.Worth, m_worthVersion) != m_worthVersion)
        {
            notify.CityWorth = m_cityWorth;
            notify.SideWorth = m_sideWorth;
            notify.Treasury = m_treasury;
            notify.Wishes = m_wishes;
        }
        told.Last = cWhatMatters(notify);
        told.At = Now();
        player.pPlayer->Send(notify);
    }
}

void BattleService::TellFlags(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept
{
    constexpr float kSeesFlags = 16000.f;
    const auto cSides = static_cast<uint8_t>(BattleSide::All().size());
    if (m_showsFlags)
    {
        for (uint8_t side = 0; side < cSides; ++side)
            aNotify.Flags.push_back({NotifyBattle::Flag::kShow, side, cSides, side, Flagpole::kNobody, 0});
        return;
    }
    if (!m_war.GetRules().Posts.IsOn)
        return;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (!m_war.HolderOf(place))
            continue;
        const uint32_t cCount = m_war.CountFlags(place);
        const auto cSpots = BattleMuster::FlagsAt(place, cCount);
        const auto cPoles = m_war.FlagsAt(place);
        const bool cIsFar = std::none_of(cSpots.begin(), cSpots.end(), [&](const BattleGround::Point& acSpot) { return Flat(acPlayer.At, {static_cast<float>(acSpot.X), static_cast<float>(acSpot.Y), 0.f}) < kSeesFlags; });
        if (cIsFar)
        {
            // From afar only those that somebody is taking: from the player's own side or its friends, or where they know of the army
            const auto cHolder = m_war.HolderOf(place);
            const int cMine = m_table.SideOf(acPlayer.Account);
            const bool cIsOurs = cMine >= 0 && (*cHolder == cMine || m_war.GetRelation(static_cast<uint8_t>(cMine), *cHolder) == War::Relation::kAlly);
            const bool cKnowsIt = cIsOurs || std::any_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.To == place && acArmy.Why == War::Purpose::kAttack && acArmy.Told.count(acPlayer.Name); });
            if (!cKnowsIt || std::none_of(cPoles.begin(), cPoles.end(), [&](const Flagpole& acPole) { return acPole.Side != *cHolder || acPole.Raises != Flagpole::kNobody; }))
                continue;
        }
        auto& flags = cIsFar ? aNotify.Poles : aNotify.Flags;
        for (size_t i = 0; i < cPoles.size() && i < cSpots.size(); ++i)
            flags.push_back({static_cast<uint8_t>(place), static_cast<uint8_t>(i), static_cast<uint8_t>(cPoles.size()), cPoles[i].Side, cPoles[i].Raises, static_cast<uint8_t>(std::clamp(cPoles[i].Up, 0., 1.) * 100.)});
    }
}

// ---- What the people hear of it, and what they do --------------------------------------------------------------------------

void BattleService::AddFact(const std::string& acWhat, const std::string& acMore) noexcept
{
    constexpr double kToldFor = 20.;
    m_facts.push_back({Now() + kToldFor, acWhat, acMore});
}

void BattleService::Report(Facts& aFacts) noexcept
{
    if (!bBattles || !m_isLoaded)
        return;
    for (const char* cpAble : {"army", "sends", "joins", "relates", "arms", "patrols", "deals", "covenant"})
        aFacts.emplace(cpAble, "1");
    if (m_war.GetRules().Posts.IsOn)
        aFacts.emplace("barracks", "1"); // the Dragonborn says where his soldiers come out
    TellHarm(aFacts);
    const auto& sides = BattleSide::All();
    const auto& calendar = m_world.GetCalendarService();
    const double cToday = calendar.HasDate() ? calendar.GetDaysPassed() : 0., cDays = std::max(calendar.GetTimeScale(), 1.f) / 86400.;
    for (const War::Army& army : m_war.GetArmies())
    {
        Battle::Spot at{};
        if (army.Walk.IsOn())
        {
            const auto cPlace = army.Walk.GetRoad().At(army.Walk.GetWay());
            at = {cPlace.X, cPlace.Y, cPlace.Z};
        }
        else if (army.To < BattleGround::All().size())
            at = {static_cast<float>(BattleGround::All()[army.To].Middle.X), static_cast<float>(BattleGround::All()[army.To].Middle.Y), static_cast<float>(BattleGround::All()[army.To].Middle.Z)};
        const double cTime = m_war.TimeOf(army);
        aFacts.emplace("army", fmt::format("{}\t{}\t{}\t{}\t{:.0f}\t{:.0f}\t{:.0f}\t{:.2f}\t{:.4f}\t{}\t{}\t{}\t{}", army.Id, sides[army.Side].cpKey, War::NameOf(army.To), NameOf(army.Is), at.X, at.Y, at.Z, cTime / 60., cTime * cDays, army.Left.value_or(army.Walk.GetAlive()),
                                           army.To < BattleGround::All().size() && m_war.At(army.To).Warned >= 0. ? 1 : 0, NameOf(army.Why), army.From < BattleGround::All().size() ? War::NameOf(army.From) : ""));
    }
    for (uint8_t i = 0; i < BattleGround::All().size(); ++i)
    {
        const War::City& city = m_war.At(i);
        const BattleGround& ground = BattleGround::All()[i];
        aFacts.emplace("city", fmt::format("{}\t{}\t{:.0f}\t{}", ground.cpName, sides[city.Owner].cpKey, 100. * city.Guards / std::max(m_war.GetRules().Guards, 1u), sides[ground.Side].cpKey));
        if (!city.Ruler || !m_war.IsTaken(i))
            continue;
        const bool cIsNeeded = std::any_of(ground.Jarls.begin(), ground.Jarls.end(), [&](uint32_t aId) { return m_world.GetWorldStoreService().IsInQuest(IdOf(kSkyrim, aId)); });
        aFacts.emplace("ruler", fmt::format("{}\t{}\t{}\t{}\t{}", ground.cpName, sides[city.Owner].cpKey, *city.Ruler, KeyOf(IdOf(kPlugin, BattleSide::RefOf(city.Owner, *city.Ruler))), cIsNeeded ? 1 : 0));
    }
    for (const War::Arrest& arrest : m_war.GetArrests())
    {
        const Captives::Captive* pCaptive = m_war.GetCaptives().Find(arrest.Key);
        if (pCaptive && pCaptive->City < BattleGround::All().size())
            aFacts.emplace("arrest", fmt::format("{}\t{}\t{}\t{}\t{}\t{}\t{}", BattleGround::All()[arrest.City].cpName, sides[arrest.Side].cpKey, arrest.Number, arrest.Key, arrest.Heir, BattleGround::All()[pCaptive->City].cpName, sides[pCaptive->Holder].cpKey));
    }
    for (uint8_t one = 0; one < sides.size(); ++one)
    {
        const War::Camp& camp = m_war.GetCamps()[one];
        aFacts.emplace("side", fmt::format("{}\t{:.0f}\t{}\t{}\t{}\t{}", sides[one].cpKey, std::floor(camp.Fighters), m_war.MusterOf(one), camp.IsAwake ? 1 : 0, camp.IsStanding ? 1 : 0, camp.Goal ? War::NameOf(*camp.Goal) : "-"));
        for (uint8_t other = one + 1; other < sides.size(); ++other)
        {
            const bool cHasTruce = m_war.HasTruce(one, other);
            const War::Relation cIs = m_war.GetRelation(one, other);
            if (cIs != War::Relation::kNeutral || cHasTruce)
                aFacts.emplace("relation", fmt::format("{}\t{}\t{}\t{:.0f}\t{:.2f}", sides[one].cpKey, sides[other].cpKey, cHasTruce ? "truce" : War::NameOf(cIs), m_war.GetFeelings(one, other), cToday - (m_war.GetHours() - m_war.GetSince(one, other)) / 24.));
        }
    }
    for (uint8_t one = 0; one < sides.size(); ++one)
    {
        if (!sides[one].Decides)
            continue;
        const War::Called cCalled = m_war.CalledOf(one);
        aFacts.emplace("named", fmt::format("{}\t{}\t{}", sides[one].cpKey, cCalled.Name, cCalled.People));
        for (uint8_t other = 0; other < sides.size(); ++other)
        {
            if (other != one)
                aFacts.emplace("regard", fmt::format("{}\t{}\t{:.0f}\t{}\t{}", sides[one].cpKey, sides[other].cpKey, m_war.GetFeelings(one, other), m_war.HasTruce(one, other) ? "truce" : War::NameOf(m_war.GetRelation(one, other)), other < m_sideWorth.size() ? m_sideWorth[other].People : 0));
        }
    }
    for (const auto& [number, envoy] : m_war.GetEnvoys())
        aFacts.emplace("envoy", fmt::format("{}\t{}\t{}\t{}\t{:.0f}\t{}", number, sides[envoy.From].cpKey, envoy.Wants == War::Relation::kAlly ? "ally" : "peace", envoy.Against ? sides[*envoy.Against].cpKey : "-", std::max(0., envoy.Until - m_war.GetHours()), sides[envoy.To].cpKey));
    for (const auto& [number, reply] : m_war.GetReplies())
        aFacts.emplace("proposed", fmt::format("{}\t{}\t{}", number, reply.IsYes ? "yes" : "no", reply.Why));
    for (const auto& [who, value] : m_war.GetStandings())
        aFacts.emplace("standing", fmt::format("{}\t{}\t{}", sides[who.first].cpKey, who.second, value));
    for (const auto& [number, order] : m_war.GetOrders())
        aFacts.emplace("sent", order.Id ? fmt::format("{}\t{}", number, order.Id) : fmt::format("{}\tno\t{}", number, order.WhyNot));
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        if (patrol.IsOnErrand() || patrol.Waits > 0. || !patrol.Walk.IsOn())
            continue;
        std::string keys;
        for (const Someone& someone : m_everybody)
        {
            if (someone.IsSoldier && !someone.IsDead && IsMarcher(someone.Tag) && ArmyIdOf(someone.Tag) == patrol.Id)
                keys += fmt::format("{}temp{:x}", keys.empty() ? "" : " ", someone.Id);
        }
        const auto cPlace = patrol.Walk.GetRoad().At(patrol.Walk.GetWay());
        aFacts.emplace("patrol", fmt::format("{}\t{}\t{}\t{:.0f}\t{:.0f}\t{:.0f}\t{}\t{}", patrol.Id, sides[patrol.Side].cpKey, War::NameOf(patrol.City), cPlace.X, cPlace.Y, cPlace.Z, patrol.Walk.GetAlive(), keys));
    }
    for (const auto& [number, message] : m_patrols.GetMessages())
    {
        static constexpr const char* s_outcomes[] = {"runs", "there", "dead"};
        aFacts.emplace("carried", fmt::format("{}\t{}\t{}\t{}\t{:.1f}", number, s_outcomes[static_cast<size_t>(message.Is)], War::NameOf(message.City), sides[message.Side].cpKey, m_patrols.TimeOf(message) / 60.));
    }
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        if (!patrol.Captives.empty() && patrol.Walk.IsOn())
            aFacts.emplace("led", fmt::format("{}\t{}\t{}\t{}\t{}\t{}\t{:.1f}", patrol.Id, War::NameOf(patrol.To), War::NameOf(patrol.City), sides[patrol.Side].cpKey, patrol.Captives.size(), patrol.CountGuards(), m_patrols.TimeOf(patrol) / 60.));
    }
    if (bWarMoney)
    {
        aFacts.emplace("money", "1");
        const Treasury& treasury = m_war.GetTreasury();
        for (uint8_t side = 0; side < sides.size(); ++side)
        {
            if (!m_war.IsBeaten(side))
                aFacts.emplace("chest", fmt::format("{}\t{:.0f}\t{}\t{:.1f}", sides[side].cpKey, std::floor(treasury.Of(side).Chest), m_war.GearOf(side) + 1, treasury.Of(side).Work / 24.));
        }
        for (const Patrols::Patrol& patrol : m_patrols.All())
        {
            if (patrol.Gold > 0. && !patrol.IsRaid && patrol.Walk.IsOn())
                aFacts.emplace("wagon", fmt::format("{}\t{}\t{}\t{}\t{:.0f}\troad\t{:.1f}", patrol.Id, War::NameOf(patrol.To), War::NameOf(patrol.City), sides[patrol.Side].cpKey, patrol.Gold, m_patrols.TimeOf(patrol) / 60.));
        }
        for (const Patrols::Wagon& wagon : m_patrols.GetWagons())
        {
            if (wagon.IsLoot)
                continue;
            aFacts.emplace("wagon", fmt::format("{}\t{}\t{}\t{}\t{:.0f}\t{}\t0", wagon.Id, War::NameOf(wagon.From), War::NameOf(wagon.To), sides[wagon.Side].cpKey, wagon.Gold, wagon.IsRobbed ? "robbed" : "there"));
        }
    }
    if (m_war.GetRules().Posts.IsOn)
    {
        // How many wait where and how many more come in a minute. Everybody who lives there sees them, and one who built a barracks says so
        aFacts.emplace("barracks", "1");
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (const auto cHolder = m_war.HolderOf(place); cHolder && m_war.PerMinute(place) > 0.)
                aFacts.emplace("gathered", fmt::format("{}\t{}\t{:.0f}\t{:.0f}", War::NameOf(place), sides[*cHolder].cpKey, std::floor(m_war.ReadyAt(place)), m_war.PerMinute(place)));
        }
    }
    // Whose every place is and where it lies, and what a leader has decided that nobody marches for yet: hours of the game until
    // they set out, -1 while they wait for the others
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = m_war.HolderOf(place);
        const auto cMiddle = War::MiddleOf(place);
        if (cHolder && cMiddle)
            aFacts.emplace("held", fmt::format("{}\t{}\t{}\t{}\t{}", War::NameOf(place), sides[*cHolder].cpKey, cMiddle->X, cMiddle->Y, cMiddle->Z));
    }
    for (const War::Aimed& aim : m_war.GetAims())
        aFacts.emplace("aims", fmt::format("{}\t{}\t{}\t{}\t{:.2f}", sides[aim.Side].cpKey, War::NameOf(aim.Goal), aim.From < BattleRoad::kPlaces ? War::NameOf(aim.From) : "-", aim.Men, aim.Seconds < 0. ? -1. : aim.Seconds * cDays * 24.));
    if (m_war.GetRules().Rulers.IsOn)
    {
        // A ruler and his captains speak of what a scout saw, and how long ago that was. And whoever is out for gold is no secret to them
        aFacts.emplace("scouts", "1");
        for (uint8_t side = 0; side < sides.size(); ++side)
        {
            for (const auto& [place, report] : m_war.GetCamps()[side].Known)
                aFacts.emplace("report", fmt::format("{}\t{}\t{:.0f}\t{:.0f}", sides[side].cpKey, War::NameOf(place), report.Men, m_war.GetHours() - report.At));
        }
        for (const Patrols::Patrol& patrol : m_patrols.All())
        {
            if (patrol.IsRaid && patrol.Walk.IsOn())
                aFacts.emplace("raid", fmt::format("{}\t{}\t{}\t{}\t{}\t{:.0f}", patrol.Id, sides[patrol.Side].cpKey, War::NameOf(patrol.To), patrol.Walk.GetAlive(), patrol.IsBack ? "home" : "there", patrol.Gold));
        }
    }
    ReportCaptives(aFacts);
    for (const auto& [number, deal] : m_war.GetDeals())
    {
        static constexpr const char* s_steps[] = {"trains", "marches", "won", "lost", "off"};
        aFacts.emplace("dealt", fmt::format("{}\t{}\t{:.0f}\t{}\t{}\t{}\t{}\t{}", number, s_steps[static_cast<size_t>(deal.Is)], std::floor(m_war.ReadyOf(deal.Side)), deal.Soldiers, deal.ArmyId, deal.WasThere ? 1 : 0, deal.HasFought ? 1 : 0, deal.WhyNot));
    }
    for (const auto& [what, answers] : m_answers)
    {
        for (const auto& [number, answer] : answers)
            aFacts.emplace(what, std::to_string(number) + answer);
    }
    std::erase_if(m_facts, [&](const Fact& acFact) { return acFact.Until < Now(); });
    for (const Fact& fact : m_facts)
        aFacts.emplace(fact.What, fact.More);
}

std::optional<uint8_t> BattleService::SideOfSoldier(entt::entity aEntity) const noexcept
{
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    if (!pCharacter || pCharacter->SpawnTag.ModId != NotifySpawnEnemies::kBattleTag || pCharacter->BaseId.Id.ModId != IdOf(kPlugin, 0).ModId)
        return std::nullopt;
    const auto cWho = BattleSide::WhoIs(pCharacter->BaseId.Id.BaseId);
    return cWho ? std::optional<uint8_t>(cWho->Side) : std::nullopt;
}

void BattleService::Hurt(entt::entity aEntity) noexcept
{
    if (!bBattles || !m_isLoaded || !m_world.valid(aEntity))
        return;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aEntity);
    if (!pCharacter || pCharacter->IsDead())
        return;
    if (pCharacter->IsPlayer() || SideOfSoldier(aEntity) == static_cast<uint8_t>(BattleSide::Find("dragonborn")))
        m_hurt.insert(World::ToInteger(aEntity));
}

// One line each: name, world or cell, x, y, z, who did it (a soldier at war with him close by, 0 when there's none). Every player: his helper knows who is his
void BattleService::TellHarm(Facts& aFacts) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    const auto cHis = static_cast<uint8_t>(BattleSide::Find("dragonborn"));
    for (const uint32_t cId : std::exchange(m_hurt, {}))
    {
        const auto cEntity = static_cast<entt::entity>(cId);
        if (!m_world.valid(cEntity) || cNow - m_hurtTold[cId] < std::chrono::seconds(5))
            continue;
        const auto* pMovement = m_world.try_get<MovementComponent>(cEntity);
        const auto* pCell = m_world.try_get<CellIdComponent>(cEntity);
        if (!pMovement || !pCell)
            continue;
        std::string name;
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (const auto cCharacter = pPlayer->GetCharacter(); cCharacter && *cCharacter == cEntity)
                name.assign(pPlayer->GetUsername().c_str(), pPlayer->GetUsername().size());
        }
        if (name.empty())
        {
            if (!SideOfSoldier(cEntity))
                continue;
            name = fmt::format("a guard of yours #{}", cId);
        }
        std::replace(name.begin(), name.end(), '\t', ' ');
        const GameId cPlace = pCell->WorldSpaceId ? pCell->WorldSpaceId : pCell->Cell;
        std::string mod;
        if (!cPlace || !WorldFiles::ModIdToName(m_world, cPlace.ModId, mod))
            continue;
        uint32_t foe = 0;
        float closest = 1500.f * 1500.f;
        for (const Someone& one : m_everybody)
        {
            const auto cOther = static_cast<entt::entity>(one.Id);
            if (!one.IsSoldier || one.IsDead || one.Id == cId || one.World != pCell->WorldSpaceId || (!one.World && one.Cell != pCell->Cell) || !m_world.valid(cOther))
                continue;
            const float cX = static_cast<float>(one.At.X) - pMovement->Position.x, cY = static_cast<float>(one.At.Y) - pMovement->Position.y;
            if (cX * cX + cY * cY >= closest)
                continue;
            const auto cSide = SideOfSoldier(cOther);
            if (cSide && *cSide != cHis && m_war.GetRelation(cHis, *cSide) == War::Relation::kEnemy)
            {
                closest = cX * cX + cY * cY;
                foe = one.Id;
            }
        }
        m_hurtTold[cId] = cNow;
        aFacts.emplace("harm", fmt::format("{}\t{}|{:X}\t{:.0f}\t{:.0f}\t{:.0f}\t{}", name, mod, cPlace.BaseId, pMovement->Position.x, pMovement->Position.y, pMovement->Position.z, foe));
    }
}

// He has reached one of his soldiers: whoever simulates them gets their health back
void BattleService::Mend(const std::string& acName) noexcept
{
    const auto cAt = acName.rfind('#');
    if (cAt == std::string::npos)
        return;
    const auto cId = static_cast<uint32_t>(std::strtoul(acName.c_str() + cAt + 1, nullptr, 10));
    const auto cEntity = static_cast<entt::entity>(cId);
    if (!m_world.valid(cEntity) || SideOfSoldier(cEntity) != static_cast<uint8_t>(BattleSide::Find("dragonborn")))
        return;
    NotifyHealthChangeBroadcast notify{};
    notify.Id = cId;
    notify.DeltaHealth = 1000.f;
    GameServer::Get()->SendToPlayersInRange(notify, cEntity);
}

bool BattleService::Hear(const std::vector<std::string>& acLine) noexcept
{
    static const std::map<std::string, size_t> s_fields{{"alarm", 3}, {"rally", 4}, {"told", 3}, {"calm", 3}, {"send", 6}, {"join", 7}, {"relate", 5}, {"arm", 5}, {"rest", 3}, {"rulerdead", 3}, {"courier", 3}, {"deal", 7}, {"dealoff", 2}, {"taxes", 4}, {"gift", 4}, {"yields", 4}, {"frees", 4}, {"lets", 4}, {"hands", 7}, {"mayTake", 2}, {"name", 4}, {"envoyed", 3}, {"propose", 5}, {"standing", 5}, {"guards", 4}, {"barracks", 7}, {"fallen", 1}, {"mend", 2}};
    const auto cFields = acLine.empty() ? s_fields.end() : s_fields.find(acLine[0]);
    if (cFields == s_fields.end() || !bBattles || !m_isLoaded || ((acLine[0] == "arm" || acLine[0] == "gift") && (acLine.size() < 3 || BattleSide::Find(acLine[2]) >= BattleSide::All().size())))
        return false; // the Dragonborn arms people and gives them things too
    if (acLine.size() < cFields->second)
        return true;
    const std::string& what = acLine[0];
    if (what == "yields" || what == "frees" || what == "lets" || what == "hands" || what == "mayTake")
    {
        HearOfCaptives(acLine);
        return true;
    }
    if (what == "fallen")
    {
        m_war.Rout(static_cast<uint8_t>(BattleSide::Find("dragonborn")));
        SaveIn(5.);
        return true;
    }
    if (what == "mend")
    {
        Mend(acLine[1]);
        return true;
    }
    const auto cNumber = static_cast<uint32_t>(std::strtoul(acLine[1].c_str(), nullptr, 10));
    const auto cSides = static_cast<uint8_t>(BattleSide::All().size());
    const auto cSideOf = [&](size_t aField) { return static_cast<uint8_t>(BattleSide::Find(acLine[aField])); };
    const auto cAnswer = [&](const char* acpWhat, const std::string& acText) {
        auto& answers = m_answers[acpWhat];
        answers[cNumber] = acText;
        while (answers.size() > kAnswers)
            answers.erase(answers.begin());
    };
    const auto cIsAnswered = [&](const char* acpWhat) { return m_answers[acpWhat].count(cNumber) != 0; };
    SaveIn(5.);
    if (what == "barracks")
    {
        const auto cAt = [&](size_t aField) { return static_cast<int32_t>(std::clamp(std::strtod(acLine[aField].c_str(), nullptr), -400000., 400000.)); };
        if (cSideOf(2) < cSides && acLine.size() > 5)
            m_war.Build(cNumber, {{cAt(3), cAt(4), cAt(5)}, static_cast<int16_t>(cAt(6) % 360)});
        return true;
    }
    if (what == "name" || what == "propose" || what == "standing" || what == "guards")
    {
        // Whoever speaks for a side. The same line comes until its number is answered, and counts once
        const uint8_t cSide = cSideOf(what == "standing" ? 3 : 2);
        if (cSide >= cSides || !BattleSide::All()[cSide].Decides || (what != "propose" && m_lastLine[what] == cNumber))
            return true;
        m_lastLine[what] = cNumber;
        if (what == "name")
            m_war.SetName(cSide, acLine[3], acLine.size() > 4 ? acLine[4] : std::string());
        else if (what == "guards")
            m_war.SetOwn(cSide, static_cast<uint32_t>(std::strtoul(acLine[3].c_str(), nullptr, 10)));
        else if (what == "standing")
            m_war.SetStanding(cSide, Lower(acLine[2].substr(acLine[2].starts_with('@'))), static_cast<int8_t>(std::clamp(std::strtol(acLine[4].c_str(), nullptr, 10), -100l, 100l)));
        else if (acLine[4] == "ally" || acLine[4] == "peace" || acLine[4] == "enemy")
            m_war.Propose(cNumber, cSide, cSideOf(3), acLine[4] == "ally" ? War::Relation::kAlly : acLine[4] == "enemy" ? War::Relation::kEnemy : War::Relation::kNeutral);
        return true;
    }
    if (what == "envoyed")
    {
        m_war.AnswerEnvoy(cNumber, acLine[2] == "yes");
        return true;
    }
    if (what == "relate" || what == "arm" || what == "rest")
    {
        const char* const cpAnswer = what == "relate" ? "related" : "armed";
        if (cIsAnswered(cpAnswer))
            return true;
        cAnswer(cpAnswer, {});
        const uint8_t cSide = cSideOf(2), cOther = what == "relate" ? cSideOf(3) : cSides;
        if (what == "arm")
            m_war.Wake(cSide);
        else if (what == "rest")
            m_war.Rest(cSide);
        else if (acLine[4] == "truce")
            m_war.MakeTruce(cSide, cOther);
        else
            m_war.ChangeFeelings(cSide, cOther, std::clamp(std::strtod(acLine[4].c_str(), nullptr), -40., 40.));
        return true;
    }
    if (what == "courier")
    {
        if (cIsAnswered("carried") || m_patrols.GetMessages().count(cNumber))
            return true;
        // The one they talked to goes himself
        const auto cEntity = static_cast<entt::entity>(acLine[2].starts_with("temp") ? static_cast<uint32_t>(std::strtoul(acLine[2].c_str() + 4, nullptr, 16)) : ~0u);
        auto* pCharacter = m_world.valid(cEntity) ? m_world.try_get<CharacterComponent>(cEntity) : nullptr;
        const bool cIsOne = pCharacter && !pCharacter->IsDead() && pCharacter->SpawnTag.ModId == NotifySpawnEnemies::kBattleTag && IsPatrol(pCharacter->SpawnTag);
        if (const Patrols::Patrol* pCourier = cIsOne ? m_patrols.Send(ArmyIdOf(pCharacter->SpawnTag), GroupOf(pCharacter->SpawnTag), cNumber) : nullptr)
            pCharacter->SpawnTag = TagOf(pCourier->Id, 0, true);
        else
            cAnswer("carried", "\tno");
        return true;
    }
    if (what == "deal")
    {
        const uint8_t cSide = cSideOf(2), cFor = cSideOf(3);
        const size_t cCity = BattleGround::Find(acLine[5]);
        if (cSide < cSides && cFor < cSides && cCity < BattleGround::All().size())
            m_war.Agree(cNumber, cSide, cFor, acLine[4] == "attack" ? War::Purpose::kAttack : War::Purpose::kHelp, cCity, static_cast<uint32_t>(std::strtoul(acLine[6].c_str(), nullptr, 10)), acLine.size() > 7 ? Lower(acLine[7].substr(acLine[7].starts_with('@'))) : std::string());
        return true;
    }
    if (what == "taxes")
    {
        // How many of the grown-ups who are alive there pay nothing
        const size_t cCity = BattleGround::Find(acLine[1]);
        const double cAlive = std::strtod(acLine[2].c_str(), nullptr);
        if (cCity < BattleGround::All().size() && cAlive >= 1.)
            m_war.GetTreasury().At(cCity).Refuse = std::clamp(std::strtod(acLine[3].c_str(), nullptr) / cAlive, 0., 1.);
        return true;
    }
    if (what == "gift")
    {
        if (cIsAnswered("gifted"))
            return true;
        cAnswer("gifted", {});
        const uint8_t cSide = cSideOf(2);
        const double cGold = std::strtod(acLine[3].c_str(), nullptr);
        if (cSide >= cSides || !(cGold > 0.) || cGold > 1e6)
            return true;
        m_war.GetTreasury().Of(cSide).Chest += cGold;
        spdlog::info("War: {} got {:.0f} gold from {}", BattleSide::All()[cSide].cpName, cGold, acLine.size() > 4 ? acLine[4] : std::string("somebody"));
        return true;
    }
    if (what == "dealoff")
    {
        m_war.CallOff(cNumber);
        return true;
    }
    if (what == "send")
    {
        m_war.Ask(War::FindPlace(acLine[2]), War::FindPlace(acLine[3]), acLine[4] == "attack" ? War::Purpose::kAttack : War::Purpose::kHelp, std::strtod(acLine[5].c_str(), nullptr) / 100., acLine.size() > 7 ? Lower(acLine[7].substr(acLine[7].starts_with('@'))) : std::string(), cNumber);
        return true;
    }
    if (what == "rulerdead")
    {
        // It's said until the next one is there
        if (const size_t cCity = BattleGround::Find(acLine[2]); cCity < BattleGround::All().size() && m_war.At(cCity).Ruler == cNumber)
            m_war.OnRulerDead(cCity);
        return true;
    }

    // The others are about an army
    War::Army* pArmy = m_war.Find(what == "join" ? static_cast<uint32_t>(std::strtoul(acLine[2].c_str(), nullptr, 10)) : cNumber);
    if (what == "told")
    {
        if (pArmy)
            pArmy->Told.insert(Lower(acLine[2].substr(acLine[2].starts_with('@'))));
        return true;
    }
    if (!pArmy || pArmy->To >= BattleGround::All().size() || pArmy->Is > War::State::kSiege)
    {
        if (what == "join")
            cAnswer("joined", "\tno\tthe battle is over");
        return true;
    }
    War::City& city = m_war.At(pArmy->To);
    const BattleGround& ground = BattleGround::All()[pArmy->To];
    const auto cTakesPart = [&](const std::string& acKey, const std::string& acRole, const std::string& acWeapon) {
        const auto cForm = acKey.starts_with("temp") ? std::nullopt : FormOf(acKey);
        city.People[cForm ? KeyOf(*cForm) : acKey] = {acRole, acWeapon.empty() ? "-" : acWeapon};
        const auto it = m_clashes.find(static_cast<uint8_t>(pArmy->To));
        if (it == m_clashes.end() || !it->second.Fight.IsOn())
            return;
        for (size_t i = 0; cForm && acRole == "fight" && i < ground.People.size(); ++i)
        {
            if (IdOf(kSkyrim, ground.People[i].Id) == *cForm)
                it->second.Fight.Arm(i);
        }
        if (acKey.starts_with("temp"))
            it->second.Fight.Join(Battle::Side::kDefender, 1);
    };
    if (what == "alarm")
        m_war.Warn(pArmy->To);
    else if (what == "rally" && (acLine[3] == "fight" || acLine[3] == "hide" || acLine[3] == "flee"))
        cTakesPart(acLine[2], acLine[3], acLine.size() > 4 ? acLine[4] : std::string());
    else if (what == "join" && !cIsAnswered("joined"))
    {
        const auto cRecruits = static_cast<size_t>(std::count_if(city.People.begin(), city.People.end(), [](const auto& acEntry) { return acEntry.second.Role == "recruit"; }));
        if (cRecruits >= kRecruits)
            cAnswer("joined", "\tno\tthere are enough of them");
        else
        {
            cTakesPart(acLine[3], "recruit", acLine[5]);
            const auto& post = ground.Posts[cRecruits % ground.Posts.size()];
            cAnswer("joined", acLine[3].starts_with("temp") ? std::string("\tok") : fmt::format("\tok\t{}\t{}\t{}", post.X, post.Y, post.Z));
        }
    }
    return true;
}

// ---- What is kept ----------------------------------------------------------------------------------------------------------

void BattleService::Table(Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept
{
    if (!m_isLoaded)
        return; // the war isn't there yet
    m_table.Hear(m_war, apPlayer, acAccount, acLine);
    SaveIn(5.);
}

void BattleService::Load() noexcept
{
    if (!m_world.GetWorldStoreService().IsEnabled())
        return;
    m_isLoaded = true;
    m_table.Load(m_world.GetWorldStoreService().WorldDir() / "wartable.txt");
    std::string text;
    if (!WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / "battles.txt", text))
        return;
    m_war.Read(text);
    m_patrols.Read(text);
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        std::istringstream fields(line);
        std::string word, city, open;
        fields >> word >> city >> open;
        if (word == "held") // until update 34, it was about Whiterun then
            m_areOpen[0] = open == "open";
        else if (const size_t cCity = BattleGround::Find(city); word == "open" && cCity < BattleGround::All().size())
            m_areOpen[static_cast<uint8_t>(cCity)] = true;
    }
    for (uint8_t i = 0; i < BattleGround::All().size(); ++i)
    {
        if (m_war.IsTaken(i))
            spdlog::info("Battle: {} is held by {}", BattleGround::All()[i].cpName, BattleSide::All()[m_war.At(i).Owner].cpName);
    }
}

void BattleService::Save() noexcept
{
    if (!m_isLoaded || !m_world.GetWorldStoreService().IsEnabled())
        return;
    std::string text = "# The war for the cities, see docs/CityBattles.md\n" + m_war.Write() + m_patrols.Write() + "# open: a mod of the players has put that city on everybody's map\n";
    for (const auto& [city, isOpen] : m_areOpen)
    {
        if (isOpen)
            text += fmt::format("open {}\n", BattleGround::All()[city].cpName);
    }
    if (!WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "battles.txt", text)) // blocked by a program that reads it
        SaveIn(5.);
}

// ---- The server window -----------------------------------------------------------------------------------------------------

void BattleService::Command(const std::string& acLine) noexcept
{
    const auto out = spdlog::get("ConOut");
    const auto& sides = BattleSide::All();
    std::istringstream line(acLine);
    std::string wish;
    line >> wish;
    // Sides, places and numbers behind it, in any order
    std::vector<uint8_t> who;
    std::vector<size_t> where;
    std::vector<double> numbers;
    std::vector<std::string> words;
    for (std::string word; line >> word;)
    {
        char* pEnd = nullptr;
        const double cNumber = std::strtod(word.c_str(), &pEnd);
        const std::string cLower = Lower(word);
        words.push_back(cLower);
        if (pEnd && !*pEnd && std::isfinite(cNumber))
            numbers.push_back(cNumber);
        else if (const size_t cPlace = War::FindPlace(cLower); cPlace < BattleRoad::kPlaces && !(wish == "relate" && cLower == "whiterun"))
        {
            where.push_back(cPlace);
            if (cLower == "whiterun" && who.empty() && (wish == "wake" || wish == "rest" || wish == "train"))
                who.push_back(static_cast<uint8_t>(BattleSide::Find(cLower)));
        }
        else if (const size_t cSide = BattleSide::Find(cLower); cSide < sides.size())
            who.push_back(static_cast<uint8_t>(cSide));
    }
    const auto cHas = [&](const char* acpWord) { return std::find(words.begin(), words.end(), acpWord) != words.end(); };
    if (!m_isLoaded)
        out->info("There is no war on this server (Battles:bBattles, and TogetherBattles.esp in the load order)");
    else if (wish == "march")
    {
        // To a city from where that side lives, or from the second place that is named
        const uint8_t cSide = who.empty() ? 0 : who[0];
        const size_t cTo = where.empty() ? 0 : where[0];
        size_t from = where.size() > 1 ? where[1] : static_cast<size_t>(BattleRoad::kPlaces);
        double shortest = 1e30;
        for (size_t place = 0; where.size() < 2 && place < BattleRoad::kPlaces; ++place)
        {
            const bool cIsTheirs = place < BattleGround::All().size() ? m_war.At(place).Owner == cSide : sides[cSide].Camp == place;
            const BattleRoad* pRoad = cIsTheirs && place != cTo ? BattleRoad::Of(place, cTo) : nullptr;
            if (pRoad && pRoad->GetLength() < shortest)
            {
                shortest = pRoad->GetLength();
                from = place;
            }
        }
        const BattleRoad* pRoad = from < BattleRoad::kPlaces && cTo < BattleGround::All().size() ? BattleRoad::Of(from, cTo) : nullptr;
        const War::Purpose cWhy = cHas("help") ? War::Purpose::kHelp : War::Purpose::kAttack;
        const uint32_t cSoldiers = numbers.size() > 1 ? static_cast<uint32_t>(std::clamp(numbers[1], 1., 1000.)) : m_war.MusterOf(cSide);
        const bool cIsFriend = cWhy == War::Purpose::kHelp || cHas("friends") || BattleGround::All()[std::min(cTo, BattleGround::All().size() - 1)].Side == cSide;
        const War::Army* pArmy = pRoad ? m_war.Send(cSide, cWhy, from, cTo, cSoldiers, cIsFriend, numbers.empty() ? 0. : std::clamp(numbers[0], 0., 100.) / 100. * pRoad->GetLength()) : nullptr;
        out->info(pArmy ? fmt::format("{} {} leave {} for {}, {:.0f} minutes on foot", cSoldiers, sides[cSide].cpMen, War::NameOf(from), War::NameOf(cTo), m_war.TimeOf(*pArmy) / 60.) : std::string("There's no road for them"));
    }
    else if (wish == "tp" && !where.empty() && where[0] < CaptiveGround::All().size())
    {
        // /battle tp <city> <player>: the player is taken to where that city's captives are by day, "jail" for their beds
        const auto& ground = CaptiveGround::All()[where[0]];
        const float cHour = m_world.GetCalendarService().GetHour(); // they work from 8 to 18
        const bool cInJail = cHas("jail") || ground.Work.empty() || cHour < 8.f || cHour >= 18.f;
        const auto& spots = cInJail ? ground.Beds : ground.Work;
        uint32_t moved = 0;
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (spots.empty() || !cHas(Lower(std::string(pPlayer->GetUsername().c_str())).c_str()))
                continue;
            const auto& spot = spots[cInJail || spots.size() < 2 ? 0 : 1];
            TeleportCommandResponse response{};
            if (spot.CellId)
                response.CellId = IdOf(kSkyrim, spot.CellId);
            else
                response.WorldSpaceId = IdOf(kSkyrim, kTamriel);
            response.Position.x = static_cast<float>(spot.At.X);
            response.Position.y = static_cast<float>(spot.At.Y);
            response.Position.z = static_cast<float>(spot.At.Z);
            pPlayer->Send(response);
            ++moved;
        }
        out->info("{} taken to {}", moved, War::NameOf(where[0]));
    }
    else if (wish == "train" && !who.empty())
    {
        m_war.SetFighters(who[0], numbers.empty() ? m_war.MusterOf(who[0]) : numbers[0]);
        out->info("{}: {:.0f} fighters", sides[who[0]].cpName, m_war.ReadyOf(who[0]));
    }
    else if (wish == "give" && !where.empty() && where[0] < BattleGround::All().size())
    {
        m_war.SetOwner(where[0], who.empty() ? (cHas("whiterun") && where.size() > 1 ? static_cast<uint8_t>(BattleSide::Find("whiterun")) : BattleGround::All()[where[0]].Side) : who[0]);
        out->info("{} belongs to {}", War::NameOf(where[0]), sides[m_war.At(where[0]).Owner].cpName);
    }
    else if ((wish == "wake" || wish == "rest") && !who.empty())
    {
        wish == "wake" ? m_war.Wake(who[0]) : m_war.Rest(who[0]);
        out->info("{} {}", sides[who[0]].cpName, m_war.GetCamps()[who[0]].IsAwake ? "trains fighters" : "keeps out of it");
    }
    else if (wish == "relate" && who.size() >= 2)
    {
        if (cHas("truce"))
            m_war.MakeTruce(who[0], who[1]);
        else if (cHas("ally") || cHas("enemy") || cHas("neutral"))
            m_war.SetRelation(who[0], who[1], cHas("ally") ? War::Relation::kAlly : cHas("enemy") ? War::Relation::kEnemy : War::Relation::kNeutral);
        out->info("{} and {}: {}{}", sides[who[0]].cpName, sides[who[1]].cpName, War::NameOf(m_war.GetRelation(who[0], who[1])), m_war.HasTruce(who[0], who[1]) ? ", with a truce" : "");
    }
    else if (wish == "propose" && who.size() >= 2 && (cHas("ally") || cHas("enemy") || cHas("peace")))
    {
        static uint32_t s_number = 2000000;
        const War::Reply& reply = m_war.Propose(++s_number, who[0], who[1], cHas("ally") ? War::Relation::kAlly : cHas("enemy") ? War::Relation::kEnemy : War::Relation::kNeutral);
        out->info("{}: {}", reply.IsYes ? "Yes" : "No", reply.Why);
    }
    else if (wish == "envoys")
    {
        // With yes or no and a number it's the answer
        if (!numbers.empty() && (cHas("yes") || cHas("no")))
            m_war.AnswerEnvoy(static_cast<uint32_t>(std::max(numbers[0], 0.)), cHas("yes"));
        for (const auto& [number, envoy] : m_war.GetEnvoys())
            out->info("{}: {} ask {} for {}{}", number, sides[envoy.From].cpName, m_war.CalledOf(envoy.To).Name, envoy.Wants == War::Relation::kAlly ? "an alliance" : "peace", envoy.Against ? fmt::format(" against {}", sides[*envoy.Against].cpName) : "");
        out->info("{} envoys wait for an answer", m_war.GetEnvoys().size());
    }
    else if (wish == "deal" && !who.empty() && !where.empty() && where[0] < BattleGround::All().size())
    {
        // Whoever is named second gets the city
        static uint32_t s_number = 1000000;
        const War::Deal& deal = m_war.Agree(++s_number, who[0], who.size() > 1 ? who[1] : who[0], cHas("defend") ? War::Purpose::kHelp : War::Purpose::kAttack, where[0], numbers.empty() ? 50u : static_cast<uint32_t>(std::clamp(numbers[0], 1., 1000.)), {});
        out->info("Deal {}: {} {}", s_number, sides[who[0]].cpName, deal.WhyNot.empty() ? "agree" : deal.WhyNot);
    }
    else if (wish == "means" && !who.empty())
    {
        // Training speed, more or fewer in an army, percent in the better armor
        const War::Camp& camp = m_war.GetCamps()[who[0]];
        m_war.SetMeans(who[0], numbers.size() > 0 ? numbers[0] : camp.Speed, numbers.size() > 1 ? static_cast<int32_t>(std::clamp(numbers[1], -1000., 1000.)) : camp.Extra, numbers.size() > 2 ? numbers[2] / 100. : camp.Better);
        out->info("{} train {} times as fast, {} to an army, {:.0f} % in the better armor", sides[who[0]].cpName, camp.Speed, m_war.MusterOf(who[0]), camp.Better * 100.);
    }
    else if (wish == "money")
    {
        // Of a side, or give it that much
        if (!who.empty() && !numbers.empty())
            m_war.GetTreasury().Of(who[0]).Chest = std::clamp(numbers[0], 0., 1e7);
        if (!who.empty() && numbers.size() > 1)
            m_war.GetTreasury().Of(who[0]).Gear = static_cast<uint8_t>(std::clamp(numbers[1], 1., static_cast<double>(m_war.GetRules().Money.Steps.size())) - 1.);
        for (uint8_t side = 0; side < sides.size(); ++side)
        {
            const Treasury::Purse& purse = m_war.GetTreasury().Of(side);
            const size_t cSeat = m_war.SeatOf(side);
            if (who.empty() || side == who[0])
                out->info("{}: {:.0f} gold in {}, {:.0f} a day from taxes, {:.1f} fighters an hour, gear step {}, {:.0f} laid aside{}", sides[side].cpName, purse.Chest, cSeat < BattleRoad::kPlaces ? War::NameOf(cSeat) : "no place", 24. * m_war.TaxesOf(side), m_war.RateOf(side), m_war.GearOf(side) + 1, purse.Forge, purse.Work > 0. ? fmt::format(", the next step in {:.0f} hours", purse.Work) : std::string());
        }
    }
    else if (wish == "patrols")
    {
        for (const Patrols::Patrol& patrol : m_patrols.All())
        {
            const auto cPlace = patrol.Walk.IsOn() ? patrol.Walk.GetRoad().At(patrol.Walk.GetWay()) : BattleRoad::Place{};
            out->info("{} of {} from {}, {} {}, at {:.0f} {:.0f}, {} with a body{}{}", patrol.Walk.GetAlive(), sides[patrol.Side].cpName, War::NameOf(patrol.City), patrol.IsBack ? "back from" : "towards", War::NameOf(patrol.To), cPlace.X, cPlace.Y, patrol.Walk.CountBodies(), patrol.Waits > 0. ? ", resting" : "", patrol.Message ? ", with a message" : patrol.Army ? ", to warn somebody" : patrol.IsScout ? ", a scout" : patrol.IsRaid ? ", out for gold" : patrol.Gold > 0. ? ", with taxes" : !patrol.Captives.empty() ? ", with captives" : "");
        }
    }
    else if (wish == "captives")
    {
        // All of them, or lock some up: soldiers of a side, or somebody by their key
        const uint8_t cSide = who.empty() ? 0 : who[0];
        const auto cKey = std::find_if(words.begin(), words.end(), [](const std::string& acWord) { return acWord.find(".es") != std::string::npos; });
        const size_t cCity = where.empty() ? BattleGround::All().size() : where[0];
        for (uint32_t i = 0; cCity < BattleGround::All().size() && i < (cKey != words.end() || numbers.empty() ? 1u : static_cast<uint32_t>(std::clamp(numbers[0], 1., 20.))); ++i)
        {
            Captives::Captive captive;
            captive.Key = cKey != words.end() ? *cKey : m_war.GetCaptives().NewKey();
            captive.Is = cKey != words.end() ? Captives::Kind::kPerson : Captives::Kind::kSoldier;
            captive.Side = cSide;
            captive.Holder = m_war.At(cCity).Owner;
            captive.Home = m_war.HomeOf(cSide);
            const size_t cHeld = m_war.LockUp(std::move(captive), cCity);
            out->info(cHeld < BattleRoad::kPlaces ? fmt::format("One more in {}", War::NameOf(cHeld)) : std::string("Nobody has room for them"));
        }
        for (const Captives::Captive& captive : m_war.GetCaptives().All())
        {
            const Someone* pBody = BodyOf(captive);
            out->info("{} of {}, held by {} in {} for {:.0f} hours{}{}", captive.Key, sides[captive.Side].cpKey, sides[captive.Holder].cpKey, War::NameOf(captive.City), captive.Since, captive.How == Captives::State::kFollows ? ", with " + captive.Player : captive.How == Captives::State::kWalks ? std::string(", on the way home") : captive.How == Captives::State::kLed ? std::string(", on the road there") : std::string(),
                      pBody ? fmt::format(", temp{:x} at {:.0f} {:.0f} {:.0f}", pBody->Id, pBody->At.X, pBody->At.Y, pBody->At.Z) : std::string());
        }
    }
    else if (wish == "lead" && where.size() >= 2 && where[0] < BattleGround::All().size())
    {
        // Those of the first place to the second one now, so many percent of the way are behind them
        const size_t cCount = m_war.LeadAway(where[0], where[1]);
        const BattleRoad* pRoad = BattleRoad::Of(where[0], where[1]);
        if (cCount && !numbers.empty())
        {
            for (War::Column& column : m_war.TakeColumns())
                m_patrols.LeadOff(column.Side, column.From, column.To, std::move(column.Keys), 4, pRoad->GetLength() * std::clamp(numbers[0], 0., 95.) / 100.);
        }
        out->info("{} captives are on the road from {} to {}", cCount, War::NameOf(where[0]), War::NameOf(where[1]));
    }
    else if (wish == "hear")
    {
        // As if the helper had said it, with spaces in between: /battle hear frees 1 captive3 @max
        std::istringstream said(acLine);
        std::vector<std::string> fields;
        for (std::string field; said >> field;)
            fields.push_back(field);
        fields.erase(fields.begin());
        out->info(Hear(fields) ? "Heard" : "Nobody knows what that means");
    }
    else if (wish == "flags")
    {
        if (cHas("row"))
            m_showsFlags = !m_showsFlags;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (!m_war.HolderOf(place) || (!where.empty() && place != where[0]))
                continue;
            std::string text;
            for (const Flagpole& pole : m_war.FlagsAt(place))
                text += fmt::format(" {}{}", pole.Side < sides.size() ? sides[pole.Side].cpKey : "none", pole.Raises < sides.size() ? fmt::format("({} {:.0f}%)", sides[pole.Raises].cpKey, pole.Up * 100.) : std::string());
            out->info("{}:{}", War::NameOf(place), text);
        }
        out->info("/battle flags [city or village] [row]");
    }
    else if (wish == "barracks")
    {
        // All of them, or so many soldiers wait at that city now
        const auto posts = BattleMuster::All();
        for (size_t i = 0; i < posts.size(); ++i)
        {
            const auto cHolder = m_war.HolderOf(posts[i].Hold);
            const bool cIsMeant = !where.empty() && posts[i].Hold == where[0] && posts[i].Is != BattleMuster::Kind::kVillage;
            if (cIsMeant && !numbers.empty())
                m_war.SetWaiting(i, numbers[0]);
            if (cHolder && (where.empty() || posts[i].Hold == where[0]))
                out->info("{}: {:.0f} {} wait there, {} barracks", posts[i].cpName, std::floor(m_war.ReadyIn(i)), sides[*cHolder].cpMen, m_war.BarracksOf(i));
        }
        for (const Musters::Crowd& crowd : m_musters.All())
            out->info("Seen at {}: {} of {}, {} with a body{}", posts[crowd.Post].cpName, crowd.Walk.GetAlive(), sides[crowd.Side].cpMen, crowd.Walk.CountBodies(), crowd.Goal ? fmt::format(", off to {}", War::NameOf(*crowd.Goal)) : std::string());
        out->info("/battle barracks [city] [how many wait there now]");
    }
    else if (wish == "stop")
    {
        for (auto& [city, clash] : m_clashes)
        {
            clash.Fight.Stop();
            clash.Ended = Now();
        }
        m_war.CallOff();
        out->info("All armies have gone home");
    }
    else
    {
        for (const War::Army& army : m_war.GetArmies())
            out->info("Army {}: {} {} from {} to {}, {}, {}, {:.0f} minutes left, {} with a body, {} players close to them{}", army.Id, army.Left.value_or(army.Walk.GetAlive()), sides[army.Side].cpMen, War::NameOf(army.From), War::NameOf(army.To), NameOf(army.Why), NameOf(army.Is), m_war.TimeOf(army) / 60., army.Walk.CountBodies(), army.Near.size(), army.IsFriend ? ", friends" : "");
        for (const auto& [city, clash] : m_clashes)
        {
            const Battle& fight = clash.Fight;
            out->info("Battle for {}: state {}, share {:.2f}, top {:.0f} %, attackers left {} (standing {}), defenders left {} (standing {}), people at home {}, running {}, safe {}, dead {}, fighting {}, not in it {}", BattleGround::All()[city].cpName, static_cast<int>(fight.GetState()), fight.GetShare(), fight.GetHold() * 100., fight.GetLeft(Battle::Side::kAttacker),
                      fight.GetStanding(Battle::Side::kAttacker), fight.GetLeft(Battle::Side::kDefender), fight.GetStanding(Battle::Side::kDefender), fight.Count(Battle::Fate::kHome), fight.Count(Battle::Fate::kRunning), fight.Count(Battle::Fate::kSaved), fight.Count(Battle::Fate::kDead), fight.Count(Battle::Fate::kFights), fight.Count(Battle::Fate::kAway));
        }
        std::string cities, fighters;
        for (size_t i = 0; i < BattleGround::All().size(); ++i)
            cities += fmt::format("{}{} {} ({})", i ? ", " : "", BattleGround::All()[i].cpName, sides[m_war.At(i).Owner].cpKey, m_war.GuardsOf(i));
        for (uint8_t i = 0; i < sides.size(); ++i)
            fighters += fmt::format("{}{} {:.0f} of {}{}", i ? ", " : "", sides[i].cpKey, std::floor(m_war.ReadyOf(i)), m_war.MusterOf(i), m_war.IsBeaten(i) ? " beaten" : m_war.GetCamps()[i].IsAwake ? "" : " asleep");
        out->info("Cities: {}", cities);
        out->info("Fighters: {}", fighters);
        out->info("/battle march <side> <city> [from] [percent of the way] [soldiers] [help or friends], /battle train <side> [fighters], /battle give <city> [side], /battle wake or rest <side>, /battle relate <side> <side> <ally, neutral, enemy or truce>, /battle deal <side> [for that side] <city> [soldiers] [defend], /battle means <side> [speed] [more soldiers] [percent better armor], /battle money [side] [gold] [gear step], /battle patrols, /battle barracks [city] [how many wait there], /battle flags [place] [row], /battle captives [side] [city] [how many, or a key], /battle lead <city> <city> [percent of the way], /battle hear <a line of the helper>, /battle stop");
    }
}
