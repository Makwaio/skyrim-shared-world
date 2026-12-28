#include <TiltedOnlinePCH.h>

#include <Services/CharacterService.h>
#include <Services/NpcTalkService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/ActorRemovedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/MountRequest.h>
#include <Messages/NotifyMount.h>

#include <Forms/BGSAction.h>
#include <Games/ActorExtension.h>
#include <Games/Animation/ActorMediator.h>
#include <Games/Animation/TESActionData.h>
#include <Games/Memory.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <BSCore/BSTSmartPointer.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <atomic>
#include <cmath>
#include <mutex>
#include <random>
#include <unordered_set>

namespace
{
using Clock = std::chrono::steady_clock;

constexpr auto kStep = 250ms;
constexpr auto kGetsOnIn = 20s, kTryAgain = 4s; // or they walk
constexpr float kBeside = 700.f;                // nobody gets on a horse further away
constexpr auto kTellAgain = 10s;                // the server, who rides what
constexpr auto kStands = 20s, kFoughtLately = 12s;
constexpr float kAStep = 100.f;
constexpr float kReach = 170.f, kHeight = 130.f; // the game gives a rider 135, from body to body
constexpr float kBehind = 2.1f;                  // further round than this no swing goes
constexpr int kSwingEvery = 1700, kSwingMore = 1300; // milliseconds
constexpr float kSees = 2600.f;
constexpr auto kLooseUnseen = 5s, kLooseStays = 180s;
constexpr float kUnseen = 3500.f;
constexpr uint32_t kRightAttack = 0x13005, kLeftAttack = 0x13004; // to that side of the horse

std::mutex s_lock;
std::unordered_set<uint32_t> s_up;
std::atomic<RiderService::Way> s_way{RiderService::Way::kFight};
std::atomic<uint32_t> s_kept{}; // how often the game wanted one to get off

// 1.7.104: Actor::Dismount, and the one that makes whoever sits, lies or rides get up before a fight
using TDismount = bool(Actor*);
using TGetUp = uint64_t(Actor*);
TDismount* RealDismount = nullptr;
TGetUp* RealGetUp = nullptr;

bool HookDismount(Actor* apActor)
{
    if (RiderService::StaysUp(apActor))
    {
        ++s_kept;
        return false; // not busy getting off, so whatever they wanted to do goes on from the saddle
    }
    return RealDismount(apActor);
}

uint64_t HookGetUp(Actor* apActor)
{
    return RiderService::StaysUp(apActor) ? 0 : RealGetUp(apActor);
}

TiltedPhoques::Initializer s_riderHooks(
    []()
    {
        POINTER_SKYRIMSE(TDismount, s_dismount, 37906);
        POINTER_SKYRIMSE(TGetUp, s_getUp, 37569);
        RealDismount = s_dismount.Get();
        RealGetUp = s_getUp.Get();
        TP_HOOK(&RealDismount, HookDismount);
        TP_HOOK(&RealGetUp, HookGetUp);
    });

bool IsOnMount(const Actor* apActor) noexcept
{
    using TIsOnMount = bool(const Actor*);
    POINTER_SKYRIMSE(TIsOnMount, s_isOnMount, 17965);
    return s_isOnMount.Get()(apActor);
}

struct InSaddle : BSIntrusiveRefCounted // MountInteraction. Only the game makes them, and deletes them
{
    virtual ~InSaddle();
    uint8_t Rest[0x28];
};
static_assert(sizeof(InSaddle) == 0x38);

// The game's way for somebody who's on a horse already when the place loads (Actor::PutActorOnMountQuick, 37904), only with this horse
// and not the nearest one
bool PutInSaddle(Actor* apRider, Actor* apHorse) noexcept
{
    using TCanMount = bool(Actor*, Actor*);
    using TMakeInteraction = InSaddle*(void*, Actor*, Actor*);
    using TBegin = void(BSTSmartPointer<InSaddle>*);
    POINTER_SKYRIMSE(TCanMount, s_canMount, 38706);
    POINTER_SKYRIMSE(TMakeInteraction, s_makeInteraction, 40345);
    POINTER_SKYRIMSE(TBegin, s_begin, 41532);

    if (!s_canMount.Get()(apRider, apHorse))
        return false;
    void* const pMemory = Memory::Allocate(sizeof(InSaddle));
    if (!pMemory)
        return false;
    BSTSmartPointer<InSaddle> spInteraction(s_makeInteraction.Get()(pMemory, apRider, apHorse));
    s_begin.Get()(&spInteraction);
    BSFixedString sits("HorseEnterInstant");
    apRider->SendAnimationEvent(&sits);
    return true;
}
bool IsHostileTo(Actor* apActor, Actor* apOther) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsHostileToActor, Actor*);
    return s_pIsHostileToActor(apActor, apOther);
}

