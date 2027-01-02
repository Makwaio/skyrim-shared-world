#include <TiltedOnlinePCH.h>

#include <Services/BattleBoard.h>
#include <Services/BattleService.h>
#include <Services/GateService.h>
#include <Interface/IMenu.h>
#include <Services/HandsService.h>
#include <Services/ImguiService.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/RequestGate.h>
#include <Structs/BattleSide.h>
#include <Structs/GridCellCoords.h>

#include <Events/EventDispatcher.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <imgui.h>

#include <array>
#include <atomic>
#include <cmath>
#include <random>

namespace
{
using Clock = std::chrono::steady_clock;

constexpr uint32_t kTamriel = 0x3C;
constexpr auto kLooks = 200ms;
constexpr auto kBetweenTolls = 6s;
constexpr float kHeard = 9000.f; // so far from a gate the bell of its place is heard
constexpr auto kDoorAgain = 1500ms;
constexpr auto kPassAgain = 6s;
constexpr auto kFades = 350ms;
constexpr float kReach = 330.f;          // from the middle of a gate two men wide
constexpr float kReachRam = 280.f;
constexpr float kFaces = 0.45f;          // cosine: whoever strikes has to look at it
constexpr float kShows = 6000.f;         // how far away its health is seen
constexpr uint32_t kPlainBlow = 12;

// Pictures of the ram, in our own plugin. Without it there is no picture, everything else goes on
constexpr const char* kRamPlugin = "TogetherSiege.esp";
constexpr uint32_t kFrame = 0x800, kLog = 0x801, kWreck = 0x802, kDebris = 0x803;
constexpr uint32_t kTrebuchet = 0x804, kStone = 0x805, kStoneHit = 0x806;
constexpr auto kLetsGo = 700ms;          // from the pull until the stone leaves the arm
constexpr auto kStoneFlies = 3300ms;
constexpr float kArmHigh = 330.f, kReachTrebuchet = 330.f;
constexpr int32_t kKeyframed = 4;
constexpr float kAhead = 0.2f;
constexpr auto kMoveEvery = 80ms;
constexpr float kLogHigh = 150.f;        // where the log hangs
constexpr float kDrawsBack = 100.f, kSlams = 28.f; // from where it rests, a hand in front of the gate
constexpr auto kBack = 900ms, kSlam = 250ms, kRests = 700ms;
// Where the men of a ram are, seen from it: to the right and ahead. The first one leads
struct Slot
{
    float Right, Ahead;
};
constexpr Slot kSlots[] = {{-160.f, 96.f}, {160.f, 96.f}, {-160.f, -4.f}, {160.f, -4.f}, {-160.f, -104.f}, {160.f, -104.f}, {-45.f, -268.f}, {45.f, -268.f}};
constexpr Slot kWinch[] = {{-205.f, -120.f}, {205.f, -120.f}}; // the men of a trebuchet, seen from it
constexpr float kWinchOut = 150.f, kWinchHigh = 100.f, kCranks = 24.f;
constexpr float kBarBehind = 34.f;              // a side man stands so far behind the bar they hold
constexpr float kBarHigh = -38.f;               // the bars of the log, from its middle
constexpr float kRearBar = -235.f, kRearHigh = 108.f, kHandsAt = 163.f;
constexpr float kTakesHold = 750.f;             // so close to a ram somebody takes a place at it, the way there is a straight line
constexpr float kIsAtIt = 140.f, kStillLeads = 260.f; // from their place
constexpr auto kLateFor = 14s, kNotAgain = 25s;
constexpr float kAtSlot = 75.f;                 // so near somebody has to be to reach
constexpr float kSways = 0.7f;                  // of the log's way the body goes along, the arms do the rest

constexpr uint32_t kFireKeyword = 0x1CEAD; // MagicDamageFire

// What other threads may ask: the form id of every gate the server keeps
constexpr size_t kMost = 256; // NotifyGates has a byte for the number of a gate
std::array<std::atomic<uint32_t>, kMost> s_gates{};
std::array<std::atomic<uint32_t>, CityGate::kMostBells> s_bells{}; // the alarm bells of this game
std::atomic<bool> s_hasGates{};
thread_local bool s_isOurs = false; // this door moves because we say so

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

NiPoint3 ToPoint(const CityGate::Point& acAt) noexcept
{
    NiPoint3 at{};
    at.x = static_cast<float>(acAt.X);
    at.y = static_cast<float>(acAt.Y);
    at.z = static_cast<float>(acAt.Z);
    return at;
}

float Flat(const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    return std::hypot(acA.x - acB.x, acA.y - acB.y);
}

TESObjectCELL* CellAt(const NiPoint3& acAt) noexcept
{
    auto* pWorld = Cast<TESWorldSpace>(TESForm::GetById(kTamriel));
    const auto cCoords = GridCellCoords::CalculateGridCellCoords(acAt.x, acAt.y);
    return pWorld ? pWorld->GetCellForMove(cCoords.X, cCoords.Y) : nullptr;
}

bool IsUnderSky(const TESObjectREFR* apWho) noexcept
{
    const auto* pWorld = apWho ? apWho->GetWorldSpace() : nullptr;
    return pWorld && pWorld->formID == kTamriel;
}

bool Looks(const TESObjectREFR* apWho, const NiPoint3& acAt) noexcept
{
    const float cX = acAt.x - apWho->position.x, cY = acAt.y - apWho->position.y, cLong = std::hypot(cX, cY);
    return cLong < 60.f || (std::sin(apWho->rotation.z) * cX + std::cos(apWho->rotation.z) * cY) / cLong > kFaces;
}

TESForm* PieceOf(uint32_t aId) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(kRamPlugin);
    return pMod && pMod->IsLoaded() ? TESForm::GetById(pMod->GetFormId(aId)) : nullptr;
}

// Every hit there is. Whether it meets a door or a ram shows below
struct HitSink final : BSTEventSink<TESHitEvent>
{
    BSTEventResult OnEvent(const TESHitEvent* apEvent, const EventDispatcher<TESHitEvent>*) override
    {
        if (!apEvent || !apEvent->hit || !apEvent->hitter || (!s_hasGates && !BattleService::HasTowers()) || apEvent->hitter != PlayerCharacter::Get() || apEvent->hit->formType == Actor::Type)
            return BSTEventResult::kOk;
        // After the two of them: the form it was done with, and its projectile
        const auto* pIds = reinterpret_cast<const uint32_t*>(apEvent + 1);
        World::Get().GetRunner().Queue([id = apEvent->hit->formID, source = pIds[0], projectile = pIds[1]]() {
            if (auto* pHit = Cast<TESObjectREFR>(TESForm::GetById(id)))
                World::Get().ctx().at<GateService>().OnHit(pHit, PlayerCharacter::Get(), source, projectile);
        });
        return BSTEventResult::kOk;
    }
};
HitSink s_hits;
} // namespace

GateService::GateService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_gates(CityGate::All().size())
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&GateService::OnUpdate>(this);
    m_disconnectConnection = aDispatcher.sink<DisconnectedEvent>().connect<&GateService::OnDisconnected>(this);
    m_gatesConnection = aDispatcher.sink<NotifyGates>().connect<&GateService::OnGates>(this);
    m_drawConnection = aImgui.OnDraw.connect<&GateService::OnDraw>(this);
    EventDispatcherManager::Get()->hitEvent.RegisterSink(&s_hits);
}

GateService::~GateService() noexcept = default;

// ---- The door ----------------------------------------------------------------------------------------------------------------

bool GateService::IsGate(uint32_t aFormId) noexcept
{
    if (!s_hasGates || !aFormId)
        return false;
    return std::any_of(s_gates.begin(), s_gates.end(), [&](const auto& acId) { return acId.load(std::memory_order_relaxed) == aFormId; });
}

GateService::Answer GateService::OnActivate(const TESObjectREFR* apDoor, const Actor* apActor) noexcept
{
    // An alarm bell: the server rings it, for everybody
    for (size_t i = 0; apDoor && apDoor->formID && i < s_bells.size(); ++i)
    {
        if (s_bells[i] != apDoor->formID)
            continue;
        if (apActor && apActor == PlayerCharacter::Get())
            World::Get().GetRunner().Queue([i]() { World::Get().ctx().at<GateService>().Pull(i); });
        return Answer::kDone;
    }
    if (!apDoor || !IsGate(apDoor->formID))
        return Answer::kNoGate;
    if (s_isOurs)
        return Answer::kGame;
    if (apActor)
    {
        World::Get().GetRunner().Queue([door = apDoor->formID, actor = apActor->formID]() {
            for (size_t i = 0; i < kMost; ++i)
            {
                if (s_gates[i] == door)
                    World::Get().ctx().at<GateService>().AskedAt(i, actor);
            }
        });
    }
    return Answer::kDone;
}

TESObjectREFR* GateService::DoorOf(size_t aGate) const noexcept
{
    const CityGate& cGate = CityGate::All()[aGate];
    const Mod* pMod = ModManager::Get()->GetByName(cGate.cpPlugin);
    return pMod && pMod->IsLoaded() ? Cast<TESObjectREFR>(TESForm::GetById(pMod->GetFormId(cGate.FormId))) : nullptr;
}

