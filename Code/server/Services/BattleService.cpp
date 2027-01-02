#include <Services/BattleService.h>
#include <Structs/SoldierNames.h>
#include <Services/SquadService.h>
#include <Messages/NotifyNpcTalk.h>
#include <numeric>
#include <Messages/NotifyHealthChangeBroadcast.h>

void InstallCrashNote(); // Code/server/CrashNote.cpp
#include <Services/WorldMemoryService.h>
#include <Services/WorldStoreService.h>
#include <Messages/RequestQuestRewards.h>
#include <Services/CalendarService.h>
#if __has_include(<Services/ExecutionService.h>)
#include <Services/ExecutionService.h>
#define TP_HAS_BLOCKS
#endif
#include <Services/ExecutionService.h>
#include "WarMix.h"
#include "Lookouts.h"
#include "WarHelp.h"
#include "LeaderPens.h"
#include "Chains.h"
#if __has_include(<Services/RuinService.h>)
#include <Services/RuinService.h>
#endif

#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/CharacterRemoveEvent.h>
#include <Events/OwnershipTransferEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyShadows.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/RequestGate.h>
#include <Messages/RequestSight.h>
#include <Messages/RequestBattle.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Services/RealPeople.h>
#include <Services/ShackleService.h>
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
Console::Setting bFoughtOut{"Battles:bFoughtOut", "Battles that nobody sees are fought flag by flag, and armies do as they see fit on the road. Off: luck decides them", true};
Console::Setting uArmy{"Battles:uArmy", "With so many of them they set out to attack somebody", 50u};
Console::Setting uArmyPerCity{"Battles:uArmyPerCity", "And with so many more for every city they have won", 10u};
Console::Setting bBarracks{"Battles:bBarracks", "Soldiers come out of the houses of every city, village and camp one after the other, wait outside of it and march from there. Off: every side trains its fighters wherever it is, and all of them go together", true};
Console::Setting fBarracksEvery{"Battles:fBarracksEvery", "Seconds of play for one soldier from each barracks", 20.f};
Console::StringSetting sBarracks{"Battles:sBarracks", "How many barracks there are in a walled city, in Falkreath, Morthal, Dawnstar and Winterhold, and at home of whoever comes from outside of Skyrim or out of the Reach. A village and every other camp has one", "3 1 3"};
Console::Setting uBarracksMost{"Battles:uBarracksMost", "So many wait at one place at most, and leave it at once", 250u};
Console::Setting uBarracksFewest{"Battles:uBarracksFewest", "And with fewer nobody marches", 50u};
Console::Setting uAttacksAtOnce{"Battles:uAttacksAtOnce", "How many places one side can attack at the same time. It is their gold and their men that set the limit, not this", 1000u};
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
Console::Setting bCaptiveMarket{"Battles:bCaptiveMarket", "Commanders send captives to jail or into slavery, and the leaders buy and sell them on the War Table. Slaves earn more and die of it one day", true};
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
Console::Setting bFogOfWar{"Battles:bFogOfWar", "What enemies and neutral sides do is only known through spies, thieves, outposts and what your own men and allies see. Off: the maps show everything", true};
Console::Setting bBarracksBySize{"Battles:bBarracksBySize", "A place keeps only as many soldiers as fit its size", true};
Console::Setting bLeadersTravel{"Battles:bLeadersTravel", "Leaders ride along with an army now and then, and move to another city of theirs", true};
Console::Setting bRaiseDead{"Battles:bRaiseDead", "Some mages get the dead of a battle up again or call creatures", true};
Console::Setting uPlayerCosts{"Battles:uPlayerRansom", "Gold that a leader pays for a player of theirs who is held by an enemy", 1000u};
Console::Setting bWarCouncil{"Battles:bWarCouncil", "Rulers send scouts and wait for a good chance before they attack, send a few men for the gold of an enemy's farms, and a part of a beaten army comes home", false};
Console::Setting bEnemyColors{"Battles:bEnemyColors", "Guards and soldiers mind a player who wears the uniform of a side theirs is at war with, and go for them when they keep it on", true};
Console::Setting bFoesTalk{"Battles:bFoesTalk", "Soldiers of an enemy side leave a player be whose weapon is away and who has fewer than four with him, unless their place is under siege or expects an attack, or they are at war and on that side's land. Off: they always go for him", true};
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
constexpr double kLurksBack = 250.;                         // the commander of those in a cave, so far before its mouth
constexpr float kLurksAside = 200.f;                        // and beside the path
constexpr float kPersonSees = 4000.f;
constexpr double kFromTheWalls = 120.;                   // seconds before they're there somebody sees them from the city
constexpr double kLastBit = 8000.;                       // of the road tells from which side they come
constexpr float kOutskirts = 3000.f;                     // further out than the battle itself
constexpr float kNobodyLooks = 3500.f;
constexpr float kDiesInCity = 0.3f, kDiesInVillage = 0.15f, kDiesInRaid = 0.08f; // each of the people, when nobody was there to save them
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

// Where a commander's bird is right now
Battle::Spot BirdAt(const War::Missive& acReport) noexcept
{
    const double cPart = acReport.All > 0. ? std::clamp(1. - acReport.Seconds / acReport.All, 0., 1.) : 1.;
    return {static_cast<float>(acReport.X + (acReport.ToX - acReport.X) * cPart), static_cast<float>(acReport.Y + (acReport.ToY - acReport.Y) * cPart), static_cast<float>(acReport.Z)};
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
constexpr uint32_t kConjuredBit = 1u << 10; // of somebody at a city who got up again or was called

bool IsConjured(const GameId& acTag) noexcept
{
    return acTag.ModId == NotifySpawnEnemies::kBattleTag && acTag.BaseId < kFirstMarcher && (acTag.BaseId & kConjuredBit);
}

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

std::string PluginOf(const BattleGround::Person& acPerson) noexcept // as the world remembers it
{
    std::string plugin = acPerson.cpMod ? acPerson.cpMod : "skyrim.esm";
    std::transform(plugin.begin(), plugin.end(), plugin.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
    return plugin;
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
    m_gateConnection = aDispatcher.sink<PacketEvent<RequestGate>>().connect<&BattleService::OnGate>(this);
    m_sightConnection = aDispatcher.sink<PacketEvent<RequestSight>>().connect<&BattleService::OnSight>(this);
    m_deathConnection = aDispatcher.sink<PacketEvent<RequestDeathStateChange>>().connect<&BattleService::OnDeath>(this);
    m_powerConnection = aDispatcher.sink<PacketEvent<RequestSquad>>().connect<&BattleService::OnPower>(this);
    m_table.SetSightText([this](const std::string& acAccount, size_t aRoom) { return SightFor(acAccount, aRoom); });
    m_table.SetPlatoonCounts([this](const std::string& acAccount) { return std::make_pair(PlatoonHaveOf(acAccount), PlatoonComingOf(acAccount)); });
    m_table.SetRally([this](const std::string& acAccount, double aX, double aY) { CallPlatoon(acAccount, aX, aY); });
}

double BattleService::Now() const noexcept
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_began).count();
}

GameId BattleService::IdOf(const BattleGround::Person& acPerson) const noexcept
{
    return IdOf(acPerson.cpMod ? acPerson.cpMod : kSkyrim, acPerson.Id);
}

GameId BattleService::IdOf(const BattleGround::Room& acRoom) const noexcept
{
    return acRoom.CellId ? IdOf(acRoom.cpMod ? acRoom.cpMod : kSkyrim, acRoom.CellId) : GameId{};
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
    return IdOf(kSkyrim, it != m_areOpen.end() && it->second ? kTamriel : BattleGround::Of(aCity).WorldId);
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
    if (!IsMarcher(acSoldier.Tag) && (acSoldier.Tag.BaseId >> 9) == 1) // a player's, with no battle next to them
        return std::nullopt;
    if (!IsMarcher(acSoldier.Tag))
        return static_cast<uint8_t>(std::min<size_t>((acSoldier.Tag.BaseId & ~kConjuredBit) >> 1, BattleRoad::kPlaces - 1));
    const War::Army* pArmy = ArmyOf(acSoldier.Tag);
    if (IsPatrol(acSoldier.Tag) || (pArmy && pArmy->Is == War::State::kMarch) || m_musters.Find(ArmyIdOf(acSoldier.Tag)))
        return std::nullopt;
    // Whoever came with an army fights where that went, a farm can lie in front of a city. Everybody else is where a battle is next to them
    if (pArmy && BattleGround::Has(pArmy->To) && Battle::IsNear(BattleGround::Of(pArmy->To), acSoldier.At))
        return static_cast<uint8_t>(pArmy->To);
    std::optional<uint8_t> found;
    float least = 1e9f;
    for (const auto& [city, clash] : m_clashes)
    {
        const BattleGround& ground = BattleGround::Of(city);
        const float cAway = Flat(acSoldier.At, {static_cast<float>(ground.Middle.X), static_cast<float>(ground.Middle.Y), 0.f});
        if (clash.Fight.IsOn() && Battle::IsNear(ground, acSoldier.At) && cAway < least)
            found = city, least = cAway;
    }
    for (size_t place = 0; place < BattleRoad::kPlaces && !found; ++place)
    {
        if (BattleGround::Has(place) && Battle::IsNear(BattleGround::Of(place), acSoldier.At))
            found = static_cast<uint8_t>(place);
    }
    return found;
}

uint32_t BattleService::CommanderOf(entt::entity aBody) const noexcept
{
    return m_world.valid(aBody) ? CommanderOf(See(aBody)) : 0u;
}

uint32_t BattleService::CommanderOf(const Someone& acWho) const noexcept
{
    if (!acWho.IsSoldier || acWho.IsDead || acWho.IsConjured || !BattleSide::IsCaptain(acWho.Kind) || !IsMarcher(acWho.Tag) || IsPatrol(acWho.Tag))
        return 0;
    if (IsWaiting(acWho.Tag))
    {
        const Musters::Crowd* pCrowd = m_musters.Find(ArmyIdOf(acWho.Tag));
        const auto cPlatoon = pCrowd && !pCrowd->Goal ? pCrowd->Walk.PlatoonOf(GroupOf(acWho.Tag)) : std::nullopt;
        return cPlatoon ? m_war.OfficerNumber(0, BattleMuster::All()[pCrowd->Post].Hold, *cPlatoon) : 0u;
    }
    const War::Army* pArmy = ArmyOf(acWho.Tag);
    const auto cPlatoon = pArmy && pArmy->Side == acWho.Side && pArmy->Is <= War::State::kSiege ? pArmy->Walk.PlatoonOf(GroupOf(acWho.Tag)) : std::nullopt;
    return cPlatoon ? m_war.OfficerNumber(pArmy->Id, BattleRoad::kPlaces, *cPlatoon) : 0u;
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
        someone.Side = cWho && !someone.IsLed ? cWho->Side : uint8_t{0xFF};
        someone.IsConjured = someone.IsSoldier && IsConjured(pCharacter->SpawnTag);
        someone.Base = someone.IsSoldier ? pCharacter->BaseId.Id.BaseId : 0;
        if (someone.IsConjured)
            someone.Kind = 0;
        const auto cGaveUp = pCharacter->SpawnTag.ModId == NotifySpawnEnemies::kCaptiveTag ? BattleSide::WhoIs(pCharacter->BaseId.Id.BaseId) : std::nullopt;
        someone.Fought = cGaveUp && cGaveUp->Is < BattleSide::kRuler;
    }
    if (const auto it = m_platoon.find(someone.Id); it != m_platoon.end() && someone.IsSoldier)
    {
        someone.IsOfPlatoon = true;
        someone.IsLetGo = it->second.IsBack;
        someone.Tag = GameId(NotifySpawnEnemies::kBattleTag, 1u << 9);
        for (const auto& [city, clash] : m_clashes)
        {
            if (!clash.Fight.IsOn() || !Battle::IsNear(BattleGround::Of(city), someone.At))
                continue;
            const auto cOwner = m_war.HolderOf(city);
            const bool cDefends = cOwner && (*cOwner == someone.Side || m_war.GetRelation(*cOwner, someone.Side) == War::Relation::kAlly);
            someone.Tag = TagOf(city, cDefends ? Battle::Side::kDefender : Battle::Side::kAttacker);
            break;
        }
    }
    if (const auto* pOwner = m_world.try_get<OwnerComponent>(aEntity); pOwner && pOwner->GetOwner())
        someone.OwnerId = pOwner->GetOwner()->GetId();
    return someone;
}

bool BattleService::IsDone(const Someone& acSoldier) const noexcept
{
    if (acSoldier.IsDead)
        return true;
    if (acSoldier.IsConjured) // as long as somebody keeps them here
    {
        const auto cWhere = CityOf(acSoldier);
        const Clash* pWhere = cWhere ? FindClash(*cWhere) : nullptr;
        return !pWhere || !pWhere->Fight.IsOn() || (!pWhere->Conjures.IsMade(acSoldier.Id) && pWhere->Calls.empty());
    }
    if (acSoldier.IsOfPlatoon)
        return acSoldier.IsLetGo;
    if (!IsMarcher(acSoldier.Tag) && (acSoldier.Tag.BaseId >> 9) == 1) // on the way to a player
        return !m_platoon.count(acSoldier.Id) && !m_joiners.count(acSoldier.Tag.BaseId - (1u << 9)) && !m_trails.count(acSoldier.Tag.BaseId - (1u << 9));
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
    return !IsDefender(acSoldier.Tag) || !HasWatch(*cCity) || (pClash && Now() - pClash->Ended < kRaidersLeave);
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
        if (clash.Fight.IsOn() && cIsNear(static_cast<float>(BattleGround::Of(city).Middle.X), static_cast<float>(BattleGround::Of(city).Middle.Y)))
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
        const BattleGround& ground = BattleGround::Of(city);
        const auto cIsThem = [&](uint32_t aId) { return cWho.Form == IdOf(kSkyrim, aId); };
        const auto cWatch = BattleGround::WatchOf(city).Men;
        if (std::any_of(cWatch.begin(), cWatch.end(), [&](const BattleGround::Watchman& acMan) { return acMan.Id == cWho.Form.BaseId && cWho.Form == IdOf(acMan.cpMod ? acMan.cpMod : kSkyrim, acMan.Id); }))
            return true;
        if (std::any_of(ground.People.begin(), ground.People.end(), [&](const BattleGround::Person& acPerson) { return acPerson.Id == cWho.Form.BaseId && cWho.Form == IdOf(acPerson); }) || std::any_of(ground.Guards.begin(), ground.Guards.end(), cIsThem))
            return true;
        if (!aHasName)
            continue;
        if (cWho.World ? (cWho.World == IdOf(kSkyrim, kTamriel) || cWho.World == IdOf(kSkyrim, ground.WorldId)) && Battle::IsNear(ground, cWho.At) : cWho.Cell && cWho.Cell == IdOf(ground.Inside))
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
    rules.LeaderKey = [this](uint8_t aSide) -> std::string {
        if (aSide >= BattleLeader::All().size())
            return std::string();
        const BattleLeader& leader = BattleLeader::All()[aSide];
        return KeyOf(IdOf(leader.cpPlugin, leader.Id));
    };
    rules.Riders = uRiders.value_as<uint32_t>();
    rules.Road.Pace = std::clamp(uMarchPace.value_as<uint32_t>(), 10u, 5000u);
    rules.Road.AtOnce = std::max(uMarchersAtOnce.value_as<uint32_t>(), rules.Road.PerGroup);
    rules.Road.Movable = uMostMoving.value_as<uint32_t>();
    rules.HasWagons = bPayWagons;
    rules.Allies.IsOn = bAllies;
    rules.Rulers.IsOn = bWarCouncil;
    rules.LeadersTravel = bLeadersTravel;
    rules.PlayerRansom = std::clamp(uPlayerCosts.value_as<uint32_t>(), 0u, 1000000u);
    rules.OrdersRide = bWarCouriers;
    rules.Councils = bWarGathering;
    rules.Posts.BySize = bBarracksBySize;
    rules.Prison.IsOn = bCaptives;
    rules.Prison.AreLed = bCaptivesLed;
    rules.Prison.HasMarket = bCaptiveMarket;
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
        rules.Battles.IsOn = bFoughtOut;
        // "Troops gotta spawn out at 1/4th the time". Quartered here and not in the setting: a saved file would keep its 20
        rules.Posts.Every = std::clamp(fBarracksEvery.as_float(), 0.5f, 3600.f) / 4.f;
        std::istringstream each(sBarracks.c_str());
        for (uint32_t* pCount : {&rules.Posts.City, &rules.Posts.Town, &rules.Posts.Home})
        {
            if (uint32_t count = 0; each >> count)
                *pCount = std::min(count, 20u);
        }
        rules.Posts.Most = std::clamp(uBarracksMost.value_as<uint32_t>(), 10u, 1000u);
        rules.Posts.Enough = std::clamp(uBarracksFewest.value_as<uint32_t>(), 5u, rules.Posts.Most);
        rules.Posts.Raids = std::clamp(uAttacksAtOnce.value_as<uint32_t>(), 1u, 1000u);
        rules.Money.Fighter = std::clamp(fBarracksPrice.as_float(), 0.01f, 100000.f);
        rules.Money.Start = 500.;
        rules.Money.Keeps = 25. * WarBalance::kUsualGold * rules.Money.Fighter / 24.; // what 25 usual soldiers cost, for the walls. With less no leader would ever get an army together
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
    FollowPlatoons();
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
    FillPlatoons();
    BringTrailers();
    KeepPlatoons();
    KeepIntel();
    std::erase_if(m_told, [&](const auto& acEntry) { return std::none_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Id == acEntry.first; }); });
}

bool BattleService::IsAround(const Watcher& acPlayer, uint8_t aCity) const noexcept
{
    const BattleGround& ground = BattleGround::Of(aCity);
    if (!acPlayer.World && acPlayer.Cell && acPlayer.Cell == IdOf(ground.Inside))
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
    // Where the helper names nobody (villages, farms, camps): the grown-ups who live there
    std::map<size_t, std::vector<Captives::Captive>> living;
    for (const Census::Soul& soul : Census::Souls())
    {
        uint32_t modId = 0;
        if (soul.IsChild || m_mayTake.count(soul.Place) || !WorldFiles::ModNameToId(m_world, soul.cpPlugin, modId) || m_world.GetWorldMemoryService().IsKilled(soul.cpPlugin, soul.Id))
            continue;
        // Mother or father whose other one is dead stays
        const bool cIsLast = std::any_of(std::begin(RealPeople::kParents), std::end(RealPeople::kParents), [&](const RealPeople::Parent& acParent) {
            return acParent.One.Id == soul.Id && acParent.Other.cpPlugin && std::string_view(acParent.One.cpPlugin) == soul.cpPlugin && m_world.GetWorldMemoryService().IsKilled(acParent.Other.cpPlugin, acParent.Other.Id);
        });
        Captives::Captive one{};
        one.Key = KeyOf(GameId(modId, soul.Id));
        one.Is = Captives::Kind::kPerson;
        one.Home = soul.Place;
        if (!cIsLast && !one.Key.empty() && !BodyOf(one))
            living[soul.Place].push_back(std::move(one));
    }
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (!m_mayTake.count(place))
            m_war.SetOutside(place, std::move(living[place]));
    }
    m_war.Pass(cPassed * 24.);
    m_patrols.Pass(cPassed * 24.);
}

WarTable::Riders::Where BattleService::RiderAt(uint32_t aNumber) const noexcept
{
    WarTable::Riders::Where where{};
    const auto it = m_patrols.GetMessages().find(aNumber);
    if (it == m_patrols.GetMessages().end())
        return where;
    const Patrols::Message& message = it->second;
    where.Is = static_cast<int>(message.Is);
    where.Seconds = m_patrols.TimeOf(message);
    where.Killer = message.Killer;
    BattleRoad::Place at = message.Last;
    if (const Patrols::Patrol* const pRider = message.Is == Patrols::Outcome::kRuns ? m_patrols.Find(message.PatrolId) : nullptr; pRider && pRider->Walk.IsOn())
        at = pRider->Walk.GetRoad().At(pRider->Walk.GetWay());
    where.X = at.X;
    where.Y = at.Y;
    double nearest = 1e30;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cMiddle = War::MiddleOf(place);
        if (const double cAway = cMiddle ? std::hypot(cMiddle->X - where.X, cMiddle->Y - where.Y) : 1e30; cAway < nearest)
            nearest = cAway, where.Place = place;
    }
    return where;
}

void BattleService::CountLiving() noexcept
{
    static_cast<void>(m_census.Tick(
        [&](const std::string& acPlugin) {
            uint32_t modId = 0;
            return WorldFiles::ModNameToId(m_world, acPlugin.c_str(), modId);
        },
        [&](const std::string& acPlugin, uint32_t aId) { return m_world.GetWorldMemoryService().IsKilled(acPlugin, aId); }));
    std::vector<uint32_t> living, all;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        living.push_back(m_census.Living(place)), all.push_back(m_census.All(place));
    // Whoever was carried off isn't there either
    for (size_t place = 0; place < living.size(); ++place)
        living[place] -= std::min(living[place], m_war.GetCaptives().CountAway(place));
    m_war.SetPeople(std::move(living), std::move(all));
    std::map<size_t, uint32_t> left;
    for (const auto& [city, clash] : m_clashes)
    {
        if (clash.Fight.IsOn())
            left[city] = clash.Fight.GetLeft(Battle::Side::kDefender);
    }
    m_war.SetWatched(std::move(left));
}

