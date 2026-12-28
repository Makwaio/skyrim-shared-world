#include <TiltedOnlinePCH.h>

#include <Services/BattleService.h>
#include <Services/CharacterService.h>
#include <Services/ImguiService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>
#include <Services/WorldActorsService.h>

#include <Events/ActorRemovedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Messages/RequestBattle.h>
#include <Structs/BattleGround.h>
#include <Structs/GridCellCoords.h>

#include <Forms/TESFaction.h>
#include <Forms/TESGlobal.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/Skyrim/Interface/Menus/HUDMenuUtils.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <random>

namespace
{
using Clock = std::chrono::steady_clock;

const char* const kPlugin = "TogetherBattles.esp"; // tools/battles/plugin.py, the numbers are from there
constexpr uint32_t kRaiders = 0x800, kDefenders = 0x801, kGoals = 0x802, kHolders = 0x803, kSoldiers = 0x804, kGarrison = 0x805;
constexpr uint32_t kFirstMark = 0x861, kShelterMark = 0x869, kRefugeMark = 0x86A, kQuest = 0x870, kExile = 0x8A8, kReady = 0x8A0, kHeld = 0x8A1;
constexpr uint32_t kLineImperials = 0x881, kLineArgonians = 0x882, kLineAttack = 0x885, kLineStormcloaks = 0x887, kLineOwnMen = 0x888, kLineLegion = 0x889;
constexpr uint32_t kIsPerson = 0x13794; // keyword
constexpr uint32_t kIsJarl = 0x50920;   // faction

// Battle::State and Battle::Fate of the server
enum State : uint8_t { kIdle, kCalled, kFight, kWon, kLost, kLeft };
enum Fate : uint8_t { kHome, kRunning, kSaved, kDead, kAway };

constexpr auto kStep = 500ms;
constexpr float kSees = 2200.f, kHearsPlayer = 3000.f, kStorey = 500.f; // how far they go for somebody by themselves
constexpr float kThere = 600.f;                                         // at a goal
constexpr auto kLooksAround = 5s;
constexpr auto kStands = 12s; // not a step in this time: stuck
constexpr float kAStep = 80.f;
constexpr auto kHuntAgain = 3s;
constexpr size_t kMostHunts = 12; // in one step, each of them costs the game something
constexpr float kInFight = 900.f;  // closer than this they can do something
constexpr auto kGivesUp = 25s, kStaysCalm = 20s, kLeftAlone = 40s;
constexpr size_t kMostOnPlayer = 10; // of the raiders one game runs, the others take the city
constexpr size_t kMostOnSafe = 2;    // the same for somebody they can't kill who fights them, such as a player's follower. Nobody for the others
constexpr size_t kMostBodies = 20;
constexpr auto kBodyStays = 15s, kFieldStays = 90s;
constexpr float kUnseen = 3500.f;
constexpr float kNearTheCity = 3000.f; // from one of its goals
constexpr float kTooDeep = 1750.f;     // so far below or above the player the game lets nobody walk
constexpr auto kResultStays = 25s;
constexpr auto kComeOut = 20s; // the people, after the battle
constexpr auto kFramesEvery = 5s, kTownEvery = 3s;
constexpr float kFar = 1500.f; // from a player: a guard can be gone from there

// Read by the other services
bool s_isRaid = false, s_canChildrenDie = false;
std::set<uint32_t> s_hunted;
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

// From the gate through the market or along the walls up to the stairs of Dragonsreach (see BattleGround::Goals), then anywhere
size_t NextGoal(size_t aGoal, uint32_t aFormId, size_t aCount) noexcept
{
    const uint32_t cMixed = Mixed(aFormId);
    if (aGoal == 0)
    {
        constexpr size_t cFirst[] = {1, 1, 2, 3, 5};
        return std::min(cFirst[cMixed % std::size(cFirst)], aCount - 1);
    }
    if (aGoal <= 3)
        return std::min<size_t>(cMixed & 0x100 ? 4 : 6, aCount - 1);
    if (aGoal < 7)
        return aCount - 1;
    // Most of them hold the top, that's how the city is taken. The others look for whoever is left
    return Dice(3) ? aCount - 1 : 1 + Dice(aCount - 1);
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

const char* NameOf(uint8_t aKind) noexcept
{
    return aKind == NotifyBattle::kArgonians ? "Argonian raiders" : aKind == NotifyBattle::kStormcloaks ? "Stormcloaks" : aKind == NotifyBattle::kWhiterun ? "Whiterun's men" : "the Legion";
}

const char* SideName(uint8_t aFrom) noexcept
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

// ---- The Jarl --------------------------------------------------------------------------------------------------------------

void BattleService::OnLine(uint32_t aLineId) noexcept
{
    // The first city is Whiterun, the second one Windhelm
    struct Wish
    {
        uint32_t Line;
        uint8_t What, City, Kind;
    };
    constexpr Wish cWishes[] = {
        {kLineImperials, RequestBattle::kDefend, 0, NotifyBattle::kImperials},   {kLineArgonians, RequestBattle::kDefend, 0, NotifyBattle::kArgonians}, {kLineAttack, RequestBattle::kAttack, 1, NotifyBattle::kWhiterun},
        {kLineStormcloaks, RequestBattle::kAttack, 0, NotifyBattle::kStormcloaks}, {kLineOwnMen, RequestBattle::kAttack, 0, NotifyBattle::kWhiterun},     {kLineLegion, RequestBattle::kAttack, 0, NotifyBattle::kImperials},
    };
    const auto pWish = std::find_if(std::begin(cWishes), std::end(cWishes), [&](const Wish& acWish) { return aLineId && aLineId == FormOf(acWish.Line); });
    if (pWish == std::end(cWishes))
        return;
    World& world = World::Get();
    RequestBattle request{};
    request.What = pWish->What;
    request.City = pWish->City;
    request.Kind = pWish->Kind;
    const uint32_t cWorldId = WorldOf(BattleGround::All()[request.City]);
    world.GetModSystem().GetServerModId(cWorldId, request.CityWorld);
    spdlog::info("Battle: the Jarl calls for it, the city is in {:X}", cWorldId);
    world.GetTransport().Send(request);
}

// ---- What the server says --------------------------------------------------------------------------------------------------

void BattleService::OnBattle(const NotifyBattle& acMessage) noexcept
{
    const auto cNow = Clock::now();
    m_heardAt = cNow;
    if (acMessage.City >= BattleGround::All().size())
        return;
    const uint8_t cBefore = m_battle.State;
    if (acMessage.Holder && !std::exchange(m_hasHeard, true))
        m_world.GetOverlayService().SendSystemMessage(fmt::format("{} is held by {}. {}", BattleGround::All()[0].cpName, NameOf(acMessage.Holder - 1), acMessage.DoesJarlStay ? "Ask the Jarl to take it back." : fmt::format("The Jarl has fled to {}. Ask him to take it back.", BattleGround::All()[0].cpRefuge)));
    m_hasHeard = true;
    m_battle = acMessage;
    const bool cIsOn = acMessage.State == kCalled || acMessage.State == kFight;
    if (cIsOn && !m_isOn)
        Begin();
    m_isOn = cIsOn;
    if (!cIsOn && acMessage.State != kIdle && (cBefore == kCalled || cBefore == kFight))
        End();

    // They can be asked again as soon as it's over
    if (auto* pReady = Find<TESGlobal>(kReady))
        pReady->f = cIsOn ? 0.f : 1.f;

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

    std::scoped_lock _(m_drawLock);
    const auto cCount = [&](uint8_t aFate) { return static_cast<uint32_t>(std::count(acMessage.People.begin(), acMessage.People.end(), aFate)); };
    m_board.IsShown = cIsOn || (m_endedAt && cNow - *m_endedAt < kResultStays);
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
    m_board.Enemies = acMessage.Kind == NotifyBattle::kImperials ? "Imperials" : acMessage.Kind == NotifyBattle::kArgonians ? "Argonians" : "Stormcloaks";
    m_board.Allies = acMessage.Ally == NotifyBattle::kStormcloaks ? "Stormcloaks" : acMessage.Ally == NotifyBattle::kImperials ? "legionaries" : "of your soldiers";
    m_board.Taking = acMessage.AreWeAttacking ? fmt::format("You are taking {}", ground.cpTop) : fmt::format("They are taking {}", ground.cpTop);
    const bool cIsOurs = acMessage.City == 0; // the players live there
    if (acMessage.AreWeAttacking)
    {
        if (cIsOn)
        {
            m_board.Title = cIsOurs ? fmt::format("Take {} back", ground.cpName) : fmt::format("The battle for {}", ground.cpName);
            m_board.Detail = acMessage.State == kCalled ? fmt::format("{} are gathering outside, in {}. Go there!", Big(acMessage.Ally == NotifyBattle::kImperials ? "legionaries" : NameOf(acMessage.Ally)), SideName(acMessage.From)) : fmt::format("Take the city, all the way up to {}", ground.cpTop);
        }
        else if (acMessage.State != kIdle)
        {
            m_board.Title = acMessage.State != kWon ? fmt::format("The attack on {} has failed", ground.cpName) : cIsOurs ? fmt::format("{} is free", ground.cpName) : fmt::format("{} has fallen", ground.cpName);
            m_board.Detail = acMessage.Gold ? fmt::format("The Jarl gives you {} gold", acMessage.Gold) : std::string();
        }
    }
    else if (cIsOn)
    {
        m_board.Title = fmt::format("{} is under attack", ground.cpName);
        m_board.Detail = acMessage.State == kCalled ? fmt::format("{} {} coming from {}. Get the people up to {}!", Big(NameOf(acMessage.Kind)), acMessage.Kind == NotifyBattle::kArgonians ? "are" : "is", SideName(acMessage.From), ground.cpTop) : fmt::format("Keep the people alive until they reach {}, and hold it", ground.cpTop);
    }
    else if (acMessage.State != kIdle)
    {
        m_board.Title = acMessage.State == kWon ? fmt::format("{} stands", ground.cpName) : acMessage.State == kLost ? fmt::format("{} is lost", ground.cpName) : fmt::format("Nobody was left to fight for {}", ground.cpName);
        m_board.Detail = acMessage.Gold ? fmt::format("The Jarl gives you {} gold", acMessage.Gold) : !acMessage.Holder ? std::string() : acMessage.DoesJarlStay ? fmt::format("{} hold it now. Ask the Jarl to take it back", Big(m_board.Enemies)) : fmt::format("The Jarl flees to {}. Ask him to take it back", ground.cpRefuge);
    }
}

void BattleService::Begin() noexcept
{
    spdlog::info("Battle: it begins, {} attackers, host {}", m_battle.Attackers, m_battle.IsHost);
    m_endedAt.reset();
    m_isMarked = false;
    m_fighters.clear();
    m_roles.clear();
    m_people.assign(BattleGround::All()[m_battle.City].People.size(), {});
    s_ledOut.clear();
    m_frames = 0;
    m_framesSince = Clock::now();
    const char* cpCity = BattleGround::All()[m_battle.City].cpName;
    m_world.GetOverlayService().SendSystemMessage(m_battle.AreWeAttacking ? fmt::format("{} march on {}! They gather outside, in {}.", Big(m_battle.Ally == NotifyBattle::kImperials ? "legionaries" : NameOf(m_battle.Ally)), cpCity, SideName(m_battle.From))
                                                                                  : fmt::format("{} is under attack from {}! Get the people up to {}.", cpCity, SideName(m_battle.From), BattleGround::All()[m_battle.City].cpTop));
}

void BattleService::End() noexcept
{
    m_endedAt = Clock::now();
    const auto cCount = [&](uint8_t aFate) { return std::count(m_battle.People.begin(), m_battle.People.end(), aFate); };
    spdlog::info("Battle: it's over ({}), {} saved, {} dead", m_battle.State, cCount(kSaved), cCount(kDead));
    m_world.GetOverlayService().SendSystemMessage(m_battle.AreWeAttacking ? fmt::format("The battle is over: {}.", m_battle.State != kWon ? "the attack has failed" : m_battle.City == 0 ? "the city is free" : "the city has fallen") : fmt::format("The battle is over: {} people saved, {} dead.", cCount(kSaved), cCount(kDead)));
    FreePeople();
    s_ledOut.clear();
}

// Everybody goes back to their own life. The world remembers who is in the quest, so this is also for those another game or
// another day put in there
void BattleService::FreePeople() noexcept
{
    TESQuest* pQuest = Find<TESQuest>(kQuest);
    const BattleGround& home = BattleGround::All()[0];
    for (size_t i = 0; pQuest && i < home.People.size() && i < pQuest->aliases.length; ++i)
    {
        Call("ReferenceAlias", "Clear", static_cast<const BGSBaseAlias*>(pQuest->aliases.data[i]));
        const bool hadRole = i < m_people.size() && std::exchange(m_people[i].HasRole, false);
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(home.People[i].Id)); hadRole && pActor && pActor->GetNiNode() && !pActor->IsDead())
            Call<Actor>("Actor", "EvaluatePackage", pActor);
    }
    m_areFree = true;
}

