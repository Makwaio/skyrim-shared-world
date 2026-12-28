#include <TiltedOnlinePCH.h>

#include <Services/DragonbornService.h>
#include <Services/NpcTalkService.h>
#include <Services/ModEffectService.h>
#include <Services/OwnNature.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/AddTargetEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/RemoveSpellEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyBlessing.h>
#include <Messages/NotifyHome.h>
#include <Messages/NotifyLetter.h>
#include <Messages/NotifyRemoveSpell.h>
#include <Messages/RequestSoul.h>

#include <Components/TESFullName.h>
#include <Combat/CombatController.h>
#include <Forms/SpellItem.h>
#include <Forms/TESWorldSpace.h>
#include <Structs/GridCellCoords.h>
#include <Magic/EffectItem.h>
#include <Magic/MagicTarget.h>
#include <Forms/BGSAction.h>
#include <Forms/TESCombatStyle.h>
#include <Forms/TESFaction.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESRace.h>
#include <Games/Animation/ActorMediator.h>
#include <Games/Animation/TESActionData.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Misc/ActorState.h>
#include <Misc/GameVM.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <random>
#include <set>

namespace
{
using Clock = std::chrono::steady_clock;

constexpr float kGoalMoved = 60.f;
constexpr uint32_t kSkyrim = 0x3C; // the land under the open sky
constexpr float kThingSeen = 7000.f, kThingGone = 10000.f;
constexpr float kLost = 6000.f; // further than this from where he should be: put there

const char* const kPlugin = "TogetherDragonborn.esp";
constexpr uint32_t kFirstBook = 0x840; // in TogetherDragonbornHome.esp, below it are the letters of the other plugin
constexpr uint32_t kFirstWings = 0x844; // the visual effects of plugin.py: at rest, opening, beating, gliding
enum { kRest, kOpen, kBeat, kGlide };
constexpr uint32_t kHaloShown = 0x849;
// White with red eyes in his seven days, the same with his own eyes on the last of them, nothing on him any more. And the light that falls around him, a softer one at the end
constexpr uint32_t kGloryShown[]{0, 0x8E2, 0x8E7, 0}, kShining = 0x8E5, kGlimmering = 0x8EA;
enum GloryStage
{
    kNoGlory,
    kFullGlory,
    kMildGlory,
    kLastGlory,
};
constexpr float kOpens = 0.7f; // seconds

constexpr uint32_t kIsAnimal = 0x13798, kIsPerson = 0x13794, kIsGiant = 0x10E984; // keywords
constexpr uint32_t kGreatHealing = 0xB62EE;

// How he fights. The first of two is the man, the second the angel
constexpr uint32_t kStyles[] = {0x950, 0x951};
constexpr float kArms[] = {1.1f, 1.3f}, kBreath[] = {150.f, 300.f}; // how fast his blade is, how fast stamina and magicka come back, where 100 is any other man
constexpr uint32_t kRightBlow = 0x13005, kHardBlow = 0x13383;       // the game's own actions
constexpr float kArmsReach = 175.f, kArmsHeight = 130.f;
constexpr int kBetween[] = {450, 150}, kBetweenMore[] = {700, 350}; // milliseconds from the end of a blow to the next
constexpr int kHardOnes[] = {15, 30};                               // of a hundred
constexpr float kHardCosts = 60.f;                                  // stamina

// The bolts in front of the player they hit, and what lies there to hang them on
constexpr uint32_t kBoltFelt[] = {0x853, 0x854}, kBoltSeen[] = {0x952, 0x953}, kNothingThere = 0xB79FF;
constexpr float kBoltAhead = 270.f;

// For whoever follows the player he fights
constexpr uint32_t kStillness = 0x955;
constexpr float kStillWithin = 3500.f;
constexpr auto kStillAgain = 40s, kStillAfter = 5s;
constexpr uint32_t kSpellForm = 22; // a form's type
constexpr float kRival = 2500.f;
constexpr uint32_t kPlayersAllies = 0x5A1A4; // a faction
constexpr uint32_t kRobe = 0xBACF3, kSandals = 0x3CA00; // his outfit
constexpr float kStrength[] = {0.f, 5000.f, 3000.f}, kWeakness[] = {0.f, 300.f, 400.f}; // health (the server says how much), magicka, stamina
constexpr float kFlees = 0.1f; // of his health
constexpr uint32_t kCalm = 0x4DEE9; // a spell
constexpr auto kMercyLasts = 90s, kNoSecondMercy = 600s;
constexpr float kLeaves = 0.3f; // of the health of townspeople and guards who only get in his way

// Flying, in units a second
constexpr float kFast = 950.f, kUp = 520.f, kStart = 250.f, kPush = 420.f;

// In a fight he's with them at once, on Wuld Nah Kest. The game's own move for it works for players only, so this carries him
constexpr float kRushFrom = 420.f, kRushTo = 2600.f; // how far away whoever he goes for is
constexpr float kRushStops = 110.f, kRushes = 3400.f; // how far in front of them he ends, and how fast he gets there, in units a second
constexpr auto kRushAgain = 7s, kRushAgainInWrath = 4s;
constexpr auto kStuck = 5s; // on one spot in a fight: with wings he goes over whatever is between them
constexpr float kLeapTo = 9000.f, kLeaps = 1500.f;
constexpr uint32_t kWhirlwinds[] = {0x2F7BE, 0x2F7BF, 0x2F7C0}; // one, two and three words of it, for the sound
constexpr float kSwift = 115.f, kSwiftWithWings = 155.f;          // where 100 is any other man
constexpr float kFists = 16.f;                                  // what a bare hand of his does, about an iron sword

// His work
constexpr float kReach = 330.f;                     // from here the game itself brings him to a forge or a bench
constexpr uint32_t kHarvested = 1 << 13;            // a plant that has nothing on it any more
constexpr auto kTree = static_cast<FormType>(38), kFlora = static_cast<FormType>(39), kFurniture = static_cast<FormType>(40);

// What can be caught without becoming anything, from Skyrim.esm and Dragonborn.esm
constexpr uint32_t kDiseases[] = {0x10A24A, 0x10A24C, 0x10A24D, 0x10A24E, 0x10A24F, 0x10A250, 0xB877C, 0xB877E, 0xB877F, 0xB8781, 0xB8782, 0xB8783};
constexpr uint32_t kDiseasesOfSolstheim[] = {0x285C1, 0x1FF2E};

std::atomic<uint32_t> s_bodyId{}, s_carried{}, s_prey{}, s_spared{};

// How his fights go, for the log: numbers to set him right by
struct Fight
{
    Clock::time_point Last{};
    int Given{}, Taken{};
    float Gave{}, Took{}, Hardest{};
    Clock::time_point LastGiven{}, LastTaken{};
    float Burned{}, Burns{}; // out of Gave and Took: what fire, frost, sparks and the like do in every frame, each time a little
    uint32_t With{};
    Clock::time_point First{};
    int Swings{}, Mine{}; // how often he and this player struck, hit or not
};
std::mutex s_stillLock;
std::set<uint32_t> s_still; // nothing hurts them
std::mutex s_fightLock;
Fight s_fight{};
std::atomic<float> s_hisBlows{1.f}, s_giantBlows{1.f}, s_playerBlows{1.f};

// Whom this player struck, and what they took. From the hooks, told to the server between two frames
struct Blow
{
    Clock::time_point Last{};
    float Least{1.f}; // of their health
    bool WasPeaceful{}, IsTold{}, IsSpared{};
};
std::mutex s_soulLock;
std::map<uint32_t, Blow> s_blows;
std::vector<std::pair<uint8_t, uint32_t>> s_thefts; // kind, whose pockets

constexpr float kOver = 820.f, kRing = 950.f, kRounds = 0.3f; // units above them and around them, and how much of a circle in a second
constexpr uint32_t kLightBow = 0x90A, kLightArrow = 0x90E;

template <class TType, class... TArgs> void Call(const char* acpType, const char* acpName, const TType* apThis, TArgs... aArgs) noexcept
{
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName))
    {
        const PapyrusFunction<void, TType, TArgs...> cFunction(pFunction);
        cFunction(apThis, std::move(aArgs)...);
    }
    else
        spdlog::error("No Papyrus function {}", acpName);
}

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

// The way the game's own scripts cast: at once, without a move of the hands and without magicka
void CastAt(Actor* apCaster, uint32_t aSpell, TESObjectREFR* apTarget) noexcept
{
    TESForm* pForm = aSpell ? TESForm::GetById(aSpell) : nullptr;
    auto* pSpell = pForm ? Cast<MagicItem>(pForm) : nullptr;
    MagicCaster* pCaster = apCaster->GetMagicCaster(MagicSystem::CastingSource::INSTANT);
    if (!pSpell || !pCaster)
    {
        spdlog::warn("The Dragonborn can't cast {:X}", aSpell);
        return;
    }
    // MagicCaster.h leaves out the last one, who is to blame for it
    using TCast = uint64_t(MagicCaster*, MagicItem*, bool, TESObjectREFR*, float, bool, float, Actor*);
    (*reinterpret_cast<TCast***>(pCaster))[1](pCaster, pSpell, false, apTarget, 1.f, false, 0.f, apCaster);
}

bool Is(const Actor* apActor, uint32_t aKeyword) noexcept
{
    TESForm* pKeyword = TESForm::GetById(aKeyword);
    return pKeyword && Ask<bool, TESForm>("Form", "HasKeyword", false, static_cast<const TESForm*>(apActor), pKeyword);
}

uint32_t FormOf(const char* acpPlugin, uint32_t aId) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(acpPlugin);
    return pMod && pMod->IsLoaded() ? pMod->GetFormId(aId) : 0;
}

float HealthOf(const Actor* apActor) noexcept
{
    const float cAll = apActor->GetActorPermanentValue(ActorValueInfo::kHealth);
    return cAll > 0.f ? apActor->GetActorValue(ActorValueInfo::kHealth) / cAll : 1.f;
}

// Somebody who belongs to a hold, and whom the server hasn't named as the one he came for
bool IsBystander(Actor* apActor) noexcept
{
    return apActor->formID != s_prey && !apActor->GetExtension()->IsPlayer() && Is(apActor, kIsPerson) && Ask<TESFaction*, Actor>("Actor", "GetCrimeFaction", nullptr, apActor);
}

bool Animate(Actor* apActor, const char* acpEvent) noexcept
{
    BSFixedString name(acpEvent);
    return apActor->SendAnimationEvent(&name);
}

// The game's own moves for a kind of work, the first one he knows is taken
bool PlayWork(Actor* apActor, uint8_t aTask) noexcept
{
    static const std::map<uint8_t, std::vector<const char*>> s_moves{
        {NotifyDragonborn::kForge, {"IdleBlackSmithForgeEnter"}},
        {NotifyDragonborn::kAnvil, {"IdleBlackSmithingEnterStart"}},
        {NotifyDragonborn::kSmelter, {"IdleSmelterEnter"}},
        {NotifyDragonborn::kRack, {"IdleTanningEnter"}},
        {NotifyDragonborn::kWheel, {"IdleSharpeningWheelStart"}},
        {NotifyDragonborn::kBench, {"IdleHammerTableEnter"}},
        {NotifyDragonborn::kEnchanter, {"IdleEnchantingEnter"}},
        {NotifyDragonborn::kAlchemy, {"IdleAlchemyEnter"}},
        {NotifyDragonborn::kChop, {"IdleWoodChopStart"}},
        {NotifyDragonborn::kMine, {"IdlePickaxeFloorEnter"}},
        {NotifyDragonborn::kCook, {"IdleCookingPotEnter", "IdleCookingSpitEnter"}},
        {NotifyDragonborn::kHammer, {"IdleHammerTableEnter"}},
        {NotifyDragonborn::kPray, {"IdlePray"}},
        {NotifyDragonborn::kFarm, {"IdleHoe", "IdlePickup_Ground"}},
        {NotifyDragonborn::kSweep, {"idleLooseSweepingStart"}},
        {NotifyDragonborn::kWarm, {"IdleWarmHands", "IdleWarmHandsStanding"}},
        {NotifyDragonborn::kLook, {"IdleLookFar"}},
        {NotifyDragonborn::kPick, {"IdlePickup_Ground"}},
        {NotifyDragonborn::kDesk, {"IdleWriteTableChairEnterInstant"}},
        {NotifyDragonborn::kEat, {"idleEatingStandingStart"}},
        {NotifyDragonborn::kDrink, {"idleDrinkingStandingStart", "IdleDrink"}},
    };
    // At a table he does it sitting
    if ((aTask == NotifyDragonborn::kEat || aTask == NotifyDragonborn::kDrink) && apActor->actorState.IsInFurniture())
        return Animate(apActor, aTask == NotifyDragonborn::kEat ? "ChairEatingStart" : "ChairDrinkingStart");
    const auto it = s_moves.find(aTask);
    return it != s_moves.end() && std::any_of(it->second.begin(), it->second.end(), [apActor](const char* acpMove) { return Animate(apActor, acpMove); });
}