void GateService::KeepDoor(size_t aGate, Clock::time_point aNow) noexcept
{
    Known& known = m_gates[aGate];
    TESObjectREFR* pDoor = DoorOf(aGate);
    s_gates[aGate] = known.Is && pDoor ? pDoor->formID : 0;
    if (!pDoor || !known.Is || aNow < known.NextTry)
        return;
    const auto cIs = static_cast<State>(known.Is->Is);
    // A village's gate hangs on the switch of its walls: it can't be taken away by itself, or shown before they are
    const bool cHangs = CityGate::All()[aGate].Hides != 0;
    if (cHangs && pDoor->IsDisabled())
        return;
    if (CityGate::All()[aGate].IsWall && cIs != State::kBroken && !pDoor->IsDisabled())
        return; // it looks like the wall it is part of
    if (cIs == State::kBroken && !cHangs && CityGate::All()[aGate].FormId != 0x4BA5) /* the city mod has a switch over it: left hanging open */
    {
        if (!pDoor->IsDisabled())
        {
            spdlog::info("Gates: {} is broken, the door goes away", CityGate::All()[aGate].cpName);
            pDoor->Disable();
            known.NextTry = aNow + kDoorAgain;
        }
        return;
    }
    if (pDoor->IsDisabled())
    {
        spdlog::info("Gates: {} stands again", CityGate::All()[aGate].cpName);
        pDoor->Enable();
        known.NextTry = aNow + kDoorAgain;
        return;
    }
    if (!pDoor->GetNiNode())
        return;
    const auto cDoor = pDoor->GetOpenState();
    const bool cWants = cIs != State::kShut; // a broken one that stays is left hanging open
    if (cDoor == TESObjectREFR::kNone || cWants == (cDoor == TESObjectREFR::kOpen || cDoor == TESObjectREFR::kOpening))
    {
        known.Tries = 0;
        return;
    }
    known.NextTry = aNow + kDoorAgain * std::min(++known.Tries, 20u);
    s_isOurs = true;
    Call<TESObjectREFR, bool>("ObjectReference", "SetOpen", pDoor, cWants);
    s_isOurs = false;
    if (known.Tries == 1)
        spdlog::info("Gates: {} is {} now", CityGate::All()[aGate].cpName, cWants ? "open" : "shut");
}

// Somebody has their hand on it
void GateService::AskedAt(size_t aGate, uint32_t aActorId) noexcept
{
    auto* pActor = Cast<Actor>(TESForm::GetById(aActorId));
    const CityGate& cGate = CityGate::All()[aGate];
    if (!pActor || pActor->IsDead() || !m_gates[aGate].Is || !IsUnderSky(pActor))
        return;
    const auto cNow = Clock::now();
    const bool cIsPlayer = pActor == PlayerCharacter::Get();
    const auto cIs = static_cast<State>(m_gates[aGate].Is->Is);
    if (cGate.IsWall)
    {
        if (cIsPlayer)
            Utils::ShowHudMessage("This stretch of the wall is weak. A battering ram or a trebuchet could bring it down");
        return;
    }
    if (cIs != State::kShut)
    {
        if (cIsPlayer && cIs == State::kOpen)
            Utils::ShowHudMessage("The guards see to the gates");
        return;
    }
    if (!cIsPlayer && (!pActor->GetExtension() || pActor->GetExtension()->IsRemote())) // that player's game says
        return;
    if (auto& next = m_passed[aActorId]; cNow < next)
        return;
    else
        next = cNow + (cIsPlayer ? 2s : kPassAgain);
    // The leaf of a shut gate stands a step before the point of its door, so close to it the way somebody looks tells the side
    const double cX = cGate.Outside.X - cGate.Inside.X, cY = cGate.Outside.Y - cGate.Inside.Y;
    const double cPast = ((pActor->position.x - cGate.At.X) * cX + (pActor->position.y - cGate.At.Y) * cY) / std::max(1., std::hypot(cX, cY)); // how far on the outer side
    const bool cIsOut = std::abs(cPast) < 150. ? std::sin(pActor->rotation.z) * cX + std::cos(pActor->rotation.z) * cY > 0. : cPast < 0.;
    if (!cIsOut && (cIsPlayer ? !(m_gates[aGate].Is->Flags & NotifyGates::kLetsIn) : m_world.ctx().at<BattleService>().IsStorming(aActorId)))
    {
        if (cIsPlayer)
            Utils::ShowHudMessage("The gates are barred. Break them down, or bring a battering ram");
        return;
    }
    if (cIsOut && !cIsPlayer && m_world.ctx().at<BattleService>().HoldsInside(aActorId))
        return; // the enemy has to come in
    if (cIsPlayer)
    {
        Utils::ShowHudMessage(cIsOut ? "A guard lets you out through the small door" : "A guard lets you in through the small door");
        FadeOutGame(true, true, 0.25f, true, 0.f);
        m_passes.push_back({aActorId, aGate, cIsOut, cNow + kFades});
        return;
    }
    Let({aActorId, aGate, cIsOut, cNow});
}

void GateService::Let(const Pass& acPass) noexcept
{
    static std::minstd_rand s_random{std::random_device{}()};
    auto* pActor = Cast<Actor>(TESForm::GetById(acPass.ActorId));
    const CityGate& cGate = CityGate::All()[acPass.Gate];
    NiPoint3 to = ToPoint(acPass.IsOut ? cGate.Outside : cGate.Inside);
    // Beside each other when several come through
    std::uniform_real_distribution<float> aside(-70.f, 70.f);
    const float cX = static_cast<float>(cGate.Outside.X - cGate.Inside.X), cY = static_cast<float>(cGate.Outside.Y - cGate.Inside.Y), cLong = std::max(1.f, std::hypot(cX, cY)), cBeside = aside(s_random);
    to.x += cY / cLong * cBeside;
    to.y -= cX / cLong * cBeside;
    to.z += 10.f;
    TESObjectCELL* pCell = CellAt(to);
    if (pActor && pCell && !pActor->IsDead())
        pActor->MoveTo(pCell, to);
    if (pActor == PlayerCharacter::Get())
        FadeOutGame(false, true, 0.5f, true, 0.3f);
}

bool GateService::IsShutIn(size_t aPlace) const noexcept
{
    const auto cGates = CityGate::Of(aPlace), cWalls = CityGate::WallsOf(aPlace);
    return !cGates.empty() && std::all_of(cGates.begin(), cGates.end(), [&](const CityGate& acGate) { const auto& cIs = m_gates[acGate.GetIndex()].Is; return cIs && static_cast<State>(cIs->Is) == State::kShut; }) &&
           std::none_of(cWalls.begin(), cWalls.end(), [&](const CityGate& acWall) { const auto& cIs = m_gates[acWall.GetIndex()].Is; return cIs && static_cast<State>(cIs->Is) == State::kBroken; });
}

const CityGate* GateService::InTheWay(size_t aPlace, const NiPoint3& acAt) const noexcept
{
    const CityGate *pNearest = nullptr, *pBeside = nullptr;
    float beside = 600.f;
    for (const CityGate& acWall : CityGate::WallsOf(aPlace)) // a hole in the wall is a way in as well
    {
        if (const auto& cIs = m_gates[acWall.GetIndex()].Is; cIs && static_cast<State>(cIs->Is) == State::kBroken)
            return nullptr;
    }
    for (const CityGate& acGate : CityGate::Of(aPlace))
    {
        const auto& cIs = m_gates[acGate.GetIndex()].Is;
        if (!cIs || static_cast<State>(cIs->Is) != State::kShut) // one way in is enough
            return nullptr;
        if (const float cAway = Flat(ToPoint(acGate.At), acAt); cAway < beside)
        {
            beside = cAway;
            pBeside = &acGate;
        }
        // With several of them everybody goes to the one a ram comes to, unless they stand at another
        if (!pNearest || Flat(ToPoint(acGate.Outside), acAt) * 2.f < Flat(ToPoint(pNearest->Outside), acAt))
            pNearest = &acGate;
    }
    // In front of a gate it's the side of it that counts, everywhere else the ring of the walls
    const bool cIsOutside = pBeside ? pBeside->IsOutside(acAt.x, acAt.y) : !CityGate::IsWalledIn(aPlace, acAt.x, acAt.y);
    return cIsOutside ? pNearest : nullptr;
}

const CityGate* GateService::GapNear(size_t aPlace, const NiPoint3& acAt) const noexcept
{
    const CityGate* pBest = nullptr;
    const auto cLook = [&](const CityGate& acGate, bool aIsWall) {
        const auto& cIs = m_gates[acGate.GetIndex()].Is;
        if (!cIs || static_cast<State>(cIs->Is) == State::kShut || (aIsWall && static_cast<State>(cIs->Is) != State::kBroken))
            return;
        if (!pBest || Flat(ToPoint(acGate.At), acAt) < Flat(ToPoint(pBest->At), acAt))
            pBest = &acGate;
    };
    for (const CityGate& acGate : CityGate::Of(aPlace))
        cLook(acGate, false);
    for (const CityGate& acWall : CityGate::WallsOf(aPlace))
        cLook(acWall, true);
    return pBest;
}