TiltedPhoques::Vector<NotifyBattle::Carrier> BattleService::CarriersFor(const Watcher& acPlayer) const noexcept
{
    constexpr float kSeesBirds = 16000.f;
    constexpr size_t kMostCarriers = 100;
    using Carrier = NotifyBattle::Carrier;
    TiltedPhoques::Vector<Carrier> carriers;
    const int cMine = m_table.SideOf(acPlayer.Account);
    for (const War::Missive& report : m_war.GetReports())
    {
        const bool cIsShot = report.Is == War::Missive::State::kKilled && !report.By.empty(), cFlies = report.Is == War::Missive::State::kFlying;
        const bool cIsTheirs = report.Side == cMine || (cMine >= 0 && IsFriendly(static_cast<uint8_t>(cMine), report.Side));
        if ((!cIsTheirs && Flat(acPlayer.At, BirdAt(report)) > kSeesBirds) || (!cFlies && (report.Seconds > 8. || (report.Is == War::Missive::State::kKilled && !cIsShot))) || carriers.size() >= kMostCarriers)
            continue;
        Carrier& carrier = carriers.emplace_back();
        carrier.Id = report.Id;
        carrier.What = Carrier::kBird;
        carrier.Side = report.Side;
        carrier.Is = cFlies ? Carrier::kFlies : cIsShot ? Carrier::kShot : Carrier::kThere;
        carrier.Seconds = cFlies ? static_cast<uint32_t>(std::ceil(report.Seconds)) : 0;
        carrier.All = static_cast<uint32_t>(std::ceil(report.All));
        carrier.X = std::lround(report.X), carrier.Y = std::lround(report.Y), carrier.Z = std::lround(report.Z);
        carrier.ToX = std::lround(report.ToX), carrier.ToY = std::lround(report.ToY), carrier.ToZ = std::lround(report.ToZ);
    }
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        if (cMine < 0 || !IsFriendly(static_cast<uint8_t>(cMine), patrol.Side) || !patrol.Walk.IsOn() || !(patrol.Brings || patrol.Message >= Patrols::kRiders) || carriers.size() >= kMostCarriers)
            continue;
        const bool cIsLetter = patrol.Message >= Patrols::kRiders;
        Carrier& carrier = carriers.emplace_back();
        carrier.Id = patrol.Id;
        carrier.What = patrol.Message >= Patrols::kRiders && patrol.Message < Patrols::kLeaders ? Carrier::kLetter : Carrier::kOrders;
        carrier.Side = patrol.Side;
        carrier.From = static_cast<uint8_t>(cIsLetter ? patrol.To : patrol.City);
        carrier.To = static_cast<uint8_t>(cIsLetter ? patrol.City : patrol.To);
        carrier.IsAround = patrol.IsAround;
        carrier.Seconds = static_cast<uint32_t>(std::ceil(m_patrols.RideOf(patrol)));
        const double cLength = patrol.Walk.GetRoad().GetLength();
        carrier.All = static_cast<uint32_t>(std::max(1., std::ceil(m_patrols.TimeOf(carrier.From, carrier.To) * (patrol.IsAround ? cLength / std::max(1., BattleRoad::Of(carrier.From, carrier.To)->GetLength()) : 1.))));
    }
    return carriers;
}

namespace
{
// Whose spies are watching the place where that is, as soon as the war has spies
template <class TWar> void SeeBySpies(const TWar& acWar, float aX, float aY, const auto& acTell) noexcept
{
    if constexpr (requires { acWar.SpiesOf(uint8_t{}); })
    {
        constexpr float kWatches = 12000.f;
        for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
        {
            for (const auto& spy : acWar.SpiesOf(side))
            {
                if (spy.Is == std::decay_t<decltype(spy)>::State::kWatches && std::hypot(spy.X - aX, spy.Y - aY) < kWatches)
                {
                    acTell(side);
                    break;
                }
            }
        }
    }
}
} // namespace

// A side sees with the eyes of all of its players, whoever serves nobody with their own
std::string BattleService::EyesOf(const Watcher& acPlayer) const noexcept
{
    const int cSide = m_table.SideOf(acPlayer.Account);
    return cSide < 0 ? acPlayer.Account : fmt::format("/{}", cSide); // no account begins with that
}

void BattleService::SeeLeaders() noexcept
{
    constexpr double kLooksEvery = 2.;
    if (Now() - m_leadersSeen < kLooksEvery)
        return;
    m_leadersSeen = Now();
    const auto& grounds = BattleGround::All();
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    // The cities lie in worlds of their own, at the same spot
    const auto cIsHere = [&](const GameId& acWorld) { return acWorld && (acWorld == cTamriel || std::any_of(grounds.begin(), grounds.end(), [&](const BattleGround& acGround) { return acWorld == IdOf(kSkyrim, acGround.WorldId); })); };
    for (size_t i = 0; i < m_leadersAt.size(); ++i)
    {
        const BattleLeader& leader = BattleLeader::All()[i];
        const GameId cForm = IdOf(leader.cpPlugin, leader.Id);
        auto body = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return cForm && acOne.Form == cForm; });
        // With his army he has another body, and nobody sits at home
        const War::Seat cSeatOf = m_war.LeaderAt(static_cast<uint8_t>(i));
        const bool cIsWithThem = cSeatOf.Is == War::Seat::State::kWithArmy, cIsOut = cIsWithThem || cSeatOf.Is == War::Seat::State::kTravels;
        const bool cIsReallyDead = body != m_everybody.end() ? body->IsDead : m_world.GetWorldMemoryService().IsKilled(leader.cpPlugin, leader.Id);
        // Killed at home: his side is without a leader as if he had fallen with his army, and the one who comes after these days is he again
        if (cIsReallyDead && m_leadersDead[i] == false && cSeatOf.Is == War::Seat::State::kSits)
        {
            spdlog::info("Battle: {} is dead, {} have no leader", leader.cpName, BattleSide::All()[i].cpName);
            m_war.OnLeaderDead(static_cast<uint8_t>(i));
        }
        else if (cIsReallyDead && m_leadersWere[i] == War::Seat::State::kDead && cSeatOf.Is == War::Seat::State::kSits && !m_world.GetWorldMemoryService().DiedForStory(leader.cpPlugin, leader.Id))
            m_world.GetWorldMemoryService().BringBack(leader.cpPlugin, leader.Id);
        m_leadersDead[i] = cIsReallyDead;
        m_leadersWere[i] = m_war.LeaderAt(static_cast<uint8_t>(i)).Is;
        const auto cHall = std::find_if(grounds.begin(), grounds.end(), [&](const BattleGround& acGround) { return std::ranges::find(acGround.Jarls, leader.Id) != acGround.Jarls.end(); });
        if (const auto cBit = static_cast<uint16_t>(1u << i); cHall == grounds.end() || !m_war.IsTaken(static_cast<size_t>(cHall - grounds.begin()))) // somebody else sits in a taken one, he comes back with it
            m_leadersAway = static_cast<uint16_t>((cIsOut || cSeatOf.Is == War::Seat::State::kDead) && !cIsReallyDead && !m_world.GetWorldStoreService().IsInQuest(cForm) ? m_leadersAway | cBit : m_leadersAway & ~cBit);
        if (cIsWithThem)
        {
            body = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) {
                return acOne.IsSoldier && !acOne.IsDead && acOne.Kind == BattleSide::kLord && acOne.Side == i && (IsMarcher(acOne.Tag) ? ArmyIdOf(acOne.Tag) == cSeatOf.Army : CityOf(acOne) == std::optional<uint8_t>(static_cast<uint8_t>(cSeatOf.To)));
            });
        }
        else if (cIsOut)
            body = m_everybody.end();
        LeaderAt at;
        at.IsDead = cIsOut ? false : body == m_everybody.end() ? m_world.GetWorldMemoryService().IsKilled(leader.cpPlugin, leader.Id) : body->IsDead;
        // In a house, or far from every player: where his side has its seat
        size_t seat = m_war.SeatOf(static_cast<uint8_t>(i));
        if (seat >= BattleRoad::kPlaces)
            seat = BattleSide::All()[i].Camp;
        if (const BattleMuster* const pSeat = BattleMuster::At(seat))
            at.X = static_cast<float>(pSeat->Middle.X), at.Y = static_cast<float>(pSeat->Middle.Y);
        if (cIsOut && (cSeatOf.X != 0.f || cSeatOf.Y != 0.f))
            at.X = cSeatOf.X, at.Y = cSeatOf.Y;
        if (body != m_everybody.end())
        {
            at.Body = body->Id;
            if (cIsHere(body->World))
                at.X = body->At.X, at.Y = body->At.Y;
        }
        else if (const auto cLeft = cIsOut ? std::nullopt : m_world.GetWorldMemoryService().WhereLeft(leader.cpPlugin, leader.Id))
        {
            const auto cBar = cLeft->first.find('|');
            if (cBar != std::string::npos && cIsHere(IdOf(cLeft->first.substr(0, cBar).c_str(), static_cast<uint32_t>(std::strtoul(cLeft->first.c_str() + cBar + 1, nullptr, 16)))))
                at.X = cLeft->second.x, at.Y = cLeft->second.y;
        }
        m_leadersAt[i] = at;
        SeeBySpies(m_war, at.X, at.Y, [&](uint8_t aSide) { m_leaders.Seen(fmt::format("/{}", aSide), i, at.X, at.Y, Now()); });
        if (body == m_everybody.end())
            continue;
        for (const Watcher& player : m_players)
        {
            // In a room both have to be in the same one
            const bool cIsClose = player.World == body->World && (body->World || player.Cell == body->Cell) && Flat(player.Here, body->At) < Leaders::kSees;
            if (cIsClose)
                m_leaders.Seen(EyesOf(player), i, at.X, at.Y, Now());
        }
    }
    static LeaderPens s_pens; // they write on their own war scroll
    s_pens.Look(m_everybody, m_players, m_leadersAt, m_war, m_random, Now());
}

TiltedPhoques::Vector<NotifyBattle::Leader> BattleService::LeadersFor(const Watcher& acPlayer) const noexcept
{
    using Leader = NotifyBattle::Leader;
    constexpr double kStillSees = 6.;
    TiltedPhoques::Vector<Leader> leaders;
    const int cMine = m_table.SideOf(acPlayer.Account);
    const std::string cEyes = EyesOf(acPlayer);
    for (size_t i = 0; i < m_leadersAt.size(); ++i)
    {
        const auto cSide = static_cast<uint8_t>(i);
        const LeaderAt& at = m_leadersAt[i];
        const Leaders::Spot cLast = m_leaders.LastOf(cEyes, i);
        const bool cIsFriend = cMine >= 0 && (cMine == cSide || m_war.GetRelation(static_cast<uint8_t>(cMine), cSide) == War::Relation::kAlly);
        const bool cIsSeen = cLast.IsKnown && Now() - cLast.At < kStillSees;
        Leader leader{cSide};
        float x = at.X, y = at.Y;
        if (at.IsDead)
            leader.Is = Leader::kDead; // that news is everywhere
        else if (cIsFriend || cIsSeen)
            leader.Is = Leader::kHere;
        else if (!cLast.IsKnown && bFogOfWar)
            continue; // nobody of them has ever seen him
        else if (cLast.IsKnown)
        {
            leader.Is = Leader::kSeen;
            leader.Minutes = static_cast<uint32_t>((Now() - cLast.At) / 60.);
            x = cLast.X, y = cLast.Y;
        }
        else
        {
            // Not where he is now but where his side sits, that's what people say
            size_t seat = m_war.SeatOf(cSide);
            if (seat >= BattleRoad::kPlaces)
                seat = BattleSide::All()[i].Camp;
            const BattleMuster* const pSeat = BattleMuster::At(seat);
            if (!pSeat)
                continue;
            x = static_cast<float>(pSeat->Middle.X), y = static_cast<float>(pSeat->Middle.Y);
        }
        // Whoever walks around doesn't need to be news at every step
        leader.X = static_cast<int32_t>(std::lround(x / 256.f)) * 256;
        leader.Y = static_cast<int32_t>(std::lround(y / 256.f)) * 256;
        leaders.push_back(leader);
    }
    return leaders;
}

void BattleService::WatchCouriers() noexcept
{
    const auto& messages = m_patrols.GetMessages();
    std::vector<std::pair<uint32_t, size_t>> lost;
    std::set<uint32_t> known;
    for (const War::Courier& courier : m_war.GetCouriers())
    {
        const uint32_t cNumber = Patrols::kLeaders + (courier.Army * 131u + static_cast<uint32_t>(courier.Town)) % 0x0FFFFFFFu;
        known.insert(cNumber);
        const War::Army* const pArmy = m_war.Find(courier.Army);
        if (const auto it = messages.find(cNumber); it != messages.end())
        {
            if (it->second.Is == Patrols::Outcome::kDead)
                lost.emplace_back(courier.Army, courier.Town);
        }
        else if (pArmy)
            m_patrols.Ride(pArmy->Side, courier.Town, pArmy->From, cNumber); // without a road only the time counts
    }
    for (const auto& [army, town] : lost)
        m_war.LoseCourier(army, town);
    // The army has heard it, or he's dead: his number is free again
    std::vector<uint32_t> over;
    for (const auto& [number, message] : messages)
    {
        if (number >= Patrols::kLeaders && !known.count(number) && message.Is != Patrols::Outcome::kRuns)
            over.push_back(number);
    }
    for (const uint32_t cNumber : over)
        m_patrols.Forget(cNumber);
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
    WatchSleepers();
    if (!m_players.empty()) // the calendar goes on without players, the war doesn't
    {
        PassTime();
        WatchArmies();
        WatchTurns();
        WatchServices();
        // capture65: standing in a ring starts no war any more, striking does (BattleNeutral.inl)
        std::set<size_t> seen;
        for (uint8_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (!BattleGround::Has(place) || !m_war.TownAt(place))
                continue;
            WatchCity(place);
            if (const Clash* pClash = FindClash(place); pClash && pClash->Fight.IsOn())
                seen.insert(place);
        }
        m_war.SetSeen(std::move(seen));
        WatchCommanders();
        WatchHouses();
        WatchGates();
        m_war.Tick(1.);
        ThrowStones();
        Burst();
        CallTheirMen();
        TellCommanders();
        CallAsks();
        WatchCouriers();
        CountLiving();
        CallPowers();
        std::vector<Player*> screens;
        for (const Watcher& watcher : m_players)
            screens.push_back(watcher.pPlayer);
        LookOut();
        m_table.SetHidden(bFogOfWar);
        m_table.SetSight(m_seeing);
        m_table.SetCaptains(SeeCaptains());
        m_table.SetWalkers(SeeWalkers());
        m_table.SetCarriages(SeeCarriages());
        m_table.SetWagons(SeeWagons());
        SetTableBlocks();
        for (const Watcher& player : m_players)
        {
            if (player.At.X < 1e8f) // under the sky
                m_table.SetPlace(player.Account, player.At.X, player.At.Y);
        }
        m_table.Tick(m_war, screens);
        SaveIn(60.);
    }
    else
        m_lastDay = -1.;
    WatchOwners();
    for (uint8_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (BattleGround::Has(place) && m_war.TownAt(place))
            KeepGarrison(place);
    }
    KeepCaptives();
    WatchHeads();
    WatchRivals();
    WatchSubdued();
    WatchCarriages();
    KeepShadows();
    LogGaits();
    WatchRepairs();
    WatchSmash();
    WatchOutposts();
    KeepMissing();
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
    TellGates();
}

void BattleService::SetTableBlocks() noexcept
{
#ifdef TP_HAS_BLOCKS
    WarTable::Blocks blocks;
    blocks.Plan = [this](uint8_t aSide, size_t aCity, uint8_t aOf, uint32_t aCount, int aHour, const std::string& acBy) {
        const char* cpWhy = m_world.ctx().at<ExecutionService>().Plan(aSide, aCity, aOf, aCount, aHour, acBy);
        return std::string(cpWhy ? cpWhy : "");
    };
    blocks.Spare = [this](uint32_t aId, uint8_t aSide, const std::string& acBy) { return m_world.ctx().at<ExecutionService>().Spare(aId, aSide, acBy); };
    blocks.List = [this]() {
        std::vector<WarTable::Blocks::Row> rows;
        for (const auto& one : m_world.ctx().at<ExecutionService>().List())
            rows.push_back({one.Id, one.Side, one.City, one.Of, one.Count, one.Hour, one.Left, one.Crowd, one.Is});
        return rows;
    };
    m_table.SetBlocks(std::move(blocks));
#endif
}

void BattleService::OnRequest(const PacketEvent<RequestBattle>& acMessage) noexcept
{
    const auto& packet = acMessage.Packet;
    if (packet.Bird && m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
    {
        const auto& reports = m_war.GetReports();
        const auto cBird = std::find_if(reports.begin(), reports.end(), [&](const War::Missive& acReport) { return acReport.Id == packet.Bird; });
        const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.pPlayer == acMessage.pPlayer; });
        // Nobody shoots what isn't near them
        if (cBird == reports.end() || it == m_players.end() || Flat(it->At, BirdAt(*cBird)) > 20000.f || !m_war.ShootBird(packet.Bird, it->Name))
            return;
        // Whoever shot it can read what it had
        NotifyChatMessageBroadcast chat{};
        chat.MessageType = kSystemMessage;
        chat.PlayerName = "Scroll";
        chat.ChatMessage = (std::string("You shot down a courier bird of ") + BattleSide::All()[cBird->Side].cpName + (cBird->Text.empty() ? "." : ". Its scroll says: " + cBird->Text)).c_str();
        acMessage.pPlayer->Send(chat);
        SaveIn(1.);
        return;
    }
    if (!BattleGround::Has(packet.City) || !m_world.GetWorldStoreService().IsInWorld(acMessage.pPlayer))
        return;
    if (const auto it = m_clashes.find(packet.City); it != m_clashes.end())
        it->second.Fight.OnFrames(acMessage.pPlayer->GetId(), packet.Frames, Now());
    else if (packet.CityWorld && packet.City < BattleGround::All().size()) // the mod that opens it may have come since then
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
    {
        CreditKill(cWho, acMessage.Packet.KillerId);
        RivalFell(cWho, acMessage.Packet.KillerId);
        return FallsOut(cWho);
    }
    const auto cLeads = HeadOf(cWho.Id);
    // Somebody of a city was killed by a player, and no war is fought there: that's murder
    const auto cKiller = static_cast<entt::entity>(acMessage.Packet.KillerId);
    const auto* pKiller = acMessage.Packet.KillerId && m_world.valid(cKiller) ? m_world.try_get<CharacterComponent>(cKiller) : nullptr;
    if (!pKiller || !pKiller->IsPlayer())
        return;
    for (size_t city = 0; city < BattleRoad::kPlaces; ++city)
    {
        if (!BattleGround::Has(city) || !m_war.TownAt(city))
            continue;
        const auto& people = BattleGround::Of(city).People;
        if (m_clashes.count(static_cast<uint8_t>(city)) || std::none_of(people.begin(), people.end(), [&](const auto& acPerson) { return acPerson.Id == cWho.Form.BaseId && IdOf(acPerson) == cWho.Form; }))
            continue;
        for (Player* pPlayer : m_world.GetPlayerManager())
        {
            if (!pPlayer->GetCharacter() || *pPlayer->GetCharacter() != cKiller || !m_murdered.insert(cWho.Form.BaseId).second)
                continue;
            std::string name = pPlayer->GetUsername().c_str();
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
            const auto cLost = m_war.OnMurder(city, name, cLeads ? -30 : -25);
            if (!cLost)
                continue;
            const uint8_t cSide = m_war.At(city).Owner;
            NotifyChatMessageBroadcast chat{};
            chat.MessageType = kSystemMessage;
            chat.PlayerName = "World";
            chat.ChatMessage = fmt::format("That was murder. {} of {} lost {:.0f} gold by it, and they think worse of you.", BattleGround::Of(city).cpName, BattleSide::All()[cSide].cpName, *cLost).c_str();
            pPlayer->Send(chat);
            spdlog::info("War: {} murdered {:X} of {}, {:.0f} gold lost", name, cWho.Form.BaseId, BattleGround::Of(city).cpName, *cLost);
            SaveIn(1.);
        }
        return;
    }
    if (const Watcher* const pBy = cLeads ? PlayerWith(acMessage.Packet.KillerId) : nullptr)
        Credit(pBy->Account, *cLeads, -30, "You killed their leader.");
}