// The last steps, with the game's own path finding. The script that would wait for him doesn't exist, its number is never used
bool PathTo(Actor* apActor, TESObjectREFR* apTarget) noexcept
{
    constexpr uint32_t cNobodyWaits = 0xFFFFFF00;
    constexpr float cWalks = 0.5f;
    using TPathToReference = bool(__fastcall*)(void*, uint32_t, Actor*, TESObjectREFR*, float);
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "PathToReference");
    return pFunction && reinterpret_cast<TPathToReference>(pFunction)(GameVM::Get()->virtualMachine, cNobodyWaits, apActor, apTarget, cWalks);
}

// The game lets nobody but a player down on a chair or into a bed by using it. He has packages of his own for that, which count while this value says so
constexpr uint32_t kSeatValue = 73; // Variable06, his plugin reads it

float SeatHow(uint8_t aTask) noexcept
{
    switch (aTask)
    {
    case NotifyDragonborn::kEat:
    case NotifyDragonborn::kDrink:
    case NotifyDragonborn::kDesk:
    case NotifyDragonborn::kMill: return 1.f;
    case NotifyDragonborn::kBed: return 2.f;
    default: return 0.f;
    }
}

void TakeSeat(Actor* apActor, TESObjectREFR* apSeat, uint8_t aTask) noexcept
{
    const float cHow = SeatHow(aTask);
    if (cHow == 0.f)
    {
        apSeat->Activate(apActor, 0, nullptr, 0, 1);
        return;
    }
    if (apActor->GetActorValue(kSeatValue) != cHow)
        apActor->SetActorValue(kSeatValue, cHow);
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

uint32_t ServerIdOf(uint32_t aFormId) noexcept
{
    for (const auto entity : World::Get().view<FormIdComponent>())
    {
        if (World::Get().get<FormIdComponent>(entity).Id == aFormId)
            return Utils::GetServerId(entity).value_or(0);
    }
    return 0;
}

float Far(const NiPoint3& acA, const glm::vec3& acB) noexcept
{
    const float cX = acA.x - acB.x, cY = acA.y - acB.y, cZ = acA.z - acB.z;
    return std::sqrt(cX * cX + cY * cY + cZ * cZ);
}

NiPoint3 ToPoint(const glm::vec3& acFrom) noexcept
{
    NiPoint3 point{};
    point.x = acFrom.x;
    point.y = acFrom.y;
    point.z = acFrom.z;
    return point;
}

// What stands in his letters, by the number of the book in this game. Read by the game when it opens a book.
std::mutex s_lettersLock;
std::map<uint32_t, std::string> s_letters;

// The game's own string, as far as the book menu reads it
struct BookText
{
    const char* cpData;
    uint16_t Length;
    uint16_t Size;
    uint32_t Pad;
};
static_assert(sizeof(BookText) == 0x10);

using TOpenBookMenu = void(const BookText&, const void*, TESObjectREFR*, TESForm*, const NiPoint3&, const void*, float, bool);
TOpenBookMenu* RealOpenBookMenu = nullptr;

void HookOpenBookMenu(const BookText& acText, const void* apExtra, TESObjectREFR* apReference, TESForm* apBook, const NiPoint3& acPosition, const void* apRotation, float aScale, bool aUseDefault)
{
    static std::string s_open; // stays for as long as the book does
    if (apBook)
    {
        std::lock_guard _(s_lettersLock);
        if (const auto it = s_letters.find(apBook->formID); it != s_letters.end())
        {
            s_open = it->second;
            const BookText cText{s_open.c_str(), static_cast<uint16_t>(s_open.size()), static_cast<uint16_t>(s_open.size() + 1), 0};
            RealOpenBookMenu(cText, apExtra, apReference, apBook, acPosition, apRotation, aScale, aUseDefault);
            return;
        }
    }
    RealOpenBookMenu(acText, apExtra, apReference, apBook, acPosition, apRotation, aScale, aUseDefault);
}

TiltedPhoques::Initializer s_bookHook(
    []()
    {
        // BookMenu::OpenBookMenu, number from CommonLibSSE-NG (50122 in SE, 51053 in AE)
        const VersionDbPtr<TOpenBookMenu> cOpenBookMenu(51053);
        RealOpenBookMenu = cOpenBookMenu.Get();
        TP_HOOK(&RealOpenBookMenu, HookOpenBookMenu);
    });
} // namespace

DragonbornService::DragonbornService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_dragonbornConnection = aDispatcher.sink<NotifyDragonborn>().connect<&DragonbornService::OnDragonborn>(this);
    m_letterConnection = aDispatcher.sink<NotifyLetter>().connect<&DragonbornService::OnLetter>(this);
    m_homeConnection = aDispatcher.sink<NotifyHome>().connect<&DragonbornService::OnHome>(this);
    m_blessingConnection = aDispatcher.sink<NotifyBlessing>().connect<&DragonbornService::OnBlessing>(this);
    m_stillEndsConnection = aDispatcher.sink<NotifyRemoveSpell>().connect<&DragonbornService::OnStillEnds>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&DragonbornService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&DragonbornService::OnDisconnected>(this);
}

void DragonbornService::OnDragonborn(const NotifyDragonborn& acMessage) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.Body)));
    if (!pActor || !pActor->baseForm)
    {
        static bool s_hasTold = false;
        if (!std::exchange(s_hasTold, true))
            spdlog::warn("The Dragonborn isn't in this game: TogetherDragonborn.esp is missing");
        return;
    }
    s_bodyId = m_bodyId = pActor->formID;
    m_doing = acMessage.Doing;
    m_looks = acMessage.Looks;
    m_task = acMessage.Task;
    m_thing = m_task && acMessage.Doing == NotifyDragonborn::kStay ? m_world.GetModSystem().GetGameId(acMessage.Thing) : 0;
    if (m_givenUp != m_thing)
        m_givenUp = 0;
    // Every game counts the blows this player and its own NPCs get from him, so all of them need to know
    s_hisBlows = acMessage.Might[1];
    s_giantBlows = acMessage.Might[2];
    s_playerBlows = acMessage.Might[3];
    const Actor* pNamed = acMessage.PlayerServerId && (acMessage.Doing == NotifyDragonborn::kHunt || acMessage.Doing == NotifyDragonborn::kFly) ? Utils::GetByServerId<Actor>(acMessage.PlayerServerId) : nullptr;
    s_prey = pNamed ? pNamed->formID : 0;
    if (s_prey == 0x14)
        m_stillUntil = Clock::now() + 120s;
    else
        m_stillUntil = std::min(m_stillUntil, Clock::now() + kStillAfter);
    m_isMover = acMessage.IsMover && acMessage.Doing != NotifyDragonborn::kAway;
    if (!m_isMover && m_flight.IsOn)
    {
        m_flight = {};
        s_carried = 0;
    }

    if (acMessage.Doing == NotifyDragonborn::kAway)
    {
        if (!pActor->IsDisabled())
        {
            spdlog::info("The Dragonborn goes his own way, out of this game");
            pActor->Disable();
        }
        m_isHere = m_isHunting = m_isStrong = false;
        return;
    }
    if (!acMessage.IsMover) // comes like every other NPC, from the game that has him
    {
        m_isHunting = m_isStrong = false;
        return;
    }

    BringIn(pActor, acMessage);
    if (!pActor->GetNiNode()) // the next message finds him
        return;
    Equip(pActor, acMessage);
    MakeStrong(pActor, acMessage);
    if (std::exchange(m_isNew, false) && acMessage.Health > 0.f && !pActor->IsDead()) // as badly hurt as he was where he comes from
        pActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, std::clamp(acMessage.Health, 0.05f, 1.f) * pActor->GetActorPermanentValue(ActorValueInfo::kHealth));

    const uint32_t cWasAbove = m_below;
    m_below = acMessage.Doing == NotifyDragonborn::kFly && pNamed && !const_cast<Actor*>(pNamed)->IsDead() && const_cast<Actor*>(pNamed)->GetNiNode() ? pNamed->formID : 0;
    if (acMessage.Doing == NotifyDragonborn::kFly)
        TakeOff(pActor, acMessage.Goal, acMessage.Height, false);
    else if (m_flight.IsOn && cWasAbove && pNamed) // down to them, he'd fall like a stone otherwise
    {
        const NiPoint3& there = pNamed->position;
        const float cX = pActor->position.x - there.x, cY = pActor->position.y - there.y, cFar = std::max(1.f, std::hypot(cX, cY));
        m_flight.Goal = {there.x + cX / cFar * 160.f, there.y + cY / cFar * 160.f, there.z + 10.f};
        m_flight.Height = pActor->position.z;
        m_flight.IsFleeing = m_flight.IsClimbing = false;
        m_comesDown = Clock::now();
    }
    else if (m_flight.IsOn && Clock::now() - m_comesDown > 6s && (!m_flight.IsFleeing || Clock::now() - m_flight.Since > 8s)) // the server says that he has arrived
        Land(pActor);
    if (m_flight.IsOn && m_below)
    {
        Actor* pBelow = const_cast<Actor*>(pNamed);
        if (acMessage.Strike)
            CastAt(pActor, m_world.GetModSystem().GetGameId(acMessage.Strike), pBelow);
        if (acMessage.Looks & NotifyDragonborn::kAims)
            Shoot(pActor, pBelow);
    }

    TakeSides(pActor, acMessage.Doing != NotifyDragonborn::kHunt && !(acMessage.Looks & (NotifyDragonborn::kWrath | NotifyDragonborn::kAloof)));
    if (!m_flight.IsOn)
    {
        const bool cIsHunting = acMessage.Doing == NotifyDragonborn::kHunt;
        Actor* pPrey = cIsHunting ? Utils::GetByServerId<Actor>(acMessage.PlayerServerId) : nullptr;
        if (pPrey && pPrey->IsDead())
            pPrey = nullptr;
        // In his seven days he only fights the player he came for. Nobody else, and nobody he listens to or has forgiven
        const Actor* pFights = !cIsHunting && m_looks & NotifyDragonborn::kWrath && pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        if ((!cIsHunting && std::exchange(m_isHunting, false)) || (pFights && const_cast<Actor*>(pFights)->GetExtension()->IsPlayer()))
            pActor->StopCombat();
        m_isHunting = cIsHunting;
        Actor* pFoe = cIsHunting || m_looks & NotifyDragonborn::kWrath ? Rival(pActor, pPrey) : nullptr;
        if (!pFoe)
            pFoe = pPrey;
        // Guards and townspeople who stand in his way pull him over with their blows, he turns back to whom he came for every few seconds
        if (pFoe && (!pActor->IsInCombat() || (pActor->GetCombatTarget() != pFoe && (m_foe != pFoe->formID || Clock::now() > m_nextTurn))))
        {
            m_foe = pFoe->formID;
            m_nextTurn = Clock::now() + (pFoe == pPrey ? 2s : 6s);
            spdlog::info("The Dragonborn goes for {:X}", pFoe->formID);
            pActor->StartCombat(pFoe);
        }
        if (pFoe && acMessage.Strike)
            CastAt(pActor, m_world.GetModSystem().GetGameId(acMessage.Strike), pFoe);
    }

    if (acMessage.Shout)
        CastAt(pActor, m_world.GetModSystem().GetGameId(acMessage.Shout), nullptr);
}