float Flat(const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    return std::hypot(acA.x - acB.x, acA.y - acB.y);
}

// How far round somebody is: 0 ahead, to the right up to pi, to the left down to -pi
float SideOf(const Actor* apActor, const NiPoint3& acAt) noexcept
{
    constexpr float cPi = 3.14159265f;
    float turn = std::atan2(acAt.x - apActor->position.x, acAt.y - apActor->position.y) - apActor->rotation.z;
    while (turn > cPi)
        turn -= 2.f * cPi;
    while (turn < -cPi)
        turn += 2.f * cPi;
    return turn;
}

template <class T> void ForEachNear(const T& acCallback) noexcept
{
    acCallback(static_cast<Actor*>(PlayerCharacter::Get()));
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor->baseForm && !pActor->IsDisabled())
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

const LocalComponent* FindOwn(World& aWorld, uint32_t aFormId) noexcept
{
    const auto cView = aWorld.view<FormIdComponent, LocalComponent>();
    for (const auto entity : cView)
    {
        if (cView.get<FormIdComponent>(entity).Id == aFormId)
            return &cView.get<LocalComponent>(entity);
    }
    return nullptr;
}

// Of anybody the server knows, whoever's game runs them
uint32_t FindForm(World& aWorld, uint32_t aServerId) noexcept
{
    for (const auto entity : aWorld.view<FormIdComponent, RemoteComponent>())
    {
        if (aWorld.get<RemoteComponent>(entity).Id == aServerId)
            return aWorld.get<FormIdComponent>(entity).Id;
    }
    for (const auto entity : aWorld.view<FormIdComponent, LocalComponent>())
    {
        if (aWorld.get<LocalComponent>(entity).Id == aServerId)
            return aWorld.get<FormIdComponent>(entity).Id;
    }
    return 0;
}

int Dice(int aSides) noexcept
{
    static std::minstd_rand s_random{std::random_device{}()};
    return std::uniform_int_distribution<int>(0, aSides - 1)(s_random);
}
} // namespace

RiderService::RiderService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&RiderService::OnUpdate>(this);
    m_mountConnection = aDispatcher.sink<NotifyMount>().connect<&RiderService::OnNotifyMount>(this);
    m_removedConnection = aDispatcher.sink<ActorRemovedEvent>().connect<&RiderService::OnActorRemoved>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&RiderService::OnDisconnected>(this);
}

bool RiderService::StaysUp(const Actor* apActor) noexcept
{
    if (!apActor)
        return false;
    {
        std::scoped_lock _(s_lock);
        if (!s_up.count(apActor->formID))
            return false;
    }
    return IsOnMount(apActor) && !const_cast<Actor*>(apActor)->IsDead();
}

bool RiderService::IsGettingOn(const Actor* apActor) noexcept
{
    {
        std::scoped_lock _(s_lock);
        if (!s_up.count(apActor->formID))
            return false;
    }
    return !IsOnMount(apActor);
}
bool RiderService::IsRidingPast(uint32_t aFormId) noexcept
{
    if (s_way == Way::kFight)
        return false;
    std::scoped_lock _(s_lock);
    return s_up.count(aFormId) != 0;
}

void RiderService::SetWay(Way aWay) noexcept
{
    s_way = aWay;
}

void RiderService::Remember() noexcept
{
    std::scoped_lock _(s_lock);
    s_up.clear();
    for (const auto& [formId, rider] : m_riders)
        s_up.insert(formId);
}

void RiderService::Pair(uint32_t aRiderId, uint32_t aHorseId) noexcept
{
    const auto cNow = Clock::now();
    m_loose.erase(aHorseId);
    Rider rider{};
    rider.HorseId = aHorseId;
    rider.Since = rider.MovedAt = cNow;
    m_riders.insert_or_assign(aRiderId, rider);
    Remember();
}