void BattleService::FallsOut(const Someone& acWho) noexcept
{
    const Someone& cWho = acWho;
    if (cWho.IsOfPlatoon) // nobody's loss but the player's, FollowPlatoons sees to the books
        return;
    if (cWho.IsConjured)
    {
        const auto cWhere = CityOf(cWho);
        if (const auto cFight = cWhere ? m_clashes.find(*cWhere) : m_clashes.end(); cFight != m_clashes.end())
            cFight->second.Conjures.Died(cWho.Id);
        return;
    }
    if (IsPatrol(cWho.Tag))
    {
        Patrols::Patrol* pPatrol = m_patrols.Find(ArmyIdOf(cWho.Tag));
        if (!pPatrol)
            return;
        // Whoever of his enemies stands closest has caught the courier
        if (pPatrol->Message >= Patrols::kRiders)
        {
            std::optional<uint8_t> by;
            float nearest = 4000.f;
            for (const Someone& other : m_everybody)
            {
                const auto cEntity = static_cast<entt::entity>(other.Id);
                const auto cSide = other.IsSoldier && !other.IsDead && m_world.valid(cEntity) ? SideOfSoldier(cEntity) : std::nullopt;
                if (cSide && *cSide != pPatrol->Side && m_war.GetRelation(*cSide, pPatrol->Side) == War::Relation::kEnemy && Flat(other.At, cWho.At) < nearest)
                    nearest = Flat(other.At, cWho.At), by = cSide;
            }
            if (by)
                m_patrols.CaughtBy(pPatrol->Message, *by);
        }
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
        const bool cIsLed = cWho.Kind == BattleSide::kLord && m_war.IsLed(*pArmy);
        pArmy->Walk.OnDeath(cWho.Id, GroupOf(cWho.Tag), cWho.Kind);
        if (cIsLed)
            m_war.OnLeaderDead(pArmy->Side);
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
        const auto cLeader = std::find_if(clash.Leaders.begin(), clash.Leaders.end(), [&](const Clash::Leader& acLeader) { return acLeader.Left && acLeader.Which == cSide && (cIsLord ? acLeader.Kind == BattleSide::kLord && acLeader.Of == cWho.Side : BattleSide::IsCaptain(acLeader.Kind) && BattleSide::IsCaptain(cWho.Kind)); });
        if (cLeader == clash.Leaders.end() || !clash.DeadLeaders.insert(cWho.Id).second)
            return;
        --cLeader->Left;
        for (War::Army& army : m_war.GetArmies())
        {
            if (cSide != Battle::Side::kAttacker || army.To != *cCity || army.Is != War::State::kSiege || !(cIsLord ? army.Walk.HasLord() && army.Side == cWho.Side : army.Walk.CountCaptains() != 0))
                continue;
            if (cIsLord && m_war.IsLed(army))
                m_war.OnLeaderDead(army.Side);
            cIsLord ? army.Walk.LoseLord() : army.Walk.LoseCaptain();
            if (!cIsLord)
                m_war.KeepOfficers();
            break;
        }
        if (!cIsLord && cSide == Battle::Side::kDefender && m_war.HolderOf(*cCity) == cWho.Side)
            m_war.LoseCommanderAt(*cCity);
        spdlog::info("Battle: a {} of the {} at {} is dead", cIsLord ? "lord" : "captain", cSide == Battle::Side::kAttacker ? "attackers" : "defenders", BattleGround::Of(*cCity).cpName);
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
        for (uint8_t column = 0; column < Army::kMore; ++column)
        {
            auto& escort = player.Escort[column];
            if (column >= Army::kPatrol)
            {
                const auto cIsHere = [&](const Patrols::Patrol& acPatrol, float aReach) { return !cIsBusy && (acPatrol.Waits <= 0. || acPatrol.Stands) && acPatrol.Walk.IsOn() && acPatrol.Walk.IsNear(player.At, aReach); };
                const auto cIsWaiting = [&](const Musters::Crowd& acCrowd, float aReach) { return !cIsBusy && acCrowd.Walk.IsOn() && acCrowd.Walk.IsNear(player.At, aReach); };
                if (const Patrols::Patrol* pPatrol = escort ? m_patrols.Find(*escort) : nullptr; pPatrol && cIsHere(*pPatrol, kLosesArmy))
                {
                    // Two patrols that stay around left nobody of those who wait there to be seen. The second one makes room when it isn't right here
                    const auto& two = player.Escort[Army::kPatrol + Army::kPatrolToo - column];
                    const bool cMakesRoom = column == Army::kPatrolToo && !(two && m_musters.Find(*two)) && !pPatrol->Walk.IsNear(player.At, kNobodyLooks) &&
                                            std::any_of(m_musters.All().begin(), m_musters.All().end(), [&](const Musters::Crowd& acCrowd) { return cIsWaiting(acCrowd, kNobodyLooks * 2.f); });
                    // Nor was the band seen that comes for the guard with the key: whoever isn't right here makes room for it
                    const bool cLetsThem = !pPatrol->IsForKey && !pPatrol->Walk.IsNear(player.At, kNobodyLooks) &&
                                           std::any_of(m_patrols.All().begin(), m_patrols.All().end(), [&](const Patrols::Patrol& acPatrol) { return acPatrol.IsForKey && !acPatrol.IsBack && two != acPatrol.Id && cIsHere(acPatrol, kMeetsArmy); });
                    if (!cMakesRoom && !cLetsThem)
                        continue;
                }
                const auto& theirs = player.Escort[Army::kPatrol + Army::kPatrolToo - column];
                if (const Musters::Crowd* pCrowd = escort ? m_musters.Find(*escort) : nullptr; pCrowd && cIsWaiting(*pCrowd, kLosesArmy))
                {
                    // Until somebody else is a lot closer, at the next farm down the road
                    const float cAway = pCrowd->Walk.AwayFrom(player.At);
                    if (cAway < kNobodyLooks * 2.f || std::none_of(m_musters.All().begin(), m_musters.All().end(), [&](const Musters::Crowd& acCrowd) { return acCrowd.Id != pCrowd->Id && theirs != acCrowd.Id && cIsWaiting(acCrowd, cAway * 0.5f); }))
                        continue;
                }
                const auto& patrols = m_patrols.All();
                const auto& crowds = m_musters.All();
                const auto& other = player.Escort[Army::kPatrol + Army::kPatrolToo - column];
                // One of the two is for those who wait outside of a city, if there are any
                auto wait = crowds.end();
                float closest = kMeetsArmy;
                for (auto crowd = crowds.begin(); crowd != crowds.end(); ++crowd)
                {
                    if (const float cAway = other != crowd->Id && cIsWaiting(*crowd, kMeetsArmy) ? crowd->Walk.AwayFrom(player.At) : kMeetsArmy; cAway < closest)
                    {
                        closest = cAway;
                        wait = crowd;
                    }
                }
                if (wait != crowds.end() && !(other && m_musters.Find(*other)))
                {
                    escort = wait->Id;
                    continue;
                }
                auto it = std::find_if(patrols.begin(), patrols.end(), [&](const Patrols::Patrol& acPatrol) { return acPatrol.IsForKey && !acPatrol.IsBack && other != acPatrol.Id && cIsHere(acPatrol, kMeetsArmy); });
                if (it == patrols.end())
                    it = std::find_if(patrols.begin(), patrols.end(), [&](const Patrols::Patrol& acPatrol) { return other != acPatrol.Id && cIsHere(acPatrol, kMeetsArmy); });
                escort = it != patrols.end() ? std::optional(it->Id) : wait != crowds.end() ? std::optional(wait->Id) : std::nullopt;
                continue;
            }
            const auto cIsHere = [&](const War::Army& acArmy, float aReach) { return !cIsBusy && acArmy.IsFriend == (column == Army::kFriends) && acArmy.Is == War::State::kMarch && acArmy.Waits <= 0. && (!acArmy.Walk.AreHiding() || acArmy.Walk.IsIn()) && acArmy.Walk.IsNear(player.At, aReach); };
            if (const War::Army* pArmy = escort ? m_war.Find(*escort) : nullptr; pArmy && cIsHere(*pArmy, kLosesArmy))
                continue;
            const auto& armies = m_war.GetArmies();
            auto it = std::find_if(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return !acArmy.Walk.IsIn() && cIsHere(acArmy, kMeetsArmy); });
            if (it == armies.end()) // those in a cave after everybody who walks
                it = std::find_if(armies.begin(), armies.end(), [&](const War::Army& acArmy) { return cIsHere(acArmy, kMeetsArmy); });
            escort = it == armies.end() ? std::nullopt : std::optional(it->Id);
            if (escort)
                spdlog::info("War: player {:X} is close to {} {} on the way to {}, {:.0f} % of it behind them", player.Id, it->Walk.GetAlive(), BattleSide::All()[it->Side].cpMen, War::NameOf(it->To), 100. * it->Walk.GetWay() / it->Walk.GetRoad().GetLength());
        }
        ChooseMore(player, cIsBusy);
    }
}

// Whoever else is around: the crew of a tower, the next camp, a second army at a meeting point
void BattleService::ChooseMore(Watcher& aPlayer, bool aIsBusy) noexcept
{
    using Army = NotifyBattle::Army;
    constexpr float kNever = std::numeric_limits<float>::max(), kStandsThere = 6000.f, kIsCloser = 5000.f;
    const auto cAwayFrom = [&](const auto& acOne) {
        float away = acOne.Walk.IsOn() ? acOne.Walk.AwayFrom(aPlayer.At) : kNever;
        if constexpr (requires { acOne.Stands; })
            away = acOne.Waits > 0. && !acOne.Stands ? kNever : away;
        if constexpr (requires { acOne.Is; })
            away = acOne.Is != War::State::kMarch || acOne.Waits > 0. || (acOne.Walk.AreHiding() && !acOne.Walk.IsIn()) ? kNever : away;
        return aIsBusy ? kNever : away;
    };
    const auto cAway = [&](uint32_t aId) {
        if (const Patrols::Patrol* pPatrol = m_patrols.Find(aId))
            return cAwayFrom(*pPatrol);
        if (const Musters::Crowd* pCrowd = m_musters.Find(aId))
            return cAwayFrom(*pCrowd);
        const War::Army* pArmy = m_war.Find(aId);
        return pArmy ? cAwayFrom(*pArmy) : kNever;
    };
    const auto cFirst = std::begin(aPlayer.Escort), cMore = cFirst + Army::kMore, cEnd = std::end(aPlayer.Escort);
    for (auto it = cMore; it != cEnd; ++it)
    {
        if (*it && (std::find(cFirst, cMore, *it) != cMore || cAway(**it) > kLosesArmy))
            it->reset();
    }
    if (aIsBusy)
        return;
    std::vector<std::pair<float, uint32_t>> others;
    const auto cTake = [&](const auto& acList, const auto& acStands) {
        for (const auto& one : acList)
        {
            if (const float cIs = cAwayFrom(one); cIs < kMeetsArmy && !aPlayer.Sees(one.Id))
                others.emplace_back(cIs - (acStands(one) ? kStandsThere : 0.f), one.Id);
        }
    };
    cTake(m_patrols.All(), [](const Patrols::Patrol& acPatrol) { return acPatrol.Stands; });
    cTake(m_musters.All(), [](const Musters::Crowd&) { return true; });
    cTake(m_war.GetArmies(), [](const War::Army&) { return false; });
    std::sort(others.begin(), others.end());
    for (const auto& [away, id] : others)
    {
        auto to = std::find(cMore, cEnd, std::nullopt);
        if (to == cEnd) // the one furthest off makes room, if nobody looks
        {
            to = std::max_element(cMore, cEnd, [&](const auto& acOne, const auto& acOther) { return cAway(*acOne) < cAway(*acOther); });
            if (const float cIs = cAway(**to); cIs < kNobodyLooks * 2.f || cIs < away + kIsCloser)
                break;
        }
        *to = id;
    }
}

March::View BattleService::LookAt(uint32_t aId, uint8_t, uint8_t) const noexcept
{
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    March::View view;
    for (const Watcher& watcher : m_players)
    {
        if (!watcher.Sees(aId))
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
            view.Bodies.push_back({someone.Id, GroupOf(someone.Tag), someone.At, someone.IsDead, someone.OwnerId, someone.Kind, !someone.IsDead && IsAsleep(someone.Id)});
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
    for (const auto& [id, spot] : acStep.Moved)
        MoveTo(id, spot);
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

// Only where the men really stand on the road in front of somebody. Whoever serves nobody, a friend or a neutral side goes past them as ever
void BattleService::CheckPlayers() noexcept
{
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    std::vector<PlayerChecks::Guard> guards;
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        if (!patrol.Squad || !patrol.Stands || !patrol.Walk.IsOn() || !patrol.Walk.CountBodies())
            continue;
        const auto cHere = patrol.Walk.GetRoad().At(patrol.Walk.GetWay());
        guards.push_back({patrol.Id, patrol.Side, cHere.X, cHere.Y, War::CatchesAt(patrol.CountGuards(), !m_war.IsDaylight())});
    }
    std::vector<PlayerChecks::Walker> walkers;
    std::map<uint32_t, int> sides;
    for (const Watcher& player : m_players)
    {
        const auto cBody = player.pPlayer ? player.pPlayer->GetCharacter() : std::nullopt;
        const auto* pCharacter = cBody && m_world.valid(*cBody) ? m_world.try_get<CharacterComponent>(*cBody) : nullptr;
        if (!pCharacter || player.World != cTamriel || pCharacter->IsDead())
            continue;
        const uint32_t cId = static_cast<uint32_t>(*cBody);
        walkers.push_back({cId, player.Here.X, player.Here.Y, pCharacter->IsWeaponDrawn()});
        sides[cId] = m_table.SideOf(player.Account);
    }
    const uint32_t cLast = m_checks.GetCalls().empty() ? 0 : m_checks.GetCalls().back().Number;
    m_checks.Tick(
        guards, walkers,
        [&](uint8_t aSide, uint32_t aPlayer) {
            const auto it = sides.find(aPlayer);
            return it != sides.end() && it->second >= 0 && it->second < static_cast<int>(BattleSide::All().size()) && it->second != aSide && m_war.GetRelation(aSide, static_cast<uint8_t>(it->second)) == War::Relation::kEnemy && !m_war.HasTruce(aSide, static_cast<uint8_t>(it->second));
        },
        1., m_random);
    for (const PlayerChecks::Call& call : m_checks.GetCalls())
    {
        if (call.Number > cLast)
            spdlog::info("War: a checkpoint of {} {} player {:X}", BattleSide::All()[call.Side].cpName, call.Is == PlayerChecks::Word::kHalt ? "calls to" : call.Is == PlayerChecks::Word::kPass ? "lets go" : "has found out", call.Player);
    }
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
    constexpr float kAmbushAt = 2500.f; // units, from their cave's spot on the road
    const GameId cTamriel = IdOf(kSkyrim, kTamriel);
    March::View view = LookAt(aArmy.Id, aArmy.IsFriend, aArmy.IsFriend);
    if (!aArmy.Walk.CountBodies() && m_musters.WalksFor(aArmy)) // whoever looks sees those who came out of the barracks
        view.Players.clear();
    const March::View& cView = view;
    aArmy.Near.clear();
    for (const Watcher& watcher : m_players)
    {
        if (!watcher.Sees(aArmy.Id))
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
    if (m_war.Ambushes(aArmy)) // a player of an enemy comes by: they jump out at them too
    {
        for (const Watcher& watcher : m_players)
        {
            const float cReach = aArmy.Own.Out > 0. ? kAmbushAt * 2.f : kAmbushAt;
            if (watcher.World != cTamriel || (!aArmy.Walk.IsNear(watcher.At, cReach) && !War::IsByCaveFoot(aArmy, watcher.At.X, watcher.At.Y, cReach)))
                continue;
            // The server's log says who set them off, or why somebody who passed did not
            const int cHis = m_table.SideOf(watcher.Account);
            if (cHis >= 0 && m_war.MayAmbush(aArmy.Side, static_cast<uint8_t>(cHis)))
            {
                if (aArmy.Own.Out <= 0.)
                    spdlog::info("Ambush: army {} jumps out at {}", aArmy.Id, watcher.Name);
                m_war.Spring(aArmy);
            }
            else
            {
                static std::set<std::pair<uint32_t, uint32_t>> s_passed;
                if (s_passed.emplace(aArmy.Id, watcher.Id).second)
                    spdlog::info("Ambush: army {} lets {} walk by, {}", aArmy.Id, watcher.Name, cHis < 0 ? "who has chosen no side" : "who is no enemy of theirs");
            }
        }
    }
    aArmy.Walk.Hide(m_war.IsHiding(aArmy));
    Bring(aArmy.Walk.Tick(Now(), cView), aArmy.Id, aArmy.Side, m_war.GetTreasury().IsOn() ? aArmy.Gear : uint8_t{}, aArmy.IsFriend ? BattleSide::kFriend : BattleSide::kRaider, aArmy.Why != War::Purpose::kAttack);
}

void BattleService::Arrive(War::Army& aArmy) noexcept
{
    const uint32_t cSoldiers = aArmy.Walk.GetAlive();
    const bool cAreAttacking = m_war.Arrive(aArmy);
    const auto it = BattleGround::Has(aArmy.To) ? m_clashes.find(static_cast<uint8_t>(aArmy.To)) : m_clashes.end();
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
    KeepRows();
    for (const Watcher& player : m_players)
    {
        if (player.World && player.World == IdOf(kSkyrim, kTamriel))
            m_war.SeeFields(player.At.X, player.At.Y);
    }
    for (War::Army& army : m_war.GetArmies())
    {
        if (army.Is != War::State::kMarch || army.Waits > 0.)
            continue;
        WalkArmy(army);
        if (army.Why == War::Purpose::kAttack && army.To < BattleGround::All().size() && m_war.At(army.To).Warned < 0. && m_war.TimeOf(army) < kFromTheWalls)
            m_war.Warn(army.To);
        bool isAtPoint = false; // of a village, where they are met long before the road ends
        if (army.Why == War::Purpose::kAttack && army.To >= BattleGround::All().size() && BattleGround::Has(army.To) && !army.Near.empty() && army.Walk.CountBodies())
        {
            const auto cHead = army.Walk.Head();
            const auto& points = BattleGround::Of(army.To).Goals;
            isAtPoint = cHead && std::any_of(points.begin(), points.end(), [&](const auto& acPoint) { return std::hypot(acPoint.X - cHead->X, acPoint.Y - cHead->Y) < 2800.; });
        }
        // or in front of a wall: those behind it shoot at them, and nobody would go on
        if (!isAtPoint && army.Why == War::Purpose::kAttack && !army.Near.empty() && army.Walk.CountBodies())
        {
            const auto cHead = army.Walk.Head();
            const auto cGates = CityGate::Of(army.To);
            const double cReach = army.To < BattleGround::All().size() ? 2600. : 4200.;
            isAtPoint = cHead && std::any_of(cGates.begin(), cGates.end(), [&](const CityGate& acGate) { return std::hypot(acGate.At.X - cHead->X, acGate.At.Y - cHead->Y) < cReach; });
        }
        if (army.Walk.IsThere() || isAtPoint)
            Arrive(army);
    }
    for (Patrols::Patrol& patrol : m_patrols.All())
    {
        if (patrol.Waits <= 0. || patrol.Stands)
            WalkPatrol(patrol);
    }
    WalkCrowds();
    // Those who go for the guard with the key of the slaves: whether he's there and lives. Only the first of the two has it
    m_keyGuards.clear();
    for (const uint32_t raid : m_patrols.AtKeys())
    {
        const Patrols::Patrol* pRaid = m_patrols.Find(raid);
        const GameId cTag(NotifySpawnEnemies::kCartTag, Chains::GuardNumber(pRaid ? pRaid->To : 0, 0));
        std::optional<bool> isAlive;
        for (const Someone& someone : m_everybody)
        {
            if (!pRaid || someone.Tag != cTag)
                continue;
            isAlive = !someone.IsDead || isAlive.value_or(false);
            if (!someone.IsDead)
                m_keyGuards.emplace_back(someone.Id, pRaid->Side);
        }
        m_patrols.SetKeyGuard(raid, isAlive);
    }
    m_patrols.Tick(m_war, 1.);
    CheckPlayers();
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
    if (m_war.IsByHand(aCity)) // they have gone, and there's nobody else who'd go on with it
        m_war.LeaveByHand(aCity);
    if (aCity >= BattleGround::All().size())
        return; // the war goes on there by itself
    const double cLasts = std::max(uSiege.value_as<uint32_t>(), 1u);
    m_war.Fight(aCity, 1., cLasts);
    if (const auto& fight = m_war.At(aCity).Fight; fight && fight->IsOver)
        Settle(aCity);
}

Battle::View BattleService::Look(uint8_t aCity) const noexcept
{
    Battle::View view;
    const BattleGround& ground = BattleGround::Of(aCity);
    const GameId cTamriel = IdOf(kSkyrim, kTamriel), cClosedCity = IdOf(kSkyrim, ground.WorldId);
    view.IsCityOpen = WorldOf(aCity) == cTamriel;
    view.IsGateShut = m_war.GetGates().IsShut(aCity);
    for (const Watcher& player : m_players)
    {
        if (!IsAround(player, aCity))
            continue;
        const int cHere = SideHere(player, aCity);
        const auto cHolds = m_war.HolderOf(aCity);
        const Clash* const pHere = FindClash(aCity);
        std::optional<Battle::Side> which;
        if (cHere >= 0 && cHolds && *cHolds == cHere)
            which = Battle::Side::kDefender;
        else if (cHere >= 0 && ((pHere && pHere->Fight.GetRules().Attacks == cHere) || std::any_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.To == aCity && acArmy.Is == War::State::kSiege && (acArmy.Side == cHere || acArmy.For == cHere); })))
            which = Battle::Side::kAttacker;
        // capture65: a third faction counts for itself, an ally of one of the two for that one
        uint8_t third = Flagpole::kNobody;
        if (!which && cHere >= 0 && cHolds && pHere && pHere->Fight.IsOn())
        {
            const auto cMine = static_cast<uint8_t>(cHere);
            const uint8_t cAttacks = pHere->Fight.GetRules().Attacks;
            if (m_war.GetRelation(cMine, *cHolds) == War::Relation::kAlly)
                which = Battle::Side::kDefender;
            else if (m_war.GetRelation(cMine, cAttacks) == War::Relation::kAlly)
                which = Battle::Side::kAttacker;
            else
                third = cMine;
        }
        view.Players.push_back({player.Id, player.At, player.World && (player.World == cTamriel || player.World == cClosedCity), player.World && player.World == cClosedCity && cClosedCity != cTamriel, Answers(player.Id), which, third});
    }

    std::unordered_map<GameId, size_t> people;
    view.People.resize(ground.People.size());
    for (size_t i = 0; i < ground.People.size(); ++i)
    {
        people.emplace(IdOf(ground.People[i]), i);
        view.People[i].IsDead = m_world.GetWorldMemoryService().IsKilled(PluginOf(ground.People[i]), ground.People[i].Id);
    }

    for (const Someone& someone : m_everybody)
    {
        if (someone.IsConjured) // they take room and count for nobody
        {
            view.Others += CityOf(someone) == aCity;
            continue;
        }
        if (someone.IsSoldier && CityOf(someone) == aCity)
        {
            view.Fighters.push_back({someone.Id, IsDefender(someone.Tag) ? Battle::Side::kDefender : Battle::Side::kAttacker, someone.At, someone.IsDead, someone.OwnerId, someone.IsOfPlatoon});
            continue;
        }
        const bool cIsOutdoors = someone.World && (someone.World == cTamriel || someone.World == cClosedCity);
        // capture65: soldiers who aren't part of this battle count at its points too
        if (const Clash* const pOn = FindClash(aCity); pOn && pOn->Fight.IsOn() && cIsOutdoors && someone.IsSoldier && !someone.IsDead && !someone.IsLetGo && !someone.IsLed && someone.Side < BattleSide::All().size() &&
            Flat(someone.At, {static_cast<float>(ground.Middle.X), static_cast<float>(ground.Middle.Y), 0.f}) < ground.Reach)
        {
            uint8_t as = someone.Side;
            const auto cOwns = m_war.HolderOf(aCity);
            const uint8_t cAttacks = pOn->Fight.GetRules().Attacks;
            if (cOwns && (as == *cOwns || m_war.GetRelation(as, *cOwns) == War::Relation::kAlly))
                as = *cOwns;
            else if (m_war.GetRelation(as, cAttacks) == War::Relation::kAlly)
                as = cAttacks;
            view.Extras.push_back({as, someone.At});
        }
        if (cIsOutdoors && std::any_of(view.Players.begin(), view.Players.end(), [&](const Battle::Player& acPlayer) { return acPlayer.IsOutdoors && Flat(acPlayer.At, someone.At) < kAround; }))
            ++view.Others;
        if (const auto it = people.find(someone.Form); it != people.end())
        {
            Battle::Dweller& dweller = view.People[it->second];
            dweller.IsHere = true;
            dweller.IsDead = dweller.IsDead || someone.IsDead;
            dweller.IsOutdoors = cIsOutdoors;
            dweller.IsInside = someone.Cell && someone.Cell == IdOf(ground.Inside);
            dweller.At = someone.At;
        }
    }
    return view;
}