const CityGate* GateService::PickGate(size_t aPlace, const NiPoint3& acAt, uint32_t aGroup, uint32_t aSides, const CityGate* apLast, uint32_t aNoWay) const noexcept
{
    constexpr float kFurther = 9000.f; // than the closest one, nobody walks around a whole city for it
    constexpr size_t kSplit = 3;
    const CityGate* pRammed = nullptr;
    for (const auto& [_, ram] : m_rams)
    {
        if (ram.Is.Is < 2 && (aSides >> ram.Is.Side & 1u) && CityGate::All()[ram.Is.Gate].Place == aPlace)
            pRammed = &CityGate::All()[ram.Is.Gate];
    }
    const auto cHasNoWay = [&](const CityGate& acGate) { return (aNoWay >> (acGate.Number & 31u) & 1u) != 0; };
    if (pRammed && cHasNoWay(*pRammed))
        pRammed = nullptr;
    std::vector<std::pair<float, const CityGate*>> others;
    float nearest = 1e9f;
    for (const CityGate& acGate : CityGate::Of(aPlace))
    {
        if (cHasNoWay(acGate))
            continue;
        const float cAway = Flat(ToPoint(acGate.Outside), acAt);
        nearest = std::min(nearest, cAway);
        const auto& cIs = m_gates[acGate.GetIndex()].Is;
        if (&acGate != pRammed)
            others.emplace_back(cAway * (0.6f + 0.4f * static_cast<float>(cIs ? cIs->Health : 1000u) / 1000.f), &acGate);
    }
    std::erase_if(others, [&](const auto& acOne) { return Flat(ToPoint(acOne.second->Outside), acAt) > nearest + kFurther; });
    std::sort(others.begin(), others.end());
    if (pRammed && (others.empty() || aGroup % 4 != 3))
        return pRammed;
    if (others.empty())
        return nullptr;
    if (apLast && apLast != pRammed && std::any_of(others.begin(), others.end(), [&](const auto& acOne) { return acOne.second == apLast; }))
        return apLast;
    return others[aGroup / 4 % std::min(others.size(), kSplit)].second;
}

bool GateService::AreApart(size_t aPlace, const NiPoint3& acA, const NiPoint3& acB) const noexcept
{
    return (InTheWay(aPlace, acA) != nullptr) != (InTheWay(aPlace, acB) != nullptr);
}

bool GateService::NeedsHim(size_t aPlace, const Actor& acActor, uint32_t aSides) const noexcept
{
    constexpr float kComesFrom = 7000.f;
    const auto cMine = m_mine.find(acActor.formID);
    for (const auto& [id, ram] : m_rams)
    {
        const CityGate& cGate = CityGate::All()[ram.Is.Gate];
        if (cGate.Place != aPlace || ram.Is.Is >= 2 || ram.Way < 0. || !(aSides >> ram.Is.Side & 1u))
            continue;
        if (cMine != m_mine.end() && cMine->second.RamId == id)
            return true;
        const auto cCrew = std::count_if(m_mine.begin(), m_mine.end(), [&](const auto& acOne) { return acOne.second.RamId == id; });
        if (static_cast<size_t>(cCrew) < std::size(kSlots) && Flat(ToPoint(cGate.Along(ram.Way)), acActor.position) < kComesFrom)
            return true;
    }
    return false;
}

std::optional<GateService::Pick> GateService::RamFor(const CityGate& acGate, const Actor& acActor, uint32_t aSides) const noexcept
{
    std::vector<std::pair<uint32_t, const Ram*>> here;
    for (const auto& [id, ram] : m_rams)
    {
        if (&CityGate::All()[ram.Is.Gate] == &acGate && ram.Is.Is < 2 && ram.Way >= 0.)
            here.emplace_back(id, &ram);
    }
    std::sort(here.begin(), here.end());
    const auto cMine = m_mine.find(acActor.formID);
    std::optional<Pick> first;
    for (size_t i = 0; i < here.size(); ++i)
    {
        const Ram& ram = *here[i].second;
        if (!(aSides >> ram.Is.Side & 1u))
            continue;
        const uint32_t cId = here[i].first;
        Pick cPick{cId, ToPoint(acGate.Along(ram.Way)), i};
        // The one in front gets its men first: those behind it can't get past
        const auto cOthers = std::count_if(m_mine.begin(), m_mine.end(), [&](const auto& acOne) { return acOne.second.RamId == cId && acOne.first != acActor.formID; });
        if (static_cast<size_t>(cOthers) < std::size(kSlots))
            return cPick;
        cPick.IsFull = cMine == m_mine.end() || cMine->second.RamId != cId;
        if (!first || (cMine != m_mine.end() && cMine->second.RamId == cId))
            first = cPick;
    }
    return first;
}

void GateService::Pull(size_t aBell) noexcept
{
    const auto cBells = CityGate::Bells();
    if (aBell >= cBells.size())
        return;
    RequestGate request{};
    request.Gate = cBells[aBell].Place;
    request.With = RequestGate::kRing;
    m_transport.Send(request);
    spdlog::info("Gates: the bell of place {} is pulled", static_cast<int>(cBells[aBell].Place));
}

// ---- Hits --------------------------------------------------------------------------------------------------------------------

void GateService::Strike(size_t aGate, uint32_t aRam, Hit aWith, uint32_t aDamage) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextSent) // a stream of fire hits all the time
        return;
    m_nextSent = cNow + 120ms;
    RequestGate request{};
    request.Gate = static_cast<uint8_t>(aGate);
    request.Ram = aRam;
    request.With = static_cast<uint8_t>(aWith);
    request.Damage = aDamage;
    m_transport.Send(request);
    spdlog::info("Gates: hit {} {} with {} for {}", aRam ? "ram" : "gate", aRam ? aRam : static_cast<uint32_t>(aGate), static_cast<int>(aWith), aDamage);
}

void GateService::OnHit(TESObjectREFR* apHit, const TESObjectREFR* apHitter, uint32_t aSource, uint32_t aProjectile) noexcept
{
    const auto cGate = std::find_if(s_gates.begin(), s_gates.end(), [&](const auto& acId) { return acId == apHit->formID; });
    const auto cRam = std::find_if(m_rams.begin(), m_rams.end(), [&](const auto& acRam) { return apHit->formID == acRam.second.FrameId || apHit->formID == acRam.second.LogId; });
    const uint32_t cTower = cGate == s_gates.end() && cRam == m_rams.end() ? m_world.ctx().at<BattleService>().TowerOf(apHit->formID) : 0;
    if (cGate == s_gates.end() && cRam == m_rams.end() && !cTower)
        return;
    m_heardHit = Clock::now();
    const TESForm* pSource = TESForm::GetById(aSource);
    Hit with = Hit::kHand;
    uint32_t damage = kPlainBlow;
    if (pSource && pSource->formType == FormType::Weapon)
    {
        const int32_t cHolds = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, static_cast<const Actor*>(apHitter), 1);
        with = cHolds == 7 || cHolds == 12 ? Hit::kArrow : cHolds == 5 ? Hit::kGreatsword : cHolds == 3 || cHolds == 6 ? Hit::kAxe : cHolds == 4 ? Hit::kBlunt : cHolds == 1 || cHolds == 2 ? Hit::kBlade : Hit::kHand;
        // TESAttackDamageForm of a weapon, behind its weight
        if (const uint16_t cDamage = *reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(pSource) + 0xC8); cDamage && cDamage < 1000 && with != Hit::kHand)
            damage = cDamage;
    }
    else if (pSource)
    {
        const auto* pKeyword = TESForm::GetById(kFireKeyword);
        with = pKeyword && Ask<bool, TESForm>("Form", "HasKeyword", false, pSource, static_cast<const BGSKeyword*>(static_cast<const void*>(pKeyword))) ? Hit::kFire : Hit::kSpell;
        damage = 25;
    }
    if (aProjectile && with != Hit::kSpell && with != Hit::kFire)
        with = Hit::kArrow;
    Strike(cGate == s_gates.end() ? 0 : static_cast<size_t>(cGate - s_gates.begin()), cTower ? NotifyGates::kPostIds + cTower : cRam == m_rams.end() ? 0 : cRam->first, with, damage);
}

// Should the game not tell of hits on doors: a swing that ends in front of one
void GateService::WatchSwing(Clock::time_point aNow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint32_t cSwing = pPlayer->actorState.GetAttackState();
    const uint32_t cWas = std::exchange(m_swing, cSwing);
    if (cSwing != 3 || cWas == 3 || !IsUnderSky(pPlayer)) // the moment it meets something
        return;
    const auto cStruck = [&](size_t aGate, uint32_t aRam) {
        const int32_t cHolds = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, static_cast<const Actor*>(pPlayer), 1);
        if (cHolds == 7 || cHolds == 12 || cHolds == 8 || cHolds == 9)
            return;
        World::Get().GetRunner().Queue([this, aGate, aRam, cHolds]() {
            if (Clock::now() - m_heardHit > 400ms)
                Strike(aGate, aRam, cHolds == 5 ? Hit::kGreatsword : cHolds == 3 || cHolds == 6 ? Hit::kAxe : cHolds == 4 ? Hit::kBlunt : cHolds == 1 || cHolds == 2 ? Hit::kBlade : Hit::kHand, kPlainBlow);
        });
    };
    if (const uint32_t cTower = m_world.ctx().at<BattleService>().TowerBefore(pPlayer))
        return cStruck(0, NotifyGates::kPostIds + cTower);
    for (const auto& [id, ram] : m_rams)
    {
        if (ram.Is.Is == NotifyGates::kTrebuchet)
        {
            const CityGate::StoneSpot* pSpot = id < NotifyGates::kCampIds ? CityGate::StoneSpotOf(ram.Is.Gate) : nullptr;
            if (pSpot && Flat(ToPoint(pSpot->At), pPlayer->position) < kReachTrebuchet && Looks(pPlayer, ToPoint(pSpot->At)))
                return cStruck(0, id);
            continue;
        }
        const NiPoint3 cAt = ToPoint(CityGate::All()[ram.Is.Gate].Along(std::max(0., ram.Way)));
        if (ram.Is.Is < 2 && Flat(cAt, pPlayer->position) < kReachRam && Looks(pPlayer, cAt))
            return cStruck(0, id);
    }
    for (size_t i = 0; i < m_gates.size(); ++i)
    {
        const NiPoint3 cAt = ToPoint(CityGate::All()[i].At);
        if (m_gates[i].Is && static_cast<State>(m_gates[i].Is->Is) == State::kShut && Flat(cAt, pPlayer->position) < kReach && Looks(pPlayer, cAt))
            return cStruck(i, 0);
    }
}

// ---- The ram -----------------------------------------------------------------------------------------------------------------

