#include <TiltedOnlinePCH.h>

#include <Services/ExecutionService.h>
#include <Services/GoreService.h>
#include <Services/NpcTalkService.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/RequestExecution.h>
#include <Structs/BattleGround.h>

#include <Camera/PlayerCamera.h>
#include <Components.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <atomic>
#include <cmath>
#include <mutex>

namespace
{
using Clock = std::chrono::steady_clock;

constexpr uint32_t kBlock = 0x2E8EB, kSecondBlock = 0xFE549; // ExecutionerChoppingBlock, of Skyrim.esm
// The crowd of the scene at Helgen, of Skyrim.esm: it murmurs when somebody is told what for, and reacts to the axe
constexpr uint32_t kMurmur = 0x10853D, kReaction = 0x10E429;
constexpr uint32_t kHood = 0x5A9DF; // ExecutionHood. The axe comes with the movement
constexpr auto kStep = 200ms;
constexpr float kSees = 9000.f;  // the block from there, further away nothing of it is loaded
constexpr float kTold = 5000.f;  // who hears that there's one
constexpr float kIsThere = 60.f, kIsClose = 100.f, kExact = 30.f;
constexpr float kIsAway = 2600.f; // whoever was let go
constexpr float kUses = 400.f;
constexpr float kPi = 3.14159265f;
constexpr auto kLate = 1200ms;   // whoever comes later than that into a scene doesn't see it from the start, and stands
// How long the way into the movement they wait in takes, before that the game doesn't let them go on
constexpr auto kReadyAfter = 1500ms, kGuardReadyAfter = 5500ms;
constexpr auto kDiesAfter = 700ms, kAsideAfter = 7000ms; // after the axe came down
constexpr float kAsideForce = 2.5f;
constexpr float kCloser = 40.f; // to the block than the mark of the game's own furniture

// This game's own numbers of those who can still be spared. Blows are dealt elsewhere too, so the list is only swapped whole
std::set<uint32_t> s_condemned, s_next;
std::mutex s_condemnedLock;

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
    if (!pFunction)
        return;
    const PapyrusFunction<void, TType, TArgs...> cFunction(pFunction);
    cFunction(apThis, std::move(aArgs)...);
}

void Do(Actor* apActor, const char* acpEvent) noexcept
{
    BSFixedString name(acpEvent);
    if (!apActor->SendAnimationEvent(&name))
        spdlog::info("Execution: {:X} doesn't do {}", apActor->formID, acpEvent);
}

bool IsMine(Actor* apActor) noexcept
{
    return apActor->GetExtension() && !apActor->GetExtension()->IsRemote();
}

bool IsHere(Actor* apActor) noexcept
{
    return apActor && apActor->parentCell && apActor->GetNiNode() && !apActor->IsDead();
}

float Flat(const NiPoint3& acFrom, float aX, float aY) noexcept
{
    return std::hypot(acFrom.x - aX, acFrom.y - aY);
}

// The city's own world or the open country, both have the same numbers
bool IsInCity(const TESObjectREFR* apThing, size_t aCity) noexcept
{
    TESWorldSpace* pWorld = const_cast<TESObjectREFR*>(apThing)->GetWorldSpace();
    return pWorld && (pWorld->formID == 0x3C || pWorld->formID == BattleGround::All()[aCity].WorldId);
}

bool IsBusy(Actor* apActor) noexcept
{
    return apActor->IsInCombat() || Ask<int32_t, Actor>("Actor", "GetSleepState", 0, apActor) > 2 || Ask<bool, Actor>("Actor", "IsPlayerTeammate", false, apActor) || Ask<bool, Actor>("Actor", "IsInDialogueWithPlayer", false, apActor) || apActor->actorState.IsBleedingOut();
}

// The keys of this player: they can look around, and that's all
void LockControls(bool aIsLocked) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Game", aIsLocked ? "DisablePlayerControls" : "EnablePlayerControls");
    if (!pFunction)
        return;
    const PapyrusFunction<void, TESForm, bool, bool, bool, bool, bool, bool, bool, bool, int32_t> cFunction(pFunction);
    cFunction(nullptr, true, true, true, false, true, false, true, false, 0);
}

void PutOn(Actor* apActor, const ExecutionGround::Place& acPlace) noexcept
{
    NiPoint3 at{};
    at.x = acPlace.X;
    at.y = acPlace.Y;
    at.z = std::abs(apActor->position.z - acPlace.Z) < 40.f ? apActor->position.z : acPlace.Z + 4.f;
    apActor->ForcePosition(at);
    apActor->SetRotation(0.f, 0.f, acPlace.Turn);
}

const char* CityOf(size_t aCity) noexcept
{
    return BattleGround::All()[aCity].cpName;
}
} // namespace

ExecutionService::ExecutionService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&ExecutionService::OnUpdate>(this);
    m_notifyConnection = aDispatcher.sink<NotifyExecution>().connect<&ExecutionService::OnNotify>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&ExecutionService::OnDisconnected>(this);
}

void ExecutionService::Send(uint8_t aKind, uint8_t aCity, uint32_t aWho, uint32_t aBy) noexcept
{
    RequestExecution request{};
    request.Kind = aKind;
    request.City = aCity;
    request.Who = aWho;
    request.By = aBy;
    m_transport.Send(request);
}