void RiderService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    m_loose.erase(acEvent.FormId);
    if (const auto it = m_riders.find(acEvent.FormId); it != m_riders.end())
    {
        m_loose[it->second.HorseId] = Clock::now();
        m_riders.erase(it);
        Remember();
    }
}

void RiderService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_riders.clear();
    m_loose.clear();
    Remember();
}

// ---- Between the games -----------------------------------------------------------------------------------------------------

void RiderService::Tell(uint32_t aRiderId, uint32_t aHorseId, uint8_t aKind) noexcept
{
    const LocalComponent* pRider = FindOwn(m_world, aRiderId);
    if (!pRider || !m_transport.IsOnline())
        return;
    MountRequest request{};
    request.Kind = aKind;
    request.RiderId = pRider->Id;
    request.RiderOwnershipEpoch = pRider->OwnershipEpoch;
    if (aKind == MountRequest::kRides)
    {
        const LocalComponent* pHorse = FindOwn(m_world, aHorseId);
        if (!pHorse)
            return;
        request.MountId = pHorse->Id;
        request.MountOwnershipEpoch = pHorse->OwnershipEpoch;
    }
    m_transport.Send(request);
}

void RiderService::OnNotifyMount(const NotifyMount& acMessage) noexcept
{
    if (acMessage.Kind == MountRequest::kGetsOn)
        return; // one of the game's own, see CharacterService
    const uint32_t cRiderId = FindForm(m_world, acMessage.RiderId);
    if (!cRiderId || FindOwn(m_world, cRiderId)) // not here yet, it comes again. Or this game knows better
        return;
    const auto it = m_riders.find(cRiderId);
    if (acMessage.Kind == MountRequest::kGotOff)
    {
        if (it != m_riders.end())
            GetOff(cRiderId, "their game says so");
        return;
    }
    const uint32_t cHorseId = FindForm(m_world, acMessage.MountId);
    if (cHorseId && (it == m_riders.end() || it->second.HorseId != cHorseId))
        Pair(cRiderId, cHorseId);
}

void RiderService::GetOff(uint32_t aRiderId, const char* acpWhy) noexcept
{
    const auto it = m_riders.find(aRiderId);
    if (it == m_riders.end())
        return;
    const Rider cRider = it->second;
    const auto cNow = Clock::now();
    spdlog::info("Riders: {:X} gets off {:X} after {} s, {}. {} swings", aRiderId, cRider.HorseId, std::chrono::duration_cast<std::chrono::seconds>(cNow - cRider.Since).count(), acpWhy, cRider.Swings);
    Tell(aRiderId, cRider.HorseId, MountRequest::kGotOff);
    m_riders.erase(it);
    m_loose[cRider.HorseId] = cNow;
    Remember();
    Actor* pRider = Cast<Actor>(TESForm::GetById(aRiderId));
    if (!pRider || pRider->IsDead() || !pRider->GetNiNode())
        return;
    if (cRider.PreyId)
        NpcTalkService::StopRiding(pRider);
    if (IsOnMount(pRider))
        RealDismount(pRider);
}

// ---- Four times a second ---------------------------------------------------------------------------------------------------

void RiderService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextStep || (m_riders.empty() && m_loose.empty()))
        return;
    m_nextStep = cNow + kStep;
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;

    std::vector<std::pair<uint32_t, const char*>> done;
    for (auto& [formId, rider] : m_riders)
    {
        Actor* pRider = Cast<Actor>(TESForm::GetById(formId));
        Actor* pHorse = Cast<Actor>(TESForm::GetById(rider.HorseId));
        const char* cpWhy = nullptr;
        if (!pRider || pRider->IsDead())
            cpWhy = "dead";
        else if (!pHorse || pHorse->IsDead())
            cpWhy = "the horse is dead";
        else if (pRider->GetNiNode() && pHorse->GetNiNode())
            cpWhy = Ride(rider, pRider, pHorse, FindOwn(m_world, formId) != nullptr, cNow);
        else
            rider.Since = rider.MovedAt = cNow; // the time to get on begins when both are there
        if (cpWhy)
            done.emplace_back(formId, cpWhy);
    }
    for (const auto& [formId, cpWhy] : done)
        GetOff(formId, cpWhy);
    ClearHorses(cNow);
}

