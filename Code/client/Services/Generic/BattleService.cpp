#include <TiltedOnlinePCH.h>

#include <Services/BattleService.h>
#include <Services/CharacterService.h>
#include <Services/ImguiService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>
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
#include <Structs/BattleGround.h>
#include <cctype>
#include <cstring>
#include <Structs/BattleMuster.h>
#include <Structs/BattleRoad.h>
#include <Structs/BattleSide.h>
#include <Structs/GridCellCoords.h>

#include <Forms/TESFaction.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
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

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <tuple>

namespace
{
using Clock = std::chrono::steady_clock;

const char* const kPlugin = "TogetherBattles.esp"; // tools/battles/plugin.py, the numbers are from there
constexpr uint32_t kRaiders = 0x800, kDefenders = 0x801, kGoals = 0x802, kHolders = 0x803, kSoldiers = 0x804, kGarrison = 0x805;
constexpr uint32_t kFirstSpot = 0xC00; // a marker for every spot somebody can be led to, and the rank that goes there
constexpr size_t kSpotRank = 96;
constexpr uint32_t kFirstMark = 0x861, kShelterMark = 0x869, kQuest = 0x870, kHeldWhiterun = 0x8A1, kHeld = 0x900; // the other cities' numbers behind that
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
enum Fate : uint8_t { kHome, kRunning, kSaved, kDead, kAway, kFights };

constexpr auto kStep = 500ms;
constexpr float kSees = 2200.f, kHearsPlayer = 3000.f, kStorey = 500.f; // how far they go for somebody by themselves
constexpr float kThere = 600.f;                                         // at a goal
constexpr auto kLooksAround = 5s;
constexpr auto kStands = 12s; // not a step in this time: stuck
constexpr auto kHangs = 2s;   // no step of ours in this time: the game hung
constexpr float kAStep = 80.f;
constexpr float kSpots = 7000.f;      // so far those who wait see an enemy
constexpr float kAnswers = 15000.f;   // and so far the others of them hear of it and come
constexpr float kBesideTheWay = 150.f; // where they stand
constexpr auto kHuntAgain = 3s;
constexpr size_t kMostHunts = 12; // in one step, each of them costs the game something
constexpr float kInFight = 900.f;  // closer than this they can do something
constexpr auto kGivesUp = 25s, kStaysCalm = 8s, kLeftAlone = 40s;
constexpr auto kDoesNothing = 7s;     // in a fight, right next to somebody: a wall is in between, or they're up on a roof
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
constexpr auto kFramesEvery = 5s, kTownsEvery = 3s;
constexpr float kFar = 1500.f; // from a player: a guard can be gone from there
constexpr double kStopAhead = 500.; // on the road they're sent on before they get there, so nobody ever stands and waits
constexpr float kBesideTheRoad = 1200.f; // and lets nobody call them back for less
constexpr float kHearsCaptain = 1400.f; // 20 m
constexpr auto kCallsEvery = 20s, kIsShaken = 10s, kTakesOver = 30s;
constexpr float kCallShows = 1.5f; // seconds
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
std::set<uint32_t> s_hunted;
bool s_isBattle = false;
std::set<uint32_t> s_soldiers;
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
struct PartyLine
{
    std::string Name;
    float Health{};
    uint32_t Kills{};
};
std::vector<PartyLine> s_party; // the platoon of this game's player, written and read like s_extra

// The colors of the battle that is on, and who is still on the way: to its city, or without one to the city or village the player stands in
BoardExtra LookOut(World& aWorld, bool aIsShown, const NotifyBattle& acBattle) noexcept
{
    constexpr float kVillageReach = 9000.f;
    BoardExtra extra;
    const auto cGrounds = BattleGround::All();
    size_t place = BattleRoad::kPlaces;
    if (aIsShown && acBattle.City < cGrounds.size())
    {
        const uint8_t cOwns = acBattle.City < acBattle.Owners.size() ? acBattle.Owners[acBattle.City] : cGrounds[acBattle.City].Side;
        extra.Enemy = acBattle.AreWeAttacking ? cOwns : acBattle.Side;
        extra.Ally = acBattle.AreWeAttacking ? acBattle.Side : cOwns;
        place = acBattle.City;
    }
    else if (const PlayerCharacter* pPlayer = PlayerCharacter::Get(); pPlayer && pPlayer->parentCell && pPlayer->GetWorldSpace())
    {
        for (size_t i = 0; i < cGrounds.size() && place == BattleRoad::kPlaces; ++i)
        {
            if (Flat(pPlayer->position, ToPoint(cGrounds[i].Middle)) <= cGrounds[i].Reach)
                place = i, extra.Place = cGrounds[i].cpName;
        }
        for (const BattleMuster& post : BattleMuster::All())
        {
            if (place == BattleRoad::kPlaces && post.Is == BattleMuster::Kind::kVillage && Flat(pPlayer->position, ToPoint(post.Middle)) <= kVillageReach)
                place = post.Hold, extra.Place = post.cpTitle;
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
}

bool BattleService::AreChildrenHunted() noexcept
{
    return s_isRaid && s_canChildrenDie;
}

bool BattleService::IsHunted(uint32_t aFormId) noexcept
{
    return s_isRaid && s_hunted.count(aFormId) != 0;
}

bool BattleService::IsLedOut(uint32_t aFormId) noexcept
{
    const auto it = s_ledOut.find(aFormId);
    return s_isRaid && it != s_ledOut.end() && Clock::now() - it->second < 20s;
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
    if (acMessage.City >= BattleGround::All().size())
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
        Begin();
    m_isOn = cIsOn;
    s_isBattle = m_isOn || AreMarching();
    if (!cIsOn && wasOn)
        End();
    TellOwners();

    const BattleGround& ground = BattleGround::All()[acMessage.City];
    s_isRaid = cIsOn && !acMessage.AreWeAttacking;
    s_canChildrenDie = acMessage.CanChildrenDie;
    s_hunted.clear();
    m_people.resize(ground.People.size());
    for (size_t i = 0; s_isRaid && i < ground.People.size() && i < acMessage.People.size(); ++i)
    {
        if ((acMessage.People[i] == kHome || acMessage.People[i] == kRunning) && (s_canChildrenDie || !ground.People[i].IsChild))
            s_hunted.insert(ground.People[i].Id);
    }
    for (const auto& volunteer : acMessage.Volunteers)
    {
        if (const uint32_t cId = m_world.GetModSystem().GetGameId(volunteer.Who); s_isRaid && cId)
            s_hunted.insert(cId);
    }

    std::scoped_lock _(m_drawLock);
    const auto cCount = [&](uint8_t aFate) { return static_cast<uint32_t>(std::count(acMessage.People.begin(), acMessage.People.end(), aFate)); };
    const uint8_t cAttacks = acMessage.Side, cOwns = acMessage.City < acMessage.Owners.size() ? acMessage.Owners[acMessage.City] : ground.Side;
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
            m_board.Detail = acMessage.State == kCalled ? fmt::format("{} are gathering outside, in {}. Go there!", Big(cAttackers), DirectionOf(acMessage.From)) : fmt::format("Take the city, all the way up to {}", ground.cpTop);
        else
            m_board.Detail = acMessage.State == kCalled ? fmt::format("{} {} coming from {}. Get the people up to {}!", Big(NameOf(cAttacks)), Side(cAttacks).IsMany ? "are" : "is", DirectionOf(acMessage.From), ground.cpTop) : fmt::format("Keep the people alive until they reach {}, and hold it", ground.cpTop);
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
}

// Whoever comes near a city sees whose it is, and hears it again only when that's news
void BattleService::TellOwners() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cGrounds = BattleGround::All();
    m_toldOwners.resize(cGrounds.size(), 0xFF);
    for (size_t i = 0; i < cGrounds.size() && i < m_battle.Owners.size(); ++i)
    {
        const uint8_t cOwner = m_battle.Owners[i];
        const uint8_t cKnown = m_toldOwners[i] == 0xFF ? cGrounds[i].Side : m_toldOwners[i];
        if (cOwner == cKnown || m_isOn || !pPlayer || !pPlayer->GetWorldSpace() || Flat(pPlayer->position, ToPoint(cGrounds[i].Middle)) > cGrounds[i].Reach)
            continue;
        m_toldOwners[i] = cOwner;
        m_world.GetOverlayService().SendSystemMessage(cOwner == cGrounds[i].Side ? fmt::format("{} is free again.", cGrounds[i].cpName) : fmt::format("{} belongs to {} now.", cGrounds[i].cpName, NameOf(cOwner)));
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
    const BattleGround& ground = BattleGround::All()[m_battle.City];
    m_people.assign(ground.People.size(), {});
    s_ledOut.clear();
    m_frames = 0;
    m_framesSince = Clock::now();
    m_world.GetOverlayService().SendSystemMessage(m_battle.AreWeAttacking ? fmt::format("{} march on {}! They gather outside, in {}.", Big(PeopleOf(m_battle.Side)), ground.cpName, DirectionOf(m_battle.From))
                                                                                  : fmt::format("{} is under attack from {}! Get the people up to {}.", ground.cpName, DirectionOf(m_battle.From), ground.cpTop));
}

void BattleService::End() noexcept
{
    m_endedAt = Clock::now();
    const auto cCount = [&](uint8_t aFate) { return std::count(m_battle.People.begin(), m_battle.People.end(), aFate); };
    spdlog::info("Battle: it's over ({}), {} saved, {} dead", m_battle.State, cCount(kSaved), cCount(kDead));
    if (m_battle.State != kIdle) // called off
        m_world.GetOverlayService().SendSystemMessage(m_battle.AreWeAttacking ? fmt::format("The battle is over: {}.", m_battle.State != kWon ? "the attack has failed" : m_battle.Side == BattleGround::All()[m_battle.City].Side ? "the city is free" : "the city has fallen") : fmt::format("The battle is over: {} people saved, {} dead.", cCount(kSaved), cCount(kDead)));
    FreePeople();
    Dismiss();
    s_ledOut.clear();
}

// Everybody goes back to their own life. The world remembers who is in the quest, so this is also for those another game or
// another day put in there
void BattleService::FreePeople() noexcept
{
    TESQuest* pQuest = Find<TESQuest>(kQuest);
    const auto& people = BattleGround::All()[m_battle.City].People;
    for (size_t i = 0; pQuest && i < pQuest->aliases.length; ++i)
    {
        Call("ReferenceAlias", "Clear", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[i]));
        const bool hadRole = i < m_people.size() && i < people.size() && std::exchange(m_people[i].HasRole, false);
        if (Actor* pActor = hadRole ? Cast<Actor>(TESForm::GetById(people[i].Id)) : nullptr; hadRole && pActor && pActor->GetNiNode() && !pActor->IsDead())
            Call<Actor>("Actor", "EvaluatePackage", pActor);
    }
    m_areFree = true;
}

void BattleService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    if (m_isOn)
        End();
    Dismiss();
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
    m_isPlayerFree = false;
    TakeFlagsAway();
    m_flags.clear();
    m_battle = {};
    m_hasHeard = m_hasToldCities = false;
    m_endedAt.reset();
    m_fighters.clear();
    m_roles.clear();
    s_soldiers.clear();
    s_isRaid = s_isBattle = false;
    s_hunted.clear();
    std::scoped_lock _(m_drawLock);
    m_board = {};
}

void BattleService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    m_deadCaptains.erase(acEvent.FormId);
    m_calls.erase(acEvent.FormId);
    m_roles.erase(acEvent.FormId); // the number is used again for somebody else
    s_soldiers.erase(acEvent.FormId);
    m_still.erase(acEvent.FormId);
    m_captives.erase(acEvent.FormId);
    m_townGuards.erase(acEvent.FormId);
    m_turned.erase(acEvent.FormId);
    m_fighters.erase(acEvent.FormId);
}