bool ExecutionService::IsCondemned(const TESObjectREFR* apThing) noexcept
{
    if (!apThing)
        return false;
    const std::scoped_lock lock(s_condemnedLock);
    return s_condemned.count(apThing->formID) != 0;
}

bool ExecutionService::Refuses(const TESObjectREFR* apThing, const TESObjectREFR* apHitter) noexcept
{
    if (!IsCondemned(apThing))
        return false;
    static std::atomic<int64_t> s_told{0};
    const int64_t cNow = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (s_told.exchange(cNow) != cNow)
        spdlog::info("Execution: {:X} can't be hurt before the axe, {:X} tried", apThing->formID, apHitter ? apHitter->formID : 0);
    return true;
}

// Once to ask, and once more to do it
void ExecutionService::OnCondemned(uint32_t aFormId) noexcept
{
    const auto cNow = Clock::now();
    const Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    if (!pActor || cNow < m_nextUse)
        return;
    m_nextUse = cNow + 400ms;
    if (m_asked != aFormId || cNow - m_askedAt > 5s)
    {
        m_asked = aFormId;
        m_askedAt = cNow;
        return Utils::ShowHudMessage("Press the same key again to let them live.");
    }
    m_asked = 0;
    for (const auto& [city, show] : m_shows)
    {
        if (show.What.Victim && show.Victim.FormId == aFormId)
            return Send(RequestExecution::kSpare, city, show.What.Victim);
        for (const auto& [id, waiting] : show.Line)
            if (waiting.FormId == aFormId)
                return Send(RequestExecution::kSpare, city, id);
    }
}

// ---- The block ---------------------------------------------------------------------------------------------------------------

bool ExecutionService::IsBlock(const TESObjectREFR* apThing) noexcept
{
    return apThing && apThing->baseForm && (apThing->baseForm->formID == kBlock || apThing->baseForm->formID == kSecondBlock) && World::Get().GetTransport().IsOnline();
}

void ExecutionService::OnBlock() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cNow = Clock::now();
    if (cNow < m_nextUse)
        return;
    m_nextUse = cNow + 1s;
    const auto cGrounds = ExecutionGround::All();
    for (size_t i = 0; i < cGrounds.size(); ++i)
    {
        const auto cMiddle = cGrounds[i].Middle();
        if (IsInCity(pPlayer, i) && Flat(pPlayer->position, cMiddle.X, cMiddle.Y) < kUses)
            return Send(RequestExecution::kUseBlock, static_cast<uint8_t>(i));
    }
}

void ExecutionService::TakeAway(size_t aCity) noexcept
{
    const auto cIt = m_refs.find(aCity);
    if (cIt == m_refs.end())
        return;
    auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(cIt->second));
    m_refs.erase(cIt);
    // The numbers of things that were made for a moment are given out again
    if (!pRef || pRef->IsDeleted() || !pRef->IsTemporary() || !pRef->baseForm || pRef->baseForm->formID != kBlock)
        return;
    pRef->Disable();
    pRef->Delete();
}

void ExecutionService::KeepBlocks(Clock::time_point aNow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cGrounds = ExecutionGround::All();
    for (size_t i = 0; i < cGrounds.size(); ++i)
    {
        const ExecutionGround& ground = cGrounds[i];
        const bool cIsSeen = !ground.IsThere && (m_blocks >> i & 1) && IsInCity(pPlayer, i) && Flat(pPlayer->position, static_cast<float>(ground.Block.X), static_cast<float>(ground.Block.Y)) < kSees;
        const auto cIt = m_refs.find(i);
        if (!cIsSeen)
        {
            TakeAway(i);
            continue;
        }
        if (auto* pRef = cIt != m_refs.end() ? Cast<TESObjectREFR>(TESForm::GetById(cIt->second)) : nullptr; pRef && !pRef->IsDeleted() && pRef->baseForm && pRef->baseForm->formID == kBlock)
            continue;
        if (aNow < m_nextTry[i])
            continue;
        m_nextTry[i] = aNow + 3s;
        TESForm* pBase = TESForm::GetById(kBlock);
        auto* pRef = pBase ? Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, pPlayer, pBase, 1, false, true) : nullptr;
        if (!pRef)
            continue;
        Call<TESObjectREFR, float, float, float>("ObjectReference", "SetPosition", pRef, static_cast<float>(ground.Block.X), static_cast<float>(ground.Block.Y), static_cast<float>(ground.Block.Z));
        Call<TESObjectREFR, float, float, float>("ObjectReference", "SetAngle", pRef, 0.f, 0.f, ground.Turn * 180.f / kPi);
        pRef->Enable();
        m_refs[i] = pRef->formID;
        spdlog::info("Execution: the block of {} is {:X}", CityOf(i), pRef->formID);
    }
}

// ---- What the server says ----------------------------------------------------------------------------------------------------

void ExecutionService::OnNotify(const NotifyExecution& acMessage) noexcept
{
    const auto cNow = Clock::now();
    m_blocks = acMessage.Blocks;
    for (auto it = m_shows.begin(); it != m_shows.end();)
    {
        const uint8_t cCity = it->first;
        if (std::any_of(acMessage.Shows.begin(), acMessage.Shows.end(), [&](const auto& acWhat) { return acWhat.City == cCity; }))
        {
            ++it;
            continue;
        }
        Finish(it->second);
        it = m_shows.erase(it);
    }
    for (const auto& what : acMessage.Shows)
        if (what.City < ExecutionGround::All().size())
            Take(m_shows[what.City], what, cNow);
}