// The giant or whatever else he is fighting already he finishes first, a minute at most, and doesn't turn from one to the other. People are no rivals:
// bandits and their like the server names itself, and for whoever only defends a neighbour he has no great spells.
Actor* DragonbornService::Rival(Actor* apActor, const Actor* apPrey) noexcept
{
    const auto cNow = Clock::now();
    const auto cCounts = [&](Actor* apOther) { return apOther && apOther != apPrey && apOther != apActor && !apOther->IsDead() && !apOther->IsDisabled() && !Is(apOther, kIsAnimal) && !Is(apOther, kIsPerson) && Far(apOther->position, glm::vec3(apActor->position.x, apActor->position.y, apActor->position.z)) < kRival; };
    Actor* pRival = m_rival ? Cast<Actor>(TESForm::GetById(m_rival)) : nullptr;
    if (cCounts(pRival) && cNow < m_rivalUntil)
        return pRival;
    if (std::exchange(m_rival, 0) && cNow >= m_rivalUntil && apPrey) // now it's their turn
        m_rivalUntil = cNow + 60s;
    else if (!apPrey || cNow >= m_rivalUntil)
    {
        Actor* pNow = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
        if (cCounts(pNow))
        {
            m_rival = pNow->formID;
            m_rivalUntil = cNow + 60s;
            return pNow;
        }
    }
    return nullptr;
}

// He belongs to the area this player is in, so their own cell is near enough for the game to find the right one
void DragonbornService::BringIn(Actor* apActor, const NotifyDragonborn& acMessage) noexcept
{
    TESObjectCELL* pCell = PlayerCharacter::Get()->parentCell;
    if (!pCell)
        return;
    const bool cIsNew = apActor->IsDisabled() || !m_isHere;
    // In the air this game knows best where he is
    if (cIsNew || acMessage.HasJump || (!m_flight.IsOn && Far(apActor->position, acMessage.At) > kLost))
    {
        if (apActor->IsDead())
            apActor->Respawn();
        apActor->MoveTo(pCell, ToPoint(acMessage.At));
        if (apActor->IsDisabled())
            apActor->Enable();
        spdlog::info("The Dragonborn is here at {:.0f} {:.0f} {:.0f}", acMessage.At.x, acMessage.At.y, acMessage.At.z);
        m_flight = {};
        s_carried = 0;
        m_isStrong = false;
        m_health = 0.f;
        m_isNew = cIsNew;
        m_worn.clear();
        m_spells.clear();
        LayDown(apActor, acMessage);
        m_isHere = true;
    }

    auto* pMarker = Cast<TESObjectREFR>(TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.Marker)));
    if (pMarker && (cIsNew || acMessage.HasJump || glm::distance(m_goal, static_cast<const glm::vec3&>(acMessage.Goal)) > kGoalMoved))
    {
        m_goal = acMessage.Goal;
        pMarker->MoveTo(pCell, ToPoint(m_goal));
        Call<Actor>("Actor", "EvaluatePackage", apActor);
    }
}

// As an ally of the players he helps whoever he walks with. But the game lets no ally raise a hand against them, so for a hunt he leaves.
void DragonbornService::TakeSides(Actor* apActor, bool aIsAlly) const noexcept
{
    auto* pAllies = Cast<TESFaction>(TESForm::GetById(kPlayersAllies));
    if (!pAllies || Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", aIsAlly, apActor, pAllies) == aIsAlly)
        return;
    if (aIsAlly)
        apActor->SetFactionRank(pAllies, 0);
    else
        Call<Actor, TESFaction*>("Actor", "RemoveFromFaction", apActor, pAllies);
    spdlog::info("The Dragonborn is {} the players' allies", aIsAlly ? "back among" : "no longer one of");
}

// What he still has on him from an earlier visit or from the other game, and doesn't wear any more or has worked finer since
void DragonbornService::LayDown(Actor* apActor, const NotifyDragonborn& acMessage) noexcept
{
    // The game dresses him in his robe anew at every load, and the robe he had is brought along too: one of each is enough, the one he wears first
    Inventory inventory = apActor->GetActorInventory();
    const auto cIsWorn = [](const Inventory::Entry& acEntry) { return acEntry.ExtraWorn || acEntry.ExtraWornLeft; };
    std::stable_partition(inventory.Entries.begin(), inventory.Entries.end(), cIsWorn);
    std::set<uint32_t> keeps, wore;
    for (const auto& has : inventory.Entries)
    {
        const uint32_t cId = m_world.GetModSystem().GetGameId(has.BaseId);
        const TESForm* pItem = TESForm::GetById(cId);
        if (!pItem || has.Count < 1 || (pItem->formType != FormType::Weapon && pItem->formType != FormType::Armor))
            continue;
        const int cFine = has.ExtraHealth > 1.f ? static_cast<int>(std::lround((has.ExtraHealth - 1.f) * 10.f)) : 0;
        bool isHis = cId == kRobe || cId == kSandals;
        if (isHis && cIsWorn(has))
            wore.insert(cId);
        for (size_t i = 0; i < acMessage.Worn.size(); ++i)
            isHis |= acMessage.Worn[i] == has.BaseId && (i < acMessage.Fine.size() ? acMessage.Fine[i] : 0) == cFine;
        const int cSpare = has.Count - (isHis && keeps.insert(cId).second ? 1 : 0);
        if (cSpare < 1)
            continue;
        Inventory::Entry entry{};
        entry.BaseId = has.BaseId;
        entry.Count = -cSpare;
        apActor->AddOrRemoveItem(entry);
    }
    for (const uint32_t cId : wore)
    {
        TESForm* pItem = TESForm::GetById(cId);
        if (!Ask<bool, Actor, TESForm*>("Actor", "IsEquipped", true, apActor, pItem))
            Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", apActor, pItem, false, true);
    }
}

void DragonbornService::Equip(Actor* apActor, const NotifyDragonborn& acMessage) noexcept
{
    // What he doesn't wear any more: a sword of his seven days, or armor he has made a better one of
    for (auto it = m_worn.begin(); it != m_worn.end();)
    {
        bool isWorn = false; // a piece he has worked finer since then is another piece
        for (size_t i = 0; i < acMessage.Worn.size(); ++i)
            isWorn |= m_world.GetModSystem().GetGameId(acMessage.Worn[i]) == it->first && (i < acMessage.Fine.size() ? acMessage.Fine[i] : 0) == it->second;
        TESForm* pItem = isWorn ? nullptr : TESForm::GetById(it->first);
        if (!pItem)
        {
            ++it;
            continue;
        }
        Inventory::Entry entry{};
        m_world.GetModSystem().GetServerModId(it->first, entry.BaseId);
        entry.Count = -1;
        apActor->AddOrRemoveItem(entry);
        it = m_worn.erase(it);
    }
    for (size_t i = 0; i < acMessage.Worn.size(); ++i)
    {
        const GameId& id = acMessage.Worn[i];
        const uint8_t cFine = i < acMessage.Fine.size() ? acMessage.Fine[i] : 0;
        const uint32_t cId = m_world.GetModSystem().GetGameId(id);
        TESForm* pItem = TESForm::GetById(cId);
        if (!pItem || !m_worn.emplace(cId, cFine).second)
            continue;
        const bool cIsPotion = pItem->formType == FormType::Alchemy; // he drinks it himself when he's badly hurt
        if (apActor->GetItemCountInInventory(pItem) < 1)
        {
            Inventory::Entry entry{};
            entry.BaseId = id;
            entry.Count = cIsPotion ? 2 : 1;
            entry.ExtraHealth = cFine ? 1.f + cFine * 0.1f : 0.f;
            apActor->AddOrRemoveItem(entry);
        }
        if (cIsPotion)
            continue;
        Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", apActor, pItem, false, true);
    }
    std::set<uint32_t> knows;
    for (const auto& id : acMessage.Spells)
    {
        const uint32_t cId = m_world.GetModSystem().GetGameId(id);
        TESForm* pSpell = TESForm::GetById(cId);
        if (!pSpell)
            continue;
        knows.insert(cId);
        if (m_spells.insert(cId).second)
            Call<Actor, TESForm*, bool>("Actor", "AddSpell", apActor, pSpell, false);
    }
    // With too many the game's own mind only puts one protection after the other on him. Powers, abilities and what mods gave him stay.
    std::vector<MagicItem*> forgets;
    for (uint32_t i = 0; i < apActor->addedSpells.size; ++i)
    {
        auto* pForm = reinterpret_cast<TESForm*>(apActor->addedSpells.Get(i));
        if (pForm && static_cast<uint32_t>(pForm->formType) == kSpellForm && !reinterpret_cast<SpellItem*>(pForm)->unk6C[2] && !knows.count(pForm->formID))
            forgets.push_back(reinterpret_cast<MagicItem*>(pForm));
    }
    for (MagicItem* pSpell : forgets)
    {
        m_spells.erase(pSpell->formID);
        apActor->RemoveSpell(pSpell);
    }
}

// Strong for his seven days, afterwards the man he was
void DragonbornService::MakeStrong(Actor* apActor, const NotifyDragonborn& acMessage) noexcept
{
    const bool cIsStrong = m_looks & (NotifyDragonborn::kWrath | NotifyDragonborn::kWings);
    const float cHealth = std::clamp(acMessage.Might[0], 50.f, 20000.f);
    // The other game's numbers may still arrive after ours
    const bool cIsOff = std::abs(apActor->GetActorPermanentValue(ActorValueInfo::kHealth) - cHealth) >= 1.f && Clock::now() > m_nextWeighed;
    if (cIsStrong != m_isStrong || m_health != cHealth || cIsOff)
    {
        m_nextWeighed = Clock::now() + 20s;
        m_isStrong = cIsStrong;
        m_health = cHealth;
        // Growing he keeps his share, shrinking he keeps what he has: 593 of a leftover 3000 is a man in good health
        const float cHas = apActor->GetActorValue(ActorValueInfo::kHealth);
        const float cPart = std::clamp(apActor->GetActorPermanentValue(ActorValueInfo::kHealth) > cHealth ? cHas / cHealth : HealthOf(apActor), 0.05f, 1.f);
        const auto& base = cIsStrong ? kStrength : kWeakness;
        const float values[] = {cHealth, base[1], base[2]};
        constexpr uint32_t cIds[] = {ActorValueInfo::kHealth, ActorValueInfo::kMagicka, ActorValueInfo::kStamina};
        for (size_t i = 0; i < std::size(cIds); ++i)
        {
            if (std::abs(apActor->GetActorPermanentValue(cIds[i]) - values[i]) < 1.f)
                continue;
            // Whole first: with 2400 of 3000 missing, a maximum of 600 left him with less than nothing, and he fell dead
            if (i == 0 && !apActor->IsDead())
                apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, cIds[i], apActor->GetActorPermanentValue(cIds[i]));
            // What came over from the other game sits on top of his own number, and would stay there: 3000 for a man of 600
            apActor->SetActorValue(cIds[i], values[i]);
            apActor->ForceActorValue(ActorValueOwner::ForceMode::PERMANENT, cIds[i], values[i]);
            apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, cIds[i], values[i] * (i ? 1.f : cPart));
        }
        spdlog::info("The Dragonborn is {}, health {:.0f} of {:.0f}", cIsStrong ? "full of wrath" : "a man like any other", apActor->GetActorValue(ActorValueInfo::kHealth), apActor->GetActorPermanentValue(ActorValueInfo::kHealth));
    }
    // The way he fights belongs to him and to the fight he is in
    if (auto* pStyle = Cast<TESCombatStyle>(TESForm::GetById(FormOf(kPlugin, kStyles[cIsStrong]))))
    {
        if (auto* pBase = Cast<TESNPC>(apActor->baseForm); pBase && pBase->combatStyle != pStyle)
        {
            pBase->combatStyle = pStyle;
            m_pStyleOf = nullptr;
        }
        if (CombatController* pFight = apActor->pCombatController; pFight && pFight != m_pStyleOf)
        {
            pFight->pCombatStyle = pStyle;
            m_pStyleOf = pFight;
        }
    }
    if (std::abs(apActor->GetActorPermanentValue(ActorValueInfo::kWeaponSpeedMult) - kArms[cIsStrong]) >= 0.01f)
        apActor->SetActorValue(ActorValueInfo::kWeaponSpeedMult, kArms[cIsStrong]);
    for (const uint32_t cId : {ActorValueInfo::kStaminaRateMult, ActorValueInfo::kMagickaRateMult})
        if (std::abs(apActor->GetActorPermanentValue(cId) - kBreath[cIsStrong]) >= 0.5f)
            apActor->SetActorValue(cId, kBreath[cIsStrong]);
    // He was a carpenter: his hands do something without a blade, and nobody walks faster
    for (const auto& [cId, cValue] : {std::pair{ActorValueInfo::kSpeedMult, cIsStrong ? kSwiftWithWings : kSwift}, std::pair{ActorValueInfo::kUnarmedDamage, kFists}})
        if (std::abs(apActor->GetActorPermanentValue(cId) - cValue) >= 0.5f)
            apActor->SetActorValue(cId, cValue);
    // On the ground after a flight: back to full in about three minutes. The server asks every two seconds
    const float cAll = apActor->GetActorPermanentValue(ActorValueInfo::kHealth), cNow = apActor->GetActorValue(ActorValueInfo::kHealth);
    if (m_looks & NotifyDragonborn::kHealing && !m_flight.IsOn && !apActor->IsDead() && cNow < cAll)
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, std::min(cAll, cNow + cAll / 90.f));
}