void BattleService::Begin(uint8_t aCity) noexcept
{
    const BattleGround& ground = BattleGround::Of(aCity);
    const auto [cAttackers, cDefenders] = m_war.CountLeft(aCity, std::max(uSiege.value_as<uint32_t>(), 1u));
    War::City& city = m_war.At(aCity);
    city.Fight.reset();
    Clash& clash = m_clashes[aCity] = Clash{};
    clash.City = aCity;

    uint32_t captains = 0;
    std::vector<Clash::Leader> lords;
    Battle::Rules rules;
    // Whose fight it is goes by the players who are there: the holder's player defends, a player whose side's army stands there
    // attacks, whoever gave the order. Only with no such player does it go by the army
    rules.AreWeAttacking = [&] {
        const auto cOwner = m_war.HolderOf(aCity);
        for (const Watcher& player : m_players)
        {
            const int cSide = SideHere(player, aCity);
            if (cSide < 0 || !IsAround(player, aCity))
                continue;
            if (cOwner && *cOwner == cSide)
                return false;
            for (const War::Army& army : m_war.GetArmies())
            {
                if (army.To == aCity && army.Is == War::State::kSiege && (army.For == cSide || army.Side == cSide))
                    return true;
            }
        }
        for (const War::Army& army : m_war.GetArmies())
        {
            if (army.To == aCity && army.Is == War::State::kSiege && army.IsFriend)
                return true;
        }
        return false;
    }();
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
        else if (army.Walk.IsOn() && !rules.Flank && rules.From)
        {
            constexpr double kOtherSide = 2500.;
            const BattleRoad& road = army.Walk.GetRoad();
            const auto cPlace = road.At(std::max(0., road.GetLength() - kLastBit));
            if (std::hypot(cPlace.X - rules.From->X, cPlace.Y - rules.From->Y) > kOtherSide)
                rules.Flank = Battle::Spot{cPlace.X, cPlace.Y, cPlace.Z};
        }
        clash.Attackers.push_back({army.Side, rules.AreWeAttacking ? BattleSide::kFriend : BattleSide::kRaider, army.Left.value_or(army.Walk.GetAlive())});
        if (const uint32_t cRiders = army.Walk.CountUnseenRiders())
            clash.Mounts[army.Side] += cRiders;
        captains += army.Walk.CountCaptains();
        if (army.Walk.HasLord())
            lords.push_back({BattleSide::kLord, Battle::Side::kAttacker, 1, 0., army.Side});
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

    rules.IsSplit = captains >= 2 || rules.Flank;
    rules.ArePeopleIn = rules.AreWeAttacking && m_war.MindAt(aCity, rules.Attacks).People != War::Mind::Folk::kSpare;
    clash.Leaders = std::vector<Clash::Leader>{Clash::Leader{BattleSide::kCaptain, Battle::Side::kAttacker, captains}, Clash::Leader{BattleSide::kCaptain, Battle::Side::kDefender, cDefenders < kNeedCaptain ? 0 : std::max((cDefenders + BattleSide::kPlatoon / 2) / BattleSide::kPlatoon, 1u)}};
    clash.Leaders.insert(clash.Leaders.begin() + 1, lords.begin(), lords.end());

    rules.IsByHand = m_war.IsByHand(aCity);
    if (rules.IsByHand)
    {
        rules.Patience = 60.;
        clash.Leaders.clear();
    }
    rules.Attackers = rules.IsByHand ? 0u : std::max(cAttackers, 1u);
    rules.AttackersAtOnce = std::max(uRaidersAtOnce.value_as<uint32_t>(), rules.PerGroup);
    rules.Defenders = std::max(cDefenders - std::min(cDefenders, m_war.VolunteersOf(aCity)), 1u); // those have a body of their own
    rules.DefendersAtOnce = std::max(rules.DefendersAtOnce, rules.AreWeAttacking ? rules.AttackersAtOnce / 2 : 0u);
    rules.Movable = uMostMoving.value_as<uint32_t>();
    rules.SmallGroups = 0;
    for (const auto& [side, riders] : clash.Mounts)
        rules.SmallGroups += riders;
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
        const auto it = city.People.find(KeyOf(IdOf(ground.People[i])));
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
        spdlog::info("Battle: they stop fighting at {}, there is peace", BattleGround::Of(aClash.City).cpName);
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
    if (FightOn(aClash))
        aClash.Fight.StayOn(Now());
    const auto cOrders = aClash.Fight.Tick(Now(), view);
    if (const auto cTooMany = aClash.Fight.GetTooMany(view); !cTooMany.empty())
    {
        spdlog::info("Battle: {} soldiers too many at {}, taken away", cTooMany.size(), BattleGround::Of(aClash.City).cpName);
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
                // A lord belongs to his own, a captain is of whoever is there first
                const auto it = std::find_if(shares.begin(), shares.end(), [&](const Share& acShare) { return cLeader->second < 0 || acShare.Side == cLeader->second; });
                const Share& share = it == shares.end() ? shares.front() : *it;
                soldiers.emplace_back(BattleSide::IdOf(share.Side, share.Is, static_cast<uint8_t>(cLeader->first | (cRoll % 2 ? BattleSide::kBetter : 0)), m_war.GearOf(share.Side)), false);
                continue;
            }
            const auto [cSide, cRole] = PickSide(shares);
            uint8_t kind = KindOf(cRoll, cSide, aClash.City, order.Which == Battle::Side::kAttacker);
            // The first ones ride, where there's land to ride on, and shoot from up there
            const auto cMounts = order.Which == Battle::Side::kAttacker && !order.IsInCity ? aClash.Mounts.find(cSide) : aClash.Mounts.end();
            const bool cRides = cMounts != aClash.Mounts.end() && cMounts->second;
            if (cRides)
            {
                --cMounts->second;
                kind = static_cast<uint8_t>(BattleSide::kSword | (cRoll % 2 ? BattleSide::kBetter : 0));
            }
            soldiers.emplace_back(BattleSide::IdOf(cSide, cRole, kind, m_war.GearOf(cSide)), cRides);
        }
        BringIn(order.PlayerId, order.At, order.IsInCity ? WorldOf(aClash.City) : IdOf(kSkyrim, kTamriel), TagOf(aClash.City, order.Which), soldiers);
    }
    if (aClash.Fight.IsOn())
    {
        WatchWhoYields(aClash, view);
        SeizePeople(aClash, view);
        Conjure(aClash);
    }
    m_war.SetLeft(aClash.City, aClash.Fight.GetLeft(Battle::Side::kAttacker));
    if (const auto& raised = aClash.Fight.GetPoles(); (aClash.Fight.IsOn() || aClash.Fight.IsOver()) && !raised.empty())
    {
        CreditFlags(aClash, raised);
        // Which of the attackers stands at a flag that has just gone up. Players count for the side they fight for
        const auto cWere = m_war.FlagsAt(aClash.City);
        const auto cSpots = BattleMuster::FlagsAt(aClash.City, m_war.CountFlags(aClash.City));
        for (size_t i = 0; i < raised.size() && i < cWere.size() && i < cSpots.size(); ++i)
        {
            if (raised[i].Side == cWere[i].Side || raised[i].Side != aClash.Fight.GetRules().Attacks)
                continue;
            const Battle::Spot cAt{static_cast<float>(cSpots[i].X), static_cast<float>(cSpots[i].Y), static_cast<float>(cSpots[i].Z)};
            const float cReach = BattleMuster::ReachOf(cSpots, i);
            std::map<uint8_t, uint32_t> there;
            for (const Someone& someone : m_everybody)
            {
                if (someone.IsSoldier && !someone.IsDead && !someone.IsConjured && someone.Side < BattleSide::All().size() && CityOf(someone) == aClash.City && !IsDefender(someone.Tag) && Flat(someone.At, cAt) < cReach && std::abs(someone.At.Z - cAt.Z) < 2800.f)
                    ++there[someone.Side];
            }
            for (const Watcher& player : m_players)
            {
                if (const int cSide = SideHere(player, aClash.City); cSide >= 0 && Flat(player.At, cAt) < cReach && std::abs(player.At.Z - cAt.Z) < 2800.f)
                    ++there[static_cast<uint8_t>(cSide)];
            }
            if (!there.empty())
                m_war.SetRaiser(aClash.City, i, std::max_element(there.begin(), there.end(), [](const auto& acOne, const auto& acOther) { return acOne.second < acOther.second; })->first);
        }
        if (!aClash.Fight.IsOn()) // with the last one the battle is over, and it counts like the others
            m_war.CountLastPoints(aClash.City, raised);
    }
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
std::optional<std::pair<uint8_t, int>> BattleService::NextLeader(Clash& aClash, Battle::Side aSide) const noexcept
{
    for (Clash::Leader& leader : aClash.Leaders)
    {
        if (leader.Which != aSide || !leader.Left || Now() < leader.Next)
            continue;
        const auto cStanding = std::count_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acSomeone) {
            const bool cIsOne = leader.Kind == BattleSide::kLord ? acSomeone.Kind == BattleSide::kLord && acSomeone.Side == leader.Of : BattleSide::IsCaptain(acSomeone.Kind);
            return cIsOne && acSomeone.IsSoldier && !acSomeone.IsDead && CityOf(acSomeone) == aClash.City && IsDefender(acSomeone.Tag) == (aSide == Battle::Side::kDefender) && !aClash.Before.count(acSomeone.Id);
        });
        if (cStanding >= leader.Left)
            continue;
        leader.Next = Now() + kLeaderComes;
        return std::pair{leader.Kind, leader.Of};
    }
    return std::nullopt;
}

uint8_t BattleService::KindOf(uint32_t aRoll, uint8_t aSide, uint8_t aCity, bool aAttacks) const noexcept
{
    BattleSide::Mix cMix = m_war.MixOf(aSide, aCity, aAttacks);
    if (aAttacks && std::any_of(cMix.begin(), cMix.end(), [&](const uint8_t& acOne) { return acOne && &acOne != &cMix[WarMix::kHorse]; }))
        cMix[WarMix::kHorse] = 0; // those come on their horses, the others not
    if (!WarMix::IsEmpty(cMix))
        return BattleSide::KindOf(aRoll, cMix, static_cast<float>(m_war.BetterOf(aSide)));
    return aRoll % BattleSide::kBattalion < BattleSide::kElites ? BattleSide::EliteOf(aRoll / BattleSide::kBattalion) : BattleSide::KindOf(aRoll, BattleSide::All()[aSide].HasMages, static_cast<float>(m_war.BetterOf(aSide)));
}

// The rules of it are WarConjure's. The game of whoever calls brings them in, and from then on everybody sees the same one
void BattleService::Conjure(Clash& aClash) noexcept
{
    constexpr double kComesIn = 12.; // seconds, then that didn't work
    constexpr float kFoundAt = 900.f, kSeesFoe = 3500.f;
    if (!bRaiseDead)
        return;
    const auto cWasCut = [](const auto& acWho) {
        if constexpr (requires { acWho.Cuts; })
            return acWho.Cuts != 0;
        else
            return false;
    };
    const auto cNumberOf = [](uint8_t aKind) {
        const uint8_t cKind = aKind & ~BattleSide::kBetter;
        return cKind >= BattleSide::kHealer ? 6 + (cKind - BattleSide::kHealer) : cKind == BattleSide::kEliteBow || cKind == BattleSide::kElite ? 5 : static_cast<int>(cKind);
    };
    const float cNow = static_cast<float>(Now());
    std::vector<WarConjure::Living> living;
    std::vector<WarConjure::Fallen> fallen;
    std::map<uint32_t, const Someone*> who;
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || CityOf(someone) != aClash.City || aClash.Before.count(someone.Id))
            continue;
        who.emplace(someone.Id, &someone);
        const auto cIs = BattleSide::WhoIs(someone.Base);
        const uint8_t cArmy = IsDefender(someone.Tag);
        if (someone.IsDead)
        {
            const double cSince = Now() - aClash.DiedAt.emplace(someone.Id, Now()).first->second;
            const auto* pCharacter = m_world.try_get<CharacterComponent>(static_cast<entt::entity>(someone.Id));
            const bool cIsMan = cIs && !someone.IsConjured && !BattleSide::IsCaptain(someone.Kind) && someone.Kind != BattleSide::kLord;
            fallen.push_back({someone.Id, cIs ? cIs->Side : uint8_t{0xFF}, someone.At.X, someone.At.Y, static_cast<float>(cSince), cIsMan, pCharacter && cWasCut(*pCharacter)});
            continue;
        }
        if (someone.IsConjured && !aClash.Conjures.IsMade(someone.Id))
        {
            // He's there: whose is he
            auto best = aClash.Calls.end();
            for (auto it = aClash.Calls.begin(); it != aClash.Calls.end(); ++it)
            {
                if (it->Base == someone.Base && it->Army == cArmy && Flat(it->At, someone.At) < (best == aClash.Calls.end() ? kFoundAt : Flat(best->At, someone.At)))
                    best = it;
            }
            if (best == aClash.Calls.end())
                continue;
            aClash.Conjures.Made(best->Caller, someone.Id, best->Army, cNow);
            aClash.Calls.erase(best);
        }
        WarConjure::Living one{someone.Id, cIs ? cIs->Side : uint8_t{0xFF}, cArmy, WarConjure::Power::kNone, someone.At.X, someone.At.Y, false};
        if (cIs && !someone.IsConjured && !BattleSide::IsCaptain(someone.Kind) && someone.Kind != BattleSide::kLord)
            one.Can = WarBalance::PowerOf(cIs->Side, cNumberOf(cIs->Kind));
        living.push_back(one);
    }
    for (WarConjure::Living& one : living)
    {
        if (one.Can == WarConjure::Power::kNone)
            continue;
        one.SeesEnemy = std::any_of(living.begin(), living.end(), [&](const WarConjure::Living& acOther) { return acOther.Army != one.Army && std::hypot(acOther.X - one.X, acOther.Y - one.Y) < kSeesFoe; }) ||
                        (one.Army == static_cast<uint8_t>(aClash.Fight.GetRules().GetEnemy() == Battle::Side::kDefender) && std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return Flat(acPlayer.At, {one.X, one.Y, 0.f}) < kSeesFoe; }));
    }
    for (auto it = aClash.Calls.begin(); it != aClash.Calls.end();)
    {
        if (Now() < it->Until)
        {
            ++it;
            continue;
        }
        aClash.Conjures.Failed(it->Caller);
        it = aClash.Calls.erase(it);
    }
    for (const WarConjure::Order& order : aClash.Conjures.Update(cNow, living, fallen))
    {
        const auto cCaller = who.find(order.Caller), cTarget = who.find(order.Target);
        if (order.Do == WarConjure::Order::kCrumble)
        {
            if (cTarget != who.end())
                TakeAway(order.Target);
            continue;
        }
        if (cCaller == who.end())
            continue;
        const Someone& caller = *cCaller->second;
        const bool cDefends = IsDefender(caller.Tag);
        const auto cHis = BattleSide::WhoIs(caller.Base);
        Clash::Asked call{caller.Id, 0, static_cast<uint8_t>(cDefends), caller.At, Now() + kComesIn};
        if (order.Do == WarConjure::Order::kSummon)
        {
            call.Base = WarBalance::kSummoned[order.Creature ? 1 : 0];
            call.At.X += 130.f;
            call.At.Y += 60.f;
        }
        else
        {
            const auto cMan = cTarget == who.end() || !cHis ? std::nullopt : BattleSide::WhoIs(cTarget->second->Base);
            if (!cMan)
            {
                aClash.Conjures.Failed(caller.Id);
                continue;
            }
            // The same man, but whom he fights now is up to who got him up
            call.Base = BattleSide::IdOf(cMan->Side, cHis->Is, cMan->Kind, cMan->Gear);
            call.At = cTarget->second->At;
            TakeAway(order.Target);
        }
        call.At.Z += 15.f;
        aClash.Calls.push_back(call);
        GameId tag = TagOf(aClash.City, cDefends ? Battle::Side::kDefender : Battle::Side::kAttacker);
        tag.BaseId |= kConjuredBit;
        spdlog::info("Battle: {:X} {} at {}", caller.Id, order.Do == WarConjure::Order::kSummon ? "calls a creature" : "gets a dead man up", BattleGround::Of(aClash.City).cpName);
        BringIn(caller.OwnerId, call.At, caller.World, tag, {{call.Base, false}});
    }
}

// Their side has paid for them already, and they count at the place. With a battle around they come out of the door behind that flag
void BattleService::Burst() noexcept
{
    for (const War::Burst& burst : m_war.TakeBursts())
    {
        const auto it = BattleGround::Has(burst.Place) ? m_clashes.find(static_cast<uint8_t>(burst.Place)) : m_clashes.end();
        if (it == m_clashes.end() || !it->second.Fight.IsOn() || !burst.Men)
            continue;
        Clash& clash = it->second;
        const auto cFlags = BattleMuster::FlagsAt(burst.Place, m_war.CountFlags(burst.Place));
        if (burst.Flag >= cFlags.size() || clash.Defenders.empty())
            continue;
        const Battle::Spot cFlag{static_cast<float>(cFlags[burst.Flag].X), static_cast<float>(cFlags[burst.Flag].Y), static_cast<float>(cFlags[burst.Flag].Z)};
        Battle::Spot at = cFlag;
        float least = 6000.f;
        for (const BattleMuster& post : BattleMuster::All())
        {
            for (const BattleMuster::Door& door : post.Doors)
            {
                const Battle::Spot cDoor{static_cast<float>(door.At.X), static_cast<float>(door.At.Y), static_cast<float>(door.At.Z)};
                if (post.Hold == burst.Place && Flat(cDoor, cFlag) < least)
                    least = Flat(cDoor, cFlag), at = cDoor;
            }
        }
        const Watcher* pHost = nullptr;
        for (const Watcher& player : m_players)
        {
            if (player.World == WorldOf(clash.City) && Answers(player.Id) && (!pHost || Flat(player.At, at) < Flat(pHost->At, at)))
                pHost = &player;
        }
        clash.Fight.Join(Battle::Side::kDefender, burst.Men);
        clash.Defenders.front().Count += burst.Men;
        if (!pHost || Flat(pHost->At, at) > kAround)
            continue; // then they come as all the others do
        std::vector<std::pair<uint32_t, bool>> soldiers;
        for (uint32_t i = 0; i < burst.Men; ++i)
            soldiers.emplace_back(BattleSide::IdOf(burst.Side, clash.Defenders.front().Is, KindOf(static_cast<uint32_t>(m_random()), burst.Side, clash.City, false), m_war.GearOf(burst.Side)), false);
        BringIn(pHost->Id, at, WorldOf(clash.City), TagOf(clash.City, Battle::Side::kDefender), soldiers);
        spdlog::info("Battle: {} come out of a barracks at {} to throw the others out", burst.Men, BattleGround::Of(clash.City).cpName);
    }
}