void ExecutionService::Take(Show& aShow, const NotifyExecution::Show& acWhat, Clock::time_point aNow) noexcept
{
    const bool cIsNew = aShow.Since == Clock::time_point{};
    const uint8_t cWas = cIsNew ? 0xFF : aShow.What.Phase;
    const NotifyExecution::Show was = std::move(aShow.What);
    aShow.What = acWhat;
    aShow.Since = aNow - std::chrono::milliseconds(acWhat.Since * 10);

    // Those in the line, without whoever goes to the block
    std::map<uint32_t, Waiting> line;
    for (size_t i = 0; i < acWhat.Line.size(); ++i)
    {
        const uint32_t cId = acWhat.Line[i].Id;
        if (!cId)
            continue;
        Waiting waiting{};
        if (const auto it = aShow.Line.find(cId); it != aShow.Line.end())
            waiting = it->second;
        else if (cId == was.Victim && aShow.Victim.FormId) // up from the block
        {
            static_cast<Body&>(waiting) = aShow.Victim;
            waiting.IsThere = false;
            Actor* pActor = Cast<Actor>(TESForm::GetById(waiting.FormId));
            if (std::exchange(aShow.Victim.IsLocked, false))
                LockControls(false);
            if (IsHere(pActor) && aShow.Victim.IsReady)
                Do(pActor, "IdleForceDefaultState");
            aShow.Victim = {};
        }
        waiting.Place = static_cast<uint8_t>(i);
        if (acWhat.Line[i].Is == NotifyExecution::kIsFree && !std::exchange(waiting.IsFree, true))
            waiting.FreeSince = aNow;
        line.emplace(cId, waiting);
    }
    if (acWhat.Victim != was.Victim)
    {
        if (Actor* pOld = Cast<Actor>(TESForm::GetById(aShow.Victim.FormId)); IsHere(pOld))
            Release(aShow.Victim);
        aShow.Victim = {};
        if (const auto it = aShow.Line.find(acWhat.Victim); acWhat.Victim && it != aShow.Line.end())
        {
            static_cast<Body&>(aShow.Victim) = it->second;
            aShow.Victim.IsThere = false;
        }
    }
    aShow.Line = std::move(line);
    if (acWhat.Headsman != was.Headsman)
    {
        Release(aShow.Headsman);
        aShow.Headsman = {};
    }
    if (acWhat.Warden != was.Warden)
    {
        Release(aShow.Warden);
        aShow.Warden = {};
    }
    // Whoever isn't asked to watch any more
    std::erase_if(aShow.Guests, [&](auto& aEntry) {
        const bool cIsGone = std::find(acWhat.Guests.begin(), acWhat.Guests.end(), aEntry.first) == acWhat.Guests.end();
        if (cIsGone)
            Release(aEntry.second);
        return cIsGone;
    });
    std::erase_if(aShow.Stirs, [&](auto& aEntry) {
        const bool cIsGone = std::none_of(acWhat.Stirs.begin(), acWhat.Stirs.end(), [&](const auto& acStir) { return acStir.Id == aEntry.first; });
        if (cIsGone)
            Release(aEntry.second);
        return cIsGone;
    });
    for (size_t i = 0; i < acWhat.Guests.size(); ++i)
        if (acWhat.Guests[i])
            aShow.Guests[acWhat.Guests[i]].Place = static_cast<uint8_t>(i);
    for (size_t i = 0; i < acWhat.Stirs.size(); ++i)
    {
        if (!acWhat.Stirs[i].Id)
            continue;
        Guest& stir = aShow.Stirs[acWhat.Stirs[i].Id];
        // Nobody else steps in front of the axe
        const uint8_t cPlace = acWhat.Stirs[i].Does == NotifyExecution::kBlocks ? ExecutionGround::kInTheWay : static_cast<uint8_t>(i % ExecutionGround::kInTheWay);
        stir.IsThere = stir.IsThere && stir.Place == cPlace;
        stir.Place = cPlace;
        stir.Does = acWhat.Stirs[i].Does;
    }

    if (cWas == acWhat.Phase)
        return;
    spdlog::info("Execution: {} phase {}, {:X} dies, {:X} has the axe, {:X} reads, {} in the line, {} watch, {} can't", CityOf(acWhat.City), acWhat.Phase, acWhat.Victim, acWhat.Headsman, acWhat.Warden, acWhat.Line.size(), aShow.Guests.size(), aShow.Stirs.size());
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cMiddle = ExecutionGround::All()[acWhat.City].Middle();
    if (!pPlayer || !IsInCity(pPlayer, acWhat.City) || Flat(pPlayer->position, cMiddle.X, cMiddle.Y) > kTold)
        return;
    const uint32_t cHeard = acWhat.Phase == NotifyExecution::kRead ? kMurmur : acWhat.Phase == NotifyExecution::kBlow ? kReaction : 0;
    if (TESForm* pSound = cHeard ? TESForm::GetById(cHeard) : nullptr)
        if (Actor* pFrom = Utils::GetByServerId<Actor>(acWhat.Headsman); IsHere(pFrom))
            Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pSound, pFrom);
    if (acWhat.Phase == NotifyExecution::kGather)
        Utils::ShowHudMessage(TiltedPhoques::String(fmt::format("There's going to be an execution in {}{}.", CityOf(acWhat.City), acWhat.Left > 90 ? fmt::format(" in {} minutes", (acWhat.Left + 30) / 60) : std::string()).c_str()));
    else if (acWhat.Phase == NotifyExecution::kCalledOff)
        Utils::ShowHudMessage("The execution is called off.");
    else if (acWhat.Victim && Utils::GetByServerId<Actor>(acWhat.Victim) == pPlayer && acWhat.Phase == NotifyExecution::kRead)
        Utils::ShowHudMessage("They take you to the block.");
}