bool DragonbornService::IsCarried(const Actor* apActor) noexcept
{
    return apActor && s_carried && apActor->formID == s_carried;
}

bool DragonbornService::IsPeace(const Actor* apHitter, const Actor* apVictim) noexcept
{
    const uint32_t cHim = s_bodyId;
    if (!cHim || !apHitter || !apVictim || (apHitter->formID != cHim && apVictim->formID != cHim))
        return false;
    return Is(apHitter->formID == cHim ? apVictim : apHitter, kIsAnimal);
}

float DragonbornService::Weigh(const Actor* apHitter, const Actor* apVictim, float aDamage) noexcept
{
    const uint32_t cHim = s_bodyId;
    if (!cHim || !apHitter || !apVictim)
        return aDamage;
    {
        std::lock_guard _(s_stillLock);
        if (s_still.count(apVictim->formID))
            return std::min(aDamage, 0.f);
    }
    const Actor* pMaster = apHitter->formID == cHim ? nullptr : apHitter->GetCommandingActor(); // the atronach he calls does what he wants
    const bool cIsHis = apHitter->formID == cHim || (pMaster && pMaster->formID == cHim);
    if (!cIsHis && apVictim->formID != cHim)
        return aDamage;
    Actor* pVictim = const_cast<Actor*>(apVictim);
    if (cIsHis && !pVictim->GetExtension()->IsPlayer() && pVictim->GetActorValue(ActorValueInfo::kParalysis) > 0.f)
        return std::min(aDamage, 0.f);
    if (cIsHis && !pMaster)
        aDamage *= pVictim->GetExtension()->IsPlayer() ? s_playerBlows : s_hisBlows;
    if (cIsHis && aDamage > 0.f && IsBystander(pVictim)) // half of what's left, the difficulty may double it
    {
        const float cRoom = (pVictim->GetActorValue(ActorValueInfo::kHealth) - pVictim->GetActorPermanentValue(ActorValueInfo::kHealth) * kLeaves) * 0.5f;
        if (aDamage > cRoom && s_spared.exchange(pVictim->formID) != pVictim->formID)
            spdlog::info("The Dragonborn spares {:X}, who only stands in his way", pVictim->formID);
        aDamage = std::clamp(cRoom, 0.f, aDamage);
    }
    if (!cIsHis && Is(apHitter, kIsGiant))
        aDamage *= s_giantBlows;
    std::lock_guard _(s_fightLock);
    s_fight.Last = Clock::now();
    if (s_fight.First == Clock::time_point{})
        s_fight.First = s_fight.Last;
    s_fight.With = (cIsHis ? apVictim : apHitter)->formID;
    auto& last = cIsHis ? s_fight.LastGiven : s_fight.LastTaken;
    if (aDamage < 8.f && s_fight.Last - last < 150ms)
        (cIsHis ? s_fight.Burned : s_fight.Burns) += aDamage;
    else
        ++(cIsHis ? s_fight.Given : s_fight.Taken);
    last = s_fight.Last;
    (cIsHis ? s_fight.Gave : s_fight.Took) += aDamage;
    if (!cIsHis)
        s_fight.Hardest = std::max(s_fight.Hardest, aDamage);
    return aDamage;
}

void DragonbornService::OnBlow(const Actor* apHitter, const Actor* apVictim) noexcept
{
    if (!apHitter || !apVictim || apHitter->formID != 0x14 || apVictim->formID == 0x14 || apVictim->IsDead())
        return;
    const bool cWasPeaceful = !apVictim->IsInCombat();
    std::lock_guard _(s_soulLock);
    if (s_blows.size() > 64)
        s_blows.clear();
    auto [it, isNew] = s_blows.try_emplace(apVictim->formID);
    if (isNew)
        it->second.WasPeaceful = cWasPeaceful;
    it->second.Last = Clock::now();
}

void DragonbornService::OnTheft(const Actor* apVictim) noexcept
{
    std::lock_guard _(s_soulLock);
    if (s_thefts.size() < 20)
        s_thefts.emplace_back(apVictim ? RequestSoul::kPocketed : RequestSoul::kStole, apVictim ? apVictim->formID : 0);
}

// What the server can't see by itself: what this player is, whom they strike first, whom they let live
void DragonbornService::TellSoul() noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextSoul || !m_transport.IsOnline() || !SharedCharacter::CanCapture())
        return;
    m_nextSoul = cNow + 3s;

    int nature = OwnNature::WhatAmI();
    const Actor* pMe = PlayerCharacter::Get();
    const auto cHas = [pMe](uint32_t aId)
    {
        TESForm* pSpell = aId ? TESForm::GetById(aId) : nullptr;
        return pSpell && Ask<bool, Actor>("Actor", "HasSpell", false, pMe, pSpell);
    };
    if (std::any_of(std::begin(kDiseases), std::end(kDiseases), cHas) || std::any_of(std::begin(kDiseasesOfSolstheim), std::end(kDiseasesOfSolstheim), [&](uint32_t aId) { return cHas(FormOf("Dragonborn.esm", aId)); }))
        nature |= NotifyBlessing::kDisease;
    if (nature != m_nature)
    {
        m_nature = nature;
        RequestSoul request{};
        request.What = RequestSoul::kNature;
        request.Nature = static_cast<uint8_t>(nature);
        m_transport.Send(request);
    }

    std::vector<std::pair<uint8_t, uint32_t>> news;
    {
        std::lock_guard _(s_soulLock);
        news.swap(s_thefts);
        for (auto it = s_blows.begin(); it != s_blows.end();)
        {
            Blow& blow = it->second;
            Actor* pVictim = Cast<Actor>(TESForm::GetById(it->first));
            const bool cIsHere = pVictim && pVictim->GetNiNode();
            if (cIsHere && !pVictim->IsDead())
                blow.Least = std::min(blow.Least, HealthOf(pVictim));
            if (cIsHere && blow.WasPeaceful && !std::exchange(blow.IsTold, true) && Is(pVictim, kIsPerson))
                news.emplace_back(RequestSoul::kStruck, it->first);
            const auto cAgo = cNow - blow.Last;
            if (cIsHere && !pVictim->IsDead() && blow.Least < 0.25f && cAgo > 40s && !pVictim->IsInCombat() && !std::exchange(blow.IsSpared, true) && Is(pVictim, kIsPerson))
                news.emplace_back(RequestSoul::kSpared, it->first);
            if (!cIsHere || pVictim->IsDead() || cAgo > 10min)
                it = s_blows.erase(it);
            else
                ++it;
        }
    }
    std::sort(news.begin(), news.end());
    news.erase(std::unique(news.begin(), news.end()), news.end());
    for (const auto& [what, who] : news)
    {
        RequestSoul request{};
        request.What = what;
        request.Nature = static_cast<uint8_t>(m_nature);
        request.Who = who ? ServerIdOf(who) : 0;
        m_transport.Send(request);
    }
}

void DragonbornService::OnBlessing(const NotifyBlessing& acMessage) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || pPlayer->IsDead())
        return;
    if (acMessage.Weather)
    {
        const auto& party = m_world.GetPartyService();
        TESForm* pWeather = TESForm::GetById(m_world.GetModSystem().GetGameId(acMessage.Weather));
        if (pWeather && (!party.IsInParty() || party.IsLeader())) // the others get the leader's
            Call<TESForm, bool, bool>("Weather", "SetActive", pWeather, false, false);
    }
    if (!acMessage.What)
        return;
    if (acMessage.What & NotifyBlessing::kDisease)
    {
        const auto cHeal = [pPlayer](uint32_t aId)
        {
            TESForm* pSpell = aId ? TESForm::GetById(aId) : nullptr;
            if (!pSpell)
                return;
            Ask<bool, Actor>("Actor", "RemoveSpell", false, pPlayer, pSpell);
            Ask<bool, Actor>("Actor", "DispelSpell", false, pPlayer, pSpell);
        };
        for (const uint32_t cId : kDiseases)
            cHeal(cId);
        for (const uint32_t cId : kDiseasesOfSolstheim)
            cHeal(FormOf("Dragonborn.esm", cId));
    }
    OwnNature::Heal(acMessage.What);
    pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, pPlayer->GetActorPermanentValue(ActorValueInfo::kHealth));
    CastAt(pPlayer, kGreatHealing, pPlayer);
    m_nextSoul = {};
    spdlog::info("The Dragonborn heals this player: {}", acMessage.What);
}

// Takes away only what is still that thing: the numbers of references made for a moment are given out again
void DragonbornService::TakeAway(Thing& aThing) noexcept
{
    auto* pRef = aThing.Ref ? Cast<TESObjectREFR>(TESForm::GetById(std::exchange(aThing.Ref, 0))) : nullptr;
    if (!pRef || pRef->IsDeleted() || !pRef->IsTemporary() || !pRef->baseForm || pRef->baseForm->formID != aThing.Base)
        return;
    pRef->Disable();
    pRef->Delete();
}