// ---- Every half second -----------------------------------------------------------------------------------------------------

void BattleService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (m_isOn && PlayerCharacter::Get() && PlayerCharacter::Get()->parentCell)
        UpdateSigns();
    TellFrames(cNow);
    if (cNow < m_nextStep)
        return;
    m_nextStep = cNow + kStep;
    const bool cStandsStill = HasStoodStill(cNow);
    UpdateTowns(cNow);
    UpdateFlags();
    UpdateRelations();
    UpdateTownGuards();
    UpdateCaptains(cNow);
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
        m_isOn = s_isRaid = s_isBattle = false;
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
    UpdateTurned();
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

// Every game does this for itself, from what the server says. The number in the city's global is saved together with everything it
// changed, so a world from another day is put right as well
void BattleService::UpdateTown(size_t aCity, bool aIsTaken) noexcept
{
    const BattleGround& ground = BattleGround::All()[aCity];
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
        const Actor* pFirst = Cast<Actor>(TESForm::GetById(ground.Jarls[0]));
        auto* pJarls = Cast<TESFaction>(TESForm::GetById(kIsJarl));
        const size_t cWhose = pFirst && pJarls && !Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", true, pFirst, pJarls) ? 2 : 0;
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
    for (uint8_t one = 0; one < cSides; ++one)
    {
        const uint32_t cOne = FormOf(kSides + one);
        for (uint8_t other = one + 1; other < cSides && cOne; ++other)
            cRelate(cOne, FormOf(kSides + other), RelationOf(one, other));
        if (cGuards && cOne && one != cCovenant)
            cRelate(cOne, cGuards, RelationOf(one, cCovenant));
        for (size_t city = 0; city < cGrounds.size() && cOne; ++city)
        {
            const bool cIsAttacking = m_isOn && m_battle.City == city && m_battle.Side == one;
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
    const BattleGround& ground = BattleGround::All()[m_battle.City];
    auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_battle.CityWorld)));
    auto* pInside = Cast<TESObjectCELL>(TESForm::GetById(ground.Inside.CellId));
    TESQuest* pQuest = Find<TESQuest>(kQuest);
    if (!pWorld || !pQuest || !pInside)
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
    if (const auto* pMark = Find<TESObjectREFR>(kShelterMark); pMark)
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
    // Otherwise the one they're at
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
    const BattleGround* pGround = place < cGrounds.size() ? &cGrounds[place] : nullptr;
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
    if (acMessage.MessageType == kSystemMessage || !PlayerCharacter::Get())
        return;
    const std::string cWho(acMessage.PlayerName.c_str());
    // One clause after the other: "line up men. 8 of you stand forward. you 8 come with me"
    std::vector<std::string> clauses(1);
    for (const char cLetter : std::string(acMessage.ChatMessage.c_str()))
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
                Answer("join me | leave | attack him | attack their commander | line up | follow me | hold | stand forward | charge | at ease | holster | draw weapons | crouch | stand up | jump | go to the gate | enter the gate | take point A | go to the town hall (chain with: then). Put a number first for some of them (8 of you hold), or 'the rest'.");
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
        if (const uint32_t cCount = CountOf(word))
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
    if (aFollows && !count && !isRest)
        isSame = true; // the same men as before
    // Somewhere to go, when it starts with a word for that
    std::optional<Stop> stop;
    const bool cIsTake = cIs({"take", "capture", "secure", "storm", "attack", "charge"});
    if (cIsTake || cIs({"go", "move", "run", "march", "head", "enter", "hold", "defend", "guard", "get to", "meet me at", "regroup", "retreat", "fall back", "rush", "push", "to"}))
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
    enum class Do { kNothing, kFollow, kLine, kForward, kHold, kCharge, kFree, kJoin, kLeave, kAttack, kCalm, kDraw, kSneak, kStand, kJump, kGo };
    const Do cDo = stop ? Do::kGo
                   : cIs({"join me", "join us", "join my party", "you're with me", "you are with me"}) ? Do::kJoin
                   : cIs({"leave", "leave me", "leave my party", "dismiss"})                  ? Do::kLeave
                   : cIs({"follow me", "follow", "come with me", "with me", "on me"}) ? Do::kFollow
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
    EndDrill(0);
    m_noDrill = Clock::now() + 2min;
    if (cDo == Do::kJoin || cDo == Do::kLeave)
    {
        const bool cIsAll = std::any_of(words.begin(), words.end(), [](const std::string& acWord) { return acWord == "all" || acWord == "everyone"; });
        Join(acWho, apSpeaker, count, cIsAll, cDo == Do::kLeave);
        return;
    }
    // With a platoon the orders are for it, otherwise for whoever stands around
    const bool cHasParty = std::any_of(m_party.begin(), m_party.end(), [&](const auto& acEntry) { return acEntry.second.Who == acWho; });

    // The nearest of this game's soldiers who aren't against them
    std::vector<std::pair<float, Actor*>> inReach;
    ForEachNear([&](Actor* apActor) {
        const Role cRole = RoleOf(apActor);
        if ((cRole != Role::kRaider && cRole != Role::kDefender) || apActor->IsDead() || !IsOwn(apActor->formID) || RiderService::StaysUp(apActor))
            return;
        const float cFar = Flat(apActor->position, apSpeaker->position);
        const auto cMember = m_party.find(apActor->formID);
        if (cHasParty ? cMember != m_party.end() && cMember->second.Who == acWho
                      : (cFar < 3000.f || m_orders.count(apActor->formID)) && cMember == m_party.end() && !Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apActor, apSpeaker))
            inReach.emplace_back(cFar, apActor);
    });
    std::sort(inReach.begin(), inReach.end(), [](const auto& acA, const auto& acB) { return acA.first < acB.first; });
    if (inReach.size() > kMostOrdered)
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
                if (const auto cMember = m_party.find(pActor->formID); cMember != m_party.end())
                    cMember->second.FreeUntil = Clock::now() + 90s; // not called back while they're at it
            }
            if (cDo == Do::kAttack)
            {
                pActor->StartCombat(pMarked);
                if (const auto cMember = m_party.find(pActor->formID); cMember != m_party.end())
                    cMember->second.FreeUntil = Clock::now() + 90s;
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
        order.IsFollowing = cDo == Do::kFollow;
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

// "join me" is the one they look at, "5 of you join me" the nearest five
void BattleService::Join(const std::string& acWho, Actor* apSpeaker, uint32_t aCount, bool aIsAll, bool aIsLeaving) noexcept
{
    const float cSin = std::sin(apSpeaker->rotation.z), cCos = std::cos(apSpeaker->rotation.z);
    const bool cIsOne = !aCount && !aIsAll;
    std::vector<std::pair<float, Actor*>> found;
    size_t have = 0;
    for (const auto& [_, member] : m_party)
        have += member.Who == acWho;
    ForEachNear([&](Actor* apActor) {
        const Role cRole = RoleOf(apActor);
        if ((cRole != Role::kRaider && cRole != Role::kDefender) || apActor->IsDead())
            return;
        const auto it = m_party.find(apActor->formID);
        if (aIsLeaving ? it == m_party.end() || it->second.Who != acWho : it != m_party.end())
            return;
        const float cX = apActor->position.x - apSpeaker->position.x, cY = apActor->position.y - apSpeaker->position.y, cFar = std::hypot(cX, cY);
        const float cAhead = cFar > 1.f ? (cX * cSin + cY * cCos) / cFar : 1.f;
        if (!aIsLeaving && (cFar > 1500.f || (cIsOne && (cAhead < 0.7f || cFar > 700.f)) || Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apActor, apSpeaker)))
            return;
        found.emplace_back(cFar * (cIsOne ? 2.f - cAhead : 1.f), apActor); // straight ahead counts as nearer
    });
    std::sort(found.begin(), found.end(), [](const auto& acA, const auto& acB) { return acA.first < acB.first; });
    size_t most = aCount ? aCount : aIsAll || aIsLeaving ? kMostOrdered : 1;
    if (!aIsLeaving)
        most = std::min(most, have < kMostOrdered ? kMostOrdered - have : size_t{0});
    if (found.size() > most)
        found.resize(most);
    for (const auto& [_, pActor] : found)
    {
        if (aIsLeaving)
        {
            Release(pActor->formID);
            m_party.erase(pActor->formID);
            continue;
        }
        m_party[pActor->formID] = Member{acWho, 0, 0, Clock::now(), {}};
        if (!IsOwn(pActor->formID))
            continue; // their own game heard it too
        if (Ordered* pOrder = OrderFor(pActor, acWho))
        {
            pOrder->Who = acWho;
            pOrder->IsFollowing = true;
            pOrder->Next = {};
            pOrder->Way.clear();
            pActor->StopCombat();
        }
    }
    if (SaidName(PlayerCharacter::Get()) != acWho)
        return;
    const size_t cNow = aIsLeaving ? have - std::min(have, found.size()) : have + found.size();
    if (found.empty())
        Answer(aIsLeaving ? "Nobody is in your platoon." : "Nobody there to join you. Look at a soldier near you and say: join me");
    else
        Answer(std::to_string(found.size()) + (aIsLeaving ? " left, " : " joined, ") + std::to_string(cNow) + " in your platoon");
}