void ExecutionService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    for (auto& [city, show] : m_shows)
        Finish(show);
    m_shows.clear();
    s_next.clear();
    {
        const std::scoped_lock lock(s_condemnedLock);
        s_condemned.clear();
    }
    m_blocks = 0;
    for (size_t i = 0; i < ExecutionGround::All().size(); ++i)
        TakeAway(i);
}

void ExecutionService::Finish(Show& aShow) noexcept
{
    Release(aShow.Victim);
    Release(aShow.Headsman);
    Release(aShow.Warden);
    for (auto& [id, waiting] : aShow.Line)
        LetGo(waiting, Cast<Actor>(TESForm::GetById(waiting.FormId)), false);
    for (auto& [id, guest] : aShow.Guests)
        Release(guest);
    for (auto& [id, stir] : aShow.Stirs)
        Release(stir);
}

// ---- People ------------------------------------------------------------------------------------------------------------------

void ExecutionService::Hold(Body& aBody, Actor* apActor, bool aIsHeld) noexcept
{
    if (std::exchange(aBody.IsHeld, aIsHeld) != aIsHeld)
        Call<Actor, bool>("Actor", "SetRestrained", apActor, aIsHeld);
}

bool ExecutionService::Send(Body& aBody, Actor* apActor, const ExecutionGround::Place& acPlace, float aNear, Clock::time_point aNow) noexcept
{
    const float cFar = Flat(apActor->position, acPlace.X, acPlace.Y);
    if (aBody.IsThere && cFar < 2.f * kIsClose) // pushed a little
        return true;
    if (cFar < aNear)
    {
        aBody.IsThere = true;
        if (std::exchange(aBody.IsWalking, false))
            NpcTalkService::WalkAlone(apActor);
        Hold(aBody, apActor, true);
        apActor->SetRotation(0.f, 0.f, acPlace.Turn);
        return true;
    }
    aBody.IsThere = false;
    if (aNow < aBody.NextStep)
        return false;
    aBody.NextStep = aNow + 500ms;
    Hold(aBody, apActor, false);
    aBody.IsWalking = true;
    NpcTalkService::SendWalking(apActor, PlayerCharacter::Get(), acPlace.X, acPlace.Y, acPlace.Z);
    return false;
}

// Back to their own life
void ExecutionService::LetGo(Body& aBody, Actor* apActor, bool aIsPosed) noexcept
{
    const bool cWasWalking = std::exchange(aBody.IsWalking, false), cWasHeld = aBody.IsHeld;
    aBody.IsThere = false;
    if (!IsHere(apActor))
        return;
    if (aIsPosed)
        Do(apActor, "IdleForceDefaultState");
    if (!IsMine(apActor) || apActor == PlayerCharacter::Get())
        return;
    Hold(aBody, apActor, false);
    if (cWasWalking || cWasHeld)
    {
        NpcTalkService::WalkAlone(apActor);
        Call<Actor>("Actor", "EvaluatePackage", apActor);
    }
}

void ExecutionService::PutHood(Lead& aLead, Actor* apActor, bool aIsOn) noexcept
{
    TESForm* pHood = TESForm::GetById(kHood);
    if (!pHood || apActor == PlayerCharacter::Get() || std::exchange(aLead.HasHood, aIsOn) == aIsOn)
        return;
    if (!aIsOn)
        return Call<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>("ObjectReference", "RemoveItem", apActor, pHood, 1, true, nullptr);
    Call<TESObjectREFR, TESForm*, int32_t, bool>("ObjectReference", "AddItem", apActor, pHood, 1, true);
    Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", apActor, pHood, false, true);
}

void ExecutionService::Release(Guest& aGuest) noexcept
{
    if (!std::exchange(aGuest.IsOut, true))
        LetGo(aGuest, Cast<Actor>(TESForm::GetById(aGuest.FormId)), aGuest.IsThere);
}

void ExecutionService::Release(Lead& aLead) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aLead.FormId));
    if (std::exchange(aLead.IsLocked, false))
        LockControls(false);
    if (pActor && IsMine(pActor))
        PutHood(aLead, pActor, false);
    LetGo(aLead, pActor, std::exchange(aLead.IsReady, false));
}