TESObjectREFR* GateService::KeepPiece(uint32_t& aRefId, uint32_t aBase, const NiPoint3& acAt) noexcept
{
    auto* pRef = aRefId ? Cast<TESObjectREFR>(TESForm::GetById(aRefId)) : nullptr;
    if (pRef && !pRef->IsDeleted())
        return pRef;
    aRefId = 0;
    TESForm* pBase = PieceOf(aBase);
    TESObjectCELL* pCell = CellAt(acAt);
    if (!pBase || !pCell)
        return nullptr;
    pRef = Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, PlayerCharacter::Get(), pBase, 1, false, false);
    if (!pRef)
        return nullptr;
    pRef->MoveTo(pCell, acAt);
    aRefId = pRef->formID;
    return pRef;
}

void GateService::TakeAway(Ram& aRam) noexcept
{
    for (uint32_t* pId : {&aRam.FrameId, &aRam.LogId})
    {
        auto* pRef = *pId ? Cast<TESObjectREFR>(TESForm::GetById(std::exchange(*pId, 0))) : nullptr;
        // The numbers of references made for a moment are given out again: only what is still a piece of a ram
        if (!pRef || pRef->IsDeleted() || !pRef->IsTemporary() || !pRef->baseForm || (pRef->baseForm != PieceOf(kFrame) && pRef->baseForm != PieceOf(kLog) && pRef->baseForm != PieceOf(kWreck) && pRef->baseForm != PieceOf(kTrebuchet) && pRef->baseForm != PieceOf(kStone)))
            continue;
        pRef->Disable();
        pRef->Delete();
    }
    aRam.IsReady = false;
}

double GateService::EndOf(const Ram& acRam) const noexcept
{
    const CityGate& cGate = CityGate::All()[acRam.Is.Gate];
    const auto& cIs = m_gates[acRam.Is.Gate].Is;
    const bool cIsOpen = cIs && static_cast<State>(cIs->Is) != State::kShut;
    return acRam.Is.Way > cGate.Length() + 1. || (acRam.Is.House && cIsOpen) ? cGate.Whole() : cGate.Length();
}

const CityGate* GateService::GoesOn(size_t aPlace, const Actor& acActor, uint32_t aSides) const noexcept
{
    for (const auto& [id, ram] : m_rams)
    {
        if (ram.Is.Is >= 2 || !ram.Is.House || ram.Way < 0. || !(aSides >> ram.Is.Side & 1u))
            continue;
        const CityGate& cGate = CityGate::All()[ram.Is.Gate];
        if (cGate.Place != aPlace || EndOf(ram) <= cGate.Length() + 1.)
            continue;
        const auto cMine = m_mine.find(acActor.formID);
        if (cMine != m_mine.end() && cMine->second.RamId == id)
            return &cGate;
        const auto cTaken = std::count_if(m_mine.begin(), m_mine.end(), [&, cId = id](const auto& acOne) { return acOne.second.RamId == cId; });
        if (static_cast<size_t>(cTaken) < std::size(kSlots) && Flat(ToPoint(cGate.Along(ram.Way)), acActor.position) < 1500.f)
            return &cGate;
    }
    return nullptr;
}

void GateService::MoveRam(Ram& aRam, double aSeconds, Clock::time_point aNow) noexcept
{
    if (aRam.Is.Is == NotifyGates::kTrebuchet)
        return MoveTrebuchet(aRam, aNow);
    // One that waits in its camp only stands there
    const bool cInCamp = aRam.Is.Is == NotifyGates::kInCamp;
    const CityGate& cGate = CityGate::All()[cInCamp ? 0 : aRam.Is.Gate];
    const CityGate::Camp* pCamp = cInCamp ? CityGate::CampOf(aRam.Is.Gate) : nullptr;
    const double cSpeed = aRam.Is.IsBack ? -static_cast<double>(aRam.Is.Speed) : static_cast<double>(aRam.Is.Speed), cEnd = cInCamp ? 0. : EndOf(aRam);
    const double cReal = std::clamp(aRam.Is.Way + cSpeed * std::min(std::chrono::duration<double>(aNow - aRam.SaidAt).count(), 6.), 0., cEnd);
    // A little off is made good on the way, a lot at once
    if (aRam.Way < 0. || std::abs(cReal - aRam.Way) > 400.)
        aRam.Way = cReal;
    else
        aRam.Way += std::clamp(cReal - aRam.Way, -std::abs(cSpeed) * 1.5 * aSeconds - 20. * aSeconds, std::abs(cSpeed) * 1.5 * aSeconds + 20. * aSeconds);
    if (aRam.Is.Blows != aRam.Blows)
    {
        aRam.Blows = aRam.Is.Blows;
        aRam.SwingAt = aNow;
        aRam.HasHit = false;
    }
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    float turn = 0.f;
    const NiPoint3 cAt = ToPoint(pCamp ? pCamp->Ram : cGate.Along(aRam.Way, &turn));
    if (pCamp)
        turn = glm::radians(pCamp->Turn);
    if (!IsUnderSky(pPlayer) || Flat(cAt, pPlayer->position) > 11000.f)
        return TakeAway(aRam);
    const bool cIsWreck = aRam.Is.Is == 3;
    if (!aRam.FrameId || (!cIsWreck && !aRam.LogId))
    {
        if (aNow < aRam.NextTry)
            return;
        aRam.NextTry = aNow + 2s;
        aRam.IsReady = false;
    }
    TESObjectREFR* pFrame = KeepPiece(aRam.FrameId, cIsWreck ? kWreck : kFrame, cAt);
    TESObjectREFR* pLog = cIsWreck ? nullptr : KeepPiece(aRam.LogId, kLog, cAt);
    if (!pFrame || !pFrame->GetNiNode() || (!cIsWreck && (!pLog || !pLog->GetNiNode())))
        return;
    if (!std::exchange(aRam.IsReady, true))
    {
        for (TESObjectREFR* pPiece : {pFrame, pLog})
        {
            if (!pPiece)
                continue;
            Call<TESObjectREFR, int32_t, bool>("ObjectReference", "SetMotionType", pPiece, kKeyframed, true);
            Call<TESObjectREFR, bool>("ObjectReference", "BlockActivation", pPiece, true);
        }
    }
    // Back, forward against the gate, and to rest
    const auto cSince = aNow - aRam.SwingAt;
    float slides = 0.f;
    if (cSince < kBack)
        slides = -kDrawsBack * std::chrono::duration<float>(cSince) / std::chrono::duration<float>(kBack);
    else if (cSince < kBack + kSlam)
        slides = -kDrawsBack + (kDrawsBack + kSlams) * (std::chrono::duration<float>(cSince - kBack) / std::chrono::duration<float>(kSlam));
    else if (cSince < kBack + kSlam + kRests)
        slides = kSlams * (1.f - std::chrono::duration<float>(cSince - kBack - kSlam) / std::chrono::duration<float>(kRests));
    if (cSince >= kBack + kSlam && !std::exchange(aRam.HasHit, true) && cSince < 3s)
    {
        if (const void* pShake = m_world.ctx().at<PapyrusService>().Get("Game", "ShakeCamera"); pShake && Flat(cAt, pPlayer->position) < 2500.f)
        {
            // Like SpecialAttackService: a function of the game itself takes no object. GlobalPapyrusFunction here crashed the game on a ram's blow
            const PapyrusFunction<void, TESForm, TESObjectREFR*, float, float> cShake(pShake);
            cShake(nullptr, nullptr, 0.35f, 0.4f);
        }
        Call<TESObjectREFR, int32_t, int32_t>("ObjectReference", "CreateDetectionEvent", pFrame, 0, 100);
    }
    if (aNow < aRam.NextMove)
        return;
    aRam.NextMove = aNow + kMoveEvery;
    const NiPoint3 cAim = pCamp ? cAt : ToPoint(cGate.Along(aRam.Way + cSpeed * kAhead, &turn));
    // On a slope it leans the way the ground does
    const NiPoint3 cBefore = pCamp ? cAt : ToPoint(cGate.Along(aRam.Way - 120.)), cAfter = pCamp ? cAt : ToPoint(cGate.Along(aRam.Way + 120.));
    const float cFlat = Flat(cBefore, cAfter), cLean = cFlat > 60.f ? std::clamp(std::atan2(cAfter.z - cBefore.z, cFlat), -0.45f, 0.45f) : 0.f;
    const auto cMove = [&](TESObjectREFR* apPiece, float aForward, float aUp) {
        const float cX = cAim.x + std::sin(turn) * aForward * std::cos(cLean), cY = cAim.y + std::cos(turn) * aForward * std::cos(cLean), cZ = cAim.z + std::sin(cLean) * aForward + aUp;
        const float cFar = std::hypot(cX - apPiece->position.x, cY - apPiece->position.y, cZ - apPiece->position.z);
        if (cFar > 0.5f || std::abs(std::remainder(apPiece->rotation.z - turn, 6.2831853f)) > 0.02f)
            Call<TESObjectREFR, float, float, float, float, float, float, float, float>("ObjectReference", "TranslateTo", apPiece, cX, cY, cZ, glm::degrees(-cLean), 0.f, glm::degrees(turn), std::max(1.f, cFar / kAhead), 0.f);
    };
    cMove(pFrame, 0.f, 0.f);
    if (pLog)
        cMove(pLog, slides, kLogHigh);
}

// ---- The trebuchet -----------------------------------------------------------------------------------------------------------

void GateService::Play(TESObjectREFR* apThing, const char* acpAnimation) const noexcept
{
    BSFixedString name(acpAnimation);
    Ask<bool, TESObjectREFR, BSFixedString*>("ObjectReference", "PlayAnimation", false, apThing, &name);
}