// Who is still there, what they did, and what the list on the screen shows
void BattleService::UpdateParty(Clock::time_point aNow) noexcept
{
    const std::string cSelf = SaidName(PlayerCharacter::Get());
    std::vector<PartyLine> lines;
    for (auto it = m_party.begin(); it != m_party.end();)
    {
        Member& member = it->second;
        auto* pActor = Cast<Actor>(TESForm::GetById(it->first));
        // A kill goes to one of those who fought the fallen
        if (auto* pFoe = member.Target ? Cast<Actor>(TESForm::GetById(member.Target)) : nullptr; pFoe && pFoe->IsDead() && m_counted.insert(member.Target).second)
            ++member.Kills;
        member.Target = 0;
        if (pActor ? pActor->IsDead() : aNow - member.SeenAt > 60s)
        {
            if (member.Who == cSelf)
                Answer(pActor ? "One of your platoon has fallen." : "One of your platoon got lost.");
            if (pActor && pActor->GetWorldSpace()) // the map remembers where
            {
                const auto cIs = m_roles.find(it->first);
                m_world.ctx().at<TerritoryService>().MarkFallen(cIs != m_roles.end() ? cIs->second.Side : uint8_t{0xFF}, pActor->position);
            }
            m_orders.erase(it->first);
            it = m_party.erase(it);
            continue;
        }
        if (pActor)
        {
            member.SeenAt = aNow;
            if (const Actor* pFoe = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr; pFoe && !pFoe->IsDead())
                member.Target = pFoe->formID;
            if (aNow >= member.FreeUntil && !m_orders.count(it->first) && IsOwn(it->first))
            {
                if (Ordered* pOrder = OrderFor(pActor, member.Who))
                    pOrder->IsFollowing = true;
            }
        }
        if (member.Who == cSelf)
        {
            const float cMost = pActor ? pActor->GetActorPermanentValue(ActorValueInfo::kHealth) : 0.f;
            const std::string cName = pActor ? SaidName(pActor) : std::string();
            lines.push_back({(cName.empty() ? std::string("Soldier") : cName) + " " + std::to_string(lines.size() + 1), cMost > 0.f ? std::clamp(pActor->GetActorValue(ActorValueInfo::kHealth) / cMost, 0.f, 1.f) : 0.f, member.Kills});
        }
        ++it;
    }
    std::scoped_lock _(m_drawLock);
    s_party = std::move(lines);
}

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
    for (const auto& [formId, number] : ownIds)
    {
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
        if (cRole == Role::kPerson && !s_isRaid)
            return; // whoever holds a city leaves its people alone
        (cRole == Role::kRaider ? raiders : prey).push_back({apActor, cRole});
    });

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
    for (const auto& [pActor, role] : own)
    {
        const Actor* pTarget = role == Role::kRaider && pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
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

    for (Column& column : m_columns)
        column.OnFoot = -1.;
    for (const auto& [pActor, role] : own)
    {
        Column* pColumn = RiderService::StaysUp(pActor) || RiderService::IsGettingOn(pActor) ? nullptr : ColumnOf(pActor);
        if (const auto it = m_fighters.find(pActor->formID); pColumn && it != m_fighters.end())
            pColumn->OnFoot = std::max(pColumn->OnFoot, it->second.Way);
    }

    size_t hunts = 0;
    std::shuffle(own.begin(), own.end(), std::minstd_rand(static_cast<uint32_t>(aNow.time_since_epoch().count()))); // nobody waits forever for a turn
    for (const auto& [pActor, role] : own)
    {
        Fighter& fighter = m_fighters[pActor->formID];
        if (m_orders.count(pActor->formID)) // a player has their say
        {
            fighter.MovedAt = aNow;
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
        // Straight up to the top, and no fight they can walk away from before they're there
        const auto& goals = BattleGround::All()[m_battle.City].Goals;
        const bool cIsOnWayUp = m_isOn && fighter.IsStorm && !FlagGoalFor(false, pActor->formID) && (role == Role::kDefender) == m_battle.AreWeAttacking && fighter.MovedAt != Clock::time_point{} && !goals.empty() &&
                                CanReach(goals, goals.size() - 1) && Flat(ToPoint(goals.back()), pActor->position) > kAtTheTop;
        if (cIsOnWayUp && !pActor->IsInCombat())
        {
            if (aNow >= fighter.CalmUntil)
                fighter.Temper = std::max(1.f, pActor->GetActorValue(ActorValueInfo::kAggression));
            fighter.CalmUntil = aNow + kStaysCalm;
            if (pActor->GetActorValue(ActorValueInfo::kAggression) > 0.f)
                Soothe(pActor, 0.f);
        }
        else if (!cIsOnWayUp && fighter.IsStorm && m_isOn && aNow < fighter.CalmUntil && fighter.Goal + 1 == goals.size() && fighter.ArrivedAt == Clock::time_point{})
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
                if (fighter.Against != pTarget->formID || std::hypot(pActor->position.x - fighter.ActX, pActor->position.y - fighter.ActY) > kAStep || pActor->actorState.GetAttackState() != 0 || cHealth < fighter.ActHealth || cMagicka < fighter.ActMagicka)
                {
                    fighter.Against = pTarget->formID;
                    fighter.ActX = pActor->position.x;
                    fighter.ActY = pActor->position.y;
                    fighter.ActedAt = aNow;
                }
                fighter.ActHealth = cHealth;
                fighter.ActMagicka = cMagicka;
                const bool cIsIdle = aNow - fighter.ActedAt > kDoesNothing;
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
                const bool cIsSpare = cGoesPast || spare.count(pActor->formID) != 0 || cIsHarmless(pTarget);
                if (!cIsSpare && !cIsIdle && (cGetsOn || aNow - fighter.FightAt < kGivesUp))
                {
                    fighter.MovedAt = aNow;
                    fighter.Stuck = 0;
                    continue;
                }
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
                SendTo(pActor, fighter, fighter.Goal, aNow);
                continue;
            }
        }
        const Column* pRound = ColumnOf(pActor);
        const bool cWaitsHere = pRound && pRound->pRoad && pRound->pRoad->GetLap() > 0.;
        if (!cWaitsHere && !cIsOnWayUp && aNow >= fighter.NextHunt && hunts < kMostHunts)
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
                // On the road everybody only fights their own enemies
                if (const uint8_t cOther = cIsWalking ? cSideOf(other.pActor) : 0xFF; cSide != 0xFF && cOther != 0xFF && RelationOf(cSide, cOther) != kEnemy)
                    continue;
                if (std::abs(other.pActor->position.z - pActor->position.z) > kStorey || other.pActor->GetWorldSpace() != pWorldSpace)
                    continue;
                const auto cAfter = role == Role::kRaider ? after.find(other.pActor->formID) : after.end();
                if (cAfter != after.end() && cAfter->second.Who.size() >= cAfter->second.Most)
                    continue;
                // The nearest, and the people a little before the ones who fight back
                const float cReach = other.Is == Role::kPlayer ? kHearsPlayer : kSees;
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
                fighter.NextHunt = aNow + kHuntAgain;
                fighter.MovedAt = aNow;
                if (cIsCalm)
                {
                    Soothe(pActor, fighter.Temper);
                    fighter.CalmUntil = {};
                }
                if (cIsWalking)
                    pActor->SetActorValue(ActorValueInfo::kAggression, 1.f); // until they walk on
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
    const size_t cGoals = BattleGround::All()[m_battle.City].Goals.size();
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

// The next point of the road in front of the gate on the way to the goal, one that brings him closer. -1: none
int BattleService::NextLeg(const NiPoint3& acAt, const NiPoint3& acGoal) const noexcept
{
    const auto& yard = BattleGround::All()[m_battle.City].Yard;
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
    if (const Column* pColumn = it == m_fighters.end() ? nullptr : ColumnOf(apActor))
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
    for (size_t i = 0; i < std::size(m_columns); ++i)
    {
        const auto it = std::find_if(acArmies.begin(), acArmies.end(), [&](const NotifyBattle::Army& acArmy) { return acArmy.Which == i; });
        const BattleRoad* pRoad = it == acArmies.end() ? nullptr : BattleRoad::Of(it->From, it->To);
        m_columns[i].Members.clear();
        if (pRoad)
            m_columns[i].Members.insert(it->Members.begin(), it->Members.end());
        if (pRoad == m_columns[i].pRoad)
            continue;
        m_columns[i].Stops.fill(0);
        m_columns[i].OnFoot = -1.;
        m_columns[i].pRoad = pRoad;
        isNew = true;
        if (pRoad)
            spdlog::info("Battle: {} {} walk past here from {} to {}, column {}", it->Count, Side(it->Side).cpMen, it->From, it->To, i);
        else
            spdlog::info("Battle: column {} is gone", i);
    }
    if (!isNew || m_isOn) // when they've arrived Begin does the rest
        return;
    for (auto& [_, fighter] : m_fighters)
        fighter.Way = -1.;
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

bool BattleService::GoOut(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept
{
    if (apActor->IsInCombat())
    {
        aFighter.CalmUntil = aNow + 30s;
        return true;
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
    float nearest = kSpots;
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
        alarm = {pEnemy->formID, aNow};
    else if (aNow - alarm.second < 20s)
    {
        Actor* pCalled = Cast<Actor>(TESForm::GetById(alarm.first));
        if (pCalled && !pCalled->IsDead() && pCalled->GetWorldSpace() == apActor->GetWorldSpace() && Flat(pCalled->position, apActor->position) < kAnswers)
            pEnemy = pCalled;
    }
    if (!pEnemy)
        return false;
    spdlog::info("Battle: {:X} waited here and goes out to {:X}", apActor->formID, pEnemy->formID);
    Soothe(apActor, 1.f);
    aFighter.CalmUntil = aNow + 30s;
    apActor->StartCombat(pEnemy);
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
        return;
    }
    float off = 0.f;
    aFighter.Way = std::max(aFighter.Way, road.Find(apActor->position.x, apActor->position.y, cIsNew ? 0. : aFighter.Way, cIsNew ? road.GetLength() : aFighter.Way + 4000., &off));
    if (road.GetLap() > 0. && aFighter.Way > road.GetWayOut() + road.GetLap())
    {
        aFighter.Way -= road.GetLap(); // around once more
        aFighter.Goal = static_cast<size_t>(-1);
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
        aFighter.Stuck = off < kBesideTheRoad ? 0 : aFighter.Stuck;
    }
    const bool cRides = RiderService::StaysUp(apActor);
    if (cRides && !cIsNew && aColumn.OnFoot >= 0. && aFighter.Way > aColumn.OnFoot + kLeads)
    {
        aFighter.MovedAt = aNow; // they're not stuck, they wait where they were sent last
        return;
    }
    const bool cStands = !cIsNew && aNow - aFighter.MovedAt > kStands;
    if (!cIsNew && !cStands && cStop == aFighter.Goal)
        return;
    if (cStands)
    {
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
        if (aFighter.Stuck >= 3 && ToNearestPlayer(apActor->position) > kUnseen && ToNearestPlayer(spot) > kUnseen)
        {
            if (TESObjectCELL* pCell = CellAt(PlayerCharacter::Get()->GetWorldSpace(), spot); pCell && pCell->IsAttached())
                apActor->MoveTo(pCell, spot);
        }
    }
    aFighter.MovedAt = aNow;
    aFighter.LastX = apActor->position.x;
    aFighter.LastY = apActor->position.y;
    if (!PlaceStop(aColumn, cStop))
        return; // not loaded yet, the last one is still ahead of them or the game asks again in a moment
    aFighter.Goal = cStop;
    if (const auto* pGoals = Find<TESFaction>(kGoals))
        apActor->SetFactionRank(pGoals, static_cast<int8_t>(kFirstWalkRank + (&aColumn - m_columns) * aColumn.Stops.size() + cStop % aColumn.Stops.size()));
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

void BattleService::March(Actor* apActor, Fighter& aFighter, Role aRole, Clock::time_point aNow) noexcept
{
    if (Column* pColumn = ColumnOf(apActor))
        WalkRoad(apActor, aFighter, *pColumn, aNow);
    if (!m_isOn)
        return;
    const auto& goals = BattleGround::All()[m_battle.City].Goals;
    const bool cHolds = (aRole == Role::kDefender) != m_battle.AreWeAttacking; // whose city it is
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
    const auto& yard = BattleGround::All()[m_battle.City].Yard;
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
    ++aFighter.Stuck;
    spdlog::info("Battle: {:X} stands at {:.0f} {:.0f} {:.0f}, wants to go to {}, {}. time", apActor->formID, apActor->position.x, apActor->position.y, apActor->position.z, aFighter.Goal, aFighter.Stuck);
    // Far off the game may find no way at all: by the road then, leg by leg
    if (aFighter.Leg < 0 && Flat(cGoal, apActor->position) > 2500.f && cWalkTo(NextLeg(apActor->position, cGoal)))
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
        for (const auto& point : BattleGround::All()[m_battle.City].Walls)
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
        const NiPoint3 cSpot = spots.empty() ? NiPoint3{} : spots[Mixed(apActor->formID) % spots.size()];
        if (TESObjectCELL* pCell = spots.empty() ? nullptr : CellAt(pWorld, cSpot))
        {
            spdlog::info("Battle: {:X} goes on from {:.0f} {:.0f}", apActor->formID, cSpot.x, cSpot.y);
            apActor->MoveTo(pCell, cSpot);
            aFighter.Stuck = 0;
            SendTo(apActor, aFighter, cHolds ? aFighter.Goal : Reachable(goals, FirstGoal(goals, cSpot), goals.size(), aFighter.IsStorm), aNow);
            return;
        }
    }
    SendTo(apActor, aFighter, !cHolds && aFighter.Stuck >= 2 ? Reachable(goals, NextGoal(aFighter.Goal, apActor->formID + aFighter.Stuck, goals.size(), aFighter.IsStorm && aFighter.Stuck < 4), aFighter.Goal, aFighter.IsStorm && aFighter.Stuck < 4) : aFighter.Goal, aNow);
}

// ---- The people ------------------------------------------------------------------------------------------------------------

void BattleService::UpdatePeople(Clock::time_point aNow) noexcept
{
    const BattleGround& ground = BattleGround::All()[m_battle.City];
    TESQuest* pQuest = Find<TESQuest>(kQuest);
    if (m_battle.AreWeAttacking || !pQuest || !m_isMarked)
        return;
    const uint32_t cCityWorld = m_world.GetModSystem().GetGameId(m_battle.CityWorld);
    for (size_t i = 0; i < ground.People.size() && i < m_battle.People.size() && i < m_people.size() && i < pQuest->aliases.length; ++i)
    {
        const uint8_t cFate = m_battle.People[i];
        if (cFate != kRunning && cFate != kSaved)
            continue;
        const auto& person = ground.People[i];
        Dweller& dweller = m_people[i];
        Actor* pActor = Cast<Actor>(TESForm::GetById(person.Id));
        if (!pActor || pActor->IsDead() || pActor->IsDisabled())
            continue;
        const TESObjectCELL* pCell = pActor->parentCell;
        const bool cIsIndoors = !pActor->GetWorldSpace(), cIsInside = pCell && pCell->formID == ground.Inside.CellId, cIsHere = pActor->GetNiNode() != nullptr;

        if (cFate == kSaved)
        {
            // The last steps through the door, and they stay in there until it's over: in every game, or the one that
            // doesn't run them has its own idea of where they are and sends them out again, fifteen times over (27/12)
            if (!std::exchange(dweller.HasRole, true))
                Call("ReferenceAlias", "ForceRefTo", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[i]), static_cast<TESObjectREFR*>(pActor));
            const bool cIsMine = cIsHere ? IsOwn(person.Id) : !IsRunElsewhere(person.Id);
            if (!cIsInside && cIsMine && aNow >= dweller.NextIn && dweller.TakenIn < 10)
            {
                if (auto* pInside = Cast<TESObjectCELL>(TESForm::GetById(ground.Inside.CellId)))
                {
                    NiPoint3 at = ToPoint(ground.Inside.At);
                    at.x += static_cast<float>(static_cast<int>(i % 6) * 70 - 175);
                    at.y += static_cast<float>(static_cast<int>(i / 6) * 70);
                    pActor->MoveTo(pInside, at);
                    dweller.NextIn = aNow + 5s * (1 << std::min(dweller.TakenIn, 5u)); // Vignar was sent in every 5 seconds (13:45, 28/12)
                    spdlog::info("Battle: {:X} is safe, {}. time, here {}", person.Id, ++dweller.TakenIn, cIsHere);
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
                s_ledOut[person.Id] = aNow;
                pActor->MoveTo(pStreet, cDoor);
                spdlog::info("Battle: {:X} comes out at {:.0f} {:.0f} {:.0f}, {}. time", person.Id, cDoor.x, cDoor.y, cDoor.z, dweller.TakenOut);
            }
            continue;
        }

        if (!cIsHere || !IsOwn(person.Id))
        {
            dweller.HasRole = dweller.HasRole && cIsHere; // whoever comes back here gets the way again
            continue;
        }
        if (!dweller.HasRole)
        {
            dweller.HasRole = true;
            Call("ReferenceAlias", "ForceRefTo", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[i]), static_cast<TESObjectREFR*>(pActor));
            Call<Actor>("Actor", "EvaluatePackage", pActor);
            spdlog::info("Battle: {:X} runs for it", person.Id);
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
            spdlog::info("Battle: {:X} should run and stands at {:.0f} {:.0f} {:.0f}, {}. time, in a fight {}", person.Id, pActor->position.x, pActor->position.y, pActor->position.z, dweller.Stood, pActor->IsInCombat());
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
    const BattleGround& ground = BattleGround::All()[m_battle.City];
    if (!m_endedAt || aNow - *m_endedAt < kComeOut || m_battle.AreWeAttacking)
        return;
    auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_battle.CityWorld)));
    for (size_t i = 0; pWorld && i < ground.People.size() && i < m_people.size(); ++i)
    {
        const auto& person = ground.People[i];
        Actor* pActor = Cast<Actor>(TESForm::GetById(person.Id));
        if (i >= m_battle.People.size() || m_battle.People[i] == kDead || m_battle.People[i] == kAway)
            continue;
        if (m_people[i].IsHome || !pActor || pActor->IsDead() || pActor->IsDisabled())
            continue;
        if (!pActor->parentCell || pActor->parentCell->formID != ground.Inside.CellId || pActor->GetNiNode() || IsRunElsewhere(person.Id))
            continue;
        const NiPoint3 cDoor = ToPoint(person.Door);
        if (TESObjectCELL* pStreet = CellAt(pWorld, cDoor))
        {
            m_people[i].IsHome = true;
            pActor->MoveTo(pStreet, cDoor);
            spdlog::info("Battle: {:X} goes home", person.Id);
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
constexpr float kFlagTop = 400.f, kFlagLow = 200.f, kSeesPost = 12000.f, kReadsFlag = 3000.f;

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
} // namespace

void BattleService::TakeFlagsAway() noexcept
{
    for (const auto& [_, shown] : std::exchange(m_shown, {}))
    {
        Take(shown.Post);
        Take(shown.Cloth);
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
        for (const NotifyBattle::Flag& flag : m_flags)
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
            TESForm* pPost = TESForm::GetById(kFlagPost);
            // The first half of the way the old one comes down, in the second the new one goes up
            const bool cIsRaised = flag.Raises != 255 && flag.Up >= 50;
            const uint8_t cSide = cIsRaised || flag.Side == 255 ? flag.Raises : flag.Side;
            float height = kFlagTop;
            if (flag.Raises != 255 && flag.Up > 0)
                height = cIsRaised ? kFlagLow + (kFlagTop - kFlagLow) * (flag.Up - 50) / 50.f : kFlagTop - (kFlagTop - kFlagLow) * flag.Up / 50.f;
            FlagShown& shown = m_shown[cKey];
            shown.At = at;
            if (!StillThere(shown.Post, pPost))
            {
                // What an earlier visit left in a save goes first
                for (TESObjectREFR* pOld : pCell->GetRefsByFormTypes({static_cast<FormType>(34), static_cast<FormType>(36)})) // statics, movable or not
                {
                    if (pOld && pOld->IsTemporary() && Flat(pOld->position, at) < 40.f && (pOld->baseForm == pPost || IsCloth(pOld->baseForm)))
                        Take(pOld->formID);
                }
                const TESObjectREFR* pRef = PutAt(pCell, pPost, at);
                shown.Post = pRef ? pRef->formID : 0;
                spdlog::info("Battle: a flag post at place {}, flag {} ({:X})", flag.Place, flag.Index, shown.Post);
                Take(std::exchange(shown.Cloth, 0));
            }
            TESForm* pCloth = ClothOf(cSide);
            NiPoint3 hangs = at;
            hangs.z += height - (cSide < std::size(kCloths) ? kCloths[cSide].Drop : 0.f);
            TESObjectREFR* pShown = StillThere(shown.Cloth, pCloth);
            if (!pShown || shown.Side != cSide)
            {
                Take(std::exchange(shown.Cloth, 0));
                const TESObjectREFR* pRef = PutAt(pCell, pCloth, hangs);
                shown.Cloth = pRef ? pRef->formID : 0;
                shown.Side = cSide;
                shown.Height = height;
                spdlog::info("Battle: flag {} of place {} shows side {} ({:X})", flag.Index, flag.Place, cSide, shown.Cloth);
            }
            else if (std::abs(shown.Height - height) > 3.f)
            {
                pShown->MoveTo(pCell, hangs);
                shown.Height = height;
            }
            if (Flat(at, pPlayer->position) < kReadsFlag)
            {
                NiPoint3 over = at;
                over.z += kFlagTop + 60.f;
                const bool cIsTaken = flag.Raises != 255 && flag.Up > 0;
                labels.push_back({over, flag.Side, cIsTaken ? flag.Raises : uint8_t{0xFF}, flag.Up, static_cast<char>('A' + flag.Index % 26)});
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
        Take(it->second.Post);
        Take(it->second.Cloth);
        it = m_shown.erase(it);
    }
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
    const uint8_t cOwns = m_battle.City < m_battle.Owners.size() ? m_battle.Owners[m_battle.City] : BattleGround::All()[m_battle.City].Side;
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
    const uint8_t cOwns = m_battle.City < m_battle.Owners.size() ? m_battle.Owners[m_battle.City] : BattleGround::All()[m_battle.City].Side;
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

// What a commander says, for whoever stands close enough to hear it
void BattleService::Command(Actor* apCommander, Commander& aCommander, const std::string& acText, Clock::time_point aNow) noexcept
{
    if (aCommander.Said == acText || aNow < m_nextWord || Flat(apCommander->position, PlayerCharacter::Get()->position) > 2500.f)
        return;
    aCommander.Said = acText;
    m_nextWord = aNow + 4s;
    NotifyChatMessageBroadcast line{};
    line.MessageType = kSystemMessage;
    const std::string cName = SaidName(apCommander);
    line.PlayerName = cName.empty() ? "Commander" : cName.c_str();
    line.ChatMessage = acText.c_str();
    m_pDispatcher->trigger(line);
    spdlog::info("Battle: {:X} tells his people: {}", apCommander->formID, acText);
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
            Command(leader.pActor, m_commanders[leader.pActor->formID], "Your commander is down. You're with me now!", aNow);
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
                if (cMine == m_squad.end())
                    continue;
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
                Command(giver.pActor, m_commanders[cGiver], "We share our men. You there, go with him!", aNow);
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
            Command(pLeader, commander, "Get their commander!", aNow);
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
            Command(pLeader, commander, (cHolds ? "Hold " : "Take ") + cPoint + "!", aNow);
            continue;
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
            Command(pLeader, commander, cStands ? "Form up!" : "Move out!", aNow);
    }
}

// ---- On the screen ---------------------------------------------------------------------------------------------------------

void BattleService::UpdateSigns() noexcept
{
    const BattleGround& ground = BattleGround::All()[m_battle.City];
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    std::vector<Sign> signs;
    for (size_t i = 0; i < ground.People.size() && i < m_battle.People.size(); ++i)
    {
        if (m_battle.People[i] != kRunning && m_battle.People[i] != kHome)
            continue;
        Actor* pActor = Cast<Actor>(TESForm::GetById(ground.People[i].Id));
        if (!pActor || pActor->IsDead() || !pActor->GetNiNode() || pActor->GetWorldSpace() != pPlayer->GetWorldSpace() || !pActor->GetWorldSpace() || Flat(pActor->position, pPlayer->position) > 6000.f)
            continue;
        NiPoint3 at = pActor->position;
        at.z += ground.People[i].IsChild ? 120.f : 155.f;
        signs.push_back({at, ground.People[i].IsChild});
    }
    std::scoped_lock _(m_drawLock);
    m_board.Signs = std::move(signs);
}

void BattleService::OnDraw() noexcept
{
    std::scoped_lock _(m_drawLock);
    if (!m_board.IsShown && m_flagLabels.empty() && s_extra.Coming.empty() && s_party.empty())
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
        BattleBoard::DrawCapture(*pDrawList, cSize.x * screen.x, cSize.y * (1.f - screen.y), cSize.y / 720.f, label.Side, label.Raises, label.Up, label.Letter);
    }
    if (!s_party.empty()) // the platoon: name, health and kills of each
    {
        const float cLine = cUnit * 1.4f, cWide = cUnit * 14.f, cLeft = cSize.x * 0.012f;
        float y = cSize.y * 0.26f;
        pDrawList->AddRectFilled(ImVec2(cLeft - 6.f, y - 6.f), ImVec2(cLeft + cWide + 6.f, y + cLine * static_cast<float>(s_party.size() + 1) + 4.f), IM_COL32(0, 0, 0, 120), 4.f);
        const std::string cHead = "Your platoon (" + std::to_string(s_party.size()) + ")";
        pDrawList->AddText(ImGui::GetFont(), cUnit, ImVec2(cLeft, y), IM_COL32(255, 225, 150, 240), cHead.c_str());
        for (const PartyLine& line : s_party)
        {
            y += cLine;
            pDrawList->AddText(ImGui::GetFont(), cUnit * 0.85f, ImVec2(cLeft, y), IM_COL32(255, 255, 255, 230), line.Name.c_str());
            const std::string cKills = std::to_string(line.Kills) + " kills";
            pDrawList->AddText(ImGui::GetFont(), cUnit * 0.85f, ImVec2(cLeft + cWide - cUnit * 3.f, y), IM_COL32(220, 220, 220, 230), cKills.c_str());
            pDrawList->AddRectFilled(ImVec2(cLeft, y + cUnit * 0.95f), ImVec2(cLeft + cWide, y + cUnit * 1.15f), IM_COL32(60, 0, 0, 200));
            pDrawList->AddRectFilled(ImVec2(cLeft, y + cUnit * 0.95f), ImVec2(cLeft + cWide * line.Health, y + cUnit * 1.15f), IM_COL32(200, 40, 40, 235));
        }
    }
    m_board.Draw(*pDrawList, cSize.x, cSize.y, s_extra);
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