void ExecutionService::Watch(Show& aShow, uint32_t aServerId, Guest& aGuest, const ExecutionGround::Place& acPlace, Clock::time_point aNow) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(aServerId);
    if (aGuest.IsOut || !IsHere(pActor))
        return;
    const bool cIsNew = aGuest.FormId != pActor->formID, cIsMine = IsMine(pActor), cIsGuest = !aShow.Stirs.count(aServerId);
    const uint8_t cPhase = aShow.What.Phase;
    aGuest.FormId = pActor->formID;
    if (!cIsGuest && aGuest.Does == NotifyExecution::kAttacks)
    {
        if (!cIsMine || cPhase >= NotifyExecution::kLeave || aNow < aGuest.NextPose)
            return;
        aGuest.NextPose = aNow + 2s;
        Actor* pHeadsman = Utils::GetByServerId<Actor>(aShow.What.Headsman);
        if (IsHere(pHeadsman) && !pActor->IsInCombat())
            pActor->StartCombat(pHeadsman);
        return;
    }
    if (cPhase == NotifyExecution::kFight) // everybody for themselves
    {
        if (aGuest.IsThere || aGuest.IsWalking)
            LetGo(aGuest, pActor, aGuest.IsThere);
        return;
    }
    if (cIsMine && ((cIsGuest && IsBusy(pActor)) || (cIsNew && (!NpcTalkService::IsSomebody(pActor) || Ask<bool, Actor>("Actor", "IsChild", true, pActor)))))
    {
        Release(aGuest);
        return Send(RequestExecution::kNotThem, aShow.What.City, aServerId);
    }
    if (cIsNew)
        aGuest.NextStep = aNow + std::chrono::milliseconds(cIsGuest ? aServerId % 9 * 700 : 0); // not all of them at the same moment
    // Whoever goes home does it one after the other
    if (cPhase >= NotifyExecution::kLeave)
    {
        if (aNow - aShow.Since > std::chrono::milliseconds(1000 + aServerId % 8 * 1100))
            Release(aGuest);
        return;
    }
    const bool cWasThere = aGuest.IsThere;
    if (cIsMine)
        Send(aGuest, pActor, acPlace, kIsThere, aNow);
    else
        aGuest.IsThere = Flat(pActor->position, acPlace.X, acPlace.Y) < kIsClose;
    if (!aGuest.IsThere)
        return;
    if (!cWasThere)
        aGuest.NextPose = aNow + std::chrono::milliseconds(300 + aServerId % 7 * 400);
    if (!cIsGuest)
    {
        if (aNow < aGuest.NextPose)
            return;
        aGuest.NextPose = aNow + std::chrono::milliseconds(aGuest.Does == NotifyExecution::kBegs ? 20000 : 4500 + aServerId % 5 * 500);
        static constexpr const char* s_angry[] = {"IdleDialogueAngryStart", "IdlePointFar_01", "idleHeadshake", "IdlePointClose"};
        if (aGuest.Does == NotifyExecution::kBegs)
            return Do(pActor, "IdleKneeling");
        aGuest.ReactedTo = (aGuest.ReactedTo + 1) % std::size(s_angry);
        return Do(pActor, s_angry[aGuest.ReactedTo]);
    }
    // Most cheer when it's done, some just stare
    if (cPhase == NotifyExecution::kBlow && aShow.What.Victim && aGuest.ReactedTo != aShow.What.Victim)
    {
        if (aNow - aShow.Since < std::chrono::milliseconds(aServerId % 5 * 180))
            return;
        aGuest.ReactedTo = aShow.What.Victim;
        aGuest.NextPose = aNow + 12s;
        static constexpr const char* s_after[] = {"SpectatorCheer", "SpectatorClap", "SpectatorCheer", "IdleApplaud3", "SpectatorGawk"};
        return Do(pActor, s_after[aServerId % std::size(s_after)]);
    }
    if (aNow < aGuest.NextPose)
        return;
    aGuest.NextPose = aNow + std::chrono::milliseconds(9000 + aServerId % 11 * 900);
    static constexpr const char* s_before[] = {"SpectatorGawk", "SpectatorTalking", "SpectatorGawk", "SpectatorTalking", "IdleCivilWarCheer"};
    Do(pActor, s_before[(aServerId + (aGuest.ReactedTo ? 1 : 0)) % std::size(s_before)]);
}