void BattleService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    if (m_isOn)
        End();
    m_isOn = false;
    m_areFree = false;
    m_battle = {};
    m_hasHeard = false;
    m_endedAt.reset();
    m_fighters.clear();
    m_roles.clear();
    s_isRaid = false;
    s_hunted.clear();
    if (auto* pReady = Find<TESGlobal>(kReady))
        pReady->f = 0.f;
    std::scoped_lock _(m_drawLock);
    m_board = {};
}

void BattleService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    m_roles.erase(acEvent.FormId); // the number is used again for somebody else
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
    UpdateTown(cNow);
    if (!m_isOn && !m_areFree && m_hasHeard && m_transport.IsOnline() && PlayerCharacter::Get() && PlayerCharacter::Get()->parentCell && !SharedCharacter::IsLoadingScreenUp())
        FreePeople();
    if (!m_isOn && !m_endedAt)
        return;
    if (m_isOn && cNow - m_heardAt > 15s) // the server went away in the middle of it
    {
        spdlog::warn("Battle: nothing heard for a while, it's over here");
        m_isOn = s_isRaid = false;
        End();
    }
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || SharedCharacter::IsLoadingScreenUp() || !m_transport.IsOnline())
        return;

    if (m_isOn)
    {
        if (!m_isMarked)
            PlaceMarkers();
        UpdateFighters(cNow);
        UpdatePeople(cNow);
    }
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
    const BattleGround& home = BattleGround::All()[0];
    if ((!m_isOn && !m_battle.Holder) || !m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;
    if (!m_isOn && (!pPlayer->GetWorldSpace() || Flat(pPlayer->position, ToPoint(home.Middle)) > home.Reach))
        return;
    RequestBattle request{};
    request.What = RequestBattle::kFrames;
    request.City = m_isOn ? m_battle.City : 0;
    request.Kind = static_cast<uint8_t>(std::clamp(cFrames, 1.f, 255.f));
    if (!m_isOn)
        m_world.GetModSystem().GetServerModId(WorldOf(home), request.CityWorld);
    m_transport.Send(request);
}