void BattleService::WatchHouses() noexcept
{
#if __has_include(<Services/RuinService.h>)
    const auto& ruins = m_world.ctx().at<RuinService>();
    for (const BattleMuster& post : BattleMuster::All())
    {
        if (post.Hold < BattleRoad::kPlaces)
            m_war.SetBarracks(post.Hold, ruins.GetBarracksShare(post.Hold));
    }
#endif
}

void BattleService::Finish(Clash& aClash) noexcept
{
    const uint32_t cSaved = aClash.Fight.Count(Battle::Fate::kSaved), cLost = aClash.Fight.Count(Battle::Fate::kDead);
    const bool cIsOurAttack = aClash.Fight.GetRules().AreWeAttacking;
    const auto cState = aClash.Fight.GetState();
    const BattleGround& ground = BattleGround::Of(aClash.City);
    uint32_t attackers = aClash.Fight.GetLeft(Battle::Side::kAttacker), defenders = aClash.Fight.GetLeft(Battle::Side::kDefender) + aClash.Fight.Count(Battle::Fate::kFights);
    static constexpr const char* s_ends[] = {"won", "lost", "left"};
    spdlog::info("Battle: {} is {} after {:.0f} s, {} saved, {} dead, {} attackers and {} defenders left", ground.cpName, s_ends[static_cast<size_t>(cState) - static_cast<size_t>(Battle::State::kWon)], Now() - aClash.Began, cSaved, cLost, attackers, defenders);
    aClash.Ended = Now();
    std::string fell;
    for (size_t i = 0; i < aClash.Fight.GetPeople().size(); ++i)
    {
        if (aClash.Fight.GetPeople()[i] == Battle::Fate::kDead)
            fell += "\t" + KeyOf(IdOf(ground.People[i]));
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
    const std::vector<Stood> cStood = WhoStood(aClash); // while it still belongs to who had it
    if (aClash.Fight.GetRules().IsByHand && m_war.IsByHand(aClash.City))
    {
        if (cState == Battle::State::kLeft || (cState == Battle::State::kWon) != cIsOurAttack)
        {
            m_war.LeaveByHand(aClash.City);
            if (cState != Battle::State::kLeft)
                CreditPlace(aClash.City, cStood, false);
            JudgePeople(aClash, false);
            for (const Watcher& player : m_players)
            {
                if (IsAround(player, aClash.City) && SideHere(player, aClash.City) == aClash.Fight.GetRules().Attacks)
                    TellPlatoonOwner(player, fmt::format("The attack on {} is over, it stays with {}.", ground.cpName, BattleSide::All()[aClash.Fight.GetRules().Owns].cpName));
            }
            return;
        }
    }
    if (cState == Battle::State::kLeft && !IsAnyoneAround(aClash.City)) // everybody has gone in the middle of it: they go on without them
    {
        m_war.Resume(aClash.City, attackers, defenders);
        JudgePeople(aClash, false);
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
    CreditPlace(aClash.City, cStood, hasFallen);
    Judge(aClash.City, hasFallen);
    JudgePeople(aClash, hasFallen);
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
    const BattleGround& ground = BattleGround::Of(aCity);
    std::uniform_real_distribution<float> luck(0.f, 1.f);
    std::string fell;
    uint32_t dead = 0;
    for (const auto& person : ground.People)
    {
        if (person.IsChild || m_war.GetCaptives().Find(KeyOf(IdOf(person))) || luck(m_random) >= (cFight.Ends.HasFallen ? kDiesInCity : kDiesInRaid) || !m_world.GetWorldMemoryService().KillFar(PluginOf(person), person.Id, false, false, true))
            continue;
        ++dead;
        fell += "\t" + KeyOf(IdOf(person));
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
    for (const auto& [place, hasFallen] : m_war.TakeStormed())
    {
        std::uniform_real_distribution<float> luck(0.f, 1.f);
        uint32_t dead = 0;
        for (const auto& person : BattleGround::Of(place).People)
            dead += !person.IsChild && luck(m_random) < (hasFallen ? kDiesInVillage : kDiesInRaid) && m_world.GetWorldMemoryService().KillFar(PluginOf(person), person.Id, false, false, true);
        if (dead)
            spdlog::info("Battle: {} {} without any player, {} people died", BattleGround::Of(place).cpName, hasFallen ? "has fallen" : "has held", dead);
    }
    for (size_t place = BattleRoad::kVillages; place < BattleRoad::kPlaces; ++place)
    {
        const War::City* pTown = m_war.TownAt(place);
        m_owners.resize(BattleRoad::kPlaces, 0xFF);
        const uint8_t cBefore = pTown ? std::exchange(m_owners[place], pTown->Owner) : uint8_t{0xFF};
        if (cBefore == 0xFF || cBefore == pTown->Owner || m_war.IsTaken(place))
            continue;
        uint32_t back = 0;
        for (const BattleGround::Watchman& man : BattleGround::WatchOf(place).Men)
        {
            std::string plugin = man.cpMod ? man.cpMod : kSkyrim;
            std::transform(plugin.begin(), plugin.end(), plugin.begin(), [](unsigned char aLetter) { return static_cast<char>(std::tolower(aLetter)); });
            back += m_world.GetWorldMemoryService().BringBack(plugin, man.Id);
        }
        if (back)
            spdlog::info("Battle: {} of the guards of {} who had died come back", back, BattleGround::Of(place).cpName);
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

bool BattleService::HasWatch(uint8_t aPlace) const noexcept
{
    if (!BattleGround::Has(aPlace) || !m_war.TownAt(aPlace))
        return false;
    return m_war.IsTaken(aPlace) || m_war.At(aPlace).Again >= 1. || (WatchOf(aPlace) && m_war.HasVillages() && m_war.At(aPlace).Guards >= 1.);
}

// The game has a few guards in many of the villages and at some farms, and the towns of the city mods and the settlements bring theirs.
// Everywhere else four soldiers of whoever has it keep watch. The Dragonborn's farm has his own people
uint32_t BattleService::WatchOf(uint8_t aPlace) const noexcept
{
    constexpr uint32_t cWatch = 4;
    return aPlace < BattleRoad::kVillages || aPlace == BattleRoad::kSeat ? 0u : cWatch - std::min(cWatch, BattleGround::WatchOf(aPlace).AtOnce);
}

void BattleService::KeepGarrison(uint8_t aCity) noexcept
{
    const Clash* pClash = FindClash(aCity);
    const bool cIsTaken = m_war.IsTaken(aCity);
    const auto cAgain = static_cast<uint32_t>(m_war.At(aCity).Again);
    if (!HasWatch(aCity) || (pClash && (pClash->Fight.IsOn() || Now() - pClash->Ended < kRaidersLeave)) || !IsAnyoneAround(aCity))
        return;
    const Battle::View cView = Look(aCity);
    const BattleGround& ground = BattleGround::Of(aCity);
    bool isInside = cView.IsCityOpen;
    for (const auto& player : cView.Players)
        isInside = isInside || player.IsInCity;
    // Nobody can see into a closed city from outside, there are only two pairs in front of the gate
    // Where the city's own people still stand, only the extra guards come. A city that was taken has its garrison doubled
    const uint32_t cAtOnce = isInside ? uGarrison.value_as<uint32_t>() : 4u;
    const uint32_t cUsual = std::min(WatchOf(aCity), static_cast<uint32_t>(m_war.At(aCity).Guards));
    const uint32_t cMost = cIsTaken ? std::min(cAtOnce * (cAgain ? 2 : 1), static_cast<uint32_t>(m_war.At(aCity).Guards) + cAgain) : std::min(cAtOnce, cAgain + cUsual);
    const auto cOrder = m_garrisons[aCity].Garrison(ground, cMost, Now(), cView);
    if (!cOrder)
        return;
    const uint8_t cOwner = m_war.At(aCity).Owner;
    std::vector<std::pair<uint32_t, bool>> soldiers;
    for (const uint32_t cRoll : cOrder->Fighters)
        soldiers.emplace_back(BattleSide::IdOf(cOwner, BattleSide::kHolder, KindOf(cRoll, cOwner, aCity, false), m_war.GearOf(cOwner)), false);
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
    const BattleGround& ground = BattleGround::Of(pClash->City);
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
    aNotify.AttackersMind = static_cast<uint8_t>(m_war.MindAt(pClash->City, fight.GetRules().Attacks).Pack() | (m_war.HasLost(fight.GetRules().Attacks, pClash->City) ? 0x40 : 0)); // 0x40: it was theirs
    aNotify.DefendersMind = m_war.MindAt(pClash->City, m_war.At(pClash->City).Owner).Pack();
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
// The commanders of the player's side, as soon as the War Table knows them
template <class TTable> TiltedPhoques::Vector<NotifyBattle::Captain> CaptainsFor(const TTable& acTable, int aSide) noexcept
{
    TiltedPhoques::Vector<NotifyBattle::Captain> all;
    if constexpr (requires { acTable.CaptainsOf(uint8_t{}); })
    {
        for (const auto& captain : aSide < 0 ? decltype(acTable.CaptainsOf(uint8_t{})){} : acTable.CaptainsOf(static_cast<uint8_t>(aSide)))
        {
            if (all.size() < 100)
                all.push_back({static_cast<uint8_t>(captain.Is), static_cast<uint8_t>(std::min<size_t>(captain.To, 0xFF)), static_cast<int32_t>(std::lround(captain.X)), static_cast<int32_t>(std::lround(captain.Y)), captain.Men, captain.Account.c_str()});
        }
    }
    return all;
}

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
    constexpr double kCountsEvery = 2., kTellsGold = 60.; // whoever dies is gone from the map at once, gold comes in all the time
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
    const bool cAreNew = owners != m_worthOwners || !m_worthVersion;
    const auto cCities = m_cityWorth, cSides = m_sideWorth;
    m_worthOwners = std::move(owners);
    m_worthAt = Now();
    const auto& grounds = BattleGround::All();
    const bool cHasBarracks = m_war.GetRules().Posts.IsOn;
    m_cityWorth.assign(grounds.size(), {});
    m_sideWorth.assign(BattleSide::All().size(), {});
    for (size_t i = 0; i < grounds.size(); ++i)
    {
        NotifyBattle::Worth& worth = m_cityWorth[i];
        const Captives& captives = m_war.GetCaptives();
        worth.Captives = captives.CountAt(i);
        worth.People = m_war.PeopleOf(i) + captives.CountSettled(i) + captives.CountSlaves(i); // who is there: the living, see CountLiving, and the slaves who work beside them (31/12/2026)
        worth.PeopleMost = m_war.PeopleMost(i) + captives.CountSettled(i);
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
            worth.Soldiers = m_war.MenAt(i); // as the War Table counts them
            worth.MostSoldiers = m_war.MostMenAt(static_cast<uint8_t>(i));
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
        worth.People = m_war.PeopleOf(place) + captives.CountSettled(place) + captives.CountSlaves(place);
        worth.PeopleMost = m_war.PeopleMost(place) + captives.CountSettled(place);
        worth.Soldiers = m_war.MenAt(place);
        worth.MostSoldiers = m_war.MostMenAt(static_cast<uint8_t>(place));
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
        m_sideWorth[army.Side].Soldiers += army.Left.value_or(army.Walk.GetAlive());
    // The war takes the dead of a battle with players off when it's over, the map doesn't wait for that
    for (const auto& [city, clash] : m_clashes)
    {
        const uint32_t cStood = m_war.CountDefenders(city), cStand = m_war.MenAt(city);
        uint32_t& all = m_sideWorth[m_war.At(city).Owner].Soldiers;
        all -= std::min(all, cStood - std::min(cStood, cStand));
    }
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
    if (cAreNew || cCities != m_cityWorth || cSides != m_sideWorth || Now() - m_worthTold >= kTellsGold)
    {
        ++m_worthVersion;
        m_worthTold = Now();
    }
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
        // Who stands where nobody of them looks is unknown, and so is who goes there
        const int cMine = m_table.SideOf(acPlayer.Account);
        const auto cHolds = m_war.HolderOf(city);
        const auto cMiddle = War::MiddleOf(city);
        if (bFogOfWar && !cKnowsIt && !(cMine >= 0 && cHolds && (IsFriendly(static_cast<uint8_t>(cMine), *cHolds) || m_seeing.IsOpen(static_cast<uint8_t>(cMine), *cHolds) || (cMiddle && m_seeing.Sees(static_cast<uint8_t>(cMine), cMiddle->X, cMiddle->Y)))) &&
            std::none_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) { return acArmy.To == city && acArmy.Why == War::Purpose::kAttack && acArmy.Is <= War::State::kSiege && acArmy.Told.count(acPlayer.Name) && MayKnow(cMine, acArmy); }))
        {
            fights.emplace_back().City = static_cast<uint8_t>(city);
            continue;
        }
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

// The powers of the war: who casts one now. Only where a player can see it
void BattleService::CallPowers() noexcept
{
    constexpr float kSeen = 8000.f;
    std::vector<WarPowers::Man> men;
    for (const Someone& someone : m_everybody)
    {
        if (!someone.IsSoldier || someone.IsDead || someone.IsConjured || someone.Side >= WarBalance::kSides)
            continue;
        const auto cWho = BattleSide::WhoIs(someone.Base);
        if (!cWho)
            continue;
        WarPowers::Man man;
        man.Id = someone.Id;
        man.Side = someone.Side;
        man.X = someone.At.X;
        man.Y = someone.At.Y;
        man.World = (someone.World ? someone.World : someone.Cell).LogFormat();
        if (const auto cCity = CityOf(someone))
            man.Fight = static_cast<uint8_t>(*cCity);
        man.Defends = IsDefender(someone.Tag);
        const auto cKind = static_cast<uint8_t>(someone.Kind & ~BattleSide::kBetter);
        man.IsLord = cWho->Is >= BattleSide::kRuler || someone.Kind == BattleSide::kLord;
        if (!man.IsLord)
        {
            man.IsCommander = cKind == BattleSide::kCaptain;
            man.IsSpecial = cKind == BattleSide::kSpecial || cKind == BattleSide::kOther;
            man.IsElite = cKind == BattleSide::kElite || cKind == BattleSide::kEliteBow;
            man.IsRanged = cKind == BattleSide::kBow || cKind == BattleSide::kSword || cKind == BattleSide::kMage || cKind == BattleSide::kEliteBow;
        }
        if (man.Side == WarPowers::kMercySide)
        {
            if (const auto* pValues = m_world.try_get<ActorValuesComponent>(static_cast<entt::entity>(someone.Id)))
            {
                const auto cNow = pValues->CurrentActorValues.ActorValuesList.find(24); // health
                const auto cMax = pValues->CurrentActorValues.ActorMaxValuesList.find(24);
                if (cNow != pValues->CurrentActorValues.ActorValuesList.end() && cMax != pValues->CurrentActorValues.ActorMaxValuesList.end() && cMax->second > 0.f)
                    man.Health = std::clamp(cNow->second / cMax->second, 0.f, 1.f);
            }
        }
        men.push_back(man);
    }
    const auto cAreEnemies = [&](const WarPowers::Man& acOne, const WarPowers::Man& acOther) {
        return acOne.Side != acOther.Side && (m_war.GetRelation(acOne.Side, acOther.Side) == War::Relation::kEnemy || (acOne.Fight != 0xFF && acOne.Fight == acOther.Fight && acOne.Defends != acOther.Defends));
    };
    const auto cIsSeen = [&](const WarPowers::Man& acMan) {
        return std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return (acPlayer.World ? acPlayer.World : acPlayer.Cell).LogFormat() == acMan.World && std::hypot(acPlayer.Here.X - acMan.X, acPlayer.Here.Y - acMan.Y) < kSeen; });
    };
    m_casts.Update(Now(), men, cAreEnemies, cIsSeen);
}

void BattleService::OnPower(const PacketEvent<RequestSquad>& acMessage) noexcept
{
    if (const uint8_t cWhat = acMessage.Packet.What; bBattles && (cWhat == RequestSquad::kOutpost || cWhat == RequestSquad::kMend))
    {
        const auto cAsks = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == acMessage.pPlayer; });
        if (cAsks != m_players.end())
            cWhat == RequestSquad::kOutpost ? OnBuildOutpost(*cAsks) : OnRepair(*cAsks);
        return;
    }
    if (acMessage.Packet.What != RequestSquad::kPower || !bBattles)
        return;
    Player& player = *acMessage.pPlayer;
    const auto cBody = player.GetCharacter();
    if (!cBody || !m_world.valid(*cBody))
        return;
    const auto cSay = [&](const std::string& acText) {
        NotifyChatMessageBroadcast chat{};
        chat.MessageType = kSystemMessage;
        chat.PlayerName = "Orders";
        chat.ChatMessage = acText.c_str();
        player.Send(chat);
    };
    const std::string cAccount = m_world.GetWorldStoreService().AccountOf(&player);
    const int cSide = m_table.SideOf(cAccount);
    if (cSide < 0 || cSide >= static_cast<int>(WarBalance::kSides))
        return cSay("Only a commander of a side has a power.");
    const auto cWatcher = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acOne) { return acOne.pPlayer == &player; });
    if (cWatcher == m_players.end())
        return;
    const char* pName = WarBalance::kPower[cSide].Name;
    const uint64_t cWorld = (cWatcher->World ? cWatcher->World : cWatcher->Cell).LogFormat();
    double wait = 0.;
    if (!m_casts.Ask(Now(), static_cast<uint32_t>(entt::to_integral(*cBody)), static_cast<uint8_t>(cSide), m_table.PlatoonOf(cAccount) >= WarRanks::kMany, cWatcher->Here.X, cWatcher->Here.Y, cWorld, wait))
        return cSay(std::string(pName) + " is ready again in " + std::to_string(static_cast<int>(std::ceil(wait))) + " s.");
    cSay(std::string(pName) + "!");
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
    SeeLeaders();
    SeeThreats();
    WatchStandings();
    TickGuests();
    WatchVoiced();
    ForgetNumbers();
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
            if (const uint32_t cCommander = notify.Titles.size() < 40 && someone.World == player.World && Flat(someone.At, player.At) < kAround ? CommanderOf(someone) : 0u)
            {
                const uint32_t cNumber = CalledNumberOf(player.Account, someone); // whoever they have called shows it
                notify.Titles.push_back({someone.Id, (cNumber ? fmt::format("{}. {}", cNumber, m_war.OfficerName(cCommander)) : std::string(m_war.OfficerName(cCommander))).c_str()});
            }
            else if (notify.Soldiers.size() < 250 && someone.IsSoldier && !someone.IsDead && !someone.IsPlayer && !someone.IsConjured && someone.Side < SoldierNames::kSides && someone.Kind != BattleSide::kLord &&
                     someone.Tag.ModId != NotifySpawnEnemies::kCaptiveTag && someone.World == player.World && Flat(someone.At, player.At) < kAround)
            {
                if (const auto cNumber = NumberOfSoldier(someone))
                    notify.Soldiers.push_back({someone.Id, *cNumber});
            }
            if (someone.IsConjured && !someone.IsDead && someone.World == player.World && Flat(someone.At, player.At) < kAround && notify.Conjures.size() < 60)
                notify.Conjures.push_back({someone.Id, IsDefender(someone.Tag), someone.Base == WarBalance::kSummoned[0] ? uint8_t{NotifyBattle::Conjured::kAtronach} : someone.Base == WarBalance::kSummoned[1] ? uint8_t{NotifyBattle::Conjured::kGhost} : uint8_t{NotifyBattle::Conjured::kRaised}});
        }
        const int cHis = m_table.SideOf(player.Account);
        notify.Commands = cHis < 0 ? uint8_t{0xFF} : static_cast<uint8_t>(cHis);
        const uint64_t cHisWorld = (player.World ? player.World : player.Cell).LogFormat();
        for (const WarPowers::Cast& cast : m_casts.GetCasts())
        {
            if (notify.Casts.size() < 40 && cast.World == cHisWorld && std::hypot(cast.X - player.Here.X, cast.Y - player.Here.Y) < kAround + cast.Reach())
                notify.Casts.push_back({cast.Number, cast.Caster, cast.Side, static_cast<uint8_t>(cast.Flags | (cast.Side == notify.Commands ? WarPowers::kYours : 0)), static_cast<int32_t>(cast.X), static_cast<int32_t>(cast.Y)});
        }
        const auto cIsClose = [&](uint32_t aBody) {
            return std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acOther) { return acOther.pPlayer && acOther.pPlayer->GetCharacter() == static_cast<entt::entity>(aBody) && acOther.World == player.World && Flat(acOther.Here, player.Here) < kAround; });
        };
        for (const PlayerChecks::Call& call : m_checks.GetCalls())
        {
            if (cIsClose(call.Player))
                notify.Checks.push_back({call.Number, call.Player, call.Side, static_cast<uint8_t>(call.Is)});
        }
        for (const auto& [guard, side] : m_keyGuards)
            notify.Hunts.push_back({guard, side});
        TellCries(notify, player);
        TellWhoServes(notify, player);
        TellHeads(notify, player);
        for (const PlayerChecks::Hunt& hunt : m_checks.GetHunts())
        {
            // A checkpoint of his hosts or their friends lets a guest pass
            const bool cIsGuest = std::any_of(m_players.begin(), m_players.end(), [&](const Watcher& acOne) {
                const Guest* pGuest = acOne.pPlayer && acOne.pPlayer->GetCharacter() && static_cast<uint32_t>(*acOne.pPlayer->GetCharacter()) == hunt.Player ? HostedOf(acOne.Account) : nullptr;
                return pGuest && IsSparing(hunt.Side, pGuest->Side);
            });
            if (!cIsGuest && cIsClose(hunt.Player))
                notify.Hunts.push_back({hunt.Player, hunt.Side});
        }
        for (uint8_t column = 0; column < NotifyBattle::Army::kColumns; ++column)
        {
            const auto& escort = player.Escort[column];
            const War::Army* pArmy = escort ? m_war.Find(*escort) : nullptr;
            if (pArmy && pArmy->Is == War::State::kMarch)
            {
                notify.Armies.push_back({pArmy->Side, column, static_cast<uint8_t>(pArmy->From), static_cast<uint8_t>(pArmy->To), pArmy->Walk.GetAlive(), {}, pArmy->Walk.IsHalting(), {pArmy->Via.begin(), pArmy->Via.end()}});
                if (War::ClimbOf(*pArmy)) // on the footpath up to a watchtower
                {
                    notify.Armies.back().From = notify.Armies.back().To;
                    notify.Armies.back().Via = {BattleRoad::kSpur, static_cast<uint8_t>((pArmy->Spur - 1) * 2 + (pArmy->IsDown ? 1 : 0))};
                    if (pArmy->Spur == War::kInCave)
                    {
                        const std::vector<uint8_t> cVia = BattleRoad::CaveVia(pArmy->Cave, pArmy->CaveFoot, pArmy->IsDown);
                        notify.Armies.back().Via = {cVia.begin(), cVia.end()};
                    }
                }
            }
            if (pArmy && pArmy->Is == War::State::kMarch && !m_patrols.Find(*escort))
                TellRows(notify.Armies.back(), *escort);
            // Their commander stays outside of the cave, crouched by its mouth, and looks down to the road
            if (pArmy && pArmy->Is == War::State::kMarch && pArmy->Walk.IsIn() && pArmy->Walk.GetLookout() && War::ClimbOf(*pArmy))
            {
                const BattleRoad& path = pArmy->Walk.GetRoad();
                const double cWay = std::max(path.GetLength() - kLurksBack, 0.);
                const auto cAt = path.At(cWay), cMouth = path.At(path.GetLength());
                const float cX = cMouth.X - cAt.X, cY = cMouth.Y - cAt.Y, cLength = std::max(std::hypot(cX, cY), 1.f);
                const float cSpotX = cAt.X + cY / cLength * kLurksAside, cSpotY = cAt.Y - cX / cLength * kLurksAside;
                NotifyBattle::Army& told = notify.Armies.back();
                told.Halts = true;
                told.Lurks = pArmy->Walk.GetLookout();
                told.Height = static_cast<int32_t>(cAt.Z);
                told.Turn = static_cast<int32_t>(std::lround(std::atan2(pArmy->CaveFoot.X - cSpotX, pArmy->CaveFoot.Y - cSpotY) * 1000.f));
                told.Rows = {{told.Lurks, static_cast<int32_t>(cSpotX), static_cast<int32_t>(cSpotY)}};
            }
            if (const Patrols::Patrol* pPatrol = escort ? m_patrols.Find(*escort) : nullptr; pPatrol && pPatrol->Walk.IsOn() && pPatrol->Spur)
                notify.Armies.push_back({pPatrol->Side, column, static_cast<uint8_t>(pPatrol->City), static_cast<uint8_t>(pPatrol->City), pPatrol->Walk.GetAlive(), {}, pPatrol->Walk.IsHalting(), {BattleRoad::kSpur, static_cast<uint8_t>((pPatrol->Spur - 1) * 2 + (pPatrol->IsDown ? 1 : 0))}});
            else if (pPatrol && pPatrol->Walk.IsOn())
                notify.Armies.push_back({pPatrol->Side, column, static_cast<uint8_t>(pPatrol->IsBack ? pPatrol->To : pPatrol->City), static_cast<uint8_t>(pPatrol->IsBack ? pPatrol->City : pPatrol->To), pPatrol->Walk.GetAlive(), {}, pPatrol->Walk.IsHalting()});
            else if (const Musters::Crowd* pCrowd = escort ? m_musters.Find(*escort) : nullptr; pCrowd && pCrowd->Walk.IsOn())
                notify.Armies.push_back({pCrowd->Side, column, static_cast<uint8_t>(pCrowd->GetFrom()), static_cast<uint8_t>(pCrowd->GetTo()), pCrowd->Walk.GetAlive(), {}, false, {pCrowd->Via.begin(), pCrowd->Via.end()}});
            else if (column < NotifyBattle::Army::kMore || !pArmy || pArmy->Is != War::State::kMarch)
                continue;
            // Scouts and couriers run (2/1/2027)
            if (const Patrols::Patrol* pRuns = escort ? m_patrols.Find(*escort) : nullptr; pRuns && pRuns->Walk.IsOn())
                notify.Armies.back().Runs = pRuns->IsScout || pRuns->Brings || Patrols::IsCourier(*pRuns);
            for (const Someone& someone : m_everybody)
            {
                if (someone.IsSoldier && !someone.IsDead && IsMarcher(someone.Tag) && ArmyIdOf(someone.Tag) == *escort)
                    notify.Armies.back().Members.push_back(someone.Id);
            }
        }
        notify.Sworn = static_cast<uint8_t>(m_table.SideOf(player.Account)); // 0xFF for nobody
        for (const WarAsks::Mark& mark : m_war.Asks().MarksOf(player.Account))
            notify.Calls.push_back({mark.Id, static_cast<uint8_t>(mark.Is), static_cast<uint8_t>(mark.Now), mark.Side, static_cast<uint8_t>(mark.Place), mark.Seconds, mark.By.c_str()});
        TellGoals(notify, player);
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
            if (army.Why != War::Purpose::kAttack || army.Is > War::State::kSiege || !army.Told.count(player.Name) || !MayKnow(cHis, army))
                continue;
            notify.Threats.push_back({static_cast<uint8_t>(army.To), army.Side, static_cast<uint32_t>(m_war.TimeOf(army))});
            if (army.Is == War::State::kSiege && army.To < BattleGround::All().size())
                notify.Contested |= static_cast<uint16_t>(1u << army.To);
        }
        for (const auto& [city, clash] : m_clashes)
        {
            if (clash.Fight.IsOn() && city < BattleGround::All().size() && clash.Told.count(player.Id))
                notify.Contested |= static_cast<uint16_t>(1u << city);
        }
        // The way every army has come and where it goes, for everybody until the ways are known to work (29/12), then only the own side's
        for (const War::Army& army : m_war.GetArmies())
        {
            if (army.Why != War::Purpose::kAttack || army.Is == War::State::kLost)
                continue;
            // Of the others only what was told of them, or what a spy finds out where they are. Whoever is only seen is a dot on the map
            if (const auto cHead = army.Walk.IsOn() ? army.Walk.Head() : std::nullopt; bFogOfWar && !(cHis >= 0 && (IsFriendly(static_cast<uint8_t>(cHis), army.Side) || m_seeing.IsOpen(static_cast<uint8_t>(cHis), army.Side))) && GuestOf(player.Account) != army.Side && !(army.Told.count(player.Name) && (cHis < 0 || !cHead ? MayKnow(cHis, army) : m_seeing.Sees(static_cast<uint8_t>(cHis), cHead->X, cHead->Y))) &&
                                                                                       !(cHis >= 0 && cHead && (m_seeing.IsSpied(static_cast<uint8_t>(cHis), TerritoryAt(cHead->X, cHead->Y)) || m_seeing.Overlooks(static_cast<uint8_t>(cHis), cHead->X, cHead->Y))))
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

        notify.Carriers = CarriersFor(player);
        notify.Leaders = LeadersFor(player);
        notify.Away = m_leadersAway;
        notify.Captains = CaptainsFor(m_table, m_table.SideOf(player.Account));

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
            for (auto& call : aFrom.Calls)
                call.Seconds = 0;
            for (auto& goal : aFrom.Goals)
                goal.Men = 0;
            for (auto& carrier : aFrom.Carriers)
                carrier.Seconds = 0;
            for (auto& leader : aFrom.Leaders)
                leader.X = leader.Y = 0, leader.Minutes = 0;
            for (auto& captain : aFrom.Captains)
                captain.X = captain.Y = 0;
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
                if (who.second == player.Account || (who.second == player.Name && !m_standings.count({who.first, player.Account})))
                    notify.Standings.push_back({who.first, value});
            }
        }
        if (std::exchange(told.Worth, m_worthVersion) != m_worthVersion || told.WorthFor != cHis || told.WorthOpen != (cHis >= 0 ? m_seeing.OpenTo(static_cast<uint8_t>(cHis)) : 0) || !notify.Relations.empty())
        {
            notify.CityWorth = m_cityWorth;
            notify.SideWorth = m_sideWorth;
            notify.Treasury = m_treasury;
            notify.Wishes = m_wishes;
            told.WorthFor = cHis;
            told.WorthOpen = cHis >= 0 ? m_seeing.OpenTo(static_cast<uint8_t>(cHis)) : 0;
            HideWorth(notify, cHis);
        }
        told.Last = cWhatMatters(notify);
        told.At = Now();
        player.pPlayer->Send(notify);
    }
}