// The game's own catapult (the civil war's), where the server says one stands. It throws when the count of stones goes up
void GateService::MoveTrebuchet(Ram& aRam, Clock::time_point aNow) noexcept
{
    const CityGate::StoneSpot* pSpot = CityGate::StoneSpotOf(aRam.Is.Gate);
    const bool cInYard = aRam.Is.Id >= NotifyGates::kCampIds;
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pSpot || !pPlayer)
        return;
    const NiPoint3 cAt = ToPoint(cInYard ? pSpot->Yard : pSpot->At);
    const NiPoint3 cAim = ToPoint(CityGate::Point{static_cast<int32_t>(aRam.Is.Way), static_cast<int32_t>(aRam.Is.Speed), static_cast<int32_t>(aRam.Is.House)});
    const float cTurn = glm::radians(cInYard ? pSpot->YardTurn : pSpot->Turn);
    const bool cHasThrown = aRam.Is.Blows != aRam.Blows;
    aRam.Blows = aRam.Is.Blows;
    if (!IsUnderSky(pPlayer) || Flat(cAt, pPlayer->position) > 14000.f)
        return TakeAway(aRam);
    if (!aRam.FrameId)
    {
        if (aNow < aRam.NextTry)
            return;
        aRam.NextTry = aNow + 2s;
        aRam.IsReady = false;
    }
    TESObjectREFR* pEngine = KeepPiece(aRam.FrameId, kTrebuchet, cAt);
    if (!pEngine || !pEngine->GetNiNode())
        return;
    if (!std::exchange(aRam.IsReady, true))
    {
        Call<TESObjectREFR, float, float, float>("ObjectReference", "SetAngle", pEngine, 0.f, 0.f, glm::degrees(cTurn));
        Call<TESObjectREFR, bool>("ObjectReference", "BlockActivation", pEngine, true);
        aRam.IsInAir = false;
        aRam.IsReloaded = true;
    }
    else if (cHasThrown && !cInYard)
    {
        Play(pEngine, "fire");
        aRam.SwingAt = aNow;
        aRam.IsInAir = true;
        aRam.IsReloaded = false;
    }

    const auto cSince = aNow - aRam.SwingAt;
    if (!aRam.IsReloaded && cSince > 6s)
    {
        Play(pEngine, "reload");
        aRam.IsReloaded = true;
    }
    if (!aRam.IsInAir || cSince < kLetsGo || aNow < aRam.NextMove)
        return;
    aRam.NextMove = aNow + kMoveEvery;
    const float cFar = Flat(cAt, cAim), cHigh = std::min(1800.f, cFar * 0.22f);
    const auto cWhere = [&](float aPart) {
        const float cPart = std::clamp(aPart, 0.f, 1.f);
        NiPoint3 at = cAt;
        at.x += (cAim.x - cAt.x) * cPart;
        at.y += (cAim.y - cAt.y) * cPart;
        at.z += kArmHigh + (cAim.z - cAt.z - kArmHigh) * cPart + 4.f * cHigh * cPart * (1.f - cPart);
        return at;
    };
    const float cPart = std::chrono::duration<float>(cSince - kLetsGo) / std::chrono::duration<float>(kStoneFlies);
    TESObjectREFR* pStone = KeepPiece(aRam.LogId, kStone, cWhere(cPart));
    if (cPart < 1.f)
    {
        if (!pStone || !pStone->GetNiNode())
            return;
        const NiPoint3 cNext = cWhere(cPart + std::chrono::duration<float>(kMoveEvery) / std::chrono::duration<float>(kStoneFlies));
        const float cStep = std::hypot(cNext.x - pStone->position.x, cNext.y - pStone->position.y, cNext.z - pStone->position.z);
        Call<TESObjectREFR, int32_t, bool>("ObjectReference", "SetMotionType", pStone, kKeyframed, true);
        Call<TESObjectREFR, float, float, float, float, float, float, float, float>("ObjectReference", "TranslateTo", pStone, cNext.x, cNext.y, cNext.z, cPart * 540.f, 0.f, 0.f, std::max(1.f, cStep / std::chrono::duration<float>(kMoveEvery).count()), 0.f);
        return;
    }
    // It's down: the burst where it lands, and the stone is gone
    aRam.IsInAir = false;
    if (pStone && pStone->GetNiNode())
    {
        TESObjectCELL* pCell = CellAt(cAim);
        TESForm* pBurst = PieceOf(kStoneHit);
        if (pCell && pBurst)
        {
            pStone->MoveTo(pCell, cAim);
            Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, pStone, pBurst, 1, false, false);
        }
    }
    if (const void* pShake = m_world.ctx().at<PapyrusService>().Get("Game", "ShakeCamera"); pShake && Flat(cAim, pPlayer->position) < 2500.f)
    {
        const PapyrusFunction<void, TESForm, TESObjectREFR*, float, float> cShake(pShake);
        cShake(nullptr, nullptr, 0.5f, 0.6f);
    }
    if (auto* pRef = aRam.LogId ? Cast<TESObjectREFR>(TESForm::GetById(std::exchange(aRam.LogId, 0))) : nullptr; pRef && pRef->IsTemporary() && pRef->baseForm == PieceOf(kStone))
    {
        pRef->Disable();
        pRef->Delete();
    }
}

// ---- The men at it -----------------------------------------------------------------------------------------------------------

namespace
{
// A place beside a ram that stands at acAt and looks along aTurn
void RunConsole(const std::string& acLine) noexcept
{
    using TExecuteCommand = void(const FxDelegateArgs* apArgs);
    POINTER_SKYRIMSE(TExecuteCommand, s_executeCommand, 51084);
    GFxValue value{};
    value.type = GFxValue::kString;
    value.value.pString = acLine.c_str();
    alignas(16) char storage[sizeof(FxDelegateArgs)]{};
    auto& args = *reinterpret_cast<FxDelegateArgs*>(storage);
    args.pArgs = &value;
    args.numArgs = 1;
    s_executeCommand.Get()(&args);
}

NiPoint3 Beside(const NiPoint3& acAt, float aTurn, float aRight, float aAhead, float aUp = 0.f) noexcept
{
    NiPoint3 out{};
    out.x = acAt.x + std::sin(aTurn) * aAhead + std::cos(aTurn) * aRight;
    out.y = acAt.y + std::cos(aTurn) * aAhead - std::sin(aTurn) * aRight;
    out.z = acAt.z + aUp;
    return out;
}

void KeepWith(Actor* apWho, Actor* apLeader, float aRight, float aAhead) noexcept
{
    Call<Actor, Actor*, float, float, float, float, float, float, float, float>("Actor", "KeepOffsetFromActor", apWho, apLeader, aRight, aAhead, 0.f, 0.f, 0.f, 0.f, 60.f, 4.f);
}

void StopKeeping(uint32_t aActorId) noexcept
{
    if (auto* pActor = Cast<Actor>(TESForm::GetById(aActorId)))
        Call<Actor>("Actor", "ClearKeepOffsetFromActor", pActor);
}
} // namespace

GateService::Crew GateService::Push(Actor* apActor, const CityGate& acGate, uint32_t aRamId, NiPoint3& aLead, float& aTurn) noexcept
{
    const size_t cGate = static_cast<size_t>(&acGate - CityGate::All().data());
    const auto cRam = m_rams.find(aRamId);
    if (cRam == m_rams.end() || cRam->second.Is.Gate != cGate || cRam->second.Is.Is >= 2)
    {
        Leave(apActor->formID);
        return Crew::kNone;
    }
    const auto cNow = Clock::now();
    auto it = m_mine.find(apActor->formID);
    if (it == m_mine.end() || it->second.RamId != cRam->first)
    {
        // The places at it are for those who are there, not for somebody who only gets there in a minute
        if (Flat(ToPoint(acGate.Along(std::max(0., cRam->second.Way))), apActor->position) > kTakesHold)
            return Crew::kNone;
        std::array<bool, std::size(kSlots)> isTaken{};
        for (const auto& [id, mine] : m_mine)
            if (mine.RamId == cRam->first && id != apActor->formID)
                isTaken[mine.Slot] = true;
        const auto cFree = std::find(isTaken.begin(), isTaken.end(), false);
        const auto cLate = m_tooLate.find(apActor->formID);
        if (cFree == isTaken.end() || (cLate != m_tooLate.end() && cNow < cLate->second))
            return Crew::kNone;
        it = m_mine.insert_or_assign(apActor->formID, Mine{cRam->first, static_cast<uint32_t>(cFree - isTaken.begin()), cNow, {}}).first;
    }
    Mine& mine = it->second;
    mine.Seen = cNow;
    const Ram& ram = cRam->second;
    const double cWay = std::max(0., ram.Way);
    float turn = 0.f;
    const bool cGoes = ram.Is.Speed > 0 && (ram.Is.IsBack ? cWay > 1. : cWay < EndOf(ram) - 1.);
    const NiPoint3 cAt = ToPoint(acGate.Along(cWay, &turn));
    // Both hands for the ram
    if (apActor->actorState.IsWeaponDrawn() && !apActor->IsInCombat() && cNow >= mine.NextOrder)
        apActor->SetWeaponDrawnEx(false);
    // Whoever doesn't get to his place lets somebody else have it
    mine.Off = Flat(apActor->position, Beside(cAt, turn, kSlots[mine.Slot].Right, kSlots[mine.Slot].Ahead));
    if (mine.Off < kIsAtIt || mine.Late == Clock::time_point{})
        mine.Late = cNow;
    else if (cNow - mine.Late > kLateFor)
    {
        m_tooLate[apActor->formID] = cNow + kNotAgain;
        Leave(apActor->formID);
        return Crew::kNone;
    }
    // The one who is closest to his place leads, as long as he stays there: the others keep their distance to him
    const auto cMayLead = [&](uint32_t aId) {
        const auto cOne = m_mine.find(aId);
        const auto* pOne = cOne != m_mine.end() && cOne->second.RamId == mine.RamId ? Cast<Actor>(TESForm::GetById(aId)) : nullptr;
        return pOne && !pOne->IsDead() && !pOne->IsInCombat() && cNow - cOne->second.Seen < 2500ms;
    };
    uint32_t& leads = m_leads[mine.RamId];
    if (!cMayLead(leads) || m_mine[leads].Off > kStillLeads)
    {
        leads = apActor->formID;
        for (const auto& [id, other] : m_mine)
        {
            if (cMayLead(id) && other.Off < m_mine[leads].Off)
                leads = id;
        }
    }
    const uint32_t lowest = m_mine[leads].Slot;
    aTurn = turn;
    if (leads == apActor->formID)
    {
        // A little ahead while it moves, so that they walk and not wait
        const float cAhead = cGoes ? (ram.Is.IsBack ? -1.f : 1.f) * static_cast<float>(ram.Is.Speed) : 0.f;
        aLead = Beside(cAt, turn, kSlots[mine.Slot].Right, kSlots[mine.Slot].Ahead + cAhead);
        Call<Actor>("Actor", "ClearKeepOffsetFromActor", apActor);
        return Crew::kLeads;
    }
    if (cNow >= mine.NextOrder)
    {
        mine.NextOrder = cNow + 1500ms;
        if (auto* pLeader = Cast<Actor>(TESForm::GetById(leads)))
            KeepWith(apActor, pLeader, kSlots[mine.Slot].Right - kSlots[lowest].Right, kSlots[mine.Slot].Ahead - kSlots[lowest].Ahead);
    }
    return Crew::kWalks;
}