// ---- A city that was lost --------------------------------------------------------------------------------------------------

bool BattleService::IsRunElsewhere(uint32_t aFormId) const noexcept
{
    const auto cView = m_world.view<FormIdComponent, RemoteComponent>();
    return std::any_of(cView.begin(), cView.end(), [&](auto aEntity) { return cView.template get<FormIdComponent>(aEntity).Id == aFormId; });
}

// Every game does this for itself, from what the server says. The number in kHeld is saved together with everything it
// changed, so a world from another day is put right as well
void BattleService::UpdateTown(Clock::time_point aNow) noexcept
{
    if (aNow < m_nextTown || !m_hasHeard || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextTown = aNow + kTownEvery;
    const BattleGround& ground = BattleGround::All()[0];
    auto* pHeld = Find<TESGlobal>(kHeld);
    if (!pHeld || ground.Garrisons.size() < 4)
        return;
    const float cHeld = m_battle.Holder;
    // The last ones of the raid are still there for a while
    if (cHeld != 0.f && m_endedAt && aNow - *m_endedAt < 20s)
        return;

    const auto cMark = [&](size_t aIndex) { return Cast<TESObjectREFR>(TESForm::GetById(ground.Garrisons[aIndex])); };
    if (cHeld != 0.f)
    {
        for (size_t i = 0; i < 4; ++i)
        {
            if (auto* pMark = cMark(i); pMark && !pMark->IsDisabled())
            {
                pMark->Disable();
                spdlog::info("Battle: the city's own guards are gone ({:X})", pMark->formID);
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
                spdlog::info("Battle: the city's own guards are back ({:X})", pMark->formID);
            }
        }
    }
    pHeld->f = cHeld;
    UpdateJarl(cHeld != 0.f && !m_battle.DoesJarlStay);
}

void BattleService::UpdateJarl(bool aHasFled) noexcept
{
    const BattleGround& ground = BattleGround::All()[0];
    TESQuest* pExile = Find<TESQuest>(kExile);
    auto* pRefuge = Cast<TESObjectCELL>(TESForm::GetById(ground.Refuge.CellId));
    auto* pJarls = Cast<TESFaction>(TESForm::GetById(kIsJarl));
    if (!pExile || !pRefuge || !pJarls)
        return;
    Actor* pJarl = nullptr;
    for (const uint32_t cId : ground.Jarls)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(cId));
        if (pActor && !pJarl && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, pActor, pJarls))
            pJarl = pActor;
    }
    if (!pJarl || pJarl->IsDead())
        return;
    const bool cIsThere = pJarl->parentCell == pRefuge;
    // In front of players he walks, wherever nobody sees him he's there at once
    const bool cIsSeen = pJarl->GetNiNode() != nullptr || IsRunElsewhere(pJarl->formID);
    if (aHasFled)
    {
        if (!m_isJarlSent)
        {
            if (pExile->IsStopped())
            {
                bool isStarted = false;
                pExile->EnsureQuestStarted(isStarted, true);
            }
            if (!pExile->aliases.length)
                return;
            if (const auto* pMark = Find<TESObjectREFR>(kRefugeMark))
                pMark->MoveTo(pRefuge, ToPoint(ground.Refuge.At));
            Call("ReferenceAlias", "ForceRefTo", static_cast<const BGSBaseAlias*>(pExile->aliases.data[0]), static_cast<TESObjectREFR*>(pJarl));
            m_isJarlSent = true;
            if (pJarl->GetNiNode())
                Call<Actor>("Actor", "EvaluatePackage", pJarl);
            spdlog::info("Battle: the Jarl {:X} flees, seen {}", pJarl->formID, cIsSeen);
        }
        if (!cIsThere && !cIsSeen)
            pJarl->MoveTo(pRefuge, ToPoint(ground.Refuge.At));
        return;
    }
    if (std::exchange(m_isJarlSent, false) || cIsThere)
    {
        if (pExile->aliases.length)
            Call("ReferenceAlias", "Clear", static_cast<const BGSBaseAlias*>(pExile->aliases.data[0]));
        if (cIsThere && !cIsSeen)
        {
            pJarl->MoveHome();
            spdlog::info("Battle: the Jarl {:X} is home again", pJarl->formID);
        }
        else if (pJarl->GetNiNode())
            Call<Actor>("Actor", "EvaluatePackage", pJarl);
    }
}

