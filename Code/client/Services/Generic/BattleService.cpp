#include <TiltedOnlinePCH.h>

#include <Services/BattleService.h>
#include <Services/BrawlService.h>
#include <Services/GateService.h>
#include <Services/CharacterService.h>
#include <Services/ImguiService.h>
#include <Services/HandsService.h>
#include <Services/NpcMovesService.h>
#include <Services/NpcTalkService.h>
#include <Services/TakedownService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>
#include <Services/ShackleService.h>
#include <Services/SharedCharacter.h>
#include <Services/TerritoryService.h>
#include <Services/TransportService.h>
#include <Services/WorldActorsService.h>

#include <Events/ActorRemovedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/HealthChangeEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/RequestBattle.h>
#include <Messages/RequestShackle.h>
#include <Messages/RequestSquad.h>
#include <Messages/SendChatMessageRequest.h>
#include <Structs/BattleGround.h>
#include <fstream>
#include <functional>
#include <iterator>
#include <cctype>
#include <cstring>
#include <Structs/BattleMuster.h>
#include <Structs/BattleRoad.h>
#include <Structs/BattleLeader.h>
#include <Structs/BattleSide.h>
#include <Structs/SoldierNames.h>
#include <Structs/WarRanks.h>
#include <Structs/LeaderWords.h>
#include <Structs/GridCellCoords.h>
#include <Structs/WarBalance.h>

#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/TESFaction.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <AI/AIProcess.h>
#include <Forms/TESPackage.h>
#include <Forms/TESQuest.h>
#include <Forms/TESRace.h>
#include <Forms/BGSHeadPart.h>
#include <Forms/BGSTextureSet.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/Skyrim/Interface/Menus/HUDMenuUtils.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>
#include <DInputHook.hpp>
#include <Services/SquadWords.h>
#include <Structs/WorldWays.h>
#include <Services/VoiceService.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <tuple>

namespace
{
using Clock = std::chrono::steady_clock;

const char* const kPlugin = "TogetherBattles.esp"; // tools/battles/plugin.py, the numbers are from there
constexpr uint32_t kRaiders = 0x800, kDefenders = 0x801, kGoals = 0x802, kHolders = 0x803, kSoldiers = 0x804, kGarrison = 0x805;
constexpr uint32_t kFirstSpot = 0xC00; // a marker for every spot somebody can be led to, and the rank that goes there
constexpr size_t kSpotRank = 96;
constexpr uint32_t kFirstMark = 0x861, kShelterMark = 0x869, kQuest = 0x870, kHeldWhiterun = 0x8A1, kHeld = 0x900, kLeadersAway = 0x2C40; // the other cities' numbers behind that
constexpr uint32_t kFirstStop = 0x920, kSides = 0x910; // a marker for every stop of the road each column has around here, and a faction for each side
constexpr int8_t kFirstWalkRank = 32;                  // of the goals: those behind it are the stops of the first column, then those of the next one
constexpr uint32_t kCaptains = 0x806, kElites = 0x807, kPrisoners = 0x808; // factions
constexpr auto kHandsUp = 3s; // before they kneel
constexpr uint32_t kInspired = 0x960, kHalfInspired = 0x970, kLostCaptain = 0x980; // spells of whoever is close to one, a number for each side behind the first two
constexpr uint32_t kIsPerson = 0x13794; // keyword
constexpr uint32_t kIsJarl = 0x50920;   // faction
constexpr uint32_t kHealRate = 27, kHealsInFight = 134; // how fast somebody heals in percent a second, and how much of it is left in a fight
// What the game itself gives to somebody who was turned: a vampire's eyes and the spell that drains life
constexpr uint32_t kVampireEyes = 0xE7AEF, kDrainsLife = 0xF5B5A, kEyes = 2; // the last one is the kind of a head part
constexpr struct
{
    uint32_t RaceId{}, Male{}, Female{};
} kBeastEyes[] = {{0x13740, 0x9D5BE, 0x9D5DA}, {0x13745, 0xEE86B, 0xEE86B}};
// Who watches over a city and lives there, in the order of BattleGround::All
constexpr uint32_t kLaws[][5] = {{0x86EEE, 0x267EA, 0x28172, 0x48362, 0x65794}, {0x267E3}, {0x29DB0}, {0x2816C}, {0x2816B}, {0x28170}, {0x2816D}, {0x2816E}, {0x2816F}};
enum Relation : uint8_t { kEnemy, kNeutral, kAlly }; // War::Relation of the server
constexpr uint32_t kSpareSword = 0x12EB7; // of iron, for somebody who wants to fight and has nothing

// Battle::State and Battle::Fate of the server
enum State : uint8_t { kIdle, kCalled, kFight, kWon, kLost, kLeft };
enum Fate : uint8_t { kHome, kRunning, kSaved, kDead, kAway, kFights, kTaken };

constexpr auto kStep = 500ms;
constexpr float kSees = 2200.f, kHearsPlayer = 3000.f, kStorey = 500.f; // how far they go for somebody by themselves
constexpr float kThere = 600.f;                                         // at a goal
constexpr auto kLooksAround = 5s;
constexpr auto kStands = 12s; // not a step in this time: stuck
constexpr auto kHangs = 2s;   // no step of ours in this time: the game hung
constexpr float kAStep = 80.f;
constexpr float kGotOn = 600.f; // this far on from where they stood last, and they count as standing for the first time again
constexpr float kGotAway = 250.f; // on the way: closer to it than this, and walking about is not getting anywhere
constexpr float kHighHop = 230.f; // how high the jumps go that follow four that didn't help
constexpr float kSeesFoe = 7000.f;    // so far those who wait see an enemy
constexpr float kKeepsWatch = 9000.f; // and so far who does nothing else
constexpr size_t kWatchSpots = 24;    // the markers from there on are theirs, outside of battles nobody needs them
constexpr int32_t kGuards = 1000;     // the first number of those who stand guard at a place, sixteen for each
constexpr float kLeavesPost = 3000.f; // one of them goes for an enemy as close as that
constexpr float kGoesToPost = 6000.f; // no farther away than that is a post somebody goes to by himself
constexpr float kTheirBand = 3000.f;  // so far apart are those who belong together
constexpr float kAnswers = 15000.f;   // and so far the others of them hear of it and come
constexpr float kBesideTheWay = 150.f; // where they stand
constexpr auto kHuntAgain = 3s;
constexpr size_t kMostHunts = 12; // in one step, each of them costs the game something
constexpr float kInFight = 900.f;  // closer than this they can do something
constexpr float kBowShot = 2800.f; // and with a bow, up to whoever stands on a wall
constexpr int32_t kBowHeld = 7, kCrossbowHeld = 12; // GetEquippedItemType
constexpr auto kGivesUp = 25s, kStaysCalm = 8s, kLeftAlone = 40s;
constexpr float kBeside = 420.f, kAtHisBack = 230.f, kAsHigh = 160.f; // in front of a shut gate: an enemy he turns to, and one he leaves the wood for
constexpr float kNextTo = 190.f, kSameHeight = 90.f; // a blow reaches him
constexpr auto kStandsThere = 3s;                    // next to him without doing anything, then he's made to strike
constexpr uint8_t kNudges = 4;
constexpr auto kWaitsHisTurn = 4s; // further away: the others are around him already
constexpr auto kDoesNothing = 7s;     // in a fight, right next to somebody: a wall is in between, or they're up on a roof
constexpr float kFarOff = 3000.f;     // the others' fight, he only shares it
constexpr auto kFarAway = 2s;
constexpr uint32_t kSeveral = 3;      // have to give somebody up before the others leave them alone too
constexpr uint32_t kOneInStorm = 3;   // of so many goes straight for the top
constexpr uint32_t kHardlyAnybody = 5; // defenders left, then all of them do
constexpr auto kNeverGotGoing = 3s;   // people
constexpr auto kStandingEvery = 15s, kStanding = 8s;
constexpr size_t kMostOnPlayer = 10; // of the raiders one game runs, the others take the city
constexpr size_t kMostOnGuard = 5, kMostOnPerson = 3; // more only get in each other's way
constexpr size_t kMostOnSafe = 2;    // the same for somebody they can't kill who fights them, such as a player's follower. Nobody for the others
constexpr size_t kMostBodies = 12; // of all games together. The game moves 128 characters, the dead are among them
constexpr auto kBodyStays = 15s, kFieldStays = 90s, kPileStays = 4s; // the last one when there are far too many
constexpr float kNearBody = 1500.f; // somebody may want to look through it
constexpr float kPushesPast = 500.f, kAtTheTop = 1200.f; // the ones who go for the top of the city
constexpr auto kPushesOn = 3s;
constexpr float kUnseen = 3500.f, kHardlySeen = 1200.f;
constexpr uint32_t kMuchTooLong = 8;
constexpr uint32_t kOpenWorld = 0x3C; // Tamriel: an open city stands in it
constexpr float kNearTheCity = 3000.f; // from one of its goals
constexpr float kTooDeep = 1750.f;     // so far below or above the player the game lets nobody walk
constexpr auto kResultStays = 25s;
constexpr auto kComeOut = 20s; // the people, after the battle
constexpr float kOnTheFarm = 3500.f; // this close to the middle of a small place it's what somebody means, not the city behind it
constexpr auto kFramesEvery = 5s, kTownsEvery = 3s;
constexpr float kFar = 1500.f; // from a player: a guard can be gone from there
constexpr double kStopAhead = 500.; // on the road they're sent on before they get there, so nobody ever stands and waits
constexpr float kBesideTheRoad = 1200.f; // and lets nobody call them back for less
constexpr float kHearsCaptain = 1400.f; // 20 m
constexpr auto kHealShows = 5s, kMarksAgain = 8s;
constexpr float kHearsCall = 3500.f, kAnswersFrom = 900.f; // the player, and a commander's own people
constexpr uint32_t kHealing = 0x10F4A9; // the light on whoever is healed
constexpr float kOnlyPoints = 0.45f, kOnlyKills = 1.7f; // so much of the way they'd go for somebody otherwise, by what their leader wants
constexpr auto kCallsEvery = 20s, kIsShaken = 10s, kTakesOver = 30s;
constexpr float kCallShows = 1.5f; // seconds
constexpr double kFellBehind = 700., kIsBack = 100., kRunsAhead = 2200.; // on the road: behind his place, and there again
constexpr size_t kCatchSpot = 25;
constexpr double kLeads = 1800.; // so far ahead of the ones on foot, whoever rides waits for them

// What the captain of each side does when he calls his people, and how that looks on them. In the order of BattleSide::All
struct Shout
{
    uint32_t Idle{}, Shader{};
    const char* cpPlugin{"Skyrim.esm"}; // the shader's
};
constexpr Shout kShouts[] = {
    {0x1074F3, 0x94163}, // shield wall
    {0xBE3C8, 0x10F4A9}, // the Hist heals
    {0xF7C8C, 0x94160},  // war cry
    {0xBE3CB, 0x94161},  // hold the line
    {0xBE3C9, 0x92DEC},  // frenzy
    {0xB240C, 0x10CC48}, // ward
    {0xBE3CA, 0x92DE7},  // fire
    {0xBE3C8, 0xABF07},  // swift blades
    {0xBE3CE, 0xFD7D9},  // berserk
    {0xBE3C9, 0xABEFF},  // drains
    {0xBE3CB, 0xA3BB, "Dawnguard.esm"}, // sunlight
    {0xB240C, 0x4C6D8},  // Stendarr's aura
    {0xB240C, 0x10CDC9}, // the strongest healing
};

// Read by the other services
bool s_isRaid = false, s_canChildrenDie = false;
bool s_isHunt = false, s_isWantedAlive = false; // the people are in it, also when a player's side attacks. And whoever catches them ties them up
std::set<uint32_t> s_hunted;
bool s_isBattle = false;
std::set<uint32_t> s_soldiers;
std::set<uint32_t> s_undying;
std::map<uint32_t, Clock::time_point> s_ledOut;

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

template <class TType, class... TArgs> void Call(const char* acpType, const char* acpName, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return;
    const PapyrusFunction<void, TType, TArgs...> cFunction(pFunction);
    cFunction(apThis, std::move(aArgs)...);
}

// Which soldiers go for a player who beats up their comrades, and those of them who walk up first (BattleNeutral.inl)
struct WalksUp
{
    Clock::time_point Until{}, Last{};
    int Tries{};
    float Temper{1.f};
};
constexpr size_t kMostAvenge = 10;
constexpr float kHearsBlows = 3000.f, kIsCalled = 5500.f; // whoever is after them already may come from further off
std::map<uint32_t, uint32_t> s_avenges; // the soldier, the player
std::map<uint32_t, WalksUp> s_walksUp;
std::map<uint32_t, Clock::time_point> s_beatenAt; // a player who died has paid for it
std::map<uint8_t, Clock::time_point> s_struckAt;
struct Beaten // one of the player's own side
{
    int Count{};
    Clock::time_point Last{};
};
std::map<uint32_t, Beaten> s_ownBeaten;
Clock::time_point s_saidSorry{};

// Without a temper they start no fight, and don't join the one of whoever stands next to them
void Soothe(Actor* apActor, float aTemper) noexcept
{
    apActor->SetActorValue(ActorValueInfo::kAggression, aTemper);
    apActor->SetActorValue(ActorValueInfo::kAssistance, aTemper > 0.f ? 1.f : 0.f);
}

uint32_t FormOf(uint32_t aId) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(kPlugin);
    return pMod && pMod->IsLoaded() ? pMod->GetFormId(aId) : 0;
}

template <class T> T* Find(uint32_t aId) noexcept
{
    const uint32_t cFormId = FormOf(aId);
    return cFormId ? Cast<T>(TESForm::GetById(cFormId)) : nullptr;
}

NiPoint3 ToPoint(const BattleGround::Point& acFrom) noexcept
{
    NiPoint3 point{};
    point.x = static_cast<float>(acFrom.X);
    point.y = static_cast<float>(acFrom.Y);
    point.z = static_cast<float>(acFrom.Z);
    return point;
}

float Flat(const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    return std::hypot(acA.x - acB.x, acA.y - acB.y);
}

TESObjectCELL* CellAt(TESWorldSpace* apWorld, const NiPoint3& acAt) noexcept
{
    const auto cCoords = GridCellCoords::CalculateGridCellCoords(acAt.x, acAt.y);
    return apWorld ? apWorld->GetCellForMove(cCoords.X, cCoords.Y) : nullptr;
}

uint32_t Mixed(uint32_t aFormId) noexcept
{
    aFormId *= 2654435761u;
    return aFormId ^ aFormId >> 15;
}

size_t Dice(size_t aSides) noexcept
{
    static std::minstd_rand s_random{std::random_device{}()};
    return std::uniform_int_distribution<size_t>(0, aSides - 1)(s_random);
}

// From the gate through the market or along the walls and up to the doors of Dragonsreach (see BattleGround::Goals), then anywhere.
// Some go straight up there: that's how the city is taken
size_t NextGoal(size_t aGoal, uint32_t aFormId, size_t aCount, bool aIsStorm) noexcept
{
    const uint32_t cMixed = Mixed(aFormId);
    if (aIsStorm)
        return aGoal == 0 ? std::min<size_t>(4, aCount - 1) : aCount - 1;
    if (aGoal == 0)
    {
        constexpr size_t cFirst[] = {1, 1, 2, 3, 5};
        return std::min(cFirst[cMixed % std::size(cFirst)], aCount - 1);
    }
    if (aGoal <= 3)
        return std::min<size_t>(cMixed & 0x100 ? 4 : 6, aCount - 1);
    if (aGoal < 7)
        return aCount - 1;
    // They comb the city for whoever is left, now and then one goes up again
    return Dice(4) ? 1 + Dice(aCount - 2) : aCount - 1;
}

// The gate for whoever comes from outside. Whoever is there already doesn't go back to it
size_t FirstGoal(std::span<const BattleGround::Point> aGoals, const NiPoint3& acFrom) noexcept
{
    size_t goal = 0;
    for (size_t i = 1; i < aGoals.size(); ++i)
    {
        const float cAway = Flat(ToPoint(aGoals[i]), acFrom);
        if (cAway < kNearTheCity && cAway < Flat(ToPoint(aGoals[goal]), acFrom))
            goal = i;
    }
    return goal;
}

const BattleSide& Side(uint8_t aNumber) noexcept
{
    const auto cSides = BattleSide::All();
    return cSides[aNumber < cSides.size() ? aNumber : 0];
}

// As this game numbers them: the city mods and the new towns are somewhere further down the load order
uint32_t IdOf(const char* acpMod, uint32_t aId) noexcept
{
    if (!acpMod || !aId)
        return aId;
    static std::unordered_map<std::string_view, const Mod*> s_mods; // the load order stays as it is
    const auto [it, isNew] = s_mods.try_emplace(acpMod, nullptr);
    if (isNew)
        it->second = ModManager::Get()->GetByName(acpMod);
    return it->second && it->second->IsLoaded() ? it->second->GetFormId(aId) : 0;
}

uint32_t IdOf(const BattleGround::Person& acPerson) noexcept
{
    return IdOf(acPerson.cpMod, acPerson.Id);
}

uint32_t IdOf(const BattleGround::Room& acRoom) noexcept
{
    return IdOf(acRoom.cpMod, acRoom.CellId);
}

// Who has a place, by its number on the map. Whoever has always had it when the server says nothing about it
uint8_t OwnerOf(const NotifyBattle& acBattle, size_t aPlace) noexcept
{
    const size_t cCities = BattleGround::All().size();
    const size_t cAt = aPlace < cCities ? aPlace : aPlace >= BattleRoad::kVillages ? cCities + aPlace - BattleRoad::kVillages : acBattle.Owners.size();
    const uint8_t cOwner = cAt < acBattle.Owners.size() ? acBattle.Owners[cAt] : uint8_t{0xFF};
    return cOwner < BattleSide::All().size() ? cOwner : BattleGround::Of(aPlace).Side;
}

uint8_t Covenant() noexcept
{
    static const auto s_side = static_cast<uint8_t>(BattleSide::Find("dragonborn"));
    return s_side;
}

// The faction of those who guard the Dragonborn's town and his farm. The settlers aren't in it
uint32_t TownGuards() noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName("TogetherDragonbornHome.esp");
    return pMod && pMod->IsLoaded() ? pMod->GetFormId(0x5005) : 0;
}

const char* DirectionOf(uint8_t aFrom) noexcept
{
    static constexpr const char* s_sides[] = {"all sides", "the north", "the north-east", "the east", "the south-east", "the south", "the south-west", "the west", "the north-west"};
    return s_sides[aFrom < std::size(s_sides) ? aFrom : 0];
}

std::string Big(std::string aText) noexcept
{
    if (!aText.empty() && aText[0] >= 'a' && aText[0] <= 'z')
        aText[0] = static_cast<char>(aText[0] - 'a' + 'A');
    return aText;
}

// Where a city is in this game: a world of its own, or everybody's when a mod opened it
uint32_t WorldOf(const BattleGround& acGround) noexcept
{
    const auto* pLandmark = Cast<TESObjectREFR>(TESForm::GetById(acGround.LandmarkId));
    const TESWorldSpace* pWorldSpace = pLandmark ? pLandmark->GetWorldSpace() : nullptr;
    return pWorldSpace ? pWorldSpace->formID : acGround.WorldId;
}

template <class T> void ForEachNear(const T& acCallback) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != PlayerCharacter::Get() && pActor->baseForm && !pActor->IsDisabled())
            acCallback(pActor);
    }
}

float ToNearestPlayer(const NiPoint3& acAt) noexcept
{
    float nearest = Flat(PlayerCharacter::Get()->position, acAt);
    const auto cView = World::Get().view<FormIdComponent, PlayerComponent>();
    for (const auto entity : cView)
    {
        if (const Actor* pOther = Cast<Actor>(TESForm::GetById(cView.get<FormIdComponent>(entity).Id)))
            nearest = std::min(nearest, Flat(pOther->position, acAt));
    }
    return nearest;
}

// In pieces of the map. The game has two of them around the player, but the floor of a city often hangs on the piece next to
// it: one away it's always there. Two away they fall under the streets, and further nobody gets, not to Dragonsreach from
// the farms (20 raiders down there and a battle without an end, 29/12, 05:41)
int32_t PiecesAway(const NiPoint3& acAt) noexcept
{
    const TES* pTes = TES::Get();
    const auto cPiece = [](float aValue) { return static_cast<int32_t>(std::floor(aValue / 4096.f)); };
    return pTes ? std::max(std::abs(cPiece(acAt.x) - pTes->centerGridX), std::abs(cPiece(acAt.y) - pTes->centerGridY)) : 0;
}

bool CanReach(std::span<const BattleGround::Point> aGoals, size_t aGoal) noexcept
{
    const bool cAreSomeClose = std::any_of(aGoals.begin(), aGoals.end(), [](const auto& acGoal) { return PiecesAway(ToPoint(acGoal)) <= 1; });
    return PiecesAway(ToPoint(aGoals[aGoal])) <= (cAreSomeClose ? 1 : 2);
}

// The one they want, or another one as long as that isn't there. The ones for the top go as far as they can
size_t Reachable(std::span<const BattleGround::Point> aGoals, size_t aWanted, size_t aFrom, bool aIsStorm) noexcept
{
    if (CanReach(aGoals, aWanted))
        return aWanted;
    std::vector<size_t> others;
    for (size_t i = 0; i < aGoals.size(); ++i)
    {
        if (i != aFrom && CanReach(aGoals, i))
            others.push_back(i);
    }
    if (others.empty())
        return aFrom < aGoals.size() && CanReach(aGoals, aFrom) ? aFrom : aWanted;
    return aIsStorm ? others.back() : others[Dice(others.size())];
}

// What the display shows besides the battle: written here once a step, read where it's drawn, both under m_drawLock
BoardExtra s_extra;
// The colors of the battle that is on, and who is still on the way: to its city, or without one to the city or village the player stands in
BoardExtra LookOut(World& aWorld, bool aIsShown, const NotifyBattle& acBattle) noexcept
{
    constexpr float kVillageReach = 9000.f;
    BoardExtra extra;
    const auto cGrounds = BattleGround::All();
    size_t place = BattleRoad::kPlaces;
    if (aIsShown && BattleGround::Has(acBattle.City))
    {
        const uint8_t cOwns = OwnerOf(acBattle, acBattle.City);
        extra.Enemy = acBattle.AreWeAttacking ? cOwns : acBattle.Side;
        extra.Ally = acBattle.AreWeAttacking ? acBattle.Side : cOwns;
        place = acBattle.City;
    }
    else if (const PlayerCharacter* pPlayer = PlayerCharacter::Get(); pPlayer && pPlayer->parentCell && pPlayer->GetWorldSpace())
    {
        // A farm in front of a city is a place of its own for whoever stands on it
        float nearest = kOnTheFarm;
        for (size_t i = BattleRoad::kVillages; i < BattleRoad::kPlaces; ++i)
        {
            if (const float cAway = Flat(pPlayer->position, ToPoint(BattleGround::Of(i).Middle)); cAway < nearest)
                nearest = cAway, place = i, extra.Place = BattleGround::Of(i).cpName;
        }
        for (size_t i = 0; i < cGrounds.size() && place == BattleRoad::kPlaces; ++i)
        {
            if (Flat(pPlayer->position, ToPoint(cGrounds[i].Middle)) <= cGrounds[i].Reach)
                place = i, extra.Place = cGrounds[i].cpName;
        }
        nearest = kVillageReach;
        for (size_t i = BattleRoad::kVillages; i < BattleRoad::kPlaces && (place == BattleRoad::kPlaces || place >= BattleRoad::kVillages); ++i)
        {
            if (const float cAway = Flat(pPlayer->position, ToPoint(BattleGround::Of(i).Middle)); cAway < nearest)
                nearest = cAway, place = i, extra.Place = BattleGround::Of(i).cpName;
        }
    }
    if (place == BattleRoad::kPlaces)
        return extra;
    const TerritoryService& cMap = aWorld.ctx().at<TerritoryService>();
    extra.Coming = cMap.ComingTo(place);
    if (!aIsShown && !extra.Coming.empty())
    {
        extra.HolderSide = cMap.HolderOf(place);
        if (extra.HolderSide != 0xFF)
            extra.Holder = cMap.CallSide(extra.HolderSide);
    }
    return extra;
}
} // namespace

BattleService::BattleService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&BattleService::OnUpdate>(this);
    m_battleConnection = aDispatcher.sink<NotifyBattle>().connect<&BattleService::OnBattle>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&BattleService::OnDisconnected>(this);
    m_removedConnection = aDispatcher.sink<ActorRemovedEvent>().connect<&BattleService::OnActorRemoved>(this);
    m_drawConnection = aImgui.OnDraw.connect<&BattleService::OnDraw>(this);
    m_pDispatcher = &aDispatcher;
    m_chatConnection = aDispatcher.sink<NotifyChatMessageBroadcast>().connect<&BattleService::OnOrder>(this);
    m_squadConnection = aDispatcher.sink<NotifySquad>().connect<&BattleService::OnSquad>(this);
    m_outpostsConnection = aDispatcher.sink<NotifyOutposts>().connect<&BattleService::OnOutposts>(this);
    m_shadowsConnection = aDispatcher.sink<NotifyShadows>().connect<&BattleService::OnShadows>(this);
    ReadWheelKey();
}

bool BattleService::AreChildrenHunted() noexcept
{
    return s_isRaid && s_canChildrenDie;
}

bool BattleService::IsHunted(uint32_t aFormId) noexcept
{
    return s_isHunt && s_hunted.count(aFormId) != 0;
}

// What a soldier's blow does to somebody they want alive: it brings them down, and never kills
bool BattleService::IsUndying(uint32_t aFormId) noexcept
{
    return s_undying.count(aFormId) != 0;
}

float BattleService::HoldBack(uint32_t aHitter, uint32_t aFormId, float aDamage, float aHealth) noexcept
{
    if (!s_isWantedAlive || !s_isHunt || !s_hunted.count(aFormId) || !s_soldiers.count(aHitter))
        return aDamage;
    return std::clamp(aDamage * 0.15f, 0.f, std::max(aHealth * 0.4f - 1.f, 0.f));
}

bool BattleService::IsLedOut(uint32_t aFormId) noexcept
{
    const auto it = s_ledOut.find(aFormId);
    return s_isHunt && it != s_ledOut.end() && Clock::now() - it->second < 20s;
}

bool BattleService::IsFighting(uint32_t aFormId) noexcept
{
    return s_isBattle && s_soldiers.count(aFormId) != 0;
}

bool BattleService::IsSoldier(Actor* apActor) noexcept
{
    const Role cRole = apActor ? RoleOf(apActor) : Role::kNobody;
    return cRole == Role::kRaider || cRole == Role::kDefender;
}

bool BattleService::IsFromWar(Actor* apActor) noexcept
{
    auto* pPrisoners = Find<TESFaction>(kPrisoners);
    return IsSoldier(apActor) || (apActor && pPrisoners && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, pPrisoners));
}

// ---- What the server says --------------------------------------------------------------------------------------------------

void BattleService::OnBattle(const NotifyBattle& acMessage) noexcept
{
    const auto cNow = Clock::now();
    m_heardAt = cNow;
    m_flags = acMessage.Flags;
    if (!BattleGround::Has(acMessage.City))
        return;
    const bool wasOn = m_isOn;
    if (m_isOn && acMessage.City != m_battle.City) // another one, before they heard how this one ended
    {
        FreePeople();
        Dismiss();
        m_isOn = false;
    }
    m_hasHeard = true;
    m_battle = acMessage;
    const bool cIsOn = acMessage.State == kCalled || acMessage.State == kFight;
    if (!acMessage.Relations.empty())
        m_relations = acMessage.Relations;
    for (const auto& called : acMessage.Names)
        m_names[called.Side] = {std::string(called.Name.c_str(), called.Name.size()), std::string(called.People.c_str(), called.People.size())};
    SetColumns(acMessage.Armies);
    if (cIsOn && !m_isOn)
    {
        Begin();
        SetApproach(true);
    }
    m_isOn = cIsOn;
    s_isBattle = m_isOn || AreMarching();
    if (!cIsOn && wasOn)
        End();
    TellOwners();

    const BattleGround& ground = BattleGround::Of(acMessage.City);
    s_isRaid = cIsOn && !acMessage.AreWeAttacking;
    s_canChildrenDie = acMessage.CanChildrenDie;
    const uint8_t cPeople = acMessage.AttackersMind >> 4 & 3; // War::Mind::Folk
    constexpr uint8_t cSpare = 1, cTake = 2;
    s_isHunt = cIsOn && (s_isRaid || (cPeople != cSpare && std::any_of(acMessage.People.begin(), acMessage.People.end(), [](uint8_t aFate) { return aFate != kAway; })));
    s_isWantedAlive = cPeople == cTake;
    s_hunted.clear();
    m_people.resize(ground.People.size());
    for (size_t i = 0; s_isHunt && i < ground.People.size() && i < acMessage.People.size(); ++i)
    {
        if (cPeople != cSpare && (acMessage.People[i] == kHome || acMessage.People[i] == kRunning) && (!ground.People[i].IsChild || (s_isRaid && s_canChildrenDie && cPeople != cTake)))
            s_hunted.insert(IdOf(ground.People[i]));
    }
    for (const auto& volunteer : acMessage.Volunteers)
    {
        if (const uint32_t cId = m_world.GetModSystem().GetGameId(volunteer.Who); s_isRaid && cId)
            s_hunted.insert(cId);
    }

    std::scoped_lock _(m_drawLock);
    const auto cCount = [&](uint8_t aFate) { return static_cast<uint32_t>(std::count(acMessage.People.begin(), acMessage.People.end(), aFate)); };
    const uint8_t cAttacks = acMessage.Side, cOwns = OwnerOf(acMessage, acMessage.City);
    const bool cIsCity = acMessage.City < BattleGround::All().size(), hasPeople = !ground.People.empty();
    const std::string cAttackers = PeopleOf(cAttacks), cOwners = PeopleOf(cOwns);
    m_board.IsShown = cIsOn || (acMessage.State != kIdle && m_endedAt && cNow - *m_endedAt < kResultStays);
    m_board.IsOver = !cIsOn;
    m_board.IsWon = acMessage.State == kWon;
    m_board.Attackers = acMessage.Attackers;
    m_board.AttackersLeft = acMessage.AttackersLeft;
    m_board.Defenders = acMessage.Defenders;
    m_board.DefendersLeft = acMessage.DefendersLeft;
    m_board.Saved = cCount(kSaved);
    m_board.Running = cCount(kHome) + cCount(kRunning);
    m_board.Dead = cCount(kDead);
    m_board.Taken = cCount(kTaken);
    m_board.HasPeople = s_isRaid || (!ground.People.empty() && cCount(kAway) < acMessage.People.size());
    m_board.AreWeAttacking = acMessage.AreWeAttacking;
    m_board.Hold = acMessage.Hold;
    m_board.Taking = acMessage.AreWeAttacking ? fmt::format("You are taking {}", ground.cpTop) : fmt::format("They are taking {}", ground.cpTop);
    const bool cIsTheirs = acMessage.Side == ground.Side; // they come for their own city
    if (cIsOn) // when it's over it belongs to somebody else
    {
        m_board.Enemies = Big(acMessage.AreWeAttacking ? cOwners : cAttackers);
        m_board.Allies = acMessage.AreWeAttacking ? cAttackers : cOwners;
        m_board.Title = !acMessage.AreWeAttacking ? fmt::format("{} is under attack", ground.cpName) : cIsTheirs ? fmt::format("Take {} back", ground.cpName) : fmt::format("The battle for {}", ground.cpName);
        if (acMessage.AreWeAttacking)
            m_board.Detail = acMessage.State == kCalled ? fmt::format("{} are gathering outside, in {}. Go there!", Big(cAttackers), DirectionOf(acMessage.From)) : fmt::format("Take the {}, all the way up to {}", cIsCity ? "city" : "points", ground.cpTop);
        else if (acMessage.State == kCalled)
            m_board.Detail = fmt::format("{} {} coming from {}. {} {}!", Big(NameOf(cAttacks)), Side(cAttacks).IsMany ? "are" : "is", DirectionOf(acMessage.From), hasPeople ? "Get the people up to" : "Hold every point up to", hasPeople ? ground.RefugeName() : ground.cpTop);
        else
            m_board.Detail = hasPeople ? (ground.cpHaven ? fmt::format("Keep the people alive until they reach {}, and hold {}", ground.cpHaven, ground.cpTop) : fmt::format("Keep the people alive until they reach {}, and hold it", ground.cpTop)) : fmt::format("Hold every point, and {} most of all", ground.cpTop);
    }
    else if (acMessage.State != kIdle)
    {
        const bool cIsWon = acMessage.State == kWon;
        if (acMessage.AreWeAttacking)
            m_board.Title = !cIsWon ? fmt::format("The attack on {} has failed", ground.cpName) : cIsTheirs ? fmt::format("{} is free", ground.cpName) : fmt::format("{} has fallen", ground.cpName);
        else
            m_board.Title = cIsWon ? fmt::format("{} stands", ground.cpName) : acMessage.State == kLost ? fmt::format("{} is lost", ground.cpName) : fmt::format("Nobody was left to fight for {}", ground.cpName);
        m_board.Detail = acMessage.Gold ? fmt::format("You get {} gold for it", acMessage.Gold) : cIsWon ? std::string() : fmt::format("It belongs to {} now", NameOf(cOwns));
    }
    m_board.Title = Big(m_board.Title);
}

// Whoever comes near a city sees whose it is, and hears it again only when that's news
void BattleService::TellOwners() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    m_toldOwners.resize(BattleRoad::kPlaces, 0xFF);
    for (size_t i = 0; i < BattleRoad::kPlaces && !m_battle.Owners.empty(); ++i)
    {
        if (!BattleGround::Has(i))
            continue;
        const BattleGround& ground = BattleGround::Of(i);
        const uint8_t cOwner = OwnerOf(m_battle, i);
        const uint8_t cKnown = m_toldOwners[i] == 0xFF ? ground.Side : m_toldOwners[i];
        const float cReach = i < BattleRoad::kVillages ? ground.Reach : kOnTheFarm;
        if (cOwner == cKnown || m_isOn || !pPlayer || !pPlayer->GetWorldSpace() || Flat(pPlayer->position, ToPoint(ground.Middle)) > cReach)
            continue;
        m_toldOwners[i] = cOwner;
        m_world.GetOverlayService().SendSystemMessage(cOwner == ground.Side ? fmt::format("{} is free again.", Big(ground.cpName)) : fmt::format("{} belongs to {} now.", Big(ground.cpName), NameOf(cOwner)));
    }
}

void BattleService::Begin() noexcept
{
    spdlog::info("Battle: it begins, {} attackers, host {}", m_battle.Attackers, m_battle.IsHost);
    m_endedAt.reset();
    m_isMarked = false;
    m_fighters.clear();
    m_roles.clear();
    s_soldiers.clear();
    m_outOfReach.clear();
    m_still.clear();
    const BattleGround& ground = BattleGround::Of(m_battle.City);
    m_people.assign(ground.People.size(), {});
    s_ledOut.clear();
    m_frames = 0;
    m_framesSince = Clock::now();
    m_world.GetOverlayService().SendSystemMessage(m_battle.AreWeAttacking ? fmt::format("{} march on {}! They gather outside, in {}.", Big(PeopleOf(m_battle.Side)), ground.cpName, DirectionOf(m_battle.From))
                                                                                  : fmt::format("{} is under attack from {}! {} {}.", Big(ground.cpName), DirectionOf(m_battle.From), ground.People.empty() ? "Hold every point up to" : "Get the people up to", ground.People.empty() ? ground.cpTop : ground.RefugeName()));
}

void BattleService::End() noexcept
{
    m_endedAt = Clock::now();
    const auto cCount = [&](uint8_t aFate) { return std::count(m_battle.People.begin(), m_battle.People.end(), aFate); };
    spdlog::info("Battle: it's over ({}), {} saved, {} dead", m_battle.State, cCount(kSaved), cCount(kDead));
    if (const Actor* pPlayer = PlayerCharacter::Get(); pPlayer && (m_battle.State == kWon || m_battle.State == kLost))
    {
        // The commander closest to the player says how it ended for him
        Actor* pBest = nullptr;
        const Known* pWho = nullptr;
        for (const auto& [formId, _] : m_commanders)
        {
            const auto it = m_roles.find(formId);
            Actor* pActor = it == m_roles.end() ? nullptr : Cast<Actor>(TESForm::GetById(formId));
            if (pActor && !pActor->IsDead() && (!pBest || Flat(pActor->position, pPlayer->position) < Flat(pBest->position, pPlayer->position)))
                pBest = pActor, pWho = &it->second;
        }
        if (pBest)
        {
            m_nextCall = {};
            CallOut(pBest, pWho->Side, (pWho->Is == Role::kDefender) == (m_battle.State == kWon) ? WarWords::kWon : WarWords::kLost);
        }
    }
    Celebrate();
    if (const BattleGround& ground = BattleGround::Of(m_battle.City); m_battle.State != kIdle && m_battle.City >= BattleGround::All().size())
    {
        const bool cIsTheirs = m_battle.Side == ground.Side, cIsWon = m_battle.State == kWon; // whoever attacks takes back what was theirs
        m_world.GetOverlayService().SendSystemMessage(m_battle.AreWeAttacking ? fmt::format("The battle is over: {} {}.", ground.cpName, !cIsWon ? "holds" : cIsTheirs ? "is free" : "has fallen") : fmt::format("The battle is over: {} {}.", ground.cpName, cIsWon ? "stands" : "is lost"));
    }
    else if (m_battle.State != kIdle) // called off
        m_world.GetOverlayService().SendSystemMessage(m_battle.AreWeAttacking ? fmt::format("The battle is over: {}.", m_battle.State != kWon ? "the attack has failed" : m_battle.Side == BattleGround::Of(m_battle.City).Side ? "the city is free" : "the city has fallen") : fmt::format("The battle is over: {} people saved, {} dead{}.", cCount(kSaved), cCount(kDead), cCount(kTaken) ? fmt::format(", {} taken away", cCount(kTaken)) : std::string()));
    FreePeople();
    Dismiss();
    s_ledOut.clear();
}

// Everybody goes back to their own life. The world remembers who is in the quest, so this is also for those another game or
// another day put in there
void BattleService::FreePeople() noexcept
{
    TESQuest* pQuest = Find<TESQuest>(kQuest);
    const auto& people = BattleGround::Of(m_battle.City).People;
    for (size_t i = 0; pQuest && i < pQuest->aliases.length; ++i)
    {
        Call("ReferenceAlias", "Clear", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[i]));
        const bool hadRole = i < m_people.size() && i < people.size() && std::exchange(m_people[i].HasRole, false);
        if (Actor* pActor = hadRole ? Cast<Actor>(TESForm::GetById(IdOf(people[i]))) : nullptr; hadRole && pActor && pActor->GetNiNode() && !pActor->IsDead())
            Call<Actor>("Actor", "EvaluatePackage", pActor);
    }
    m_areFree = true;
}

void BattleService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    if (m_isOn)
        End();
    Dismiss();
    ForgetSquads();
    for (auto& [_, tower] : m_towers)
        TakeTower(tower);
    m_towers.clear();
    m_climbers.clear();
    m_rowPlaces.clear();
    m_retreating.clear();
    m_garrisoned.clear();
    m_pRowsAt = nullptr;
    m_bowmen.clear();
    m_noClimb.clear();
    m_workers.clear();
    m_jobs.clear();
    m_runners.clear();
    m_onLadder.clear();
    m_isOn = false;
    SetColumns({});
    m_areFree = false;
    m_toldOwners.clear();
    m_relations.clear();
    m_related.clear();
    m_names.clear();
    m_peace.clear();
    m_townGuards.clear();
    m_fallen.clear();
    m_deadCaptains.clear();
    m_calls.clear();
    for (const auto& [formId, spell] : std::exchange(m_inspired, {}))
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(formId));
        auto* pSpell = TESForm::GetById(spell);
        if (pActor && pSpell)
            Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, pActor, pSpell);
    }
    EndCasts();
    m_isPlayerFree = false;
    TakeFlagsAway();
    m_flags.clear();
    m_battle = {};
    m_hasHeard = m_hasToldCities = false;
    m_endedAt.reset();
    m_fighters.clear();
    m_roles.clear();
    s_soldiers.clear();
    s_isRaid = s_isBattle = s_isHunt = false;
    s_hunted.clear();
    std::scoped_lock _(m_drawLock);
    m_board = {};
}

void BattleService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    m_deadCaptains.erase(acEvent.FormId);
    m_marching.erase(acEvent.FormId);
    m_watchMarks.erase(acEvent.FormId);
    m_ranked.erase(acEvent.FormId);
    m_party.erase(acEvent.FormId);
    m_calls.erase(acEvent.FormId);
    m_roles.erase(acEvent.FormId); // the number is used again for somebody else
    s_soldiers.erase(acEvent.FormId);
    s_undying.erase(acEvent.FormId);
    std::erase_if(m_castSpells, [&](const auto& acEntry) { return acEntry.first.first == acEvent.FormId; });
    for (auto& [_, running] : m_casting)
        running.On.erase(acEvent.FormId);
    m_still.erase(acEvent.FormId);
    m_captives.erase(acEvent.FormId);
    m_townGuards.erase(acEvent.FormId);
    m_turned.erase(acEvent.FormId);
    m_fighters.erase(acEvent.FormId);
}

// ---- Every half second -----------------------------------------------------------------------------------------------------

namespace
{
// Whoever finds no way three times in a row is set down further on along it by the game, also behind a gate that is shut. While they fight
// for a place we look after those who get nowhere, see StormGate and SendTo
void LetGameMoveThem(bool aMay) noexcept
{
    static Setting* s_pSetting = INISettingCollection::Get()->GetSetting("bWarpOnConsecutiveFailures:Pathfinding");
    static bool s_was = s_pSetting && s_pSetting->data != 0;
    static bool s_may = true;
    if (!s_pSetting || !s_was || s_may == aMay)
        return;
    s_may = aMay;
    s_pSetting->data = aMay ? 1 : 0;
    spdlog::info("Battle: the game itself {} whoever finds no way", aMay ? "moves" : "doesn't move");
}
} // namespace

void BattleService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (m_isOn && PlayerCharacter::Get() && PlayerCharacter::Get()->parentCell)
        UpdateSigns();
    TellFrames(cNow);
    UpdateWheel(cNow);
    UpdateOutposts(cNow); // every picture: somebody may be on a ladder
    UpdateShadows(cNow);
    UpdateRunners(cNow);
    if (cNow < m_nextStep)
        return;
    m_nextStep = cNow + kStep;
    LetGameMoveThem(!m_isOn && !AreMarching());
    const bool cStandsStill = HasStoodStill(cNow);
    UpdateTowns(cNow);
    UpdateFlags();
    UpdateRelations();
    UpdateTownGuards();
    UpdateConjured();
    NameCommanders();
    NameSoldiers();
    UpdateChecks();
    UpdateHeads();
    UpdateHelp(cNow);
    UpdateNeutral(cNow);
    UpdateRivals(cNow);
    UpdateAnswers(cNow);
    UpdateMoves(cNow);
    UpdateCaptains(cNow);
    UpdateCasts(cNow);
    UpdateParty(cNow);
    UpdateCommanders(cNow);
    UpdateOrders(cNow);
    UpdateCaptives(cNow);
    TellCities();
    {
        BoardExtra extra = m_transport.IsOnline() ? LookOut(m_world, m_board.IsShown, m_battle) : BoardExtra{};
        std::scoped_lock _(m_drawLock);
        s_extra = std::move(extra);
    }
    if (!m_isOn && !m_areFree && m_hasHeard && m_transport.IsOnline() && PlayerCharacter::Get() && PlayerCharacter::Get()->parentCell && !SharedCharacter::IsLoadingScreenUp())
        FreePeople();
    if (AreMarching() && cNow - m_heardAt > 15s)
    {
        SetColumns({});
        s_isBattle = m_isOn;
    }
    if (!AreMarching() && !m_tied.empty())
        UpdateLed(cNow);
    if (!m_isOn && !AreMarching() && !m_endedAt)
        return;
    if (m_isOn && cNow - m_heardAt > 15s) // the server went away in the middle of it
    {
        spdlog::warn("Battle: nothing heard for a while, it's over here");
        m_isOn = s_isRaid = s_isBattle = s_isHunt = false;
        End();
    }
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || cStandsStill || !m_transport.IsOnline())
        return;

    if (m_isOn)
    {
        if (!m_isMarked)
            PlaceMarkers();
        UpdateVolunteers();
        UpdateFighters(cNow);
        UpdatePeople(cNow);
    }
    else if (AreMarching())
        UpdateFighters(cNow);
    else
        SendHome(cNow);
    ClearField(cNow);
    if (m_endedAt && cNow - *m_endedAt > kResultStays)
    {
        std::scoped_lock _(m_drawLock);
        m_board.IsShown = false;
    }
    if (m_endedAt && cNow - *m_endedAt > 5min)
        m_endedAt.reset();
}

// Nobody takes a step while the map is open, a world loads or the game hangs. Whoever has stood there all that time isn't
// stuck: they'd give up their way, their fight or their horse for nothing (29/12, 05:36, the map open in both games)
bool BattleService::HasStoodStill(Clock::time_point aNow) noexcept
{
    const auto cLost = m_steppedAt == Clock::time_point{} ? Clock::duration{} : aNow - m_steppedAt;
    m_steppedAt = aNow;
    const UI* pUI = UI::Get();
    const bool cIsStopped = SharedCharacter::IsLoadingScreenUp() || (pUI && pUI->IsGamePaused());
    if (!cIsStopped && cLost < kHangs)
        return false;
    const auto cLater = [&](Clock::time_point& aSince) {
        if (aSince != Clock::time_point{})
            aSince = std::min(aSince + cLost, aNow);
    };
    for (auto& [_, fighter] : m_fighters)
    {
        for (Clock::time_point* pSince : {&fighter.MovedAt, &fighter.ArrivedAt, &fighter.FightAt, &fighter.ActedAt})
            cLater(*pSince);
    }
    for (auto& [_, still] : m_still)
    {
        cLater(still.Since);
        cLater(still.SeenAt);
    }
    for (Dweller& dweller : m_people)
        cLater(dweller.MovedAt);
    return cIsStopped;
}

// The server brings fewer fighters at once when it gets too much for somebody's game
void BattleService::TellFrames(Clock::time_point aNow) noexcept
{
    ++m_frames;
    const auto cTime = aNow - m_framesSince;
    if (cTime < kFramesEvery)
        return;
    const float cFrames = static_cast<float>(m_frames) / std::chrono::duration<float>(cTime).count();
    m_frames = 0;
    m_framesSince = aNow;
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!m_isOn || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;
    RequestBattle request{};
    request.City = m_battle.City;
    request.Frames = static_cast<uint8_t>(std::clamp(cFrames, 1.f, 255.f));
    m_transport.Send(request);
}

void BattleService::TellCities() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (m_hasToldCities || !m_hasHeard || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell)
        return;
    m_hasToldCities = true;
    const auto cGrounds = BattleGround::All();
    for (size_t i = 0; i < cGrounds.size(); ++i)
    {
        RequestBattle request{};
        request.City = static_cast<uint8_t>(i);
        if (m_world.GetModSystem().GetServerModId(WorldOf(cGrounds[i]), request.CityWorld))
            m_transport.Send(request);
    }
}

// ---- Cities that were lost -------------------------------------------------------------------------------------------------

bool BattleService::IsRunElsewhere(uint32_t aFormId) const noexcept
{
    const auto cView = m_world.view<FormIdComponent, RemoteComponent>();
    return std::any_of(cView.begin(), cView.end(), [&](auto aEntity) { return cView.template get<FormIdComponent>(aEntity).Id == aFormId; });
}

void BattleService::UpdateTowns(Clock::time_point aNow) noexcept
{
    if (aNow < m_nextTown || !m_hasHeard || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextTown = aNow + kTownsEvery;
    const auto cGrounds = BattleGround::All();
    for (size_t i = 0; i < cGrounds.size() && i < m_battle.Owners.size(); ++i)
    {
        // The last ones of the battle are still there for a while
        const bool cIsTaken = m_battle.Owners[i] != cGrounds[i].Side;
        if (!cIsTaken || i != m_battle.City || !m_endedAt || aNow - *m_endedAt > 20s)
            UpdateTown(i, cIsTaken);
    }
    for (size_t i = BattleRoad::kVillages; i < BattleRoad::kPlaces && !m_battle.Owners.empty(); ++i)
    {
        const bool cIsTaken = OwnerOf(m_battle, i) != BattleGround::Of(i).Side;
        if (!cIsTaken || i != m_battle.City || !m_endedAt || aNow - *m_endedAt > 20s)
            UpdateWatch(i, cIsTaken);
    }
    UpdateTurned();
    UpdateHalls();
}

// A leader who is out with his army, on the road or dead isn't at home. The number in the global is saved together with that, so a world
// from another day is put right too, and whoever Skyrim itself has sent away stays away
void BattleService::UpdateHalls() noexcept
{
    auto* pAway = Find<TESGlobal>(kLeadersAway);
    if (!pAway || m_battle.Owners.empty())
        return;
    const auto cWas = static_cast<uint32_t>(pAway->f);
    uint32_t away = cWas;
    for (size_t i = 0; i < BattleLeader::All().size(); ++i)
    {
        const uint32_t cBit = 1u << i;
        if (((m_battle.Away ^ away) & cBit) == 0)
            continue;
        const BattleLeader& leader = BattleLeader::All()[i];
        const Mod* pMod = ModManager::Get()->GetByName(leader.cpPlugin);
        auto* pLeader = pMod && pMod->IsLoaded() ? Cast<TESObjectREFR>(TESForm::GetById(pMod->GetFormId(leader.Id))) : nullptr;
        if (!pLeader)
            continue;
        if (away & cBit)
        {
            if (pLeader->IsDisabled())
                pLeader->Enable();
        }
        else if (pLeader->IsDisabled() || pLeader->GetNiNode()) // nobody vanishes in front of a player
            continue;
        else
            pLeader->Disable();
        away ^= cBit;
        spdlog::info("Battle: {} {}", leader.cpName, away & cBit ? "is out, his place is empty" : "is at home again");
    }
    if (away != cWas)
        pAway->f = static_cast<float>(away);
}

// Whoever lives in a city that the vampires have is one of them, until somebody else has it. They stay who they are: their race would
// need another head. Every game shows the eyes on its own, the one that runs them gives them the spell
void BattleService::UpdateTurned() noexcept
{
    const auto cGrounds = BattleGround::All();
    const auto cTurns = [&](size_t aCity) { return aCity < m_battle.Owners.size() && Side(m_battle.Owners[aCity]).TurnsPeople; };
    bool isAny = !m_turned.empty();
    for (size_t i = 0; i < cGrounds.size(); ++i)
        isAny = isAny || cTurns(i);
    TESForm* pSpell = TESForm::GetById(kDrainsLife);
    if (!isAny && m_isChecked)
        return;
    std::vector<uint32_t> everybody;
    for (const auto entity : m_world.view<FormIdComponent>())
        everybody.push_back(m_world.get<FormIdComponent>(entity).Id);
    for (const uint32_t id : everybody)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(id));
        if (!pActor || !pActor->GetNiNode() || pActor->IsDead() || RoleOf(pActor) != Role::kPerson || Ask<bool, Actor>("Actor", "IsChild", false, pActor))
            continue;
        const auto* pLaw = Ask<TESFaction*, Actor>("Actor", "GetCrimeFaction", nullptr, pActor);
        size_t city = 0;
        for (; city < cGrounds.size(); ++city)
        {
            if ((pLaw && std::find(std::begin(kLaws[city]), std::end(kLaws[city]), pLaw->formID) != std::end(kLaws[city])) || std::any_of(cGrounds[city].People.begin(), cGrounds[city].People.end(), [&](const auto& acPerson) { return acPerson.Id == id; }))
                break;
        }
        const bool cIsOne = city < cGrounds.size() && cTurns(city);
        const auto it = m_turned.find(id);
        const auto* pBase = Cast<TESNPC>(pActor->baseForm);
        if (cIsOne && (it == m_turned.end() || it->second != pActor->GetNiNode())) // their body was made again, with the eyes they had before
        {
            uint32_t eyes = kVampireEyes;
            for (const auto& beast : kBeastEyes)
            {
                if (pActor->race && pActor->race->formID == beast.RaceId)
                    eyes = pBase && Ask<int32_t, TESNPC>("ActorBase", "GetSex", 0, pBase) == 1 ? beast.Female : beast.Male;
            }
            if (TESForm* pEyes = TESForm::GetById(eyes))
                Call<Actor, TESForm*>("Actor", "SetEyeTexture", pActor, pEyes);
            if (it == m_turned.end())
                spdlog::info("Battle: {:X} is a vampire now, like everybody in {}", id, cGrounds[city].cpName);
            m_turned[id] = pActor->GetNiNode();
            if (IsOwn(id) && pSpell)
                Ask<bool, Actor, TESForm*, bool>("Actor", "AddSpell", false, pActor, pSpell, false);
        }
        else if (!cIsOne && (it != m_turned.end() || !m_isChecked))
        {
            const BGSHeadPart* pPart = it != m_turned.end() && pBase ? const_cast<TESNPC*>(pBase)->GetHeadPart(kEyes) : nullptr;
            if (pPart && pPart->textureSet)
                Call<Actor, TESForm*>("Actor", "SetEyeTexture", pActor, pPart->textureSet);
            // Who was one before still is: what comes from their own record can't be taken away like this
            if (IsOwn(id) && pSpell)
                Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, pActor, pSpell);
            if (it != m_turned.end())
            {
                spdlog::info("Battle: {:X} is no vampire any more", id);
                m_turned.erase(it);
            }
        }
    }
    m_isChecked = true; // nobody is left over from a game that ended while they were
}

// In a new game the first ones stand there. Once the civil war has given the city to the other side, its Jarl is another one
size_t BattleService::WhoseGuards(size_t aCity) const noexcept
{
    const BattleGround& ground = BattleGround::Of(aCity);
    const Actor* pFirst = ground.Jarls.empty() ? nullptr : Cast<Actor>(TESForm::GetById(ground.Jarls[0]));
    auto* pJarls = Cast<TESFaction>(TESForm::GetById(kIsJarl));
    return pFirst && pJarls && !Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", true, pFirst, pJarls) ? 1 : 0;
}

// The guards the game or a city mod has there go when somebody else takes the place, and come back with it. Nothing else ever sends
// them away, so what a world from another day has is put right by looking at them
void BattleService::UpdateWatch(size_t aPlace, bool aIsTaken) noexcept
{
    const BattleGround::Watch cWatch = BattleGround::WatchOf(aPlace);
    const BattleMuster* pPost = BattleMuster::At(aPlace);
    if (cWatch.Men.empty() || !pPost)
        return;
    uint32_t changed = 0;
    const auto cSet = [&](TESObjectREFR* apRef, bool aIsThere) {
        if (!apRef || apRef->IsDisabled() != aIsThere)
            return;
        if (aIsThere)
            apRef->Enable();
        else
            apRef->Disable();
        ++changed;
    };
    for (const BattleGround::Watchman& man : cWatch.Men)
    {
        if (man.Party != 2)
            continue;
        const Mod* pMod = man.cpMod ? ModManager::Get()->GetByName(man.cpMod) : nullptr;
        if (const uint32_t cId = !man.cpMod ? man.Id : pMod && pMod->IsLoaded() ? pMod->GetFormId(man.Id) : 0; cId)
            cSet(Cast<TESObjectREFR>(TESForm::GetById(cId)), !aIsTaken);
    }
    TESObjectREFR* pMarks[2]{};
    for (size_t i = 0; i < 2; ++i)
        pMarks[i] = cWatch.Marks[i] ? Cast<TESObjectREFR>(TESForm::GetById(cWatch.Marks[i])) : nullptr;
    if (aIsTaken)
    {
        cSet(pMarks[0], false);
        cSet(pMarks[1], false);
    }
    else if (cWatch.AtOnce && (!pMarks[0] || pMarks[0]->IsDisabled()) && (!pMarks[1] || pMarks[1]->IsDisabled()))
        cSet(pMarks[WhoseGuards(pPost->City)], true);
    if (changed)
        spdlog::info("Battle: the own guards of {} are {}", BattleGround::Of(aPlace).cpName, aIsTaken ? "gone" : "back");
}

// Every game does this for itself, from what the server says. The number in the city's global is saved together with everything it
// changed, so a world from another day is put right as well
void BattleService::UpdateTown(size_t aCity, bool aIsTaken) noexcept
{
    const BattleGround& ground = BattleGround::Of(aCity);
    auto* pHeld = Find<TESGlobal>(aCity ? kHeld + static_cast<uint32_t>(aCity) : kHeldWhiterun);
    if (!pHeld || ground.Garrisons.size() < 4)
        return;
    // Two for each of the two sides that Skyrim itself can give the city to. Some have only one
    const auto cMark = [&](size_t aIndex) { return ground.Garrisons[aIndex] ? Cast<TESObjectREFR>(TESForm::GetById(ground.Garrisons[aIndex])) : nullptr; };
    if (aIsTaken)
    {
        for (size_t i = 0; i < 4; ++i)
        {
            if (auto* pMark = cMark(i); pMark && !pMark->IsDisabled())
            {
                pMark->Disable();
                spdlog::info("Battle: the own guards of {} are gone ({:X})", ground.cpName, pMark->formID);
            }
        }
    }
    else if (pHeld->f != 0.f)
    {
        bool isAnyone = false;
        for (size_t i = 0; i < 4; ++i)
            isAnyone = isAnyone || (cMark(i) && !cMark(i)->IsDisabled());
        const size_t cWhose = WhoseGuards(aCity) * 2;
        for (size_t i = cWhose; !isAnyone && i < cWhose + 2; ++i)
        {
            if (auto* pMark = cMark(i))
            {
                pMark->Enable();
                spdlog::info("Battle: the own guards of {} are back ({:X})", ground.cpName, pMark->formID);
            }
        }
    }
    pHeld->f = aIsTaken ? m_battle.Owners[aCity] + 1.f : 0.f;
}

uint8_t BattleService::RelationOf(uint8_t aOne, uint8_t aOther) const noexcept
{
    // First 0 and 1, then 0 and 2 up to the last two
    const size_t cSides = BattleSide::All().size(), cOne = std::min(aOne, aOther), cOther = std::max(aOne, aOther);
    const size_t cAt = cOne * (2 * cSides - cOne - 1) / 2 + cOther - cOne - 1;
    return aOne == aOther ? static_cast<uint8_t>(kAlly) : cOther < cSides && cAt < m_relations.size() ? m_relations[cAt] : static_cast<uint8_t>(kNeutral);
}

void BattleService::UpdateRelations() noexcept
{
    if (m_relations.empty() || !m_transport.IsOnline() || !PlayerCharacter::Get() || !PlayerCharacter::Get()->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;
    const auto cRelate = [&](uint32_t aOne, uint32_t aOther, uint8_t aRelation) {
        const auto [it, isNew] = m_related.try_emplace({aOne, aOther}, aRelation);
        const uint8_t cBefore = isNew ? aRelation : std::exchange(it->second, aRelation);
        if (!isNew && cBefore == aRelation)
            return;
        if (cBefore == kEnemy && aRelation != kEnemy)
            m_peace.emplace_back(aOne, aOther);
        const auto* pOne = Cast<TESFaction>(TESForm::GetById(aOne));
        auto* pOther = Cast<TESFaction>(TESForm::GetById(aOther));
        if (!pOne || !pOther)
            return;
        if (aRelation == kAlly)
            Call<TESFaction, TESFaction*, bool, bool>("Faction", "SetAlly", pOne, pOther, false, false);
        else // and neither of them means it: that's neutral
            Call<TESFaction, TESFaction*, bool, bool>("Faction", "SetEnemy", pOne, pOther, aRelation == kNeutral, aRelation == kNeutral);
    };
    const auto cSides = static_cast<uint8_t>(BattleSide::All().size());
    const auto cGrounds = BattleGround::All();
    const uint8_t cCovenant = Covenant();
    const uint32_t cGuards = TownGuards();
    const BattleMuster* pStormed = m_isOn ? BattleMuster::At(m_battle.City) : nullptr;
    const size_t cLaws = pStormed && m_battle.City >= BattleRoad::kVillages ? pStormed->City : m_battle.City; // the guards of a village answer to its city
    for (uint8_t one = 0; one < cSides; ++one)
    {
        const uint32_t cOne = FormOf(kSides + one);
        for (uint8_t other = one + 1; other < cSides && cOne; ++other)
            cRelate(cOne, FormOf(kSides + other), RelationOf(one, other));
        if (cGuards && cOne && one != cCovenant)
            cRelate(cOne, cGuards, RelationOf(one, cCovenant));
        for (size_t city = 0; city < cGrounds.size() && cOne; ++city)
        {
            const bool cIsAttacking = m_isOn && cLaws == city && m_battle.Side == one;
            for (const uint32_t cLaw : kLaws[city])
            {
                if (cLaw)
                {
                    // The law factions hold everybody who lives there, so a war of their sides alone must not make farmers and visitors fair game.
                    // Guards still help whoever is theirs when those are attacked
                    const uint8_t cTies = RelationOf(one, cGrounds[city].Side);
                    cRelate(cOne, cLaw, static_cast<uint8_t>(cIsAttacking ? kEnemy : cTies == kEnemy ? kNeutral : cTies));
                }
            }
        }
    }
    // The plugin has them as enemies of every player
    for (const uint32_t cRole : {kRaiders, kHolders})
    {
        for (const uint32_t cWho : {0xDB1u, 0x5A1A4u, 0x5C84Eu, 0x84D1Bu, 0xA2C8Du}) // the player, their allies, followers and housecarls
        {
            if (const uint32_t cFaction = FormOf(cRole))
                cRelate(cFaction, cWho, static_cast<uint8_t>(m_areFoes ? kEnemy : kNeutral));
        }
    }
}

void BattleService::UpdateTownGuards() noexcept
{
    auto* pGuards = Cast<TESFaction>(TESForm::GetById(TownGuards()));
    const uint8_t cCovenant = Covenant();
    bool hasEnemy = false;
    for (uint8_t side = 0; side < BattleSide::All().size() && !m_relations.empty(); ++side)
        hasEnemy = hasEnemy || RelationOf(side, cCovenant) == kEnemy;
    const auto cPeace = std::exchange(m_peace, {});
    if (!pGuards || (!hasEnemy && m_townGuards.empty() && cPeace.empty()))
        return;
    const auto cIsIn = [](const Actor* apActor, TESForm* apFaction) { return apFaction && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, Cast<TESFaction>(apFaction)); };
    ForEachNear([&](Actor* apActor) {
        if (apActor->IsDead() || (apActor->GetExtension() && apActor->GetExtension()->IsPlayer()))
            return;
        if (const Actor* pTarget = cPeace.empty() || !apActor->IsInCombat() ? nullptr : apActor->GetCombatTarget())
        {
            for (const auto& [one, other] : cPeace)
            {
                auto *pOne = TESForm::GetById(one), *pOther = TESForm::GetById(other);
                if ((cIsIn(apActor, pOne) && cIsIn(pTarget, pOther)) || (cIsIn(apActor, pOther) && cIsIn(pTarget, pOne)))
                {
                    spdlog::info("Battle: {:X} stops fighting {:X}, there is peace", apActor->formID, pTarget->formID);
                    apActor->StopCombat();
                    break;
                }
            }
        }
        const auto it = m_townGuards.find(apActor->formID);
        const bool cLooksOut = hasEnemy && cIsIn(apActor, pGuards);
        if (cLooksOut == (it != m_townGuards.end()))
            return;
        if (cLooksOut)
        {
            const std::pair<float, float> cBefore{apActor->GetActorValue(ActorValueInfo::kAggression), apActor->GetActorValue(ActorValueInfo::kConfidence)};
            m_townGuards.emplace(apActor->formID, cBefore);
            if (cBefore.first < 1.f)
                apActor->SetActorValue(ActorValueInfo::kAggression, 1.f);
            if (cBefore.second < 4.f)
                apActor->SetActorValue(ActorValueInfo::kConfidence, 4.f);
            return;
        }
        apActor->SetActorValue(ActorValueInfo::kAggression, it->second.first);
        apActor->SetActorValue(ActorValueInfo::kConfidence, it->second.second);
        m_townGuards.erase(it);
    });
}

std::string BattleService::NameOf(uint8_t aSide) const noexcept
{
    const auto it = m_names.find(aSide);
    return it != m_names.end() && !it->second.first.empty() ? it->second.first : Side(aSide).cpName;
}

std::string BattleService::PeopleOf(uint8_t aSide) const noexcept
{
    const auto it = m_names.find(aSide);
    return it != m_names.end() && !it->second.second.empty() ? it->second.second : Side(aSide).cpMen;
}

// Where the soldiers and the people go: their packages follow these markers
void BattleService::PlaceMarkers() noexcept
{
    const BattleGround& ground = BattleGround::Of(m_battle.City);
    auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_battle.CityWorld)));
    auto* pInside = Cast<TESObjectCELL>(TESForm::GetById(IdOf(ground.Inside)));
    TESQuest* pQuest = Find<TESQuest>(kQuest);
    if (!pWorld || !pQuest || (ground.Inside.CellId && !pInside))
    {
        static bool s_hasTold = false;
        if (!std::exchange(s_hasTold, true))
            spdlog::error("Battle: can't set it up here, world {} inside {} quest {}", pWorld != nullptr, pInside != nullptr, pQuest != nullptr);
        return;
    }
    if (pQuest->IsStopped())
    {
        bool isStarted = false;
        pQuest->EnsureQuestStarted(isStarted, true);
        spdlog::info("Battle: the quest wasn't running, started {}", isStarted);
    }
    for (size_t i = 0; i < ground.Goals.size(); ++i)
    {
        const auto* pMark = Find<TESObjectREFR>(kFirstMark + static_cast<uint32_t>(i));
        const NiPoint3 cAt = ToPoint(ground.Goals[i]);
        TESObjectCELL* pCell = CellAt(pWorld, cAt);
        if (!pMark || !pCell)
        {
            spdlog::error("Battle: goal {} has no place", i);
            continue;
        }
        pMark->MoveTo(pCell, cAt);
    }
    if (const auto* pMark = Find<TESObjectREFR>(kShelterMark); pMark && pInside)
        pMark->MoveTo(pInside, ToPoint(ground.Inside.At));
    m_isMarked = true;
    spdlog::info("Battle: {} goals set in {:X}", ground.Goals.size(), pWorld->formID);
}

BattleService::Role BattleService::RoleOf(Actor* apActor) noexcept
{
    if (const auto it = m_roles.find(apActor->formID); it != m_roles.end())
        return it->second.Is;
    Role role = Role::kNobody;
    bool canWalk = true;
    auto* pExtension = apActor->GetExtension();
    const auto cIsIn = [&](uint32_t aFaction) {
        auto* pFaction = Find<TESFaction>(aFaction);
        return pFaction && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, pFaction);
    };
    TESForm* pPerson = TESForm::GetById(kIsPerson);
    if (pExtension && pExtension->IsPlayer())
        return Role::kPlayer; // not kept: the number can become a player's body later
    if (cIsIn(kPrisoners))
        return Role::kNobody; // not kept, they may just have been a soldier
    if (cIsIn(kRaiders) || cIsIn(kHolders))
        role = Role::kRaider;
    else if (cIsIn(kDefenders) || cIsIn(kSoldiers))
        role = Role::kDefender;
    else if (cIsIn(kGarrison)) // of a city that was taken: against the players only when those come for it
    {
        role = m_battle.AreWeAttacking ? Role::kRaider : Role::kDefender;
        canWalk = false;
    }
    else if (!s_canChildrenDie && Ask<bool, Actor>("Actor", "IsChild", false, apActor))
        role = Role::kNobody; // nobody goes for them
    else if (pPerson && Ask<bool, TESForm>("Form", "HasKeyword", false, static_cast<const TESForm*>(apActor), pPerson))
        role = Role::kPerson;
    // A copy from another game gets its factions a moment after its body, until then it only looks like one of the people
    const bool cIsSoldier = role == Role::kRaider || role == Role::kDefender;
    uint8_t side = 0;
    while (cIsSoldier && side < BattleSide::All().size() && !cIsIn(kSides + side))
        ++side;
    const uint8_t cRank = !cIsSoldier ? 0 : cIsIn(kCaptains) ? 2 : cIsIn(kElites) ? 1 : 0;
    if (apActor->formID < 0xFF000000 || cIsSoldier)
        m_roles.emplace(apActor->formID, Known{role, canWalk, cIsSoldier && side < BattleSide::All().size() ? side : uint8_t{0xFF}, cRank});
    if (role == Role::kRaider || (cIsSoldier && m_isOn)) // friends on the road have the time for a word
        s_soldiers.insert(apActor->formID);
    return role;
}

namespace
{
// Their kind as the balance of the war counts them, -1 for a captain
int KindIn(uint8_t aKind) noexcept
{
    if (aKind & BattleSide::kHealer)
        return 6 + std::min(aKind & 7, 2);
    const int cPlain = aKind & 7;
    return cPlain == BattleSide::kCaptain ? -1 : std::min(cPlain, 5);
}

void Hurt(Actor* apActor, float aHealth) noexcept
{
    const float cNow = apActor->GetActorValue(ActorValueInfo::kHealth);
    if (cNow <= aHealth + 1.f)
        return; // somebody else has to finish them
    apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, cNow - aHealth);
    World::Get().GetRunner().Trigger(HealthChangeEvent(apActor->formID, -aHealth));
}
} // namespace

uint8_t BattleService::MindOf(Role aRole) const noexcept
{
    if (!m_isOn || (aRole != Role::kRaider && aRole != Role::kDefender))
        return 0;
    return (aRole == Role::kDefender) != m_battle.AreWeAttacking ? m_battle.DefendersMind : m_battle.AttackersMind;
}

// A name of our own over somebody's head. A soldier from a levelled body can have the plain "Stormcloak Soldier" written on them already
// (LeveledNpcSystem does that so both games read the same): that one is written over, or they'd never get a name (failed test of 1/1)
static void PutName(Actor* apActor, const std::string& acName) noexcept
{
    auto* pText = Cast<ExtraTextDisplayData>(apActor->extraData.GetByType(ExtraDataType::TextDisplayData));
    if (!pText)
    {
        apActor->extraData.Add(ExtraDataType::TextDisplayData, ExtraTextDisplayData::Create(acName.c_str()));
        return;
    }
    pText->DisplayName.Set(acName.c_str());
    pText->usCustomNameLength = static_cast<uint16_t>(acName.size());
    pText->pDisplayNameText = nullptr;
    pText->pOwnerQuest = nullptr;
    pText->iOwnerInstance = -2;
}

static std::string NameOnThem(Actor* apActor) noexcept
{
    const auto* pText = Cast<ExtraTextDisplayData>(apActor->extraData.GetByType(ExtraDataType::TextDisplayData));
    const char* cpName = pText && pText->usCustomNameLength > 0 ? pText->DisplayName.AsAscii() : nullptr;
    return cpName ? cpName : "";
}

// Everybody sees the same man: his body comes from the list of his side, his name from the server
void BattleService::NameCommanders() noexcept
{
    for (const NotifyBattle::Titled& titled : m_battle.Titles)
    {
        Actor* pActor = titled.Name.empty() ? nullptr : BodyOf(titled.Id);
        if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || NameOnThem(pActor) == titled.Name.c_str())
            continue;
        PutName(pActor, titled.Name.c_str());
        spdlog::info("Battle: {:X} is {}", pActor->formID, titled.Name.c_str());
    }
}

std::string BattleService::NatureOf(const Actor* apSoldier) const noexcept
{
    const auto it = apSoldier ? m_souls.find(apSoldier->formID) : m_souls.end();
    if (it == m_souls.end())
        return {};
    const char* cpRace = apSoldier->race ? apSoldier->race->value.AsAscii() : nullptr;
    return SoldierNames::Nature(it->second.Side, cpRace ? cpRace : "", static_cast<SoldierNames::Rank>(it->second.Rank), it->second.No);
}

// 1/1/2027: "every soldier gets a unique name that fits their faction, plus a bit of personality by rank". Names and words only:
// nothing of this touches how anybody fights
void BattleService::NameSoldiers() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextNames)
        return;
    m_nextNames = cNow + 1s;
    const uint32_t cOurs = FormOf(kRaiders) - kRaiders; // of TogetherBattles
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    std::map<uint32_t, Soul> souls;
    for (const NotifyBattle::Numbered& soldier : m_battle.Soldiers)
    {
        Actor* pActor = BodyOf(soldier.Id);
        if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || !pActor->baseForm)
            continue;
        const uint32_t cBase = pActor->baseForm->formID;
        const auto cWho = cOurs && cBase >> 24 == cOurs >> 24 ? BattleSide::WhoIs(cBase & 0xFFFFFF) : std::nullopt;
        if (!cWho || cWho->Is >= BattleSide::kRuler || cWho->Side >= SoldierNames::kSides)
            continue;
        const uint8_t cKind = static_cast<uint8_t>(cWho->Kind & ~BattleSide::kBetter);
        const bool cIsCaptain = cKind == BattleSide::kCaptain, cIsElite = cKind == BattleSide::kElite || cKind == BattleSide::kEliteBow;
        const bool cIsBetter = (cWho->Kind & BattleSide::kBetter) != 0;
        const auto cRank = cIsCaptain ? SoldierNames::kCaptain : cIsElite ? SoldierNames::kVeteran : cIsBetter ? SoldierNames::kSoldier : SoldierNames::kRecruit;
        souls[pActor->formID] = {static_cast<uint8_t>(cRank), soldier.No, static_cast<uint8_t>(cWho->Side)};
        // Ours has the rank after a comma. "Traveller" is somebody who isn't to be known
        if (const std::string cOn = NameOnThem(pActor); cOn != "Traveller" && cOn.find(", ") == std::string::npos)
        {
            const auto cTitle = cIsCaptain ? WarRanks::kCommander : cIsElite ? WarRanks::kElite : cIsBetter ? WarRanks::kSoldier : WarRanks::kRecruit;
            const auto* pNpc = Cast<TESNPC>(pActor->baseForm);
            const bool cIsWoman = pNpc && pNpc->actorData.actorBaseFlags & 1;
            // by the race of the body, and by the side for a race there are no names for
            const char* cpRace = pActor->race ? pActor->race->value.AsAscii() : nullptr;
            std::string name = SoldierNames::OfRace(cpRace ? cpRace : "", cWho->Side, cIsWoman, soldier.No);
            if (name.empty())
                name = SoldierNames::Of(cWho->Side, cIsWoman, soldier.No);
            const std::string cName = name + ", " + WarRanks::Of(cWho->Side, cTitle);
            PutName(pActor, cName);
        }
        // A word to their commander who stands with them, outside a fight: one at a time, and each of them seldom
        if (cNow >= m_nextGreet && pPlayer && !pPlayer->IsInCombat() && !pActor->IsInCombat() && Flat(pActor->position, pPlayer->position) < 220.f && IsFriendSoldier(pActor))
        {
            auto& last = m_greeted[pActor->formID];
            if (cNow - last > 600s && m_world.ctx().at<NpcTalkService>().CallOut(pActor, SoldierNames::Greet(cWho->Side, cRank, soldier.No + static_cast<uint32_t>(cNow.time_since_epoch() / 600s)), ""))
            {
                last = cNow;
                m_nextGreet = cNow + 45s;
            }
        }
    }
    NamePlainSoldiers(souls);
    // Who was here a moment ago and lies there now: the others saw it
    for (const auto& [formId, _] : m_souls)
    {
        Actor* pActor = souls.count(formId) ? nullptr : Cast<Actor>(TESForm::GetById(formId));
        if (pActor && pActor->IsDead())
            m_world.ctx().at<NpcTalkService>().NotedFell(pActor);
    }
    m_souls = std::move(souls);
    if (m_greeted.size() > 500)
        std::erase_if(m_greeted, [&](const auto& acOne) { return cNow - acOne.second > 600s; });
}

// The plain names of the game's own soldiers and guards, and the side and the rank that go with them
static bool IsPlainSoldier(std::string_view aName, uint8_t& aSide, SoldierNames::Rank& aRank) noexcept
{
    const auto cEnds = [&](std::string_view aEnd) { return aName.size() >= aEnd.size() && aName.substr(aName.size() - aEnd.size()) == aEnd; };
    aRank = SoldierNames::kSoldier;
    if (aName == "Guard" || cEnds(" Guard"))
    {
        aSide = aName.substr(0, 8) == "Whiterun" ? 3 : aName.substr(0, 8) == "Windhelm" || aName.substr(0, 10) == "Stormcloak" ? 2 : 0;
        return true;
    }
    for (const auto& [cArmy, side] : {std::pair<std::string_view, uint8_t>{"Imperial ", 0}, {"Stormcloak ", 2}})
    {
        if (aName.substr(0, cArmy.size()) != cArmy)
            continue;
        aSide = side;
        const std::string_view cIs = aName.substr(cArmy.size());
        if (cIs == "Captain" || cIs == "Commander" || cIs == "Legate" || cIs == "Officer")
            aRank = SoldierNames::kVeteran;
        else if (cIs != "Soldier" && cIs != "Archer" && cIs != "Scout" && cIs != "Legionnaire" && cIs != "Quartermaster")
            return false;
        return true;
    }
    return false;
}

// The game's own soldiers and guards (roaming groups, the extra ones by a fight, those who were always there): their bodies aren't of
// TogetherBattles, so the server has no number for them (failed test of 1/1: "Stormcloak Soldier" stayed). The number comes from what is the
// same in every game: their reference, or for one made on the spot their number on the server. From the top: the server counts from nought
void BattleService::NamePlainSoldiers(std::map<uint32_t, Soul>& aSouls) noexcept
{
    if (!m_transport.IsOnline())
        return;
    const uint32_t cOurs = FormOf(kRaiders) - kRaiders;
    std::map<uint32_t, uint32_t> onServer; // form to the number of the body there
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
        onServer[m_world.get<FormIdComponent>(entity).Id] = m_world.get<LocalComponent>(entity).Id;
    for (const auto entity : m_world.view<FormIdComponent, RemoteComponent>())
        onServer[m_world.get<FormIdComponent>(entity).Id] = m_world.get<RemoteComponent>(entity).Id;

    struct Plain
    {
        uint64_t Key{};
        Actor* pActor{};
        std::string On; // what they're called now, without a name of their own
        uint8_t Side{};
        SoldierNames::Rank Rank{};
    };
    std::vector<Plain> plain;
    ForEachNear([&](Actor* apActor) {
        const auto* pExtension = apActor->GetExtension();
        if (apActor->IsDead() || aSouls.count(apActor->formID) || !apActor->GetNiNode() || !apActor->baseForm || (pExtension && pExtension->IsPlayer()))
            return;
        if (cOurs && apActor->baseForm->formID >> 24 == cOurs >> 24)
            return; // ours: the server numbers those
        const auto* pNpc = Cast<TESNPC>(apActor->baseForm);
        std::string on = NameOnThem(apActor);
        if (on.empty() && pNpc)
            if (const char* cpName = pNpc->fullName.value.AsAscii())
                on = cpName;
        if (const auto cAt = on.rfind(", "); cAt != std::string::npos)
            on = on.substr(cAt + 2); // has a name already, what they were called stands after it
        Plain one{0, apActor, on};
        if (!IsPlainSoldier(one.On, one.Side, one.Rank))
            return;
        if (apActor->IsTemporary())
        {
            const auto it = onServer.find(apActor->formID);
            if (it == onServer.end())
                return; // not on the server yet, in a moment
            one.Key = (uint64_t{1} << 32) | it->second;
        }
        else
            one.Key = apActor->formID;
        plain.push_back(std::move(one));
    });
    std::sort(plain.begin(), plain.end(), [](const Plain& acLeft, const Plain& acRight) { return acLeft.Key < acRight.Key; });

    // No two who are here get the same number, and so the same name
    constexpr uint32_t kHalf = SoldierNames::kMost / 2;
    std::set<uint32_t> taken;
    for (const auto& [_, soul] : aSouls)
        taken.insert(soul.No % SoldierNames::kMost);
    for (const Plain& one : plain)
        if (const auto it = m_plainNumbers.find(one.Key); it != m_plainNumbers.end())
            taken.insert(it->second);
    if (m_plainNumbers.size() > 4000)
        m_plainNumbers.clear(); // names they carry stay on them
    for (const Plain& one : plain)
    {
        auto it = m_plainNumbers.find(one.Key);
        if (it == m_plainNumbers.end())
        {
            uint32_t slot = Mixed(static_cast<uint32_t>(one.Key) ^ static_cast<uint32_t>(one.Key >> 32) * 0x9E3779B9u) % kHalf;
            for (uint32_t i = 0; i < kHalf && taken.count(SoldierNames::kMost - 1 - slot); ++i)
                slot = (slot + 1) % kHalf;
            it = m_plainNumbers.emplace(one.Key, SoldierNames::kMost - 1 - slot).first;
            taken.insert(it->second);
        }
        aSouls[one.pActor->formID] = {static_cast<uint8_t>(one.Rank), it->second};
        const std::string cOn = NameOnThem(one.pActor);
        if (cOn.find(", ") != std::string::npos)
            continue;
        const auto* pNpc = Cast<TESNPC>(one.pActor->baseForm);
        const bool cIsWoman = pNpc && pNpc->actorData.actorBaseFlags & 1;
        const char* cpRace = one.pActor->race ? one.pActor->race->value.AsAscii() : nullptr;
        std::string name = SoldierNames::OfRace(cpRace ? cpRace : "", one.Side, cIsWoman, it->second);
        if (name.empty())
            name = SoldierNames::Of(one.Side, cIsWoman, it->second);
        PutName(one.pActor, name + ", " + one.On);
        spdlog::info("Battle: {:X} is {}, {}", one.pActor->formID, name.c_str(), one.On.c_str());
    }
}

void BattleService::UpdateConjured() noexcept
{
    if (!m_isOn || (m_battle.Conjures.empty() && m_conjured.empty()))
    {
        m_conjured.clear();
        m_changed.clear();
        return;
    }
    std::map<uint32_t, const NotifyBattle::Conjured*> known;
    for (const auto& one : m_battle.Conjures)
        known.emplace(one.Id, &one);
    std::map<uint32_t, uint8_t> here;
    const auto cTurn = [&](uint32_t aFormId, uint32_t aNumber, bool aIsOwn) {
        const auto it = known.find(aNumber);
        Actor* pActor = it == known.end() ? nullptr : Cast<Actor>(TESForm::GetById(aFormId));
        if (!pActor || pActor->IsDead())
            return;
        const bool cDefends = it->second->Defends;
        const Role cRole = cDefends != m_battle.AreWeAttacking ? Role::kDefender : Role::kRaider;
        const uint8_t cSide = cDefends ? OwnerOf(m_battle, m_battle.City) : m_battle.Side;
        here[aFormId] = it->second->Is;
        m_roles[aFormId] = Known{cRole, false, cSide, 0};
        s_soldiers.insert(aFormId);
        if (!aIsOwn || !pActor->GetNiNode() || !m_changed.insert(aFormId).second)
            return;
        // A body that gets up was somebody else's soldier a moment ago
        const auto cLeave = [&](uint32_t aFaction) {
            auto* pFaction = Find<TESFaction>(aFaction);
            if (pFaction && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, pActor, pFaction))
                Call<Actor, TESFaction*>("Actor", "RemoveFromFaction", pActor, pFaction);
        };
        for (const uint32_t cFaction : {kRaiders, kDefenders, kHolders, kSoldiers, kGarrison, kCaptains, kElites})
            cLeave(cFaction);
        for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
            cLeave(kSides + side);
        for (const uint32_t cFaction : {cRole == Role::kRaider ? kRaiders : kDefenders, kSides + cSide})
        {
            if (const auto* pFaction = Find<TESFaction>(cFaction))
                pActor->SetFactionRank(pFaction, 0);
        }
        if (it->second->Is == NotifyBattle::Conjured::kRaised)
            pActor->SetActorValue(ActorValueInfo::kHealth, pActor->GetActorPermanentValue(ActorValueInfo::kHealth) * WarConjure::kRaisedHealth);
        pActor->StopCombat();
        Soothe(pActor, 1.f);
        Call<Actor>("Actor", "EvaluatePackage", pActor);
        spdlog::info("Battle: {:X} fights for {} now ({})", aFormId, Side(cSide).cpName, it->second->Is);
    };
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
        cTurn(m_world.get<FormIdComponent>(entity).Id, m_world.get<LocalComponent>(entity).Id, true);
    for (const auto entity : m_world.view<FormIdComponent, RemoteComponent>())
        cTurn(m_world.get<FormIdComponent>(entity).Id, m_world.get<RemoteComponent>(entity).Id, false);
    m_conjured = std::move(here);
    std::erase_if(m_changed, [&](uint32_t aFormId) { return !m_conjured.count(aFormId); });
}

Actor* BattleService::BodyOf(uint32_t aServerId) const noexcept
{
    const auto cFind = [&](auto aView, auto aNumberOf) -> Actor* {
        for (const auto entity : aView)
        {
            if (aNumberOf(entity) == aServerId)
                return Cast<Actor>(TESForm::GetById(m_world.get<FormIdComponent>(entity).Id));
        }
        return nullptr;
    };
    if (Actor* pOwn = cFind(m_world.view<FormIdComponent, LocalComponent>(), [&](auto aEntity) { return m_world.get<LocalComponent>(aEntity).Id; }))
        return pOwn;
    return cFind(m_world.view<FormIdComponent, RemoteComponent>(), [&](auto aEntity) { return m_world.get<RemoteComponent>(aEntity).Id; });
}

void BattleService::UpdateChecks() noexcept
{
    m_hunted.clear();
    m_helped.clear();
    m_serves.clear();
    m_guests.clear();
    if (!m_transport.IsOnline() || !PlayerCharacter::Get() || !PlayerCharacter::Get()->parentCell)
        return;
    bool amSought = false;
    ClearFleeing();
    for (const NotifyBattle::Hunted& hunted : m_battle.Hunts)
    {
        if ((hunted.Side & 0xF0) == NotifyBattle::Hunted::kFlees)
        {
            if (const Actor* pWho = BodyOf(hunted.Who))
                SetFleeing(pWho->formID, static_cast<uint8_t>(hunted.Side & 0x0F));
            continue;
        }
        if ((hunted.Side & NotifyBattle::Hunted::kGuest) == NotifyBattle::Hunted::kGuest)
        {
            if (const Actor* pWho = BodyOf(hunted.Who))
                m_guests[pWho->formID] = static_cast<uint8_t>(hunted.Side & 0x1F);
            continue;
        }
        if ((hunted.Side & NotifyBattle::Hunted::kCommands) == NotifyBattle::Hunted::kCommands)
        {
            amSought = amSought || BodyOf(hunted.Who) == PlayerCharacter::Get();
            continue;
        }
        if (hunted.Side & (NotifyBattle::Hunted::kServes | NotifyBattle::Hunted::kStruck))
        {
            const Actor* pWho = BodyOf(hunted.Who);
            const auto cWhose = static_cast<uint8_t>(hunted.Side & 0x1F);
            if (pWho && hunted.Side & NotifyBattle::Hunted::kServes)
                m_serves[pWho->formID] = cWhose;
            else if (const auto cServes = pWho ? m_serves.find(pWho->formID) : m_serves.end(); pWho && pWho != PlayerCharacter::Get() && // this game knows better about its own player
                     (cServes == m_serves.end() || cServes->second != cWhose || pWho->actorState.IsWeaponDrawn())) // their own side, and the weapon is away
            {
                auto& until = m_against[{pWho->formID, cWhose}];
                until = std::max(until, Clock::now() + 3s);
            }
            continue;
        }
        const auto cSide = static_cast<uint8_t>(hunted.Side & ~NotifyBattle::Hunted::kHelps);
        if (Actor* pWho = BodyOf(hunted.Who); pWho && !pWho->IsDead())
        {
            m_hunted.emplace_back(pWho, cSide);
            if (hunted.Side & NotifyBattle::Hunted::kHelps)
                m_helped.emplace_back(pWho, cSide);
        }
    }
    SetSought(amSought);
    for (const NotifyBattle::Check& check : m_battle.Checks)
    {
        if (check.Number <= m_lastCheck && m_lastCheck - check.Number < 1000) // a server that started again counts from the beginning
            continue;
        m_lastCheck = check.Number;
        const Actor* pWho = BodyOf(check.Who);
        if (!pWho)
            continue;
        Actor* pSpeaker = nullptr;
        float nearest = 2500.f;
        for (const auto& [formId, who] : m_roles)
        {
            Actor* pActor = who.Side == check.Side ? Cast<Actor>(TESForm::GetById(formId)) : nullptr;
            const float cAway = pActor && !pActor->IsDead() && pActor->GetNiNode() ? Flat(pActor->position, pWho->position) : nearest;
            if (cAway < nearest)
            {
                nearest = cAway;
                pSpeaker = pActor;
            }
        }
        if (pSpeaker)
            CallOut(pSpeaker, check.Side, check.Is == NotifyBattle::Check::kHalt ? WarWords::kHalt : check.Is == NotifyBattle::Check::kPass ? WarWords::kPass : WarWords::kCaught);
        spdlog::info("Battle: a checkpoint {} {:X}{}", check.Is == NotifyBattle::Check::kHalt ? "calls to" : check.Is == NotifyBattle::Check::kPass ? "lets go" : "has found out", pWho->formID, pSpeaker ? "" : ", nobody there to say it");
    }
}

void BattleService::UpdatePowers(const std::vector<Soldier>& acSoldiers, const std::set<uint32_t>& acOwn, Clock::time_point aNow) noexcept
{
    static const auto s_vampires = static_cast<uint8_t>(BattleSide::Find("vampires"));
    static const auto s_legion = static_cast<uint8_t>(BattleSide::Find("imperials"));
    const auto cIsOne = [&](const Soldier& acWho, int aKind) { return acWho.IsKnown && !m_conjured.count(acWho.pActor->formID) && KindIn(acWho.Exact.Kind) == aKind && acWho.Exact.Side < WarBalance::kSides; };
    const auto cIsSame = [](const Soldier& acA, const Soldier& acB) { return acA.Who.Is == acB.Who.Is && acA.Who.Side == acB.Who.Side; };
    std::map<std::pair<Role, uint8_t>, std::array<float, WarBalance::kKinds>> armies;
    for (const Soldier& one : acSoldiers)
    {
        const int cKind = one.IsKnown && !m_conjured.count(one.pActor->formID) ? KindIn(one.Exact.Kind) : -1;
        if (cKind >= 0)
            armies[{one.Who.Is, one.Who.Side}][static_cast<size_t>(cKind)] += 1.f;
    }
    std::set<std::pair<Role, uint8_t>> mixed;
    for (const auto& [army, kinds] : armies)
    {
        float mix[WarBalance::kKinds];
        std::copy(kinds.begin(), kinds.end(), mix);
        if (WarBalance::IsMixed(mix))
            mixed.insert(army);
    }
    const uint8_t cHolder = OwnerOf(m_battle, m_battle.City);
    const Role cHolds = m_battle.AreWeAttacking ? Role::kRaider : Role::kDefender;

    std::set<uint32_t> seen;
    for (const Soldier& one : acSoldiers)
    {
        Actor* pActor = one.pActor;
        const uint32_t cId = pActor->formID;
        if (!acOwn.count(cId))
            continue;
        seen.insert(cId);
        const auto cConjured = m_conjured.find(cId);
        const bool cIsBody = cConjured == m_conjured.end(); // of somebody who lives
        const bool cIsUndead = one.Who.Side == s_vampires || (!cIsBody && cConjured->second != NotifyBattle::Conjured::kAtronach);
        std::set<uint32_t> wants;
        if (!cIsBody && cConjured->second != NotifyBattle::Conjured::kAtronach)
            wants.insert(cConjured->second == NotifyBattle::Conjured::kGhost ? WarBalance::kGhostSpell : WarBalance::kRaisedSpell);
        if (cIsBody && m_isOn && one.Who.Side == cHolder && one.Who.Is == cHolds)
            wants.insert(WarBalance::kHomeSpell);
        if (cIsBody && mixed.count({one.Who.Is, one.Who.Side}))
            wants.insert(WarBalance::kMixedSpell);
        for (const WarBalance::Aura& aura : WarBalance::kAuras)
        {
            if ((aura.Who == 2 && one.Who.Rank != 2) || (!aura.Spell && !cIsUndead))
                continue;
            const bool cIsNear = std::any_of(acSoldiers.begin(), acSoldiers.end(), [&](const Soldier& acOther) {
                return cIsOne(acOther, aura.Kind) && acOther.Exact.Side == aura.Side && (aura.Who == 1 ? acOther.Who.Is != one.Who.Is : cIsSame(acOther, one)) && Flat(acOther.pActor->position, pActor->position) < aura.Radius;
            });
            if (cIsNear && aura.Spell)
                wants.insert(aura.Spell);
            else if (cIsNear)
                Hurt(pActor, aura.Hurts);
        }
        Ways& ways = m_ways[cId];
        const Actor* pTarget = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        if (cIsBody && one.IsKnown && one.Exact.Side == s_vampires && s_vampires < BattleSide::All().size())
        {
            if ((cIsOne(one, 1) || cIsOne(one, 7)) && pTarget && aNow >= ways.NextBat)
            {
                if (const float cAway = Flat(pTarget->position, pActor->position); cAway > WarBalance::kBatFrom && cAway < WarBalance::kBatTo)
                {
                    ways.BatUntil = aNow + std::chrono::milliseconds(static_cast<int>(WarBalance::kBatSeconds * 1000.f));
                    ways.NextBat = aNow + std::chrono::milliseconds(static_cast<int>(WarBalance::kBatEvery * 1000.f));
                }
            }
            if (aNow < ways.BatUntil)
                wants.insert(WarBalance::kBatSpell);
            if (cIsOne(one, 2) && pActor->GetActorValue(ActorValueInfo::kHealth) < WarBalance::kMistUnder * pActor->GetActorPermanentValue(ActorValueInfo::kHealth))
                wants.insert(WarBalance::kMistSpell);
        }
        // An agent of the Legion goes for the one who commands the others
        if (cIsBody && one.IsKnown && one.Exact.Side == s_legion && cIsOne(one, 7) && aNow >= ways.NextMark && !m_orders.count(cId))
        {
            const Soldier* pMark = nullptr;
            float nearest = WarBalance::kHuntsCommander;
            for (const Soldier& other : acSoldiers)
            {
                const float cAway = Flat(other.pActor->position, pActor->position);
                if (other.Who.Rank == 2 && other.Who.Is != one.Who.Is && cAway < nearest && (one.Who.Side == 0xFF || other.Who.Side == 0xFF || RelationOf(one.Who.Side, other.Who.Side) == kEnemy))
                    pMark = &other, nearest = cAway;
            }
            if (pMark && pTarget != pMark->pActor)
            {
                ways.NextMark = aNow + kMarksAgain;
                pActor->StartCombat(pMark->pActor);
            }
        }
        // A healer has better things to do than to fight
        if (cIsOne(one, 6))
        {
            m_healers.insert(cId);
            if (pActor->GetActorValue(ActorValueInfo::kAggression) > 0.f)
                Soothe(pActor, 0.f);
            if (pTarget && Flat(pTarget->position, pActor->position) > 400.f)
                pActor->StopCombat();
        }
        auto& has = m_powers[cId];
        for (auto it = has.begin(); it != has.end();)
        {
            auto* pOld = wants.count(*it) ? nullptr : TESForm::GetById(FormOf(*it));
            if (wants.count(*it))
            {
                ++it;
                continue;
            }
            if (pOld)
                Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, pActor, pOld);
            it = has.erase(it);
        }
        for (const uint32_t cSpell : wants)
        {
            if (auto* pNew = has.count(cSpell) ? nullptr : TESForm::GetById(FormOf(cSpell)))
            {
                Call<Actor, TESForm*, bool>("Actor", "AddSpell", pActor, pNew, false);
                has.insert(cSpell);
            }
        }
    }
    for (auto it = m_powers.begin(); it != m_powers.end();)
    {
        if (seen.count(it->first))
        {
            ++it;
            continue;
        }
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        for (const uint32_t cSpell : it->second)
        {
            if (auto* pOld = pActor ? TESForm::GetById(FormOf(cSpell)) : nullptr)
                Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, pActor, pOld);
        }
        m_ways.erase(it->first);
        m_healers.erase(it->first);
        it = m_powers.erase(it);
    }

    // The healers: each of them gives the most hurt around him some of their health back, and one is enough for so many men
    std::map<std::pair<Role, uint8_t>, int> working;
    for (const Soldier& healer : acSoldiers)
    {
        if (!cIsOne(healer, 6))
            continue;
        const std::pair<Role, uint8_t> cArmy{healer.Who.Is, healer.Who.Side};
        float men = 0.f;
        for (const float cOfKind : armies[cArmy])
            men += cOfKind;
        if (++working[cArmy] > std::max(1, static_cast<int>(men) / WarBalance::kMenPerHealer))
            continue;
        std::vector<std::pair<float, Actor*>> hurt;
        for (const Soldier& other : acSoldiers)
        {
            const float cMost = other.pActor->GetActorPermanentValue(ActorValueInfo::kHealth), cNow = other.pActor->GetActorValue(ActorValueInfo::kHealth);
            if (other.pActor != healer.pActor && cIsSame(other, healer) && !m_conjured.count(other.pActor->formID) && cMost > 0.f && cNow > 0.f && cNow < cMost - 1.f && Flat(other.pActor->position, healer.pActor->position) < WarBalance::kHealsWithin)
                hurt.emplace_back(cNow / cMost, other.pActor);
        }
        std::sort(hurt.begin(), hurt.end());
        if (hurt.size() > WarBalance::kHealsAtOnce)
            hurt.resize(WarBalance::kHealsAtOnce);
        if (hurt.empty())
            continue;
        const int cGear = healer.Exact.Gear ? healer.Exact.Gear : healer.Exact.Kind & BattleSide::kBetter ? 1 : 0;
        const float cGives = WarBalance::kHeals[healer.Exact.Side][std::min(cGear, WarBalance::kGears - 1)];
        Ways& ways = m_ways[healer.pActor->formID];
        const bool cShows = aNow >= ways.NextShow;
        const auto* pShader = cShows ? TESForm::GetById(kHealing) : nullptr;
        for (const auto& [_, pActor] : hurt)
        {
            if (pShader)
                Call<TESForm, TESObjectREFR*, float>("EffectShader", "Play", pShader, static_cast<TESObjectREFR*>(pActor), kCallShows);
            if (!acOwn.count(pActor->formID))
                continue; // their own game does it
            const float cNow = pActor->GetActorValue(ActorValueInfo::kHealth);
            pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, std::min(cNow + cGives, pActor->GetActorPermanentValue(ActorValueInfo::kHealth)));
            if (const float cHealed = pActor->GetActorValue(ActorValueInfo::kHealth) - cNow; cHealed > 0.f)
                World::Get().GetRunner().Trigger(HealthChangeEvent(pActor->formID, cHealed));
        }
        if (cShows)
        {
            ways.NextShow = aNow + kHealShows;
            auto* pIdle = acOwn.count(healer.pActor->formID) && healer.pActor->actorState.GetAttackState() == 0 ? TESForm::GetById(kShouts[12].Idle) : nullptr;
            if (pIdle)
                Ask<bool, Actor, TESForm*>("Actor", "PlayIdle", false, healer.pActor, pIdle);
        }
    }
}

void BattleService::EndCasts() noexcept
{
    for (const auto& [who, _] : std::exchange(m_castSpells, {}))
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(who.first));
        auto* pSpell = TESForm::GetById(FormOf(who.second));
        if (pActor && pSpell)
            Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, pActor, pSpell);
    }
    m_casting.clear();
    s_undying.clear();
}

void BattleService::UpdateCasts(Clock::time_point aNow) noexcept
{
    if (m_battle.Casts.empty() && m_casting.empty() && m_castSpells.empty())
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !FormOf(kRaiders))
        return;
    const uint32_t cOurs = FormOf(kRaiders) - kRaiders;
    const auto cSideOf = [&](const Actor* apActor) -> uint8_t {
        const uint32_t cBase = apActor->baseForm ? apActor->baseForm->formID : 0;
        const auto cWho = cBase >> 24 == cOurs >> 24 ? BattleSide::WhoIs(cBase & 0xFFFFFF) : std::nullopt;
        return cWho && cWho->Is != BattleSide::kPrisoner ? cWho->Side : uint8_t{0xFF};
    };
    std::set<uint32_t> own{pPlayer->formID};
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
        own.insert(m_world.get<FormIdComponent>(entity).Id);

    for (const NotifyBattle::Casting& cast : m_battle.Casts)
    {
        if (cast.Side >= WarBalance::kSides || m_casting.count(cast.Number))
            continue;
        Actor* pCaster = BodyOf(cast.Caster);
        const bool cIsAlone = cast.Flags & (WarPowers::kSelf | WarPowers::kAlone);
        if (cIsAlone && !pCaster)
            continue; // the next step, when they're here
        NiPoint3 at = pCaster ? pCaster->position : pPlayer->position;
        if (!pCaster)
            at.x = static_cast<float>(cast.X), at.y = static_cast<float>(cast.Y);
        RunningPower running;
        running.Side = cast.Side;
        running.Flags = cast.Flags;
        if (pCaster && !pCaster->IsDead())
            running.On.insert(pCaster->formID);
        if (!cIsAlone)
        {
            const float cReach = cast.Flags & WarPowers::kBig ? WarBalance::kShareLeader : WarBalance::kShareCommander;
            ForEachNear([&](Actor* apActor) {
                if (!apActor->IsDead() && cSideOf(apActor) == cast.Side && Flat(apActor->position, at) < cReach)
                    running.On.insert(apActor->formID);
            });
            if ((cast.Flags & WarPowers::kYours) && Flat(pPlayer->position, at) < cReach)
                running.On.insert(pPlayer->formID);
        }
        const bool cIsSurge = cast.Flags & WarPowers::kSelf;
        // At least so long, or the second in which health comes back could be missed
        const float cSeconds = std::max(cIsSurge ? WarBalance::kSurgeSeconds : WarBalance::kPower[cast.Side].Seconds, 1.5f);
        running.Until = aNow + std::chrono::milliseconds(static_cast<int>(cSeconds * 1000.f));
        const uint32_t cSpell = cIsSurge ? WarBalance::kSurgeSpell : WarBalance::kPower[cast.Side].Spell;
        if (auto* pSpell = TESForm::GetById(FormOf(cSpell)))
        {
            for (const uint32_t cId : running.On)
            {
                Actor* pActor = own.count(cId) ? Cast<Actor>(TESForm::GetById(cId)) : nullptr;
                if (!pActor)
                    continue;
                const auto [it, cIsNew] = m_castSpells.emplace(std::make_pair(cId, cSpell), running.Until);
                if (cIsNew)
                    Call<Actor, TESForm*, bool>("Actor", "AddSpell", pActor, pSpell, false);
                else
                    it->second = std::max(it->second, running.Until);
            }
        }
        if (!cIsSurge && pCaster)
        {
            if (auto* pSound = TESForm::GetById(FormOf(WarPowers::kSoundForm + cast.Side)))
            {
                const int32_t cInstance = Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pSound, pCaster);
                // Horns are meant to be heard far away, the others are the bang the game plays for whoever casts it himself
                const float cAway = std::clamp((Flat(pPlayer->position, pCaster->position) - 400.f) / 3000.f, 0.f, 0.9f);
                const float cQuiet = (cast.Side == 0 || cast.Side == 2 ? 0.55f : 0.2f) * (1.f - cAway) * (running.On.size() < 2 ? 0.6f : 1.f);
                if (const void* pVolume = cInstance ? World::Get().ctx().at<PapyrusService>().Get("Sound", "SetInstanceVolume") : nullptr)
                {
                    const PapyrusFunction<void, TESForm, int32_t, float> cVolume(pVolume);
                    cVolume(nullptr, cInstance, cQuiet);
                }
            }
        }
        spdlog::info("War: {} for {}", cIsSurge ? "a surge" : WarBalance::kPower[cast.Side].Name, running.On.size());
        m_casting.emplace(cast.Number, std::move(running));
    }

    for (auto it = m_castSpells.begin(); it != m_castSpells.end();)
    {
        if (aNow < it->second)
        {
            ++it;
            continue;
        }
        auto* pActor = Cast<Actor>(TESForm::GetById(it->first.first));
        auto* pSpell = TESForm::GetById(FormOf(it->first.second));
        if (pActor && pSpell)
            Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, pActor, pSpell);
        it = m_castSpells.erase(it);
    }
    s_undying.clear();
    std::vector<std::pair<NiPoint3, Role>> wrathful;
    for (auto it = m_casting.begin(); it != m_casting.end();)
    {
        RunningPower& running = it->second;
        if (aNow >= running.Until)
        {
            // Its number stays as long as the server names it, or it would begin again
            const bool cIsNamed = std::any_of(m_battle.Casts.begin(), m_battle.Casts.end(), [&](const NotifyBattle::Casting& acCast) { return acCast.Number == it->first; });
            running.On.clear();
            it = cIsNamed ? std::next(it) : m_casting.erase(it);
            continue;
        }
        if (!(running.Flags & WarPowers::kSelf))
        {
            if (running.Side == WarBalance::kNoDeathSide)
                s_undying.insert(running.On.begin(), running.On.end());
            if (running.Side == WarBalance::kWrathSide)
            {
                for (const uint32_t cId : running.On)
                {
                    if (Actor* pActor = Cast<Actor>(TESForm::GetById(cId)); pActor && !pActor->IsDead())
                        wrathful.emplace_back(pActor->position, RoleOf(pActor));
                }
            }
        }
        ++it;
    }
    // Fire and poison take health another way than blows do
    for (const uint32_t cId : s_undying)
    {
        Actor* pActor = own.count(cId) ? Cast<Actor>(TESForm::GetById(cId)) : nullptr;
        const float cNow = pActor && !pActor->IsDead() ? pActor->GetActorValue(ActorValueInfo::kHealth) : 0.f;
        if (cNow <= 0.f || cNow >= 10.f)
            continue;
        pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, 10.f);
        World::Get().GetRunner().Trigger(HealthChangeEvent(cId, 10.f - cNow));
    }
    if (aNow < m_nextWrath || wrathful.empty())
        return;
    m_nextWrath = aNow + 1s;
    ForEachNear([&](Actor* apActor) {
        if (apActor->IsDead() || !own.count(apActor->formID))
            return;
        const uint8_t cSide = cSideOf(apActor);
        if (cSide == 0xFF || cSide == WarBalance::kWrathSide)
            return;
        const bool cIsEnemy = RelationOf(cSide, static_cast<uint8_t>(WarBalance::kWrathSide)) == kEnemy;
        const Role cRole = RoleOf(apActor);
        const bool cIsNear = std::any_of(wrathful.begin(), wrathful.end(), [&](const auto& acOne) {
            const bool cIsFought = cRole != acOne.second && (cRole == Role::kRaider || cRole == Role::kDefender) && (acOne.second == Role::kRaider || acOne.second == Role::kDefender);
            return (cIsEnemy || cIsFought) && Flat(acOne.first, apActor->position) < WarBalance::kWrathRadius;
        });
        if (cIsNear)
            Hurt(apActor, WarBalance::kWrathHurts);
    });
}

void BattleService::UpdateCaptains(Clock::time_point aNow) noexcept
{
    if (aNow < m_nextCaptains)
        return;
    m_nextCaptains = aNow + 1s;
    struct Somebody
    {
        Actor* pActor;
        Known Who;
    };
    std::vector<Somebody> soldiers;
    ForEachNear([&](Actor* apActor) {
        const Role cRole = RoleOf(apActor);
        const auto it = m_roles.find(apActor->formID);
        if ((cRole != Role::kRaider && cRole != Role::kDefender) || it == m_roles.end())
            return;
        if (!apActor->IsDead())
            soldiers.push_back({apActor, it->second});
        else if (it->second.Rank == 2 && m_deadCaptains.insert(apActor->formID).second)
            m_fallen[{it->second.Side, cRole}] = {aNow, apActor->position.x, apActor->position.y};
    });
    const auto cIsCaptainNear = [&](const NiPoint3& acAt, const Known& acWho, uint8_t aRank) {
        return std::find_if(soldiers.begin(), soldiers.end(), [&](const Somebody& acOther) {
            return acOther.Who.Rank >= aRank && acOther.Who.Is == acWho.Is && (acWho.Side == 0xFF || acOther.Who.Side == acWho.Side) && Flat(acOther.pActor->position, acAt) < kHearsCaptain;
        });
    };
    const auto cSpellOf = [&](const Actor* apActor, Known aWho) -> uint32_t {
        if (const auto cCaptain = cIsCaptainNear(apActor->position, aWho, 2); cCaptain != soldiers.end())
            return FormOf(kInspired + cCaptain->Who.Side);
        const auto cFallen = std::find_if(m_fallen.begin(), m_fallen.end(), [&](const auto& acEntry) { return acEntry.first.second == aWho.Is && (aWho.Side == 0xFF || acEntry.first.first == aWho.Side); });
        if (cFallen == m_fallen.end())
            return 0;
        const auto cSince = aNow - cFallen->second.At;
        if (cSince < kIsShaken)
            return std::hypot(apActor->position.x - cFallen->second.X, apActor->position.y - cFallen->second.Y) < kHearsCaptain ? FormOf(kLostCaptain) : 0;
        aWho.Side = cFallen->first.first;
        return cSince > kTakesOver && cIsCaptainNear(apActor->position, aWho, 1) != soldiers.end() ? FormOf(kHalfInspired + aWho.Side) : 0;
    };
    const auto cGive = [&](Actor* apActor, uint32_t aSpell) {
        const auto it = m_inspired.find(apActor->formID);
        const uint32_t cHas = it == m_inspired.end() ? 0 : it->second;
        if (cHas == aSpell)
            return;
        if (auto* pOld = TESForm::GetById(cHas); cHas && pOld)
            Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, apActor, pOld);
        if (auto* pNew = TESForm::GetById(aSpell); aSpell && pNew)
            Call<Actor, TESForm*, bool>("Actor", "AddSpell", apActor, pNew, false);
        if (aSpell)
            m_inspired[apActor->formID] = aSpell;
        else
            m_inspired.erase(apActor->formID);
    };

    // Skyrim heals nobody but the player while they fight, whatever their value for that says (29/12, 09:09: four who had it from their
    // captain, not a point better after 25 s). So a second of it is given here, as much as it would be for the player
    const auto cHeal = [](Actor* apActor) {
        const float cMost = apActor->GetActorPermanentValue(ActorValueInfo::kHealth), cNow = apActor->GetActorValue(ActorValueInfo::kHealth);
        const float cHeals = cMost * apActor->GetActorValue(kHealRate) / 100.f * apActor->GetActorValue(kHealsInFight);
        if (cHeals <= 0.f || cNow <= 0.f || cNow >= cMost)
            return;
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, std::min(cNow + cHeals, cMost));
        if (const float cHealed = apActor->GetActorValue(ActorValueInfo::kHealth) - cNow; cHealed > 0.f)
            World::Get().GetRunner().Trigger(HealthChangeEvent(apActor->formID, cHealed));
    };

    // Everybody's own game does it for them, their health and what they deal come from there
    std::set<uint32_t> own;
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
        own.insert(m_world.get<FormIdComponent>(entity).Id);
    std::set<uint32_t> seen;
    for (const Somebody& soldier : soldiers)
    {
        if (!own.count(soldier.pActor->formID))
            continue;
        seen.insert(soldier.pActor->formID);
        cGive(soldier.pActor, cSpellOf(soldier.pActor, soldier.Who));
        cHeal(soldier.pActor);
    }
    {
        const uint32_t cOurs = FormOf(kRaiders) - kRaiders;
        std::vector<Soldier> all;
        for (const Somebody& soldier : soldiers)
        {
            const uint32_t cBase = soldier.pActor->baseForm ? soldier.pActor->baseForm->formID : 0;
            const auto cWho = cOurs && cBase >> 24 == cOurs >> 24 ? BattleSide::WhoIs(cBase & 0xFFFFFF) : std::nullopt;
            all.push_back({soldier.pActor, soldier.Who, cWho.value_or(BattleSide::Who{}), cWho.has_value()});
        }
        UpdatePowers(all, own, aNow);
    }
    if (auto* pPlayer = PlayerCharacter::Get())
    {
        seen.insert(pPlayer->formID);
        // Somebody whose game stopped in the middle of a battle would keep it forever
        if (!std::exchange(m_isPlayerFree, true))
        {
            for (uint32_t id = kInspired; id <= kLostCaptain; ++id)
            {
                auto* pSpell = TESForm::GetById(FormOf(id));
                if (pSpell && Ask<bool, Actor, TESForm*>("Actor", "HasSpell", false, pPlayer, pSpell))
                    Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, pPlayer, pSpell);
            }
        }
        cGive(pPlayer, m_isOn && !pPlayer->IsDead() ? cSpellOf(pPlayer, Known{Role::kDefender, false}) : 0);
    }
    for (auto it = m_inspired.begin(); it != m_inspired.end();)
    {
        if (seen.count(it->first))
        {
            ++it;
            continue;
        }
        auto* pActor = Cast<Actor>(TESForm::GetById(it->first));
        auto* pSpell = TESForm::GetById(it->second);
        if (pActor && pSpell)
            Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, pActor, pSpell);
        it = m_inspired.erase(it);
    }

    for (const Somebody& captain : soldiers)
    {
        if (captain.Who.Rank != 2 || captain.Who.Side >= std::size(kShouts) || !captain.pActor->IsInCombat())
            continue;
        auto& next = m_calls[captain.pActor->formID];
        if (aNow < next)
            continue;
        next = aNow + kCallsEvery;
        const Shout& call = kShouts[captain.Who.Side];
        auto* pIdle = TESForm::GetById(call.Idle);
        if (pIdle && own.count(captain.pActor->formID) && captain.pActor->actorState.GetAttackState() == 0)
            Ask<bool, Actor, TESForm*>("Actor", "PlayIdle", false, captain.pActor, pIdle);
        const Mod* pMod = ModManager::Get()->GetByName(call.cpPlugin);
        const auto* pShader = pMod && pMod->IsLoaded() ? TESForm::GetById(pMod->GetFormId(call.Shader)) : nullptr;
        for (const Somebody& soldier : soldiers)
        {
            if (pShader && soldier.Who.Is == captain.Who.Is && soldier.Who.Side == captain.Who.Side && Flat(soldier.pActor->position, captain.pActor->position) < kHearsCaptain)
                Call<TESForm, TESObjectREFR*, float>("EffectShader", "Play", pShader, static_cast<TESObjectREFR*>(soldier.pActor), kCallShows);
        }
    }
}

namespace
{
constexpr uint32_t kOrderSpot = 8, kMostOrdered = 19; // the marks from kOrderSpot on are for orders
// Their own ranks in the goals faction: those keep no weapon out and let them fight (TogBattleOrder in the plugin)
constexpr int32_t kOrderRank = 8;
constexpr float kOfSquad = 3000.f;    // so far a commander's people stand from him
constexpr float kRallies = 12000.f;   // so far they run to one when those around them are beaten
constexpr float kMeets = 1500.f;      // commanders this close share their people evenly
constexpr uint32_t kMostRallying = 8; // who run at one time, the others are his without it
constexpr float kDrills = 4000.f;     // and so close to a player they stand in ranks

std::string SaidName(const Actor* apActor) noexcept
{
    const auto* pNpc = apActor ? Cast<TESNPC>(apActor->baseForm) : nullptr;
    return pNpc ? pNpc->fullName.value.AsAscii() : "";
}

// The player of that name. With only one other player around it can't be anybody else
Actor* Speaker(const std::string& acWho) noexcept
{
    Actor* pSelf = PlayerCharacter::Get();
    if (!pSelf || SaidName(pSelf) == acWho)
        return pSelf;
    Actor* pFound = nullptr;
    Actor* pOther = nullptr;
    uint32_t others = 0;
    ForEachNear([&](Actor* apActor) {
        const auto* pExtension = apActor->GetExtension();
        if (!pExtension || !pExtension->IsRemotePlayer())
            return;
        ++others;
        pOther = apActor;
        if (SaidName(apActor) == acWho)
            pFound = apActor;
    });
    return pFound ? pFound : others == 1 ? pOther : nullptr;
}

// "8", "eight"
uint32_t CountOf(const std::string& acWord) noexcept
{
    static const char* kWords[] = {"one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
    for (uint32_t i = 0; i < std::size(kWords); ++i)
    {
        if (acWord == kWords[i])
            return i + 1;
    }
    return !acWord.empty() && acWord.size() < 3 && std::all_of(acWord.begin(), acWord.end(), [](char aLetter) { return aLetter >= '0' && aLetter <= '9'; }) ? static_cast<uint32_t>(std::stoul(acWord)) : 0;
}
} // namespace

void BattleService::Answer(const std::string& acText) noexcept
{
    if (m_isAsking)
    {
        m_isAsked = true;
        return;
    }
    NotifyChatMessageBroadcast line{};
    line.MessageType = kSystemMessage;
    line.PlayerName = "Orders";
    line.ChatMessage = acText.c_str();
    m_pDispatcher->trigger(line);
}

std::optional<BattleService::Stop> BattleService::PlaceSaid(const std::string& acWhat, const NiPoint3& acFrom, std::string& aWhyNot) const noexcept
{
    const std::string cText = " " + acWhat + " ";
    const auto cHas = [&](std::initializer_list<const char*> aPhrases) {
        return std::any_of(aPhrases.begin(), aPhrases.end(), [&](const char* acpPhrase) { return cText.find(" " + std::string(acpPhrase) + " ") != std::string::npos; });
    };
    const auto cLower = [](std::string aText) {
        for (char& letter : aText)
            letter = static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
        return aText;
    };

    static const char* kLetters[5][4] = {{"a", "1", "one", "first"}, {"b", "2", "two", "second"}, {"c", "3", "three", "third"}, {"d", "4", "four", "fourth"}, {"e", "5", "five", "fifth"}};
    std::optional<size_t> flag;
    for (size_t i = 0; i < 5 && !flag; ++i)
    {
        const std::string cName(kLetters[i][0]), cDigit(kLetters[i][1]), cWord(kLetters[i][2]), cNth(kLetters[i][3]);
        for (const std::string& cSaid : {"point " + cName, "point " + cDigit, "point " + cWord, "flag " + cName, "flag " + cDigit, "flag " + cWord, cNth + " point", cNth + " flag"})
        {
            if (cText.find(" " + cSaid + " ") != std::string::npos)
                flag = i;
        }
    }
    const bool cIsMain = cHas({"main point", "main flag", "last point", "last flag"});
    const bool cIsInside = cHas({"inside the gate", "inside the gates", "through the gate", "through the gates", "in the gate", "enter the gate", "enter the gates", "enter the city", "inside the city", "into the city", "inside the walls"});
    const bool cIsGate = cHas({"gate", "gates"});
    const bool cIsHall = cHas({"town hall", "townhall", "the keep", "jarl", "jarls house", "jarl's house", "palace", "longhouse", "dragonsreach", "castle"});
    const bool cIsMiddle = cHas({"middle", "center", "centre", "square"});

    // A town that is named
    size_t place = BattleRoad::kPlaces;
    bool isNamed = false;
    const auto cGrounds = BattleGround::All();
    for (size_t i = 0; i < cGrounds.size() && !isNamed; ++i)
    {
        if (cText.find(" " + cLower(cGrounds[i].cpName) + " ") != std::string::npos)
            place = i, isNamed = true;
    }
    for (const BattleMuster& post : BattleMuster::All())
    {
        if (!isNamed && post.cpTitle && cText.find(" " + cLower(post.cpTitle) + " ") != std::string::npos)
            place = post.Hold, isNamed = true;
    }
    if (!flag && !cIsMain && !cIsInside && !cIsGate && !cIsHall && !cIsMiddle && !isNamed)
        return std::nullopt;
    // Otherwise the one they're at, a farm in front of the city before the city
    for (float least = kOnTheFarm; const BattleMuster& post : BattleMuster::All())
    {
        if (const float cAway = Flat(acFrom, ToPoint(post.Middle)); !isNamed && post.Hold >= BattleRoad::kVillages && cAway < least)
            least = cAway, place = post.Hold;
    }
    for (size_t i = 0; i < cGrounds.size() && place == BattleRoad::kPlaces; ++i)
    {
        if (Flat(acFrom, ToPoint(cGrounds[i].Middle)) <= cGrounds[i].Reach)
            place = i;
    }
    float nearest = 14000.f;
    for (const BattleMuster& post : BattleMuster::All())
    {
        if (!isNamed && (place == BattleRoad::kPlaces || place >= cGrounds.size()) && Flat(acFrom, ToPoint(post.Middle)) < nearest)
            nearest = Flat(acFrom, ToPoint(post.Middle)), place = post.Hold;
    }
    const BattleMuster* pPost = place < BattleRoad::kPlaces ? BattleMuster::At(place) : nullptr;
    if (!pPost)
    {
        aWhyNot = "There's no town here. Say which one.";
        return std::nullopt;
    }
    const BattleGround* pGround = BattleGround::Has(place) ? &BattleGround::Of(place) : nullptr;
    const std::string cTown = pGround ? std::string(pGround->cpName) : std::string(pPost->cpTitle ? pPost->cpTitle : "that place");

    Stop stop;
    stop.Place = static_cast<int32_t>(place);
    BattleGround::Point at = pPost->Middle;
    if (flag || cIsMain)
    {
        size_t count = 0;
        for (const NotifyBattle::Flag& seen : m_flags)
        {
            if (seen.Place == place)
                count = seen.Count;
        }
        const auto cSpots = BattleMuster::FlagsAt(place, count ? count : pPost->Poles.size());
        if (cSpots.empty() || (!cIsMain && *flag >= cSpots.size()))
        {
            aWhyNot = cTown + " has no such flag point.";
            return std::nullopt;
        }
        const size_t cIndex = cIsMain ? cSpots.size() - 1 : *flag;
        at = cSpots[cIndex];
        stop.Flag = static_cast<int32_t>(cIndex);
        stop.Name = std::string("point ") + static_cast<char>('A' + cIndex);
    }
    else if (cIsInside && pGround && !pGround->Goals.empty())
        at = pGround->Goals.front(), stop.Name = "inside the gate of " + cTown;
    else if (cIsGate && !cIsInside)
    {
        if (!pGround || pGround->Yard.empty())
        {
            aWhyNot = cTown + " has no gate.";
            return std::nullopt;
        }
        at = pGround->Yard.front(), stop.Name = "the gate of " + cTown;
    }
    else if (cIsHall && pGround)
        at = pGround->Shelter, stop.Name = pGround->cpTop ? std::string(pGround->cpTop) : "the keep";
    else
    {
        if (pGround && !pGround->Goals.empty())
            at = pGround->Goals.front();
        stop.Name = (cIsHall || cIsMiddle ? "the middle of " : "") + cTown;
    }
    stop.X = static_cast<float>(at.X), stop.Y = static_cast<float>(at.Y), stop.Z = static_cast<float>(at.Z);
    if (std::hypot(stop.X - acFrom.x, stop.Y - acFrom.y) > 20000.f)
    {
        aWhyNot = stop.Name + " is too far to march to from here.";
        return std::nullopt;
    }
    return stop;
}

// The next place on the list is where this one goes now
void BattleService::HeadFor(Ordered& aOrder, Clock::time_point aNow) noexcept
{
    const Stop& stop = aOrder.Way.front();
    aOrder.X = stop.X + aOrder.Right, aOrder.Y = stop.Y - aOrder.Back, aOrder.Z = stop.Z;
    aOrder.Since = aNow;
    aOrder.Arrived = {};
    aOrder.Next = {};
}

void BattleService::OnOrder(const NotifyChatMessageBroadcast& acMessage) noexcept
{
    if (acMessage.MessageType == kSystemMessage || !PlayerCharacter::Get() || !CommanderWords::Read(acMessage.ChatMessage.c_str()).empty()) // those are for commanders, not for the men of a platoon
        return;
    const std::string cWho(acMessage.PlayerName.c_str());
    // One clause after the other: "line up men. 8 of you stand forward. you 8 come with me"
    std::vector<std::string> clauses(1);
    for (const char cLetter : InOurWords(cWho, acMessage.ChatMessage.c_str()))
    {
        if (cLetter == '.' || cLetter == ',' || cLetter == '!' || cLetter == '?' || cLetter == ';')
            clauses.emplace_back();
        else if (cLetter >= 'A' && cLetter <= 'Z')
            clauses.back() += static_cast<char>(cLetter - 'A' + 'a');
        else
            clauses.back() += cLetter;
    }
    // "enter the gate and take point a. after head to the townhall": one step after the other for the same men
    std::vector<std::pair<std::string, bool>> steps;
    for (const auto& clause : clauses)
    {
        std::string text = " " + clause;
        bool follows = false;
        for (;;)
        {
            const size_t cBefore = text.size();
            for (const char* cpLead : {" and then ", " then ", " after that ", " afterwards ", " after ", " and "})
            {
                const size_t cLength = std::strlen(cpLead);
                if (text.rfind(cpLead, 0) == 0)
                {
                    follows = follows || std::strcmp(cpLead, " and ") != 0;
                    text = " " + text.substr(cLength);
                    break;
                }
            }
            if (text.size() == cBefore)
                break;
        }
        for (;;)
        {
            size_t cut = std::string::npos, length = 0;
            for (const char* cpJoin : {" and then ", " then ", " after that ", " afterwards ", " after ", " and "})
            {
                const size_t cAt = text.find(cpJoin);
                if (cAt < cut)
                    cut = cAt, length = std::strlen(cpJoin);
            }
            if (cut == std::string::npos)
                break;
            steps.emplace_back(text.substr(0, cut), follows);
            text = " " + text.substr(cut + length);
            follows = true;
        }
        steps.emplace_back(std::move(text), follows);
    }
    // Whether the whole of it speaks to more than one: "hey, i need more guys. join me up"
    std::string all = " ";
    for (const char cLetter : std::string(acMessage.ChatMessage.c_str())) // as it was said: the rewording drops words like "guys"
    {
        if (cLetter >= 'A' && cLetter <= 'Z')
            all += static_cast<char>(cLetter - 'A' + 'a');
        else
            all += (cLetter >= 'a' && cLetter <= 'z') || cLetter == '\'' ? cLetter : ' ';
    }
    all += ' ';
    for (const auto& [clause, _] : steps)
        all += clause + " ";
    const auto cSays = [&](std::initializer_list<const char*> aWords) {
        return std::any_of(aWords.begin(), aWords.end(), [&](const char* acpWord) { return all.find(" " + std::string(acpWord) + " ") != std::string::npos; });
    };
    m_isManyMeant = cSays({"all", "everyone", "everybody", "men", "guys", "soldiers", "troops", "lads", "boys", "guards", "fellas", "folks", "people", "more", "them", "y'all", "you lot", "both"}) ||
                    (cSays({"platoon", "squad", "company", "raid"}) && !cSays({"soldier", "guard", "man", "guy", "just you", "only you", "you there"}));
    Actor* pSpeaker = nullptr;
    for (auto& [clause, follows] : steps)
    {
        clause.erase(0, clause.find_first_not_of(' '));
        clause.erase(clause.find_last_not_of(' ') + 1);
        if (clause.empty())
            continue;
        if (clause == "orders")
        {
            if (SaidName(PlayerCharacter::Get()) == cWho)
                Answer("Every word on the command wheel works: attack | defend | take point | town hall | patrol | hold here | follow me | regroup | fall back | stop fighting | recruit | dismiss, with 'group 2', '10 of you', 'half of you' or 'the rest' in front. Also: join me | attack him | attack their commander | line up | follow me | hold | stand forward | charge | at ease | holster | draw weapons | crouch | stand up | jump | go to the gate | enter the gate | take point A | go to the town hall (chain with: then). Put a number first for some of them (8 of you hold), or 'the rest'.");
            continue;
        }
        if (!pSpeaker && !(pSpeaker = Speaker(cWho)))
            return;
        Obey(cWho, pSpeaker, clause, follows);
    }
}

void BattleService::Release(uint32_t aFormId) noexcept
{
    const auto it = m_orders.find(aFormId);
    if (it == m_orders.end())
        return;
    auto* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    const auto* pGoals = Find<TESFaction>(kGoals);
    if (pActor && pGoals && !pActor->IsDead())
    {
        pActor->SetFactionRank(pGoals, static_cast<int8_t>(std::clamp(it->second.Rank, -1, 127)));
        Call<Actor>("Actor", "EvaluatePackage", pActor);
    }
    m_orders.erase(it);
}

void BattleService::Obey(const std::string& acWho, Actor* apSpeaker, const std::string& acClause, bool aFollows) noexcept
{
    std::vector<std::string> words(1);
    for (const char cLetter : acClause)
    {
        if (cLetter == ' ')
            words.emplace_back();
        else
            words.back() += cLetter;
    }
    words.erase(std::remove(words.begin(), words.end(), std::string()), words.end());
    // First whom: "you 8", "8 of you", "the rest of you", "men"
    uint32_t count = 0;
    bool isRest = false, isSame = false;
    size_t first = 0;
    for (; first < words.size(); ++first)
    {
        const std::string& word = words[first];
        if (word == "group" && first + 1 < words.size() && CountOf(words[first + 1]))
            ++first; // see TellPlatoon
        else if (const uint32_t cCount = CountOf(word))
            count = cCount;
        else if (word == "rest")
            isRest = true;
        else if (word == "you" || word == "the")
            isSame = isSame || word == "the" || !count;
        else if (word != "men" && word != "soldiers" && word != "guards" && word != "everyone" && word != "all" && word != "of" && word != "ok" && word != "okay" && word != "now" && word != "and" && word != "please")
            break;
    }
    // Then what
    std::string what;
    for (size_t i = first; i < words.size(); ++i)
        what += (i == first ? "" : " ") + words[i];
    const auto cIs = [&](std::initializer_list<const char*> aPhrases) {
        return std::any_of(aPhrases.begin(), aPhrases.end(), [&](const char* acpPhrase) { return what == acpPhrase || what.rfind(std::string(acpPhrase) + " ", 0) == 0; });
    };
    const auto cHolds = [&](std::initializer_list<const char*> aPhrases) {
        return std::any_of(aPhrases.begin(), aPhrases.end(), [&](const char* acpPhrase) { return (" " + what + " ").find(" " + std::string(acpPhrase) + " ") != std::string::npos; });
    };
    if (aFollows && !count && !isRest)
        isSame = true; // the same men as before
    // "Build an outpost here", "repair the gate": what isn't a place to go to but something to do there
    const bool cIsOutpost = cHolds({"outpost", "watchtower", "watch tower", "lookout tower", "guard tower"}) && cHolds({"build", "make", "put up", "set up", "raise", "construct", "erect"});
    const bool cIsMend = !cIsOutpost && cIs({"repair", "mend", "rebuild", "fix"}) && cHolds({"outpost", "watchtower", "watch tower", "gate", "gates", "wall", "walls", "house", "houses", "home", "homes", "building", "buildings", "this", "that", "it", "everything", "village", "town", "city"});
    if (cIsOutpost || cIsMend)
    {
        if (SaidName(PlayerCharacter::Get()) != acWho || !MyPlatoon())
            return;
        if (m_isAsking)
        {
            m_isAsked = true;
            return;
        }
        RequestSquad request;
        request.What = cIsOutpost ? RequestSquad::kOutpost : RequestSquad::kMend;
        if (m_transport.IsOnline())
            m_transport.Send(request);
        return;
    }
    // "Can I join your platoon?": into a commander's, of any side, and out of it again (BattleGuest.inl on the server)
    const bool cIsGuestOut = cHolds({"leave your platoon", "leaving your platoon", "leave your squad", "leaving your squad", "leave your company", "leaving your company", "leave the platoon", "leaving the platoon", "quit your platoon", "i'm leaving you", "farewell commander", "goodbye commander"});
    const bool cIsGuestIn = !cIsGuestOut && cHolds({"join your platoon", "join your squad", "join your company", "join your ranks", "join your army", "join your unit", "join your troop", "join your patrol", "can i join you", "let me join you", "march with you", "fight beside you"});
    if (cIsGuestIn || cIsGuestOut)
    {
        if (SaidName(PlayerCharacter::Get()) != acWho)
            return;
        if (m_isAsking)
        {
            m_isAsked = true;
            return;
        }
        spdlog::info("Guest: asks to {}", cIsGuestIn ? "join" : "leave");
        SendChatMessageRequest request{};
        request.MessageType = ChatMessageType::kGlobalChat; // "!war" is for the server, nobody reads it in the chat
        request.ChatMessage = cIsGuestIn ? "!war guest 1" : "!war guest 0";
        if (m_transport.IsOnline())
            m_transport.Send(request);
        return;
    }
    // Somewhere to go, when it starts with a word for that
    std::optional<Stop> stop;
    const bool cIsTake = cIs({"take", "capture", "secure", "storm", "attack", "charge"});
    if (cIsTake || cIs({"go", "move", "run", "march", "head", "enter", "hold", "defend", "guard", "get to", "meet me at", "regroup", "retreat", "fall back", "patrol", "rush", "push", "to"}))
    {
        std::string why;
        stop = PlaceSaid(what, apSpeaker->position, why);
        if (!why.empty())
        {
            if (SaidName(PlayerCharacter::Get()) == acWho)
                Answer(why);
            return;
        }
    }
    const Do cDo = stop ? Do::kGo
                   : cIs({"wheel"})                                           ? Do::kWheel
                   : cIs({"join me", "join us", "join my party", "you're with me", "you are with me"}) || cHolds({"join me", "join my platoon", "join my squad", "join my raid", "join the raid", "raid with me"}) ? Do::kJoin
                   : cIs({"leave", "leave me", "leave my party", "dismiss"})                  ? Do::kLeave
                   : cIs({"follow me", "follow", "come with me", "with me", "on me", "regroup", "come back", "back to me"}) ? Do::kFollow
                   : cIs({"retreat", "fall back"})                             ? Do::kRetreat
                   : cIs({"defend", "guard", "protect"})                      ? Do::kDefend
                   : cIs({"patrol"})                                          ? Do::kPatrol
                   : cIs({"line up", "form a line", "form line", "form up"})        ? Do::kLine
                   : cIs({"stand forward", "step forward", "forward"})              ? Do::kForward
                   : what == "hold" || cIs({"hold here", "hold position", "hold your", "hold the line", "stay here", "wait here", "stay put"}) ? Do::kHold
                   : cIs({"attack him", "attack her", "attack that", "kill him", "kill her", "get him", "get her", "attack the commander", "attack their commander", "attack the captain", "attack their captain",
                          "kill the commander", "kill their commander", "kill the captain", "kill their captain", "get the commander", "get their commander", "get the captain", "get their captain",
                          "target their commander", "target the commander"}) ? Do::kAttack
                   : cIs({"charge", "attack", "get them", "kill them"})             ? Do::kCharge
                   : cIs({"at ease", "dismissed", "as you were"})                   ? Do::kFree
                   : what == "stop" || cIs({"holster", "sheathe", "sheath", "put your weapons away", "put them away", "weapons away", "stand down", "stop fighting"}) ? Do::kCalm
                   : cIs({"draw your weapons", "draw weapons", "weapons out", "ready your weapons"}) ? Do::kDraw
                   : cIs({"crouch", "sneak", "get down", "stay low", "stay down"})  ? Do::kSneak
                   : cIs({"stand up", "get up"})                                     ? Do::kStand
                   : cIs({"jump"})                                                   ? Do::kJump
                                                                                    : Do::kNothing;
    if (cDo == Do::kNothing)
        return;
    if (m_isAsking)
    {
        m_isAsked = m_isAsked || cDo == Do::kJoin || MyPlatoon() || (cDo == Do::kFollow && m_isManyMeant);
        return;
    }
    if (TellPlatoon(acWho, apSpeaker, words, what, cDo, stop, cIsTake, count, isRest, isSame, aFollows))
        return;
    EndDrill(0);
    m_noDrill = Clock::now() + 2min;
    // With a platoon the orders are for it, otherwise for whoever stands around
    const bool cHasParty = std::any_of(m_party.begin(), m_party.end(), [&](const auto& acEntry) { return acEntry.second == acWho; });

    // The nearest of this game's soldiers who aren't against them
    std::vector<std::pair<float, Actor*>> inReach;
    ForEachNear([&](Actor* apActor) {
        const Role cRole = RoleOf(apActor);
        if ((cRole != Role::kRaider && cRole != Role::kDefender) || apActor->IsDead() || !IsOwn(apActor->formID) || RiderService::StaysUp(apActor))
            return;
        const float cFar = Flat(apActor->position, apSpeaker->position);
        const auto cMember = m_party.find(apActor->formID);
        if (cHasParty ? cMember != m_party.end() && cMember->second == acWho
                      : (cFar < 3000.f || m_orders.count(apActor->formID)) && cMember == m_party.end() && !Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apActor, apSpeaker))
            inReach.emplace_back(cFar, apActor);
    });
    std::sort(inReach.begin(), inReach.end(), [](const auto& acA, const auto& acB) { return acA.first < acB.first; });
    if (!cHasParty && inReach.size() > kMostOrdered)
        inReach.resize(kMostOrdered);

    auto& last = m_picked[acWho];
    const auto cWasPicked = [&](Actor* apActor) { return std::find(last.begin(), last.end(), apActor->formID) != last.end(); };
    std::vector<Actor*> men;
    if (isRest)
    {
        for (const auto& [_, pActor] : inReach)
        {
            if (!cWasPicked(pActor))
                men.push_back(pActor);
        }
    }
    else if (isSame && count && m_groups[acWho].count(count))
    {
        const auto& group = m_groups[acWho][count];
        for (const auto& [_, pActor] : inReach)
        {
            if (std::find(group.begin(), group.end(), pActor->formID) != group.end())
                men.push_back(pActor);
        }
    }
    else if (isSame && (!count || count == last.size()) && !last.empty())
    {
        for (const auto& [_, pActor] : inReach)
        {
            if (cWasPicked(pActor))
                men.push_back(pActor);
        }
    }
    else if (count)
    {
        // Those who stand in a line or have nothing to do, before anybody who was given something else
        for (int round = 0; round < 2; ++round)
        {
            for (const auto& [_, pActor] : inReach)
            {
                const auto it = m_orders.find(pActor->formID);
                const bool cIsFree = it == m_orders.end() || !it->second.IsFollowing;
                if (men.size() < count && cIsFree == !round)
                    men.push_back(pActor);
            }
        }
    }
    else
    {
        for (const auto& [_, pActor] : inReach)
            men.push_back(pActor);
    }
    if (men.empty())
        return;
    last.clear();
    for (const Actor* pActor : men)
        last.push_back(pActor->formID);
    if (count && !isRest)
        m_groups[acWho][count] = last;

    const float cSin = std::sin(apSpeaker->rotation.z), cCos = std::cos(apSpeaker->rotation.z);
    Actor* pMarked = nullptr; // the one the speaker looks at, friend or not
    if (cDo == Do::kAttack && (what.find("commander") != std::string::npos || what.find("captain") != std::string::npos))
    {
        // The nearest commander who isn't of these men's side or its friend
        const auto cMine = m_roles.find(men.front()->formID);
        float best = 3500.f;
        uint8_t rank = 0;
        ForEachNear([&](Actor* apOther) {
            const auto it = m_roles.find(apOther->formID);
            if (apOther->IsDead() || it == m_roles.end() || !it->second.Rank || it->second.Side >= BattleSide::All().size() || m_party.count(apOther->formID))
                return;
            if (cMine != m_roles.end() && cMine->second.Side < BattleSide::All().size() && RelationOf(cMine->second.Side, it->second.Side) == kAlly)
                return;
            const float cFar = Flat(apOther->position, apSpeaker->position);
            if (cFar < 3500.f && (it->second.Rank > rank || (it->second.Rank == rank && cFar < best)))
                pMarked = apOther, best = cFar, rank = it->second.Rank;
        });
        if (!pMarked)
        {
            if (SaidName(PlayerCharacter::Get()) == acWho)
                Answer("No commander of theirs in sight.");
            return;
        }
    }
    else if (cDo == Do::kAttack)
    {
        float best = 0.f;
        ForEachNear([&](Actor* apOther) {
            const float cX = apOther->position.x - apSpeaker->position.x, cY = apOther->position.y - apSpeaker->position.y, cFar = std::hypot(cX, cY);
            const auto* pExtension = apOther->GetExtension();
            if (apOther == apSpeaker || apOther->IsDead() || cFar > 2500.f || cFar < 1.f || (pExtension && pExtension->IsPlayer()) || m_party.count(apOther->formID))
                return;
            const float cAhead = (cX * cSin + cY * cCos) / cFar;
            if (cAhead > 0.85f && (!pMarked || cFar * (2.f - cAhead) < best))
            {
                best = cFar * (2.f - cAhead);
                pMarked = apOther;
            }
        });
        if (!pMarked)
            return;
    }
    for (size_t i = 0; i < men.size(); ++i)
    {
        Actor* pActor = men[i];
        if (cDo == Do::kCalm)
        {
            m_calm.try_emplace(pActor->formID, Calm{{}, pActor->GetActorValue(ActorValueInfo::kAggression)}).first->second.Until = Clock::now() + 5min;
            Soothe(pActor, 0.f);
            pActor->StopCombat();
            Call<Actor>("Actor", "SheatheWeapon", pActor);
            continue;
        }
        if (cDo == Do::kDraw || cDo == Do::kCharge || cDo == Do::kAttack)
            EndCalm(pActor->formID);
        if (cDo == Do::kDraw)
        {
            Call<Actor>("Actor", "DrawWeapon", pActor);
            continue;
        }
        if (cDo == Do::kJump)
        {
            BSFixedString name("JumpStandingStart");
            pActor->SendAnimationEvent(&name);
            continue;
        }
        if (cDo == Do::kSneak || cDo == Do::kStand)
        {
            if (Ask<bool, Actor>("Actor", "IsSneaking", false, pActor) != (cDo == Do::kSneak))
                Call<Actor>("Actor", "StartSneaking", pActor); // it goes there and back
            continue;
        }
        if (cDo == Do::kFree || cDo == Do::kCharge || cDo == Do::kAttack)
        {
            Release(pActor->formID);
            if (cDo == Do::kCharge)
            {
                Actor* pEnemy = nullptr;
                float nearest = 5000.f;
                ForEachNear([&](Actor* apOther) {
                    const float cFar = Flat(apOther->position, pActor->position);
                    if (cFar < nearest && !apOther->IsDead() && Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apOther, apSpeaker))
                    {
                        nearest = cFar;
                        pEnemy = apOther;
                    }
                });
                if (pEnemy)
                    pActor->StartCombat(pEnemy);
            }
            if (cDo == Do::kAttack)
            {
                pActor->StartCombat(pMarked);
            }
            continue;
        }
        Ordered* pOrder = OrderFor(pActor, acWho);
        if (!pOrder)
            continue;
        Ordered& order = *pOrder;
        order.Who = acWho;
        if (cDo == Do::kGo)
        {
            order.IsFollowing = false;
            if (!aFollows)
                order.Way.clear();
            Stop next = *stop;
            if (!cIsTake)
                next.Flag = -1; // only to go there
            for (const NotifyBattle::Flag& flag : m_flags)
            {
                if (next.Flag >= 0 && static_cast<int32_t>(flag.Place) == next.Place && static_cast<int32_t>(flag.Index) == next.Flag)
                    next.Was = flag.Side;
            }
            order.Right = (static_cast<float>(i % 4) - 1.5f) * 110.f; // four abreast
            order.Back = static_cast<float>(i / 4) * 120.f;
            order.Way.push_back(std::move(next));
            if (order.Way.size() == 1)
                HeadFor(order, Clock::now());
            pActor->StopCombat();
            continue;
        }
        order.Way.clear();
        order.IsFollowing = cDo == Do::kFollow || cDo == Do::kRetreat;
        order.Next = {};
        order.X = pActor->position.x, order.Y = pActor->position.y, order.Z = pActor->position.z;
        if (cDo == Do::kLine) // in front of the speaker, one arm's length and more apart
        {
            const float cSide = (static_cast<float>(i % 10) - static_cast<float>(std::min<size_t>(men.size(), 10) - 1) / 2.f) * 130.f, cAhead = 280.f + 150.f * static_cast<float>(i / 10);
            order.X = apSpeaker->position.x + cSin * cAhead + cCos * cSide;
            order.Y = apSpeaker->position.y + cCos * cAhead - cSin * cSide;
            order.Z = apSpeaker->position.z;
        }
        else if (cDo == Do::kForward)
        {
            const float cFar = std::max(Flat(apSpeaker->position, pActor->position), 1.f), cStep = std::min(180.f, cFar / 2.f);
            order.X += (apSpeaker->position.x - order.X) / cFar * cStep;
            order.Y += (apSpeaker->position.y - order.Y) / cFar * cStep;
        }
        pActor->StopCombat();
    }
    if (cDo == Do::kGo && SaidName(PlayerCharacter::Get()) == acWho)
        Answer(aFollows ? "Then " + stop->Name + "." : std::to_string(men.size()) + " to " + stop->Name + ".");
}

// What this game keeps of an order for one of its soldiers, nullptr when all the marks are taken
BattleService::Ordered* BattleService::OrderFor(Actor* apActor, const std::string& acWho) noexcept
{
    if (const auto it = m_orders.find(apActor->formID); it != m_orders.end())
        return &it->second;
    const auto* pGoals = Find<TESFaction>(kGoals);
    std::set<uint32_t> taken;
    for (const auto& [_, order] : m_orders)
        taken.insert(order.Slot);
    uint32_t slot = 0;
    while (slot < kMostOrdered && taken.count(slot))
        ++slot;
    if (slot == kMostOrdered || !pGoals)
        return nullptr;
    const int32_t cRank = Ask<int32_t, Actor, TESFaction*>("Actor", "GetFactionRank", -1, apActor, const_cast<TESFaction*>(pGoals));
    Ordered& order = m_orders.emplace(apActor->formID, Ordered{acWho, false, slot, cRank}).first->second;
    order.X = apActor->position.x, order.Y = apActor->position.y, order.Z = apActor->position.z;
    return &order;
}

#include <Services/ModKeys.h>
// Whom each player leads: BattleSquads.inl

void BattleService::EndCalm(uint32_t aFormId) noexcept
{
    const auto it = m_calm.find(aFormId);
    if (it == m_calm.end())
        return;
    if (auto* pActor = Cast<Actor>(TESForm::GetById(aFormId)))
        Soothe(pActor, it->second.Temper);
    m_calm.erase(it);
}

void BattleService::UpdateOrders(Clock::time_point aNow) noexcept
{
    std::vector<uint32_t> over;
    for (const auto& [formId, calm] : m_calm)
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(formId));
        if (!pActor || aNow >= calm.Until)
            over.push_back(formId);
        else if (pActor->IsInCombat() && IsOwn(formId))
            pActor->StopCombat(); // whoever hits them, they were told
    }
    for (const uint32_t cId : over)
        EndCalm(cId);
    std::vector<uint32_t> gone;
    std::map<std::string, uint32_t> place; // in the column behind each player
    for (auto& [formId, order] : m_orders)
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(formId));
        Actor* pSpeaker = order.Leader ? Cast<Actor>(TESForm::GetById(order.Leader)) : Speaker(order.Who);
        if (!pActor || pActor->IsDead() || !IsOwn(formId) || (order.IsFollowing && !pSpeaker) || (order.Leader && (!pSpeaker || pSpeaker->IsDead())))
        {
            gone.push_back(formId);
            continue;
        }
        // At a named place: on to the next one once they're there, or once the flag they're after has changed hands
        if (!order.IsFollowing && !order.Way.empty())
        {
            const Stop& stop = order.Way.front();
            if (order.Arrived == Clock::time_point{} && std::hypot(pActor->position.x - order.X, pActor->position.y - order.Y) < 300.f)
                order.Arrived = aNow;
            const bool cIsThere = order.Arrived != Clock::time_point{};
            bool isDone = cIsThere && aNow - order.Arrived > 3s;
            if (stop.Flag >= 0)
            {
                isDone = cIsThere && aNow - order.Arrived > 20s;
                for (const NotifyBattle::Flag& flag : m_flags)
                {
                    if (static_cast<int32_t>(flag.Place) == stop.Place && static_cast<int32_t>(flag.Index) == stop.Flag)
                        isDone = flag.Side != stop.Was || (cIsThere && aNow - order.Arrived > 45s && flag.Raises == 255);
                }
            }
            if ((isDone || aNow - order.Since > 4min) && order.Way.size() > 1)
            {
                order.Way.pop_front();
                HeadFor(order, aNow);
            }
        }
        NiPoint3 to = pActor->position;
        to.x = order.X, to.y = order.Y, to.z = order.Z;
        if (order.IsFollowing) // two abreast behind their player
        {
            const uint32_t cAt = place[order.Who]++;
            const float cSin = std::sin(pSpeaker->rotation.z), cCos = std::cos(pSpeaker->rotation.z);
            const float cSide = cAt % 2 ? 75.f : -75.f, cBack = 220.f + 140.f * static_cast<float>(cAt / 2);
            to.x = pSpeaker->position.x - cSin * cBack + cCos * cSide;
            to.y = pSpeaker->position.y - cCos * cBack - cSin * cSide;
            to.z = pSpeaker->position.z;
        }
        const float cAway = Flat(pActor->position, to);
        const bool cMoved = order.IsFollowing && std::hypot(to.x - order.X, to.y - order.Y) > 100.f;
        if (order.Next != Clock::time_point{} && !cMoved && (cAway < 150.f || aNow < order.Next))
            continue;
        if (cAway > 900.f && pActor->IsInCombat())
            pActor->StopCombat();
        if (LeadTo(pActor, kOrderSpot + order.Slot, to, kOrderRank + static_cast<int32_t>(order.Slot) + (order.Slot >= 12 ? 1 : 0))) // 20 is standing guard
        {
            order.X = to.x, order.Y = to.y, order.Z = to.z;
            order.Next = aNow + 4s;
        }
    }
    for (const uint32_t cId : gone)
        Release(cId);
}

bool BattleService::IsOwn(uint32_t aFormId) const noexcept
{
    const auto cView = m_world.view<FormIdComponent, LocalComponent>();
    return std::any_of(cView.begin(), cView.end(), [&](auto aEntity) { return cView.template get<FormIdComponent>(aEntity).Id == aFormId; });
}

void BattleService::UpdateFighters(Clock::time_point aNow) noexcept
{
    struct Near
    {
        Actor* pActor;
        Role Is;
    };
    std::vector<Near> prey, raiders;
    std::vector<std::pair<Actor*, Role>> own;
    std::map<uint32_t, uint32_t> ownIds; // and their number on the server, that one is the same in every game
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
        ownIds.emplace(m_world.get<FormIdComponent>(entity).Id, m_world.get<LocalComponent>(entity).Id);
    m_onPatrol.clear();
    m_inRows.clear();
    for (const auto& [formId, number] : ownIds)
    {
        for (const Column& column : m_columns)
        {
            const auto it = column.pRoad && column.Halts ? column.Rows.find(number) : column.Rows.end();
            if (it != column.Rows.end())
                m_inRows[formId] = {it->second, column.Turn, column.Lurks == number};
        }
        for (size_t column = NotifyBattle::Army::kPatrol; column < std::size(m_columns); ++column)
        {
            if (m_columns[column].pRoad && m_columns[column].Members.contains(number))
                m_onPatrol[formId] = column;
        }
    }

    m_bodies = 0;
    prey.push_back({PlayerCharacter::Get(), Role::kPlayer});
    // Animals that never attack anybody, and the captives. The horses in front of the carriages can't even be hurt: whoever starts on one never stops
    const auto cIsHarmless = [&](Actor* apWho) { return RoleOf(apWho) == Role::kNobody && apWho->GetActorValue(ActorValueInfo::kAggression) <= 0.f; };
    ForEachNear([&](Actor* apActor) {
        const Role cRole = RoleOf(apActor);
        // An arrow that went astray is no war, or everybody who fights beside the archer goes for them too
        if (cRole == Role::kNobody && !apActor->IsDead() && (m_isOn || AreMarching()) && apActor->IsInCombat() && cIsHarmless(apActor))
        {
            const Actor* pTarget = apActor->GetCombatTarget();
            if (const auto it = pTarget ? m_roles.find(pTarget->formID) : m_roles.end(); it != m_roles.end() && (it->second.Is == Role::kRaider || it->second.Is == Role::kDefender))
            {
                static std::set<uint32_t> s_told;
                if (s_told.insert(apActor->formID).second)
                    spdlog::info("Battle: {:X} got into a fight with {:X} and never attacks anybody, the soldiers leave them alone", apActor->formID, pTarget->formID);
                apActor->StopCombat();
            }
        }
        const bool cIsFighter = cRole == Role::kRaider || cRole == Role::kDefender;
        m_bodies += cIsFighter && apActor->IsDead();
        if (cIsFighter && ownIds.count(apActor->formID))
        {
            Fighter& fighter = m_fighters[apActor->formID];
            if (apActor->IsDead())
            {
                if (!fighter.DiedAt)
                    fighter.DiedAt = aNow;
                return;
            }
            // Nobody left in the way: all of them go up there, the town is what they came for
            fighter.IsStorm = Mixed(ownIds[apActor->formID]) % kOneInStorm == 0 || (m_isOn && m_battle.DefendersLeft <= kHardlyAnybody);
            own.emplace_back(apActor, cRole);
        }
        if (cIsFighter && !apActor->IsDead())
        {
            Still& still = m_still[apActor->formID];
            if (still.Since == Clock::time_point{} || std::hypot(apActor->position.x - still.X, apActor->position.y - still.Y) > kAStep || apActor->actorState.GetAttackState() != 0)
                still = {apActor->position.x, apActor->position.y, aNow, aNow};
            still.SeenAt = aNow;
        }
        if (cRole == Role::kNobody || apActor->IsDead())
            return;
        if (cRole == Role::kPerson && ShackleService::IsBound(apActor->formID))
            return; // they have them
        if (cRole == Role::kPerson && s_isHunt && !s_isRaid) // the players' side attacks: the people are among those its men go for
        {
            if (s_hunted.count(apActor->formID))
                raiders.push_back({apActor, cRole});
            return;
        }
        if (cRole == Role::kPerson && !s_isRaid)
            return; // whoever holds a city leaves its people alone
        (cRole == Role::kRaider ? raiders : prey).push_back({apActor, cRole});
    });
    // Also those who only walk to a place of their own: a player who serves their enemy is an enemy on every road
    if (!m_isOn)
    {
        const auto cPlayers = std::vector<Near>(prey);
        std::copy_if(cPlayers.begin(), cPlayers.end(), std::back_inserter(raiders), [](const Near& acOne) { return acOne.Is == Role::kPlayer; });
    }

    // The nearest few are enough for one player or guard, and fewer for somebody who can't die
    struct Chase
    {
        size_t Most;
        bool IsEnough; // the others leave, even if they're close
        std::vector<std::pair<float, uint32_t>> Who;
    };
    std::map<uint32_t, Chase> after;
    std::set<uint32_t> spare;
    for (const Near& other : prey)
    {
        if ((s_isRaid || AreMarching()) && (other.Is == Role::kPlayer || (other.Is == Role::kPerson && !s_hunted.count(other.pActor->formID))))
        {
            const bool cIsPlayer = other.Is == Role::kPlayer;
            after.insert({other.pActor->formID, Chase{cIsPlayer ? kMostOnPlayer : other.pActor->IsInCombat() ? kMostOnSafe : 0, !cIsPlayer, {}}});
        }
        else if (s_isRaid)
            after.insert({other.pActor->formID, Chase{other.Is == Role::kPerson ? kMostOnPerson : kMostOnGuard, true, {}}});
    }
    for (const Near& other : raiders)
    {
        if (other.Is == Role::kPerson)
            after.insert({other.pActor->formID, Chase{kMostOnPerson, true, {}}});
    }
    const float cRaiders = (MindOf(Role::kRaider) & 3) == 1 ? kOnlyPoints : (MindOf(Role::kRaider) & 3) == 2 ? kOnlyKills : 1.f;
    const float cDefenders = (MindOf(Role::kDefender) & 3) == 1 ? kOnlyPoints : (MindOf(Role::kDefender) & 3) == 2 ? kOnlyKills : 1.f;
    for (const auto& [pActor, role] : own)
    {
        const Actor* pTarget = (role == Role::kRaider || !m_isOn || (s_isHunt && !s_isRaid)) && pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        if (const auto it = pTarget ? after.find(pTarget->formID) : after.end(); it != after.end())
            it->second.Who.emplace_back(Flat(pTarget->position, pActor->position), pActor->formID);
    }
    for (auto& [_, chase] : after)
    {
        std::sort(chase.Who.begin(), chase.Who.end());
        for (size_t i = chase.Most; i < chase.Who.size(); ++i)
        {
            if (chase.IsEnough || chase.Who[i].first > kInFight)
                spare.insert(chase.Who[i].second);
        }
    }

    // The nearest men of a side whose people a player beats up go for them, from their posts too
    s_avenges.clear();
    if (!m_isOn)
    {
        for (const Near& other : prey)
        {
            if (other.Is != Role::kPlayer)
                continue;
            if (other.pActor->IsDead() || other.pActor->actorState.IsBleedingOut())
                s_beatenAt[other.pActor->formID] = aNow;
            const auto cBeaten = s_beatenAt.find(other.pActor->formID);
            if ((cBeaten != s_beatenAt.end() && aNow - cBeaten->second < 60s) || ShackleService::IsBound(other.pActor->formID))
                continue;
            for (const auto& [key, until] : m_against)
            {
                if (key.first != other.pActor->formID || aNow >= until)
                    continue;
                std::vector<std::pair<float, Actor*>> men;
                for (const auto& [pActor, role] : own)
                {
                    const auto cOwn = m_roles.find(pActor->formID);
                    const float cAway = Flat(pActor->position, other.pActor->position);
                    if (cOwn == m_roles.end() || cOwn->second.Side != key.second || cAway > (pActor->IsInCombat() && pActor->GetCombatTarget() == other.pActor ? kIsCalled : kHearsBlows) || std::abs(pActor->position.z - other.pActor->position.z) > 1500.f || pActor->GetWorldSpace() != other.pActor->GetWorldSpace() ||
                        pActor->actorState.IsBleedingOut() || m_orders.count(pActor->formID) || m_party.count(pActor->formID) || m_healers.count(pActor->formID) || ShackleService::IsBound(pActor->formID) ||
                        m_world.ctx().at<ShackleService>().IsLeading(pActor) || BrawlService::IsInHands(pActor))
                        continue;
                    if (const Actor* pHas = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr; pHas && pHas != other.pActor && !pHas->IsDead())
                        continue; // busy with somebody else
                    men.emplace_back(cAway, pActor);
                }
                std::sort(men.begin(), men.end());
                for (size_t i = 0; i < std::min(men.size(), kMostAvenge); ++i)
                    s_avenges.emplace(men[i].second->formID, other.pActor->formID);
            }
        }
    }
    std::erase_if(s_walksUp, [&](const auto& acOne) { return aNow - acOne.second.Last > 10min; });

    for (Column& column : m_columns)
        column.OnFoot = column.Last = -1.;
    std::map<const Column*, std::vector<double>> steps;
    const bool cCountsSteps = aNow >= m_nextSteps;
    if (cCountsSteps)
        m_nextSteps = aNow + 2s;
    for (const auto& [pActor, role] : own)
    {
        Column* pColumn = RiderService::StaysUp(pActor) || RiderService::IsGettingOn(pActor) ? nullptr : ColumnOf(pActor);
        if (const auto it = m_fighters.find(pActor->formID); pColumn && it != m_fighters.end())
        {
            pColumn->OnFoot = std::max(pColumn->OnFoot, it->second.Way);
            if (cCountsSteps && it->second.Way >= 0. && it->second.WayWas >= 0. && pColumn->pRoad->GetLap() <= 0.)
                steps[pColumn].push_back(it->second.Way - it->second.WayWas);
        }
    }
    for (auto& [_, theirs] : steps)
        std::nth_element(theirs.begin(), theirs.begin() + theirs.size() / 2, theirs.end());
    for (const auto& [pActor, role] : own)
    {
        Column* pColumn = RiderService::StaysUp(pActor) || RiderService::IsGettingOn(pActor) ? nullptr : ColumnOf(pActor);
        const auto it = m_fighters.find(pActor->formID);
        if (!pColumn || it == m_fighters.end() || pColumn->pRoad->GetLap() > 0.)
            continue;
        Fighter& fighter = it->second;
        if (const auto cSteps = steps.find(pColumn); cSteps != steps.end() && fighter.Way >= 0. && fighter.WayWas >= 0.)
            fighter.Behind = std::max(-kRunsAhead, fighter.Behind + cSteps->second[cSteps->second.size() / 2] - (fighter.Way - fighter.WayWas));
        if (cCountsSteps)
            fighter.WayWas = fighter.Way;
        if (fighter.CatchesUp && (pColumn->Last < 0. || fighter.Way < pColumn->Last))
        {
            pColumn->Last = fighter.Way;
            pColumn->LastTo = std::min({fighter.Way + kRunsAhead, fighter.Way + fighter.Behind + 150., pColumn->pRoad->GetLength()});
        }
    }

    // Two of a patrol are busy with a player who has a weapon out (NpcSteel.inl): the others go as far as they were sent last and wait there
    const Column* pStops = nullptr;
    for (const auto& [pActor, role] : own)
    {
        if (NpcTalkService::IsWithSteel(pActor->formID))
            pStops = ColumnOf(pActor);
    }
    const auto cIsAtGate = [](const Actor* apMan) { return std::any_of(CityGate::All().begin(), CityGate::All().end(), [&](const CityGate& acGate) { return Flat(ToPoint(acGate.At), apMan->position) < 500.f; }); }; // nobody waits in one

    // The closest of them on his own side of the wall whom not everybody is at yet
    const auto cBesideHim = [&](const Actor* apMan, Role aRole, float aReach) -> Actor* {
        if (!s_turnsToBeside)
            return nullptr;
        Actor* pBest = nullptr;
        float best = aReach;
        for (const Near& other : aRole == Role::kRaider ? prey : raiders)
        {
            if ((other.Is != Role::kRaider && other.Is != Role::kDefender && !(other.Is == Role::kPlayer && IsFoeOf(apMan, other.pActor))) || other.pActor == apMan || std::abs(other.pActor->position.z - apMan->position.z) > kAsHigh || other.pActor->GetWorldSpace() != apMan->GetWorldSpace())
                continue;
            const float cAway = Flat(other.pActor->position, apMan->position);
            if (cAway >= best || ShackleService::IsBound(other.pActor->formID) || other.pActor->actorState.IsBleedingOut())
                continue;
            const auto cAfter = after.find(other.pActor->formID);
            if (cAfter != after.end() && cAfter->second.Who.size() >= cAfter->second.Most && cAway > kNextTo)
                continue;
            if (m_world.ctx().at<GateService>().AreApart(m_battle.City, other.pActor->position, apMan->position))
                continue;
            best = cAway;
            pBest = other.pActor;
        }
        return pBest;
    };
    if (aNow >= m_nextOffs)
    {
        const Offs cWas = std::exchange(m_offs, {});
        if (cWas.Behind + cWas.Past + cWas.Runs + cWas.Ram + cWas.Spare + cWas.Idle + cWas.Other + cWas.Turned + cWas.LookedRound)
            spdlog::info("Battle: called off in 10 s: {} from somebody behind the wall, {} who go past, {} who run on, {} with the ram, {} too many at one, {} who did nothing, {} others; {} turned to one beside them instead, {} looked round from the gate, {} began a fight",
                         cWas.Behind, cWas.Past, cWas.Runs, cWas.Ram, cWas.Spare, cWas.Idle, cWas.Other, cWas.Turned, cWas.LookedRound, cWas.Began);
        m_nextOffs = aNow + 10s;
    }

    /* push61 */
    if (m_nextOffs == aNow + 10s) // just now
    {
        if (const Pushed cWas = std::exchange(m_pushed, {}); cWas.Gap + cWas.Blocked + cWas.On + cWas.Other + cWas.Waits)
            spdlog::info("Battle: pushes on in 10 s: {} towards a gap, {} fight who stands in it, {} are through, {} wait their turn; {} took another one who has room, {} go on past them, {} stay beside theirs; {} keep to their place at a shut gate",
                         cWas.Gap, cWas.Blocked, cWas.Through, cWas.Queue, cWas.Other, cWas.On, cWas.Beside, cWas.Waits);
    }

    {
        std::vector<const Actor*> foes;
        const bool cRaidersCome = !m_battle.AreWeAttacking; // whose place it is
        for (const Near& other : cRaidersCome ? raiders : prey)
        {
            if (other.Is == (cRaidersCome ? Role::kRaider : Role::kDefender))
                foes.push_back(other.pActor);
        }
        PickFront(foes, aNow);
    }

    // In front of a gap not everybody at once: the closest dozen run, the others keep their places until it's their turn
    std::set<uint32_t> goes;
    if (m_isOn && s_pushesOn > 0)
    {
        constexpr size_t kAtOnce = 12;
        constexpr float kJoins = 650.f; // whoever is further away than this comes closer first
        std::map<const CityGate*, std::vector<std::pair<float, uint32_t>>> queues;
        for (const auto& [pActor, role] : own)
        {
            const auto it = m_fighters.find(pActor->formID);
            if (it == m_fighters.end() || !it->second.pGap)
                continue;
            if (!it->second.pGap->IsOutside(pActor->position.x, pActor->position.y)) // in it or through, he takes nobody's turn
                goes.insert(pActor->formID);
            else
                queues[it->second.pGap].emplace_back(Flat(ToPoint(it->second.pGap->At), pActor->position) + (aNow < it->second.GapRests ? 400.f : 0.f) - (s_gapWay > 0 && (it->second.GateSpot >= 1000 && it->second.GateSpot != 1002) ? 150.f : 0.f), pActor->formID);
        }
        for (auto& [_, queue] : queues)
        {
            std::sort(queue.begin(), queue.end());
            for (size_t i = 0; i < queue.size(); ++i)
            {
                if (i < kAtOnce || queue[i].first > kJoins)
                    goes.insert(queue[i].second);
            }
        }
    }

    size_t hunts = 0;
    std::shuffle(own.begin(), own.end(), std::minstd_rand(static_cast<uint32_t>(aNow.time_since_epoch().count()))); // nobody waits forever for a turn
    for (const auto& [pActor, role] : own)
    {
        Fighter& fighter = m_fighters[pActor->formID];
        if (fighter.Pushes && aNow - fighter.PushedAt > 800ms) // nobody told him to any more
            PushOn(pActor, fighter, false, aNow);
        if (m_orders.count(pActor->formID) || m_marching.count(pActor->formID)) // a player has their say
        {
            fighter.MovedAt = aNow;
            continue;
        }
        // Up a ladder inside a locked gate, or on the way to it (BattleSiege.inl)
        if (const auto cLadder = m_climbers.find(pActor->formID); cLadder != m_climbers.end() && cLadder->second.IsSiege)
        {
            fighter.MovedAt = aNow;
            fighter.IsInside = false;
            if (cLadder->second.Is == Climber::kGoes) // calm on the way there, or a fight takes them off it
            {
                if (aNow >= fighter.CalmUntil)
                    fighter.Temper = std::max(1.f, pActor->GetActorValue(ActorValueInfo::kAggression));
                fighter.CalmUntil = aNow + kStaysCalm;
                if (pActor->GetActorValue(ActorValueInfo::kAggression) > 0.f)
                    Soothe(pActor, 0.f);
                if (pActor->IsInCombat())
                    pActor->StopCombat();
            }
            else if (fighter.CalmUntil != Clock::time_point{}) // up there they shoot
            {
                Soothe(pActor, fighter.Temper);
                fighter.CalmUntil = {};
            }
            continue;
        }
        // The garrison bell: in through the gates, and into the rows once they are shut (BattleGarrison.inl)
        if (RetreatsIn(pActor, fighter, aNow))
            continue;
        if (const bool cIsBusy = NpcTalkService::IsWithSteel(pActor->formID) || m_world.ctx().at<ShackleService>().IsLeading(pActor); !pActor->IsInCombat() && (cIsBusy || (pStops && ColumnOf(pActor) == pStops && !cIsAtGate(pActor))))
        {
            fighter.MovedAt = aNow;
            if (cIsBusy)
                fighter.Goal = static_cast<size_t>(-1); // sent on again afterwards
            continue;
        }
        if (RiderService::StaysUp(pActor) && fighter.Stuck >= 2)
            m_world.ctx().at<RiderService>().GetOff(pActor->formID, "stuck on the way");
        if (RiderService::IsGettingOn(pActor)) // sent off once they're up
            continue;
        if (RiderService::IsCircling(pActor->formID)) // busy with one of the enemies
        {
            fighter.MovedAt = aNow;
            continue;
        }
        if (RiderService::IsRidingPast(pActor->formID)) // swings at whoever is beside the horse, that's all their fighting
        {
            March(pActor, fighter, role, aNow);
            continue;
        }
        // A gate has come down: through there before anything else, and nobody on the way is fought but whoever he can reach
        const bool cAttacks = m_isOn && (role == Role::kDefender) == m_battle.AreWeAttacking;
        if (cAttacks && s_pushesOn > 0 && !fighter.pGap && aNow >= fighter.NextGap)
        {
            fighter.NextGap = aNow + 2s;
            if (const CityGate* pGap = GapFor(pActor))
            {
                fighter.pGap = pGap;
                fighter.GapBest = 1e9f;
                fighter.GapSince = aNow;
                fighter.GapUntil = aNow + 30s;
                fighter.GateSpot = 0;
                fighter.IsAtGate = false;
                SetApproach(false);
            }
        }
        bool isBlocked = false;
        if (cAttacks && s_pushesOn > 0 && fighter.pGap)
        {
            constexpr float kReaches = 200.f;
            Actor* pFoe = cBesideHim(pActor, role, kReaches);
            if (pFoe && IsWallBetween(*fighter.pGap, pActor->position, pFoe->position))
                pFoe = nullptr;
            if (s_tracesGap && Flat(ToPoint(fighter.pGap->At), pActor->position) < 600.f)
            {
                const CityGate& cGap = *fighter.pGap;
                const double cX = cGap.Inside.X - cGap.At.X, cY = cGap.Inside.Y - cGap.At.Y, cLength = std::max(1., std::hypot(cX, cY)), cAwayX = pActor->position.x - cGap.At.X, cAwayY = pActor->position.y - cGap.At.Y;
                const AIProcess* pProcess = pActor->currentProcess;
                const auto cMark = m_watchMarks.find(pActor->formID);
                spdlog::info("Gap: {:X} {:.0f} {:.0f} goes {} foe {:X} way {} row {} mark {} pack {:X} flags {:X} pace {} fights {} moves {:X}", pActor->formID, (cAwayX * cX + cAwayY * cY) / cLength, (cAwayY * cX - cAwayX * cY) / cLength,
                             goes.count(pActor->formID), pFoe ? pFoe->formID : 0, fighter.GateSpot, fighter.LineSpot, cMark == m_watchMarks.end() ? -1 : static_cast<int>(cMark->second),
                             pProcess && pProcess->package ? pProcess->package->formID : 0, pProcess ? pProcess->packageFlags : 0, pProcess ? pProcess->packagePace : 9, pActor->IsInCombat(), pActor->actorState.flags1);
            }
            if (!pFoe && !goes.count(pActor->formID)) // not his turn yet
            {
                ++m_pushed.Queue;
                fighter.GapUntil = std::max(fighter.GapUntil, aNow + 25s);
                fighter.GapBest = 1e9f;
                fighter.GapSince = fighter.MovedAt = aNow;
                if (s_gapWay > 1 && fighter.LineSpot < 0 && fighter.GateSpot != 1002)
                {
                    const CityGate& cGap = *fighter.pGap;
                    const double cX = cGap.Outside.X - cGap.At.X, cY = cGap.Outside.Y - cGap.At.Y, cLength = std::max(1., std::hypot(cX, cY));
                    const uint32_t cMix = pActor->formID * 2654435761u >> 16;
                    const double cBeside = ((pActor->position.y - cGap.At.Y) * cX - (pActor->position.x - cGap.At.X) * cY >= 0. ? 1. : -1.) * (170. + cMix % 4 * 65.), cDeep = 200. + (cMix >> 2) % 5 * 65.;
                    NiPoint3 to{};
                    to.x = static_cast<float>(cGap.At.X + cX / cLength * cDeep - cY / cLength * cBeside);
                    to.y = static_cast<float>(cGap.At.Y + cY / cLength * cDeep + cX / cLength * cBeside);
                    to.z = static_cast<float>(cGap.Outside.Z);
                    fighter.GateSpot = 1002;
                    SendToPost(pActor, to);
                }
                PushOn(pActor, fighter, true, aNow);
                continue;
            }
            if (!pFoe)
            {
                if (const float cTo = Flat(ToPoint(fighter.pGap->At), pActor->position); cTo < fighter.GapBest - 40.f || fighter.LineSpot >= 0)
                {
                    fighter.GapBest = cTo;
                    fighter.GapSince = aNow;
                }
                else if (aNow - fighter.GapSince > 6s) // the next one, he may be in somebody's way or have somebody in his
                {
                    fighter.GapRests = aNow + 5s;
                    fighter.GapBest = 1e9f;
                    fighter.GapSince = aNow;
                }
                fighter.LineSpot = -1; // out of his row
                fighter.pLineGate = nullptr;
                GoThrough(pActor, fighter, aNow);
                ++(fighter.pGap ? m_pushed.Gap : m_pushed.Through);
                PushOn(pActor, fighter, fighter.pGap != nullptr, aNow);
                continue;
            }
            isBlocked = true;
            ++m_pushed.Blocked;
            PushOn(pActor, fighter, false, aNow);
            spare.erase(pActor->formID);
            fighter.GapUntil = std::max(fighter.GapUntil, aNow + 10s);
            const Actor* pHas = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
            if (!pHas || pHas->IsDead() || Flat(pHas->position, pActor->position) > kReaches * 1.25f)
            {
                if (aNow >= fighter.NextTurn)
                {
                    TurnToBeside(pActor, fighter, pFoe, aNow);
                    if (const auto it = after.find(pFoe->formID); it != after.end())
                        it->second.Who.emplace_back(0.f, pActor->formID);
                }
                fighter.MovedAt = aNow;
                continue;
            }
        }
        // Outside, and every gate is shut: nobody fights whoever is behind the wall, he goes to the gate. Only bows shoot up there
        const auto& cGates = m_world.ctx().at<GateService>();
        const bool cIsOutside = m_isOn && (role == Role::kDefender) == m_battle.AreWeAttacking && cGates.InTheWay(m_battle.City, pActor->position);
        // The same the other way round: his place is shut, whoever stands outside has to come in first
        const bool cIsInside = !cIsOutside && HoldsInside(pActor->formID) && !cGates.InTheWay(m_battle.City, pActor->position);
        if (!cIsInside && std::exchange(fighter.IsInside, false)) // a gate has come down
        {
            fighter.LineSpot = -1;
            fighter.pLineGate = nullptr;
            if (fighter.CalmUntil != Clock::time_point{})
                fighter.CalmUntil = aNow;
            fighter.NextHunt = {};
        }
        fighter.IsInside = cIsInside;
        const Actor* pBehindWall = (cIsOutside || cIsInside) && pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        const bool cIsCrew = cIsOutside && IsAtWinch(pActor);
        if (pBehindWall && !cGates.AreApart(m_battle.City, pBehindWall->position, pActor->position))
            pBehindWall = nullptr;
        if (pBehindWall && Flat(pBehindWall->position, pActor->position) < kBowShot)
        {
            const int32_t cHeld = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, pActor, 0);
            if ((cHeld == kBowHeld || cHeld == kCrossbowHeld) && (cIsOutside || pActor->position.z > pBehindWall->position.z + 130.f)) // from inside only over the wall
                pBehindWall = nullptr;
        }
        // One of them has come out and stands right behind him: the wood can wait
        if (cIsOutside && !cIsCrew && !pActor->IsInCombat() && !pActor->actorState.IsBleedingOut() && aNow >= fighter.NextTurn)
        {
            if (Actor* pFoe = cBesideHim(pActor, role, kAtHisBack))
            {
                ++m_offs.LookedRound;
                TurnToBeside(pActor, fighter, pFoe, aNow);
                if (const auto it = after.find(pFoe->formID); it != after.end())
                    it->second.Who.emplace_back(0.f, pActor->formID);
                continue;
            }
        }
        // Straight up to the top, and no fight they can walk away from before they're there
        const auto& goals = BattleGround::Of(m_battle.City).Goals;
        const bool cIsOnWayUp = m_isOn && fighter.IsStorm && !FlagGoalFor(false, pActor->formID) && (role == Role::kDefender) == m_battle.AreWeAttacking && fighter.MovedAt != Clock::time_point{} && !goals.empty() &&
                                CanReach(goals, goals.size() - 1) && Flat(ToPoint(goals.back()), pActor->position) > kAtTheTop;
        if ((cIsOnWayUp || cIsOutside || cIsInside) && !pActor->IsInCombat())
        {
            if (aNow >= fighter.CalmUntil)
                fighter.Temper = std::max(1.f, pActor->GetActorValue(ActorValueInfo::kAggression));
            fighter.CalmUntil = aNow + kStaysCalm;
            if (pActor->GetActorValue(ActorValueInfo::kAggression) > 0.f)
                Soothe(pActor, 0.f);
        }
        else if (!cIsOnWayUp && !cIsOutside && fighter.IsStorm && m_isOn && aNow < fighter.CalmUntil && fighter.Goal + 1 == goals.size() && fighter.ArrivedAt == Clock::time_point{})
            fighter.CalmUntil = aNow; // they're up there
        const bool cIsCalm = aNow < fighter.CalmUntil;
        if (!cIsCalm && fighter.CalmUntil != Clock::time_point{})
        {
            Soothe(pActor, fighter.Temper);
            fighter.CalmUntil = {};
        }
        if (pActor->IsInCombat())
        {
            Actor* pTarget = pActor->GetCombatTarget();
            if (pTarget && !pTarget->IsDead())
            {
                const float cHealth = pActor->GetActorValue(ActorValueInfo::kHealth), cMagicka = pActor->GetActorValue(ActorValueInfo::kMagicka);
                const float cFoeHealth = pTarget->GetActorValue(ActorValueInfo::kHealth);
                if (fighter.Against != pTarget->formID || cFoeHealth < fighter.FoeHealth - 0.5f || cHealth < fighter.ActHealth)
                    fighter.Nudges = 0;
                fighter.FoeHealth = cFoeHealth;
                if (fighter.Against != pTarget->formID || std::hypot(pActor->position.x - fighter.ActX, pActor->position.y - fighter.ActY) > kAStep || pActor->actorState.GetAttackState() != 0 || cHealth < fighter.ActHealth || cMagicka < fighter.ActMagicka)
                {
                    fighter.Against = pTarget->formID;
                    fighter.ActX = pActor->position.x;
                    fighter.ActY = pActor->position.y;
                    fighter.ActedAt = aNow;
                }
                // The fight in front of the gate is for the others, unless somebody comes for them
                constexpr float kLeavesHimBe = 350.f;
                // The two of the trebuchet run there through all of it, and only fight once they're at the winch
                const bool cRunsThere = cIsCrew && (!fighter.IsAtGate || (fighter.GateSpot != 22 && fighter.GateSpot != 23) || std::hypot(fighter.GateX - pActor->position.x, fighter.GateY - pActor->position.y) > 300.f);
                const bool cGoesWithRam = cRunsThere || (cIsOutside && cHealth >= fighter.ActHealth && Flat(pTarget->position, pActor->position) > kLeavesHimBe && (cIsCrew || GoesWithRam(pActor)));
                fighter.ActHealth = cHealth;
                fighter.ActMagicka = cMagicka;
                const float cOff = Flat(pTarget->position, pActor->position); // pGap: nobody stops in a gate that has just come down for somebody further away
                const bool cIsIdle = aNow - fighter.ActedAt > (cOff > kFarOff ? kFarAway : cOff > kNextTo ? kWaitsHisTurn : kDoesNothing);
                const bool cGetsOn = Flat(pTarget->position, pActor->position) < kInFight || std::hypot(pActor->position.x - fighter.FightX, pActor->position.y - fighter.FightY) > kAStep ||
                                     aNow - fighter.FightAt > kGivesUp * 2; // the first look at this fight
                if (cGetsOn)
                {
                    fighter.FightX = pActor->position.x;
                    fighter.FightY = pActor->position.y;
                    fighter.FightAt = aNow;
                }
                const bool cGoesPast = cIsOnWayUp && aNow >= fighter.NextHunt && Flat(pTarget->position, pActor->position) > kPushesPast;
                if (cGoesPast)
                    fighter.NextHunt = aNow + kPushesOn;
                // A player who has nothing to do with it
                const bool cLetsBe = pTarget->GetExtension() && (pTarget == PlayerCharacter::Get() || pTarget->GetExtension()->IsPlayer()) && !IsFoeOf(pActor, pTarget);
                if (cLetsBe)
                    spdlog::info("Battle: {:X} lets the player {:X} be, {:.0f} away", pActor->formID, pTarget->formID, Flat(pTarget->position, pActor->position));
                const bool cRunsOn = !isBlocked && RunsOn(pActor, fighter, pTarget);
                const bool cIsSpare = cLetsBe || pBehindWall || cGoesPast || cRunsOn || cGoesWithRam || spare.count(pActor->formID) != 0 || cIsHarmless(pTarget) || ShackleService::IsBound(pTarget->formID);
                if (!cIsSpare && cOff < kNextTo && std::abs(pTarget->position.z - pActor->position.z) < kSameHeight && fighter.Nudges < kNudges && aNow >= fighter.NextNudge && aNow - fighter.ActedAt > (fighter.Nudges ? 1400ms : kStandsThere) &&
                    !pTarget->actorState.IsBleedingOut() && !(m_isOn && cGates.AreApart(m_battle.City, pTarget->position, pActor->position))) // nor through a wall
                {
                    const int32_t cHeld = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, pActor, 1);
                    if (cHeld < 7 || cHeld == 10 || cHeld == 11) // no bow, no staff and no spell: those take their time by themselves
                    {
                        Nudge(pActor, fighter, pTarget, aNow);
                        fighter.MovedAt = aNow;
                        continue;
                    }
                }
                if (!cIsSpare && !cIsIdle && (cGetsOn || aNow - fighter.FightAt < kGivesUp))
                {
                    fighter.MovedAt = aNow;
                    fighter.Stuck = 0;
                    continue;
                }
                // Somebody beats up his comrades: he doesn't go back to his post, he walks up to them first and begins there
                if (const auto cAvenges = s_avenges.find(pActor->formID); !cIsSpare && cAvenges != s_avenges.end() && cAvenges->second == pTarget->formID)
                {
                    WalksUp& walk = s_walksUp[pActor->formID];
                    if (aNow - walk.Last > 30s)
                        walk.Tries = 0;
                    if (walk.Tries < 6)
                    {
                        ++walk.Tries;
                        walk.Last = aNow;
                        fighter.FightAt = fighter.ActedAt = fighter.MovedAt = aNow;
                        BSFixedString name("IdleForceDefaultState"); // taken over in the middle of something, they never begin
                        pActor->SendAnimationEvent(&name);
                        if (cOff > 500.f)
                        {
                            walk.Until = aNow + 12s;
                            fighter.Against = 0;
                            fighter.NextLead = {};
                            walk.Temper = std::max(1.f, pActor->GetActorValue(ActorValueInfo::kAggression));
                            Soothe(pActor, 0.f); // or the same fight begins again before he has taken a step
                            pActor->StopCombat();
                            spdlog::info("Battle: {:X} can't begin with {:X} from {:.0f} away and walks up first ({})", pActor->formID, pTarget->formID, cOff, walk.Tries);
                        }
                        continue;
                    }
                }
                // Too many at this one: another one close by who has room for him, else on his way without a look at any of them. Called off he only began the same
                // fight again half a second later, weapon away, weapon out
                if (m_isOn && s_pushesOn > 1 && !cLetsBe && !pBehindWall && !cGoesWithRam && (cGoesPast || spare.count(pActor->formID) != 0) && !m_healers.count(pActor->formID) && !pActor->actorState.IsBleedingOut())
                {
                    if (Actor* pOther = cGoesPast ? nullptr : cBesideHim(pActor, role, kInFight); pOther && pOther != pTarget)
                    {
                        ++m_pushed.Other;
                        PushOn(pActor, fighter, false, aNow);
                        TurnToBeside(pActor, fighter, pOther, aNow);
                        if (const auto it = after.find(pOther->formID); it != after.end())
                            it->second.Who.emplace_back(0.f, pActor->formID);
                        continue;
                    }
                    if (!cGoesPast && cOff < kNextTo) // he may as well strike
                    {
                        ++m_pushed.Beside;
                        PushOn(pActor, fighter, false, aNow);
                        fighter.MovedAt = aNow;
                        continue;
                    }
                    ++m_pushed.On;
                    if (!fighter.Pushes)
                    {
                        fighter.FightAt = fighter.ActedAt = aNow;
                        if (fighter.Goal < 128 || fighter.Goal == static_cast<size_t>(-1))
                            SendTo(pActor, fighter, fighter.Goal, aNow);
                    }
                    else
                        March(pActor, fighter, role, aNow);
                    PushOn(pActor, fighter, true, aNow);
                    continue;
                }
                // Whoever can't be reached is behind the wall, but one of them stands here
                if ((cIsOutside || cIsInside) && !cRunsThere && !cLetsBe && !pActor->actorState.IsBleedingOut())
                {
                    if (Actor* pFoe = cBesideHim(pActor, role, kBeside); pFoe && pFoe != pTarget)
                    {
                        ++m_offs.Turned;
                        TurnToBeside(pActor, fighter, pFoe, aNow);
                        if (const auto it = after.find(pFoe->formID); it != after.end())
                            it->second.Who.emplace_back(0.f, pActor->formID);
                        continue;
                    }
                }
                // One on the other side of a shut gate, and nobody of them on his own: he does what he's there for, that fight never takes him anywhere
                if (m_isOn && pBehindWall && s_pushesOn > 2 && !cLetsBe && !pActor->actorState.IsBleedingOut())
                {
                    ++m_pushed.Waits;
                    fighter.FightAt = fighter.ActedAt = aNow;
                    fighter.Against = 0;
                    if (!fighter.Pushes)
                        fighter.NextGate = std::min(fighter.NextGate, aNow);
                    March(pActor, fighter, role, aNow);
                    PushOn(pActor, fighter, true, aNow);
                    continue;
                }
                ++(pBehindWall ? m_offs.Behind : cGoesPast ? m_offs.Past : cRunsOn ? m_offs.Runs : cGoesWithRam ? m_offs.Ram : spare.count(pActor->formID) ? m_offs.Spare : cIsSpare ? m_offs.Other : m_offs.Idle);
                // Too far away to do anything and not a step closer in all that time. Without a temper they don't start again at
                // once, whoever hits them still gets it back
                if (!cIsSpare)
                {
                    spdlog::info("Battle: {:X} {} {:X}, {:.0f} away and {:.0f} higher, goes on", pActor->formID, cIsIdle ? "does nothing against" : "can't get to", pTarget->formID, Flat(pTarget->position, pActor->position), pTarget->position.z - pActor->position.z);
                    fighter.Shuns = pTarget->formID;
                    fighter.ShunsUntil = aNow + kLeftAlone;
                    OutOfReach& reach = m_outOfReach[pTarget->formID];
                    if (aNow > reach.Until || std::hypot(pTarget->position.x - reach.X, pTarget->position.y - reach.Y) > kInFight)
                        reach = {0, pTarget->position.x, pTarget->position.y, {}};
                    ++reach.Times;
                    reach.Until = aNow + kLeftAlone;
                    if (cIsIdle)
                    {
                        BSFixedString name("IdleForceDefaultState"); // taken over in the middle of something, they never begin
                        pActor->SendAnimationEvent(&name);
                    }
                }
                if (!cIsCalm)
                    fighter.Temper = pActor->GetActorValue(ActorValueInfo::kAggression);
                fighter.CalmUntil = aNow + kStaysCalm;
                fighter.FightAt = fighter.ActedAt = aNow;
                fighter.Against = 0;
                Soothe(pActor, 0.f);
                pActor->StopCombat();
                if (cIsOutside || cIsInside || fighter.pGap)
                {
                    fighter.NextGate = std::min(fighter.NextGate, fighter.pGap ? aNow : aNow + 1500ms); // his way, once more
                    March(pActor, fighter, role, aNow);
                }
                else if (fighter.Goal < 128 || fighter.Goal == static_cast<size_t>(-1)) // else a post, and that isn't one of the goals
                    SendTo(pActor, fighter, fighter.Goal, aNow);
                continue;
            }
        }
        // A player whom the men of a checkpoint have found out: everybody of theirs around goes for him, also when he only wanted to run.
        // Or the guard who has the key of the slaves: he stands further away from the road
        if (const auto cAvenges = s_avenges.find(pActor->formID); cAvenges != s_avenges.end() && !pActor->IsInCombat())
        {
            if (Actor* pWho = Cast<Actor>(TESForm::GetById(cAvenges->second)); pWho && (pWho->formID != fighter.Shuns || aNow >= fighter.ShunsUntil))
            {
                fighter.CalmUntil = {};
                fighter.MovedAt = fighter.FightAt = fighter.ActedAt = aNow;
                fighter.Goal = static_cast<size_t>(-1); // back to his post afterwards
                if (fighter.Chases != pWho->formID)
                {
                    std::erase_if(m_moves, [&](const Move& acMove) { return acMove.Who == pActor->formID; });
                    m_world.ctx().at<NpcTalkService>().Perform(pActor, "stop");
                    spdlog::info("Battle: {:X} sees {:X} beat up his comrades and goes for them, {:.0f} away", pActor->formID, pWho->formID, Flat(pWho->position, pActor->position));
                }
                GoFor(pActor, fighter, pWho, aNow);
                continue;
            }
        }
        else if (const auto cWalk = s_walksUp.find(pActor->formID); cAvenges == s_avenges.end() && cWalk != s_walksUp.end() && !pActor->IsInCombat()) // it's over
        {
            Soothe(pActor, cWalk->second.Temper);
            s_walksUp.erase(cWalk);
            fighter.Chases = 0;
            fighter.Goal = static_cast<size_t>(-1);
        }
        // In a battle too, for a leader close by whom nothing stands in front of
        if (!m_hunted.empty() && !pActor->IsInCombat())
        {
            const auto cOwn = m_roles.find(pActor->formID);
            const auto cPrey = std::find_if(m_hunted.begin(), m_hunted.end(), [&](const auto& acOne) {
                if (m_isOn && (Flat(acOne.first->position, pActor->position) > 1800.f || !IsHead(acOne.first) || ShackleService::IsBound(acOne.first->formID) || m_world.ctx().at<GateService>().AreApart(m_battle.City, acOne.first->position, pActor->position)))
                    return false;
                const bool cIsHelp = std::find(m_helped.begin(), m_helped.end(), acOne) != m_helped.end();
                return cOwn != m_roles.end() && acOne.second == cOwn->second.Side && (!cIsHelp || m_called.count({acOne.first->formID, pActor->formID})) && acOne.first->GetWorldSpace() == pActor->GetWorldSpace() && Flat(acOne.first->position, pActor->position) < (acOne.first == PlayerCharacter::Get() || (acOne.first->GetExtension() && acOne.first->GetExtension()->IsRemotePlayer()) ? 3000.f : 5000.f);
            });
            if (cPrey != m_hunted.end())
            {
                Soothe(pActor, std::max(fighter.Temper, 1.f));
                fighter.CalmUntil = {};
                fighter.MovedAt = fighter.FightAt = aNow;
                fighter.Goal = static_cast<size_t>(-1); // back to the others afterwards
                if (fighter.Chases != cPrey->first->formID) // no more sitting around
                {
                    std::erase_if(m_moves, [&](const Move& acMove) { return acMove.Who == pActor->formID; });
                    m_world.ctx().at<NpcTalkService>().Perform(pActor, "stop");
                    spdlog::info("Battle: {:X} goes for {:X}, {:.0f} away", pActor->formID, cPrey->first->formID, Flat(cPrey->first->position, pActor->position));
                }
                GoFor(pActor, fighter, cPrey->first, aNow);
                continue;
            }
        }
        if (GuardsMine(pActor, fighter, aNow))
            continue;
        if (const auto cNumber = ownIds.find(pActor->formID); ServesOutpost(pActor, cNumber == ownIds.end() ? 0 : cNumber->second, aNow))
            continue;
        const Column* pRound = ColumnOf(pActor);
        const bool cWaitsHere = pRound && pRound->pRoad && pRound->pRoad->GetLap() > 0.;
        if (!cWaitsHere && !cIsOnWayUp && !cIsCrew && !fighter.pGap && aNow >= fighter.NextHunt && hunts < kMostHunts && !m_healers.count(pActor->formID))
        {
            const Near* pBest = nullptr;
            float best = 1.f;
            // Whoever has just given up only looks right around
            const bool cIsWalking = ColumnOf(pActor) != nullptr;
            // Once they're at the town at the end of their road they go for whoever they see
            const bool cHasArrived = cIsWalking && pRound->pRoad && !cWaitsHere && fighter.Way >= pRound->pRoad->GetLength() - 5000.;
            const bool cIsNarrow = cIsCalm || (cIsWalking && !cHasArrived);
            const auto* pWorldSpace = pActor->GetWorldSpace();
            const auto cSideOf = [&](const Actor* apWho) {
                const auto it = m_roles.find(apWho->formID);
                return it == m_roles.end() ? uint8_t{0xFF} : it->second.Side;
            };
            const uint8_t cSide = cSideOf(pActor);
            for (const Near& other : role == Role::kRaider ? prey : raiders)
            {
                if (other.Is == Role::kPlayer && !IsFoeOf(pActor, other.pActor))
                    continue; // nobody of theirs
                // On the road everybody only fights their own enemies
                if (const uint8_t cOther = cIsWalking ? cSideOf(other.pActor) : 0xFF; cSide != 0xFF && cOther != 0xFF && RelationOf(cSide, cOther) != kEnemy)
                    continue;
                if (std::abs(other.pActor->position.z - pActor->position.z) > kStorey || other.pActor->GetWorldSpace() != pWorldSpace)
                    continue;
                if (m_isOn && (cIsOutside || cIsInside || Flat(other.pActor->position, pActor->position) > kInFight) && m_world.ctx().at<GateService>().AreApart(m_battle.City, other.pActor->position, pActor->position))
                    continue; // behind a gate that is shut
                const auto cAfter = role == Role::kRaider || other.Is == Role::kPerson || other.Is == Role::kPlayer ? after.find(other.pActor->formID) : after.end();
                if (cAfter != after.end() && cAfter->second.Who.size() >= cAfter->second.Most)
                    continue;
                // The nearest, and the people a little before the ones who fight back
                const float cReach = (other.Is == Role::kPlayer ? kHearsPlayer : kSees) * (role == Role::kRaider ? cRaiders : cDefenders);
                const float cFlat = Flat(other.pActor->position, pActor->position);
                if ((cIsNarrow && cFlat > kInFight) || (other.pActor->formID == fighter.Shuns && aNow < fighter.ShunsUntil))
                    continue;
                const auto cAlone = m_outOfReach.find(other.pActor->formID);
                if (cAlone != m_outOfReach.end() && aNow < cAlone->second.Until && cAlone->second.Times >= kSeveral && cFlat > kInFight && std::hypot(other.pActor->position.x - cAlone->second.X, other.pActor->position.y - cAlone->second.Y) < kInFight)
                    continue;
                const float cAway = cFlat / cReach * (other.Is == Role::kPerson ? 0.8f : 1.f);
                if (cAway < best)
                {
                    best = cAway;
                    pBest = &other;
                }
            }
            if (pBest)
            {
                ++hunts;
                ++m_offs.Began;
                fighter.NextHunt = aNow + kHuntAgain;
                fighter.MovedAt = aNow;
                if (cIsCalm)
                {
                    Soothe(pActor, fighter.Temper);
                    fighter.CalmUntil = {};
                }
                if (cIsWalking)
                    pActor->SetActorValue(ActorValueInfo::kAggression, 1.f); // until they walk on
                PushOn(pActor, fighter, false, aNow);
                pActor->StartCombat(pBest->pActor);
                if (const auto cAfter = after.find(pBest->pActor->formID); cAfter != after.end())
                    cAfter->second.Who.emplace_back(0.f, pActor->formID);
                continue;
            }
        }
        March(pActor, fighter, role, aNow);
    }
    TellStanding(aNow);
    UpdateLed(aNow);
}

// For the log: who stands around, and whether it's this game that runs them
void BattleService::TellStanding(Clock::time_point aNow) noexcept
{
    std::erase_if(m_still, [&](const auto& acEntry) { return aNow - acEntry.second.SeenAt > 10s; });
    if (aNow < m_nextStanding)
        return;
    m_nextStanding = aNow + kStandingEvery;
    const size_t cGoals = BattleGround::Of(m_battle.City).Goals.size();
    uint32_t here = 0, fighting = 0, calm = 0, atTop = 0, onTheWay = 0, others = 0;
    for (const auto& [formId, still] : m_still)
    {
        if (still.SeenAt != aNow)
            continue;
        ++here;
        if (aNow - still.Since < kStanding)
            continue;
        const Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
        const auto cFighter = m_fighters.find(formId);
        if (!pActor || cFighter == m_fighters.end() || !IsOwn(formId))
            ++others;
        else if (pActor->IsInCombat())
            ++fighting;
        else if (aNow < cFighter->second.CalmUntil)
            ++calm;
        else
            ++(cFighter->second.ArrivedAt != Clock::time_point{} && cFighter->second.Goal + 1 == cGoals ? atTop : onTheWay);
    }
    if (here)
        spdlog::info("Battle: {} soldiers here, standing: {} in a fight, {} who gave somebody up, {} at the top, {} on the way, {} run by another game", here, fighting, calm, atTop, onTheWay, others);
}

void BattleService::SendTo(Actor* apActor, Fighter& aFighter, size_t aGoal, Clock::time_point aNow) noexcept
{
    aFighter.Goal = aGoal;
    aFighter.Leg = -1;
    aFighter.ArrivedAt = {};
    aFighter.MovedAt = aNow;
    aFighter.LastX = apActor->position.x;
    aFighter.LastY = apActor->position.y;
    if (const auto* pGoals = Find<TESFaction>(kGoals))
        apActor->SetFactionRank(pGoals, static_cast<int8_t>(aGoal));
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

void BattleService::SetApproach(bool aIsWalking) noexcept
{
    if (std::exchange(m_areWalking, aIsWalking) == aIsWalking)
        return;
    // To the first goal, and to the marks in front of the four gates (BattleGates.cpp)
    constexpr uint32_t kFirstGoal = 0x840, kLed = 0xC20;
    for (const uint32_t cId : {kFirstGoal, kLed + 31, kLed + 26, kLed + 25, kLed + 24})
    {
        if (auto* pPackage = Find<TESPackage>(cId))
            pPackage->ucPace = aIsWalking ? TESPackage::kFastWalk : TESPackage::kRun;
    }
    spdlog::info("Battle: they {} up to the city", aIsWalking ? "walk" : "run");
}

// The next point of the road in front of the gate on the way to the goal, one that brings him closer. -1: none
int BattleService::NextLeg(const NiPoint3& acAt, const NiPoint3& acGoal) const noexcept
{
    const auto& yard = BattleGround::Of(m_battle.City).Yard;
    int best = -1;
    float nearest = 3500.f;
    for (size_t i = 0; i < yard.size() && i < 8; ++i)
    {
        const NiPoint3 cPoint = ToPoint(yard[i]);
        const float cAway = Flat(cPoint, acAt);
        if (cAway >= kThere && cAway < nearest && Flat(cPoint, acGoal) + kThere < Flat(acAt, acGoal))
        {
            best = static_cast<int>(i);
            nearest = cAway;
        }
    }
    return best;
}

bool BattleService::IsSeen(const NiPoint3& acPlace) const noexcept
{
    return ToNearestPlayer(acPlace) < kUnseen;
}

bool BattleService::PutUnseen(Actor* apActor, const NiPoint3& acPlace) noexcept
{
    if (IsSeen(apActor->position) || IsSeen(acPlace))
        return false;
    TESObjectCELL* pCell = CellAt(apActor->GetWorldSpace(), acPlace);
    if (!pCell || !pCell->IsAttached())
        return false;
    apActor->MoveTo(pCell, acPlace);
    return true;
}

bool BattleService::LeadTo(Actor* apActor, size_t aSpot, const NiPoint3& acPlace, int32_t aRank) noexcept
{
    const auto* pMark = Find<TESObjectREFR>(kFirstSpot + static_cast<uint32_t>(aSpot));
    const auto* pGoals = Find<TESFaction>(kGoals);
    TESObjectCELL* pCell = CellAt(apActor->GetWorldSpace(), acPlace);
    if (!pMark || !pGoals || !pCell || aSpot >= kSpots)
        return false;
    pMark->MoveTo(pCell, acPlace);
    apActor->SetFactionRank(pGoals, static_cast<int8_t>(aRank < 0 ? kSpotRank + aSpot : aRank));
    Call<Actor>("Actor", "EvaluatePackage", apActor);
    return true;
}

void BattleService::SetLed(Actor* apActor, bool aIsLed) noexcept
{
    Soothe(apActor, aIsLed ? 0.f : 1.f);
    if (aIsLed)
        return;
    const auto it = m_fighters.find(apActor->formID);
    size_t rank = it == m_fighters.end() ? 0 : it->second.Goal;
    if (const Column* pColumn = it == m_fighters.end() ? nullptr : ColumnOf(apActor); pColumn && pColumn - m_columns >= NotifyBattle::Army::kMore)
    {
        it->second.Goal = static_cast<size_t>(-1); // he's sent on his way again
        return;
    }
    else if (pColumn)
        rank = kFirstWalkRank + (pColumn - m_columns) * pColumn->Stops.size() + rank % pColumn->Stops.size();
    if (const auto* pGoals = Find<TESFaction>(kGoals))
        apActor->SetFactionRank(pGoals, static_cast<int8_t>(rank));
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

// ---- On foot to the city ---------------------------------------------------------------------------------------------------

void BattleService::SetColumns(const TiltedPhoques::Vector<NotifyBattle::Army>& acArmies) noexcept
{
    const bool cWereMarching = AreMarching();
    bool isNew = false;
    std::array<bool, NotifyBattle::Army::kColumns> changed{};
    for (size_t i = 0; i < std::size(m_columns); ++i)
    {
        const auto it = std::find_if(acArmies.begin(), acArmies.end(), [&](const NotifyBattle::Army& acArmy) { return acArmy.Which == i; });
        const BattleRoad* pRoad = it == acArmies.end() ? nullptr : BattleRoad::Along(it->From, {it->Via.data(), it->Via.size()}, it->To);
        m_columns[i].Members.clear();
        m_columns[i].Halts = pRoad && it->Halts;
        m_columns[i].Rows.clear();
        m_columns[i].Lurks = pRoad ? it->Lurks : 0;
        m_columns[i].Runs = pRoad && it->Runs;
        m_columns[i].To = pRoad ? it->To : uint8_t{0xFF};
        if (pRoad)
        {
            m_columns[i].Turn = static_cast<float>(it->Turn) / 1000.f;
            for (const auto& row : it->Rows)
            {
                NiPoint3& at = m_columns[i].Rows[row.Id];
                at.x = static_cast<float>(row.X);
                at.y = static_cast<float>(row.Y);
                at.z = static_cast<float>(it->Height) + 10.f;
            }
        }
        if (pRoad)
            m_columns[i].Members.insert(it->Members.begin(), it->Members.end());
        if (pRoad == m_columns[i].pRoad)
            continue;
        m_columns[i].Stops.fill(0);
        m_columns[i].OnFoot = m_columns[i].Last = m_columns[i].Mark = -1.;
        m_columns[i].pRoad = pRoad;
        isNew = changed[i] = true;
        if (pRoad)
            spdlog::info("Battle: {} {} walk past here from {} to {}, column {}", it->Count, Side(it->Side).cpMen, it->From, it->To, i);
        else
            spdlog::info("Battle: column {} is gone", i);
    }
    if (!isNew || m_isOn) // when they've arrived Begin does the rest
        return;
    for (auto& [formId, fighter] : m_fighters)
    {
        if (const auto it = m_onPatrol.find(formId); cWereMarching && it != m_onPatrol.end() && !changed[it->second])
            continue; // nothing is new for these
        fighter.Way = -1.;
        fighter.WayWas = -1.;
        fighter.Behind = 0.;
        fighter.CatchesUp = false;
    }
    if (cWereMarching && AreMarching())
        return;
    m_fighters.clear();
    m_outOfReach.clear();
    m_still.clear();
    if (AreMarching())
        m_endedAt.reset();
}

BattleService::Column* BattleService::ColumnOf(const Actor* apActor) noexcept
{
    const auto it = m_roles.find(apActor->formID);
    if (const auto cPatrol = m_onPatrol.find(apActor->formID); cPatrol != m_onPatrol.end())
        return m_isOn ? nullptr : &m_columns[cPatrol->second];
    if (m_isOn || it == m_roles.end() || !it->second.CanWalk || (it->second.Is != Role::kRaider && it->second.Is != Role::kDefender))
        return nullptr;
    Column& column = m_columns[it->second.Is == Role::kDefender];
    return column.pRoad ? &column : nullptr;
}

// There are more stops on a road than markers, but only a few of them around one player
bool BattleService::PlaceStop(Column& aColumn, size_t aStop) noexcept
{
    size_t& at = aColumn.Stops[aStop % aColumn.Stops.size()];
    if (at == aStop + 1)
        return true;
    const auto* pMark = Find<TESObjectREFR>(kFirstStop + static_cast<uint32_t>((&aColumn - m_columns) * aColumn.Stops.size() + aStop % aColumn.Stops.size()));
    NiPoint3 cAt = ToPoint(aColumn.pRoad->GetStop(aStop));
    if (aColumn.pRoad->GetLap() > 0.) // nobody waits in the middle of the way
    {
        const NiPoint3 cBefore = ToPoint(aColumn.pRoad->GetStop(aStop ? aStop - 1 : aStop + 1));
        const float cX = cAt.x - cBefore.x, cY = cAt.y - cBefore.y, cLength = std::hypot(cX, cY);
        if (cLength > 1.f)
        {
            cAt.x -= cY / cLength * kBesideTheWay;
            cAt.y += cX / cLength * kBesideTheWay;
        }
    }
    TESObjectCELL* pCell = CellAt(PlayerCharacter::Get()->GetWorldSpace(), cAt);
    if (!pMark || !pCell)
        return false;
    pMark->MoveTo(pCell, cAt);
    at = aStop + 1;
    return true;
}

void BattleService::GoFor(Actor* apActor, Fighter& aFighter, Actor* apEnemy, Clock::time_point aNow) noexcept
{
    constexpr float kBegins = 1500.f, kHasMoved = 400.f;
    constexpr size_t kFirstMark = kSpots - 5; // the last ones, for the gates of a battle
    aFighter.Chases = apEnemy->formID;
    Chased* pMark = nullptr;
    const auto cWalk = s_walksUp.find(apActor->formID);
    if (!m_isOn && Flat(apEnemy->position, apActor->position) > (cWalk != s_walksUp.end() && aNow < cWalk->second.Until ? 450.f : kBegins))
    {
        for (Chased& one : m_chased)
        {
            if (one.Who == apEnemy->formID)
                pMark = &one;
        }
        for (Chased& one : m_chased)
        {
            if (!pMark && aNow - one.UsedAt > 10s)
                pMark = &one;
        }
    }
    if (pMark)
    {
        if (pMark->Who != apEnemy->formID || Flat(pMark->At, apEnemy->position) > kHasMoved)
        {
            pMark->Who = apEnemy->formID;
            pMark->At = apEnemy->position;
            aFighter.NextLead = {};
        }
        pMark->UsedAt = aNow;
        if (aNow < aFighter.NextLead)
            return;
        aFighter.NextLead = aNow + 5s;
        if (LeadTo(apActor, kFirstMark + static_cast<size_t>(pMark - m_chased.data()), pMark->At))
            return;
    }
    Soothe(apActor, std::max(aFighter.Temper, 1.f));
    apActor->StartCombat(apEnemy);
}

bool BattleService::GoOut(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    if (apActor->IsInCombat())
    {
        aFighter.CalmUntil = aNow + 30s;
        aFighter.Chases = 0;
        return true;
    }
    if (aFighter.Chases)
    {
        Actor* pOn = Cast<Actor>(TESForm::GetById(aFighter.Chases));
        const bool cIsFar = aFighter.Post && Flat(ToPoint(aFighter.Post->At), apActor->position) > kLeavesPost * 1.3f;
        if (pOn && !pOn->IsDead() && aNow < aFighter.ChaseUntil && !cIsFar && pOn->GetWorldSpace() == apActor->GetWorldSpace())
        {
            GoFor(apActor, aFighter, pOn, aNow);
            return true;
        }
        aFighter.Chases = 0;
    }
    if (aNow < aFighter.NextHunt)
        return false;
    aFighter.NextHunt = aNow + kHuntAgain;
    const auto cSideOf = [&](const Actor* apWho) {
        const auto it = m_roles.find(apWho->formID);
        return it == m_roles.end() ? uint8_t{0xFF} : it->second.Side;
    };
    const uint8_t cSide = cSideOf(apActor);
    if (cSide == 0xFF)
        return false;
    // An enemy is whoever their sides are at war with, and whoever goes for a player or for one of their own
    Actor* pEnemy = nullptr;
    float nearest = aFighter.Watch >= 0 ? kKeepsWatch : kSeesFoe;
    ForEachNear([&](Actor* apOther) {
        const uint8_t cOther = cSideOf(apOther);
        if (apOther->IsDead() || cOther == 0xFF || cOther == cSide || RelationOf(cSide, cOther) == kAlly)
            return;
        const float cAway = Flat(apOther->position, apActor->position);
        if (cAway >= nearest)
            return;
        bool isEnemy = RelationOf(cSide, cOther) == kEnemy;
        if (Actor* pTheirs = isEnemy || !apOther->IsInCombat() ? nullptr : apOther->GetCombatTarget())
            isEnemy = (pTheirs->GetExtension() && pTheirs->GetExtension()->IsPlayer()) || pTheirs->formID == 0x14 || cSideOf(pTheirs) == cSide;
        if (isEnemy)
        {
            pEnemy = apOther;
            nearest = cAway;
        }
    });
    // One who has seen them calls all of them out
    auto& alarm = m_alarms[cSide];
    if (pEnemy)
    {
        if (aNow - alarm.second > 60s) // the first to see anybody, in a long time
            CallOut(apActor, cSide, WarWords::kBell);
        alarm = {pEnemy->formID, aNow};
    }
    else if (aNow - alarm.second < 20s)
    {
        Actor* pCalled = Cast<Actor>(TESForm::GetById(alarm.first));
        if (pCalled && !pCalled->IsDead() && pCalled->GetWorldSpace() == apActor->GetWorldSpace() && Flat(pCalled->position, apActor->position) < kAnswers)
            pEnemy = pCalled;
    }
    if (!pEnemy || (aFighter.Watch >= kGuards && Flat(pEnemy->position, apActor->position) > kLeavesPost)) // a guard calls the others, and holds the gate
        return false;
    // Twice as many as there are of them, and a few more: a band on the road doesn't empty the town. Whoever stands close by goes in any case
    if (Flat(pEnemy->position, apActor->position) > kLeavesPost)
    {
        size_t foes = 0, busy = 0;
        ForEachNear([&](Actor* apOther) {
            const uint8_t cOther = cSideOf(apOther);
            if (apOther->IsDead() || cOther == 0xFF)
                return;
            if (cOther == cSide)
            {
                const auto cHow = m_fighters.find(apOther->formID);
                busy += apOther != apActor && (apOther->IsInCombat() || (cHow != m_fighters.end() && cHow->second.Chases)) ? 1 : 0;
            }
            else if (RelationOf(cSide, cOther) == kEnemy && Flat(apOther->position, pEnemy->position) < kTheirBand)
                ++foes;
        });
        if (busy >= foes * 2 + 4)
            return false;
    }
    spdlog::info("Battle: {:X} waited here and goes out to {:X}", apActor->formID, pEnemy->formID);
    Soothe(apActor, 1.f);
    aFighter.CalmUntil = aNow + 30s;
    aFighter.ChaseUntil = aNow + 25s; // then they look again
    GoFor(apActor, aFighter, pEnemy, aNow);
    return true;
}

// He goes to his place at the outpost and stays there: two look down the road, the others sit at the fire
void BattleService::KeepWatch(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    const auto posts = BattleMuster::Outposts();
    const bool cIsGuard = aFighter.Post.has_value(); // at the place itself, there he stands straight
    const size_t cNumber = static_cast<size_t>(cIsGuard ? aFighter.Watch - kGuards : aFighter.Watch), cPost = cIsGuard ? 0 : std::min(cNumber / 4, posts.size() - 1), cMan = cIsGuard ? 0 : cNumber % 4;
    const BattleMuster::Outpost& post = posts[cPost];
    const NiPoint3 cStand = ToPoint(cIsGuard ? aFighter.Post->At : post.Men[cMan]);
    const float cAway = Flat(apActor->position, cStand);
    if (cAway > (cIsGuard ? 110.f : 170.f))
    {
        if (std::hypot(apActor->position.x - aFighter.LastX, apActor->position.y - aFighter.LastY) > kAStep)
        {
            aFighter.LastX = apActor->position.x;
            aFighter.LastY = apActor->position.y;
            aFighter.MovedAt = aNow;
            aFighter.Stuck = 0;
        }
        const size_t cGoal = 1000 + static_cast<size_t>(aFighter.Watch);
        if (aFighter.Goal == cGoal && aNow - aFighter.MovedAt < kStands)
            return;
        aFighter.Stuck += aFighter.Goal == cGoal;
        aFighter.MovedAt = aNow;
        aFighter.NextIdle = aNow + 6s;
        if (aFighter.HasTakenPost && aFighter.Stuck >= 5) // no way there, so he goes back to the others
        {
            spdlog::info("Battle: {:X} can't get to post {} and goes back", apActor->formID, aFighter.Watch - kGuards);
            aFighter.Watch = -1;
            aFighter.Post.reset();
            aFighter.HasTakenPost = false;
            aFighter.NextPost = aNow + 15min;
            aFighter.Goal = static_cast<size_t>(-1);
            aFighter.Stuck = 0;
            return;
        }
        const float cFarEnough = aFighter.Stuck >= kMuchTooLong ? kHardlySeen : kUnseen;
        if (aFighter.Stuck >= 3 && ToNearestPlayer(apActor->position) > cFarEnough && ToNearestPlayer(cStand) > cFarEnough)
        {
            if (TESObjectCELL* pCell = CellAt(PlayerCharacter::Get()->GetWorldSpace(), cStand); pCell && pCell->IsAttached())
                apActor->MoveTo(pCell, cStand);
        }
        if (SendToPost(apActor, cStand))
            aFighter.Goal = cGoal;
        return;
    }
    aFighter.MovedAt = aNow;
    aFighter.Stuck = 0;
    if (!m_watchMarks.count(apActor->formID)) // so that nothing leads him away again
        SendToPost(apActor, cStand);
    if (aNow < aFighter.NextIdle)
        return;
    const uint32_t cMix = Mixed(apActor->formID + static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(aNow.time_since_epoch()).count() / 20));
    static constexpr const char* s_watches[] = {"horizon", "look", "arms", "horizon", "brow", "behind 25", "horizon", "far"};
    static constexpr const char* s_rests[] = {"warm 30", "drink", "warm 25", "talk 9", "arms", "eat"};
    static constexpr const char* s_guards[] = {"behind 40", "look", "attention", "arms", "behind 30", "horizon", "behind 45", "brow"};
    const bool cWatches = cMan < 2, cSits = cMan == 3 && Mixed(apActor->formID) % 3;
    if (cWatches || aFighter.NextIdle == Clock::time_point{}) // the way they look: down the road, or at the fire
    {
        const float cTurn = cIsGuard ? static_cast<float>(aFighter.Post->Turn) * 0.01745329f : cWatches ? static_cast<float>(post.Turn) * 0.01745329f + (cMan ? 0.35f : -0.35f) : std::atan2(static_cast<float>(post.At.X) - apActor->position.x, static_cast<float>(post.At.Y) - apActor->position.y);
        apActor->SetRotation(0.f, 0.f, std::fmod(cTurn + 6.2831853f, 6.2831853f));
    }
    m_moves.push_back({apActor->formID, cSits ? "ground 600" : cIsGuard ? s_guards[cMix % std::size(s_guards)] : cWatches ? s_watches[cMix % std::size(s_watches)] : s_rests[cMix % std::size(s_rests)], aNow + 500ms});
    aFighter.NextIdle = aNow + std::chrono::seconds(cSits ? 610 : 35 + cMix / 64 % 40);
}

// A post of the place he waits at that stands empty, the most important one first
bool BattleService::TakePost(const Actor* apActor, Fighter& aFighter, const Column& acColumn) noexcept
{
    size_t waiting = 0, guards = 0;
    for (auto& [formId, other] : m_fighters)
    {
        const auto* pOther = Cast<Actor>(TESForm::GetById(formId));
        if (!pOther || pOther->IsDead() || ColumnOf(pOther) != &acColumn)
            continue;
        ++waiting;
        guards += other.Watch >= 0 ? 1 : 0;
    }
    const auto cNotNow = [&](const char* acpWhy, size_t aHome) { // once a minute, to see from the log why a post stays empty
        if (const auto cNow = Clock::now(); cNow >= m_nextPostWord)
        {
            m_nextPostWord = cNow + 60s;
            spdlog::info("Battle: nobody more for the posts of place {}, {} of {} stand guard: {}", aHome, guards, waiting, acpWhy);
        }
        return false;
    };
    if ((guards + 1) * 2 > waiting)
        return cNotNow("half of them do", BattleRoad::kPlaces);
    size_t home = BattleRoad::kPlaces;
    float closest = kGoesToPost;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        if (!BattleGround::Has(place))
            continue;
        if (const float cOff = Flat(apActor->position, ToPoint(BattleGround::Of(place).Middle)); cOff < closest)
        {
            closest = cOff;
            home = place;
        }
    }
    if (home == BattleRoad::kPlaces)
        return cNotNow("no place is near", home);
    const auto cGuards = BattleMuster::GuardsOf(home);
    for (size_t i = 0; i < cGuards.size(); ++i)
    {
        const NiPoint3 cAt = ToPoint(cGuards[i].At);
        const int32_t cNumber = kGuards + static_cast<int32_t>(home * 16 + i);
        if (Flat(apActor->position, cAt) > kGoesToPost || std::any_of(m_fighters.begin(), m_fighters.end(), [&](const auto& acOther) { return acOther.second.Watch == cNumber; }))
            continue;
        bool isTaken = false;
        ForEachNear([&](Actor* apOther) { isTaken = isTaken || (apOther != apActor && !apOther->IsDead() && RoleOf(apOther) != Role::kNobody && RoleOf(apOther) != Role::kPlayer && Flat(apOther->position, cAt) < 150.f); });
        if (isTaken)
            continue;
        spdlog::info("Battle: {:X} takes post {} of place {}, {} of {} stand guard", apActor->formID, i, home, guards + 1, waiting);
        aFighter.Watch = cNumber;
        aFighter.Post = cGuards[i];
        aFighter.HasTakenPost = true;
        aFighter.Stuck = 0;
        return true;
    }
    return cNotNow(cGuards.empty() ? "it has no posts" : "all are taken", home);
}

// The guards of the slaves stay with them, whatever goes on around: their own way would take them into the city, and nobody would have to fight for the key
bool BattleService::GuardsMine(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    const auto cMine = m_world.ctx().at<WorldActorsService>().GetPostOf(apActor->formID);
    if (!cMine)
        return false;
    if (!aFighter.Post || aFighter.HasTakenPost)
    {
        // They look at those who dig
        float x = 0.f, y = 0.f;
        ForEachNear([&](Actor* apOther) {
            const float cX = apOther->position.x - cMine->x, cY = apOther->position.y - cMine->y;
            if (apOther == apActor || apOther->IsDead() || std::hypot(cX, cY) > 900.f || apOther->GetExtension()->IsPlayer() || RoleOf(apOther) != Role::kNobody)
                return;
            x += cX;
            y += cY;
        });
        const float cTurn = std::atan2(x, y) * 57.29578f;
        aFighter.Watch = kGuards + static_cast<int32_t>(BattleRoad::kPlaces * 16 + apActor->formID % 512);
        aFighter.Post = BattleMuster::Door{{static_cast<int32_t>(cMine->x), static_cast<int32_t>(cMine->y), static_cast<int32_t>(cMine->z)}, static_cast<int16_t>(cTurn < 0.f ? cTurn + 360.f : cTurn)};
        aFighter.HasTakenPost = false;
    }
    if (GoOut(apActor, aFighter, aNow))
    {
        aFighter.MovedAt = aNow;
        aFighter.Goal = static_cast<size_t>(-1); // back to them afterwards
        aFighter.NextIdle = aNow + 5s;
    }
    else
        KeepWatch(apActor, aFighter, aNow);
    return true;
}

// Not only those this game moves, a friend's may be closer (NpcSteel.inl)
std::vector<std::pair<Actor*, uint8_t>> BattleService::PatrolNear(const Actor* apWho, float aReach) noexcept
{
    std::vector<std::pair<Actor*, uint8_t>> men;
    auto* pPrisoners = Find<TESFaction>(kPrisoners);
    const auto cNow = Clock::now();
    for (size_t i = NotifyBattle::Army::kPatrol; !m_isOn && i < std::size(m_columns); ++i)
    {
        if (!m_columns[i].pRoad)
            continue;
        for (const uint32_t cNumber : m_columns[i].Members)
        {
            Actor* pMan = Utils::GetByServerId<Actor>(cNumber);
            if (!pMan || pMan->IsDead() || !pMan->GetNiNode() || !pMan->GetExtension() || Flat(pMan->position, apWho->position) > aReach || std::abs(pMan->position.z - apWho->position.z) > 400.f || !IsSoldier(pMan) ||
                m_party.count(pMan->formID) || m_orders.count(pMan->formID) || m_marching.count(pMan->formID) || RiderService::StaysUp(pMan) || (pPrisoners && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, pMan, pPrisoners)))
                continue;
            const uint8_t cSide = SideOfAny(pMan);
            if (const auto it = m_alarms.find(cSide); cSide == 0xFF || (it != m_alarms.end() && it->second.second != Clock::time_point{} && cNow - it->second.second < 60s))
                continue;
            men.emplace_back(pMan, cSide);
        }
    }
    std::sort(men.begin(), men.end(), [&](const auto& acOne, const auto& acOther) { return Flat(acOne.first->position, apWho->position) < Flat(acOther.first->position, apWho->position); });
    return men;
}

// 30/12: they walk, only whoever catches up with the others runs
bool BattleService::CatchUp(Actor* apActor, Fighter& aFighter, Column& aColumn, Clock::time_point aNow) noexcept
{
    const auto cWhich = static_cast<size_t>(&aColumn - m_columns);
    if (cWhich > NotifyBattle::Army::kFriends || RiderService::StaysUp(apActor))
        return false;
    const auto cWalksAgain = [&] {
        aFighter.CatchesUp = false;
        aFighter.RunsTo = -1.;
        aFighter.Goal = static_cast<size_t>(-1); // to the next stop, like everybody
        aFighter.MovedAt = aNow;
        return false;
    };
    if (!aFighter.CatchesUp)
    {
        if (aFighter.Behind < kFellBehind)
            return false;
        aFighter.CatchesUp = true;
        aFighter.RunsTo = -1.;
        aFighter.MovedAt = aNow;
        spdlog::info("Battle: {:X} runs after the others, {:.0f} behind his place", apActor->formID, aFighter.Behind);
        return false; // where the last one of them is they know a moment later
    }
    if (aFighter.Behind < kIsBack)
    {
        spdlog::info("Battle: {:X} is with them again", apActor->formID);
        return cWalksAgain();
    }
    if (aNow - aFighter.MovedAt > kStands) // no way there. He walks like the others, and that's his place from now on
    {
        aFighter.Behind = 0.;
        return cWalksAgain();
    }
    if (aNow >= aColumn.NextMark && aColumn.Last >= 0. && (aColumn.Mark < aColumn.Last + 600. || std::abs(aColumn.LastTo - aColumn.Mark) > 900.))
    {
        aColumn.Mark = aColumn.LastTo;
        aColumn.NextMark = aNow + 2s;
    }
    if (aColumn.Mark < aFighter.Way + 100.) // it's for somebody farther back, or for nobody yet
    {
        aFighter.RunsTo = -1.;
        return false;
    }
    if (aFighter.RunsTo == aColumn.Mark)
        return true;
    const auto cAt = aColumn.pRoad->At(aColumn.Mark);
    NiPoint3 to{};
    to.x = cAt.X;
    to.y = cAt.Y;
    to.z = cAt.Z + 10.f;
    SetApproach(false); // else they'd walk there
    if (!LeadTo(apActor, kCatchSpot + cWhich, to))
        return false;
    aFighter.RunsTo = aColumn.Mark;
    aFighter.Goal = static_cast<size_t>(-1);
    return true;
}

// Their army waits in a formation, and he has his place in it
bool BattleService::StandInRow(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    const auto it = m_inRows.find(apActor->formID);
    const bool cCrouches = it != m_inRows.end() && it->second.Crouches && !apActor->IsInCombat();
    // Up again when he's told to move, or it comes to a fight
    if (!cCrouches && m_crouching.erase(apActor->formID) && Ask<bool, Actor>("Actor", "IsSneaking", false, apActor))
    {
        BSFixedString up("SneakStop");
        apActor->SendAnimationEvent(&up);
    }
    if (it == m_inRows.end() || RiderService::StaysUp(apActor))
        return false;
    aFighter.MovedAt = aNow;
    aFighter.Stuck = 0;
    if (apActor->IsInCombat())
        return true;
    if (cCrouches && Flat(apActor->position, it->second.At) < 200.f && !Ask<bool, Actor>("Actor", "IsSneaking", false, apActor))
    {
        Call<Actor>("Actor", "StartSneaking", apActor);
        m_crouching.insert(apActor->formID);
    }
    NiPoint3 to = it->second.At;
    const float cAway = Flat(apActor->position, to);
    if (cAway < 500.f)
        to.z = apActor->position.z; // the ground there isn't as high as the road
    const bool cIsSent = aFighter.RowX == to.x && aFighter.RowY == to.y && m_watchMarks.count(apActor->formID);
    if (!cIsSent || (cAway > 110.f && aNow >= aFighter.NextRow))
    {
        aFighter.NextRow = aNow + 8s;
        aFighter.NextIdle = aNow + 3s;
        if (!SendToPost(apActor, to))
            return false;
        aFighter.RowX = to.x;
        aFighter.RowY = to.y;
        return true;
    }
    if (cAway > 110.f || aNow < aFighter.NextIdle)
        return true;
    apActor->SetRotation(0.f, 0.f, std::fmod(it->second.Turn + 12.5663706f, 6.2831853f));
    const uint32_t cMix = Mixed(apActor->formID + static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(aNow.time_since_epoch()).count() / 20));
    static constexpr const char* s_stands[] = {"attention", "look", "horizon", "attention", "arms", "attention"};
    if (!cCrouches) // no stretching and looking around while hidden
        m_moves.push_back({apActor->formID, s_stands[cMix % std::size(s_stands)], aNow + 500ms});
    aFighter.NextIdle = aNow + std::chrono::seconds(30 + cMix / 64 % 40);
    return true;
}

void BattleService::WalkRoad(Actor* apActor, Fighter& aFighter, Column& aColumn, Clock::time_point aNow) noexcept
{
    const BattleRoad& road = *aColumn.pRoad;
    if (apActor->GetActorValue(ActorValueInfo::kAggression) > 0.f && aNow >= aFighter.CalmUntil)
        apActor->SetActorValue(ActorValueInfo::kAggression, 0.f); // they have a city to take, farmers and travellers can pass
    const bool cIsNew = aFighter.Way < 0.;
    const bool cWaits = road.GetLap() > 0.; // a round: they wait there
    if (cWaits && !cIsNew && GoOut(apActor, aFighter, aNow))
    {
        aFighter.MovedAt = aNow;
        aFighter.Goal = static_cast<size_t>(-1); // back to his place afterwards
        aFighter.NextIdle = aNow + 5s;
        return;
    }
    if (cWaits && cIsNew && aFighter.Watch < 0) // whoever appears at an outpost, or is taken over from another game there, belongs to it
    {
        const auto posts = BattleMuster::Outposts();
        float closest = 700.f;
        aFighter.Watch = -1;
        aFighter.Post.reset();
        aFighter.HasTakenPost = false;
        for (size_t i = 0; i < posts.size() * 4; ++i)
        {
            if (i % 4 >= posts[i / 4].Count || std::any_of(m_fighters.begin(), m_fighters.end(), [&](const auto& acOther) { return &acOther.second != &aFighter && acOther.second.Watch == static_cast<int32_t>(i); }))
                continue;
            if (const float cOff = Flat(apActor->position, ToPoint(posts[i / 4].Men[i % 4])); cOff < closest)
            {
                closest = cOff;
                aFighter.Watch = static_cast<int32_t>(i);
            }
        }
        // Or at one of the posts of a place: the server puts them right there, everybody else comes out of a door
        for (size_t place = 0; place < BattleRoad::kPlaces && aFighter.Watch < 0; ++place)
        {
            if (!BattleGround::Has(place) || Flat(apActor->position, ToPoint(BattleGround::Of(place).Middle)) > 20000.f)
                continue;
            const auto cGuards = BattleMuster::GuardsOf(place);
            float nearest = 500.f;
            for (size_t i = 0; i < cGuards.size(); ++i)
            {
                const int32_t cNumber = kGuards + static_cast<int32_t>(place * 16 + i);
                const float cOff = Flat(apActor->position, ToPoint(cGuards[i].At));
                if (cOff > nearest || std::any_of(m_fighters.begin(), m_fighters.end(), [&](const auto& acOther) { return &acOther.second != &aFighter && acOther.second.Watch == cNumber; }))
                    continue;
                nearest = cOff;
                aFighter.Watch = cNumber;
                aFighter.Post = cGuards[i];
            }
        }
    }
    if (cWaits && !cIsNew && aFighter.Watch < 0 && aNow >= m_nextPost && aNow >= aFighter.NextPost && !apActor->IsInCombat())
    {
        const auto it = m_roles.find(apActor->formID);
        const bool cLeads = it == m_roles.end() || it->second.Rank == 2;
        const bool cGoes = !cLeads && TakePost(apActor, aFighter, aColumn);
        if (!cLeads)
            m_nextPost = aNow + 5s; // one after the other
        if (!cGoes)
            aFighter.NextPost = aNow + 40s;
    }
    if (cWaits && aFighter.Watch >= 0)
    {
        aFighter.Way = std::max(aFighter.Way, 0.); // he isn't new any more
        KeepWatch(apActor, aFighter, aNow);
        return;
    }
    aFighter.Watch = -1;
    float off = 0.f;
    aFighter.Way = std::max(aFighter.Way, road.Find(apActor->position.x, apActor->position.y, cIsNew ? 0. : aFighter.Way, cIsNew ? road.GetLength() : aFighter.Way + 4000., &off));
    if (road.GetLap() > 0. && aFighter.Way > road.GetWayOut() + road.GetLap())
    {
        aFighter.Way -= road.GetLap(); // around once more
        aFighter.Goal = static_cast<size_t>(-1);
    }
    if ((aColumn.Halts || m_crouching.count(apActor->formID)) && StandInRow(apActor, aFighter, aNow))
        return;
    const bool cHasNoMarks = &aColumn - m_columns >= NotifyBattle::Army::kMore;
    if (aColumn.Halts && (!cIsNew || cHasNoMarks)) // to where they were sent last, and there they wait until the word comes to go on
    {
        aFighter.MovedAt = aNow;
        aFighter.Stuck = 0;
        return;
    }
    // Each of them has his own place on the round, and stays there
    const double cOwn = cWaits ? road.GetWayOut() + (Mixed(apActor->formID) % 997) / 997. * road.GetLap() : 0.;
    const size_t cStop = road.StopAfter(cWaits ? std::min(aFighter.Way + kStopAhead, cOwn) : aFighter.Way + kStopAhead);
    if (cWaits && !cIsNew && cStop == aFighter.Goal && cStop == road.StopAfter(cOwn) && Flat(apActor->position, ToPoint(road.GetStop(cStop))) < kThere)
    {
        aFighter.MovedAt = aNow; // standing there is what he's meant to do
        aFighter.Stuck = 0;
        return;
    }
    const bool cIsAtEnd = road.GetLength() - aFighter.Way < kThere;
    const bool cHasMoved = std::hypot(apActor->position.x - aFighter.LastX, apActor->position.y - aFighter.LastY) > kAStep;
    if (cHasMoved || cIsAtEnd)
    {
        aFighter.LastX = apActor->position.x;
        aFighter.LastY = apActor->position.y;
        aFighter.MovedAt = aNow;
        // Only one who has really got away from where they stood: a step there and back started the count again every time (test of 2/1:
        // one stood at the same spot, 1. time, 2. time, 1. time, and never got as far as a jump)
        if (off < kBesideTheRoad && (cIsAtEnd || std::hypot(apActor->position.x - aFighter.StuckX, apActor->position.y - aFighter.StuckY) > kGotAway))
            aFighter.Stuck = 0;
    }
    const bool cRides = RiderService::StaysUp(apActor);
    if (cRides && !cIsNew && aColumn.OnFoot >= 0. && aFighter.Way > aColumn.OnFoot + kLeads)
    {
        aFighter.MovedAt = aNow; // they're not stuck, they wait where they were sent last
        return;
    }
    if (!cWaits && !cIsNew && CatchUp(apActor, aFighter, aColumn, aNow))
        return;
    // On his way around what held him: nothing else is said to him until he's there
    if (aNow < aFighter.AroundUntil)
    {
        if (std::hypot(apActor->position.x - aFighter.AroundX, apActor->position.y - aFighter.AroundY) > 120.f)
            return;
        aFighter.AroundUntil = {};
        aFighter.Goal = static_cast<size_t>(-1);
        // Still far off the road: the road's own order doesn't get them back from there (test of 1/1 21:53), so on over the walkable
        // land, one stretch after the other, until they're beside it again
        if (aFighter.Stuck >= 3 && off > kThere && !cRides)
        {
            const auto cOn = road.At(aFighter.Way + 600.);
            NiPoint3 toward{};
            toward.x = cOn.X, toward.y = cOn.Y, toward.z = cOn.Z;
            aFighter.Rounds = 0; // the way over the land, not off to one side
            if (GoRound(apActor, aFighter, toward, aNow))
                return;
        }
    }
    const bool cStands = !cIsNew && aNow - aFighter.MovedAt > kStands;
    if (!cIsNew && !cStands && cStop == aFighter.Goal)
        return;
    if (cStands)
    {
        if (std::hypot(apActor->position.x - aFighter.StuckX, apActor->position.y - aFighter.StuckY) > kGotOn)
            aFighter.Stuck = 0;
        aFighter.StuckX = apActor->position.x, aFighter.StuckY = apActor->position.y;
        ++aFighter.Stuck;
        spdlog::info("Battle: {:X} stands at {:.0f} {:.0f} {:.0f} on the way, {}. time", apActor->formID, apActor->position.x, apActor->position.y, apActor->position.z, aFighter.Stuck);
        if (aFighter.Stuck == 2 && !cRides) // the others get off their horse next
        {
            BSFixedString name("IdleForceDefaultState");
            apActor->SendAnimationEvent(&name);
        }
        const auto cAhead = road.At(aFighter.Way + 400.);
        NiPoint3 spot{};
        spot.x = cAhead.X;
        spot.y = cAhead.Y;
        spot.z = cAhead.Z + 10.f;
        const float cFarEnough = aFighter.Stuck >= kMuchTooLong ? kHardlySeen : kUnseen;
        if (aFighter.Stuck >= 3 && ToNearestPlayer(apActor->position) > cFarEnough && ToNearestPlayer(spot) > cFarEnough)
        {
            if (TESObjectCELL* pCell = CellAt(PlayerCharacter::Get()->GetWorldSpace(), spot); pCell && pCell->IsAttached())
            {
                apActor->MoveTo(pCell, spot);
                spdlog::info("Battle: {:X} is set down on the road at {:.0f} {:.0f}, nobody is near", apActor->formID, spot.x, spot.y);
            }
        }
        // Somebody is looking, so nobody is set down anywhere: he walks out of it (failed test of 1/1: the same man at the same spot
        // thirty times). See GoRound
        else if (aFighter.Stuck >= 3 && !cRides)
        {
            const auto cOn = road.At(aFighter.Way + 600.);
            NiPoint3 toward{};
            toward.x = cOn.X, toward.y = cOn.Y, toward.z = cOn.Z;
            if (GoRound(apActor, aFighter, toward, aNow))
                return;
        }
    }
    aFighter.MovedAt = aNow;
    aFighter.LastX = apActor->position.x;
    aFighter.LastY = apActor->position.y;
    if (cHasNoMarks) // each of them walks to his own then, beside the others
    {
        const auto cAt = road.GetStop(cStop);
        NiPoint3 to = ToPoint(cAt);
        const uint32_t cOwnWay = Mixed(apActor->formID);
        to.x += static_cast<float>(cOwnWay % 180) - 90.f;
        to.y += static_cast<float>(cOwnWay / 180 % 180) - 90.f;
        if (SendToPost(apActor, to))
            aFighter.Goal = cStop;
        return;
    }
    if (!PlaceStop(aColumn, cStop))
        return; // not loaded yet, the last one is still ahead of them or the game asks again in a moment
    aFighter.Goal = cStop;
    if (const auto* pGoals = Find<TESFaction>(kGoals))
        apActor->SetFactionRank(pGoals, static_cast<int8_t>(kFirstWalkRank + (&aColumn - m_columns) * aColumn.Stops.size() + cStop % aColumn.Stops.size()));
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

// Shoves a body the way a hard blow does, which walls stop
static void ShoveBody(Actor* apActor, float aX, float aY) noexcept
{
    using TShove = void(bhkCharacterController*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TShove, s_shove, 78282);
    constexpr float kLasts = 0.3f; // seconds
    bhkCharacterController* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    if (!pController)
        return;
    NiPoint3 way{}; // it starts at this speed and dies away evenly
    way.x = 2.f * aX / kLasts;
    way.y = 2.f * aY / kLasts;
    s_shove.Get()(pController, &way, kLasts);
}

// Somebody whose legs go and who gets nowhere is against something the game's way-finding doesn't know of (our own walls and buildings).
// So: a way round, another one each time at the same spot. First the way over the walkable land, then off to one side and the other of
// where they're going, then straight back, wider each round. From the second try a shove that way as well (failed tests of 1/1: one stood
// at the same spot for two minutes). Whoever a try didn't move at all stands where the game has no way from, a rock for one (test of
// 1/1 21:53: ten of them, eleven tries): they jump off it, towards where they're going first, then back, then to the sides
bool BattleService::GoRound(Actor* apActor, Fighter& aFighter, const NiPoint3& acToward, Clock::time_point aNow) noexcept
{
    const NiPoint3 cAt = apActor->position;
    const float cSince = std::hypot(cAt.x - aFighter.RoundX, cAt.y - aFighter.RoundY); // moved since the last try
    if (cSince > 400.f)
        aFighter.Rounds = 0;
    aFighter.Held = aFighter.Rounds && cSince < 150.f ? aFighter.Held + 1 : 0;
    aFighter.RoundX = cAt.x, aFighter.RoundY = cAt.y;
    const uint32_t cTry = aFighter.Rounds++;
    Call<Actor>("Actor", "ClearKeepOffsetFromActor", apActor);
    Call<TESObjectREFR>("ObjectReference", "MoveToNearestNavmeshLocation", apActor);

    static constexpr float kOff[] = {1.75f, -1.75f, 2.5f, -2.5f, 3.14159f}; // off the straight line to where they're going
    const float cAhead = std::atan2(acToward.x - cAt.x, acToward.y - cAt.y);
    const float cMirror = Mixed(apActor->formID) % 2 ? 1.f : -1.f; // not all of them to the same side
    const float cTurn = cAhead + cMirror * kOff[cTry % std::size(kOff)];
    const float cFar = 350.f + 250.f * static_cast<float>(cTry / std::size(kOff) % 3);
    NiPoint3 to{};
    to.x = cAt.x + std::sin(cTurn) * cFar;
    to.y = cAt.y + std::cos(cTurn) * cFar;
    to.z = cAt.z;
    if (const TESWorldSpace* pWorld = apActor->GetWorldSpace(); !cTry && pWorld && pWorld->formID == 0x3C)
    {
        for (const auto& point : WorldWays::Shared().Way({cAt.x, cAt.y, cAt.z}, {acToward.x, acToward.y, acToward.z}))
        {
            if (std::hypot(point.X - cAt.x, point.Y - cAt.y) > 300.f)
            {
                to.x = point.X, to.y = point.Y, to.z = point.Z;
                break;
            }
        }
    }
    // Only out on the land, and not where they're going lies far below: that could be the edge of a cliff
    const TESWorldSpace* pLand = apActor->GetWorldSpace();
    const bool cHops = aFighter.Held && pLand && pLand->formID == 0x3C && acToward.z > cAt.z - 800.f;
    // Jumps are counted for as long as they're near the place of the first one: a jump that got them a little way and no further started
    // again with the same direction every time (test of 2/1: still on the ledge after four jumps)
    if (std::hypot(cAt.x - aFighter.HopX, cAt.y - aFighter.HopY) > kGotOn)
        aFighter.Hops = 0;
    float reach = 0.f, high = 0.f;
    if (cHops)
    {
        static constexpr float kAway[] = {0.f, 3.14159f, 1.5708f, -1.5708f}; // back the way they came second
        if (!aFighter.Hops)
            aFighter.HopX = cAt.x, aFighter.HopY = cAt.y;
        const uint32_t cHop = aFighter.Hops++;
        // The second time around: between those directions, farther, and over what a man can't jump
        const bool cIsHigh = cHop / std::size(kAway) % 2 != 0;
        const float cAim = cAhead + cMirror * (kAway[cHop % std::size(kAway)] + (cIsHigh ? 0.7854f : 0.f));
        reach = cIsHigh ? 450.f : 300.f;
        high = cIsHigh ? kHighHop : 0.f;
        to.x = cAt.x + std::sin(cAim) * reach;
        to.y = cAt.y + std::cos(cAim) * reach;
        to.z = cAt.z;
    }
    if (!SendToPost(apActor, to)) // and on they walk that way once they're down
        return false;
    if (cHops)
        m_world.ctx().at<NpcMovesService>().HopOff(apActor, to, reach, high);
    else if (cTry)
    {
        const float cLong = std::max(1.f, std::hypot(to.x - cAt.x, to.y - cAt.y));
        ShoveBody(apActor, (to.x - cAt.x) / cLong * 120.f, (to.y - cAt.y) / cLong * 120.f);
    }
    aFighter.AroundX = to.x, aFighter.AroundY = to.y;
    aFighter.AroundUntil = aNow + (cHops ? 4s : 8s);
    aFighter.MovedAt = aNow;
    spdlog::info("Battle: {:X} {} {:.0f} {:.0f}, try {}", apActor->formID, cHops ? "jumps off towards" : "goes round by", to.x, to.y, cTry + 1);
    return true;
}

void BattleService::March(Actor* apActor, Fighter& aFighter, Role aRole, Clock::time_point aNow) noexcept
{
    // Held where they are for not getting at anyone: that isn't being stuck, and nothing else is to move them
    if (m_world.ctx().at<NpcTalkService>().IsStandingStill(apActor->formID))
    {
        aFighter.MovedAt = aNow;
        return;
    }
    if (Column* pColumn = ColumnOf(apActor))
        WalkRoad(apActor, aFighter, *pColumn, aNow);
    if (!m_isOn)
        return;
    const auto& goals = BattleGround::Of(m_battle.City).Goals;
    const bool cHolds = (aRole == Role::kDefender) != m_battle.AreWeAttacking; // whose city it is
    // On the way round what held them: nothing else is said to them until they're there
    if (aNow < aFighter.AroundUntil)
    {
        if (std::hypot(apActor->position.x - aFighter.AroundX, apActor->position.y - aFighter.AroundY) > 120.f)
            return;
        aFighter.AroundUntil = {};
        SendTo(apActor, aFighter, aFighter.Goal, aNow);
        return;
    }
    const std::optional<size_t> cFlagGoal = FlagGoalFor(cHolds, apActor->formID);
    if (aFighter.MovedAt == Clock::time_point{}) // new here, or taken over from another player's game
    {
        if (apActor->GetActorValue(ActorValueInfo::kAggression) <= 0.f) // while the other game kept them calm
            Soothe(apActor, 1.f);
        const auto cAway = [&](size_t aGoal) { return Flat(ToPoint(goals[aGoal]), apActor->position); };
        size_t goal = 0;
        if (cHolds) // stays where it was put, near the closest one
        {
            for (size_t i = 1; i < goals.size(); ++i)
                goal = cAway(i) < cAway(goal) ? i : goal;
        }
        else
            goal = Reachable(goals, FirstGoal(goals, apActor->position), goals.size(), aFighter.IsStorm);
        SendTo(apActor, aFighter, cFlagGoal && CanReach(goals, *cFlagGoal) ? *cFlagGoal : goal, aNow);
        return;
    }
    if (!cHolds && StormGate(apActor, aFighter, aNow))
        return;
    if (cHolds && aFighter.IsInside && HoldGate(apActor, aFighter, aNow))
        return;
    if (cFlagGoal && *cFlagGoal != aFighter.Goal && CanReach(goals, *cFlagGoal)) // another flag is what counts now
    {
        SendTo(apActor, aFighter, *cFlagGoal, aNow);
        return;
    }
    if (!cHolds && !CanReach(goals, aFighter.Goal)) // the player has left that part of the city
    {
        if (const size_t cOther = Reachable(goals, aFighter.Goal, aFighter.Goal, aFighter.IsStorm); cOther != aFighter.Goal)
        {
            SendTo(apActor, aFighter, cOther, aNow);
            return;
        }
    }
    const NiPoint3 cGoal = ToPoint(goals[aFighter.Goal]);
    // The marks of the last spots are for these legs, riders take theirs from the front
    constexpr size_t kLegSpots = 31;
    const auto& yard = BattleGround::Of(m_battle.City).Yard;
    const auto cWalkTo = [&](int aLeg) {
        if (aLeg < 0 || !LeadTo(apActor, kLegSpots - static_cast<size_t>(aLeg), ToPoint(yard[static_cast<size_t>(aLeg)])))
            return false;
        aFighter.Leg = static_cast<int8_t>(aLeg);
        aFighter.MovedAt = aNow;
        return true;
    };
    if (aFighter.Leg >= 0 && static_cast<size_t>(aFighter.Leg) < yard.size() && Flat(ToPoint(yard[static_cast<size_t>(aFighter.Leg)]), apActor->position) < kThere)
    {
        if (!cWalkTo(NextLeg(apActor->position, cGoal)))
            SendTo(apActor, aFighter, aFighter.Goal, aNow);
        return;
    }
    if (Flat(cGoal, apActor->position) < kThere)
    {
        aFighter.MovedAt = aNow;
        aFighter.Stuck = 0;
        if (cHolds)
            return;
        if (aFighter.ArrivedAt == Clock::time_point{})
            aFighter.ArrivedAt = aNow;
        else if (cFlagGoal)
            return; // they stay at the flag
        // Only up there they stay for a moment. Whoever is close by was looked for already
        else if (aNow - aFighter.ArrivedAt > kLooksAround || aFighter.Goal + 1 < goals.size())
        {
            const size_t cNext = Reachable(goals, NextGoal(aFighter.Goal, apActor->formID, goals.size(), aFighter.IsStorm), aFighter.Goal, aFighter.IsStorm);
            if (cNext != aFighter.Goal)
                SendTo(apActor, aFighter, cNext, aNow);
        }
        return;
    }
    if (std::hypot(apActor->position.x - aFighter.LastX, apActor->position.y - aFighter.LastY) > kAStep)
    {
        aFighter.LastX = apActor->position.x;
        aFighter.LastY = apActor->position.y;
        aFighter.MovedAt = aNow;
        return;
    }
    if (aNow - aFighter.MovedAt < kStands)
        return;
    if (std::hypot(apActor->position.x - aFighter.StuckX, apActor->position.y - aFighter.StuckY) > kGotOn)
        aFighter.Stuck = 0;
    aFighter.StuckX = apActor->position.x, aFighter.StuckY = apActor->position.y;
    ++aFighter.Stuck;
    spdlog::info("Battle: {:X} stands at {:.0f} {:.0f} {:.0f}, wants to go to {}, {}. time", apActor->formID, apActor->position.x, apActor->position.y, apActor->position.z, aFighter.Goal, aFighter.Stuck);
    // Where they were walking to, for a way round it
    const NiPoint3 cToward = aFighter.Leg >= 0 && static_cast<size_t>(aFighter.Leg) < yard.size() ? ToPoint(yard[static_cast<size_t>(aFighter.Leg)]) : cGoal;
    // Far off the game may find no way at all: by the road then, leg by leg
    if (aFighter.Leg < 0 && aFighter.Stuck % 3 == 1 && Flat(cGoal, apActor->position) > 2500.f && cWalkTo(NextLeg(apActor->position, cGoal)))
    {
        spdlog::info("Battle: {:X} goes there by the road, from point {}", apActor->formID, aFighter.Leg);
        return;
    }
    aFighter.Leg = -1;
    // Another way first. Whoever still can't get out goes on from the gate or the walls, where nobody is there to see it
    const bool cIsTooDeep = std::abs(apActor->position.z - PlayerCharacter::Get()->position.z) > kTooDeep; // it never gets better by itself
    const bool cIsAtRim = PiecesAway(apActor->position) >= 2; // under the streets, most of the time
    const float cUnseen = aFighter.Stuck >= kMuchTooLong ? kHardlySeen : kUnseen; // one stood in a corner for five minutes
    if (aFighter.Stuck >= (cIsTooDeep ? 1u : cIsAtRim ? 2u : 4u) && ToNearestPlayer(apActor->position) > cUnseen)
    {
        std::vector<NiPoint3> spots;
        for (size_t i = 0; i < std::min<size_t>(4, goals.size()); ++i) // the way in. The walls are for a city that has some, in the others nobody gets off them
        {
            if (i == 0 || CanReach(goals, i))
                spots.push_back(ToPoint(goals[i]));
        }
        for (const auto& point : BattleGround::Of(m_battle.City).Walls)
        {
            if (m_world.GetModSystem().GetGameId(m_battle.CityWorld) != kOpenWorld)
                spots.push_back(ToPoint(point));
        }
        const NiPoint3& cPlayer = PlayerCharacter::Get()->position;
        const auto cPlayerCell = GridCellCoords::CalculateGridCellCoords(cPlayer.x, cPlayer.y);
        std::erase_if(spots, [&](const NiPoint3& acAt) {
            const auto cCell = GridCellCoords::CalculateGridCellCoords(acAt.x, acAt.y);
            return ToNearestPlayer(acAt) < cUnseen || std::abs(acAt.z - cPlayer.z) > kTooDeep || std::abs(cCell.X - cPlayerCell.X) > 2 || std::abs(cCell.Y - cPlayerCell.Y) > 2;
        });
        auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_battle.CityWorld)));
        NiPoint3 cSpot = spots.empty() ? NiPoint3{} : spots[Mixed(apActor->formID) % spots.size()];
        const uint32_t cBeside = Mixed(apActor->formID * 31u + aFighter.Stuck); // NoWay: nobody is set down where the one before him stands
        cSpot.x += static_cast<float>(cBeside % 181u) - 90.f;
        cSpot.y += static_cast<float>(cBeside / 181u % 181u) - 90.f;
        if (TESObjectCELL* pCell = spots.empty() ? nullptr : CellAt(pWorld, cSpot))
        {
            spdlog::info("Battle: {:X} goes on from {:.0f} {:.0f}", apActor->formID, cSpot.x, cSpot.y);
            apActor->MoveTo(pCell, cSpot);
            aFighter.Stuck = 0;
            SendTo(apActor, aFighter, cHolds ? aFighter.Goal : Reachable(goals, FirstGoal(goals, cSpot), goals.size(), aFighter.IsStorm), aNow);
            return;
        }
    }
    // With somebody looking nobody is set down anywhere else: they walk out of it (failed test of 1/1: this was only done on the road)
    // Only those on the way in, outside a fight: guards at their post who can't get somewhere aren't walked and shoved about
    if (aFighter.Stuck >= 2 && !cHolds && !apActor->IsInCombat() && !RiderService::StaysUp(apActor) && GoRound(apActor, aFighter, cToward, aNow))
        return;
    SendTo(apActor, aFighter, !cHolds && aFighter.Stuck >= 2 ? Reachable(goals, NextGoal(aFighter.Goal, apActor->formID + aFighter.Stuck, goals.size(), aFighter.IsStorm && aFighter.Stuck < 4), aFighter.Goal, aFighter.IsStorm && aFighter.Stuck < 4) : aFighter.Goal, aNow);
}

// ---- The people ------------------------------------------------------------------------------------------------------------

void BattleService::UpdatePeople(Clock::time_point aNow) noexcept
{
    const BattleGround& ground = BattleGround::Of(m_battle.City);
    TESQuest* pQuest = Find<TESQuest>(kQuest);
    if (!s_isHunt || !pQuest || !m_isMarked)
        return;
    const uint32_t cCityWorld = m_world.GetModSystem().GetGameId(m_battle.CityWorld), cInside = IdOf(ground.Inside);
    for (size_t i = 0; i < ground.People.size() && i < m_battle.People.size() && i < m_people.size() && i < pQuest->aliases.length; ++i)
    {
        const uint8_t cFate = m_battle.People[i];
        if (cFate != kRunning && cFate != kSaved)
            continue;
        const auto& person = ground.People[i];
        const uint32_t cPerson = IdOf(person);
        Dweller& dweller = m_people[i];
        Actor* pActor = Cast<Actor>(TESForm::GetById(cPerson));
        if (!pActor || pActor->IsDead() || pActor->IsDisabled())
            continue;
        const TESObjectCELL* pCell = pActor->parentCell;
        const bool cIsIndoors = !pActor->GetWorldSpace(), cIsInside = pCell && pCell->formID == cInside && cInside, cIsHere = pActor->GetNiNode() != nullptr;

        if (cFate == kSaved)
        {
            // The last steps through the door, and they stay in there until it's over: in every game, or the one that
            // doesn't run them has its own idea of where they are and sends them out again, fifteen times over (27/12)
            if (!std::exchange(dweller.HasRole, true))
                Call("ReferenceAlias", "ForceRefTo", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[i]), static_cast<TESObjectREFR*>(pActor));
            const bool cIsMine = cIsHere ? IsOwn(cPerson) : !IsRunElsewhere(cPerson);
            if (!cIsInside && cIsMine && aNow >= dweller.NextIn && dweller.TakenIn < 10)
            {
                if (auto* pInside = Cast<TESObjectCELL>(TESForm::GetById(cInside)))
                {
                    NiPoint3 at = ToPoint(ground.Inside.At);
                    at.x += static_cast<float>(static_cast<int>(i % 6) * 70 - 175);
                    at.y += static_cast<float>(static_cast<int>(i / 6) * 70);
                    pActor->MoveTo(pInside, at);
                    dweller.NextIn = aNow + 5s * (1 << std::min(dweller.TakenIn, 5u)); // Vignar was sent in every 5 seconds (13:45, 28/12)
                    spdlog::info("Battle: {:X} is safe, {}. time, here {}", cPerson, ++dweller.TakenIn, cIsHere);
                }
            }
            continue;
        }

        // At home, and nobody is there to see them go out of the door. Or still up there since another raid
        const bool cIsLeftOver = cIsInside && !dweller.HasRole && !dweller.TakenIn && !dweller.TakenOut;
        if (m_battle.IsHost && cIsIndoors && (!cIsInside || cIsLeftOver) && !cIsHere && dweller.TakenOut < 4 && aNow >= dweller.NextOut)
        {
            auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(cCityWorld));
            const NiPoint3 cDoor = ToPoint(person.Door);
            if (TESObjectCELL* pStreet = CellAt(pWorld, cDoor))
            {
                ++dweller.TakenOut;
                dweller.NextOut = aNow + 8s;
                dweller.HasRole = false;
                s_ledOut[cPerson] = aNow;
                pActor->MoveTo(pStreet, cDoor);
                spdlog::info("Battle: {:X} comes out at {:.0f} {:.0f} {:.0f}, {}. time", cPerson, cDoor.x, cDoor.y, cDoor.z, dweller.TakenOut);
            }
            continue;
        }

        if (!cIsHere || !IsOwn(cPerson))
        {
            dweller.HasRole = dweller.HasRole && cIsHere; // whoever comes back here gets the way again
            continue;
        }
        if (!dweller.HasRole)
        {
            dweller.HasRole = true;
            Call("ReferenceAlias", "ForceRefTo", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[i]), static_cast<TESObjectREFR*>(pActor));
            Call<Actor>("Actor", "EvaluatePackage", pActor);
            spdlog::info("Battle: {:X} runs for it", cPerson);
        }
        // Taken over in the middle of something, such as standing behind a market stall, they never got going and were killed there
        if (dweller.MovedAt == Clock::time_point{} || std::hypot(pActor->position.x - dweller.LastX, pActor->position.y - dweller.LastY) > kAStep)
        {
            dweller.LastX = pActor->position.x;
            dweller.LastY = pActor->position.y;
            dweller.MovedAt = aNow;
        }
        else if (aNow - dweller.MovedAt > kNeverGotGoing && dweller.Stood < 6)
        {
            dweller.MovedAt = aNow;
            const bool cIsFirst = ++dweller.Stood % 2 == 1;
            spdlog::info("Battle: {:X} should run and stands at {:.0f} {:.0f} {:.0f}, {}. time, in a fight {}", cPerson, pActor->position.x, pActor->position.y, pActor->position.z, dweller.Stood, pActor->IsInCombat());
            pActor->StopCombat();
            if (cIsFirst)
            {
                BSFixedString name("IdleForceDefaultState");
                pActor->SendAnimationEvent(&name);
            }
            else
                pActor->MoveTo(pActor->parentCell, pActor->position); // the game sets them on their feet anew
            Call<Actor>("Actor", "EvaluatePackage", pActor);
        }
    }
}

// Nobody walks home in Skyrim while no player is there to see it. One of them comes out of their own door every time, in every
// game for itself, unless another one has them already
void BattleService::SendHome(Clock::time_point aNow) noexcept
{
    const BattleGround& ground = BattleGround::Of(m_battle.City);
    if (!m_endedAt || aNow - *m_endedAt < kComeOut || std::all_of(m_battle.People.begin(), m_battle.People.end(), [](uint8_t aFate) { return aFate == kAway; }))
        return;
    auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_battle.CityWorld)));
    for (size_t i = 0; pWorld && i < ground.People.size() && i < m_people.size(); ++i)
    {
        const auto& person = ground.People[i];
        const uint32_t cPerson = IdOf(person);
        Actor* pActor = Cast<Actor>(TESForm::GetById(cPerson));
        if (i >= m_battle.People.size() || m_battle.People[i] == kDead || m_battle.People[i] == kAway || m_battle.People[i] == kTaken)
            continue;
        if (m_people[i].IsHome || !pActor || pActor->IsDead() || pActor->IsDisabled())
            continue;
        if (!pActor->parentCell || pActor->parentCell->formID != IdOf(ground.Inside) || pActor->GetNiNode() || IsRunElsewhere(cPerson))
            continue;
        const NiPoint3 cDoor = ToPoint(person.Door);
        if (TESObjectCELL* pStreet = CellAt(pWorld, cDoor))
        {
            m_people[i].IsHome = true;
            pActor->MoveTo(pStreet, cDoor);
            spdlog::info("Battle: {:X} goes home", cPerson);
            return;
        }
    }
}

// ---- Those of them who fight ------------------------------------------------------------------------------------------------

// They stand with the guards from now on, in every game, and the one that runs them gives them the heart for it
void BattleService::UpdateVolunteers() noexcept
{
    auto* pDefenders = Find<TESFaction>(kDefenders);
    if (!pDefenders || m_battle.AreWeAttacking)
        return;
    for (const auto& volunteer : m_battle.Volunteers)
    {
        const uint32_t cId = m_world.GetModSystem().GetGameId(volunteer.Who);
        Actor* pActor = cId ? Cast<Actor>(TESForm::GetById(cId)) : nullptr;
        if (!pActor || pActor->IsDead() || pActor->IsDisabled() || !pActor->GetNiNode())
            continue;
        const auto [it, isNew] = m_volunteers.try_emplace(cId);
        if (isNew)
        {
            it->second = {pActor->GetActorValue(ActorValueInfo::kAggression), pActor->GetActorValue(ActorValueInfo::kConfidence), pActor->GetActorValue(ActorValueInfo::kAssistance), false};
            pActor->SetFactionRank(pDefenders, 0);
        }
        m_roles[cId] = {Role::kDefender, false};
        s_soldiers.insert(cId);
        if (it->second.IsReady || !IsOwn(cId))
            continue;
        it->second.IsReady = true;
        pActor->SetActorValue(ActorValueInfo::kAggression, 1.f);
        pActor->SetActorValue(ActorValueInfo::kConfidence, 4.f);
        pActor->SetActorValue(ActorValueInfo::kAssistance, 1.f);
        // What they were given counts, then what they have, and nobody has to go there with bare hands
        TESForm* pWeapon = volunteer.Weapon ? TESForm::GetById(m_world.GetModSystem().GetGameId(volunteer.Weapon)) : nullptr;
        if (!pWeapon && !pActor->GetEquippedWeapon(0) && Ask<int32_t, TESObjectREFR, TESForm*>("ObjectReference", "GetItemCount", 0, pActor, TESForm::GetById(kSpareSword)) == 0)
            pWeapon = TESForm::GetById(kSpareSword);
        if (pWeapon && Ask<int32_t, TESObjectREFR, TESForm*>("ObjectReference", "GetItemCount", 0, pActor, pWeapon) == 0)
            Call<TESObjectREFR, TESForm*, int32_t, bool>("ObjectReference", "AddItem", pActor, pWeapon, 1, true);
        if (pWeapon)
            Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", pActor, pWeapon, false, true);
        spdlog::info("Battle: {:X} fights for the city", cId);
    }
}

// They gave up. Every game takes them out of the war on its own, the one that runs them also has them drop everything and kneel until
// it's decided. Somebody who comes into this game later still looks like the soldier they were, so it's checked all the time
void BattleService::UpdateCaptives(Clock::time_point aNow) noexcept
{
    auto* pPrisoners = Find<TESFaction>(kPrisoners);
    if (!pPrisoners || (m_battle.Captives.empty() && m_captives.empty()))
        return;
    std::map<uint32_t, Kneeler> now;
    for (const auto& captive : m_battle.Captives)
    {
        Actor* pActor = Utils::GetByServerId<Actor>(captive.Id);
        if (!pActor || pActor->IsDead() || !pActor->GetNiNode())
            continue;
        const uint32_t cId = pActor->formID;
        // The game takes them out of all factions a little later than it puts them into this one, so it's done once and looked at again
        const bool cIsNew = !m_captives.contains(cId);
        const bool cIsIn = Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, pActor, pPrisoners);
        if (cIsNew && !cIsIn)
            Call<Actor>("Actor", "RemoveFromAllFactions", pActor);
        if (!cIsIn)
            pActor->SetFactionRank(pPrisoners, 0);
        if (cIsNew && !cIsIn)
        {
            m_roles.erase(cId);
            m_fighters.erase(cId);
            s_soldiers.erase(cId);
            Soothe(pActor, 0.f);
            Call<Actor>("Actor", "StopCombatAlarm", pActor);
            Call<Actor>("Actor", "StopCombat", pActor);
            spdlog::info("Battle: {:X} gave up", cId);
        }
        const auto it = m_captives.find(cId);
        const bool cDidKneel = it != m_captives.end() && it->second.Kneels, cIsOwn = IsOwn(cId);
        Kneeler& kneeler = now[cId];
        if (it != m_captives.end())
            kneeler = it->second;
        kneeler.Kneels = captive.Kneels;
        if (cIsOwn && !std::exchange(kneeler.IsDisarmed, true))
        {
            // The shield and everything they fight with. What they wear stays
            for (const int32_t cHand : {1, 0})
            {
                if (TESForm* pHeld = pActor->GetEquippedWeapon(cHand))
                    Call<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>("ObjectReference", "RemoveItem", pActor, pHeld, 99, true, nullptr);
            }
            pActor->SetActorValue(ActorValueInfo::kConfidence, 0.f);
        }
        const auto cPlays = [&](const char* acpName) {
            BSFixedString name(acpName);
            pActor->SendAnimationEvent(&name);
        };
        if (captive.Kneels && !cDidKneel)
        {
            kneeler.Since = aNow;
            pActor->SetWeaponDrawnEx(false);
            if (cIsOwn)
                Call<Actor, bool>("Actor", "SetRestrained", pActor, true);
            cPlays("IdleSurrender");
        }
        else if (captive.Kneels && aNow - kneeler.Since > kHandsUp && !std::exchange(kneeler.IsDown, true))
            cPlays("IdleBoundKneesStart");
        else if (!captive.Kneels && cDidKneel)
        {
            kneeler.IsDown = false;
            cPlays("IdleForceDefaultState");
            if (cIsOwn)
            {
                Call<Actor, bool>("Actor", "SetRestrained", pActor, false);
                Call<Actor>("Actor", "EvaluatePackage", pActor);
            }
        }
    }
    m_captives = std::move(now);
}

void BattleService::UpdateLed(Clock::time_point aNow) noexcept
{
    auto* pPrisoners = Find<TESFaction>(kPrisoners);
    std::set<uint32_t> tied;
    for (size_t i = NotifyBattle::Army::kPatrol; pPrisoners && !m_isOn && i < std::size(m_columns); ++i)
    {
        Column& column = m_columns[i];
        if (!column.pRoad)
            continue;
        std::vector<Actor*> led;
        bool isFight = false;
        for (const uint32_t cNumber : column.Members)
        {
            Actor* pActor = Utils::GetByServerId<Actor>(cNumber);
            if (!pActor || pActor->IsDead() || !pActor->GetNiNode())
                continue;
            if (Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, pActor, pPrisoners))
                led.push_back(pActor);
            else
                isFight = isFight || pActor->IsInCombat();
        }
        for (Actor* pActor : led)
        {
            tied.insert(pActor->formID);
            if (!m_tied.count(pActor->formID))
            {
                BSFixedString name("OffsetBoundStandingStart");
                pActor->SendAnimationEvent(&name);
            }
            // While their guards fight they go as far as they were sent last and wait there
            if (!m_onPatrol.count(pActor->formID) || isFight)
                continue;
            Fighter& fighter = m_fighters[pActor->formID];
            WalkRoad(pActor, fighter, column, aNow);
        }
    }
    // Free, or there
    for (const uint32_t cId : m_tied)
    {
        Actor* pActor = tied.count(cId) ? nullptr : Cast<Actor>(TESForm::GetById(cId));
        if (!pActor || pActor->IsDead() || !pActor->GetNiNode())
            continue;
        BSFixedString name("OffsetStop");
        pActor->SendAnimationEvent(&name);
        m_fighters.erase(cId);
        if (!IsOwn(cId))
            continue;
        if (const auto* pGoals = Find<TESFaction>(kGoals))
            pActor->SetFactionRank(pGoals, 0);
        Call<Actor>("Actor", "EvaluatePackage", pActor);
    }
    m_tied = std::move(tied);
}

void BattleService::Dismiss() noexcept
{
    auto* pDefenders = Find<TESFaction>(kDefenders);
    for (const auto& [formId, before] : std::exchange(m_volunteers, {}))
    {
        m_roles.erase(formId);
        s_soldiers.erase(formId);
        m_fighters.erase(formId);
        Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
        if (!pActor || !pDefenders)
            continue;
        Call<Actor, TESFaction*>("Actor", "RemoveFromFaction", pActor, pDefenders);
        if (!before.IsReady)
            continue;
        pActor->SetActorValue(ActorValueInfo::kAggression, before.Temper);
        pActor->SetActorValue(ActorValueInfo::kConfidence, before.Courage);
        pActor->SetActorValue(ActorValueInfo::kAssistance, before.Helps);
        if (pActor->GetNiNode() && !pActor->IsDead())
            Call<Actor>("Actor", "EvaluatePackage", pActor);
    }
}

// ---- Bodies, and whoever is left when it's over ----------------------------------------------------------------------------

void BattleService::ClearField(Clock::time_point aNow) noexcept
{
    struct Body
    {
        bool IsNear;
        Clock::time_point DiedAt;
        uint32_t FormId;
    };
    std::vector<Body> bodies;
    for (const auto& [formId, fighter] : m_fighters)
    {
        const Actor* pActor = fighter.DiedAt ? Cast<Actor>(TESForm::GetById(formId)) : nullptr;
        if (fighter.DiedAt)
            bodies.push_back({pActor && ToNearestPlayer(pActor->position) < kNearBody, *fighter.DiedAt, formId});
    }
    std::sort(bodies.begin(), bodies.end(), [](const Body& acA, const Body& acB) { return std::tie(acA.IsNear, acA.DiedAt) < std::tie(acB.IsNear, acB.DiedAt); });
    m_bodies = std::max(m_bodies, bodies.size());
    const auto cStays = m_bodies > kMostBodies * 2 ? kPileStays : kBodyStays;
    const bool cIsOver = !m_isOn && !AreMarching() && m_endedAt;
    std::vector<uint32_t> gone;
    for (size_t i = 0; i < bodies.size() && gone.size() < 6; ++i)
    {
        const bool cAreTooMany = m_bodies - gone.size() > kMostBodies;
        if (aNow - bodies[i].DiedAt > cStays && (cAreTooMany || (cIsOver && aNow - *m_endedAt > kFieldStays)))
            gone.push_back(bodies[i].FormId);
    }
    m_bodies -= gone.size();
    if (cIsOver)
    {
        // Soldiers who are still standing leave when nobody looks, or after a while
        for (const auto& [formId, fighter] : m_fighters)
        {
            const Actor* pActor = Cast<Actor>(TESForm::GetById(formId));
            // A player's men stay, this clears away what's left of a battle (they went every 2 s in a house)
            const GameId cTag = m_world.ctx().at<WorldActorsService>().GetSpawnTag(formId);
            if (m_party.count(formId) || (cTag.ModId == NotifySpawnEnemies::kBattleTag && cTag.BaseId > 0x200 && cTag.BaseId < 0x400))
                continue;
            if (gone.size() < 6 && !fighter.DiedAt && pActor && (aNow - *m_endedAt > kFieldStays || ToNearestPlayer(pActor->position) > kUnseen))
                gone.push_back(formId);
        }
    }
    for (const uint32_t cFormId : gone)
    {
        m_fighters.erase(cFormId);
        CharacterService::DeleteTempActor(cFormId);
    }
}

std::string BattleService::Report() noexcept
{
    static const char* const s_roles[] = {"nobody", "raider", "defender", "person", "player"};
    std::string text = fmt::format("state {} attack {} host {} marked {}, hold {} from {}, attackers {}/{}, defenders {}/{}\npeople", m_battle.State, m_battle.AreWeAttacking, m_battle.IsHost, m_isMarked, m_battle.Hold, m_battle.From, m_battle.AttackersLeft, m_battle.Attackers, m_battle.DefendersLeft, m_battle.Defenders);
    for (const uint8_t cFate : m_battle.People)
        text += fmt::format(" {}", cFate);
    std::map<uint32_t, uint32_t> numbers;
    for (const auto entity : m_world.view<FormIdComponent>())
        numbers[m_world.get<FormIdComponent>(entity).Id] = Utils::GetServerId(entity).value_or(0xFFFFFFFF);
    uint32_t standing[5]{}, dead[5]{}, fighting = 0, moving = 0;
    std::string all;
    ForEachNear([&](Actor* apActor) {
        const Role cRole = RoleOf(apActor);
        const size_t cAt = static_cast<size_t>(cRole);
        ++(apActor->IsDead() ? dead : standing)[cAt];
        moving += !apActor->IsDead();
        if (cRole == Role::kNobody)
            return;
        const bool cFights = !apActor->IsDead() && apActor->IsInCombat();
        fighting += cFights;
        const auto cNumber = numbers.find(apActor->formID);
        const auto cFighter = m_fighters.find(apActor->formID);
        const Actor* pTarget = cFights ? apActor->GetCombatTarget() : nullptr;
        all += fmt::format("{:X} {:08X} {} at {:.0f} {:.0f} {:.0f}{}{}{} body {} target {:X} goal {} stuck {}\n", cNumber == numbers.end() ? 0xFFFFFFFF : cNumber->second, apActor->formID, s_roles[cAt], apActor->position.x, apActor->position.y, apActor->position.z,
                           IsOwn(apActor->formID) ? " own" : "", apActor->IsDead() ? " dead" : "", cFights ? " fights" : "", apActor->GetNiNode() != nullptr, pTarget ? pTarget->formID : 0, cFighter == m_fighters.end() ? -1 : static_cast<int>(cFighter->second.Goal),
                           cFighter == m_fighters.end() ? 0 : cFighter->second.Stuck);
    });
    text += fmt::format("\nhere {} alive: raiders {} (dead {}), defenders {} (dead {}), people {} (dead {}), others {}, fighting {}\n", moving, standing[1], dead[1], standing[2], dead[2], standing[3], dead[3], standing[0], fighting);
    return text + all;
}

// ---- Flags -----------------------------------------------------------------------------------------------------------------

namespace
{
constexpr uint32_t kFlagPost = 0x1083D7; // FarmBannerPost01
constexpr uint32_t kPillar = 0x5000, kNobodysRing = 0x5001, kRings = 0x5010, kRingParts = 16; // of our own plugin, for every side one for each part of it that is left
constexpr uint8_t kTowerFlag = 0xFE; // as the place of a flag: an outpost
constexpr float kOverTheRing = 300.f, kSeesPost = 12000.f, kReadsFlag = 3000.f;

struct Cloth
{
    uint32_t Id{};
    const char* cpMod{};
    float Drop{}; // from where it hangs to where its own middle is
};
// The banner of each side, in the order of BattleSide::All
constexpr Cloth kCloths[] = {
    {0x97ED9},  // imperials
    {0xD200C},  // argonians, green
    {0x2BEBB},  // stormcloaks
    {0xD2025},  // whiterun
    {0xB6337},  // forsworn, rags
    {0xFED43, nullptr, 95.f}, // thalmor
    {0x38451, "Dragonborn.esm"}, // dark elves, House Redoran
    {0xD201D},  // redguards, yellow
    {0xD2009},  // orcs, red
    {0xA4C52},  // vampires
    {0x43E1, "Dawnguard.esm"}, // dawnguard
    {0xD2019},  // vigil, blue
    {0xEA1EC},  // dragonborn, Sovngarde
};

TESForm* ClothOf(uint8_t aSide) noexcept
{
    if (aSide >= std::size(kCloths))
        return nullptr;
    const Cloth& cloth = kCloths[aSide];
    if (!cloth.cpMod)
        return TESForm::GetById(cloth.Id);
    const Mod* pMod = ModManager::Get()->GetByName(cloth.cpMod);
    return pMod && pMod->IsLoaded() ? TESForm::GetById(pMod->GetFormId(cloth.Id)) : nullptr;
}

bool IsCloth(const TESForm* apBase) noexcept
{
    for (uint8_t side = 0; side < std::size(kCloths); ++side)
    {
        if (apBase == ClothOf(side))
            return true;
    }
    return false;
}

// The ring of a point: whose colour, and how many of its parts are left. It runs out for whoever had it, then it fills for whoever takes it
uint32_t RingOf(const NotifyBattle::Flag& acFlag) noexcept
{
    const bool cIsTaken = acFlag.Raises != 255 && acFlag.Up > 0;
    const bool cIsRaised = cIsTaken && (acFlag.Side == 255 || acFlag.Up >= 50);
    const uint32_t cUp = std::min<uint32_t>(acFlag.Up, 100);
    uint32_t parts = acFlag.Side == 255 ? 0 : kRingParts;
    if (cIsRaised)
        parts = (acFlag.Side == 255 ? cUp : (cUp - 50) * 2) * kRingParts / 100;
    else if (cIsTaken)
        parts = ((50 - cUp) * 2 * kRingParts + 99) / 100;
    const uint8_t cSide = cIsRaised ? acFlag.Raises : acFlag.Side;
    return parts && cSide < BattleSide::All().size() ? FormOf(kRings + cSide * kRingParts + parts - 1) : 0;
}

bool IsLight(const TESForm* apBase) noexcept
{
    const uint32_t cFirst = FormOf(kPillar);
    return apBase && cFirst && apBase->formID >= cFirst && apBase->formID < cFirst + 0x200;
}

// Only what is still that thing: the numbers of references made for a moment are given out again
TESObjectREFR* StillThere(uint32_t aRef, const TESForm* apBase) noexcept
{
    auto* pRef = aRef ? Cast<TESObjectREFR>(TESForm::GetById(aRef)) : nullptr;
    return pRef && !pRef->IsDeleted() && pRef->IsTemporary() && (!apBase || pRef->baseForm == apBase) ? pRef : nullptr;
}

void Take(uint32_t aRef) noexcept
{
    TESObjectREFR* pRef = StillThere(aRef, nullptr);
    if (!pRef)
        return;
    pRef->Disable();
    pRef->Delete();
}

TESObjectREFR* PutAt(TESObjectCELL* apCell, TESForm* apBase, const NiPoint3& acAt) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESObjectREFR* pRef = apBase ? Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, pPlayer, apBase, 1, false, false) : nullptr;
    if (pRef)
    {
        pRef->MoveTo(apCell, acAt);
        Call<TESObjectREFR, float, float, float>("ObjectReference", "SetAngle", pRef, 0.f, 0.f, 0.f);
    }
    return pRef;
}
// The ring lies along the ground, and is smaller where two flags are close: what one sees is what counts
void LayRing(TESObjectREFR* apRef, const BattleMuster::FlagLie& acLie, float aScale) noexcept
{
    if (!apRef)
        return;
    if (std::abs(aScale - 1.f) > 0.01f)
        Call<TESObjectREFR, float>("ObjectReference", "SetScale", apRef, aScale);
    Call<TESObjectREFR, float, float, float>("ObjectReference", "SetAngle", apRef, acLie.TiltX, acLie.TiltY, 0.f);
}
} // namespace

void BattleService::TakeFlagsAway() noexcept
{
    for (const auto& [_, shown] : std::exchange(m_shown, {}))
    {
        for (const uint32_t cRef : {shown.Pillar, shown.Nobodys, shown.Ring, shown.Before})
            Take(cRef);
    }
    std::scoped_lock _(m_drawLock);
    m_flagLabels.clear();
}

void BattleService::UpdateFlags() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESWorldSpace* pWorld = pPlayer && pPlayer->parentCell ? pPlayer->GetWorldSpace() : nullptr;
    std::set<uint16_t> wanted;
    std::vector<FlagLabel> labels;
    if (pWorld && m_transport.IsOnline() && !SharedCharacter::IsLoadingScreenUp())
    {
        // An outpost can be conquered like a point of a place (31/12/2026 13:34): the same light and the same ring around it
        TiltedPhoques::Vector<NotifyBattle::Flag> all = m_flags;
        for (const auto& [id, tower] : m_towers)
        {
            if (!tower.Is.Burns && !tower.IsSiege)
                all.push_back({kTowerFlag, static_cast<uint8_t>(id), 1, tower.Is.Side, tower.Is.Raises, tower.Is.Up, tower.Is.Takers, tower.Is.Holders});
        }
        for (const NotifyBattle::Flag& flag : all)
        {
            const uint16_t cKey = static_cast<uint16_t>(flag.Place << 8 | flag.Index);
            NiPoint3 at{};
            if (flag.Place == NotifyBattle::Flag::kShow)
            {
                // A row of them in front of where the player stood when it began
                const auto it = m_shown.find(cKey);
                at = it != m_shown.end() ? it->second.At : pPlayer->position;
                if (it == m_shown.end())
                {
                    at.x += (static_cast<float>(flag.Index) - flag.Count / 2) * 220.f;
                    at.y += 700.f;
                }
            }
            else if (flag.Place == kTowerFlag)
            {
                const auto it = std::find_if(m_towers.begin(), m_towers.end(), [&](const auto& acOne) { return !acOne.second.IsSiege && static_cast<uint8_t>(acOne.first) == flag.Index; });
                at.x = static_cast<float>(it->second.Is.X), at.y = static_cast<float>(it->second.Is.Y), at.z = static_cast<float>(it->second.Is.Z);
            }
            else
            {
                const auto cSpots = BattleMuster::FlagsAt(flag.Place, flag.Count);
                if (flag.Index >= cSpots.size())
                    continue;
                at = ToPoint(cSpots[flag.Index]);
            }
            TESObjectCELL* pCell = Flat(at, pPlayer->position) < kSeesPost ? CellAt(pWorld, at) : nullptr;
            if (!pCell || !pCell->IsAttached())
                continue;
            wanted.insert(cKey);
            const bool cIsShow = flag.Place == NotifyBattle::Flag::kShow, cIsTower = flag.Place == kTowerFlag;
            const BattleMuster::FlagLie cLie = cIsShow || cIsTower ? BattleMuster::FlagLie{} : BattleMuster::LieOf(flag.Place, flag.Index, flag.Count);
            const float cScale = cIsShow ? 0.25f : cIsTower ? 1.f : BattleMuster::ReachOf(BattleMuster::FlagsAt(flag.Place, flag.Count), flag.Index) / 600.f;
            NiPoint3 ringAt = at;
            ringAt.z += cLie.Lift;
            TESForm* pLight = TESForm::GetById(FormOf(kPillar));
            FlagShown& shown = m_shown[cKey];
            shown.At = at;
            if (pLight && !StillThere(shown.Pillar, pLight))
            {
                // What an earlier visit left in a save goes first, the wooden posts of older versions too
                for (TESObjectREFR* pOld : pCell->GetRefsByFormTypes({static_cast<FormType>(34), static_cast<FormType>(36)})) // statics, movable or not
                {
                    if (pOld && pOld->IsTemporary() && Flat(pOld->position, at) < 40.f && (pOld->baseForm == TESForm::GetById(kFlagPost) || IsCloth(pOld->baseForm) || IsLight(pOld->baseForm)))
                        Take(pOld->formID);
                }
                const TESObjectREFR* pRef = PutAt(pCell, pLight, at);
                shown.Pillar = pRef ? pRef->formID : 0;
                TESObjectREFR* pGrey = PutAt(pCell, TESForm::GetById(FormOf(kNobodysRing)), ringAt);
                LayRing(pGrey, cLie, cScale);
                shown.Nobodys = pGrey ? pGrey->formID : 0;
                spdlog::info("Battle: the light of place {}, point {} ({:X})", flag.Place, flag.Index, shown.Pillar);
                Take(std::exchange(shown.Ring, 0));
                shown.RingForm = 0;
            }
            Take(std::exchange(shown.Before, 0));
            const uint32_t cRing = RingOf(flag);
            TESForm* pRing = cRing ? TESForm::GetById(cRing) : nullptr;
            if (shown.RingForm != cRing || (pRing && !StillThere(shown.Ring, pRing)))
            {
                shown.Before = std::exchange(shown.Ring, 0);
                TESObjectREFR* pRef = pRing ? PutAt(pCell, pRing, ringAt) : nullptr;
                LayRing(pRef, cLie, cScale);
                shown.Ring = pRef ? pRef->formID : 0;
                shown.RingForm = cRing;
            }
            if (Flat(at, pPlayer->position) < kReadsFlag)
            {
                NiPoint3 over = at;
                over.z += kOverTheRing;
                const bool cIsTaken = flag.Raises != 255 && flag.Up > 0;
                labels.push_back({over, flag.Side, cIsTaken ? flag.Raises : uint8_t{0xFF}, flag.Up, cIsTower ? 'O' : static_cast<char>('A' + flag.Index % 26), flag.Takers, flag.Holders});
            }
        }
    }
    for (auto it = m_shown.begin(); it != m_shown.end();)
    {
        if (wanted.count(it->first))
        {
            ++it;
            continue;
        }
        for (const uint32_t cRef : {it->second.Pillar, it->second.Nobodys, it->second.Ring, it->second.Before})
            Take(cRef);
        it = m_shown.erase(it);
    }
    if (pWorld && !SharedCharacter::IsLoadingScreenUp())
        TakeOldLights(pPlayer, pWorld);
    std::scoped_lock _(m_drawLock);
    m_flagLabels = std::move(labels);
}

std::optional<size_t> BattleService::FlagGoalFor(bool aHolds, uint32_t aSoldier) const noexcept
{
    if (!m_isOn)
        return std::nullopt;
    // A commander's people go where he takes them, a third of them round to the next point
    if (const auto cMine = m_squad.find(aSoldier); cMine != m_squad.end())
    {
        const std::vector<int32_t> cTargets = Targets(aHolds);
        uint32_t flags = 0;
        for (const NotifyBattle::Flag& flag : m_flags)
        {
            if (flag.Place == m_battle.City)
                flags = flag.Count;
        }
        if (flags && !cTargets.empty())
        {
            const int32_t cTarget = cTargets[(cMine->second.Number + (cMine->second.IsFlank ? 1 : 0)) % cTargets.size()];
            return cTarget < 0 ? 0 : BattleMuster::FlagGoal(m_battle.City, static_cast<size_t>(cTarget), flags);
        }
    }
    const uint8_t cOwns = OwnerOf(m_battle, m_battle.City);
    std::optional<size_t> next, held, threatened;
    size_t count = 0, main = 0;
    for (const NotifyBattle::Flag& flag : m_flags)
    {
        if (flag.Place != m_battle.City)
            continue;
        count = flag.Count;
        const bool cIsMain = flag.Index + 1 == flag.Count;
        main = cIsMain ? flag.Index : main;
        if (flag.Side == cOwns)
            next = !next || flag.Index < *next ? flag.Index : next;
        if (flag.Raises != 255 && flag.Raises != cOwns && flag.Side == cOwns)
            threatened = flag.Index;
        else if (flag.Side != cOwns)
            held = flag.Index;
    }
    if (!count)
        return std::nullopt;
    // Whose city it is goes to where it's being taken, or to what's lost, or waits where the others come next
    const size_t cFlag = aHolds && threatened ? *threatened : aHolds && held ? *held : next.value_or(main);
    return BattleMuster::FlagGoal(m_battle.City, cFlag, count);
}

// ---- Commanders ------------------------------------------------------------------------------------------------------------

std::vector<int32_t> BattleService::Targets(bool aHolds) const noexcept
{
    const uint8_t cOwns = OwnerOf(m_battle, m_battle.City);
    std::vector<int32_t> threatened, held, owned;
    int32_t main = -1;
    for (const NotifyBattle::Flag& flag : m_flags)
    {
        if (flag.Place != m_battle.City)
            continue;
        const int32_t cIndex = static_cast<int32_t>(flag.Index);
        if (flag.Index + 1 == flag.Count)
            main = cIndex;
        if (flag.Side != cOwns)
            held.push_back(cIndex);
        else if (flag.Raises != 255 && flag.Raises != cOwns)
            threatened.push_back(cIndex);
        else
            owned.push_back(cIndex);
    }
    std::sort(threatened.begin(), threatened.end());
    std::sort(held.begin(), held.end());
    std::sort(owned.begin(), owned.end());
    std::vector<int32_t> targets;
    if (aHolds) // where it's being taken, what's lost, where they come next, the gate
    {
        targets = threatened;
        targets.insert(targets.end(), held.begin(), held.end());
        if (!owned.empty())
            targets.push_back(owned.front());
        targets.push_back(-1);
    }
    else // the city's points, outer ones first; its castle's when nothing else is left
    {
        targets = threatened;
        targets.insert(targets.end(), owned.begin(), owned.end());
        std::sort(targets.begin(), targets.end());
        if (targets.size() > 1)
            std::erase(targets, main);
    }
    return targets;
}

namespace
{
constexpr float kSeesCheers = 4500.f;
constexpr uint32_t kMostCheers = 60;

const char* MoveOf(WarWords::Word aWord) noexcept
{
    switch (aWord)
    {
    case WarWords::kTakeFirst:
    case WarWords::kTakeNext:
    case WarWords::kTakeLast:
    case WarWords::kGate:
    case WarWords::kBack:
    case WarWords::kBarracks:
    case WarWords::kBreak:
    case WarWords::kRam:
    case WarWords::kGap:
    case WarWords::kBreach:
    case WarWords::kRegain:
    case WarWords::kHunt: return "far";
    case WarWords::kRanks:
    case WarWords::kHold:
    case WarWords::kFormUp:
    case WarWords::kShare: return "point";
    case WarWords::kMarch:
    case WarWords::kMoveOut:
    case WarWords::kJoin: return "come";
    case WarWords::kYes: return "salute";
    default: return nullptr;
    }
}
} // namespace

// What a commander says, for whoever stands close enough to hear it
bool BattleService::CallOut(Actor* apWho, uint8_t aSide, WarWords::Word aWord, const std::string& acMore) noexcept
{
    const Actor* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    if (aWord >= WarWords::kWords || aSide >= std::size(WarWords::kPeople) || !apWho || !pPlayer || apWho->IsDead() || !apWho->GetNiNode() || cNow < m_nextCall || Flat(apWho->position, pPlayer->position) > kHearsCall)
        return false;
    const WarWords::Call& call = WarWords::kCalls[aWord];
    const auto cLines = static_cast<uint32_t>(std::count_if(call.Lines.begin(), call.Lines.end(), [](const char* acpLine) { return acpLine != nullptr; }));
    const uint32_t cLine = (m_callsMade++ + apWho->formID) % cLines;
    const WarWords::People& people = WarWords::kPeople[aSide];
    const auto* pBase = Cast<TESNPC>(apWho->baseForm);
    const bool cIsWoman = pBase && Ask<int32_t, TESNPC>("ActorBase", "GetSex", 0, pBase) == 1;
    std::ifstream file(fmt::format("Data\\Sound\\together\\war\\{}\\{}_{}.tgv", cIsWoman ? people.cpWoman : people.cpMan, call.cpFile, cLine), std::ios::binary);
    std::string voice{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    const std::string cText = (*call.Lines[cLine] == '*' ? people.cpCry : call.Lines[cLine]) + acMore;
    if (voice.empty() || !m_world.ctx().at<NpcTalkService>().CallOut(apWho, cText, std::move(voice)))
        return false;
    m_nextCall = cNow + 1500ms;
    if (const char* cpMove = MoveOf(aWord))
        m_moves.push_back({apWho->formID, cpMove, cNow + 200ms});
    spdlog::info("Battle: {:X} calls out: {}", apWho->formID, cText);
    return true;
}

void BattleService::UpdateMoves(Clock::time_point aNow) noexcept
{
    for (size_t i = 0; i < m_moves.size(); ++i)
    {
        Move& move = m_moves[i];
        if (aNow < move.At)
            continue;
        Actor* pActor = Cast<Actor>(TESForm::GetById(move.Who));
        bool isOver = !pActor || pActor->IsDead() || !pActor->GetNiNode() || pActor->IsInCombat() || RiderService::StaysUp(pActor) || aNow - move.At > 6s;
        if (!isOver && !move.HasLooked)
        {
            move.X = pActor->position.x, move.Y = pActor->position.y;
            move.HasLooked = true;
            continue;
        }
        if (!isOver && std::hypot(pActor->position.x - move.X, pActor->position.y - move.Y) > 4.f)
        {
            move.HasLooked = false; // still on his feet
            continue;
        }
        if (!isOver && pActor->actorState.IsWeaponDrawn())
            continue; // it's on its way back to his belt
        if (!isOver)
            m_world.ctx().at<NpcTalkService>().Perform(pActor, move.cpWhat);
        m_moves.erase(m_moves.begin() + static_cast<std::ptrdiff_t>(i--));
    }
}

// Whoever has won cheers, not all of them at once. The badly hurt have other things on their minds
void BattleService::Celebrate() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || (m_battle.State != kWon && m_battle.State != kLost))
        return;
    const auto cNow = Clock::now();
    uint32_t cheers = 0, hurts = 0;
    ForEachNear([&](Actor* apActor) {
        const auto it = m_roles.find(apActor->formID);
        if (it == m_roles.end() || (it->second.Is != Role::kDefender && it->second.Is != Role::kRaider) || apActor->IsDead() || m_conjured.count(apActor->formID) || m_party.count(apActor->formID) ||
            Flat(apActor->position, pPlayer->position) > kSeesCheers || cheers + hurts >= kMostCheers)
            return;
        const float cMost = apActor->GetActorPermanentValue(ActorValueInfo::kHealth), cHas = apActor->GetActorValue(ActorValueInfo::kHealth);
        const uint32_t cMix = Mixed(apActor->formID + static_cast<uint32_t>(cNow.time_since_epoch().count() >> 30));
        const auto cLate = std::chrono::milliseconds(2500 + cMix % 2500);
        const bool cHasWon = (it->second.Is == Role::kDefender) == (m_battle.State == kWon);
        if (cHas < cMost * 0.35f)
            m_moves.push_back({apActor->formID, "hurt", cNow + cLate}), ++hurts;
        else if (cHasWon)
        {
            m_moves.push_back({apActor->formID, "cheer", cNow + cLate}), ++cheers;
            if (cMix / 2500 % 3)
                m_moves.push_back({apActor->formID, cMix / 7500 % 4 ? "cheer" : "laugh", cNow + cLate + 5s});
        }
        else
            return;
        if (IsOwn(apActor->formID) && !apActor->IsInCombat())
            Call<Actor>("Actor", "SheatheWeapon", apActor);
    });
    if (cheers + hurts)
        spdlog::info("Battle: {} soldiers cheer, {} hold their wounds", cheers, hurts);
}

// A halt on the road: each of them finds something to do, and something else after a while
void BattleService::Rest(uint32_t aLeader, bool aIsFirst, Clock::time_point aNow) noexcept
{
    static constexpr const char* s_rests[] = {"arms", "horizon", "drink", "look", "brow", "warm 25", "behind 30", "talk 8"};
    for (const auto& [formId, squad] : m_squad)
    {
        const uint32_t cId = formId, cMix = Mixed(cId + static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(aNow.time_since_epoch()).count() / 40));
        if (squad.Leader != aLeader || cId == aLeader || m_party.count(cId) || m_conjured.count(cId) || std::any_of(m_moves.begin(), m_moves.end(), [&](const Move& acMove) { return acMove.Who == cId; }))
            continue;
        const bool cSits = Mixed(cId) % 5 < 2; // two of five sit down, and stay down until it goes on
        if (!cSits || aIsFirst)
            m_moves.push_back({cId, cSits ? "ground 900" : s_rests[cMix % std::size(s_rests)], aNow + std::chrono::milliseconds(4000 + cMix / 16 % 25000)});
    }
}

void BattleService::UpdateAnswers(Clock::time_point aNow) noexcept
{
    for (size_t i = 0; i < m_replies.size(); ++i)
    {
        const Reply cReply = m_replies[i];
        if (aNow < cReply.At)
            continue;
        m_replies.erase(m_replies.begin() + static_cast<std::ptrdiff_t>(i--));
        const Actor* pLeader = Cast<Actor>(TESForm::GetById(cReply.Leader));
        Actor* pBest = nullptr;
        float nearest = kAnswersFrom;
        for (const auto& [formId, squad] : m_squad)
        {
            Actor* pActor = pLeader && squad.Leader == cReply.Leader && formId != cReply.Leader ? Cast<Actor>(TESForm::GetById(formId)) : nullptr;
            if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || m_conjured.count(formId))
                continue;
            if (const float cFar = Flat(pActor->position, pLeader->position); cFar < nearest)
                pBest = pActor, nearest = cFar;
        }
        for (const auto& [formId, role] : m_roles) // on the road nobody is in a squad: whoever of them walks beside him
        {
            Actor* pActor = pBest && m_squad.count(pBest->formID) ? nullptr : pLeader && role.Side == cReply.Side && formId != cReply.Leader && !m_conjured.count(formId) ? Cast<Actor>(TESForm::GetById(formId)) : nullptr;
            if (!pActor || pActor->IsDead() || !pActor->GetNiNode())
                continue;
            if (const float cFar = Flat(pActor->position, pLeader->position); cFar < nearest)
                pBest = pActor, nearest = cFar;
        }
        if (pBest)
            CallOut(pBest, cReply.Side, WarWords::kYes);
    }
}

void BattleService::Command(Actor* apCommander, Commander& aCommander, const std::string& acText, Clock::time_point aNow, WarWords::Word aWord, const std::string& acMore) noexcept
{
    if (aCommander.Said == acText || aNow < m_nextWord || Flat(apCommander->position, PlayerCharacter::Get()->position) > 2500.f)
        return;
    aCommander.Said = acText;
    m_nextWord = aNow + 4s;
    const auto cWho = m_roles.find(apCommander->formID);
    if (const uint8_t cSide = cWho == m_roles.end() ? 0xFF : cWho->second.Side; CallOut(apCommander, cSide, aWord, acMore))
    {
        if (m_callsMade % 3) // not every time
            m_replies.push_back({apCommander->formID, cSide, aNow + 2800ms});
        return; // with the words on the screen, nobody needs them in the chat as well
    }
    NotifyChatMessageBroadcast line{};
    line.MessageType = kSystemMessage;
    const std::string cName = SaidName(apCommander);
    line.PlayerName = cName.empty() ? "Commander" : cName.c_str();
    line.ChatMessage = acText.c_str();
    m_pDispatcher->trigger(line);
    spdlog::info("Battle: {:X} tells his people: {}", apCommander->formID, acText);
}

bool BattleService::CallAtGate(Actor* apCommander, Commander& aCommander, uint8_t aSide, bool aHolds, Clock::time_point aNow) noexcept
{
    constexpr float kAtHisGate = 2300.f;
    constexpr auto kAgain = 35s;
    const auto& cGates = m_world.ctx().at<GateService>();
    const CityGate* pGate = aHolds ? m_isShutIn ? m_pFront : nullptr : cGates.InTheWay(m_battle.City, apCommander->position);
    const auto cCalls = [&](WarWords::Word aWord) {
        if (!CallOut(apCommander, aSide, aWord))
            return false;
        m_nextWord = aNow + 4s;
        if (m_callsMade % 3) // not every time
            m_replies.push_back({apCommander->formID, aSide, aNow + 2800ms});
        return true;
    };
    if (!pGate)
    {
        // Broken, opened, or a hole in the wall. For those inside only when it isn't just that nobody stands in front of it any more
        if (!aCommander.WasShut || (aHolds && m_isShutIn))
            return false;
        aCommander.WasShut = false;
        aCommander.Said.clear(); // now the points are worth a word again
        return cCalls(aHolds ? WarWords::kBreach : WarWords::kGap);
    }
    if (std::hypot(static_cast<float>(pGate->At.X) - apCommander->position.x, static_cast<float>(pGate->At.Y) - apCommander->position.y) > kAtHisGate)
        return false;
    aCommander.WasShut = true;
    if (aNow < aCommander.NextGate || aNow < m_nextWord)
        return true;
    uint32_t sides = 0;
    for (uint8_t i = 0; i < 32; ++i)
        sides |= aSide == i || RelationOf(aSide, i) == 2 ? 1u << i : 0u;
    const bool cHasRam = !aHolds && cGates.RamFor(*pGate, *apCommander, sides).has_value();
    if (cCalls(aHolds ? WarWords::kRanks : cHasRam && aCommander.GateCalls % 2 == 0 ? WarWords::kRam : WarWords::kBreak))
    {
        ++aCommander.GateCalls;
        aCommander.NextGate = aNow + kAgain;
    }
    return true;
}

// The ranks a commander's people stand in are over, 0 for all of them
void BattleService::EndDrill(uint32_t aLeader) noexcept
{
    std::vector<uint32_t> over;
    for (const auto& [formId, order] : m_orders)
    {
        if (order.Leader && !order.IsRally && (!aLeader || order.Leader == aLeader))
            over.push_back(formId);
    }
    for (const uint32_t cId : over)
        Release(cId);
}

// Every captain, and the best soldier where there's none, has his guards: in a fight he takes them to a point of their own,
// at home he has them stand in ranks in front of him and march behind him
void BattleService::UpdateCommanders(Clock::time_point aNow) noexcept
{
    if (aNow < m_nextCommand || !PlayerCharacter::Get())
        return;
    m_nextCommand = aNow + 1s;
    struct One
    {
        Actor* pActor;
        Known Who;
    };
    std::vector<One> soldiers, leaders;
    ForEachNear([&](Actor* apActor) {
        const Role cRole = RoleOf(apActor);
        const auto it = m_roles.find(apActor->formID);
        if ((cRole == Role::kRaider || cRole == Role::kDefender) && it != m_roles.end() && !apActor->IsDead())
            soldiers.push_back({apActor, it->second});
    });
    const auto cSameKind = [](const One& acA, const One& acB) { return acA.Who.Is == acB.Who.Is && acA.Who.Side == acB.Who.Side; };
    std::sort(soldiers.begin(), soldiers.end(), [](const One& acA, const One& acB) { return acA.Who.Rank != acB.Who.Rank ? acA.Who.Rank > acB.Who.Rank : acA.pActor->formID < acB.pActor->formID; });
    for (const One& one : soldiers)
    {
        // A captain always leads, one of the best where no commander of his side is around
        const bool cIsLed = std::any_of(leaders.begin(), leaders.end(), [&](const One& acLeader) { return cSameKind(acLeader, one) && Flat(acLeader.pActor->position, one.pActor->position) < kOfSquad; });
        if (one.Who.Rank == 2 || (one.Who.Rank == 1 && !cIsLed))
            leaders.push_back(one);
    }
    const auto cLeaderOf = [&](uint32_t aId) { return std::find_if(leaders.begin(), leaders.end(), [&](const One& acOne) { return acOne.pActor->formID == aId; }); };
    std::map<uint32_t, uint32_t> counts;
    for (auto it = m_squad.begin(); it != m_squad.end();)
    {
        const auto cSoldier = std::find_if(soldiers.begin(), soldiers.end(), [&](const One& acOne) { return acOne.pActor->formID == it->first; });
        if (cSoldier == soldiers.end() || cLeaderOf(it->second.Leader) == leaders.end() || cLeaderOf(it->first) != leaders.end())
        {
            // His commander is gone: for two minutes he looks for another one, however far that is
            if (cSoldier != soldiers.end() && cLeaderOf(it->first) == leaders.end())
                m_orphaned[it->first] = aNow + 2min;
            it = m_squad.erase(it);
        }
        else
        {
            ++counts[it->second.Leader];
            ++it;
        }
    }
    for (const One& one : soldiers)
    {
        if (cLeaderOf(one.pActor->formID) != leaders.end() || m_squad.count(one.pActor->formID))
            continue;
        // Who has fewer than 20 takes them first; a commander holds up to 50 when nobody else is near
        const One* pBest = nullptr;
        for (const uint32_t cRoom : {19u, 50u})
        {
            float nearest = kOfSquad;
            for (const One& leader : leaders)
            {
                const float cFar = Flat(leader.pActor->position, one.pActor->position);
                if (cSameKind(leader, one) && cFar < nearest && counts[leader.pActor->formID] < cRoom)
                    pBest = &leader, nearest = cFar;
            }
            if (pBest)
                break;
        }
        if (pBest)
            m_squad[one.pActor->formID] = Squad{pBest->pActor->formID, 0, ++counts[pBest->pActor->formID] % 3 == 0};
    }
    // Where every commander around them is beaten they run to the nearest one there is, and are his from then on (29/12 22:55)
    for (auto it = m_orphaned.begin(); it != m_orphaned.end();)
        it = it->second < aNow ? m_orphaned.erase(it) : std::next(it);
    uint32_t rallying = 0;
    for (const auto& [_, order] : m_orders)
        rallying += order.IsRally ? 1u : 0u;
    std::set<uint32_t> joined;
    for (const One& one : soldiers)
    {
        Actor* pActor = one.pActor;
        if (cLeaderOf(pActor->formID) != leaders.end() || m_squad.count(pActor->formID) || !m_orphaned.count(pActor->formID))
            continue;
        const One* pNearest = nullptr;
        float nearest = kRallies;
        for (const One& leader : leaders)
        {
            const float cFar = Flat(leader.pActor->position, pActor->position);
            if (cSameKind(leader, one) && cFar < nearest && counts[leader.pActor->formID] < 50u)
                pNearest = &leader, nearest = cFar;
        }
        if (!pNearest)
            continue;
        const uint32_t cLeader = pNearest->pActor->formID;
        m_squad[pActor->formID] = Squad{cLeader, 0, ++counts[cLeader] % 3 == 0};
        m_orphaned.erase(pActor->formID);
        joined.insert(cLeader);
        if (rallying >= kMostRallying || !IsOwn(pActor->formID) || m_party.count(pActor->formID) || m_orders.count(pActor->formID) || RiderService::StaysUp(pActor) || ColumnOf(pActor))
            continue;
        if (Ordered* pOrder = OrderFor(pActor, "#" + std::to_string(cLeader)))
        {
            pOrder->Leader = cLeader;
            pOrder->IsRally = true;
            pOrder->IsFollowing = true;
            pOrder->Since = aNow;
            pOrder->Next = {};
            ++rallying;
        }
    }
    // They are with him: from here on they do what he tells his people
    std::vector<uint32_t> arrived;
    for (const auto& [formId, order] : m_orders)
    {
        if (!order.IsRally)
            continue;
        const Actor* pRuns = Cast<Actor>(TESForm::GetById(formId));
        const Actor* pTheirs = Cast<Actor>(TESForm::GetById(order.Leader));
        if (!pRuns || !pTheirs || Flat(pRuns->position, pTheirs->position) < 700.f || aNow - order.Since > 90s)
            arrived.push_back(formId);
    }
    for (const uint32_t cId : arrived)
        Release(cId);
    for (const One& leader : leaders)
    {
        if (joined.count(leader.pActor->formID))
            Command(leader.pActor, m_commanders[leader.pActor->formID], "Your commander is down. You're with me now!", aNow, WarWords::kJoin);
    }
    // Commanders who meet share their people evenly: who has more gives half of that, those who stand nearest to the other
    for (const One& giver : leaders)
    {
        for (const One& taker : leaders)
        {
            const uint32_t cGiver = giver.pActor->formID, cTaker = taker.pActor->formID;
            if (cGiver == cTaker || !cSameKind(giver, taker) || Flat(giver.pActor->position, taker.pActor->position) > kMeets)
                continue;
            uint32_t gives = 0, takes = 0;
            std::vector<std::pair<float, uint32_t>> theirs;
            for (const One& one : soldiers)
            {
                const auto cMine = m_squad.find(one.pActor->formID);
                if (cMine == m_squad.end() || cLeaderOf(one.pActor->formID) != leaders.end())
                    continue; // he himself is no man to give away: that went on for ever
                if (cMine->second.Leader == cTaker)
                    ++takes;
                else if (cMine->second.Leader == cGiver)
                {
                    ++gives;
                    if (!m_party.count(one.pActor->formID))
                        theirs.emplace_back(Flat(one.pActor->position, taker.pActor->position), one.pActor->formID);
                }
            }
            if (gives < takes + 2)
                continue;
            std::sort(theirs.begin(), theirs.end());
            const size_t cMoves = std::min<size_t>((gives - takes) / 2, theirs.size());
            for (size_t i = 0; i < cMoves; ++i)
            {
                const uint32_t cId = theirs[i].second;
                m_squad[cId].Leader = cTaker;
                if (const auto it = m_orders.find(cId); it != m_orders.end() && it->second.Leader == cGiver)
                    Release(cId);
            }
            if (cMoves)
            {
                counts[cGiver] -= static_cast<uint32_t>(cMoves);
                counts[cTaker] += static_cast<uint32_t>(cMoves);
                Command(giver.pActor, m_commanders[cGiver], "We share our men. You there, go with him!", aNow, WarWords::kShare);
                spdlog::info("Battle: {:X} gives {} of his people to {:X}", cGiver, cMoves, cTaker);
            }
        }
    }
    // Each commander's number among his own kind, and he goes with his people
    std::map<uint32_t, uint32_t> numbers;
    for (const One& leader : leaders)
    {
        uint32_t number = 0;
        for (const One& other : leaders)
            number += cSameKind(other, leader) && other.pActor->formID < leader.pActor->formID;
        numbers[leader.pActor->formID] = number;
        m_squad[leader.pActor->formID] = Squad{leader.pActor->formID, number, false};
    }
    for (auto& [_, squad] : m_squad)
        squad.Number = numbers[squad.Leader];
    for (auto it = m_commanders.begin(); it != m_commanders.end();)
    {
        if (cLeaderOf(it->first) == leaders.end())
        {
            EndDrill(it->first);
            it = m_commanders.erase(it);
        }
        else
            ++it;
    }
    // Commanders go for commanders (29/12 19:35): an enemy's whenever it comes to a fight, a neutral's now and then when
    // he is far the stronger. Three of his people and he himself
    std::map<uint32_t, uint32_t> strength;
    for (const auto& [_, squad] : m_squad)
        ++strength[squad.Leader];
    std::set<uint32_t> hunting;
    for (const One& leader : leaders)
    {
        Actor* pLeader = leader.pActor;
        Commander& commander = m_commanders[pLeader->formID];
        if (leader.Who.Side >= BattleSide::All().size())
            continue;
        const One* pMark = nullptr;
        bool isEnemy = false;
        float nearest = 3000.f;
        for (const One& other : leaders)
        {
            if (other.Who.Side >= BattleSide::All().size() || other.Who.Side == leader.Who.Side)
                continue;
            const uint8_t cRelation = RelationOf(leader.Who.Side, other.Who.Side);
            const float cFar = Flat(other.pActor->position, pLeader->position);
            if (cRelation == kAlly || cFar >= 3000.f || (isEnemy && cRelation != kEnemy) || (cFar >= nearest && (isEnemy || cRelation != kEnemy)))
                continue;
            pMark = &other, nearest = cFar, isEnemy = cRelation == kEnemy;
        }
        if (!pMark)
            continue;
        bool isFighting = pLeader->IsInCombat();
        for (const One& one : soldiers)
        {
            const auto cMine = m_squad.find(one.pActor->formID);
            isFighting = isFighting || (cMine != m_squad.end() && cMine->second.Leader == pLeader->formID && one.pActor->IsInCombat());
        }
        bool isAfter = isEnemy && (isFighting || nearest < 1500.f);
        if (!isEnemy && nearest < 1200.f && strength[pLeader->formID] >= 2 * strength[pMark->pActor->formID] && strength[pLeader->formID] >= 6)
        {
            auto& next = m_weighed[{pLeader->formID, pMark->pActor->formID}];
            if (next < aNow) // once in ten minutes, one time in five
            {
                next = aNow + 10min;
                isAfter = (aNow.time_since_epoch().count() ^ (pLeader->formID * 2654435761u)) % 5 == 0;
            }
            isAfter = isAfter || isFighting && pMark->pActor->GetCombatTarget() == pLeader;
        }
        if (!isAfter)
            continue;
        hunting.insert(pLeader->formID);
        if (aNow < commander.NextMark)
            continue;
        commander.NextMark = aNow + 8s;
        uint32_t sent = 0;
        for (const One& one : soldiers)
        {
            Actor* pActor = one.pActor;
            const auto cMine = m_squad.find(pActor->formID);
            const uint32_t cMost = pActor == pLeader ? 4 : 3;
            if (sent >= cMost || cMine == m_squad.end() || cMine->second.Leader != pLeader->formID || !IsOwn(pActor->formID) || m_party.count(pActor->formID) || RiderService::StaysUp(pActor))
                continue;
            if (const auto it = m_orders.find(pActor->formID); it != m_orders.end())
            {
                if (!it->second.Leader)
                    continue; // a player told them something else
                Release(pActor->formID);
            }
            ++sent;
            if (const Actor* pNow = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr; pNow != pMark->pActor)
                pActor->StartCombat(pMark->pActor);
        }
        if (sent)
            Command(pLeader, commander, "Get their commander!", aNow, WarWords::kHunt);
    }
    for (const One& leader : leaders)
    {
        Actor* pLeader = leader.pActor;
        Commander& commander = m_commanders[pLeader->formID];
        if (std::hypot(pLeader->position.x - commander.X, pLeader->position.y - commander.Y) > (commander.IsStanding ? 500.f : 150.f))
        {
            commander.X = pLeader->position.x, commander.Y = pLeader->position.y;
            commander.MovedAt = aNow;
            commander.IsStanding = false;
        }
        else if (!commander.IsStanding && aNow - commander.MovedAt > 5s)
        {
            commander.X = pLeader->position.x, commander.Y = pLeader->position.y, commander.Z = pLeader->position.z;
            commander.Heading = pLeader->rotation.z;
            commander.IsStanding = true;
        }
        if (hunting.count(pLeader->formID))
        {
            EndDrill(pLeader->formID);
            continue;
        }
        if (m_isOn) // the fight: which point
        {
            EndDrill(pLeader->formID);
            const bool cHolds = (leader.Who.Is == Role::kDefender) != m_battle.AreWeAttacking;
            const std::vector<int32_t> cTargets = Targets(cHolds);
            if (cTargets.empty())
                continue;
            const int32_t cTarget = cTargets[numbers[pLeader->formID] % cTargets.size()];
            const std::string cPoint = cTarget < 0 ? std::string("the gate") : std::string("point ") + static_cast<char>('A' + std::min(cTarget, 25));
            // The first of them tells what their leader wants done with whoever gives up, once and before anything else
            const uint8_t cMind = static_cast<uint8_t>(MindOf(leader.Who.Is) + 1);
            if (!numbers[pLeader->formID] && commander.Mind != cMind)
            {
                commander.Mind = cMind;
                const uint8_t cGoes = (cMind - 1) & 3, cMercy = (cMind - 1) >> 2 & 3;
                const WarWords::Word cWord = (cMind - 1) & 0x40 ? WarWords::kRegain : cGoes == 3 ? WarWords::kAlive : cMercy == 2 ? WarWords::kNoMercy : cMercy == 1 ? WarWords::kSpare : cHolds ? WarWords::kBell : WarWords::kWords;
                if (CallOut(pLeader, leader.Who.Side, cWord))
                {
                    m_nextWord = aNow + 4s;
                    continue;
                }
            }
            if (CallAtGate(pLeader, commander, leader.Who.Side, cHolds, aNow))
                continue;
            uint32_t flags = 0;
            bool isTheirs = false, hasOne = false;
            for (const NotifyBattle::Flag& flag : m_flags)
            {
                if (flag.Place != m_battle.City)
                    continue;
                flags = flag.Count;
                const uint8_t cOwner = OwnerOf(m_battle, m_battle.City);
                hasOne = hasOne || flag.Side != cOwner;
                isTheirs = isTheirs || (static_cast<int32_t>(flag.Index) == cTarget && (flag.Side != cOwner || (flag.Raises != 255 && flag.Raises != cOwner)));
            }
            const WarWords::Word cWord = cTarget < 0 ? (cHolds ? WarWords::kGate : WarWords::kTakeFirst) : cHolds ? (isTheirs ? (static_cast<uint32_t>(cTarget) + 1 < flags ? WarWords::kBarracks : WarWords::kBack) : WarWords::kHold) :
                                         flags && static_cast<uint32_t>(cTarget) + 1 == flags ? WarWords::kTakeLast : hasOne ? WarWords::kTakeNext : WarWords::kTakeFirst;
            Command(pLeader, commander, (cHolds ? isTheirs ? "Back to " : "Hold " : "Take ") + cPoint + "!", aNow, cWord, cTarget < 0 ? "" : " (" + cPoint + ")");
            const bool cIsFighting = pLeader->IsInCombat();
            if (cIsFighting && !commander.WasFighting && aNow > commander.NextCry && strength[pLeader->formID] > 3 && CallOut(pLeader, leader.Who.Side, WarWords::kCharge))
                commander.NextCry = aNow + 45s;
            commander.WasFighting = cIsFighting;
            continue;
        }
        commander.WasShut = false;
        if (const Column* pColumn = ColumnOf(pLeader); pColumn && pColumn->Halts != commander.WasHalted)
        {
            commander.WasHalted = pColumn->Halts;
            commander.NextRest = aNow;
            commander.HasRested = false;
            if (!pColumn->Halts)
            {
                for (const auto& [formId, squad] : m_squad)
                {
                    if (squad.Leader == pLeader->formID)
                        m_world.ctx().at<NpcTalkService>().Perform(Cast<Actor>(TESForm::GetById(formId)), "stop");
                }
            }
            Command(pLeader, commander, pColumn->Halts ? "We wait here." : "Enough rest. We march!", aNow, pColumn->Halts ? WarWords::kWait : WarWords::kMarch);
        }
        if (const Column* pColumn = ColumnOf(pLeader); pColumn && pColumn->Halts && m_hunted.empty() && aNow >= commander.NextRest && !pLeader->IsInCombat())
        {
            commander.NextRest = aNow + 45s;
            Rest(pLeader->formID, !std::exchange(commander.HasRested, true), aNow);
        }
        // At home or on the road: whoever is against them near by ends the ranks, the fight is what counts then
        bool isThreatened = pLeader->IsInCombat();
        ForEachNear([&](Actor* apOther) {
            if (!isThreatened && apOther != pLeader && !apOther->IsDead() && Flat(apOther->position, pLeader->position) < 3000.f && apOther->GetActorValue(ActorValueInfo::kAggression) > 0.f &&
                Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apOther, pLeader))
                isThreatened = true;
        });
        if (isThreatened || aNow < m_noDrill || Flat(pLeader->position, PlayerCharacter::Get()->position) > kDrills || m_party.count(pLeader->formID) || ColumnOf(pLeader))
        {
            EndDrill(pLeader->formID);
            continue;
        }
        const bool cStands = commander.IsStanding;
        const float cSin = std::sin(commander.Heading), cCos = std::cos(commander.Heading);
        uint32_t at = 0;
        for (const One& one : soldiers)
        {
            Actor* pActor = one.pActor;
            const auto cMine = m_squad.find(pActor->formID);
            if (pActor == pLeader || cMine == m_squad.end() || cMine->second.Leader != pLeader->formID || !IsOwn(pActor->formID) || m_party.count(pActor->formID) || pActor->IsInCombat() ||
                RiderService::StaysUp(pActor) || ColumnOf(pActor))
                continue;
            if (const auto it = m_orders.find(pActor->formID); it != m_orders.end() && it->second.Leader != pLeader->formID)
                continue; // somebody else told them something
            Ordered* pOrder = OrderFor(pActor, "#" + std::to_string(pLeader->formID));
            if (!pOrder)
                break;
            pOrder->Leader = pLeader->formID;
            if (cStands) // ranks of eight in front of him
            {
                const float cSide = (static_cast<float>(at % 8) - 3.5f) * 120.f, cAhead = 260.f + 150.f * static_cast<float>(at / 8);
                const float cX = commander.X + cSin * cAhead + cCos * cSide, cY = commander.Y + cCos * cAhead - cSin * cSide;
                if (pOrder->IsFollowing || std::hypot(cX - pOrder->X, cY - pOrder->Y) > 100.f)
                {
                    pOrder->X = cX, pOrder->Y = cY, pOrder->Z = commander.Z;
                    pOrder->Next = {};
                    pOrder->HasFormed = false;
                }
                else if (!pOrder->HasFormed && std::hypot(pActor->position.x - cX, pActor->position.y - cY) < 90.f)
                {
                    pOrder->HasFormed = true;
                    m_moves.push_back({pActor->formID, "attention", aNow + std::chrono::milliseconds(400 + at % 8 * 90)});
                }
                pOrder->IsFollowing = false;
            }
            else if (!pOrder->IsFollowing)
            {
                pOrder->IsFollowing = true;
                pOrder->Next = {};
            }
            ++at;
        }
        if (at)
            Command(pLeader, commander, cStands ? "Form up!" : "Move out!", aNow, cStands ? WarWords::kFormUp : WarWords::kMoveOut);
    }
}

// ---- On the screen ---------------------------------------------------------------------------------------------------------

void BattleService::UpdateSigns() noexcept
{
    const BattleGround& ground = BattleGround::Of(m_battle.City);
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    std::vector<Sign> signs;
    for (size_t i = 0; i < ground.People.size() && i < m_battle.People.size(); ++i)
    {
        if (m_battle.People[i] != kRunning && m_battle.People[i] != kHome)
            continue;
        Actor* pActor = Cast<Actor>(TESForm::GetById(IdOf(ground.People[i])));
        if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || pActor->GetWorldSpace() != pPlayer->GetWorldSpace() || !pActor->GetWorldSpace() || Flat(pActor->position, pPlayer->position) > 6000.f)
            continue;
        NiPoint3 at = pActor->position;
        at.z += ground.People[i].IsChild ? 120.f : 155.f;
        signs.push_back({at, ground.People[i].IsChild});
    }
    // Twice as far as the battle reaches, and at least as far as they can be seen from. Inside a house it's never far
    constexpr float kFarAway = 24000.f;
    const TESWorldSpace* pWorld = pPlayer->GetWorldSpace();
    const bool cIsFar = pWorld && pWorld->formID == 0x3C && Flat(pPlayer->position, ToPoint(ground.Middle)) > std::max(2.f * ground.Reach, kFarAway);
    std::scoped_lock _(m_drawLock);
    m_board.IsFar = cIsFar && !m_battle.AreWeAttacking;
    m_board.Signs = std::move(signs);
}

void BattleService::OnDraw() noexcept
{
    std::scoped_lock _(m_drawLock);
    if (!m_board.IsShown && m_flagLabels.empty() && s_extra.Coming.empty() && m_wheel.GetInfo().Men.empty() && !m_wheel.IsOpen() && Clock::now() >= m_rivalBanner.Until)
        return;
    // Where the game hides its own display, this one goes too
    for (const char* cpMenu : {"Loading Menu", "MapMenu", "InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "StatsMenu", "Journal Menu", "Book Menu", "Crafting Menu", "Lockpicking Menu", "Sleep/Wait Menu"})
    {
        if (SharedCharacter::IsMenuOpen(cpMenu))
            return;
    }
    const ImVec2 cSize = ImGui::GetIO().DisplaySize;
    auto* pDrawList = ImGui::GetBackgroundDrawList();
    const float cUnit = std::max(14.f, cSize.y / 60.f);
    for (const FlagLabel& label : m_flagLabels)
    {
        NiPoint3 screen{};
        if (!HUDMenuUtils::WorldPtToScreenPt3(label.At, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
            continue;
        BattleBoard::DrawCapture(*pDrawList, cSize.x * screen.x, cSize.y * (1.f - screen.y), cSize.y / 720.f, label.Side, label.Raises, label.Up, label.Letter, label.Takers, label.Holders);
    }
    m_wheel.DrawParty(*pDrawList, cSize.x, cSize.y);
    m_wheel.Draw(*ImGui::GetForegroundDrawList(), cSize.x, cSize.y);
    m_board.Draw(*pDrawList, cSize.x, cSize.y, s_extra);
    DrawRival(cSize.x, cSize.y);
    if (!m_board.IsShown || m_board.IsOver)
        return;
    for (const Sign& sign : m_board.Signs)
    {
        NiPoint3 screen{};
        if (!HUDMenuUtils::WorldPtToScreenPt3(sign.At, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
            continue;
        const ImVec2 cPoint(cSize.x * screen.x, cSize.y * (1.f - screen.y));
        const float cR = cUnit * 0.32f;
        pDrawList->AddTriangleFilled(ImVec2(cPoint.x - cR - 1.5f, cPoint.y - cR * 1.6f - 1.5f), ImVec2(cPoint.x + cR + 1.5f, cPoint.y - cR * 1.6f - 1.5f), ImVec2(cPoint.x, cPoint.y + 2.f), IM_COL32(0, 0, 0, 200));
        pDrawList->AddTriangleFilled(ImVec2(cPoint.x - cR, cPoint.y - cR * 1.6f), ImVec2(cPoint.x + cR, cPoint.y - cR * 1.6f), cPoint, sign.IsChild ? IM_COL32(255, 200, 70, 255) : IM_COL32(110, 200, 255, 255));
    }
}

#include <Services/Generic/BattleSquads.inl>
#include <Services/Generic/BattleHelp.inl>
#include <Services/Generic/BattleNeutral.inl>
#include <Services/Generic/BattleRivals.inl>
#include <Services/Generic/BattleHeads.inl>
#include <Services/Generic/BattleOutposts.inl>
#include <Services/Generic/BattleSiege.inl>
#include <Services/Generic/BattleGarrison.inl>
#include <Services/Generic/BattleShadows.inl>
#include <Services/Generic/BattleWatch.inl>