// In the line with bound hands, or on the way out of the city
void ExecutionService::Wait(Show& aShow, uint32_t aServerId, Waiting& aWaiting, Clock::time_point aNow) noexcept
{
    Actor* pActor = Utils::GetByServerId<Actor>(aServerId);
    if (!IsHere(pActor) || aWaiting.HasLeft)
        return;
    const bool cIsMine = IsMine(pActor), cIsMe = pActor == PlayerCharacter::Get();
    if (std::exchange(aWaiting.FormId, pActor->formID) != pActor->formID)
    {
        aWaiting.IsHeld = true; // whoever bound them made them stand still
        aWaiting.IsThere = false;
        if (cIsMine && !cIsMe && !aWaiting.IsFree && (Ask<bool, Actor>("Actor", "IsChild", true, pActor) || !NpcTalkService::IsSomebody(pActor) || NpcTalkService::IsNeeded(pActor->formID)))
            return Send(RequestExecution::kNotThem, aShow.What.City, aServerId);
    }
    const size_t cCity = aShow.What.City;
    const auto cMiddle = ExecutionGround::All()[cCity].Middle();
    if (aWaiting.IsFree)
    {
        if (!cIsMine || cIsMe || aNow - aWaiting.FreeSince < 1500ms || aNow < aWaiting.NextStep)
            return;
        const auto& yard = BattleGround::All()[cCity].Yard;
        if (yard.empty() || aNow - aWaiting.FreeSince > 45s || Flat(pActor->position, cMiddle.X, cMiddle.Y) > kIsAway)
        {
            aWaiting.HasLeft = true;
            return LetGo(aWaiting, pActor, false);
        }
        aWaiting.NextStep = aNow + 500ms;
        Hold(aWaiting, pActor, false);
        aWaiting.IsWalking = true;
        const auto& out = yard.front();
        return NpcTalkService::SendWalking(pActor, PlayerCharacter::Get(), static_cast<float>(out.X), static_cast<float>(out.Y), static_cast<float>(out.Z));
    }
    if (aShow.What.Phase >= NotifyExecution::kLeave)
        return;
    // Hands bound from the first step. Right after appearing a body may not take it yet
    if (aNow >= aWaiting.NextPose && !cIsMe)
    {
        BSFixedString pose("OffsetBoundStandingStart");
        aWaiting.NextPose = aNow + (pActor->SendAnimationEvent(&pose) ? 8000ms : 1000ms);
    }
    const auto& spot = ExecutionGround::All()[cCity].Line[aWaiting.Place % ExecutionGround::kInLine];
    ExecutionGround::Place place{static_cast<float>(spot.X), static_cast<float>(spot.Y), static_cast<float>(spot.Z), 0.f};
    place.Turn = std::atan2(cMiddle.X - place.X, cMiddle.Y - place.Y);
    if (cIsMine && !cIsMe)
        Send(aWaiting, pActor, place, kIsThere * 0.6f, aNow);
    else
        aWaiting.IsThere = Flat(pActor->position, place.X, place.Y) < kIsClose;
}

void ExecutionService::PlayLead(Show& aShow, Lead& aLead, uint32_t aServerId, ExecutionGround::Mark aMark, Clock::time_point aNow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    // Left out of it after all: back to their own life
    if (!aServerId && aLead.FormId && aMark == ExecutionGround::kWarden)
    {
        if (Actor* pOld = Cast<Actor>(TESForm::GetById(aLead.FormId)))
            LetGo(aLead, pOld, aLead.IsReady);
        aLead = Lead{};
        return;
    }
    Actor* pActor = aServerId ? Utils::GetByServerId<Actor>(aServerId) : nullptr;
    if (!IsHere(pActor))
        return;
    const bool cIsMe = pActor == pPlayer, cIsMine = IsMine(pActor), cIsVictim = aMark == ExecutionGround::kVictim, cIsGuard = aMark == ExecutionGround::kWarden;
    const uint8_t cPhase = aShow.What.Phase;
    const auto cInto = aNow - aShow.Since;
    if (std::exchange(aLead.FormId, pActor->formID) != pActor->formID)
    {
        aLead.IsReady = aLead.IsThere = false;
        if (cIsVictim)
            aLead.IsHeld = true;
        if (cIsMine && !cIsMe && (Ask<bool, Actor>("Actor", "IsChild", true, pActor) || !NpcTalkService::IsSomebody(pActor) || (cIsVictim && NpcTalkService::IsNeeded(pActor->formID))))
            return Send(RequestExecution::kNotThem, aShow.What.City, aServerId);
        if (cIsMine && aMark == ExecutionGround::kHeadsman && cPhase < NotifyExecution::kLeave)
            PutHood(aLead, pActor, true);
    }
    if (cPhase >= NotifyExecution::kLeave)
    {
        if (aLead.IsReady || aLead.IsHeld || aLead.IsWalking || aLead.IsLocked || aLead.HasHood)
            Release(aLead);
        return;
    }
    if (!cIsVictim && cIsMine && cPhase != NotifyExecution::kGather && cPhase != NotifyExecution::kBlow && pActor->IsInCombat() && aNow >= aShow.NextFight)
    {
        aShow.NextFight = aNow + 1500ms;
        Send(RequestExecution::kFight, aShow.What.City);
    }
    if (cPhase == NotifyExecution::kFight)
    {
        if (!cIsVictim && (aLead.IsReady || aLead.IsHeld || aLead.IsWalking || aLead.IsLocked))
        {
            if (std::exchange(aLead.IsLocked, false))
                LockControls(false);
            LetGo(aLead, pActor, std::exchange(aLead.IsReady, false));
        }
        return;
    }
    if (cIsVictim && cPhase == NotifyExecution::kGather)
        return;

    // To their mark, and in the end they're put on it
    auto cPlace = ExecutionGround::All()[aShow.What.City].At(aMark);
    if (cIsVictim) // right behind the block, not an arm's length before it
    {
        cPlace.X += std::sin(cPlace.Turn) * kCloser;
        cPlace.Y += std::cos(cPlace.Turn) * kCloser;
    }
    const bool cIsTime = cPhase >= NotifyExecution::kReady;
    if (cIsMe)
    {
        if (cPhase == NotifyExecution::kRead && std::exchange(aLead.IsLocked, false)) // until the next one is there
        {
            LockControls(false);
            LetGo(aLead, pActor, std::exchange(aLead.IsReady, false));
        }
        if (cIsTime && !std::exchange(aLead.IsLocked, true))
        {
            PlayerCamera::Get()->ForceThirdPerson();
            if (pActor->actorState.IsWeaponDrawn())
                pActor->SetWeaponDrawnEx(false);
            LockControls(true);
            PutOn(pActor, cPlace);
            aLead.IsThere = true;
        }
    }
    else if (!cIsMine)
        aLead.IsThere = cIsTime || Flat(pActor->position, cPlace.X, cPlace.Y) < kExact * 1.5f;
    else if (!aLead.IsThere)
    {
        if (cIsTime)
        {
            if (std::exchange(aLead.IsWalking, false))
                NpcTalkService::WalkAlone(pActor);
            Hold(aLead, pActor, true);
            aLead.IsThere = true;
        }
        else
            Send(aLead, pActor, cPlace, kExact, aNow);
        if (aLead.IsThere)
            PutOn(pActor, cPlace);
    }
    if (!aLead.IsThere)
        return;
    if (!aLead.IsReady)
    {
        if (cPhase >= NotifyExecution::kBlow)
            return;
        aLead.IsReady = true;
        aLead.ReadyAt = aNow;
        if (!cIsVictim)
            return Do(pActor, cIsGuard ? "IdleExecutionGuardIdle" : "IdleExecutionerIdle");
        // On both knees with bound hands. The game's own idle of a chopping block only bows their head, standing
        Do(pActor, "OffsetStop");
        return Do(pActor, cPhase == NotifyExecution::kReady ? "IdleBoundKneesStart" : "IdleBoundKneesEnterInstant");
    }
    // The game only lets them go on from there, so it's asked for again until it does
    // Who dies stays down on the block as they are. The game takes no chop of their own from there, and the headsman's killed some of them as the axe went up
    if (!cIsVictim && cPhase == NotifyExecution::kChop && cInto < kLate && aNow - aLead.ReadyAt > (cIsGuard ? Clock::duration(kGuardReadyAfter) : Clock::duration(kReadyAfter)))
    {
        if (cIsGuard && cIsMine)
            Hold(aLead, pActor, false); // he takes a step
        return Do(pActor, "IdleExecutionerChop");
    }
    if (cIsGuard && cIsMine && !aLead.IsHeld && cPhase == NotifyExecution::kBlow && cInto > 7s)
    {
        Hold(aLead, pActor, true);
        PutOn(pActor, cPlace);
    }
}