// Where the soldiers and the people go: their packages follow these markers
void BattleService::PlaceMarkers() noexcept
{
    const BattleGround& ground = BattleGround::All()[m_battle.City];
    auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_battle.CityWorld)));
    auto* pInside = Cast<TESObjectCELL>(TESForm::GetById(ground.Inside.CellId));
    TESQuest* pQuest = Find<TESQuest>(kQuest);
    const bool cHasShelter = ground.Inside.CellId != 0; // nobody has to be saved in a city we attack
    if (!pWorld || !pQuest || (cHasShelter && !pInside))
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
    if (const auto* pMark = Find<TESObjectREFR>(kShelterMark); pMark && cHasShelter)
        pMark->MoveTo(pInside, ToPoint(ground.Inside.At));
    m_isMarked = true;
    spdlog::info("Battle: {} goals set in {:X}", ground.Goals.size(), pWorld->formID);
}

BattleService::Role BattleService::RoleOf(Actor* apActor) noexcept
{
    if (const auto it = m_roles.find(apActor->formID); it != m_roles.end())
        return it->second;
    Role role = Role::kNobody;
    auto* pExtension = apActor->GetExtension();
    const auto cIsIn = [&](uint32_t aFaction) {
        auto* pFaction = Find<TESFaction>(aFaction);
        return pFaction && Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, pFaction);
    };
    TESForm* pPerson = TESForm::GetById(kIsPerson);
    if (pExtension && pExtension->IsPlayer())
        return Role::kPlayer; // not kept: the number can become a player's body later
    if (cIsIn(kRaiders) || cIsIn(kHolders) || cIsIn(kGarrison))
        role = Role::kRaider;
    else if (cIsIn(kDefenders) || cIsIn(kSoldiers))
        role = Role::kDefender;
    else if (!s_canChildrenDie && Ask<bool, Actor>("Actor", "IsChild", false, apActor))
        role = Role::kNobody; // nobody goes for them
    else if (pPerson && Ask<bool, TESForm>("Form", "HasKeyword", false, static_cast<const TESForm*>(apActor), pPerson))
        role = Role::kPerson;
    // A copy from another game gets its factions a moment after its body, until then it only looks like one of the people
    if (apActor->formID < 0xFF000000 || role == Role::kRaider || role == Role::kDefender)
        m_roles.emplace(apActor->formID, role);
    return role;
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
    std::set<uint32_t> ownIds;
    for (const auto entity : m_world.view<FormIdComponent, LocalComponent>())
        ownIds.insert(m_world.get<FormIdComponent>(entity).Id);

    prey.push_back({PlayerCharacter::Get(), Role::kPlayer});
    ForEachNear([&](Actor* apActor) {
        const Role cRole = RoleOf(apActor);
        const bool cIsFighter = cRole == Role::kRaider || cRole == Role::kDefender;
        if (cIsFighter && ownIds.count(apActor->formID))
        {
            Fighter& fighter = m_fighters[apActor->formID];
            if (apActor->IsDead())
            {
                if (!fighter.DiedAt)
                    fighter.DiedAt = aNow;
                return;
            }
            own.emplace_back(apActor, cRole);
        }
        if (cRole == Role::kNobody || apActor->IsDead())
            return;
        if (cRole == Role::kPerson && !s_isRaid)
            return; // whoever holds a city leaves its people alone
        (cRole == Role::kRaider ? raiders : prey).push_back({apActor, cRole});
    });

    // The nearest few are enough for one player, and fewer for somebody who can't die
    struct Chase
    {
        size_t Most;
        bool IsSafe;
        std::vector<std::pair<float, uint32_t>> Who;
    };
    std::map<uint32_t, Chase> after;
    std::set<uint32_t> spare;
    for (const Near& other : prey)
    {
        if (s_isRaid && (other.Is == Role::kPlayer || (other.Is == Role::kPerson && !s_hunted.count(other.pActor->formID))))
        {
            const bool cIsPlayer = other.Is == Role::kPlayer;
            after.insert({other.pActor->formID, Chase{cIsPlayer ? kMostOnPlayer : other.pActor->IsInCombat() ? kMostOnSafe : 0, !cIsPlayer, {}}});
        }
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
            if (chase.IsSafe || chase.Who[i].first > kInFight)
                spare.insert(chase.Who[i].second);
        }
    }

    size_t hunts = 0;
    std::shuffle(own.begin(), own.end(), std::minstd_rand(static_cast<uint32_t>(aNow.time_since_epoch().count()))); // nobody waits forever for a turn
    for (const auto& [pActor, role] : own)
    {
        Fighter& fighter = m_fighters[pActor->formID];
        if (RiderService::StaysUp(pActor) && fighter.Stuck >= 2)
            m_world.ctx().at<RiderService>().GetOff(pActor->formID, "stuck on the way");
        if (RiderService::IsGettingOn(pActor)) // sent off once they're up
            continue;
        if (RiderService::IsRidingPast(pActor->formID)) // swings at whoever is beside the horse, that's all their fighting
        {
            March(pActor, fighter, role, aNow);
            continue;
        }
        const bool cIsCalm = aNow < fighter.CalmUntil;
        if (!cIsCalm && fighter.CalmUntil != Clock::time_point{})
        {
            pActor->SetActorValue(ActorValueInfo::kAggression, fighter.Temper);
            fighter.CalmUntil = {};
        }
        if (pActor->IsInCombat())
        {
            const Actor* pTarget = pActor->GetCombatTarget();
            if (pTarget && !pTarget->IsDead())
            {
                const bool cGetsOn = Flat(pTarget->position, pActor->position) < kInFight || std::hypot(pActor->position.x - fighter.FightX, pActor->position.y - fighter.FightY) > kAStep ||
                                     aNow - fighter.FightAt > kGivesUp * 2; // the first look at this fight
                if (cGetsOn)
                {
                    fighter.FightX = pActor->position.x;
                    fighter.FightY = pActor->position.y;
                    fighter.FightAt = aNow;
                }
                const bool cIsSpare = spare.count(pActor->formID) != 0;
                if (!cIsSpare && (cGetsOn || aNow - fighter.FightAt < kGivesUp))
                {
                    fighter.MovedAt = aNow;
                    fighter.Stuck = 0;
                    continue;
                }
                // Too far away to do anything and not a step closer in all that time. Without a temper they don't start again at
                // once, whoever hits them still gets it back
                if (!cIsSpare)
                {
                    spdlog::info("Battle: {:X} can't get to {:X}, goes on", pActor->formID, pTarget->formID);
                    m_outOfReach[pTarget->formID] = aNow + kLeftAlone;
                }
                if (!cIsCalm)
                    fighter.Temper = pActor->GetActorValue(ActorValueInfo::kAggression);
                fighter.CalmUntil = aNow + kStaysCalm;
                fighter.FightAt = aNow;
                pActor->SetActorValue(ActorValueInfo::kAggression, 0.f);
                pActor->StopCombat();
                SendTo(pActor, fighter, fighter.Goal, aNow);
                continue;
            }
        }
        if (!cIsCalm && aNow >= fighter.NextHunt && hunts < kMostHunts)
        {
            const Near* pBest = nullptr;
            float best = 1.f;
            const auto* pWorldSpace = pActor->GetWorldSpace();
            for (const Near& other : role == Role::kRaider ? prey : raiders)
            {
                if (std::abs(other.pActor->position.z - pActor->position.z) > kStorey || other.pActor->GetWorldSpace() != pWorldSpace)
                    continue;
                const auto cAfter = role == Role::kRaider ? after.find(other.pActor->formID) : after.end();
                if (cAfter != after.end() && cAfter->second.Who.size() >= cAfter->second.Most)
                    continue;
                // The nearest, and the people a little before the ones who fight back
                const float cReach = other.Is == Role::kPlayer ? kHearsPlayer : kSees;
                const auto cAlone = m_outOfReach.find(other.pActor->formID);
                if (cAlone != m_outOfReach.end() && aNow < cAlone->second && Flat(other.pActor->position, pActor->position) > kInFight)
                    continue;
                const float cAway = Flat(other.pActor->position, pActor->position) / cReach * (other.Is == Role::kPerson ? 0.8f : 1.f);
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
                pActor->StartCombat(pBest->pActor);
                if (const auto cAfter = after.find(pBest->pActor->formID); cAfter != after.end())
                    cAfter->second.Who.emplace_back(0.f, pActor->formID);
                continue;
            }
        }
        March(pActor, fighter, role, aNow);
    }
}