std::optional<GateService::Winch> GateService::WinchFor(Actor* apActor, uint32_t aSides) noexcept
{
    constexpr float kComes = 6000.f; // so far away somebody is still sent there
    const auto cNow = Clock::now();
    for (const auto& [id, ram] : m_rams)
    {
        const auto* pEngine = ram.Is.Is == NotifyGates::kTrebuchet && id < NotifyGates::kCampIds && ram.IsReady && (aSides >> ram.Is.Side & 1u) ? Cast<TESObjectREFR>(TESForm::GetById(ram.FrameId)) : nullptr;
        if (!pEngine || Flat(pEngine->position, apActor->position) > kComes)
            continue;
        if (Ask<bool, Actor>("Actor", "IsOnMount", false, apActor)) // nobody turns a winch from his horse
            return std::nullopt;
        const auto cAt = [&](size_t aSlot) { return Beside(pEngine->position, pEngine->rotation.z, kWinch[aSlot].Right, kWinch[aSlot].Ahead); };
        // Somebody of another player's game is there already
        const auto cIsOthers = [&](size_t aSlot) {
            return std::any_of(m_hands.begin(), m_hands.end(), [&](const Hands& acOne) { return acOne.RamId == id && acOne.Slot == aSlot && acOne.ActorId != apActor->formID; });
        };
        const auto [entry, cIsNew] = m_winches.try_emplace(id);
        auto& men = entry->second;
        if (cIsNew)
        {
            for (WinchMan& man : men)
                man.Heard = cNow - 5s;
        }
        size_t slot = men.size();
        for (size_t i = 0; i < men.size(); ++i)
        {
            if (men[i].Who == apActor->formID)
                slot = i;
        }
        const auto cGivesUp = [&](size_t aSlot) {
            men[aSlot] = {};
            men[aSlot].Heard = cNow - 5s;
            return men.size();
        };
        if (slot < men.size())
        {
            WinchMan& man = men[slot];
            const float cAway = Flat(cAt(slot), apActor->position);
            if (cAway < 80.f && !std::exchange(man.IsThere, true))
                spdlog::info("Gates: {:X} works the winch of trebuchet {:X}, side {}", apActor->formID, id, slot);
            if (cAway < 80.f || cAway < man.Closest - 60.f)
            {
                man.Closest = cAway;
                man.CloserAt = cNow;
            }
            if (cIsOthers(slot) && cAway > 80.f)
                slot = cGivesUp(slot);
            else if (cNow - man.CloserAt > 20s) // busy with somebody, or there's no way for him
            {
                spdlog::info("Gates: {:X} doesn't get to the winch of trebuchet {:X}, {:.0f} away at {:.0f} {:.0f} {:.0f}, fights {}", apActor->formID, id, cAway, apActor->position.x, apActor->position.y, apActor->position.z, apActor->IsInCombat());
                m_noWinch[apActor->formID] = cNow + 30s;
                slot = cGivesUp(slot);
            }
        }
        if (const auto cNot = m_noWinch.find(apActor->formID); cNot != m_noWinch.end() && cNow < cNot->second)
            continue;
        for (size_t i = 0; i < men.size() && slot == men.size(); ++i)
        {
            WinchMan& man = men[i];
            if (cNow - man.Heard < 4s || cIsOthers(i))
                continue;
            // For a second everybody around is asked, then whoever is closest goes, and rather somebody who isn't in the middle of a fight
            const Actor* pFoe = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
            const float cBid = Flat(cAt(i), apActor->position) + (pFoe && Flat(pFoe->position, apActor->position) < 600.f ? 3000.f : 0.f);
            if (!man.Bidder || cNow - man.BidSince > 4s)
            {
                man.Bidder = apActor->formID;
                man.Bid = cBid;
                man.BidSince = cNow;
            }
            else if (cBid < man.Bid)
            {
                man.Bidder = apActor->formID;
                man.Bid = cBid;
            }
            if (man.Bidder != apActor->formID || cNow - man.BidSince < 1200ms)
                continue;
            spdlog::info("Gates: {:X} goes to the winch of trebuchet {:X}, {:.0f} away", apActor->formID, id, Flat(cAt(i), apActor->position));
            man = {};
            man.Who = apActor->formID;
            man.Closest = Flat(cAt(i), apActor->position);
            man.CloserAt = cNow;
            slot = i;
        }
        if (slot == men.size())
            continue;
        WinchMan& man = men[slot];
        man.Heard = cNow;
        if (man.IsThere && apActor->actorState.IsWeaponDrawn() && !apActor->IsInCombat()) // not on the way: with a battle around him he'd draw it again at once, and stand there doing that
            apActor->SetWeaponDrawnEx(false);
        return Winch{cAt(slot), pEngine->rotation.z + (kWinch[slot].Right < 0.f ? 1.f : -1.f) * 1.5707963f, slot};
    }
    return std::nullopt;
}

void GateService::Leave(uint32_t aActorId) noexcept
{
    if (m_mine.erase(aActorId))
        StopKeeping(aActorId);
}

// Who is drawn with their hands on a ram: whoever stands where its men stand, in any game
void GateService::WatchCrews(Clock::time_point aNow) noexcept
{
    for (auto it = m_mine.begin(); it != m_mine.end();)
    {
        const auto cRam = m_rams.find(it->second.RamId);
        if (aNow - it->second.Seen < 3s && cRam != m_rams.end() && cRam->second.Is.Is < 2)
        {
            ++it;
            continue;
        }
        StopKeeping(it->first);
        it = m_mine.erase(it);
    }

    std::vector<Hands> hands;
    for (const auto& [id, ram] : m_rams)
    {
        const bool cIsEngine = ram.Is.Is == NotifyGates::kTrebuchet;
        const Slot* pSlots = cIsEngine ? kWinch : kSlots;
        const size_t cSlots = cIsEngine ? std::size(kWinch) : std::size(kSlots);
        const auto* pFrame = ram.IsReady && (ram.Is.Is < 2 || cIsEngine) ? Cast<TESObjectREFR>(TESForm::GetById(ram.FrameId)) : nullptr;
        if (!pFrame)
            continue;
        std::array<uint32_t, std::size(kSlots)> who{};
        std::array<float, std::size(kSlots)> off{};
        off.fill(kAtSlot);
        for (const auto entity : m_world.view<FormIdComponent>())
        {
            const uint32_t cId = m_world.get<FormIdComponent>(entity).Id;
            auto* pActor = Cast<Actor>(TESForm::GetById(cId));
            if (!pActor || !pActor->GetNiNode() || Flat(pActor->position, pFrame->position) > 420.f || pActor->IsDead() || pActor->actorState.IsWeaponDrawn())
                continue;
            for (size_t i = 0; i < cSlots; ++i)
            {
                const float cFar = Flat(pActor->position, Beside(pFrame->position, pFrame->rotation.z, pSlots[i].Right, pSlots[i].Ahead));
                if (cFar < off[i])
                {
                    off[i] = cFar;
                    who[i] = cId;
                }
            }
        }
        for (size_t i = 0; i < cSlots; ++i)
        {
            if (!who[i])
                continue;
            const auto cWas = std::find_if(m_hands.begin(), m_hands.end(), [&](const Hands& acOne) { return acOne.ActorId == who[i]; });
            Hands one = cWas != m_hands.end() ? *cWas : Hands{};
            one.ActorId = who[i];
            one.RamId = id;
            one.Slot = static_cast<uint32_t>(i);
            hands.push_back(one);
        }
    }
    m_hands = std::move(hands);
}