const char* RiderService::Ride(Rider& aRider, Actor* apRider, Actor* apHorse, bool aIsOwn, Clock::time_point aNow) noexcept
{
    const bool cWasUp = std::exchange(aRider.IsUp, IsOnMount(apRider));
    if (!aRider.IsUp)
    {
        if (!aIsOwn) // sits already in the game it comes from
        {
            if (aNow >= aRider.NextTry)
            {
                aRider.NextTry = aNow + kTryAgain;
                ++aRider.Tries;
                spdlog::info("Riders: {:X} is put on {:X}, {}. try: {}", apRider->formID, aRider.HorseId, aRider.Tries, PutInSaddle(apRider, apHorse));
            }
            return nullptr;
        }
        if (aNow - aRider.Since > kGetsOnIn)
            return aRider.NextTold == Clock::time_point{} ? "couldn't get on" : "was thrown off";
        // A fight takes them away from the horse, and asking somebody again who's halfway up makes the game get them down
        if (apRider->IsInCombat())
        {
            apRider->StopCombat();
            aRider.NextTry = std::min(aRider.NextTry, aNow + 1s);
        }
        if (apRider->actorState.IsInFurniture())
            return nullptr;
        if (aNow >= aRider.NextTry && Flat(apRider->position, apHorse->position) < kBeside)
        {
            aRider.NextTry = aNow + (aRider.Tries > 4 ? 30s : kTryAgain);
            ++aRider.Tries;
            const bool cStarts = apRider->InitiateMountPackage(apHorse);
            spdlog::info("Riders: {:X} gets on {:X}, {}. try: {}", apRider->formID, aRider.HorseId, aRider.Tries, cStarts);
        }
        return nullptr;
    }
    if (!cWasUp)
    {
        spdlog::info("Riders: {:X} is up on {:X}, own {}", apRider->formID, aRider.HorseId, aIsOwn);
        aRider.MovedAt = aRider.SwungAt = aNow;
        aRider.Tries = 0;
    }
    if (!aIsOwn)
        return nullptr;

    if (aNow >= aRider.NextTold)
    {
        aRider.NextTold = aNow + (FindOwn(m_world, aRider.HorseId) ? kTellAgain : 1s); // the server doesn't know the horse at first
        Tell(apRider->formID, aRider.HorseId, MountRequest::kRides);
    }
    Fight(aRider, apRider, aNow);

    if (std::hypot(apRider->position.x - aRider.LastX, apRider->position.y - aRider.LastY) > kAStep)
    {
        aRider.LastX = apRider->position.x;
        aRider.LastY = apRider->position.y;
        aRider.MovedAt = aNow;
    }
    if (apRider->IsInCombat() && aNow - aRider.MovedAt > kStands && aNow - aRider.SwungAt > kFoughtLately)
        return "gets nowhere";
    return nullptr;
}