void BattleService::SendTo(Actor* apActor, Fighter& aFighter, size_t aGoal, Clock::time_point aNow) noexcept
{
    aFighter.Goal = aGoal;
    aFighter.ArrivedAt = {};
    aFighter.MovedAt = aNow;
    aFighter.LastX = apActor->position.x;
    aFighter.LastY = apActor->position.y;
    if (const auto* pGoals = Find<TESFaction>(kGoals))
        apActor->SetFactionRank(pGoals, static_cast<int8_t>(aGoal));
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

void BattleService::March(Actor* apActor, Fighter& aFighter, Role aRole, Clock::time_point aNow) noexcept
{
    const auto& goals = BattleGround::All()[m_battle.City].Goals;
    const bool cHolds = (aRole == Role::kDefender) != m_battle.AreWeAttacking; // whose city it is
    if (aFighter.MovedAt == Clock::time_point{}) // new here, or taken over from another player's game
    {
        if (apActor->GetActorValue(ActorValueInfo::kAggression) <= 0.f) // while the other game kept them calm
            apActor->SetActorValue(ActorValueInfo::kAggression, 1.f);
        const auto cAway = [&](size_t aGoal) { return Flat(ToPoint(goals[aGoal]), apActor->position); };
        size_t goal = 0;
        if (cHolds) // stays where it was put, near the closest one
        {
            for (size_t i = 1; i < goals.size(); ++i)
                goal = cAway(i) < cAway(goal) ? i : goal;
        }
        else
            goal = FirstGoal(goals, apActor->position);
        SendTo(apActor, aFighter, goal, aNow);
        return;
    }
    const NiPoint3 cGoal = ToPoint(goals[aFighter.Goal]);
    if (Flat(cGoal, apActor->position) < kThere)
    {
        aFighter.MovedAt = aNow;
        aFighter.Stuck = 0;
        if (cHolds)
            return;
        if (aFighter.ArrivedAt == Clock::time_point{})
            aFighter.ArrivedAt = aNow;
        else if (aNow - aFighter.ArrivedAt > kLooksAround)
            SendTo(apActor, aFighter, NextGoal(aFighter.Goal, apActor->formID, goals.size()), aNow);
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
    // Another way first. Whoever still can't get out goes on from the gate or the walls, where nobody is there to see it
    if (aFighter.Stuck >= 4 && ToNearestPlayer(apActor->position) > kUnseen)
    {
        std::vector<NiPoint3> spots{ToPoint(goals[0])};
        for (const auto& point : BattleGround::All()[m_battle.City].Walls)
            spots.push_back(ToPoint(point));
        const NiPoint3& cPlayer = PlayerCharacter::Get()->position;
        const auto cPlayerCell = GridCellCoords::CalculateGridCellCoords(cPlayer.x, cPlayer.y);
        std::erase_if(spots, [&](const NiPoint3& acAt) {
            const auto cCell = GridCellCoords::CalculateGridCellCoords(acAt.x, acAt.y);
            return ToNearestPlayer(acAt) < kUnseen || std::abs(acAt.z - cPlayer.z) > kTooDeep || std::abs(cCell.X - cPlayerCell.X) > 2 || std::abs(cCell.Y - cPlayerCell.Y) > 2;
        });
        auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(m_world.GetModSystem().GetGameId(m_battle.CityWorld)));
        const NiPoint3 cSpot = spots.empty() ? NiPoint3{} : spots[Mixed(apActor->formID) % spots.size()];
        if (TESObjectCELL* pCell = spots.empty() ? nullptr : CellAt(pWorld, cSpot))
        {
            spdlog::info("Battle: {:X} goes on from {:.0f} {:.0f}", apActor->formID, cSpot.x, cSpot.y);
            apActor->MoveTo(pCell, cSpot);
            aFighter.Stuck = 0;
            SendTo(apActor, aFighter, cHolds ? aFighter.Goal : FirstGoal(goals, cSpot), aNow);
            return;
        }
    }
    SendTo(apActor, aFighter, !cHolds && aFighter.Stuck >= 2 ? NextGoal(aFighter.Goal, apActor->formID + aFighter.Stuck, goals.size()) : aFighter.Goal, aNow);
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
                    dweller.NextIn = aNow + 5s;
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

// ---- Bodies, and whoever is left when it's over ----------------------------------------------------------------------------

void BattleService::ClearField(Clock::time_point aNow) noexcept
{
    std::vector<std::pair<Clock::time_point, uint32_t>> bodies;
    for (const auto& [formId, fighter] : m_fighters)
    {
        if (fighter.DiedAt)
            bodies.emplace_back(*fighter.DiedAt, formId);
    }
    std::sort(bodies.begin(), bodies.end());
    const bool cIsOver = !m_isOn;
    std::vector<uint32_t> gone;
    for (size_t i = 0; i < bodies.size() && gone.size() < 6; ++i)
    {
        const bool cAreTooMany = bodies.size() - i > kMostBodies;
        if (aNow - bodies[i].first > kBodyStays && (cAreTooMany || (cIsOver && aNow - *m_endedAt > kFieldStays)))
            gone.push_back(bodies[i].second);
    }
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
    std::string text = fmt::format("state {} attack {} host {} marked {}, held {} hold {} from {}, attackers {}/{}, defenders {}/{}\npeople", m_battle.State, m_battle.AreWeAttacking, m_battle.IsHost, m_isMarked, m_battle.Holder, m_battle.Hold, m_battle.From, m_battle.AttackersLeft, m_battle.Attackers, m_battle.DefendersLeft, m_battle.Defenders);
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
    if (!m_board.IsShown || SharedCharacter::IsMenuOpen("Loading Menu") || SharedCharacter::IsMenuOpen("MapMenu") || SharedCharacter::IsMenuOpen("InventoryMenu"))
        return;
    const ImVec2 cSize = ImGui::GetIO().DisplaySize;
    auto* pDrawList = ImGui::GetBackgroundDrawList();
    ImFont* pFont = ImGui::GetFont();
    const float cUnit = std::max(14.f, cSize.y / 60.f), cMiddle = cSize.x / 2.f;
    const auto cWrite = [&](float aSize, float aX, float aY, ImU32 aColor, const std::string& acText, bool aIsCentered) {
        const ImVec2 cText = pFont->CalcTextSizeA(aSize, FLT_MAX, 0.f, acText.c_str());
        const ImVec2 cAt(aIsCentered ? aX - cText.x / 2.f : aX, aY);
        pDrawList->AddText(pFont, aSize, ImVec2(cAt.x + 1.5f, cAt.y + 1.5f), IM_COL32(0, 0, 0, 220), acText.c_str());
        pDrawList->AddText(pFont, aSize, cAt, aColor, acText.c_str());
        return cText.x;
    };
    const float cWide = cUnit * 22.f;
    float y = cUnit * 4.2f; // under the compass
    pDrawList->AddRectFilled(ImVec2(cMiddle - cWide / 2.f - cUnit, y - cUnit * 0.5f), ImVec2(cMiddle + cWide / 2.f + cUnit, y + cUnit * (m_board.IsOver ? 5.f : m_board.Hold ? 8.4f : 6.6f)), IM_COL32(8, 8, 10, 130), cUnit * 0.3f);
    cWrite(cUnit * 1.5f, cMiddle, y, m_board.IsOver ? (m_board.IsWon ? IM_COL32(170, 225, 150, 255) : IM_COL32(230, 120, 100, 255)) : IM_COL32(240, 225, 190, 255), m_board.Title, true);
    y += cUnit * 1.9f;
    if (!m_board.IsOver)
    {
        const uint32_t cEnemies = m_board.AreWeAttacking ? m_board.Defenders : m_board.Attackers, cEnemiesLeft = m_board.AreWeAttacking ? m_board.DefendersLeft : m_board.AttackersLeft;
        const float cPart = cEnemies ? static_cast<float>(cEnemiesLeft) / static_cast<float>(cEnemies) : 0.f;
        pDrawList->AddRectFilled(ImVec2(cMiddle - cWide / 2.f, y), ImVec2(cMiddle + cWide / 2.f, y + cUnit * 0.7f), IM_COL32(40, 20, 20, 200));
        pDrawList->AddRectFilled(ImVec2(cMiddle - cWide / 2.f, y), ImVec2(cMiddle + cWide * (cPart - 0.5f), y + cUnit * 0.7f), IM_COL32(180, 45, 40, 230));
        y += cUnit * 0.95f;
        cWrite(cUnit, cMiddle, y, IM_COL32(235, 235, 235, 255), m_board.AreWeAttacking ? fmt::format("{} of {} {} left    {} of {} {}", m_board.DefendersLeft, m_board.Defenders, m_board.Enemies, m_board.AttackersLeft, m_board.Attackers, m_board.Allies) : fmt::format("{} of {} {} left    {} of {} guards standing", m_board.AttackersLeft, m_board.Attackers, m_board.Enemies, m_board.DefendersLeft, m_board.Defenders), true);
        y += cUnit * 1.3f;
        if (m_board.Hold)
        {
            // Full means the city is theirs, or ours
            const float cTaken = static_cast<float>(std::min(m_board.Hold, 100u)) / 100.f, cHalf = cWide * 0.3f;
            const ImU32 cColor = m_board.AreWeAttacking ? IM_COL32(110, 190, 100, 230) : IM_COL32(235, 140, 40, 230);
            pDrawList->AddRectFilled(ImVec2(cMiddle - cHalf, y), ImVec2(cMiddle + cHalf, y + cUnit * 0.4f), IM_COL32(40, 30, 20, 200));
            pDrawList->AddRectFilled(ImVec2(cMiddle - cHalf, y), ImVec2(cMiddle - cHalf + 2.f * cHalf * cTaken, y + cUnit * 0.4f), cColor);
            y += cUnit * 0.5f;
            cWrite(cUnit * 0.9f, cMiddle, y, cColor, fmt::format("{}: {} %", m_board.Taking, m_board.Hold), true);
            y += cUnit * 1.3f;
        }
    }
    if (!m_board.AreWeAttacking)
        cWrite(cUnit, cMiddle, y, IM_COL32(235, 235, 235, 255), m_board.Running && !m_board.IsOver ? fmt::format("People: {} safe, {} on their way, {} dead", m_board.Saved, m_board.Running, m_board.Dead) : fmt::format("People: {} saved, {} dead", m_board.Saved, m_board.Dead), true);
    y += cUnit * 1.3f;
    if (!m_board.Detail.empty())
        cWrite(cUnit * 0.9f, cMiddle, y, IM_COL32(200, 195, 180, 255), m_board.Detail, true);

    if (m_board.IsOver)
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