void DragonbornService::TendThings() noexcept
{
    if (m_things.empty() || Clock::now() < m_nextThings || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextThings = Clock::now() + 1s;
    auto* pPlayer = PlayerCharacter::Get();
    TESWorldSpace* pWorld = pPlayer ? pPlayer->GetWorldSpace() : nullptr;
    const bool cIsOutside = pWorld && pWorld->formID == kSkyrim;
    int came = 0;
    for (auto& thing : m_things)
    {
        const float cFar = cIsOutside ? glm::distance(thing.At, glm::vec3(pPlayer->position.x, pPlayer->position.y, pPlayer->position.z)) : kThingGone;
        if (cFar >= kThingGone)
            TakeAway(thing);
        if (cFar > kThingSeen || thing.Ref)
            continue;
        const auto cCoords = GridCellCoords::CalculateGridCellCoords(thing.At.x, thing.At.y);
        TESObjectCELL* pCell = pWorld->GetCellForMove(cCoords.X, cCoords.Y);
        TESForm* pBase = TESForm::GetById(thing.Base);
        if (!pCell || !pBase)
            continue;
        using ObjectReference = TESObjectREFR;
        PAPYRUS_FUNCTION(TESObjectREFR*, ObjectReference, PlaceAtMe, TESForm*, int32_t, bool, bool);
        TESObjectREFR* pRef = s_pPlaceAtMe(pPlayer, pBase, 1, false, false);
        if (!pRef)
            continue;
        NiPoint3 at;
        at.x = thing.At.x;
        at.y = thing.At.y;
        at.z = thing.At.z;
        pRef->rotation.x = pRef->rotation.y = 0.f;
        pRef->rotation.z = glm::radians(static_cast<float>(thing.Turn));
        pRef->MoveTo(pCell, at);
        thing.Ref = pRef->formID;
        ++came;
    }
    if (came)
        spdlog::info("{} things of the Dragonborn appear outside, of {}", came, m_things.size());
}

void DragonbornService::OnHome(const NotifyHome& acMessage) noexcept
{
    std::vector<Thing> things;
    for (const auto& one : acMessage.Things)
    {
        Thing thing{m_world.GetModSystem().GetGameId(one.Base), {one.At.x, one.At.y, one.At.z}, one.Turn};
        if (!thing.Base)
            continue;
        const auto cOld = std::find_if(m_things.begin(), m_things.end(), [&](const Thing& acOld) { return acOld.Base == thing.Base && acOld.Ref && glm::distance(acOld.At, thing.At) < 20.f; });
        if (cOld != m_things.end())
            thing.Ref = std::exchange(cOld->Ref, 0);
        things.push_back(thing);
    }
    for (auto& old : m_things)
        TakeAway(old);
    m_things = std::move(things);
    m_home.clear();
    for (const auto* pList : {&acMessage.Hidden, &acMessage.Shown})
        for (const GameId& id : *pList)
            if (const uint32_t cId = m_world.GetModSystem().GetGameId(id))
                m_home[cId] = pList == &acMessage.Shown;
    m_nextHome = {};
    spdlog::info("The Dragonborn's house has {} pieces that come or go", m_home.size());
}

// A piece exists only while its place is loaded, and a save remembers how it was: so it's looked after once a second
void DragonbornService::Furnish() noexcept
{
    if (m_home.empty() || Clock::now() < m_nextHome || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextHome = Clock::now() + 1s;
    int came = 0, went = 0;
    for (const auto& [id, isThere] : m_home)
    {
        const auto* pPiece = Cast<TESObjectREFR>(TESForm::GetById(id));
        if (!pPiece || pPiece->IsDeleted() || pPiece->IsDisabled() != isThere)
            continue;
        if (isThere)
            pPiece->Enable();
        else
            pPiece->Disable();
        ++(isThere ? came : went);
    }
    if (came + went)
        spdlog::info("The Dragonborn's house: {} pieces appear, {} go", came, went);
}

void DragonbornService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    TellSoul();
    Furnish();
    TendThings();
    ShowBolts();
    Actor* pActor = m_bodyId ? Cast<Actor>(TESForm::GetById(m_bodyId)) : nullptr;
    if (!pActor || pActor->IsDisabled() || !pActor->GetNiNode() || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
    {
        BringBack(pActor);
        m_wings = {};
        m_pHaloOn = nullptr;
        m_glory = {};
        m_hands = {};
        m_pHung = nullptr;
        return;
    }
    {
        std::lock_guard _(s_fightLock);
        if (s_fight.Given + s_fight.Taken && Clock::now() - s_fight.Last > 6s)
        {
            if (const float cLong = std::chrono::duration<float>(s_fight.Last - s_fight.First).count(); cLong > 5.f)
                spdlog::info("In that fight of {:.0f} s he struck {} times, {:.0f} a minute, this player {} times, {:.0f} a minute", cLong, s_fight.Swings, s_fight.Swings * 60.f / cLong, s_fight.Mine, s_fight.Mine * 60.f / cLong);
            spdlog::info("The Dragonborn's fight, last with {:X}: {} blows given, {:.0f} in all, {:.0f} of it over time, {} taken, {:.0f} in all, {:.0f} of it over time, the hardest {:.0f}, health {:.0f} of {:.0f}{}", s_fight.With, s_fight.Given, s_fight.Gave, s_fight.Burned, s_fight.Taken, s_fight.Took, s_fight.Burns, s_fight.Hardest,
                         pActor->GetActorValue(ActorValueInfo::kHealth), pActor->GetActorPermanentValue(ActorValueInfo::kHealth), pActor->IsDead() ? ", dead" : "");
            s_fight = {};
        }
    }
    m_shownLast = Clock::now();
    const float cDelta = std::clamp(static_cast<float>(acEvent.Delta), 0.f, 0.1f);
    const bool cIsMine = m_isMover && !pActor->GetExtension()->IsRemote() && !pActor->IsDead();
    if (m_flight.IsOn && !cIsMine)
    {
        m_flight = {};
        s_carried = 0;
    }
    if (cIsMine && !m_flight.IsOn)
    {
        const Actor* pEnemy = pActor->IsInCombat() ? pActor->GetCombatTarget() : nullptr;
        if (pEnemy && Is(pEnemy, kIsAnimal))
            pActor->StopCombat();
        // Nearly dead: up and away at once, the server says in a moment where to
        else if (m_looks & NotifyDragonborn::kWings && m_looks & NotifyDragonborn::kWrath && !(m_looks & NotifyDragonborn::kHealing) && HealthOf(pActor) < kFlees && pActor->GetWorldSpace())
        {
            const NiPoint3& me = pActor->position;
            glm::vec3 away{std::sin(pActor->rotation.z), std::cos(pActor->rotation.z), 0.f};
            if (pEnemy)
                away = {me.x - pEnemy->position.x, me.y - pEnemy->position.y, 0.f};
            const float cLength = std::max(1.f, glm::length(away));
            spdlog::info("The Dragonborn is badly hurt and flies away");
            TakeOff(pActor, glm::vec3(me.x, me.y, me.z) + away * (12000.f / cLength), me.z + 2600.f, true);
        }
    }
    if (m_flight.IsOn)
    {
        Actor* pBelow = m_below ? Cast<Actor>(TESForm::GetById(m_below)) : nullptr;
        if (pBelow && !m_flight.IsFleeing && !pBelow->IsDead() && pBelow->GetNiNode())
            Circle(pActor, pBelow, cDelta);
        else
            Fly(pActor, cDelta);
    }
    Rush(pActor, cDelta, cIsMine);
    CountSwings(pActor);
    if (cIsMine)
        Strike(pActor);
    ShowWings(pActor, cDelta);
    ShowHalo(pActor);
    ShowGlory(pActor);
    if (Clock::now() >= m_nextWork)
    {
        m_nextWork = Clock::now() + 250ms;
        // Water carries him. In every game, or in the others he'd swim
        if (pActor->GetActorValue(ActorValueInfo::kWaterWalking) < 1.f)
            pActor->SetActorValue(ActorValueInfo::kWaterWalking, 1.f);
        UseHands(pActor, cIsMine);
        FreeHim(pActor, cIsMine);
        HangShield(pActor);
        Still(pActor);
        if (cIsMine)
            SpareTheFallen(pActor);
    }
}

// Restrained, out cold, or a state the game doesn't even have: he can't take a step in those, and nothing of his own puts him into one for longer
void DragonbornService::FreeHim(Actor* apActor, bool aIsMine) noexcept
{
    const auto lifeOf = [apActor]() { return (apActor->actorState.flags1 & ActorState::kLifeState) >> 21; };
    const uint32_t cLife = lifeOf();
    if (cLife != m_life)
    {
        spdlog::info("The Dragonborn's life state goes from {} to {}, {}{}, at work {}, flags {:X}", m_life, cLife, aIsMine ? "moved by this game" : "moved by another game", m_isHeld ? ", held" : "", m_task, apActor->actorState.flags1);
        m_life = cLife;
        m_lifeSince = Clock::now();
    }
    if (m_world.ctx().at<NpcTalkService>().IsOnSeat(apActor->formID))
        m_lifeSince = Clock::now(); // sat down because a player asked him to
    // 0 alive, 1 dying, 2 dead, 7 and 8 down and bleeding
    if (!aIsMine || m_isHeld || m_flight.IsOn || cLife <= 2 || cLife == 7 || cLife == 8 || Clock::now() - m_lifeSince < 3s)
        return;
    Call<Actor, bool>("Actor", "SetDontMove", apActor, false);
    Call<Actor, bool>("Actor", "SetRestrained", apActor, true);
    Call<Actor, bool>("Actor", "SetRestrained", apActor, false);
    const uint32_t cAfter = lifeOf();
    if (cAfter != 0)
        apActor->actorState.flags1 &= ~ActorState::kLifeState;
    spdlog::warn("The Dragonborn stood rooted with life state {}, he's free again ({} after the game's own way)", cLife, cAfter);
    m_life = 0;
    m_lifeSince = Clock::now();
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

// Up to the forge, the chopping block or the plant, and to work. The server says how long: it names the next thing after a while.
void DragonbornService::UseHands(Actor* apActor, bool aIsMine) noexcept
{
    const auto cNow = Clock::now();
    auto* pThing = m_thing ? Cast<TESObjectREFR>(TESForm::GetById(m_thing)) : nullptr;
    const bool cCan = pThing && pThing->baseForm && !pThing->IsDisabled() && !pThing->IsDeleted() && !m_flight.IsOn && !(m_looks & NotifyDragonborn::kWrath) && !apActor->IsInCombat() && !apActor->IsDead();
    const float cLeft = cCan ? std::hypot(pThing->position.x - apActor->position.x, pThing->position.y - apActor->position.y) : 0.f;
    if (m_hands.Thing && (!cCan || m_hands.Thing != m_thing || (m_hands.IsBusy && cLeft > kReach + 150.f)))
    {
        LeaveWork(apActor, aIsMine);
        return;
    }
    if (m_isHeld && !m_hands.IsBusy) // from a game before
        LeaveWork(apActor, aIsMine);
    if (!cCan || m_givenUp == m_thing)
        return;

    const bool cSits = apActor->actorState.IsInFurniture();
    const FormType cType = pThing->baseForm->formType;
    const bool cIsSeat = cType == kFurniture, cIsPlant = cType == kTree || cType == kFlora;
    const bool cIsMeal = m_task == NotifyDragonborn::kEat || m_task == NotifyDragonborn::kDrink;
    const glm::vec3 cHere{apActor->position.x, apActor->position.y, apActor->position.z};
    if (!m_hands.Thing)
    {
        m_hands.Thing = m_thing;
        m_hands.Task = m_task;
        m_hands.Stood = cHere;
        m_hands.Began = m_hands.Moved = cNow;
        // His own idea was another bench: up from there first
        if (aIsMine && cSits && (!cIsSeat || cLeft > 200.f))
        {
            Animate(apActor, "IdleChairExitStart");
            m_nextWork = cNow + 3s;
        }
        else if (aIsMine && apActor->actorState.IsWeaponDrawn())
        {
            apActor->SetWeaponDrawn(false);
            m_nextWork = cNow + 2s;
        }
        return;
    }
    if (glm::distance(cHere, m_hands.Stood) > 40.f)
    {
        m_hands.Stood = cHere;
        m_hands.Moved = cNow;
    }
    const auto cStill = cNow - m_hands.Moved;

    if (!aIsMine) // his walk and his seat come from the other game, the rest doesn't
    {
        const bool cShows = cLeft < kReach && (cSits ? cIsMeal && cStill > 3s : cStill > (cIsSeat ? 8s : 1s)) && m_task != NotifyDragonborn::kBed;
        if (cShows && !m_hands.IsPlaying)
        {
            PlayWork(apActor, m_hands.Task);
            m_hands.IsBusy = m_hands.IsPlaying = true;
        }
        else if (m_hands.IsPlaying && cStill < 500ms) // he goes on already
            LeaveWork(apActor, false);
        return;
    }

    const auto turn = [&](float aTo)
    {
        Call<Actor, bool>("Actor", "SetDontMove", apActor, true);
        m_isHeld = true;
        apActor->SetRotation(0.f, 0.f, aTo);
    };
    const float cTowards = std::atan2(pThing->position.x - cHere.x, pThing->position.y - cHere.y);
    if (!m_hands.IsBusy)
    {
        if (cLeft < (cIsSeat ? kReach : 130.f) || (cLeft < kReach && cStill > 3s))
        {
            m_hands.IsBusy = true;
            m_hands.Began = m_hands.Moved = cNow;
            m_hands.Tries = 0;
            if (cIsSeat)
                TakeSeat(apActor, pThing, m_hands.Task);
            else
            {
                turn(cIsPlant ? cTowards : pThing->rotation.z);
                m_hands.IsPlaying = PlayWork(apActor, m_hands.Task);
            }
            spdlog::info("The Dragonborn works, kind {} at {:X}, {:.0f} away, animation {}", m_hands.Task, m_hands.Thing, cLeft, m_hands.IsPlaying);
        }
        else if (cStill > 3s || (!m_hands.Tries && cLeft < kReach))
        {
            m_hands.Moved = cNow;
            if (++m_hands.Tries <= 4)
                PathTo(apActor, pThing);
            else
            {
                spdlog::info("The Dragonborn doesn't get to {:X}, {:.0f} left", m_hands.Thing, cLeft);
                m_givenUp = m_hands.Thing;
                LeaveWork(apActor, true);
            }
        }
        return;
    }
    if (cIsSeat && !cSits && !m_hands.IsPlaying && cStill > 5s) // it didn't take him, and he isn't on his way to it any more
    {
        const bool cIsThere = cLeft < 150.f;
        if (++m_hands.Tries <= 3) // once more, from right in front of it when he's somewhere else
        {
            m_hands.Moved = cNow;
            if (cIsThere || m_hands.Tries == 2)
                TakeSeat(apActor, pThing, m_hands.Task);
            else
                PathTo(apActor, pThing);
        }
        else
        {
            if (cIsThere) // never his moves in the air, far from what they're for
            {
                turn(cTowards);
                m_hands.IsPlaying = PlayWork(apActor, m_hands.Task);
            }
            spdlog::info("The Dragonborn has no seat at {:X}, {:.0f} away, animation {}", m_hands.Thing, cLeft, m_hands.IsPlaying);
            if (!m_hands.IsPlaying)
            {
                m_givenUp = m_hands.Thing;
                LeaveWork(apActor, true);
                return;
            }
        }
    }
    if (cIsMeal && cIsSeat && cSits && !m_hands.IsPlaying && cStill > 3s) // he sits, and begins
    {
        const bool cEats = PlayWork(apActor, m_hands.Task);
        m_hands.IsPlaying = true;
        spdlog::info("The Dragonborn sits at {:X} and has something, kind {}, animation {}", m_hands.Thing, m_hands.Task, cEats);
    }
    if (cIsPlant && !m_hands.HasPicked && cNow - m_hands.Began > 1200ms)
    {
        m_hands.HasPicked = true;
        if (!(pThing->flags & kHarvested))
            pThing->Activate(apActor, 0, nullptr, 0, 1);
    }
}

// Off the bench or out of the move he's in, and on
void DragonbornService::LeaveWork(Actor* apActor, bool aIsMine) noexcept
{
    const bool cSits = apActor->actorState.IsInFurniture();
    if (!apActor->IsDead() && m_hands.IsBusy && (m_hands.IsPlaying || (aIsMine && cSits && !apActor->IsInCombat())))
    {
        const bool cLeaves = cSits && (m_hands.Task == NotifyDragonborn::kBed ? Animate(apActor, "IdleBedExitStart") : Animate(apActor, "IdleChairExitStart"));
        if (!cLeaves && !Animate(apActor, "IdleStop"))
            Animate(apActor, "IdleForceDefaultState");
    }
    if (std::exchange(m_isHeld, false))
        Call<Actor, bool>("Actor", "SetDontMove", apActor, false);
    if (apActor->GetActorValue(kSeatValue) != 0.f)
        apActor->SetActorValue(kSeatValue, 0.f);
    if (aIsMine && m_hands.Thing && !apActor->IsDead() && !m_flight.IsOn)
        Call<Actor>("Actor", "EvaluatePackage", apActor);
    m_hands = {};
    m_nextWork = Clock::now() + 2s;
}

void DragonbornService::TakeOff(Actor* apActor, const glm::vec3& acGoal, float aHeight, bool aIsFleeing) noexcept
{
    const bool cIsNew = !m_flight.IsOn;
    if (!cIsNew && !m_flight.IsFleeing && glm::distance(m_flight.Goal, acGoal) < kGoalMoved)
        return;
    m_flight.Goal = acGoal;
    m_flight.Height = std::max({aHeight, acGoal.z + 300.f, cIsNew ? apActor->position.z + 600.f : 0.f});
    m_flight.IsFleeing = aIsFleeing;
    if (!cIsNew)
        return;
    m_flight.IsOn = m_flight.IsClimbing = true;
    m_flight.Speed = kStart;
    m_flight.Since = Clock::now();
    apActor->StopCombat();
    apActor->SetWeaponDrawn(false);
    s_carried = apActor->formID;
    spdlog::info("The Dragonborn takes off, to {:.0f} {:.0f} {:.0f}, {:.0f} high", acGoal.x, acGoal.y, acGoal.z, m_flight.Height);
}

// Up, across, and down in one line to where he wants to be
void DragonbornService::Fly(Actor* apActor, float aDelta) noexcept
{
    const NiPoint3& at = apActor->position;
    const glm::vec3 cHere{at.x, at.y, at.z};
    const glm::vec3 cAcross{m_flight.Goal.x - cHere.x, m_flight.Goal.y - cHere.y, 0.f};
    const float cLeft = glm::length(cAcross);
    const float cAbove = cHere.z - m_flight.Goal.z;
    glm::vec3 step{};
    m_flight.Speed = std::min(kFast, m_flight.Speed + kPush * aDelta);
    if (!m_flight.IsFleeing && cAbove > 0.f && cLeft < cAbove * 1.6f + 200.f)
    {
        const glm::vec3 cWay = m_flight.Goal - cHere;
        const float cFar = glm::length(cWay);
        const float cSpeed = std::min(m_flight.Speed, 160.f + cFar * 0.8f);
        if (cFar <= std::max(30.f, cSpeed * aDelta))
        {
            apActor->ForcePosition(ToPoint(m_flight.Goal));
            Land(apActor);
            return;
        }
        step = cWay * (cSpeed * aDelta / cFar);
    }
    else
    {
        const float cMissing = m_flight.Height - cHere.z;
        m_flight.IsClimbing = m_flight.IsClimbing && cMissing > 60.f;
        if (cLeft > 1.f)
            step = cAcross * (std::min(cLeft, m_flight.Speed * (m_flight.IsClimbing ? 0.6f : 1.f) * aDelta) / cLeft);
        step.z = std::clamp(cMissing, -kUp * aDelta, kUp * aDelta);
    }
    apActor->ForcePosition(ToPoint(cHere + step));
    if (cLeft > 50.f)
        apActor->SetRotation(0.f, 0.f, std::atan2(cAcross.x, cAcross.y));
}

// Above whoever he hunts, out of reach of every sword, always with his face to them
void DragonbornService::Circle(Actor* apActor, const Actor* apBelow, float aDelta) noexcept
{
    m_round = std::fmod(m_round + kRounds * aDelta, 6.28318f);
    const glm::vec3 cHere{apActor->position.x, apActor->position.y, apActor->position.z};
    const glm::vec3 cWay = glm::vec3{apBelow->position.x + kRing * std::sin(m_round), apBelow->position.y + kRing * std::cos(m_round), apBelow->position.z + kOver} - cHere;
    const float cFar = glm::length(cWay);
    m_flight.Speed = std::min(kFast, m_flight.Speed + kPush * aDelta);
    const float cStep = std::min(cFar, std::min(m_flight.Speed, 120.f + cFar) * aDelta);
    if (cFar > 1.f)
        apActor->ForcePosition(ToPoint(cHere + cWay * (cStep / cFar)));
    apActor->SetRotation(0.f, 0.f, std::atan2(apBelow->position.x - cHere.x, apBelow->position.y - cHere.y));
}

// The way the game's own scripts let a bow go off. He looks down at them for the moment it takes
void DragonbornService::Shoot(Actor* apActor, const Actor* apBelow) noexcept
{
    const TESForm* pBow = TESForm::GetById(FormOf(kPlugin, kLightBow));
    TESForm* pArrow = TESForm::GetById(FormOf(kPlugin, kLightArrow));
    if (!pBow || !pArrow)
        return;
    const float cX = apBelow->position.x - apActor->position.x, cY = apBelow->position.y - apActor->position.y, cDown = apActor->position.z - apBelow->position.z;
    const float cYaw = std::atan2(cX, cY);
    apActor->SetRotation(std::atan2(cDown, std::max(1.f, std::hypot(cX, cY))), 0.f, cYaw);
    Call<TESForm, TESObjectREFR*, TESForm*>("Weapon", "Fire", pBow, apActor, pArrow);
    apActor->SetRotation(0.f, 0.f, cYaw);
}

// Whirlwind Sprint: a straight line to whoever he fights, over a fence or a rock, but never through a wall
void DragonbornService::Rush(Actor* apActor, float aDelta, bool aIsMine) noexcept
{
    const auto cNow = Clock::now();
    const glm::vec3 cHere{apActor->position.x, apActor->position.y, apActor->position.z};
    if (m_rush.IsOn)
    {
        m_rush.Done += m_rush.Speed * aDelta;
        const float cPart = std::min(1.f, m_rush.Done / m_rush.Far);
        const bool cIsOver = cPart >= 1.f || !aIsMine || m_flight.IsOn;
        if (aIsMine && !m_flight.IsOn)
        {
            glm::vec3 at = glm::mix(m_rush.From, m_rush.To, cPart);
            at.z += m_rush.High * std::sin(cPart * 3.14159f);
            apActor->ForcePosition(ToPoint(at));
        }
        if (cIsOver)
        {
            m_rush = {};
            if (!m_flight.IsOn)
                s_carried = 0;
        }
        return;
    }
    // Whoever is out of his sight he drops after a moment, and the server's next word sends him at them again
    Actor* pFoe = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    if (!pFoe && m_isHunting && m_foe)
        pFoe = Cast<Actor>(TESForm::GetById(m_foe));
    if (glm::distance(cHere, m_stoodAt) > 60.f || !pFoe)
    {
        m_stoodAt = cHere;
        m_stoodSince = cNow;
    }
    if (!aIsMine || m_flight.IsOn || cNow < m_nextRush || !pFoe || m_looks & NotifyDragonborn::kHealing || apActor->actorState.IsInFurniture())
        return;
    m_nextRush = cNow + 300ms;
    if (pFoe->IsDead() || pFoe->IsDisabled() || !pFoe->GetNiNode() || Is(pFoe, kIsAnimal))
        return;
    const glm::vec3 cWay{pFoe->position.x - cHere.x, pFoe->position.y - cHere.y, pFoe->position.z - cHere.z};
    const float cFar = std::hypot(cWay.x, cWay.y);
    const bool cSeesThem = Ask<bool, Actor, TESObjectREFR*>("Actor", "HasLOS", false, apActor, pFoe);
    const bool cLeaps = m_looks & NotifyDragonborn::kWings && apActor->GetWorldSpace() && cNow - m_stoodSince > kStuck && glm::length(cWay) > 300.f && glm::length(cWay) < kLeapTo;
    if (!cLeaps && (!apActor->IsInCombat() || cFar < kRushFrom || cFar > kRushTo || std::abs(cWay.z) > 60.f + cFar * 0.35f || !cSeesThem))
        return;
    m_nextRush = cNow + (m_looks & NotifyDragonborn::kWrath ? kRushAgainInWrath : kRushAgain);
    m_rush.IsOn = true;
    m_rush.From = cHere;
    m_rush.Far = std::max(1.f, cFar - kRushStops);
    m_rush.To = cHere + glm::vec3{cWay.x * m_rush.Far / std::max(1.f, cFar), cWay.y * m_rush.Far / std::max(1.f, cFar), cWay.z + 12.f};
    m_rush.High = cLeaps ? std::clamp(cFar * 0.3f, 260.f, 900.f) : 45.f;
    m_rush.Speed = cLeaps ? kLeaps : kRushes;
    if (cLeaps)
        m_rush.Far = std::max(m_rush.Far, 700.f); // straight up and down takes its time too
    m_stoodSince = cNow;
    s_carried = apActor->formID;
    apActor->SetRotation(0.f, 0.f, std::atan2(cWay.x, cWay.y));
    CastAt(apActor, kWhirlwinds[cFar < 1000.f ? 0 : cFar < 1800.f ? 1 : 2], nullptr);
    spdlog::info("The Dragonborn {} {:X}, {:.0f} away", cLeaps ? "flies over what is between him and" : "rushes at", pFoe->formID, cFar);
}

void DragonbornService::Land(Actor* apActor) noexcept
{
    spdlog::info("The Dragonborn has landed at {:.0f} {:.0f} {:.0f}", apActor->position.x, apActor->position.y, apActor->position.z);
    m_flight = {};
    s_carried = 0;
    Call<Actor>("Actor", "EvaluatePackage", apActor);
}

// Every game shows them by itself, on whoever it has as his body: nothing about it goes over the net but that he has them
void DragonbornService::ShowWings(Actor* apActor, float aDelta) noexcept
{
    const void* pBody = apActor->GetNiNode();
    if (m_wings.pBody != pBody)
        m_wings = {pBody, -1, 0.f, apActor->position.z};
    const bool cFlies = !apActor->IsDead() && (m_flight.IsOn || (!m_isMover && m_doing == NotifyDragonborn::kFly));
    m_wings.Measured += aDelta;
    if (m_wings.Measured >= 0.25f)
    {
        m_wings.Climbs = (apActor->position.z - m_wings.LastZ) / m_wings.Measured;
        m_wings.LastZ = apActor->position.z;
        m_wings.Measured = 0.f;
    }
    if (cFlies && m_wings.InAir == 0.f)
        Animate(apActor, "IdleTelvanniTowerFloatUp"); // hangs in the air, from Dragonborn.esm
    else if (!cFlies && m_wings.InAir > 0.f)
        Animate(apActor, "IdleForceDefaultState");
    m_wings.InAir = cFlies ? m_wings.InAir + aDelta : 0.f;

    int look = -1;
    if (m_looks & NotifyDragonborn::kWings)
    {
        look = !cFlies ? kRest : m_wings.InAir < kOpens ? kOpen : kBeat;
        // Down on spread wings, and now and then on the way
        if (look == kBeat && (m_wings.Climbs < -90.f || (std::abs(m_wings.Climbs) < 40.f && std::fmod(m_wings.InAir, 7.f) > 4.5f)))
            look = kGlide;
    }
    ShowAs(apActor, look);
}

void DragonbornService::ShowAs(Actor* apActor, int aLook) noexcept
{
    if (aLook == m_wings.Look)
        return;
    const auto cEffect = [](int a) { return a < 0 ? nullptr : TESForm::GetById(FormOf(kPlugin, kFirstWings + a)); };
    if (TESForm* pNew = cEffect(aLook))
        ModEffectService::PlayHere(pNew, apActor, true);
    if (TESForm* pOld = cEffect(m_wings.Look))
        ModEffectService::PlayHere(pOld, apActor, false);
    if ((aLook < 0) != (m_wings.Look < 0))
        spdlog::info("The Dragonborn's wings are {}", aLook < 0 ? "gone" : "there");
    m_wings.Look = aLook;
}

// It goes out when he dies
void DragonbornService::ShowHalo(Actor* apActor) noexcept
{
    const void* pBody = apActor->GetNiNode();
    const bool cHas = m_looks & NotifyDragonborn::kHalo && !apActor->IsDead();
    if (cHas == (m_pHaloOn == pBody))
        return;
    if (TESForm* pEffect = TESForm::GetById(FormOf(kPlugin, kHaloShown)); pEffect && (cHas || m_pHaloOn))
    {
        ModEffectService::PlayHere(pEffect, apActor, cHas);
        spdlog::info("The Dragonborn's halo {}", cHas ? "shines" : "is out");
    }
    m_pHaloOn = cHas ? pBody : nullptr;
}

// Seen from far away for his seven days, and it leaves him step by step. A game saved in the middle of them still has the light on him
void DragonbornService::ShowGlory(Actor* apActor) noexcept
{
    const void* pBody = apActor->GetNiNode();
    const int cStage = apActor->IsDead() ? kNoGlory : m_looks & (NotifyDragonborn::kWrath | NotifyDragonborn::kWings) ? m_looks & NotifyDragonborn::kMild ? kMildGlory : kFullGlory : m_looks & NotifyDragonborn::kGlimmer ? kLastGlory : kNoGlory;
    if (m_glory.pBody == pBody && m_glory.Stage == cStage)
        return;
    const auto cPlay = [apActor](int aStage, bool aIsOn)
    {
        if (TESForm* pEffect = kGloryShown[aStage] ? TESForm::GetById(FormOf(kPlugin, kGloryShown[aStage])) : nullptr)
            ModEffectService::PlayHere(pEffect, apActor, aIsOn);
    };
    cPlay(cStage, true);
    if (m_glory.pBody == pBody)
        cPlay(m_glory.Stage, false);
    if (cStage != kNoGlory || m_glory.pBody == pBody)
        spdlog::info("The Dragonborn's white light {}", cStage == kFullGlory ? "shines" : cStage == kMildGlory ? "shines, his eyes are his own" : cStage == kLastGlory ? "is going, a little is left" : "is out");
    for (const auto& [cId, cHas] : {std::pair{kShining, cStage == kFullGlory || cStage == kMildGlory}, std::pair{kGlimmering, cStage == kLastGlory}})
    {
        TESForm* pLight = TESForm::GetById(FormOf(kPlugin, cId));
        if (!pLight || Ask<bool, Actor, TESForm*>("Actor", "HasSpell", !cHas, apActor, pLight) == cHas)
            continue;
        if (cHas)
            Call<Actor, TESForm*, bool>("Actor", "AddSpell", apActor, pLight, false);
        else
            Ask<bool, Actor, TESForm*>("Actor", "RemoveSpell", false, apActor, pLight);
    }
    m_glory = {pBody, cStage};
}

// How a model sits on the one it hangs on, from CommonLibSSE-NG
struct Seat
{
    float Turned[3][3];
    float At[3];
    float Scale;
};
constexpr size_t kSeat = 0x48; // in every node
constexpr Seat kOnArm{{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}}, {0.f, 0.f, 0.f}, 1.f};
constexpr Seat kOnBack{{{-1.f, 0.f, 0.f}, {0.f, -0.134f, 0.991f}, {0.f, 0.991f, 0.134f}}, {0.f, -8.9f, 5.6f}, 1.f}; // its front looks behind him

void Rehang(NiAVObject* apModel, NiNode* apFrom, NiNode* apTo, const Seat& acSeat) noexcept
{
    using TAttach = void(NiNode*, NiAVObject*, bool);
    using TDetach = void(NiNode*, NiAVObject*);
    InterlockedIncrement(&apModel->refCount); // between the two nobody else may hold it
    (*reinterpret_cast<TDetach***>(apFrom))[0x38](apFrom, apModel);
    *reinterpret_cast<Seat*>(reinterpret_cast<uint8_t*>(apModel) + kSeat) = acSeat;
    if (apTo)
        (*reinterpret_cast<TAttach***>(apTo))[0x35](apTo, apModel, true);
    InterlockedDecrement(&apModel->refCount);
}

// The game leaves a shield on the arm when the weapon goes back in its sheath, his goes on his back
void DragonbornService::HangShield(Actor* apActor) noexcept
{
    static BSFixedString s_arm("SHIELD"), s_spine("NPC Spine2 [Spn2]");
    auto* pBody = apActor->GetNiNode();
    auto* pArm = static_cast<NiNode*>(pBody->GetByName(s_arm));
    auto* pBack = static_cast<NiNode*>(pBody->GetByName(s_spine));
    if (!pArm || !pBack)
        return;
    // Only pointers are compared: a model that the game has thrown away isn't among them any more
    const auto cHangsOn = [](const NiNode* apNode, const void* apModel) -> NiAVObject*
    {
        for (uint16_t i = 0; i < apNode->children.length; ++i)
            if (NiAVObject* pChild = apNode->children.data[i]; pChild && (!apModel || pChild == apModel))
                return pChild;
        return nullptr;
    };
    NiAVObject* pHung = m_pHung ? cHangsOn(pBack, m_pHung) : nullptr;
    const bool cIsAway = apActor->actorState.GetWeaponState() == 0 && !apActor->IsDead();
    if (!pHung && !cIsAway)
        return;
    const bool cHas = Ask<TESForm*, Actor>("Actor", "GetEquippedShield", nullptr, apActor) != nullptr;
    if (pHung && (!cIsAway || !cHas))
    {
        Rehang(pHung, pBack, cHas && !cHangsOn(pArm, nullptr) ? pArm : nullptr, kOnArm);
        m_pHung = nullptr;
    }
    else if (NiAVObject* pShield = !pHung && cHas ? cHangsOn(pArm, nullptr) : nullptr)
    {
        if (!m_pHung)
            spdlog::info("The Dragonborn's shield goes on his back");
        Rehang(pShield, pArm, pBack, kOnBack);
        m_pHung = pShield;
    }
}

// Whoever goes down on their knees has given up: he leaves them be and lays a calm on them, so that whoever is with him doesn't have to fight them either.
// Once in a while only. Who gets up and goes for him again has had their chance.
void DragonbornService::SpareTheFallen(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    for (auto it = m_mercy.begin(); it != m_mercy.end();)
    {
        Actor* pOther = Cast<Actor>(TESForm::GetById(it->first));
        if (cNow > it->second.Until && std::exchange(it->second.IsCalmed, false) && pOther && !pOther->IsDead())
            pOther->SetActorValue(ActorValueInfo::kAggression, it->second.Aggression);
        it = cNow > it->second.Until + kNoSecondMercy ? m_mercy.erase(it) : std::next(it);
    }
    Actor* pEnemy = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    if (!pEnemy || pEnemy->IsDead() || pEnemy->GetExtension()->IsPlayer() || !Is(pEnemy, kIsPerson))
        return;
    const auto it = m_mercy.find(pEnemy->formID);
    if (it != m_mercy.end())
    {
        if (cNow < it->second.Until && !(pEnemy->IsInCombat() && !pEnemy->actorState.IsBleedingOut() && pEnemy->GetCombatTarget() == apActor))
            apActor->StopCombat();
        return;
    }
    if (!pEnemy->actorState.IsBleedingOut())
        return;
    auto& mercy = m_mercy[pEnemy->formID];
    mercy.Until = cNow + kMercyLasts;
    spdlog::info("The Dragonborn has mercy on {:X}, who gave up", pEnemy->formID);
    const auto cName = [](TESForm* apForm)
    {
        const auto* pName = Cast<TESFullName>(apForm);
        return std::string(pName && pName->value.AsAscii() ? pName->value.AsAscii() : "");
    };
    RequestSoul request{};
    request.What = RequestSoul::kYielded;
    request.Nature = static_cast<uint8_t>(m_nature);
    request.Who = ServerIdOf(pEnemy->formID);
    const auto* pNpc = Cast<TESNPC>(pEnemy->baseForm);
    request.Told = (cName(pEnemy->race) + "\t" + (pNpc && pNpc->actorData.actorBaseFlags & 1 ? "female" : "male") + "\t" + cName(pEnemy->baseForm)).c_str();
    if (request.Who)
        m_transport.Send(request);
    apActor->StopCombat();
    CastAt(apActor, kCalm, pEnemy);
    if (!pEnemy->GetExtension()->IsRemote())
    {
        mercy.Aggression = pEnemy->GetActorPermanentValue(ActorValueInfo::kAggression);
        mercy.IsCalmed = true;
        pEnemy->SetActorValue(ActorValueInfo::kAggression, 0.f);
        pEnemy->StopCombat();
    }
}

// Another game runs him and he should be near, but this one has no body to show: put to where the server has him, that makes the game build it anew
void DragonbornService::BringBack(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    TESObjectCELL* pCell = PlayerCharacter::Get() ? PlayerCharacter::Get()->parentCell : nullptr;
    if (!apActor || m_isMover || m_doing == NotifyDragonborn::kAway || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp() || !pCell)
    {
        m_shownLast = cNow;
        return;
    }
    if (cNow - m_shownLast < 15s)
        return;
    m_shownLast = cNow; // the next try as long after
    const auto view = m_world.view<RemoteComponent, InterpolationComponent>();
    for (const auto entity : view)
    {
        if (view.get<RemoteComponent>(entity).CachedRefId != apActor->formID)
            continue;
        const auto& at = view.get<InterpolationComponent>(entity).Position;
        spdlog::warn("The Dragonborn should be near and isn't to be seen, {}, brought to {:.0f} {:.0f} {:.0f}", apActor->IsDisabled() ? "switched off" : "without a body", at.x, at.y, at.z);
        apActor->MoveTo(pCell, at);
        apActor->Enable();
        return;
    }
}

// A player strikes as soon as the last blow is over, the game's own mind walks around first. So whoever stands within reach gets the next one from here
void DragonbornService::Strike(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    Actor* pFoe = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    if (!pFoe || m_flight.IsOn || m_rush.IsOn || m_looks & NotifyDragonborn::kHealing || pFoe->IsDead() || pFoe->IsDisabled() || !pFoe->GetNiNode())
        return;
    const uint32_t cAttack = apActor->actorState.GetAttackState();
    if (cAttack) // the pause begins when this one is over
    {
        static std::minstd_rand s_dice{std::random_device{}()};
        m_nextStrike = cNow + std::chrono::milliseconds(kBetween[m_isStrong] + s_dice() % kBetweenMore[m_isStrong]);
        return;
    }
    if (cNow < m_nextStrike || apActor->actorState.IsKnockedDown() || apActor->actorState.IsInFurniture() || apActor->actorState.IsBleedingOut())
        return;
    const float cX = pFoe->position.x - apActor->position.x, cY = pFoe->position.y - apActor->position.y;
    if (std::hypot(cX, cY) > kArmsReach || std::abs(pFoe->position.z - apActor->position.z) > kArmsHeight)
        return;
    // Nobody who gave up, no animal, no townsman who only gets in his way, nobody who lies stunned
    if (m_mercy.count(pFoe->formID) || pFoe->actorState.IsBleedingOut() || Is(pFoe, kIsAnimal) || (m_isStrong && IsBystander(pFoe)))
        return;
    m_nextStrike = cNow + 200ms;
    if (!apActor->actorState.IsWeaponFullyDrawn())
    {
        if (!apActor->actorState.IsWeaponDrawn() && cNow > m_nextDraw)
        {
            m_nextDraw = cNow + 3s;
            apActor->SetWeaponDrawnEx(true);
        }
        return;
    }
    if (const int cHolds = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 9, apActor, 1); cHolds > 6) // bows, staffs and spells have their own time
        return;
    const float cYaw = std::atan2(cX, cY);
    if (std::abs(std::remainder(cYaw - apActor->rotation.z, 6.2832f)) > 0.45f)
        apActor->SetRotation(0.f, 0.f, cYaw);
    const bool cIsHard = apActor->GetActorValue(ActorValueInfo::kStamina) > kHardCosts && static_cast<int>(cNow.time_since_epoch().count() / 100 % 100) < kHardOnes[m_isStrong];
    auto* pBlow = Cast<BGSAction>(TESForm::GetById(cIsHard ? kHardBlow : kRightBlow));
    if (!pBlow)
        return;
    TESActionData blow(2, apActor, pBlow, nullptr);
    if (ActorMediator::Get()->PerformAction(&blow) && cIsHard)
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kStamina, apActor->GetActorValue(ActorValueInfo::kStamina) - kHardCosts);
}