void RiderService::Fight(Rider& aRider, Actor* apRider, Clock::time_point aNow) noexcept
{
    const Way cWay = s_way;
    const bool cIsFighting = apRider->IsInCombat();
    if (cWay != Way::kFight && cIsFighting)
        apRider->StopCombat();

    // Whoever is beside them, and with kHunt the one to go for
    Actor *pBeside = nullptr, *pPrey = nullptr;
    float beside = kReach, prey = kSees;
    const bool cLooks = cWay == Way::kHunt && aNow >= aRider.NextHunt;
    const Actor* pTarget = cWay == Way::kFight && cIsFighting ? apRider->GetCombatTarget() : nullptr;
    ForEachNear([&](Actor* apOther) {
        if (apOther == apRider || apOther->formID == aRider.HorseId || apOther->IsMount() || apOther->IsDead())
            return;
        const float cAway = Flat(apOther->position, apRider->position), cAbove = std::abs(apOther->position.z - apRider->position.z);
        if (cAway >= (cLooks ? prey : beside) || cAbove > (cAway < kReach ? kHeight : 500.f) || !IsHostileTo(apRider, apOther))
            return;
        if (cLooks)
        {
            prey = cAway;
            pPrey = apOther;
        }
        if (cAway < beside && cAbove <= kHeight && std::abs(SideOf(apRider, apOther->position)) < kBehind)
        {
            beside = apOther == pTarget ? 0.f : cAway;
            pBeside = apOther;
        }
    });

    if (cLooks)
    {
        aRider.NextHunt = aNow + 2s;
        aRider.PreyId = pPrey ? pPrey->formID : 0;
    }
    if (cWay == Way::kHunt)
    {
        if (Actor* pGoesFor = Cast<Actor>(TESForm::GetById(aRider.PreyId)); pGoesFor && !pGoesFor->IsDead())
            NpcTalkService::RideTo(apRider, pGoesFor);
        else if (std::exchange(aRider.PreyId, 0))
            NpcTalkService::StopRiding(apRider);
    }

    if (!pBeside && !cIsFighting && !aRider.PreyId)
        return;
    if (!apRider->actorState.IsWeaponDrawn())
    {
        if (aNow >= aRider.NextDraw)
        {
            aRider.NextDraw = aNow + 3s;
            apRider->SetWeaponDrawn(true);
        }
        return;
    }
    if (!pBeside || aNow < aRider.NextSwing || apRider->actorState.GetAttackState() != 0)
        return;
    aRider.NextSwing = aNow + std::chrono::milliseconds(kSwingEvery + Dice(kSwingMore));
    const float cSide = SideOf(apRider, pBeside->position);
    auto* pAction = Cast<BGSAction>(TESForm::GetById(cSide >= 0.f ? kRightAttack : kLeftAttack));
    if (!pAction)
        return;
    TESActionData action(2, apRider, pAction, nullptr);
    const bool cSwings = ActorMediator::Get()->PerformAction(&action);
    if (cSwings)
    {
        ++aRider.Swings;
        aRider.SwungAt = aNow;
    }
    spdlog::info("Riders: {:X} swings at {:X}, {:.0f} away, {:.0f} degrees round, health {:.0f}: {}", apRider->formID, pBeside->formID, Flat(pBeside->position, apRider->position), cSide * 57.3f, pBeside->GetActorValue(ActorValueInfo::kHealth), cSwings);
}

// They were only made for their rider. Whoever's game runs a horse takes it away, best when nobody looks
void RiderService::ClearHorses(Clock::time_point aNow) noexcept
{
    std::erase_if(m_loose, [&](const auto& acLoose) {
        const auto& [formId, since] = acLoose;
        const Actor* pHorse = Cast<Actor>(TESForm::GetById(formId));
        if (!pHorse)
            return true;
        if (aNow - since < kLooseUnseen || (aNow - since < kLooseStays && ToNearestPlayer(pHorse->position) < kUnseen) || !FindOwn(m_world, formId))
            return false;
        CharacterService::DeleteTempActor(formId);
        return true;
    });
}

std::string RiderService::Report() noexcept
{
    const auto cNow = Clock::now();
    std::string text = fmt::format("way {}, {} riders, {} loose horses, kept in the saddle {} times\n", static_cast<int>(s_way.load()), m_riders.size(), m_loose.size(), s_kept.load());
    for (const auto& [formId, rider] : m_riders)
    {
        Actor* pRider = Cast<Actor>(TESForm::GetById(formId));
        const Actor* pHorse = Cast<Actor>(TESForm::GetById(rider.HorseId));
        if (!pRider || !pHorse)
            continue;
        const Actor* pTarget = pRider->IsInCombat() ? pRider->GetCombatTarget() : Cast<Actor>(TESForm::GetById(rider.PreyId));
        text += fmt::format("{:08X} on {:08X}{}{}{}{} at {:.0f} {:.0f} {:.0f}, horse {:.0f} away, stood {:.0f} s, target {:X} {:.0f} away, health {:.0f}, horse's {:.0f}, {} swings\n", formId, rider.HorseId, FindOwn(m_world, formId) ? " own" : "", rider.IsUp ? " up" : " on foot",
                            pRider->IsInCombat() ? " fights" : "", pRider->actorState.IsWeaponDrawn() ? " drawn" : "", pRider->position.x, pRider->position.y, pRider->position.z, Flat(pRider->position, pHorse->position), std::chrono::duration<float>(cNow - rider.MovedAt).count(), pTarget ? pTarget->formID : 0,
                            pTarget ? Flat(pTarget->position, pRider->position) : 0.f, pRider->GetActorValue(ActorValueInfo::kHealth), const_cast<Actor*>(pHorse)->GetActorValue(ActorValueInfo::kHealth), rider.Swings);
    }
    return text;
}