// The head, the death, and out of the way of the next one
void ExecutionService::PlayEnd(Show& aShow, Clock::time_point aNow) noexcept
{
    const uint32_t cId = aShow.What.Victim;
    const auto cInto = aNow - aShow.Since;
    if (aShow.What.Phase != NotifyExecution::kBlow || !cId)
        return;
    Actor* pVictim = Utils::GetByServerId<Actor>(cId);
    if (!pVictim || !pVictim->GetNiNode())
        return;
    const float cTurn = ExecutionGround::All()[aShow.What.City].Turn;
    if (aShow.CutId != cId)
    {
        aShow.CutId = cId;
        if (cInto < 3s)
        {
            m_world.ctx().at<GoreService>().CutHead(pVictim, static_cast<uint8_t>(static_cast<int>(std::lround(cTurn / (2.f * kPi) * 256.f)) & 0xFF), 40);
            // Whoever stands near feels the axe in the wood
            if (const PlayerCharacter* pPlayer = PlayerCharacter::Get(); pPlayer && Flat(pPlayer->position, pVictim->position.x, pVictim->position.y) < 900.f)
            {
                Call<TESForm, TESObjectREFR*, float, float>("Game", "ShakeCamera", nullptr, pVictim, 0.3f, 0.35f);
                Call<TESForm, float, float, float>("Game", "ShakeController", nullptr, 0.4f, 0.4f, 0.25f);
            }
        }
    }
    if (!IsMine(pVictim) || Ask<bool, Actor>("Actor", "IsChild", true, pVictim))
        return;
    if (cInto > kDiesAfter && aShow.KilledId != cId)
    {
        // The game that has them. Everybody else hears of it as of any other death
        aShow.KilledId = cId;
        if (std::exchange(aShow.Victim.IsLocked, false))
            LockControls(false);
        spdlog::info("Execution: {:X} loses their head, dead already {}", pVictim->formID, pVictim->IsDead());
        if (!pVictim->IsDead())
        {
            Hold(aShow.Victim, pVictim, false);
            pVictim->Kill();
        }
    }
    if (cInto > kAsideAfter && aShow.AsideId != cId)
    {
        aShow.AsideId = cId;
        Actor* pHeadsman = Utils::GetByServerId<Actor>(aShow.What.Headsman);
        if (pHeadsman && pVictim->IsDead() && pVictim != PlayerCharacter::Get())
            Call<TESObjectREFR, Actor*, float>("ObjectReference", "PushActorAway", pHeadsman, pVictim, kAsideForce);
    }
}