void DragonbornService::CountSwings(const Actor* apActor) const noexcept
{
    static bool s_hisArm = false, s_myArm = false;
    const auto cStrikes = [](const Actor* apWho, bool& aWas)
    {
        const uint32_t cState = apWho ? apWho->actorState.GetAttackState() : 0;
        const bool cIs = cState > 0 && cState < 8; // 8 and more is a bow
        return !std::exchange(aWas, cIs) && cIs;
    };
    const bool cHe = cStrikes(apActor, s_hisArm), cI = cStrikes(PlayerCharacter::Get(), s_myArm);
    std::lock_guard _(s_fightLock);
    if (s_fight.First == Clock::time_point{})
        return;
    s_fight.Swings += cHe;
    s_fight.Mine += cI;
}

// The game lets nothing that he casts touch somebody whom another player's game moves. So that one is told, and does the same there
void LayStill(Actor* apHim, Actor* apOther, MagicItem* apSpell) noexcept
{
    if (!apOther->GetExtension()->IsRemote())
        return;
    for (EffectItem* pEffect : apSpell->listOfEffects)
    {
        if (!pEffect || !pEffect->pEffectSetting)
            continue;
        MagicTarget::AddTargetData data{};
        data.pCaster = apHim;
        data.pSpell = apSpell;
        data.pEffectItem = pEffect;
        data.fMagnitude = pEffect->data.fMagnitude;
        data.fUnkFloat1 = 1.0f;
        data.eCastingSource = MagicSystem::CastingSource::CASTING_SOURCE_COUNT;
        apOther->magicTarget.AddTarget(data, false, false);
        AddTargetEvent told{};
        told.TargetID = apOther->formID;
        told.CasterID = apHim->formID;
        told.SpellID = apSpell->formID;
        told.EffectID = pEffect->pEffectSetting->formID;
        told.Magnitude = pEffect->data.fMagnitude;
        World::Get().GetRunner().Trigger(told);
    }
}

