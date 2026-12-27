#include <TiltedOnlinePCH.h>

#include <Services/DragonbornService.h>
#include <Services/ModEffectService.h>
#include <Services/OwnNature.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyBlessing.h>
#include <Messages/NotifyLetter.h>
#include <Messages/RequestSoul.h>

#include <Components/TESFullName.h>
#include <Forms/SpellItem.h>
#include <Forms/TESFaction.h>
#include <Forms/TESObjectCELL.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Misc/GameVM.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <atomic>
#include <cmath>
#include <map>
#include <mutex>

namespace
{
using Clock = std::chrono::steady_clock;

constexpr float kGoalMoved = 60.f;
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
constexpr uint32_t kSpellForm = 22; // a form's type
constexpr float kRival = 2500.f;
constexpr uint32_t kPlayersAllies = 0x5A1A4; // a faction
constexpr uint32_t kRobe = 0xBACF3, kSandals = 0x3CA00; // his outfit
constexpr float kStrength[] = {0.f, 5000.f, 3000.f}, kWeakness[] = {0.f, 300.f, 400.f}; // health (the server says how much), magicka, stamina
constexpr float kFlees = 0.1f; // of his health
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
constexpr float kSwift = 115.f, kSwiftInWrath = 135.f;          // where 100 is any other man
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
};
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
    };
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
    m_blessingConnection = aDispatcher.sink<NotifyBlessing>().connect<&DragonbornService::OnBlessing>(this);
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
    const Actor* pNamed = acMessage.Doing == NotifyDragonborn::kHunt ? Utils::GetByServerId<Actor>(acMessage.PlayerServerId) : nullptr;
    s_prey = pNamed ? pNamed->formID : 0;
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

    if (acMessage.Doing == NotifyDragonborn::kFly)
        TakeOff(pActor, acMessage.Goal, acMessage.Height, false);
    else if (m_flight.IsOn && (!m_flight.IsFleeing || Clock::now() - m_flight.Since > 8s)) // the server says that he has arrived
        Land(pActor);

    TakeSides(pActor, acMessage.Doing != NotifyDragonborn::kHunt && !(acMessage.Looks & NotifyDragonborn::kWrath));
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
            m_nextTurn = Clock::now() + 6s;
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
    const bool cIsStrong = m_looks & NotifyDragonborn::kWrath;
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
    // He was a carpenter: his hands do something without a blade, and nobody walks faster
    for (const auto& [cId, cValue] : {std::pair{ActorValueInfo::kSpeedMult, cIsStrong ? kSwiftInWrath : kSwift}, std::pair{ActorValueInfo::kUnarmedDamage, kFists}})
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
    const Actor* pMaster = apHitter->formID == cHim ? nullptr : apHitter->GetCommandingActor(); // the atronach he calls does what he wants
    const bool cIsHis = apHitter->formID == cHim || (pMaster && pMaster->formID == cHim);
    if (!cIsHis && apVictim->formID != cHim)
        return aDamage;
    Actor* pVictim = const_cast<Actor*>(apVictim);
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

void DragonbornService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    TellSoul();
    Actor* pActor = m_bodyId ? Cast<Actor>(TESForm::GetById(m_bodyId)) : nullptr;
    if (!pActor || pActor->IsDisabled() || !pActor->GetNiNode() || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
    {
        m_wings = {};
        m_pHaloOn = nullptr;
        m_glory = {};
        m_hands = {};
        return;
    }
    {
        std::lock_guard _(s_fightLock);
        if (s_fight.Given + s_fight.Taken && Clock::now() - s_fight.Last > 6s)
        {
            spdlog::info("The Dragonborn's fight, last with {:X}: {} blows given, {:.0f} in all, {:.0f} of it over time, {} taken, {:.0f} in all, {:.0f} of it over time, the hardest {:.0f}, health {:.0f} of {:.0f}{}", s_fight.With, s_fight.Given, s_fight.Gave, s_fight.Burned, s_fight.Taken, s_fight.Took, s_fight.Burns, s_fight.Hardest,
                         pActor->GetActorValue(ActorValueInfo::kHealth), pActor->GetActorPermanentValue(ActorValueInfo::kHealth), pActor->IsDead() ? ", dead" : "");
            s_fight = {};
        }
    }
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
        Fly(pActor, cDelta);
    Rush(pActor, cDelta, cIsMine);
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
    }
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
        const bool cShows = !cSits && cLeft < kReach && cStill > (cIsSeat ? 8s : 1s);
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
                pThing->Activate(apActor, 0, nullptr, 0, 1);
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
                pThing->Activate(apActor, 0, nullptr, 0, 1);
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
        const bool cLeaves = cSits && Animate(apActor, "IdleChairExitStart");
        if (!cLeaves && !Animate(apActor, "IdleStop"))
            Animate(apActor, "IdleForceDefaultState");
    }
    if (std::exchange(m_isHeld, false))
        Call<Actor, bool>("Actor", "SetDontMove", apActor, false);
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
    const int cStage = apActor->IsDead() ? kNoGlory : m_looks & NotifyDragonborn::kWrath ? m_looks & NotifyDragonborn::kMild ? kMildGlory : kFullGlory : m_looks & NotifyDragonborn::kGlimmer ? kLastGlory : kNoGlory;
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
    m_isHere = m_isHunting = m_isStrong = m_isMover = false;
    m_worn.clear();
    m_spells.clear();
    m_flight = {};
    m_rush = {};
    s_bodyId = s_carried = s_prey = m_bodyId = 0;
    m_looks = m_doing = m_task = 0;
    m_thing = m_givenUp = 0;
    m_nature = -1;
    {
        std::lock_guard _(s_soulLock);
        s_blows.clear();
        s_thefts.clear();
    }
    std::lock_guard _(s_lettersLock);
    s_letters.clear();
}