void ExecutionService::Play(Show& aShow, Clock::time_point aNow) noexcept
{
    const ExecutionGround& ground = ExecutionGround::All()[aShow.What.City];
    PlayLead(aShow, aShow.Headsman, aShow.What.Headsman, ExecutionGround::kHeadsman, aNow);
    PlayLead(aShow, aShow.Warden, aShow.What.Warden, ExecutionGround::kWarden, aNow);
    PlayLead(aShow, aShow.Victim, aShow.What.Victim, ExecutionGround::kVictim, aNow);
    PlayEnd(aShow, aNow);
    for (auto& [id, waiting] : aShow.Line)
        Wait(aShow, id, waiting, aNow);
    const auto cMiddle = ground.Middle();
    for (auto& [id, guest] : aShow.Guests)
    {
        const auto& spot = ground.Onlookers[guest.Place % ExecutionGround::kOnlookers];
        ExecutionGround::Place place{static_cast<float>(spot.X), static_cast<float>(spot.Y), static_cast<float>(spot.Z), 0.f};
        place.Turn = std::atan2(cMiddle.X - place.X, cMiddle.Y - place.Y);
        Watch(aShow, id, guest, place, aNow);
    }
    for (auto& [id, stir] : aShow.Stirs)
        if (aShow.What.Phase > NotifyExecution::kGather || stir.IsThere)
            Watch(aShow, id, stir, ground.Before(stir.Place), aNow);
    if (aShow.What.Phase >= NotifyExecution::kLeave)
        return;
    if (aShow.What.Victim && aShow.What.Phase < NotifyExecution::kBlow)
        s_next.insert(aShow.Victim.FormId);
    for (const auto& [id, waiting] : aShow.Line)
        if (!waiting.IsFree && waiting.FormId)
            s_next.insert(waiting.FormId);
}

void ExecutionService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (cNow < m_nextStep || (m_shows.empty() && !m_blocks && m_refs.empty() && s_condemned.empty()) || !pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode() || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextStep = cNow + kStep;
    KeepBlocks(cNow);
    s_next.clear();
    for (auto& [city, show] : m_shows)
        Play(show, cNow);
    {
        const std::scoped_lock lock(s_condemnedLock);
        s_condemned = s_next;
    }
}

// ---- Tests -------------------------------------------------------------------------------------------------------------------

void ExecutionService::TestStart(uint32_t aVictimId, uint32_t aHeadsmanId) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto cServerId = [&](uint32_t aFormId) -> uint32_t {
        for (const auto cEntity : m_world.view<FormIdComponent>())
            if (m_world.get<FormIdComponent>(cEntity).Id == aFormId)
                if (const auto cId = Utils::GetServerId(cEntity))
                    return *cId;
        return 0;
    };
    size_t nearest = 0;
    float best = 1e9f;
    for (size_t i = 0; i < ExecutionGround::All().size(); ++i)
        if (const float cFar = Flat(pPlayer->position, static_cast<float>(ExecutionGround::All()[i].Block.X), static_cast<float>(ExecutionGround::All()[i].Block.Y)); cFar < best)
        {
            best = cFar;
            nearest = i;
        }
    spdlog::info("Execution: test in {}, {:X} is {:X}, {:X} is {:X}", CityOf(nearest), aVictimId, cServerId(aVictimId), aHeadsmanId, aHeadsmanId ? cServerId(aHeadsmanId) : 0);
    Send(RequestExecution::kTest, static_cast<uint8_t>(nearest), cServerId(aVictimId), aHeadsmanId ? cServerId(aHeadsmanId) : 0);
}

void ExecutionService::TestReport() const noexcept
{
    for (const auto& [city, show] : m_shows)
    {
        const ExecutionGround& ground = ExecutionGround::All()[city]; // no lambda may hold a part of a pair
        const auto cTell = [&ground](const char* acpWho, const Lead& acLead, ExecutionGround::Mark aMark) {
            const auto* pActor = Cast<Actor>(TESForm::GetById(acLead.FormId));
            const auto cPlace = ground.At(aMark);
            spdlog::info("Execution: {} {:X} {:.0f} from the mark, there {}, ready {}, held {}, walks {}, locked {}", acpWho, acLead.FormId, pActor ? Flat(pActor->position, cPlace.X, cPlace.Y) : -1.f, acLead.IsThere, acLead.IsReady, acLead.IsHeld, acLead.IsWalking, acLead.IsLocked);
        };
        spdlog::info("Execution: {} phase {}, {} watch, {} of them there, {} can't just watch", CityOf(city), show.What.Phase, show.Guests.size(), std::count_if(show.Guests.begin(), show.Guests.end(), [](const auto& acEntry) { return acEntry.second.IsThere; }), show.Stirs.size());
        cTell("dies", show.Victim, ExecutionGround::kVictim);
        cTell("axe", show.Headsman, ExecutionGround::kHeadsman);
        cTell("guard", show.Warden, ExecutionGround::kWarden);
        for (const auto& [id, waiting] : show.Line)
            spdlog::info("Execution: {:X} place {} there {}, held {}, walks {}, free {}", waiting.FormId, waiting.Place, waiting.IsThere, waiting.IsHeld, waiting.IsWalking, waiting.IsFree);
    }
    spdlog::info("Execution: {} going on, blocks {:X}, {} put up", m_shows.size(), m_blocks, m_refs.size());
}