void GateService::Pose() noexcept
{
    if (m_hands.empty())
        return;
    const auto cNow = Clock::now();
    const float cDelta = std::min(std::chrono::duration<float>(cNow - m_lastPose).count(), 0.1f);
    m_lastPose = cNow;
    if (SharedCharacter::IsLoadingScreenUp())
        return;
    for (Hands& one : m_hands)
    {
        const auto cRam = m_rams.find(one.RamId);
        auto* pActor = Cast<Actor>(TESForm::GetById(one.ActorId));
        if (cRam == m_rams.end() || !cRam->second.IsReady || !pActor || !pActor->GetNiNode() || pActor->IsDead() || pActor->actorState.IsWeaponDrawn())
            continue;
        const auto* pFrame = Cast<TESObjectREFR>(TESForm::GetById(cRam->second.FrameId));
        const auto* pLog = Cast<TESObjectREFR>(TESForm::GetById(cRam->second.LogId));
        if (pFrame && cRam->second.Is.Is == NotifyGates::kTrebuchet && one.Slot < std::size(kWinch))
        {
            one.How = std::min(1.f, one.How + cDelta * 3.f);
            const Slot cMan = kWinch[one.Slot];
            const bool cWorks = cRam->second.Is.IsBack || (!cRam->second.IsReloaded && cNow - cRam->second.SwingAt > 1s) || cNow - cRam->second.SwingAt < 14s;
            const float cRound = cWorks ? std::chrono::duration<float>(cNow.time_since_epoch()).count() * 3.4f + static_cast<float>(one.Slot) * 3.14f : 0.f;
            const auto cGrip = [&](float aAhead)
            {
                const NiPoint3 cAt = Beside(pFrame->position, pFrame->rotation.z, cMan.Right < 0.f ? -kWinchOut : kWinchOut, cMan.Ahead + aAhead + (cWorks ? std::cos(cRound) * kCranks : 0.f), kWinchHigh + (cWorks ? std::sin(cRound) * kCranks : 0.f));
                return glm::vec3{cAt.x, cAt.y, cAt.z};
            };
            HandsService::Hold(pActor, cGrip(cMan.Right < 0.f ? -13.f : 13.f), cGrip(cMan.Right < 0.f ? 13.f : -13.f), glm::vec3{0.f}, one.How, one.Left);
            continue;
        }
        if (!pFrame || !pLog)
            continue;
        one.How = std::min(1.f, one.How + cDelta * 3.f);
        const float cTurn = pFrame->rotation.z;
        const Slot cSlot = kSlots[one.Slot];
        const bool cIsRear = cSlot.Ahead < -200.f;
        // How far the log is from where it rests, along the ram
        const float cSlid = (pLog->position.x - pFrame->position.x) * std::sin(cTurn) + (pLog->position.y - pFrame->position.y) * std::cos(cTurn);
        const float cMiddle = cIsRear ? cSlot.Right : (cSlot.Right < 0.f ? -kHandsAt : kHandsAt);
        const auto cHand = [&](float aRight)
        {
            const NiPoint3 cAt = cIsRear ? Beside(pFrame->position, cTurn, cMiddle + aRight, kRearBar, kRearHigh) : Beside(pLog->position, cTurn, cMiddle + aRight, cSlot.Ahead + kBarBehind, kBarHigh);
            return glm::vec3{cAt.x, cAt.y, cAt.z};
        };
        const glm::vec3 cShift = cIsRear ? glm::vec3{0.f} : glm::vec3{std::sin(cTurn), std::cos(cTurn), 0.f} * (cSlid * kSways);
        HandsService::Hold(pActor, cHand(-13.f), cHand(13.f), cShift, one.How, one.Left);
    }
}

// ---- What is left of a gate ---------------------------------------------------------------------------------------------------

void GateService::KeepDebris(size_t aGate) noexcept
{
    const CityGate& cGate = CityGate::All()[aGate];
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto& cIs = m_gates[aGate].Is;
    // On the ground of its doorway, lying along the way through
    NiPoint3 at{};
    at.x = static_cast<float>(cGate.At.X);
    at.y = static_cast<float>(cGate.At.Y);
    at.z = static_cast<float>(cGate.Outside.Z);
    const auto it = m_debris.find(aGate);
    if (!cIs || static_cast<State>(cIs->Is) != State::kBroken || !IsUnderSky(pPlayer) || Flat(at, pPlayer->position) > 8000.f)
    {
        if (it == m_debris.end())
            return;
        auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(it->second));
        if (pRef && !pRef->IsDeleted() && pRef->IsTemporary() && pRef->baseForm && pRef->baseForm == PieceOf(kDebris))
        {
            pRef->Disable();
            pRef->Delete();
        }
        m_debris.erase(it);
        return;
    }
    uint32_t id = it == m_debris.end() ? 0 : it->second;
    TESObjectREFR* pRef = KeepPiece(id, kDebris, at);
    if (!pRef)
        return;
    m_debris[aGate] = id;
    // Turned once it can be
    const float cTurn = std::atan2(static_cast<float>(cGate.Outside.X - cGate.Inside.X), static_cast<float>(cGate.Outside.Y - cGate.Inside.Y));
    if (pRef->GetNiNode() && std::abs(std::remainder(pRef->rotation.z - cTurn, 6.2831853f)) > 0.05f)
    {
        Call<TESObjectREFR, int32_t, bool>("ObjectReference", "SetMotionType", pRef, kKeyframed, true);
        Call<TESObjectREFR, float, float, float>("ObjectReference", "SetAngle", pRef, 0.f, 0.f, glm::degrees(cTurn));
    }
}

// ---- All of it ---------------------------------------------------------------------------------------------------------------

void GateService::KeepWalls(Clock::time_point aNow) noexcept
{
    if (!m_isTold || aNow < m_nextWalls)
        return;
    m_nextWalls = aNow + 2s;
    const auto cBells = CityGate::Bells();
    for (size_t i = 0; i < cBells.size(); ++i)
    {
        const Mod* pMod = ModManager::Get()->GetByName(cBells[i].cpPlugin);
        s_bells[i] = pMod && pMod->IsLoaded() ? pMod->GetFormId(cBells[i].FormId) : 0;
    }
    for (const CityGate::Switch& acSwitch : CityGate::Switches())
    {
        const Mod* pMod = ModManager::Get()->GetByName(acSwitch.cpPlugin);
        TESObjectREFR* pSwitch = pMod && pMod->IsLoaded() ? Cast<TESObjectREFR>(TESForm::GetById(pMod->GetFormId(acSwitch.FormId))) : nullptr;
        const bool cIsUp = m_raised[acSwitch.Place];
        if (!pSwitch || cIsUp != pSwitch->IsDisabled())
            continue;
        spdlog::info("Gates: the walls of place {} {}", acSwitch.Place, cIsUp ? "stand" : "are gone");
        if (cIsUp)
            pSwitch->Enable();
        else
            pSwitch->Disable();
    }
}

void GateService::OnGates(const NotifyGates& acMessage) noexcept
{
    const auto cNow = Clock::now();
    m_raised = {};
    for (const uint8_t cPlace : acMessage.Raised)
        m_raised[cPlace] = true;
    m_isTold = true;
    m_nextWalls = {};
    m_rung.assign(acMessage.Rung.begin(), acMessage.Rung.end());
    m_folk.clear();
    m_hall.clear();
    m_garrisons.clear();
    for (size_t i = 0; i + 1 < acMessage.Folk.size(); i += 2)
    {
        const uint8_t cPlace = acMessage.Folk[i], cWhat = acMessage.Folk[i + 1];
        if (cWhat == NotifyGates::kFolkHall)
            m_hall.insert(cPlace);
        else if ((cWhat & 0xE0) == NotifyGates::kGarrison)
            m_garrisons[cPlace] = cWhat & 0x1F;
        else
            m_folk[cPlace] = cWhat;
    }
    m_folkMen.clear();
    for (const NotifyGates::Man& man : acMessage.Men)
        m_folkMen[man.Number] = man;
    std::vector<bool> isThere(m_gates.size());
    for (const NotifyGates::Gate& gate : acMessage.Gates)
    {
        if (gate.Index >= m_gates.size() || gate.Is > static_cast<uint8_t>(State::kBroken))
            continue;
        isThere[gate.Index] = true;
        Known& known = m_gates[gate.Index];
        if (!known.Is || known.Is->Is != gate.Is)
            known.NextTry = {};
        known.Is = gate;
    }
    for (size_t i = 0; i < m_gates.size(); ++i)
    {
        if (isThere[i])
            continue;
        m_gates[i].Is.reset(); // too far away
        s_gates[i] = 0;
    }
    s_hasGates = !acMessage.Gates.empty();
    std::set<uint32_t> rams;
    for (const NotifyGates::Ram& ram : acMessage.Rams)
    {
        if ((ram.Is == NotifyGates::kTrebuchet ? !CityGate::StoneSpotOf(ram.Gate) : ram.Is == NotifyGates::kInCamp ? !CityGate::CampOf(ram.Gate) : ram.Gate >= m_gates.size()) || ram.Side >= BattleSide::All().size())
            continue;
        rams.insert(ram.Id);
        const bool cIsNew = !m_rams.count(ram.Id);
        Ram& mine = m_rams[ram.Id];
        if (cIsNew)
            mine.Blows = ram.Blows; // nothing is thrown or struck because one comes in sight
        if (!cIsNew && (mine.Is.Is == 3) != (ram.Is == 3))
            TakeAway(mine);
        mine.Is = ram;
        mine.SaidAt = cNow;
    }
    for (auto it = m_rams.begin(); it != m_rams.end();)
    {
        if (!rams.count(it->first))
        {
            TakeAway(it->second);
            it = m_rams.erase(it);
        }
        else
            ++it;
    }
}