// Only the game of the player they follow knows them. They get up again a few seconds after it is over
// The game of the player they follow says that it's over, this one moves them
void DragonbornService::OnStillEnds(const NotifyRemoveSpell& acMessage) noexcept
{
    const uint32_t cStillness = FormOf(kPlugin, kStillness);
    if (cStillness == 0 || m_world.GetModSystem().GetGameId(acMessage.SpellId) != cStillness)
        return;
    TESForm* pStillness = TESForm::GetById(cStillness);
    Actor* pOther = Utils::GetByServerId<Actor>(acMessage.TargetId);
    if (!pStillness || !pOther || !pOther->GetNiNode())
        return;
    Ask<bool, Actor, TESForm*>("Actor", "DispelSpell", false, pOther, pStillness);
    spdlog::info("{:X} gets up again, the other game says it's over", pOther->formID);
}

void DragonbornService::Still(Actor* apActor) noexcept
{
    const auto cNow = Clock::now();
    TESForm* pStillness = TESForm::GetById(FormOf(kPlugin, kStillness));
    ProcessLists* const pLists = ProcessLists::Get();
    if (!pStillness || !pLists)
        return;
    if (cNow < m_stillUntil && !apActor->IsDead())
    {
        for (uint32_t i = 0; i < pLists->highActorHandleArray.length; ++i)
        {
            Actor* pOther = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
            if (!pOther || pOther == apActor || pOther == PlayerCharacter::Get() || !pOther->GetNiNode() || pOther->IsDead() || pOther->IsDisabled() || pOther->GetExtension()->IsPlayer())
                continue;
            if (Far(pOther->position, glm::vec3(apActor->position.x, apActor->position.y, apActor->position.z)) > kStillWithin || !Ask<bool, Actor>("Actor", "IsPlayerTeammate", false, pOther))
                continue;
            auto [it, isNew] = m_still.try_emplace(pOther->formID);
            if (!isNew && cNow < it->second)
                continue;
            it->second = cNow + kStillAgain;
            if (isNew)
            {
                spdlog::info("The Dragonborn stills {:X}, who follows this player", pOther->formID);
                std::lock_guard _(s_stillLock);
                s_still.insert(pOther->formID);
            }
            CastAt(apActor, pStillness->formID, pOther);
            if (auto* pSpell = Cast<MagicItem>(pStillness))
                LayStill(apActor, pOther, pSpell);
            pOther->StopCombat();
        }
        return;
    }
    if (m_still.empty())
        return;
    for (const auto& [id, again] : m_still)
        if (Actor* pOther = Cast<Actor>(TESForm::GetById(id)))
        {
            Ask<bool, Actor, TESForm*>("Actor", "DispelSpell", false, pOther, pStillness);
            RemoveSpellEvent told{};
            told.TargetId = id;
            told.SpellId = pStillness->formID;
            m_world.GetRunner().Trigger(told);
        }
    spdlog::info("{} who lay stunned get up again", m_still.size());
    m_still.clear();
    std::lock_guard _(s_stillLock);
    s_still.clear();
}