bool BattleService::MayKnow(int aSide, const War::Army& acArmy) const noexcept
{
    if (!bFogOfWar || aSide < 0)
        return true; // whoever serves nobody knows what they were told
    const auto cMine = static_cast<uint8_t>(aSide);
    const auto cHolder = acArmy.To < BattleRoad::kPlaces ? m_war.HolderOf(acArmy.To) : std::nullopt;
    if (IsFriendly(cMine, acArmy.Side) || m_seeing.IsOpen(cMine, acArmy.Side) || (cHolder && IsFriendly(cMine, *cHolder)))
        return true;
    const auto cAt = m_war.SpotOf(acArmy);
    return cAt && m_seeing.Sees(cMine, cAt->X, cAt->Y);
}

// Gold, soldiers and plans of the others stay with them. How many people live somewhere is known to everybody
void BattleService::HideWorth(NotifyBattle& aNotify, int aSide) const noexcept
{
    if (!bFogOfWar)
        return;
    const auto cIsOurs = [&](size_t aOther) { return aSide >= 0 && aOther < BattleSide::All().size() && (IsFriendly(static_cast<uint8_t>(aSide), static_cast<uint8_t>(aOther)) || m_seeing.IsOpen(static_cast<uint8_t>(aSide), static_cast<uint8_t>(aOther))); };
    const auto cHide = [](NotifyBattle::Worth& aWorth) { aWorth.Captives = aWorth.GoldPerDay = aWorth.SoldiersPerDay = aWorth.Soldiers = aWorth.MostSoldiers = aWorth.Gear = 0; };
    for (size_t i = 0; i < aNotify.CityWorth.size(); ++i)
    {
        const auto cHolder = m_war.HolderOf(i < BattleGround::All().size() ? i : BattleRoad::kVillages + i - BattleGround::All().size());
        if (!cHolder || !cIsOurs(*cHolder))
            cHide(aNotify.CityWorth[i]);
    }
    for (size_t i = 0; i < aNotify.SideWorth.size(); ++i)
    {
        if (!cIsOurs(i))
            cHide(aNotify.SideWorth[i]);
    }
    for (size_t i = 0; i < aNotify.Treasury.size(); ++i)
    {
        if (!cIsOurs(i))
            aNotify.Treasury[i] = 0;
    }
    aNotify.Wishes.erase(std::remove_if(aNotify.Wishes.begin(), aNotify.Wishes.end(), [&](const NotifyBattle::Wish& acWish) { return !cIsOurs(acWish.Side); }), aNotify.Wishes.end());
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
        if (!m_war.HolderOf(place) || War::PartOf(place) != place)
            continue; // the pillars of the whole are enough
        // capture65: rings show only where war is declared: stormed, a battle on, or their own side's attack on the way
        const int cDeclares = m_table.SideOf(acPlayer.Account);
        const Clash* const pNow = FindClash(static_cast<uint8_t>(place));
        if (!(pNow && pNow->Fight.IsOn()) && !m_war.IsStormed(place) &&
            std::none_of(m_war.GetArmies().begin(), m_war.GetArmies().end(), [&](const War::Army& acArmy) {
                return acArmy.To == place && acArmy.Why == War::Purpose::kAttack && acArmy.Is <= War::State::kSiege && static_cast<int>(acArmy.Side) == cDeclares;
            }))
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
        const Clash* pClash = cIsFar ? nullptr : FindClash(static_cast<uint8_t>(place));
        const auto cHeads = [&](size_t aFlag, bool aTakes) {
            const auto& heads = pClash->Fight.GetAtFlags();
            return aFlag < heads.size() ? static_cast<uint8_t>(std::min(aTakes ? heads[aFlag].first : heads[aFlag].second, 250u)) : uint8_t{0};
        };
        pClash = pClash && pClash->Fight.IsOn() ? pClash : nullptr;
        for (size_t i = 0; i < cPoles.size() && i < cSpots.size(); ++i)
            flags.push_back({static_cast<uint8_t>(place), static_cast<uint8_t>(i), static_cast<uint8_t>(cPoles.size()), cPoles[i].Side, cPoles[i].Raises, static_cast<uint8_t>(std::clamp(cPoles[i].Up, 0., 1.) * 100.), pClash ? cHeads(i, true) : uint8_t{0}, pClash ? cHeads(i, false) : uint8_t{0}});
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
    m_world.ctx().at<ExecutionService>().Report(aFacts);
    for (const char* cpAble : {"army", "sends", "joins", "relates", "arms", "patrols", "deals", "covenant"})
        aFacts.emplace(cpAble, "1");
    if (m_war.GetRules().Posts.IsOn)
        aFacts.emplace("barracks", "1"); // the Dragonborn says where his soldiers come out
    TellHarm(aFacts);
    const auto& sides = BattleSide::All();
    if (m_war.GetRules().Diplomacy && m_war.GetTreasury().IsOn())
    {
        static constexpr const char* s_states[] = {"rides", "waits", "yes", "no", "lost"};
        aFacts.emplace("tributes", "1");
        aFacts.emplace("calm", fmt::format("{:.0f}", m_war.QuietFor()));
        std::set<uint32_t> polls;
        for (uint8_t one = 0; one < sides.size(); ++one)
        {
            for (const War::Poll& poll : m_war.PollsOf(one))
            {
                if (!polls.insert(poll.Id).second)
                    continue;
                std::string votes;
                for (const uint8_t who : poll.With)
                {
                    const auto cVote = poll.Cast.find(who);
                    votes += (votes.empty() ? "" : ",") + std::string(sides[who].cpKey) + ":" + (cVote == poll.Cast.end() ? std::string("-") : std::to_string(cVote->second));
                }
                aFacts.emplace("poll", fmt::format("{}\t{}\t{}\t{}\t{}\t{:.0f}\t{}\t{}", poll.Id, poll.IsWorld ? "world" : "treaty", sides[poll.By].cpKey, poll.IsWorld ? poll.Camps : poll.Days, !poll.IsOver ? "open" : poll.Passed ? "passed" : "failed", poll.Seconds, votes, poll.How));
            }
            for (uint8_t other = one + 1; other < sides.size(); ++other)
            {
                if (const double cHours = m_war.TreatyWith(one, other); cHours > 0.)
                    aFacts.emplace("treaty", fmt::format("{}\t{}\t{:.0f}", sides[one].cpKey, sides[other].cpKey, cHours));
            }
        }
        for (const War::Campaign& campaign : m_war.GetCampaigns())
        {
            std::array<std::string, 2> with;
            for (size_t camp = 0; camp < with.size(); ++camp)
            {
                for (const uint8_t who : campaign.With[camp])
                    with[camp] += (with[camp].empty() ? "" : ",") + std::string(sides[who].cpKey);
            }
            aFacts.emplace("campaign", fmt::format("{}\t{}\t{}\t{}\t{}\t{}\t{}", campaign.Id, sides[campaign.Lead[0]].cpKey, sides[campaign.Lead[1]].cpKey, campaign.IsOn ? "fights" : "asks", with[0].empty() ? "-" : with[0], with[1].empty() ? "-" : with[1], campaign.Why));
        }
        for (uint8_t one = 0; one < sides.size(); ++one)
        {
            const War::Voice cVoice = m_war.SpeakerOf(one);
            aFacts.emplace("speaker", fmt::format("{}\t{}\t{}\t{:.2f}", sides[one].cpKey, cVoice == War::Voice::kLeader ? "leader" : cVoice == War::Voice::kSecond ? "second" : "nobody", m_war.SpeakerName(one), m_war.DespairOf(one)));
            for (const War::Demand& demand : m_war.DemandsOf(one))
            {
                if (demand.From == one && demand.IsCall)
                    aFacts.emplace("call", fmt::format("{}\t{}\t{}\t{}\t{}\t{:.0f}\t{}\t{}\t{:.0f}\t{}\t{}", demand.Id, sides[demand.From].cpKey, sides[demand.To].cpKey, sides[demand.Against].cpKey, demand.ToDefend ? "defend" : "attack", demand.Gold, demand.HasLeader ? "leader" : "envoy", s_states[demand.Is], demand.Seconds, demand.Place < BattleRoad::kPlaces ? War::NameOf(demand.Place) : "-", demand.Answer));
                else if (demand.From == one)
                    aFacts.emplace("demand", fmt::format("{}\t{}\t{}\t{}\t{}\t{}\t{}\t{:.0f}\t{}\t{}", demand.Id, sides[demand.From].cpKey, sides[demand.To].cpKey, demand.Percent, demand.IsOffer ? "offer" : "demand", demand.HasLeader ? "leader" : "envoy", s_states[demand.Is], demand.Seconds, demand.Place < BattleRoad::kPlaces ? War::NameOf(demand.Place) : "-", demand.Answer));
            }
            for (const War::Tie& tie : m_war.TiesOf(one))
            {
                if (tie.WePay)
                    aFacts.emplace("levy", fmt::format("{}\t{}\t{}\t{}", sides[one].cpKey, sides[tie.Other].cpKey, tie.WePay, tie.WeMust ? "tribute" : "tax"));
                if (tie.Other < one)
                    continue;
                if (tie.Against >= 0)
                    aFacts.emplace("together", fmt::format("{}\t{}\t{}", sides[one].cpKey, sides[tie.Other].cpKey, sides[tie.Against].cpKey));
                for (size_t i = 0; i < tie.Why.size() && i < 3; ++i)
                    aFacts.emplace("deed", fmt::format("{}\t{}\t{:.0f}\t{:.0f}\t{}", sides[one].cpKey, sides[tie.Other].cpKey, tie.Why[i].By, tie.Why[i].Hours, tie.Why[i].Why));
            }
        }
    }
    const auto& calendar = m_world.GetCalendarService();
    const double cToday = calendar.HasDate() ? calendar.GetDaysPassed() : 0., cDays = std::max(calendar.GetTimeScale(), 1.f) / 86400.;
    aFacts.emplace("saw", "1"); // which sides see which army: npcfront.py, soldiers who are asked about attacks
    for (const War::Army& army : m_war.GetArmies())
    {
        Battle::Spot at{};
        if (army.Walk.IsOn())
        {
            const auto cPlace = army.Walk.GetRoad().At(army.Walk.GetWay());
            at = {cPlace.X, cPlace.Y, cPlace.Z};
        }
        else if (BattleGround::Has(army.To))
            at = {static_cast<float>(BattleGround::Of(army.To).Middle.X), static_cast<float>(BattleGround::Of(army.To).Middle.Y), static_cast<float>(BattleGround::Of(army.To).Middle.Z)};
        const double cTime = m_war.TimeOf(army);
        aFacts.emplace("army", fmt::format("{}\t{}\t{}\t{}\t{:.0f}\t{:.0f}\t{:.0f}\t{:.2f}\t{:.4f}\t{}\t{}\t{}\t{}", army.Id, sides[army.Side].cpKey, War::NameOf(army.To), NameOf(army.Is), at.X, at.Y, at.Z, cTime / 60., cTime * cDays, army.Left.value_or(army.Walk.GetAlive()),
                                           army.To < BattleGround::All().size() && m_war.At(army.To).Warned >= 0. ? 1 : 0, NameOf(army.Why), army.From < BattleGround::All().size() ? War::NameOf(army.From) : ""));
        std::string saw;
        for (uint8_t one = 0; one < sides.size(); ++one)
        {
            if (m_seeing.Sees(one, at.X, at.Y) || m_seeing.IsSpied(one, TerritoryAt(at.X, at.Y)))
                saw += (saw.empty() ? "" : ",") + std::string(sides[one].cpKey);
        }
        if (!saw.empty())
            aFacts.emplace("saw", fmt::format("{}\t{}", army.Id, saw));
    }
    for (uint8_t i = 0; i < BattleGround::All().size(); ++i)
    {
        const War::City& city = m_war.At(i);
        const BattleGround& ground = BattleGround::Of(i);
        aFacts.emplace("city", fmt::format("{}\t{}\t{:.0f}\t{}", ground.cpName, sides[city.Owner].cpKey, 100. * city.Guards / std::max(m_war.GetRules().Guards, 1u), sides[ground.Side].cpKey));
        if (!city.Ruler || !m_war.IsTaken(i))
            continue;
        const bool cIsNeeded = std::any_of(ground.Jarls.begin(), ground.Jarls.end(), [&](uint32_t aId) { return m_world.GetWorldStoreService().IsInQuest(IdOf(kSkyrim, aId)); });
        aFacts.emplace("ruler", fmt::format("{}\t{}\t{}\t{}\t{}", ground.cpName, sides[city.Owner].cpKey, *city.Ruler, KeyOf(IdOf(kPlugin, BattleSide::RefOf(city.Owner, *city.Ruler))), cIsNeeded ? 1 : 0));
    }
    for (uint8_t i = 0; i < BattleLeader::All().size(); ++i) // where he is, so that he can be met there
    {
        static constexpr const char* kStates[]{"sits", "travels", "army", "dead", "held"};
        const War::Seat cSeat = m_war.LeaderAt(i);
        const auto cIs = static_cast<size_t>(cSeat.Is);
        aFacts.emplace("leader", fmt::format("{}\t{}\t{}\t{}\t{}\t{}", sides[i].cpKey, KeyOf(IdOf(BattleLeader::All()[i].cpPlugin, BattleLeader::All()[i].Id)), BattleLeader::All()[i].cpName, cSeat.Place < BattleRoad::kPlaces ? War::NameOf(cSeat.Place) : "-", cIs < std::size(kStates) ? kStates[cIs] : "sits", cIs != 0 && cSeat.To < BattleRoad::kPlaces ? War::NameOf(cSeat.To) : "-"));
    }
    for (const War::Arrest& arrest : m_war.GetArrests())
    {
        const Captives::Captive* pCaptive = m_war.GetCaptives().Find(arrest.Key);
        if (pCaptive && pCaptive->City < BattleGround::All().size())
            aFacts.emplace("arrest", fmt::format("{}\t{}\t{}\t{}\t{}\t{}\t{}", BattleGround::Of(arrest.City).cpName, sides[arrest.Side].cpKey, arrest.Number, arrest.Key, arrest.Heir, BattleGround::Of(pCaptive->City).cpName, sides[pCaptive->Holder].cpKey));
    }
    for (uint8_t one = 0; one < sides.size(); ++one)
    {
        const War::Camp& camp = m_war.GetCamps()[one];
        aFacts.emplace("side", fmt::format("{}\t{:.0f}\t{}\t{}\t{}\t{}", sides[one].cpKey, std::floor(camp.Fighters), m_war.MusterOf(one), camp.IsAwake ? 1 : 0, camp.IsStanding ? 1 : 0, camp.Goal ? War::NameOf(*camp.Goal) : "-"));
        for (uint8_t other = one + 1; other < sides.size(); ++other)
        {
            const bool cHasTruce = m_war.HasSworn(one, other);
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
                aFacts.emplace("regard", fmt::format("{}\t{}\t{:.0f}\t{}\t{}", sides[one].cpKey, sides[other].cpKey, m_war.GetFeelings(one, other), m_war.HasSworn(one, other) ? "truce" : War::NameOf(m_war.GetRelation(one, other)), other < m_sideWorth.size() ? m_sideWorth[other].People : 0));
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
        if (number >= Patrols::kRiders)
            continue; // the helper knows only its own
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
    // Leaders who were called to the War Table: whose, by whom, where, seconds until they are there, and how long they stay then
    for (const WarTable::Guest& guest : m_table.GuestsOf())
        aFacts.emplace("guest", fmt::format("{}\t@{}\t{}\t{:.0f}\t{:.0f}", sides[guest.Side].cpKey, guest.Account, War::NameOf(guest.Place), std::max(0., guest.Seconds), guest.Stays));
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
    // Letters written at the War Table wait a minute for the leader's own answer (npcreply.py). Report is only asked for a helper
    aFacts.emplace("letters", "1");
    for (const std::string& letter : m_table.OpenLetters(m_war))
        aFacts.emplace("letter", letter);
    ReportCaptives(aFacts);
    for (const auto& [number, deal] : m_war.GetDeals())
    {
        static constexpr const char* s_steps[] = {"trains", "marches", "won", "lost", "off"};
        aFacts.emplace("dealt", fmt::format("{}\t{}\t{:.0f}\t{}\t{}\t{}\t{}\t{}", number, s_steps[static_cast<size_t>(deal.Is)], std::floor(m_war.ReadyOf(deal.Side)), deal.Soldiers, deal.ArmyId, deal.WasThere ? 1 : 0, deal.HasFought ? 1 : 0, deal.WhyNot));
    }
    ReportLeaders(aFacts);
    aFacts.emplace("oaths", "1");
    for (const auto& [what, line] : m_table.OathFacts(m_war))
        aFacts.emplace(what, line);
    // Who sits in the war councils and whom they'd follow. The last field is the body a commander stands there with, by the key NpcTalkService gives it
    {
        std::map<std::string, std::string> bodies;
        [&](auto& aService) {
            if constexpr (requires { aService.CommanderOf(entt::entity{}); })
            {
                for (const entt::entity who : m_world.view<CharacterComponent>())
                {
                    uint32_t number = 0;
                    if (const auto cNumber = aService.CommanderOf(who); cNumber)
                    {
                        if constexpr (requires { *cNumber; })
                            number = static_cast<uint32_t>(*cNumber);
                        else
                            number = static_cast<uint32_t>(cNumber);
                    }
                    if (number)
                        bodies["c" + std::to_string(number)] = fmt::format("temp{:x}", World::ToInteger(who));
                }
            }
        }(*this);
        aFacts.emplace("plots", "1");
        for (const std::string& line : m_table.CouncilFacts(m_war)) // "commander" or "told", a tab, the rest. A commander's line ends with the empty body
        {
            const size_t cTab = line.find('\t'), cEnd = line.find('\t', cTab + 1);
            if (cTab == std::string::npos || cEnd == std::string::npos)
                continue;
            const auto cBody = line.ends_with('\t') ? bodies.find(line.substr(cTab + 1, cEnd - cTab - 1)) : bodies.end();
            aFacts.emplace(line.substr(0, cTab), line.substr(cTab + 1) + (cBody == bodies.end() ? std::string{} : cBody->second));
        }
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

namespace
{
// The kinds of men the helper knows, as numbers of BattleSide::Mix. -1: as it comes
int WordKind(const std::string& acWord) noexcept
{
    return acWord == "infantry" ? 1 : acWord == "guards" ? 0 : acWord == "archers" ? 3 : acWord == "mages" ? 4 : -1;
}
} // namespace

// For npchive.py, npcally.py and npcfetch.py
void BattleService::ReportLeaders(Facts& aFacts) noexcept
{
    const auto& sides = BattleSide::All();
    for (const char* cpAble : {"hive", "trains", "fetch"})
        aFacts.emplace(cpAble, "1");
    const double cHours = std::max(m_world.GetCalendarService().GetTimeScale(), 1.f) / 3600.;
    for (const War::Decision& decision : m_war.GetDecisions())
    {
        aFacts.emplace("decided", fmt::format("{}\t{}\t{}\t{}\t{}\t{}\t{:.2f}", sides[decision.Side].cpKey, decision.cpWhat, War::NameOf(decision.Target), decision.From < BattleRoad::kPlaces ? War::NameOf(decision.From) : "-", decision.Men, m_war.MoodOf(decision.Side),
                                              decision.Seconds < 0. ? -1. : decision.Seconds * cHours));
    }
    for (const char* cpKind : {"infantry", "guards", "archers", "mages", "any"})
    {
        double sum = 0.;
        uint32_t count = 0;
        for (uint8_t side = 0; side < sides.size(); ++side)
        {
            const double cPrice = m_war.PriceOfKind(side, static_cast<uint8_t>(std::max(WordKind(cpKind), 0)));
            sum += cPrice;
            count += cPrice > 0.;
        }
        if (count)
            aFacts.emplace("price", fmt::format("{}\t{:.0f}", cpKind, std::max(1., sum / count)));
    }
    for (auto& [number, fetched] : m_fetched)
    {
        if (fetched.State == "going")
        {
            const auto it = m_war.GetIssued().find(fetched.Order);
            if (it == m_war.GetIssued().end() || it->second.Status == War::Status::kLost)
                fetched.State = "failed";
            else if (const War::Army* pArmy = it->second.Army ? m_war.Find(it->second.Army) : nullptr)
                fetched.State = "coming", fetched.Men = pArmy->Walk.GetAlive();
            else if (it->second.Status == War::Status::kDone)
                fetched.State = "coming", fetched.Men = it->second.Cmd.Count;
        }
        aFacts.emplace("fetched", fmt::format("{}\t{}\t{}", number, fetched.State, fetched.Men));
    }
}

bool BattleService::HearOfLeaders(const std::vector<std::string>& acLine) noexcept
{
    const std::string& what = acLine[0];
    if (what != "mind" && what != "train" && what != "fetch")
        return false;
    const auto cPlaceOf = [&](size_t aField) -> std::optional<size_t> {
        const size_t cPlace = War::FindPlace(acLine[aField]);
        return cPlace < BattleRoad::kPlaces ? std::optional<size_t>(cPlace) : std::nullopt;
    };
    const auto cValueOf = [&](size_t aField) { return std::strtod(acLine[aField].c_str(), nullptr); };
    if (what == "mind") // side, losses, fear, revenge, trust, loyal people, places lost, who harmed them, the place they want back, the weakest
    {
        War::Heart heart;
        heart.Losses = static_cast<uint32_t>(std::clamp(cValueOf(2), 0., 10000.));
        heart.Fear = cValueOf(3);
        heart.Revenge = cValueOf(4);
        heart.Trust = cValueOf(5);
        heart.Wants = cPlaceOf(9);
        heart.Weak = cPlaceOf(10);
        m_war.SetHeart(static_cast<uint8_t>(BattleSide::Find(acLine[1])), heart);
        return true;
    }
    const auto cNumber = static_cast<uint32_t>(std::strtoul(acLine[1].c_str(), nullptr, 10));
    if (what == "fetch") // number, player, who goes, the place to defend, the one to fetch from
    {
        if (m_fetched.count(cNumber))
            return true;
        std::string why = "nobody knows that place";
        const auto cTo = cPlaceOf(4), cFrom = cPlaceOf(5);
        const uint32_t cOrder = cTo && cFrom ? m_war.Fetch(*cTo, *cFrom, why) : 0;
        m_fetched[cNumber] = {cOrder, cOrder ? "going" : "failed", 0};
        while (m_fetched.size() > 60)
            m_fetched.erase(m_fetched.begin());
        spdlog::info("Battle: {} asked for men from {} for {}: {}", acLine[2], acLine[5], acLine[4], cOrder ? "somebody goes" : why);
        SaveIn(5.);
        return true;
    }
    // train: number, side, seat, kind, how many (0: from now on mostly these), who asked
    auto& answers = m_answers["trained"];
    if (answers.count(cNumber))
        return true;
    const auto cSide = static_cast<uint8_t>(BattleSide::Find(acLine[2]));
    const auto cCount = static_cast<uint32_t>(std::clamp(cValueOf(5), 0., 50.));
    const int cKind = WordKind(acLine[4]);
    std::string why;
    const auto cSeat = cPlaceOf(3);
    const bool cIsDone = cSide >= BattleSide::All().size() ? false : cCount ? m_war.TrainMore(cSide, cKind, cCount, why) : m_war.WishMix(cSide, cSeat ? *cSeat : m_war.SeatOf(cSide), cKind, why);
    std::replace(why.begin(), why.end(), '\t', ' ');
    answers[cNumber] = std::string(cIsDone ? "\tyes\t" : "\tno\t") + why;
    while (answers.size() > kAnswers)
        answers.erase(answers.begin());
    spdlog::info("Battle: the leader of {} was asked in person by {} for {} {}: {}", acLine[2], acLine[6], cCount ? std::to_string(cCount) : std::string("mostly"), acLine[4], cIsDone ? "done" : why);
    SaveIn(5.);
    return true;
}

bool BattleService::Hear(const std::vector<std::string>& acLine) noexcept
{
    if (m_world.ctx().at<ExecutionService>().Hear(acLine))
        return true;
    static const std::map<std::string, size_t> s_fields{{"mind", 11}, {"train", 7}, {"fetch", 6}, {"alarm", 3}, {"rally", 4}, {"told", 3}, {"calm", 3}, {"send", 6}, {"join", 7}, {"relate", 5}, {"arm", 5}, {"rest", 3}, {"oath", 7}, {"tribute", 6}, {"paytax", 6}, {"sendgold", 6}, {"askfor", 6}, {"askjoin", 6}, {"answered", 5}, {"sway", 7}, {"keep", 5}, {"reply", 9}, {"rulerdead", 3}, {"courier", 3}, {"deal", 7}, {"dealoff", 2}, {"taxes", 4}, {"gift", 4}, {"yields", 4}, {"spares", 4}, {"frees", 4}, {"lets", 4}, {"hands", 7}, {"mayTake", 2}, {"wheretold", 3}, {"sentence", 7}, {"name", 4}, {"envoyed", 3}, {"propose", 5}, {"standing", 5}, {"guards", 4}, {"barracks", 7}, {"fallen", 1}, {"mend", 2}};
    const auto cFields = acLine.empty() ? s_fields.end() : s_fields.find(acLine[0]);
    if (cFields == s_fields.end() || !bBattles || !m_isLoaded || ((acLine[0] == "arm" || acLine[0] == "gift") && (acLine.size() < 3 || BattleSide::Find(acLine[2]) >= BattleSide::All().size())))
        return false; // the Dragonborn arms people and gives them things too
    if (acLine.size() < cFields->second)
        return true;
    const std::string& what = acLine[0];
    if (HearOfLeaders(acLine))
        return true;
    if (what == "wheretold")
    {
        HearTold(acLine[1], acLine[2]);
        return true;
    }
    if (what == "reply")
    {
        std::vector<std::string> fields(acLine.begin() + 1, acLine.end());
        fields.resize(9); // the words at the end may be empty
        m_table.HearReply(m_war, fields);
        return true;
    }
    if (what == "yields" || what == "spares" || what == "frees" || what == "lets" || what == "hands" || what == "mayTake")
    {
        HearOfCaptives(acLine);
        return true;
    }
    if (what == "sentence")
    {
        HearSentence(acLine);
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
    if (what == "oath")
    {
        // number, side, body, bond, @login, asks or swears. It comes until an "oathed" names the number
        m_table.Oath(m_war, cNumber, BattleSide::Find(acLine[2]), acLine[3], Lower(acLine[5].substr(acLine[5].starts_with('@'))), acLine[6] == "swears");
        return true;
    }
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
    if (what == "sway" || what == "keep")
    {
        // number, commander, gold, what they name for it, bond, @login. Or number, commander, bond, @login. The line comes until its number is answered
        if (cIsAnswered("swayed"))
            return true;
        const std::string cWho = Lower(acLine.back().substr(acLine.back().starts_with('@')));
        const int cBond = static_cast<int>(std::clamp(std::strtol(acLine[acLine.size() - 2].c_str(), nullptr, 10), -100l, 100l));
        const std::string cAll = what == "keep" ? m_table.KeepTalk(m_war, cNumber, acLine[2], cBond, cWho)
                                                : m_table.Sway(m_war, cNumber, acLine[2], static_cast<uint32_t>(std::min(std::strtoul(acLine[3].c_str(), nullptr, 10), 1000000ul)), acLine[4], cBond, cWho);
        // It names itself and the number, both are added when it's told
        const size_t cText = cAll.find('\t', cAll.find('\t') + 1);
        cAnswer("swayed", cText == std::string::npos ? std::string("\t\t\tnothing\t") : cAll.substr(cText));
        return true;
    }
    if (what == "tribute" || what == "paytax" || what == "sendgold" || what == "askfor" || what == "askjoin" || what == "answered")
    {
        // number, the side the player speaks for (or the demand), the other side (or yes and no), how much, @login
        if (cIsAnswered("treated"))
            return true;
        const std::string cWho = Lower(acLine.back().substr(acLine.back().starts_with('@')));
        const int cHis = m_table.SideOf(cWho);
        std::string why;
        bool isDone = false;
        if (what == "answered")
        {
            const auto cDemand = static_cast<uint32_t>(std::strtoul(acLine[2].c_str(), nullptr, 10));
            const auto cAll = cHis >= 0 ? m_war.DemandsOf(static_cast<uint8_t>(cHis)) : std::vector<War::Demand>{};
            if (std::any_of(cAll.begin(), cAll.end(), [&](const War::Demand& acDemand) { return acDemand.Id == cDemand && acDemand.To == cHis; }))
                isDone = m_war.AnswerDemand(cDemand, acLine[3] == "yes", cWho, why);
            else
                why = "that isn't for you to answer";
        }
        else if (const uint8_t cSide = cSideOf(2), cOther = cSideOf(3); cSide >= cSides || cOther >= cSides || cHis != cSide)
            why = "you don't speak for them";
        else
        {
            const auto cMuch = static_cast<double>(std::min(std::strtoul(acLine[4].c_str(), nullptr, 10), 1000000ul));
            if (what == "tribute")
                isDone = m_war.DemandInPerson(cSide, cOther, static_cast<uint8_t>(std::min(cMuch, 100.)), cWho, why) != 0;
            else if (what == "paytax")
                isDone = m_war.PayTax(cSide, cOther, static_cast<uint8_t>(std::min(cMuch, 100.)), cWho, why);
            else if (what == "sendgold")
                isDone = m_war.SendGold(cSide, cOther, cMuch, cWho, why);
            else if (what == "askjoin")
                isDone = m_war.AskInPerson(cSide, cOther, cMuch, cWho, why) != 0;
            else if (acLine[4] == "ally" || acLine[4] == "peace" || acLine[4] == "enemy")
                isDone = m_war.AskFor(cSide, cOther, acLine[4] == "ally" ? War::Relation::kAlly : acLine[4] == "enemy" ? War::Relation::kEnemy : War::Relation::kNeutral, cWho, why);
        }
        cAnswer("treated", std::string(isDone ? "\tyes\t" : "\tno\t") + why);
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
            m_war.Regard(cSide, cOther, std::clamp(std::strtod(acLine[4].c_str(), nullptr), -40., 40.), acLine.size() > 7 ? acLine[7].substr(0, 160) : std::string{});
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
        if (acLine.size() > 4 && acLine[4].starts_with('@'))
        {
            const std::string cGiver = Lower(acLine[4].substr(1));
            Credit(cGiver, cSide, m_war.GiftPoints(cSide, cGiver, cGold), "You gave them gold.");
        }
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
        {
            m_war.OnRulerDead(cCity); // the one who leads all of them has a body of his own there
        }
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
    const BattleGround& ground = BattleGround::Of(pArmy->To);
    const auto cTakesPart = [&](const std::string& acKey, const std::string& acRole, const std::string& acWeapon) {
        const auto cForm = acKey.starts_with("temp") ? std::nullopt : FormOf(acKey);
        city.People[cForm ? KeyOf(*cForm) : acKey] = {acRole, acWeapon.empty() ? "-" : acWeapon};
        const auto it = m_clashes.find(static_cast<uint8_t>(pArmy->To));
        if (it == m_clashes.end() || !it->second.Fight.IsOn())
            return;
        for (size_t i = 0; cForm && acRole == "fight" && i < ground.People.size(); ++i)
        {
            if (IdOf(ground.People[i]) == *cForm)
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

std::vector<WarTable::Captain> BattleService::SeeCaptains() const noexcept
{
    std::vector<WarTable::Captain> all;
    const auto cAdd = [&](uint8_t aSide, WarTable::Captain::State aIs, uint32_t aArmy, size_t aTo, double aX, double aY, uint32_t aMen) {
        if (aMen)
            all.push_back({aSide, {}, aX, aY, aMen, aIs, aArmy, aTo});
    };
    for (const War::Army& army : m_war.GetArmies())
    {
        if (army.Is > War::State::kSiege)
            continue;
        if (army.Is != War::State::kSiege)
        {
            uint32_t left = army.Left.value_or(army.Walk.GetAlive()); // in a fight on the road that's the true number
            for (const March::Lead& lead : army.Walk.Leads())
            {
                const uint32_t cMen = std::min(lead.Men, left);
                cAdd(army.Side, army.Is == War::State::kField ? WarTable::Captain::kFights : WarTable::Captain::kMarches, army.Id, army.To, lead.At.X, lead.At.Y, cMen);
                left -= cMen;
            }
            continue;
        }
        // In a battle everybody goes to the closest commander he has, that's how their games do it too
        const uint32_t cLeft = army.Left.value_or(army.Walk.GetAlive());
        std::vector<std::pair<const Someone*, uint32_t>> captains;
        std::vector<const Someone*> men;
        for (const Someone& someone : m_everybody)
        {
            if (!someone.IsSoldier || someone.IsDead || someone.Side != army.Side || IsDefender(someone.Tag) || CityOf(someone) != army.To)
                continue;
            men.push_back(&someone);
            if (BattleSide::IsCaptain(someone.Kind))
                captains.emplace_back(&someone, 0u);
        }
        uint32_t shown = 0;
        for (const Someone* pMan : men)
        {
            const auto it = std::min_element(captains.begin(), captains.end(), [&](const auto& acOne, const auto& acOther) { return Flat(acOne.first->At, pMan->At) < Flat(acOther.first->At, pMan->At); });
            if (it != captains.end() && shown < cLeft)
                ++it->second, ++shown;
        }
        for (const auto& [pCaptain, count] : captains)
            cAdd(army.Side, WarTable::Captain::kFights, army.Id, army.To, pCaptain->At.X, pCaptain->At.Y, count);
        // Who isn't in anybody's game yet stands where the army came from the road
        if (const auto cWhere = shown < cLeft ? m_war.WhereIs(army.Id) : std::nullopt)
            cAdd(army.Side, WarTable::Captain::kFights, army.Id, army.To, cWhere->X, cWhere->Y, cLeft - shown);
    }
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        if (!patrol.Order || patrol.Brings || !patrol.Walk.IsOn())
            continue;
        for (const March::Lead& lead : patrol.Walk.Leads())
            cAdd(patrol.Side, WarTable::Captain::kPatrols, 0, patrol.To, lead.At.X, lead.At.Y, lead.Men);
    }
    for (const auto& [account, side] : m_war.GetCommanders())
    {
        const auto it = std::find_if(m_players.begin(), m_players.end(), [&account = account](const Watcher& acPlayer) { return acPlayer.Account == account; });
        if (it != m_players.end() && it->At.X < 1e8f)
            all.push_back({side, account, it->At.X, it->At.Y, m_table.PlatoonOf(account), WarTable::Captain::kLeads, 0, SIZE_MAX});
    }
    return all;
}

std::vector<WarTable::Walker> BattleService::SeeWalkers() const noexcept
{
    std::vector<WarTable::Walker> all;
    for (const Patrols::Patrol& patrol : m_patrols.All())
    {
        const auto cAt = patrol.Walk.IsOn() ? patrol.Walk.Head() : std::nullopt;
        if (!cAt || !patrol.Walk.GetAlive())
            continue;
        const bool cIsWagon = patrol.Gold > 0. || !patrol.Captives.empty();
        const bool cIsCourier = patrol.Brings || patrol.Message || patrol.Army;
        all.push_back({patrol.Side, cIsWagon ? WarTable::Walker::kWagon : cIsCourier ? WarTable::Walker::kCourier : WarTable::Walker::kPatrol, cAt->X, cAt->Y, patrol.Walk.GetAlive(), patrol.City, patrol.To});
    }
    return all;
}

void BattleService::Table(Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept
{
    if (!m_isLoaded)
        return; // the war isn't there yet
    if (acLine.starts_with("struck ")) // so does this, see BattleNeutral.inl
        return Struck(apPlayer, acLine.substr(7));
    if (acLine.starts_with("rival ")) // and this, see BattleRivals.inl
        return RivalFights(apPlayer, acLine.substr(6));
    if (acLine.starts_with("guest ")) // into a commander's platoon and out of it, see BattleGuest.inl
        return Guesting(apPlayer, acAccount, acLine.substr(6));
    if (acLine.starts_with("aid ")) // the game says it by itself, see BattleHelp.inl
        return Aid(apPlayer, acLine.substr(4));
    if (acLine.starts_with("hitby ")) // so does this
        return HitBy(apPlayer, acLine.substr(6));
    if (acLine.starts_with("call ")) // yes, no and help, to commanders who ask and can be asked
        return AnswerCall(apPlayer, acAccount, acLine.substr(5));
    (void)m_table.TakeSaid();
    m_table.Hear(m_war, apPlayer, acAccount, acLine);
    for (const std::string& said : m_table.TakeSaid())
        spdlog::info("War Table: {} \"{}\", {}", acAccount, acLine.substr(0, 80), said);
    SaveIn(5.);
}

void BattleService::Load() noexcept
{
    if (!m_world.GetWorldStoreService().IsEnabled())
        return;
    m_isLoaded = true;
    WarTable::Riders riders;
    riders.Send = [this](uint8_t aSide, size_t aFrom, size_t aTo, uint32_t aNumber, bool aIsAround) { return m_patrols.Ride(aSide, aFrom, aTo, aNumber, aIsAround); };
    riders.Look = [this](uint32_t aNumber) { return RiderAt(aNumber); };
    riders.Time = [this](uint8_t, size_t aFrom, size_t aTo) { return m_patrols.TimeOf(aFrom, aTo); };
    riders.Forget = [this](uint32_t aNumber) { m_patrols.Forget(aNumber); };
#if __has_include(<Services/RuinService.h>)
    m_war.Smashes = [this](size_t aPlace, double aDamage, uint8_t aSide) { m_world.ctx().at<RuinService>().Batter(aPlace, aDamage, aSide); };
#endif
    m_war.FindPrey = [this](uint32_t aBody) -> std::optional<War::Prey> {
        const auto it = std::find_if(m_everybody.begin(), m_everybody.end(), [&](const Someone& acOne) { return acOne.Id == aBody && !acOne.IsDead && acOne.World == IdOf(kSkyrim, kTamriel); });
        if (it == m_everybody.end())
            return std::nullopt;
        War::Prey prey{it->At.X, it->At.Y, it->IsSoldier && IsMarcher(it->Tag) ? ArmyIdOf(it->Tag) : 0u, it->IsSoldier ? it->Side : uint8_t{0xFF}};
        for (const Watcher& player : m_players)
        {
            if (const int cSide = player.pPlayer && player.pPlayer->GetCharacter() == static_cast<entt::entity>(aBody) ? m_table.SideOf(player.Account) : -1; cSide >= 0)
                prey.Side = static_cast<uint8_t>(cSide);
        }
        return prey;
    };
    m_table.SetRiders(std::move(riders));
    // Gold offered to a commander comes out of the player's own bag
    m_table.SetPurse([this](const std::string& acAccount, uint32_t aGold, bool aTakes) {
        const auto it = std::find_if(m_players.begin(), m_players.end(), [&](const Watcher& acPlayer) { return acPlayer.Account == acAccount; });
        const GameId cGold = IdOf(kSkyrim, kGold);
        if (it == m_players.end() || !cGold)
            return false;
        const auto cBody = it->pPlayer->GetCharacter();
        const auto* pBag = cBody && m_world.valid(*cBody) ? m_world.try_get<InventoryComponent>(*cBody) : nullptr;
        int64_t has = 0;
        if (pBag)
        {
            for (const auto& entry : pBag->Content.Entries)
                has += entry.BaseId == cGold ? entry.Count : 0;
        }
        if (has < static_cast<int64_t>(aGold))
            return false;
        if (aTakes)
            m_world.GetWorldStoreService().GiveOne(it->pPlayer, cGold, "Payment", static_cast<int32_t>(aGold), QuestReward::kTakeBack);
        return true;
    });
    m_table.Load(m_world.GetWorldStoreService().WorldDir() / "wartable.txt");
    std::string text;
    if (!WorldFiles::Read(m_world.GetWorldStoreService().WorldDir() / "battles.txt", text))
        return;
    m_war.Read(text);
    m_patrols.Read(text);
    LoadGates(); // the armies are there now
    m_rivals.Clear();
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        if (m_rivals.Read(line))
            continue;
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
            spdlog::info("Battle: {} is held by {}", BattleGround::Of(i).cpName, BattleSide::All()[m_war.At(i).Owner].cpName);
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
            text += fmt::format("open {}\n", BattleGround::Of(city).cpName);
    }
    text += m_rivals.Write([&](uint32_t aOfficer) {
        const auto cOfficer = m_war.FindOfficer(aOfficer);
        return cOfficer ? cOfficer->Name : std::string{};
    });
    if (!WorldFiles::Write(m_world.GetWorldStoreService().WorldDir() / "battles.txt", text)) // blocked by a program that reads it
        SaveIn(5.);
    SaveGates();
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
        else if (const size_t cPlace = War::FindPlace(cLower); cPlace < BattleRoad::kPlaces && !(wish == "relate" && cLower == "whiterun") && !(cLower == "whiterun" && who.empty() && (wish == "courier" || wish == "bird")))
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
        const BattleRoad* pRoad = from < BattleRoad::kPlaces && (cTo < BattleGround::All().size() || m_war.TownAt(cTo)) ? BattleRoad::Of(from, cTo) : nullptr;
        // "@3": in at that gate
        std::vector<uint8_t> via;
        for (const std::string& cGate59 : words)
        {
            if (const int cNumber = cGate59.size() > 1 && cGate59[0] == '@' ? std::atoi(cGate59.c_str() + 1) : -1; cNumber >= 0 && BattleRoad::HasInto(cTo, static_cast<uint8_t>(cNumber)))
                via.assign(1, static_cast<uint8_t>(BattleRoad::kInto + cNumber));
        }
        if (const BattleRoad* pInto = pRoad && !via.empty() ? BattleRoad::Along(from, via, cTo) : nullptr)
            pRoad = pInto;
        const War::Purpose cWhy = cHas("help") ? War::Purpose::kHelp : War::Purpose::kAttack;
        const uint32_t cSoldiers = numbers.size() > 1 ? static_cast<uint32_t>(std::clamp(numbers[1], 1., 1000.)) : m_war.MusterOf(cSide);
        const bool cIsFriend = cWhy == War::Purpose::kHelp || cHas("friends") || (cTo < BattleGround::All().size() ? BattleGround::Of(cTo).Side == cSide : m_war.HolderOf(cTo) == cSide);
        const War::Army* pArmy = pRoad ? m_war.Send(cSide, cWhy, from, cTo, cSoldiers, cIsFriend, numbers.empty() ? 0. : std::clamp(numbers[0], 0., 100.) / 100. * pRoad->GetLength(), 0., 0, via) : nullptr;
        if (pArmy && !pArmy->Via.empty())
            spdlog::info("War: /battle march, in at gate {}", pArmy->Via.back() - BattleRoad::kInto);
        out->info(pArmy ? fmt::format("{} {} leave {} for {}, {:.0f} minutes on foot", cSoldiers, sides[cSide].cpMen, War::NameOf(from), War::NameOf(cTo), m_war.TimeOf(*pArmy) / 60.) : std::string("There's no road for them"));
        if (std::string why; pArmy && cHas("leader"))
        {
            const bool cRides = m_war.LeaderJoins(cSide, pArmy->Id, {}, why);
            spdlog::info("War: /battle march, their leader {}{}", cRides ? "rides along" : "stays: ", why);
        }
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
        m_war.SetOwner(where[0], who.empty() ? (cHas("whiterun") && where.size() > 1 ? static_cast<uint8_t>(BattleSide::Find("whiterun")) : BattleGround::Of(where[0]).Side) : who[0]);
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
        out->info("{} and {}: {}{}", sides[who[0]].cpName, sides[who[1]].cpName, War::NameOf(m_war.GetRelation(who[0], who[1])), m_war.HasSworn(who[0], who[1]) ? ", with a truce" : "");
    }
    else if (wish == "tribute" || wish == "tax" || wish == "gold" || wish == "treaty" || wish == "worldwar" || wish == "vote" || wish == "answer" || wish == "together" || wish == "talks")
    {
        for (const std::string& said : m_war.Talk(wish, words))
        {
            out->info("{}", said);
            spdlog::info("War: /battle {}: {}", wish, said);
        }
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
        // "slaves": all of that place go to the mine. "raid": ten men of that side go for the key, the second number is how much of their way they have behind them, in percent
        std::string why;
        if (cHas("slaves") && cCity < BattleGround::All().size())
            out->info("{}", m_war.JudgeOne(m_war.At(cCity).Owner, "all", cCity, War::CaptiveUse::kSlave, "", why) ? std::string("They dig from now on") : "Nobody digs: " + why);
        if (cHas("raid") && cCity < BattleGround::All().size())
            out->info("{}", m_war.SendForKey(cSide, cCity, numbers.size() > 1 ? numbers[1] / 100. : 0.9) ? "They go for the key" : "They have no home to come from");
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
    else if (wish == "courier" && !who.empty() && where.size() > 1)
    {
        // /battle courier <side> <from> <to> [other]: a man on a horse with nothing to say
        static uint32_t s_last = Patrols::kRiders + 0x0FFF0000u;
        const double cSeconds = m_patrols.Ride(who[0], where[0], where[1], ++s_last, cHas("other"));
        out->info(cSeconds < 0. ? std::string("There's no such road") : fmt::format("Courier {} rides from {} to {}, there in {:.0f} seconds", s_last, War::NameOf(where[0]), War::NameOf(where[1]), cSeconds));
    }
    else if (wish == "bird" && !who.empty() && !where.empty())
    {
        // /battle bird <side> <from>: a bird to whoever rules that side
        const uint32_t cBird = m_war.TryBird(who[0], where[0]);
        out->info(cBird ? fmt::format("Bird {} flies", cBird) : std::string("Nobody waits for a bird"));
    }
    else if (wish == "riders")
    {
        for (const Patrols::Patrol& patrol : m_patrols.All())
        {
            if (!patrol.Brings && patrol.Message < Patrols::kRiders)
                continue;
            const auto cAt = patrol.Walk.IsOn() ? patrol.Walk.GetRoad().At(patrol.Walk.GetWay()) : patrol.Last;
            out->info("Rider {} of {}: {}, {} at {:.0f} {:.0f} {:.0f}, {} with a body, {:.0f} seconds left", patrol.Id, sides[patrol.Side].cpKey, patrol.Brings ? "orders" : "a letter", patrol.Walk.IsOn() ? "rides" : "over", cAt.X, cAt.Y, cAt.Z, patrol.Walk.CountBodies(), m_patrols.RideOf(patrol));
        }
        for (const auto& [number, message] : m_patrols.GetMessages())
        {
            if (number >= Patrols::kRiders)
                out->info("Message {}: {}, killer {}, seen last at {:.0f} {:.0f}", number, static_cast<int>(message.Is), message.Killer, message.Last.X, message.Last.Y);
        }
    }
    else if (wish == "table")
    {
        // As if somebody had pressed it on their War Table: /battle table <player> <what it says>
        std::istringstream said(acLine);
        std::string word, account, rest;
        said >> word >> account;
        std::getline(said >> std::ws, rest);
        const auto cWho = std::find_if(m_players.begin(), m_players.end(), [&](const auto& acOne) { return Lower(acOne.Account) == Lower(account); });
        if (cWho != m_players.end() && cWho->pPlayer && !rest.empty())
            Table(cWho->pPlayer, cWho->Account, rest);
        out->info("{} {}: {}", cWho != m_players.end() ? "Said for" : "Nobody is here called", account, rest);
    }
    else if (wish == "lead" && !who.empty())
    {
        const auto cWho = std::find_if(m_players.begin(), m_players.end(), [&](const auto& acOne) { return cHas(Lower(acOne.Account).c_str()); });
        const bool cDone = cWho != m_players.end() && m_table.Enthrone(m_war, who[0], cWho->Account);
        out->info("{}: {}", sides[who[0]].cpName, cDone ? cWho->Account + " leads them" : std::string("nobody by that name has sworn to them"));
        spdlog::info("War: /battle lead {}: {}", sides[who[0]].cpKey, cDone);
    }
    else if (wish == "officers" && !who.empty())
    {
        for (const War::Officer& one : m_war.OfficersOf(who[0]))
        {
            const std::string cSaid = fmt::format("c{} {} {}, {}, {} of {} men{}{}", one.Id, one.Title, one.Name, War::NameOf(std::min<size_t>(one.Home, BattleRoad::kPlaces - 1)), one.Men, one.Rule.Most, one.Army ? fmt::format(", out with {}", one.Army) : std::string{}, one.IsCouncil ? ", war council" : "");
            out->info("{}", cSaid);
            spdlog::info("War: officer {}: {}", sides[who[0]].cpKey, cSaid);
        }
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
            const bool cIsMeant = !where.empty() && posts[i].Hold == where[0];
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
            out->info("Battle for {}: state {}, share {:.2f}, top {:.0f} %, attackers left {} (standing {}), defenders left {} (standing {}), people at home {}, running {}, safe {}, dead {}, fighting {}, not in it {}", BattleGround::Of(city).cpName, static_cast<int>(fight.GetState()), fight.GetShare(), fight.GetHold() * 100., fight.GetLeft(Battle::Side::kAttacker),
                      fight.GetStanding(Battle::Side::kAttacker), fight.GetLeft(Battle::Side::kDefender), fight.GetStanding(Battle::Side::kDefender), fight.Count(Battle::Fate::kHome), fight.Count(Battle::Fate::kRunning), fight.Count(Battle::Fate::kSaved), fight.Count(Battle::Fate::kDead), fight.Count(Battle::Fate::kFights), fight.Count(Battle::Fate::kAway));
        }
        std::string cities, fighters;
        for (size_t i = 0; i < BattleGround::All().size(); ++i)
            cities += fmt::format("{}{} {} ({})", i ? ", " : "", BattleGround::Of(i).cpName, sides[m_war.At(i).Owner].cpKey, m_war.GuardsOf(i));
        for (uint8_t i = 0; i < sides.size(); ++i)
            fighters += fmt::format("{}{} {:.0f} of {}{}", i ? ", " : "", sides[i].cpKey, std::floor(m_war.ReadyOf(i)), m_war.MusterOf(i), m_war.IsBeaten(i) ? " beaten" : m_war.GetCamps()[i].IsAwake ? "" : " asleep");
        out->info("Cities: {}", cities);
        out->info("Fighters: {}", fighters);
        out->info("/battle march <side> <city> [from] [percent of the way] [soldiers] [help or friends], /battle train <side> [fighters], /battle give <city> [side], /battle wake or rest <side>, /battle relate <side> <side> <ally, neutral, enemy or truce>, /battle deal <side> [for that side] <city> [soldiers] [defend], /battle means <side> [speed] [more soldiers] [percent better armor], /battle money [side] [gold] [gear step], /battle patrols, /battle barracks [city] [how many wait there], /battle flags [place] [row], /battle captives [side] [city] [how many, or a key], /battle lead <city> <city> [percent of the way], /battle hear <a line of the helper>, /battle stop");
    }
}

#include "BattlePlatoon.inl"
#include "BattleSouls.inl"
#include "BattleRivals.inl"
#include "BattleSleepers.inl"
#include "BattleByHand.inl"
#include "BattleServe.inl"
#include "BattleHelp.inl"
#include "BattleNeutral.inl"
#include "BattleGuest.inl"
#include "BattleVoice.inl"
#include "BattleRep.inl"
#include "BattleGoals.inl"
#include "BattleHeads.inl"
#include "BattleCarriages.inl"
#include "BattleShadows.inl"
#include "BattleOutposts.inl"
#include "BattleRows.inl"
#include "BattleRepairs.inl"
#include "BattleSmash.inl"
#include "BattleSight.inl"
#include "BattleIntel.inl"

void BattleService::TellAsk(Player* apPlayer, const std::string& acBy, const std::string& acText) noexcept
{
    NotifyChatMessageBroadcast chat{};
    chat.MessageType = kSystemMessage;
    chat.PlayerName = acBy.c_str();
    chat.ChatMessage = acText.c_str();
    apPlayer->Send(chat);
}

void BattleService::CallAsks() noexcept
{
    WarAsks& asks = m_war.Asks();
    std::vector<WarAsks::Player> players;
    for (const Watcher& watcher : m_players)
    {
        const int cSide = watcher.pPlayer ? m_table.SideOf(watcher.Account) : -1;
        if (cSide >= 0)
            players.push_back({watcher.Account, watcher.Name, static_cast<uint8_t>(cSide), watcher.At.X, watcher.At.Y, m_table.PlatoonOf(watcher.Account), watcher.At.X < 1e8f});
    }
    // The couriers on the road first: a dead one is never heard
    for (auto it = m_askRiders.begin(); it != m_askRiders.end();)
    {
        const auto cWhere = RiderAt(it->second);
        if (cWhere.Is == 0)
        {
            ++it;
            continue;
        }
        asks.Arrived(m_war, it->first, cWhere.Is == 1);
        m_patrols.Forget(it->second);
        it = m_askRiders.erase(it);
    }
    asks.Tick(m_war, 1., players);
    for (const WarAsks::Courier& courier : asks.TakeCouriers())
    {
        const uint32_t cNumber = 0xEA000000u + (++m_askNumber % 0x0FFFFFu);
        if (m_patrols.Ride(courier.Side, courier.From, courier.To, cNumber) >= 0.) // without a road only the time counts
            m_askRiders[courier.Ask] = cNumber;
    }
    for (const WarAsks::Say& say : asks.TakeSays())
    {
        for (const Watcher& watcher : m_players)
        {
            if (watcher.pPlayer && watcher.Account == say.To)
                TellAsk(watcher.pPlayer, say.By, say.Text);
        }
        spdlog::info("War: {} tells {}: {}", say.By, say.To, say.Text);
    }
}

// "call yes <number>", "call no <number>", "call backup"
void BattleService::AnswerCall(Player* apPlayer, const std::string& acAccount, const std::string& acLine) noexcept
{
    std::istringstream words(acLine);
    std::string what;
    uint32_t number = 0;
    words >> what >> number;
    std::string reply;
    if (what == "yes" || what == "no")
        reply = m_war.Asks().Answer(m_war, acAccount, number, what == "yes");
    else if (what == "backup")
        reply = m_war.Asks().Backup(m_war, acAccount);
    else
        return;
    // "Bear Captain Hrodmar: Aye." is said by them
    const size_t cAt = reply.find(": ");
    TellAsk(apPlayer, cAt == std::string::npos ? std::string("War") : reply.substr(0, cAt), cAt == std::string::npos ? reply : reply.substr(cAt + 2));
    spdlog::info("War: {} says \"{}\", answered: {}", acAccount, acLine, reply);
    SaveIn(5.);
}