void GateService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    // A game of one's own has its doors back
    for (size_t i = 0; i < m_gates.size(); ++i)
    {
        TESObjectREFR* pDoor = m_gates[i].Is && static_cast<State>(m_gates[i].Is->Is) == State::kBroken ? DoorOf(i) : nullptr;
        if (pDoor && pDoor->IsDisabled())
            pDoor->Enable();
        m_gates[i] = {};
        s_gates[i] = 0;
    }
    s_hasGates = false;
    m_raised = {}; // and no walls round its villages
    m_nextWalls = {};
    KeepWalls(Clock::now());
    m_isTold = false;
    m_folk.clear();
    m_folkMen.clear();
    m_rung.clear();
    m_hall.clear();
    m_garrisons.clear();
    for (auto& id : s_bells)
        id = 0;
    for (size_t i = 0; i < m_gates.size(); ++i)
        KeepDebris(i);
    m_debris.clear();
    for (auto& [_, ram] : m_rams)
        TakeAway(ram);
    m_rams.clear();
    m_passes.clear();
    m_passed.clear();
    std::scoped_lock _(m_drawLock);
    m_labels.clear();
}

void GateService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !pPlayer || !pPlayer->parentCell)
        return;
    const auto cNow = Clock::now();
    KeepWalls(cNow);
    Toll(cNow);
    if (!s_hasGates) // only an outpost, or nothing at all
    {
        WatchSwing(cNow);
        if (cNow >= m_nextLook)
        {
            m_nextLook = cNow + kLooks;
            WriteLabels();
        }
        return;
    }
    for (size_t i = 0; i < m_passes.size();)
    {
        if (cNow < m_passes[i].At)
        {
            ++i;
            continue;
        }
        const Pass cPass = m_passes[i];
        m_passes.erase(m_passes.begin() + static_cast<ptrdiff_t>(i));
        Let(cPass);
    }
    for (auto& [_, ram] : m_rams)
        MoveRam(ram, acEvent.Delta, cNow);
    if (cNow >= m_nextCrews)
    {
        m_nextCrews = cNow + 200ms;
        WatchCrews(cNow);
    }
    WatchSwing(cNow);
    if (cNow < m_nextLook)
        return;
    m_nextLook = cNow + kLooks;
    for (size_t i = 0; i < m_gates.size(); ++i)
        KeepDoor(i, cNow);
    for (size_t i = 0; i < m_gates.size(); ++i)
        KeepDebris(i);
    WriteLabels();
}

// The bell of a place rings: everybody near it hears it
void GateService::Toll(Clock::time_point aNow) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (aNow < m_nextToll || !IsUnderSky(pPlayer))
        return;
    for (const uint8_t cPlace : m_rung)
    {
        const CityGate::Bell* pBell = CityGate::BellOf(cPlace);
        if (!pBell || Flat(ToPoint(pBell->At), pPlayer->position) > kHeard)
            continue;
        m_nextToll = aNow + kBetweenTolls;
        RunConsole("playsound QSTDLC2BoatArrivalBells01"); // the game's ringing bells
        return;
    }
}

void GateService::WriteLabels() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    std::vector<Label> labels;
    if (IsUnderSky(pPlayer))
    {
        size_t best = m_gates.size();
        const auto cAway = [&](size_t aGate) { return Flat(ToPoint(CityGate::All()[aGate].At), pPlayer->position); };
        for (size_t i = 0; i < m_gates.size(); ++i)
        {
            const auto& cIs = m_gates[i].Is;
            if (!cIs || cIs->Is == static_cast<uint8_t>(State::kOpen) || cAway(i) > kShows)
                continue;
            if (CityGate::All()[i].IsWall && cIs->Is == static_cast<uint8_t>(State::kShut) && cIs->Health >= 1000)
                continue; // nobody marks the weak spots of his walls
            // One that nobody has touched is only worth it from close by
            const bool cIsQuiet = cIs->Is == static_cast<uint8_t>(State::kBroken) || (cIs->Health >= 1000 && std::none_of(m_rams.begin(), m_rams.end(), [&](const auto& acRam) { return acRam.second.Is.Is < 2 && acRam.second.Is.Gate == i; }));
            if (cIsQuiet && cAway(i) > kShows / 4.f)
                continue;
            if (best == m_gates.size() || cAway(i) < cAway(best))
                best = i;
        }
        if (best < m_gates.size())
        {
            const NotifyGates::Gate& cIs = *m_gates[best].Is;
            const float cPart = static_cast<float>(cIs.Health) / 1000.f;
            const bool cIsBroken = cIs.Is == static_cast<uint8_t>(State::kBroken);
            Label& label = labels.emplace_back();
            label.Name = std::string(CityGate::All()[best].IsWall ? "The wall of " : "The gates of ") + CityGate::All()[best].cpName;
            label.Detail = cIsBroken ? CityGate::All()[best].IsWall ? "Broken through, mended to " + std::to_string(std::lround(cPart * 100.f)) + "%" : "Broken, the new ones are " + std::to_string(std::lround(cPart * 100.f)) + "% done" : std::to_string(std::lround(cPart * static_cast<float>(cIs.Holds))) + " / " + std::to_string(cIs.Holds);
            label.Part = cPart;
            label.IsBig = true;
            label.IsMending = cIsBroken;
        }
        for (const auto& [id, ram] : m_rams)
        {
            if (ram.Is.Is != NotifyGates::kTrebuchet)
                continue;
            const CityGate::StoneSpot* pSpot = CityGate::StoneSpotOf(ram.Is.Gate);
            if (!pSpot || Flat(ToPoint(id >= NotifyGates::kCampIds ? pSpot->Yard : pSpot->At), pPlayer->position) > kShows / 2.f)
                continue;
            Label& label = labels.emplace_back();
            label.Name = std::string("Trebuchet of ") + BattleSide::All()[ram.Is.Side].cpName;
            label.Detail = ram.Is.IsBack ? std::string("being built") : id >= NotifyGates::kCampIds ? std::string("ready") : std::to_string(ram.Is.Blows) + " stones thrown";
            label.Part = static_cast<float>(ram.Is.Health) / 1000.f;
            label.IsMending = ram.Is.IsBack;
        }
        for (const auto& [_, ram] : m_rams)
        {
            if (ram.Is.Is >= 2)
                continue;
            const NiPoint3 cAt = ToPoint(CityGate::All()[ram.Is.Gate].Along(std::max(0., ram.Way)));
            if (Flat(cAt, pPlayer->position) > kShows)
                continue;
            Label& label = labels.emplace_back();
            label.Name = std::string("Battering ram of ") + BattleSide::All()[ram.Is.Side].cpName;
            label.Detail = ram.Is.Hands ? std::to_string(ram.Is.Hands) + (ram.Is.Hands == 1 ? " man pushes" : " men push") : std::string("nobody pushes it");
            label.Part = static_cast<float>(ram.Is.Health) / 1000.f;
            if (!ram.Is.House || (ram.Is.House >= 1000 && ram.Way < EndOf(ram) - 1500.) || EndOf(ram) <= CityGate::All()[ram.Is.Gate].Length() + 1.)
                continue;
            Label& house = labels.emplace_back();
            house.Name = std::string("The barracks of ") + CityGate::All()[ram.Is.Gate].cpName;
            house.Detail = std::to_string((ram.Is.House + 9) / 10) + "%";
            house.Part = static_cast<float>(ram.Is.House) / 1000.f;
            house.IsBig = true;
        }
        for (const BattleService::TowerLabel& tower : m_world.ctx().at<BattleService>().TowerLabels())
        {
            Label& label = labels.emplace_back();
            label.Name = tower.Name;
            label.Detail = tower.Detail;
            label.Part = tower.Part;
            label.IsMending = tower.IsMending;
        }
    }
    std::scoped_lock _(m_drawLock);
    m_labels = std::move(labels);
}

void GateService::OnDraw() noexcept
{
    std::scoped_lock _(m_drawLock);
    if (m_labels.empty())
        return;
    for (const char* cpMenu : {"Loading Menu", "MapMenu", "InventoryMenu", "MagicMenu", "ContainerMenu", "BarterMenu", "GiftMenu", "StatsMenu", "Journal Menu", "Book Menu", "Crafting Menu", "Lockpicking Menu", "Sleep/Wait Menu", "Dialogue Menu"})
    {
        if (SharedCharacter::IsMenuOpen(cpMenu))
            return;
    }
    const ImVec2 cSize = ImGui::GetIO().DisplaySize;
    float top = 62.f; // below the compass
    for (const Label& label : m_labels)
        top = BattleBoard::DrawGate(*ImGui::GetBackgroundDrawList(), cSize.x / 2.f, cSize.y, top, label.Name, label.Detail, label.Part, label.IsBig, label.IsMending);
}

std::string GateService::Report() const noexcept
{
    std::string text;
    for (size_t i = 0; i < m_gates.size(); ++i)
    {
        TESObjectREFR* pDoor = m_gates[i].Is ? DoorOf(i) : nullptr;
        if (pDoor)
            text += fmt::format("{} {:X} is {} of {} health {} flags {}, door {} disabled {} seen {}; ", CityGate::All()[i].cpName, pDoor->formID, m_gates[i].Is->Is, m_gates[i].Is->Holds, m_gates[i].Is->Health, m_gates[i].Is->Flags, static_cast<int>(pDoor->GetOpenState()), pDoor->IsDisabled(), pDoor->GetNiNode() != nullptr);
    }
    for (const auto& [id, ram] : m_rams)
        text += fmt::format("ram {} at {:.0f} of {:.0f}, does {}, health {}, frame {:X} log {:X} ready {}; ", id, ram.Way, ram.Is.Is >= NotifyGates::kInCamp ? 0. : EndOf(ram), ram.Is.Is, ram.Is.Health, ram.FrameId, ram.LogId, ram.IsReady);
    return text.empty() ? "no gates here" : text;
}