// The bolt hangs on the body it hits. Whoever looks out of that body sees nothing of it, so for them another one comes down a few steps ahead
void DragonbornService::ShowBolts() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!(m_looks & NotifyDragonborn::kWrath) || !m_bodyId || !pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
    {
        m_wasHit[0] = m_wasHit[1] = false;
        return;
    }
    auto* pSpot = m_spot ? Cast<TESObjectREFR>(TESForm::GetById(m_spot)) : nullptr;
    if (pSpot && (pSpot->IsDeleted() || pSpot->parentCell != pPlayer->parentCell || !pSpot->GetNiNode()))
    {
        static Clock::time_point s_nextMove{};
        if (Clock::now() < s_nextMove)
            return;
        s_nextMove = Clock::now() + 1s;
        if (!pSpot->IsDeleted() && pSpot->parentCell != pPlayer->parentCell)
            pSpot->MoveTo(pPlayer->parentCell, pPlayer->position);
        return;
    }
    if (!pSpot)
    {
        TESForm* pNothing = TESForm::GetById(kNothingThere);
        if (s_prey != 0x14 || !pNothing || !TESForm::GetById(FormOf(kPlugin, kBoltSeen[0])))
            return;
        pSpot = Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, pPlayer, pNothing, 1, false, false);
        m_spot = pSpot ? pSpot->formID : 0;
        return;
    }
    for (int i = 0; i < 2; ++i)
    {
        TESForm* pFelt = TESForm::GetById(FormOf(kPlugin, kBoltFelt[i]));
        const bool cIsHit = pFelt && Ask<bool, Actor, TESForm*>("Actor", "HasMagicEffect", false, pPlayer, pFelt);
        if (std::exchange(m_wasHit[i], cIsHit) || !cIsHit)
            continue;
        TESForm* pBolt = TESForm::GetById(FormOf(kPlugin, kBoltSeen[i]));
        if (!pBolt)
            continue;
        NiPoint3 there = pPlayer->position;
        there.x += std::sin(pPlayer->rotation.z) * kBoltAhead;
        there.y += std::cos(pPlayer->rotation.z) * kBoltAhead;
        pSpot->MoveTo(pPlayer->parentCell, there);
        ModEffectService::PlayHere(pBolt, pSpot, false);
        ModEffectService::PlayHere(pBolt, pSpot, true);
    }
}

void DragonbornService::OnLetter(const NotifyLetter& acMessage) noexcept
{
    const uint32_t cBook = m_world.GetModSystem().GetGameId(acMessage.Book);
    if (!cBook)
        return;
    std::string text = "<font face='$HandwrittenFont'>";
    for (const char* cpText : {acMessage.Title.c_str(), "\n\n", acMessage.Text.c_str()})
    {
        for (; *cpText; ++cpText)
            text += *cpText == '<' ? "(" : *cpText == '>' ? ")" : std::string(1, *cpText); // the menu reads its own marks out of it
    }
    if ((cBook & 0xFFFFFF) >= kFirstBook) // one he wrote himself is called what he called it, a letter is just a letter
    {
        if (auto* pName = Cast<TESFullName>(TESForm::GetById(cBook)))
            pName->value.Set(acMessage.Title.c_str());
    }
    std::lock_guard _(s_lettersLock);
    s_letters[cBook] = text + "</font>";
    if (acMessage.IsNew)
        spdlog::info("A letter from the Dragonborn: {}", acMessage.Title.c_str());
}

void DragonbornService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    for (auto& thing : m_things)
        TakeAway(thing);
    m_things.clear();
    m_isHere = m_isHunting = m_isStrong = m_isMover = false;
    m_worn.clear();
    m_spells.clear();
    m_flight = {};
    m_rush = {};
    s_bodyId = s_carried = s_prey = m_bodyId = 0;
    m_looks = m_doing = m_task = 0;
    m_thing = m_givenUp = 0;
    m_nature = -1;
    m_mercy.clear();
    {
        std::lock_guard _(s_soulLock);
        s_blows.clear();
        s_thefts.clear();
    }
    std::lock_guard _(s_lettersLock);
    s_letters.clear();
}