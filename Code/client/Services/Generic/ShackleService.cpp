#include <TiltedOnlinePCH.h>
#include <Services/ModKeys.h>

#include <Services/NpcTalkService.h>
#include <Services/PapyrusService.h>
#include <Services/PrisonService.h>
#include <Forms/ActorValueInfo.h>
#include <atomic>
#include <Events/ActivateEvent.h>
#include <Services/OverlayService.h>
#include <Services/ShackleService.h>
#include <Services/BattleService.h>
#include <Services/BrawlService.h>
#include <Services/CartSeats.h>
#include <Camera/PlayerCamera.h>
#include <fstream>
#include <Events/BoundUnderEvent.h>
#include <Events/BoundUpEvent.h>
#include <Services/WorldActorsService.h>
#include <Messages/NotifySpawnEnemies.h>
#if __has_include(<Services/TakedownService.h>)
#include <Services/TakedownService.h>
#endif
#include <Services/TransportService.h>
#include <Services/VoiceService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/RequestShackle.h>
#include <Structs/BattleRoad.h>
#include <Structs/GridCellCoords.h>

#include <AI/AIProcess.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <cmath>
#include <regex>

namespace
{
using Clock = std::chrono::steady_clock;

enum How : uint8_t // Shackles::How on the server
{
    kStays,
    kFollows,
    kSits,
    kKneels,
    kGetsIn,
    kRides,
    kFree = 0xFF,
};

constexpr auto kHeldFor = 700ms;
constexpr auto kStep = 250ms;
constexpr auto kPoseAgain = 6s; // the game forgets such a pose now and then: after a door, a stumble, a scene
constexpr float kHands = 130.f, kInView = 0.7f;
constexpr float kCartReach = 500.f;
constexpr float kBehind = 130.f, kApart = 90.f, kLost = 3500.f;
constexpr float kSlack = 260.f; // a led player this close isn't pulled
constexpr float kRope = 550.f, kRopeEnds = 3000.f; // a bound player further away than this is pulled, or brought after
constexpr float kPi = 3.14159265f;

constexpr uint32_t kCartBase = 0x75C16; // the cart of the ride to Helgen, filled in by find_ids.py
constexpr uint32_t kCuffs = 0x103941;    // for their wrists, the same
constexpr float kFrontAxle = 107.f; // the model has its middle there
constexpr int32_t kKeyframed = 4;
constexpr float kAhead = 0.2f; // the cart is always on its way to where it has to be this much later
constexpr auto kMoveEvery = 80ms;
constexpr float kSeesCart = 11000.f;
constexpr uint32_t kNothingPushes = 1 << 4; // the game's own mark for "no collision"

// To the right of the middle of the cart, ahead of it, above it, and turned: measured in the game with @cartseat
struct Place
{
    float Right, Ahead, Up, Turn;
};
Place s_places[PrisonerCart::kSeats] = {{0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}};
CartSeats::Hop s_hop;
static_assert(CartSeats::kPlaces == PrisonerCart::kSeats);
const char* const kSitting[PrisonerCart::kSeats] = {"IdleCartPrisonerAIdle", "IdleCartPrisonerBIdle", "IdleCartPrisonerCIdle", "IdleCartPrisonerDIdle", "IdleCartPrisonerFloorIdle", "IdleCartDriverIdle"};

std::mutex s_lock;
std::set<uint32_t> s_seated, s_bound; // form ids
uint32_t s_ledBy{};                   // server id of the last of the game's people who had this player on the rope
std::chrono::steady_clock::time_point s_ledAt{};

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

void Play(Actor* apActor, const char* acpEvent) noexcept
{
    BSFixedString name(acpEvent);
    if (!apActor->SendAnimationEvent(&name))
        spdlog::debug("Shackles: {:X} doesn't do {}", apActor->formID, acpEvent);
}

bool IsMine(Actor* apActor) noexcept
{
    return apActor->GetExtension() && !apActor->GetExtension()->IsRemote();
}

bool IsHere(const Actor* apActor) noexcept
{
    return apActor && apActor->parentCell && const_cast<Actor*>(apActor)->GetNiNode() && !const_cast<Actor*>(apActor)->IsDead();
}

float Distance(const TESObjectREFR* apA, const TESObjectREFR* apB) noexcept
{
    return std::hypot(apA->position.x - apB->position.x, apA->position.y - apB->position.y, apA->position.z - apB->position.z);
}

// How far beside where somebody looks a place is, 0 to pi
float Beside(const TESObjectREFR* apWho, const TESObjectREFR* apWhat) noexcept
{
    return std::abs(std::remainder(std::atan2(apWhat->position.x - apWho->position.x, apWhat->position.y - apWho->position.y) - apWho->rotation.z, 2.f * kPi));
}

// A push along the ground that walls stop, as after a hard blow. CombatMovesService has the same
void Pull(Actor* apActor, const NiPoint3& acTo, float aSpeed) noexcept
{
    using TPush = void(bhkCharacterController*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TPush, s_push, 78282);
    bhkCharacterController* pController = apActor->currentProcess ? apActor->currentProcess->GetCharController() : nullptr;
    const float cX = acTo.x - apActor->position.x, cY = acTo.y - apActor->position.y, cLong = std::hypot(cX, cY);
    if (!pController || cLong < 1.f)
        return;
    NiPoint3 way{};
    way.x = cX / cLong * aSpeed;
    way.y = cY / cLong * aSpeed;
    s_push.Get()(pController, &way, 0.3f);
}

void SetPlace(Actor* apActor, const PrisonerCart::Pose& acPose) noexcept
{
    apActor->flags |= kNothingPushes;
    NiPoint3 at{};
    at.x = acPose.X;
    at.y = acPose.Y;
    at.z = acPose.Z;
    if (std::hypot(at.x - apActor->position.x, at.y - apActor->position.y, at.z - apActor->position.z) > 0.2f)
        apActor->ForcePosition(at);
    apActor->SetRotation(0.f, 0.f, acPose.Turn);
}

// Whole words at the start of what is said, after "now", "you two" and the like
bool Says(const std::string& acText, std::initializer_list<const char*> aWhat) noexcept
{
    return std::any_of(aWhat.begin(), aWhat.end(), [&](const char* acpWhat) { return acText.find(acpWhat) != std::string::npos; });
}

std::optional<uint8_t> OrderIn(const std::string& acText) noexcept
{
    std::string text = " ";
    for (const unsigned char c : acText)
        text += std::isalpha(c) || c == '\'' ? static_cast<char>(std::tolower(c)) : ' ';
    text += ' ';
    if (std::count(text.begin(), text.end(), ' ') > 11 || Says(text, {" don't ", " dont ", " not ", " never "})) // a story, not an order
        return std::nullopt;
    if (Says(text, {" cart ", " carriage ", " wagon ", " get in ", " hop in ", " climb in ", " get on "}) && Says(text, {" get ", " hop ", " climb ", " into ", " in "}))
        return kGetsIn;
    if (Says(text, {" kneel ", " on your knees ", " get down "}))
        return kKneels;
    if (Says(text, {" sit ", " sit down "}))
        return kSits;
    if (Says(text, {" follow ", " with me "})) // "get up and follow me" is meant to be followed, not stood up to
        return kFollows;
    if (Says(text, {" stay ", " wait ", " stop ", " halt ", " stand still ", " stand up ", " get up ", " on your feet ", " don't move "}))
        return kStays;
    if (Says(text, {" follow ", " come ", " walk ", " move ", " with me ", " let's go "}))
        return kFollows;
    return std::nullopt;
}

// The same words as in npcmercy.py of the helper, which decides for the NPCs
bool GivesUp(const std::string& acText) noexcept
{
    static const std::regex s_gives(R"(\b((i|we) (surrender|submit|yield|give up|give in|give (myself|ourselves) up|lay down (my|our) (arms|weapons?|swords?))|i( am|'m) (beaten|done|finished|yours|at your mercy)|i can't (fight|go on)|mercy|spare (me|us|my life)|(don't|do not) kill (me|us)|let me live|you win|you('ve| have) won|i beg (you|of you)|take me (alive|prisoner|captive)|i('ll| will) (come|go) quietly|(bind|tie) me)\b)", std::regex::icase | std::regex::optimize);
    static const std::regex s_not(R"(\b(never|won't|will not|don't|do not|not going to|refuse to|rather die than)\s+(\w+\s+){0,2}?(surrender|submit|yield|give up|give in|beg)\b|\bno mercy\b|\bmercy (is|was) for\b|\b(you|he|she|they)( will| must| should|'ll)? (surrender|yield|submit)\b)", std::regex::icase | std::regex::optimize);
    std::string text = acText.substr(0, 300);
    for (size_t at = 0; (at = text.find("\xE2\x80\x99", at)) != std::string::npos;) // the curly one
        text.replace(at, 3, "'");
    return std::regex_search(text, s_gives) && !std::regex_search(text, s_not);
}

// What only this game can see of somebody whose hands are to be tied
uint8_t FactsOf(Actor* apActor) noexcept
{
    uint8_t facts = 0;
    if (Ask<bool, Actor>("Actor", "IsChild", true, apActor))
        facts |= RequestShackle::kIsChild;
    if (!NpcTalkService::IsSomebody(apActor))
        facts |= RequestShackle::kIsNobody;
    if (NpcTalkService::IsNeeded(apActor->formID))
        facts |= RequestShackle::kIsNeeded;
    if (Ask<int32_t, Actor>("Actor", "GetSleepState", 0, apActor) || apActor->actorState.IsBleedingOut() || apActor->actorState.IsKnockedDown() || Ask<bool, Actor>("Actor", "IsPlayerTeammate", false, apActor))
        facts |= RequestShackle::kIsWilling;
    return facts;
}
} // namespace

ShackleService::ShackleService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&ShackleService::OnUpdate>(this);
    m_notifyConnection = aDispatcher.sink<NotifyShackles>().connect<&ShackleService::OnNotify>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&ShackleService::OnDisconnected>(this);
    m_activateConnection = aDispatcher.sink<ActivateEvent>().connect<&ShackleService::OnActivate>(this);
    m_boundUnderConnection = aDispatcher.sink<BoundUnderEvent>().connect<&ShackleService::OnBoundUnder>(this);
    m_boundUpConnection = aDispatcher.sink<BoundUpEvent>().connect<&ShackleService::OnBoundUp>(this);
    if (std::ifstream file(std::filesystem::path(TiltedPhoques::GetPath()) / "cartseats.txt"); file)
        CartSeats::Read(file, s_places, s_hop);
}

bool ShackleService::IsSeated(const Actor* apActor) noexcept
{
    std::scoped_lock _(s_lock);
    return apActor && !s_seated.empty() && s_seated.count(apActor->formID);
}

bool ShackleService::IsLeading(const Actor* apActor) const noexcept
{
    return std::any_of(m_walks.begin(), m_walks.end(), [&](const auto& acWalk) { return Utils::GetByServerId<Actor>(acWalk.first) == apActor; });
}

bool ShackleService::IsBound(uint32_t aFormId) noexcept
{
    std::scoped_lock _(s_lock);
    return !s_bound.empty() && s_bound.count(aFormId);
}

uint32_t ShackleService::Me() const noexcept
{
    const auto cView = m_world.view<FormIdComponent>();
    const uint32_t cMine = PlayerCharacter::Get()->formID;
    for (const auto entity : cView)
    {
        if (cView.get<FormIdComponent>(entity).Id == cMine)
            return Utils::GetServerId(entity).value_or(0);
    }
    return 0;
}

void ShackleService::Send(uint8_t aWhat, uint32_t aTarget, uint32_t aCart, uint8_t aHow, uint8_t aFacts) noexcept
{
    RequestShackle request{};
    request.What = aWhat;
    request.TargetId = aTarget;
    request.CartId = aCart;
    request.How = aHow;
    request.Facts = aFacts;
    m_transport.Send(request);
}

// ---- What the player does --------------------------------------------------------------------------------------------------

Actor* ShackleService::InFront(float aReach) const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Actor* pBest = nullptr;
    float best = aReach;
    const auto cView = m_world.view<FormIdComponent>();
    for (const auto entity : cView)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(cView.get<FormIdComponent>(entity).Id));
        if (!pActor || pActor == pPlayer || !IsHere(pActor) || Beside(pPlayer, pActor) > kInView)
            continue;
        if (const float cFar = Distance(pActor, pPlayer); cFar < best)
        {
            best = cFar;
            pBest = pActor;
        }
    }
    return pBest;
}

uint32_t ShackleService::NearestCart(float aReach) const noexcept
{
    uint32_t nearest = 0;
    float best = aReach;
    const auto& cMine = PlayerCharacter::Get()->position;
    for (const auto& [id, cart] : m_carts)
    {
        const auto cPose = PoseOf(cart);
        if (const float cFar = cPose ? std::hypot(cPose->X - cMine.x, cPose->Y - cMine.y) : 1e9f; cFar < best)
        {
            best = cFar;
            nearest = id;
        }
    }
    return nearest;
}

void ShackleService::OnKey(bool aIsHeld) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint32_t cMe = Me();
    if (!cMe || !IsHere(pPlayer))
        return;
    if (m_people.count(cMe))
        return Utils::ShowHudMessage("Your hands are bound. Call for help, or wait until the rope gives.");
    if (m_seats.count(cMe))
        return Send(RequestShackle::kGetOff);
    // Sitting on somebody they pounced on: the same key ties them where they lie
    if (const uint32_t cUnder = BrawlService::Pinned())
    {
        if (!aIsHeld)
            TieUnder(cUnder);
        return;
    }

    Actor* pActor = InFront(kHands);
    const auto cId = [&]() -> uint32_t
    {
        for (const auto entity : m_world.view<FormIdComponent>())
        {
            if (pActor && m_world.get<FormIdComponent>(entity).Id == pActor->formID)
                return Utils::GetServerId(entity).value_or(0);
        }
        return 0;
    }();
    // Somebody's chain: take it up, or let go of the one in the hand
    if (!aIsHeld && !PrisonService::IsChained() && !Ask<bool, Actor>("Actor", "IsSneaking", false, pPlayer))
    {
        const bool cHolds = HoldsChain();
        const bool cIsIroned = cId && std::any_of(m_links.begin(), m_links.end(), [&](const auto& acLink) { return acLink.Who == cId; });
        if (cHolds)
            return Send(RequestShackle::kDrag, HorseToTie(pActor, cId));
        if (cIsIroned)
            return Send(RequestShackle::kDrag, cId);
    }
    // In irons, or creeping up on somebody who is: the server knows which locks there are. Crouch, aim and L
    if (!aIsHeld && (PrisonService::IsChained() || Ask<bool, Actor>("Actor", "IsSneaking", false, pPlayer)))
    {
        Send(RequestShackle::kChains, cId, 0, static_cast<uint8_t>(std::clamp(pPlayer->GetActorValue(ActorValueInfo::kLockpicking), 0.f, 100.f)));
        if (PrisonService::IsChained())
        {
            Play(pPlayer, "IdleLockPick");
            return;
        }
    }
    if (const auto it = m_people.find(cId); cId && it != m_people.end())
    {
        if (aIsHeld)
        {
            Play(pPlayer, "IdleLockPick");
            return Send(RequestShackle::kUntie, cId);
        }
        if (it->second.What.By != cMe)
            return Utils::ShowHudMessage(fmt::format("Somebody else holds the rope. Hold {} to cut them loose.", ModKeys::NameOf(ModKeys::Code(ModKeys::kShackle))).c_str());
        return Send(RequestShackle::kTell, cId, 0, it->second.What.How == kFollows ? kStays : kFollows);
    }
    if (const uint32_t cCart = NearestCart(kCartReach); cCart && !aIsHeld)
    {
        bool hasSomebody = false;
        for (const auto& [id, person] : m_people)
        {
            if (person.What.By != cMe || person.What.How != kFollows)
                continue;
            hasSomebody = true;
            Send(RequestShackle::kGetIn, id, cCart);
        }
        if (!hasSomebody)
            Send(RequestShackle::kRide, 0, cCart, 1);
        return;
    }
    if (!cId)
        return;

    if (Beside(pActor, pPlayer) < 1.75f && !BattleService::HasGivenUp(pActor->formID))
        return Utils::ShowHudMessage("Stand behind them to tie their hands.");
    const uint8_t facts = FactsOf(pActor);
    Send(RequestShackle::kBind, cId, 0, 0, facts);
}

uint32_t ShackleService::ServerIdOf(const Actor* apActor) const noexcept
{
    for (const auto entity : m_world.view<FormIdComponent>())
    {
        if (apActor && m_world.get<FormIdComponent>(entity).Id == apActor->formID)
            return Utils::GetServerId(entity).value_or(0);
    }
    return 0;
}

void ShackleService::TieUnder(uint32_t aFormId) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aFormId));
    const uint32_t cId = ServerIdOf(pActor);
    if (!cId)
        return;
    if (m_people.count(cId))
        return Utils::ShowHudMessage("Their hands are bound already.");
    const uint8_t cFacts = FactsOf(pActor);
    if (cFacts & (RequestShackle::kIsChild | RequestShackle::kIsNobody))
        return Utils::ShowHudMessage("Not them.");
    if (!BrawlService::GaveUp())
        return BrawlService::Refuse(); // they struggle: stab them or punch them down first
    BrawlService::Tie();               // BoundUnderEvent comes when the two are through with it
}

void ShackleService::OnBoundUnder(const BoundUnderEvent& acEvent) noexcept
{
    m_tiedUnder = acEvent.Victim;
    Actor* pActor = Cast<Actor>(TESForm::GetById(acEvent.Victim));
    if (const uint32_t cId = ServerIdOf(pActor))
        Send(RequestShackle::kBind, cId, 0, 0, static_cast<uint8_t>(FactsOf(pActor) | RequestShackle::kIsWilling | RequestShackle::kIsPinned));
}

void ShackleService::ShowTying(Person& aPerson, Actor* apActor, Clock::time_point aNow) noexcept
{
    // First the weapon out of their hand, in every game the same wait for it
    if (apActor->actorState.IsWeaponDrawn())
    {
        if (aPerson.SheatheBy == Clock::time_point{})
        {
            aPerson.SheatheBy = aNow + 1500ms;
            aPerson.HeldUntil = aNow + 4200ms;
        }
        if (IsMine(apActor))
            apActor->SetWeaponDrawnEx(false);
        if (aNow < aPerson.SheatheBy)
            return;
    }
    aPerson.IsToTie = false;
    aPerson.SheatheBy = {};
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    Actor* pBy = Utils::GetByServerId<Actor>(aPerson.What.By);
    if (std::exchange(m_tiedUnder, 0) == apActor->formID)
    {
        aPerson.HeldUntil = {};
        return;
    }
    if (!IsHere(pBy) || !IsMine(pBy))
        return; // whoever binds is in another game: that one shows it, here the pose just waits
    if (BrawlService::BindUp(pBy, apActor, apActor->actorState.IsBleedingOut()))
    {
        aPerson.HeldUntil = aNow + 3s; // BoundUpEvent comes first
        return;
    }
    if (pBy == pPlayer)
        Play(pPlayer, "IdleLockPick"); // it can't be shown from here
    aPerson.HeldUntil = {};
}

void ShackleService::OnBoundUp(const BoundUpEvent& acEvent) noexcept
{
    const auto cNow = Clock::now();
    for (auto& [id, person] : m_people)
    {
        Actor* pActor = person.HeldUntil == Clock::time_point{} ? nullptr : Utils::GetByServerId<Actor>(id);
        if (!IsHere(pActor) || pActor->formID != acEvent.Whom)
            continue;
        person.HeldUntil = {};
        Pose(person, pActor, cNow);
        person.NextPose = cNow + 300ms; // the movement lets go of them a moment later: said once more then
        person.SayAgain = cNow + 1200ms;
    }
}

void ShackleService::WatchKey() noexcept
{
    const auto cNow = Clock::now();
    const bool cIsDown = m_transport.IsOnline() && VoiceService::IsKeyDown(ModKeys::Code(ModKeys::kShackle)) && !UI::Get()->IsGamePaused();
    if (cIsDown && !m_isDown)
    {
        m_downSince = cNow;
        m_wasHeld = false;
    }
    if (cIsDown && !m_wasHeld && cNow - m_downSince > kHeldFor)
    {
        m_wasHeld = true;
        OnKey(true);
    }
    if (!cIsDown && m_isDown && !m_wasHeld)
        OnKey(false);
    m_isDown = cIsDown;

    // The reins: forward goes on along the road, back stops
    const uint32_t cMe = m_seats.empty() ? 0 : Me();
    const auto it = m_seats.find(cMe);
    if (!cMe || it == m_seats.end() || it->second.Place != PrisonerCart::kDriver)
    {
        m_drives = false;
        return;
    }
    const bool cGoes = VoiceService::IsKeyDown('W'), cStops = VoiceService::IsKeyDown('S');
    if ((cGoes && !m_drives) || (cStops && m_drives))
    {
        m_drives = cGoes;
        Send(RequestShackle::kDrive, 0, it->second.Cart, cGoes ? 1 : 0);
    }
}

bool ShackleService::OnWords(const std::string& acText) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !m_transport.IsOnline())
        return false;
    if (GivesUp(acText))
        Send(RequestShackle::kGiveUp); // and whoever is there hears it as well
    if (m_people.empty())
        return false;
    const auto cOrder = OrderIn(acText);
    const uint32_t cMe = Me();
    if (!cOrder || !cMe || m_people.count(cMe))
        return false;
    // Whoever they look at, or all of them
    std::vector<uint32_t> meant;
    for (const auto& [id, person] : m_people)
    {
        const Actor* pActor = Utils::GetByServerId<Actor>(id);
        if (person.What.By != cMe || !IsHere(pActor) || Distance(pActor, pPlayer) > 2500.f)
            continue;
        meant.push_back(id);
    }
    if (meant.empty())
        return false;
    const uint32_t cCart = *cOrder == kGetsIn ? NearestCart(2.f * kCartReach) : 0;
    if (*cOrder == kGetsIn && !cCart)
    {
        Utils::ShowHudMessage("There's no cart close enough.");
        return true;
    }
    for (const uint32_t cId : meant)
        Send(*cOrder == kGetsIn ? RequestShackle::kGetIn : RequestShackle::kTell, cId, cCart, *cOrder);
    return true;
}

std::string ShackleService::TraitsOf(const Actor* apListener) const noexcept
{
    static constexpr const char* s_does[] = {"stays", "follows", "sits", "kneels", "getsin", "rides"};
    constexpr float cMeter = 70.f, cSees = 50.f * cMeter;
    std::string traits;
    float best = cSees;
    for (const auto& [id, cart] : m_carts)
    {
        const auto cPose = cart.What.Speed ? std::nullopt : PoseOf(cart);
        if (cPose)
            best = std::min(best, std::hypot(cPose->X - apListener->position.x, cPose->Y - apListener->position.y));
    }
    if (best < cSees)
        traits += fmt::format("cart:{:.0f},", best / cMeter);
    for (const auto& [id, person] : m_people)
    {
        if (person.FormId == apListener->formID && person.What.How < std::size(s_does))
            traits += fmt::format("bound:{},", s_does[person.What.How]);
        if (person.FormId == 0x14) // who has this player: whoever leads them knows it, and everybody else can see it
        {
            Actor* pBy = person.What.By ? Utils::GetByServerId<Actor>(person.What.By) : nullptr;
            traits += fmt::format("inirons:{},", pBy == apListener ? "yours" : !pBy ? "nobody" : pBy->GetExtension() && pBy->GetExtension()->IsPlayer() ? "player" : "other");
        }
    }
    return traits;
}

// ---- News from the server --------------------------------------------------------------------------------------------------

void ShackleService::OnNotify(const NotifyShackles& acMessage) noexcept
{
    const auto cNow = Clock::now();
    std::map<uint32_t, Person> people;
    for (const auto& bond : acMessage.Bonds)
    {
        const auto it = m_people.find(bond.Who);
        Person person = it != m_people.end() ? it->second : Person{};
        if (it != m_people.end())
            m_people.erase(it);
        person.What = bond;
        // Somebody just tied where they stand, by a player, a guard or a patrol: first the hands, then the pose
        if (it == m_people.end() && bond.By && !bond.Cart && !bond.IsLent && (bond.How == kStays || bond.How == kFollows))
        {
            person.IsToTie = true;
            person.HeldUntil = cNow + 2600ms;
        }
        people.emplace(bond.Who, person);
    }
    for (auto& [id, person] : m_people) // no longer
    {
        // A loading screen, into a jail for one: their body isn't there now. Done as soon as it is, nobody stays bound for it
        if (person.Shown != kFree && !IsHere(Cast<Actor>(TESForm::GetById(person.FormId))))
            m_toFree.push_back(person);
        else
            Free(person);
    }
    m_people = std::move(people);
    std::erase_if(m_toFree, [&](const Person& acOne) { return m_people.count(acOne.What.Who) != 0; });
    m_links = acMessage.Links;
    m_places = acMessage.Places;
    m_irons = acMessage.Irons;
    m_piece = acMessage.Piece;

    std::map<uint32_t, Cart> carts;
    for (const auto& what : acMessage.Carts)
    {
        const auto it = m_carts.find(what.Id);
        Cart cart = it != m_carts.end() ? it->second : Cart{};
        if (it != m_carts.end())
            m_carts.erase(it);
        if (cart.What.From != what.From || cart.What.To != what.To || cart.What.IsAround != what.IsAround)
            cart.HasWay = false;
        cart.What = what;
        cart.SaidAt = cNow;
        carts.emplace(what.Id, cart);
    }
    for (auto& [id, cart] : m_carts)
        TakeAway(cart);
    m_carts = std::move(carts);
    for (const auto& [id, at] : m_walks) // those have arrived, or nobody is on their rope any more
    {
        Actor* pActor = Utils::GetByServerId<Actor>(id);
        if (IsHere(pActor) && IsMine(pActor) && std::none_of(acMessage.Walks.begin(), acMessage.Walks.end(), [&, cId = id](const auto& acWalk) { return acWalk.Who == cId; }))
            NpcTalkService::WalkAlone(pActor);
    }
    m_marks.clear();
    for (const auto& walk : acMessage.Walks)
    {
        if (walk.Victim)
            m_marks[walk.Who] = walk.Victim;
    }
    m_walks.clear();
    for (const auto& walk : acMessage.Walks)
        m_walks[walk.Who] = {walk.At.x, walk.At.y, walk.At.z};

    std::map<uint32_t, Seat> seats;
    const auto cSits = [&](uint32_t aWho, uint32_t aCart, uint8_t aPlace)
    {
        if (!aWho || !m_carts.count(aCart) || aPlace >= PrisonerCart::kSeats)
            return;
        const auto it = m_seats.find(aWho);
        seats[aWho] = it != m_seats.end() && it->second.Cart == aCart && it->second.Place == aPlace ? it->second : Seat{aCart, aPlace};
    };
    for (const auto& [id, person] : m_people)
    {
        // Who has this player on the rope: the jail wants to know who brought them in
        if (person.What.By && person.FormId == 0x14)
        {
            Actor* pBy = Utils::GetByServerId<Actor>(person.What.By);
            if (pBy && !(pBy->GetExtension() && pBy->GetExtension()->IsPlayer()))
                s_ledBy = person.What.By, s_ledAt = Clock::now();
        }
        if (person.What.How == kRides && !person.What.IsLent)
            cSits(id, person.What.Cart, person.What.Seat);
    }
    for (const auto& [id, cart] : m_carts)
    {
        cSits(cart.What.DriverId, id, PrisonerCart::kDriver);
        for (size_t i = 0; i < cart.What.Guests.size(); ++i)
            cSits(cart.What.Guests[i], id, static_cast<uint8_t>(i));
    }
    for (const auto& [id, seat] : m_seats)
    {
        if (!seats.count(id))
            GetsOff(seat);
    }
    m_seats = std::move(seats);
}

void ShackleService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    for (const auto& [id, seat] : m_seats)
        GetsOff(seat);
    m_seats.clear();
    for (auto& [id, person] : m_people)
        Free(person);
    m_people.clear();
    m_toFree.clear();
    s_ledBy = 0;
    for (auto& [id, cart] : m_carts)
        TakeAway(cart);
    m_carts.clear();
    m_walks.clear();
    TakeUpAll();
    m_links.clear();
    m_places.clear();
    m_ironed.clear();
    m_dragged.clear();
    PrisonService::SetChain(false, 0.f, 0.f, 0.f, 0.f);
    std::scoped_lock _(s_lock);
    s_seated.clear();
    s_bound.clear();
}

// ---- Bound people ----------------------------------------------------------------------------------------------------------

uint32_t ShackleService::LedInBy() noexcept
{
    return s_ledBy && Clock::now() - s_ledAt < 120s ? s_ledBy : 0;
}

void ShackleService::CutMeLoose() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!IsHere(pPlayer))
        return;
    // Whatever was last shown on them, also what a loading screen swallowed
    Play(pPlayer, "OffsetStop");
    Call<Actor, bool>("Actor", "SetRestrained", pPlayer, false);
    if (TESForm* pCuffs = kCuffs ? TESForm::GetById(kCuffs) : nullptr)
        Call<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>("ObjectReference", "RemoveItem", pPlayer, pCuffs, 5, true, nullptr);
    std::erase_if(m_toFree, [&](const Person& acOne) { return acOne.FormId == pPlayer->formID; });
    for (auto& [id, person] : m_people)
    {
        if (person.FormId == pPlayer->formID)
            person.Shown = kFree;
    }
    std::scoped_lock _(s_lock);
    s_bound.erase(pPlayer->formID);
}

void ShackleService::Free(Person& aPerson) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aPerson.FormId));
    if (!IsHere(pActor) || aPerson.Shown == kFree)
        return;
    StopSteering(aPerson, pActor);
    Play(pActor, aPerson.Shown == kKneels || aPerson.Shown == kSits ? "IdleForceDefaultState" : "OffsetStop");
    if (IsMine(pActor))
    {
        Call<Actor, bool>("Actor", "SetRestrained", pActor, false);
        if (TESForm* pCuffs = kCuffs ? TESForm::GetById(kCuffs) : nullptr)
            Call<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>("ObjectReference", "RemoveItem", pActor, pCuffs, 1, true, nullptr);
        if (pActor != PlayerCharacter::Get())
            Call<Actor>("Actor", "EvaluatePackage", pActor);
    }
    aPerson.Shown = kFree;
}

void ShackleService::Pose(Person& aPerson, Actor* apActor, Clock::time_point aNow) noexcept
{
    const uint8_t cHow = aPerson.What.How == kGetsIn ? static_cast<uint8_t>(kFollows) : aPerson.What.How;
    const bool cIsNew = aPerson.Shown == kFree || aPerson.FormId != apActor->formID;
    aPerson.FormId = apActor->formID;
    const auto cStands = [](uint8_t aHow) { return aHow == kStays || aHow == kFollows; };
    if (cIsNew)
    {
        if (apActor->actorState.IsWeaponDrawn())
            apActor->SetWeaponDrawnEx(false);
        if (IsMine(apActor))
        {
            apActor->StopCombat();
            if (apActor != PlayerCharacter::Get())
                NpcTalkService::WalkAlone(apActor); // whomever they were following
            if (TESForm* pCuffs = kCuffs ? TESForm::GetById(kCuffs) : nullptr)
                Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", apActor, pCuffs, false, true);
        }
    }
    if (!cIsNew && aPerson.Shown == cHow && aNow < aPerson.NextPose)
        return;
    const bool cIsAgain = !cIsNew && aPerson.Shown == cHow;
    if (!cIsNew && !cIsAgain && !(cStands(aPerson.Shown) && cStands(cHow)))
        Play(apActor, "IdleForceDefaultState");
    // Somebody just tied may still be getting up, which swallows the pose: said again soon
    aPerson.NextPose = aNow + (cIsNew ? Clock::duration(2500ms) : Clock::duration(kPoseAgain));
    if (cStands(cHow))
        Play(apActor, apActor == PlayerCharacter::Get() ? "OffsetBoundStandingPlayerInstant" : "OffsetBoundStandingStart");
    else if (cHow == kKneels && !cIsAgain)
        Play(apActor, "IdleBoundKneesStart");
    else if (cHow == kSits && !cIsAgain)
        Play(apActor, "IdleSitCrossLeggedEnter");
    // Whoever stays doesn't wander off. Players may walk, that's what doors are for. Said again with every pose, because the game
    // forgets it when it loads somebody anew
    if (IsMine(apActor) && apActor != PlayerCharacter::Get())
        Call<Actor, bool>("Actor", "SetRestrained", apActor, cHow != kFollows);
    aPerson.Shown = cHow;
}

void ShackleService::StopSteering(Person& aPerson, Actor* apActor) noexcept
{
    if (!std::exchange(aPerson.IsSteered, false) || !IsMine(apActor))
        return;
    NpcTalkService::WalkAlone(apActor);
}

void ShackleService::Steer(Person& aPerson, Actor* apActor, int aPlace, Clock::time_point aNow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (aPerson.What.How == kGetsIn)
    {
        // To the back of the cart, and up. Whoever can't get there is put on the seat by the server after a while
        const auto it = m_carts.find(aPerson.What.Cart);
        const auto cPose = it != m_carts.end() ? PoseOf(it->second) : std::nullopt;
        auto* pCart = cPose ? Cast<TESObjectREFR>(TESForm::GetById(it->second.RefId)) : nullptr;
        if (!pCart)
            return;
        const auto cStep = PrisonerCart::Beside(*cPose, 0.f, -200.f, 0.f, 0.f);
        const float cFar = std::hypot(cStep.X - apActor->position.x, cStep.Y - apActor->position.y);
        if (cFar < 110.f)
            return Send(RequestShackle::kIsIn, aPerson.What.Who);
        aPerson.IsSteered = true;
        NpcTalkService::SendWalking(apActor, pPlayer, cStep.X, cStep.Y, cStep.Z);
        return;
    }
    Actor* pHolder = aPerson.What.How == kFollows ? Utils::GetByServerId<Actor>(aPerson.What.By) : nullptr;
    if (!pHolder || !pHolder->parentCell || !pHolder->GetNiNode())
        return StopSteering(aPerson, apActor);
    const float cSide = 0.f, cBack = -kBehind - kApart * static_cast<float>(aPlace);
    const bool cIsOutside = apActor->parentCell->worldspace && pHolder->parentCell->worldspace;
    if ((cIsOutside || apActor->parentCell == pHolder->parentCell) && Distance(apActor, pHolder) < kLost)
    {
        aPerson.LostSince = {};
        aPerson.IsSteered = true;
        return NpcTalkService::WalkBehind(apActor, pHolder, cSide, cBack);
    }
    // Through a door only the game of whoever has the rope can take them
    if (pHolder != pPlayer || apActor->IsTemporary())
        return;
    if (aPerson.LostSince == Clock::time_point{})
        aPerson.LostSince = aNow;
    if (aNow - aPerson.LostSince < 2500ms)
        return;
    aPerson.LostSince = {};
    const float cSin = std::sin(pPlayer->rotation.z), cCos = std::cos(pPlayer->rotation.z);
    NiPoint3 to = pPlayer->position;
    to.x += cSide * cCos + cBack * cSin;
    to.y += cBack * cCos - cSide * cSin;
    apActor->MoveTo(pPlayer->parentCell, to);
    aPerson.Shown = kFree; // the pose is gone after that
}

// This player's own hands. They can walk, look around and open doors, but not fight, and not get away from the rope
void ShackleService::HoldMe(const Person& aMe) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (pPlayer->actorState.IsWeaponDrawn())
        pPlayer->SetWeaponDrawnEx(false);
    if (aMe.What.How == kGetsIn)
    {
        // Pushed to the back of the cart, and up
        const auto it = m_carts.find(aMe.What.Cart);
        const auto cPose = it != m_carts.end() ? PoseOf(it->second) : std::nullopt;
        if (!cPose)
            return;
        const auto cStep = PrisonerCart::Beside(*cPose, 0.f, -200.f, 0.f, 0.f);
        NiPoint3 step{};
        step.x = cStep.X;
        step.y = cStep.Y;
        step.z = cStep.Z;
        const float cFar = std::hypot(step.x - pPlayer->position.x, step.y - pPlayer->position.y);
        return cFar < 110.f ? Send(RequestShackle::kIsIn, aMe.What.Who) : Pull(pPlayer, step, 250.f);
    }
    const Actor* pHolder = aMe.What.How == kFollows ? Utils::GetByServerId<Actor>(aMe.What.By) : nullptr;
    if (!pHolder || !pHolder->parentCell || (!pHolder->parentCell->worldspace && pHolder->parentCell != pPlayer->parentCell) || (pHolder->parentCell->worldspace && !pPlayer->parentCell->worldspace))
        return;
    const float cFar = Distance(pHolder, pPlayer);
    if (cFar > kRopeEnds)
    {
        NiPoint3 to = pHolder->position;
        to.y -= kBehind;
        pPlayer->MoveTo(pHolder->parentCell, to);
    }
    else
    {
        const auto cNow = Clock::now();
        const auto cFlat = [](const Spot& acOne, const Spot& acOther) { return std::hypot(acOne.X - acOther.X, acOne.Y - acOther.Y); };
        const Spot cMe{pPlayer->position.x, pPlayer->position.y, pPlayer->position.z}, cThem{pHolder->position.x, pHolder->position.y, pHolder->position.z};
        if (m_stepsOf != aMe.What.By || m_steps.empty() || cFlat(m_steps.back(), cThem) > 1000.f) // somebody new, or they jumped
        {
            m_stepsOf = aMe.What.By;
            m_steps = {cThem};
        }
        else if (cFlat(m_steps.back(), cThem) > 70.f)
            m_steps.push_back(cThem);
        if (m_steps.size() > 80)
            m_steps.erase(m_steps.begin());
        if (cFar <= kSlack) // close enough: they walk by themselves
        {
            m_steps.erase(m_steps.begin(), m_steps.end() - 1);
            m_stood = cMe;
            m_stoodSince = cNow;
            return;
        }
        while (m_steps.size() > 1 && (cFlat(cMe, m_steps.front()) < 80.f || cFlat(cMe, m_steps[1]) < cFlat(m_steps[0], m_steps[1])))
            m_steps.erase(m_steps.begin());
        if (cFlat(cMe, m_stood) > 40.f || cNow - m_stoodSince > 10s)
        {
            m_stood = cMe;
            m_stoodSince = cNow;
        }
        NiPoint3 next{};
        next.x = m_steps.front().X;
        next.y = m_steps.front().Y;
        next.z = m_steps.front().Z;
        if (cNow - m_stoodSince > 2500ms) // something holds them after all: onto that step
        {
            TESWorldSpace* pSky = pPlayer->GetWorldSpace();
            const auto cCoords = GridCellCoords::CalculateGridCellCoords(next.x, next.y);
            TESObjectCELL* pCell = pSky ? pSky->GetCellForMove(cCoords.X, cCoords.Y) : pPlayer->parentCell;
            if (pCell)
                pPlayer->MoveTo(pCell, next);
            m_stoodSince = cNow;
            return;
        }
        Pull(pPlayer, next, cFar > kRope ? 350.f : 150.f);
    }
}

// ---- Carts -----------------------------------------------------------------------------------------------------------------

std::optional<PrisonerCart::Pose> ShackleService::PoseOf(const Cart& acCart) const noexcept
{
    return acCart.HasWay ? std::optional(acCart.Shown) : std::nullopt;
}

void ShackleService::TakeAway(Cart& aCart) noexcept
{
    auto* pRef = aCart.RefId ? Cast<TESObjectREFR>(TESForm::GetById(std::exchange(aCart.RefId, 0))) : nullptr;
    aCart.IsReady = false;
    // The numbers of references made for a moment are given out again: only what is still a cart
    if (!pRef || pRef->IsDeleted() || !pRef->IsTemporary() || !pRef->baseForm || pRef->baseForm->formID != kCartBase)
        return;
    pRef->Disable();
    pRef->Delete();
}

void ShackleService::MoveCart(Cart& aCart, double aSeconds, Clock::time_point aNow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const BattleRoad* pRoad = BattleRoad::Of(aCart.What.From, aCart.What.To, aCart.What.IsAround);
    if (!pRoad)
        return;
    const float cSpeed = static_cast<float>(aCart.What.Speed) / 10.f;
    const double cReal = PrisonerCart::WayAfter(aCart.What.Way / 10., cSpeed, std::min(std::chrono::duration<double>(aNow - aCart.SaidAt).count(), 5.), pRoad->GetLength());
    const double cWas = aCart.Way;
    const bool cKnows = std::exchange(aCart.HasWay, true);
    aCart.Way = cKnows ? PrisonerCart::Follow(cWas, cReal, cSpeed, aSeconds) : cReal;

    const auto cPose = PrisonerCart::On(*pRoad, aCart.Way), cHorse = PrisonerCart::HorseOn(*pRoad, aCart.Way);
    // Seen for the first time or put somewhere else: it stands as the road goes there
    const float cTime = cKnows && std::abs(aCart.Way - cWas) < 200. ? static_cast<float>(std::min(aSeconds, 0.5)) : 100.f;
    aCart.Shown = PrisonerCart::Ease(aCart.Shown, cPose, PrisonerCart::kTurns * cTime);
    aCart.HorseShown = PrisonerCart::Ease(aCart.HorseShown, cHorse, PrisonerCart::kHorseTurns * cTime);
    TESWorldSpace* pWorld = pPlayer->GetWorldSpace();
    const bool cIsSeen = pWorld && pWorld->formID == m_world.GetModSystem().GetGameId(aCart.What.World) && std::hypot(cPose.X - pPlayer->position.x, cPose.Y - pPlayer->position.y) < kSeesCart;
    if (!cIsSeen)
        return TakeAway(aCart);

    auto* pRef = aCart.RefId ? Cast<TESObjectREFR>(TESForm::GetById(aCart.RefId)) : nullptr;
    if (!pRef || pRef->IsDeleted())
    {
        if (aNow < aCart.NextTry)
            return;
        aCart.NextTry = aNow + 2s;
        aCart.IsReady = false;
        aCart.RefId = 0;
        TESForm* pBase = TESForm::GetById(kCartBase);
        const auto cCoords = GridCellCoords::CalculateGridCellCoords(cPose.X, cPose.Y);
        TESObjectCELL* pCell = pWorld->GetCellForMove(cCoords.X, cCoords.Y);
        pRef = pBase && pCell ? Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, pPlayer, pBase, 1, false, false) : nullptr;
        if (!pRef)
            return;
        NiPoint3 at{};
        const auto cAxle = PrisonerCart::Beside(aCart.Shown, 0.f, kFrontAxle, 0.f, 0.f);
        at.x = cAxle.X;
        at.y = cAxle.Y;
        at.z = cAxle.Z;
        pRef->MoveTo(pCell, at);
        aCart.RefId = pRef->formID;
        return;
    }
    if (!pRef->GetNiNode()) // still being loaded
        return;
    if (!std::exchange(aCart.IsReady, true))
    {
        Call<TESObjectREFR, int32_t, bool>("ObjectReference", "SetMotionType", pRef, kKeyframed, true);
        Call<TESObjectREFR, bool>("ObjectReference", "BlockActivation", pRef, true);
    }
    if (aNow >= aCart.NextMove)
    {
        aCart.NextMove = aNow + kMoveEvery;
        const auto cAim = PrisonerCart::Beside(PrisonerCart::Ease(aCart.Shown, PrisonerCart::On(*pRoad, aCart.Way + cSpeed * kAhead), PrisonerCart::kTurns * kAhead), 0.f, kFrontAxle, 0.f, 0.f);
        const float cFar = std::hypot(cAim.X - pRef->position.x, cAim.Y - pRef->position.y, cAim.Z - pRef->position.z);
        if (cFar > 0.5f)
            Call<TESObjectREFR, float, float, float, float, float, float, float, float>("ObjectReference", "TranslateTo", pRef, cAim.X, cAim.Y, cAim.Z, glm::degrees(cAim.Pitch), 0.f, glm::degrees(cAim.Turn), std::max(1.f, cFar / kAhead), 0.f);
        else if (std::abs(std::remainder(cAim.Turn - pRef->rotation.z, 6.2831853f)) > 0.02f)
            Call<TESObjectREFR, float, float, float>("ObjectReference", "SetAngle", pRef, glm::degrees(cAim.Pitch), 0.f, glm::degrees(cAim.Turn));
    }

    // The horse belongs to the picture as well, only its legs are its own
    Actor* pHorse = aCart.What.HorseId ? Utils::GetByServerId<Actor>(aCart.What.HorseId) : nullptr;
    if (!IsHere(pHorse))
        return;
    SetPlace(pHorse, aCart.HorseShown);
    const bool cMoves = cSpeed > 0.f;
    if (cMoves != std::exchange(aCart.WasMoving, cMoves))
        Play(pHorse, cMoves ? "moveStart" : "moveStop");
    BSFixedString speed("Speed");
    Call<TESObjectREFR, BSFixedString*, float>("ObjectReference", "SetAnimationVariableFloat", pHorse, &speed, cSpeed);
}

// With every picture, after the carts: from where the cart is really drawn, so nobody slides around in it
void ShackleService::KeepSeats(Clock::time_point aNow) noexcept
{
    constexpr size_t kWorldRotation = 0x7C, kWorldPlace = 0xA0; // of a node, three rows of three and three numbers
    std::set<uint32_t> seated;
    for (const auto& [id, cart] : m_carts)
    {
        const Actor* pHorse = cart.What.HorseId ? Utils::GetByServerId<Actor>(cart.What.HorseId) : nullptr;
        if (pHorse && cart.IsReady)
            seated.insert(pHorse->formID);
    }
    for (auto& [id, seat] : m_seats)
    {
        const auto it = m_carts.find(seat.Cart);
        auto* pRef = it != m_carts.end() && it->second.IsReady ? Cast<TESObjectREFR>(TESForm::GetById(it->second.RefId)) : nullptr;
        Actor* pActor = Utils::GetByServerId<Actor>(id);
        const auto* pNode = pRef ? reinterpret_cast<const uint8_t*>(pRef->GetNiNode()) : nullptr;
        if (!pNode || !IsHere(pActor))
            continue;
        const bool cIsNew = seat.FormId != pActor->formID;
        seat.FormId = pActor->formID;
        const auto* pTurned = reinterpret_cast<const float*>(pNode + kWorldRotation);
        const auto* pAt = reinterpret_cast<const float*>(pNode + kWorldPlace);
        const Place& cPlace = s_places[seat.Place];
        const auto cAlong = [&](int aRow) { return pTurned[aRow * 3] * cPlace.Right + pTurned[aRow * 3 + 1] * cPlace.Ahead + pTurned[aRow * 3 + 2] * cPlace.Up; };
        PrisonerCart::Pose pose{pAt[0] + cAlong(0), pAt[1] + cAlong(1), pAt[2] + cAlong(2), 0.f, std::atan2(pTurned[1], pTurned[4]) + cPlace.Turn};
        seated.insert(pActor->formID);
        if (cIsNew)
        {
            Call<Actor, bool>("Actor", "SetDontMove", pActor, true);
            // From one's own eyes the ride shows nothing but the planks: seen from behind while they sit
            if (auto* pCamera = PlayerCamera::Get(); pActor == PlayerCharacter::Get() && pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kFirstPerson)
            {
                pCamera->ForceThirdPerson();
                m_isViewTurned = true;
            }
            const float cFar = std::hypot(pose.X - pActor->position.x, pose.Y - pActor->position.y);
            seat.HopAt = {};
            if (CartSeats::Hops(s_hop, cFar, pose.Z - pActor->position.z))
            {
                seat.HopAt = aNow;
                seat.FromX = pActor->position.x;
                seat.FromY = pActor->position.y;
                seat.FromZ = pActor->position.z;
                seat.FromTurn = pActor->rotation.z;
                Play(pActor, s_hop.Start.c_str());
            }
        }
        if (seat.HopAt != Clock::time_point{})
        {
            // Up onto it, to where it is by now: it may be rolling already
            const float cShare = std::chrono::duration<float>(aNow - seat.HopAt).count() / std::max(s_hop.Seconds, 0.1f);
            if (cShare < 1.f)
            {
                const float cDone = CartSeats::Along(cShare);
                PrisonerCart::Pose on{seat.FromX + (pose.X - seat.FromX) * cDone, seat.FromY + (pose.Y - seat.FromY) * cDone,
                                      seat.FromZ + (pose.Z - seat.FromZ) * cDone + CartSeats::Lift(cShare, s_hop.Height), 0.f,
                                      seat.FromTurn + std::remainder(pose.Turn - seat.FromTurn, 2.f * kPi) * cDone};
                SetPlace(pActor, on);
                continue;
            }
            seat.HopAt = {};
            seat.NextPose = aNow + 300ms; // first back on their feet, then down
            SetPlace(pActor, pose);
            Play(pActor, s_hop.End.c_str());
            continue;
        }
        SetPlace(pActor, pose);
        if (cIsNew || aNow >= seat.NextPose)
        {
            seat.NextPose = aNow + kPoseAgain;
            Play(pActor, pActor == PlayerCharacter::Get() && seat.Place != PrisonerCart::kDriver && !m_people.count(id) ? "IdleCartPlayerIdle" : kSitting[seat.Place]);
        }
    }
    std::scoped_lock _(s_lock);
    s_seated = std::move(seated);
}

void ShackleService::GetsOff(const Seat& acSeat) noexcept
{
    if (acSeat.FormId == 0x14 && std::exchange(m_isViewTurned, false))
        PlayerCamera::Get()->ForceFirstPerson();
    Actor* pActor = Cast<Actor>(TESForm::GetById(acSeat.FormId));
    if (!pActor || !IsHere(pActor))
        return;
    pActor->flags &= ~kNothingPushes;
    Call<Actor, bool>("Actor", "SetDontMove", pActor, false);
    Play(pActor, "IdleForceDefaultState");
    for (auto& [id, person] : m_people)
    {
        if (person.FormId == acSeat.FormId)
            person.Shown = kFree; // the hands have to be bound again after that
    }
    const auto it = m_carts.find(acSeat.Cart);
    const auto cPose = it != m_carts.end() ? PoseOf(it->second) : std::nullopt;
    if (!cPose || !IsMine(pActor))
        return;
    const auto cBeside = PrisonerCart::Beside(*cPose, acSeat.Place % 2 ? 130.f : -130.f, acSeat.Place / 2 * 70.f - 70.f, 15.f, 0.f);
    NiPoint3 at{};
    at.x = cBeside.X;
    at.y = cBeside.Y;
    at.z = cBeside.Z;
    pActor->ForcePosition(at);
}

// ---- All the time ----------------------------------------------------------------------------------------------------------

// ---- Irons and chains ------------------------------------------------------------------------------------------------------
// Whoever is in irons wears them: their own game puts them on and the game shows them to the others. The chain from one to the
// next every game lays by itself: pieces of it, from ankle to ankle and along the ground between
constexpr float kPieceLength = 32.f; // of the model, along +Y. Tools: captives/chains/model/make_chains.py
constexpr float kOnGround = 1.7f, kAnkle = 11.f;
constexpr float kSeesChain = 4000.f, kLongest = 900.f, kHand = 65.f;
constexpr float kWaist = 72.f;            // where the lead chain is fixed to whoever is led
constexpr uint32_t kLead = 0x80000000u;   // of a key in m_chains: a lead chain, not the irons of that one
// Somebody dragged along: the chain goes taut, they're pulled at a walk, and whoever can't keep up falls and is hauled over the ground
constexpr float kLetOut = 250.f, kTooFar = 1600.f; // a chain nobody has let out or taken in
constexpr float kWalkPull = 110.f, kHaul = 60.f; // the push of a walk, and of the chain on somebody lying
constexpr auto kDragEvery = 300ms;

void ShackleService::KeepIrons(Clock::time_point aNow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (aNow < m_nextIrons || !m_irons)
        return;
    m_nextIrons = aNow + 1s;
    TESForm* pIrons = TESForm::GetById(m_world.GetModSystem().GetGameId(m_irons));
    if (!pIrons)
        return;
    std::set<uint32_t> chained;
    for (const auto& link : m_links)
        chained.insert(link.Who);
    for (const uint32_t cId : chained)
    {
        Actor* pActor = Utils::GetByServerId<Actor>(cId);
        if (!IsHere(pActor) || !IsMine(pActor))
            continue;
        m_ironed.insert(cId);
        if (!Ask<bool, Actor>("Actor", "IsEquipped", false, pActor, pIrons))
            Call<Actor, TESForm*, bool, bool>("Actor", "EquipItem", pActor, pIrons, true, true);
    }
    for (auto it = m_ironed.begin(); it != m_ironed.end();)
    {
        Actor* pActor = chained.count(*it) ? nullptr : Utils::GetByServerId<Actor>(*it);
        if (!IsHere(pActor) || !IsMine(pActor))
        {
            ++it;
            continue;
        }
        Call<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>("ObjectReference", "RemoveItem", pActor, pIrons, 10, true, nullptr);
        it = m_ironed.erase(it);
    }
    // This player may still carry them from before a game in between
    const uint32_t cMe = Me();
    if (cMe && !chained.count(cMe) && Ask<int32_t, TESObjectREFR, TESForm*>("ObjectReference", "GetItemCount", 0, pPlayer, pIrons) > 0)
        Call<TESObjectREFR, TESForm*, int32_t, bool, TESObjectREFR*>("ObjectReference", "RemoveItem", pPlayer, pIrons, 10, true, nullptr);
}

void ShackleService::TakeUp(uint32_t aRefId) noexcept
{
    auto* pRef = aRefId ? Cast<TESObjectREFR>(TESForm::GetById(aRefId)) : nullptr;
    // The numbers of references made for a moment are given out again: only what is still a piece of chain
    if (!pRef || pRef->IsDeleted() || !pRef->IsTemporary() || !pRef->baseForm || pRef->baseForm->formID != m_world.GetModSystem().GetGameId(m_piece))
        return;
    pRef->Disable();
    pRef->Delete();
}

void ShackleService::TakeUpAll() noexcept
{
    for (const auto& [who, chain] : m_chains)
    {
        for (const uint32_t cRef : chain.Pieces)
            TakeUp(cRef);
    }
    m_chains.clear();
}

void ShackleService::KeepChains(Clock::time_point aNow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESWorldSpace* pWorld = pPlayer->GetWorldSpace();
    std::set<uint32_t> drawn;
    for (const auto& link : m_links)
    {
        const bool cHasPost = link.Post.x != 0.f || link.Post.y != 0.f;
        if (!pWorld || (!link.Partner && !cHasPost) || pWorld->formID != m_world.GetModSystem().GetGameId(link.World))
            continue;
        // Two who are chained to each other: one chain
        if (link.Partner && link.Partner < link.Who && std::any_of(m_links.begin(), m_links.end(), [&](const auto& acOther) { return acOther.Who == link.Partner && acOther.Partner == link.Who; }))
            continue;
        const Actor* pOne = Utils::GetByServerId<Actor>(link.Who);
        const Actor* pOther = link.Partner ? Utils::GetByServerId<Actor>(link.Partner) : nullptr;
        if (!IsHere(pOne) || (link.Partner && !IsHere(pOther)))
            continue;
        const NiPoint3 cFrom = pOne->position;
        NiPoint3 to{};
        if (pOther)
            to = pOther->position;
        else
        {
            to.x = link.Post.x;
            to.y = link.Post.y;
            to.z = link.Post.z;
        }
        const float cFlat = std::hypot(to.x - cFrom.x, to.y - cFrom.y);
        if (cFlat < 4.f || cFlat > kLongest || Distance(pOne, pPlayer) > kSeesChain)
            continue;
        drawn.insert(link.Who);
        // To a hand when that's who holds the chain, else to the other's ankle, else down to the stake
        const bool cToHand = link.Holder && link.Holder == link.Partner && std::none_of(m_links.begin(), m_links.end(), [&](const auto& acOther) { return acOther.Who == link.Partner; });
        LayChain(m_chains[link.Who], cFrom, to, cToHand ? kHand : pOther ? kAnkle : 0.f, aNow);
    }
    // Whoever leads somebody has their chain in the hand, and the next one's goes to the one in front. Out of thin air once the
    // hands are bound and they're told to follow, gone when they stop
    const TESObjectCELL* pHere = pPlayer->parentCell;
    std::map<uint32_t, const Actor*> ahead; // by holder
    for (const auto& [id, person] : m_people)
    {
        if (person.What.How != kFollows || !person.What.By || person.What.Cart || person.What.IsLent || aNow < person.HeldUntil || id >= kLead)
            continue;
        const Actor* pOne = Utils::GetByServerId<Actor>(id);
        if (!IsHere(pOne))
            continue;
        const auto cAhead = ahead.find(person.What.By);
        const bool cIsFirst = cAhead == ahead.end();
        const Actor* pTo = cIsFirst ? Utils::GetByServerId<Actor>(person.What.By) : cAhead->second;
        ahead[person.What.By] = pOne;
        if (!IsHere(pTo) || (pWorld ? !pOne->parentCell->worldspace || !pTo->parentCell->worldspace : pOne->parentCell != pHere || pTo->parentCell != pHere))
            continue;
        const float cFlat = std::hypot(pTo->position.x - pOne->position.x, pTo->position.y - pOne->position.y);
        if (cFlat < 24.f || cFlat > kLongest || Distance(pOne, pPlayer) > kSeesChain)
            continue;
        drawn.insert(id | kLead);
        const bool cIsInIrons = std::any_of(m_links.begin(), m_links.end(), [cId = id](const auto& acLink) { return acLink.Who == cId; });
        Chain& lead = m_chains[id | kLead];
        lead.IsRope = !cIsInIrons && RopeId() != 0;
        LayChain(lead, pOne->position, pTo->position, cIsFirst ? kHand : kWaist, aNow, kWaist);
    }
    for (auto it = m_chains.begin(); it != m_chains.end();)
    {
        if (drawn.count(it->first))
        {
            ++it;
            continue;
        }
        for (const uint32_t cRef : it->second.Pieces)
            TakeUp(cRef);
        it = m_chains.erase(it);
    }
}

// TogetherChains.esp 0x803: a piece as the chain's (32 long along +Y), made of rope. Not in the mod yet: then the chain stands in
uint32_t ShackleService::RopeId() const noexcept
{
    if (!m_piece)
        return 0;
    const uint32_t cPiece = m_world.GetModSystem().GetGameId(m_piece);
    const uint32_t cRope = cPiece ? cPiece - (cPiece & 0xFFF) + 0x803 : 0;
    return cRope && TESForm::GetById(cRope) ? cRope : 0;
}

void ShackleService::LayChain(Chain& aChain, const NiPoint3& acFrom, const NiPoint3& acTo, float aEndHeight, Clock::time_point aNow, float aStartHeight) noexcept
{
    if (aNow < aChain.NextMove)
        return;
    aChain.NextMove = aNow + kMoveEvery;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint32_t cPieceId = aChain.IsRope ? RopeId() : m_world.GetModSystem().GetGameId(m_piece);
    TESForm* pBase = cPieceId ? TESForm::GetById(cPieceId) : nullptr;
    if (!pBase)
        return;
    const float cX = acTo.x - acFrom.x, cY = acTo.y - acFrom.y, cFlat = std::hypot(cX, cY);
    // From the inner side of one ankle to that of the other, or down into the ground at the stake
    const float cStart = std::min(9.f, cFlat / 3.f), cEnd = aEndHeight > 0.f ? cStart : 0.f;
    const float cLong = cFlat - cStart - cEnd, cDrop = std::max(1.f, std::min(40.f, cLong / 2.f));
    const auto cAt = [&](float aFar)
    {
        const float cGone = std::clamp(aFar, 0.f, cLong), cPart = (cStart + cGone) / cFlat;
        const float cOne = 1.f - std::min(cGone / cDrop, 1.f), cTwo = aEndHeight > 0.f ? 1.f - std::min((cLong - cGone) / cDrop, 1.f) : 0.f;
        NiPoint3 at{};
        at.x = acFrom.x + cX * cPart;
        at.y = acFrom.y + cY * cPart;
        at.z = acFrom.z + (acTo.z - acFrom.z) * cPart + kOnGround + std::max((kAnkle - kOnGround) * cOne, (aEndHeight - kOnGround) * cTwo);
        if (aStartHeight > 0.f) // held up at both ends, sags in between
        {
            const float cOver = cGone / std::max(cLong, 1.f);
            at.z = acFrom.z + (acTo.z - acFrom.z) * cPart + aStartHeight + (aEndHeight - aStartHeight) * cOver - std::min(34.f, cLong * 0.18f) * 4.f * cOver * (1.f - cOver);
        }
        return at;
    };
    const size_t cMany = static_cast<size_t>(std::max(1.f, std::ceil(cLong / kPieceLength)));
    while (aChain.Pieces.size() > cMany)
    {
        TakeUp(aChain.Pieces.back());
        aChain.Pieces.pop_back();
    }
    aChain.Pieces.resize(cMany);
    for (size_t i = 0; i < cMany; ++i)
    {
        const float cGone = std::min(static_cast<float>(i) * kPieceLength, std::max(0.f, cLong - kPieceLength));
        const NiPoint3 cBegin = cAt(cGone), cNext = cAt(cGone + kPieceLength);
        const float cTurn = std::atan2(cNext.x - cBegin.x, cNext.y - cBegin.y);
        const float cPitch = -std::atan2(cNext.z - cBegin.z, std::hypot(cNext.x - cBegin.x, cNext.y - cBegin.y)); // as the game has it: up is negative
        auto* pRef = aChain.Pieces[i] ? Cast<TESObjectREFR>(TESForm::GetById(aChain.Pieces[i])) : nullptr;
        TESWorldSpace* pSky = pPlayer->GetWorldSpace();
        if (pRef && !pRef->IsDeleted() && pRef->parentCell && (pSky ? !pRef->parentCell->worldspace : pRef->parentCell != pPlayer->parentCell))
        {
            TakeUp(aChain.Pieces[i]); // left behind where this player was
            pRef = nullptr;
        }
        if (!pRef || pRef->IsDeleted() || !pRef->baseForm || pRef->baseForm->formID != cPieceId)
        {
            const auto cCoords = GridCellCoords::CalculateGridCellCoords(cBegin.x, cBegin.y);
            TESObjectCELL* pCell = pSky ? pSky->GetCellForMove(cCoords.X, cCoords.Y) : pPlayer->parentCell;
            pRef = pCell ? Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, pPlayer, pBase, 1, false, false) : nullptr;
            aChain.Pieces[i] = pRef ? pRef->formID : 0;
            if (pRef)
                pRef->MoveTo(pCell, cBegin);
            continue;
        }
        if (!pRef->GetNiNode()) // still being loaded
            continue;
        const float cOff = std::hypot(cBegin.x - pRef->position.x, cBegin.y - pRef->position.y, cBegin.z - pRef->position.z);
        const float cTwist = std::abs(std::remainder(cTurn - pRef->rotation.z, 2.f * kPi)) + std::abs(cPitch - pRef->rotation.x);
        if (cOff > 0.5f || cTwist > 0.03f)
            Call<TESObjectREFR, float, float, float, float, float, float, float, float>("ObjectReference", "TranslateTo", pRef, cBegin.x, cBegin.y, cBegin.z, glm::degrees(cPitch), 0.f, glm::degrees(cTurn), std::max(20.f, cOff / kAhead), 0.f);
    }
}

// An NPC who is put into a jail, or out in front of it again. Whoever has them in their game does it
void ShackleService::KeepPlaces(Clock::time_point aNow) noexcept
{
    if (aNow < m_nextPlace || m_places.empty())
        return;
    m_nextPlace = aNow + 2s;
    for (const auto& place : m_places)
    {
        Actor* pActor = Utils::GetByServerId<Actor>(place.Who);
        if (!IsHere(pActor) || !IsMine(pActor) || pActor == PlayerCharacter::Get())
            continue;
        TESForm* pForm = TESForm::GetById(m_world.GetModSystem().GetGameId(place.Where));
        NiPoint3 at{};
        at.x = place.At.x;
        at.y = place.At.y;
        at.z = place.At.z;
        TESObjectCELL* pCell = Cast<TESObjectCELL>(pForm);
        if (!pCell)
        {
            if (auto* pSky = Cast<TESWorldSpace>(pForm))
            {
                const auto cCoords = GridCellCoords::CalculateGridCellCoords(at.x, at.y);
                pCell = pSky->GetCellForMove(cCoords.X, cCoords.Y);
            }
        }
        const bool cIsThere = pCell && (pCell->worldspace ? pActor->parentCell->worldspace == pCell->worldspace : pActor->parentCell == pCell) && std::hypot(at.x - pActor->position.x, at.y - pActor->position.y) < 250.f;
        if (pCell && !cIsThere)
            pActor->MoveTo(pCell, at);
    }
}

static std::atomic<int> s_wheel{}; // as the input hook counts it
// F and E, counted by the game's input in PlayerControls.cpp
extern std::atomic<bool> g_chainWantsF;
extern std::atomic<uint32_t> g_chainF, g_chainE;

void ShackleService::OnWheel(int aDelta) noexcept
{
    s_wheel += aDelta;
}

bool ShackleService::HoldsChain() const noexcept
{
    const uint32_t cMe = Me();
    return cMe && std::any_of(m_links.begin(), m_links.end(), [cMe](const auto& acLink) { return acLink.Holder == cMe && acLink.Partner == cMe; });
}

// L held down and the wheel: the chain in the hand is let out or taken in
void ShackleService::WatchWheel() noexcept
{
    const int cTurned = s_wheel.exchange(0) / 120;
    if (!cTurned || !m_isDown || !HoldsChain())
        return;
    m_wasHeld = true; // the key was for the wheel, not for anything else
    m_length = std::clamp(m_length + cTurned * 35, 100, 600);
    Send(RequestShackle::kLength, 0, 0, static_cast<uint8_t>(m_length / 10));
    Utils::ShowHudMessage(fmt::format("The chain is let out {:.1f} metres.", m_length / 70.f).c_str());
}

// With a chain in the hand: the horse they ride, or the one they look at. 0: tie it off right here, to whatever stands there
uint32_t ShackleService::HorseToTie(Actor* apAimed, uint32_t aAimedId) const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!Ask<bool, Actor>("Actor", "IsOnMount", false, pPlayer))
        return apAimed && apAimed->IsMount() ? aAimedId : 0;
    float best = 200.f;
    uint32_t horse = 0;
    for (const auto entity : m_world.view<FormIdComponent>())
    {
        auto* pActor = Cast<Actor>(TESForm::GetById(m_world.get<FormIdComponent>(entity).Id));
        if (!pActor || !pActor->IsMount())
            continue;
        if (const float cFar = Distance(pActor, pPlayer); cFar < best)
        {
            best = cFar;
            horse = Utils::GetServerId(entity).value_or(0);
        }
    }
    return horse;
}

// Everybody in a chain that somebody has in their hand. Every game does the same with them, so they're seen to fall in all of them;
// whose they are takes them through doors
void ShackleService::KeepLed(Clock::time_point aNow) noexcept
{
    if (aNow < m_nextDrag)
        return;
    m_nextDrag = aNow + kDragEvery;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint32_t cMe = Me();
    bool isLed = false;
    float stakeLength = 0.f;
    NiPoint3 stake{};
    std::set<uint32_t> led;
    for (const auto& link : m_links)
    {
        if (cMe && link.Holder == cMe && link.Partner == cMe && !m_isDown && link.Length)
            m_length = static_cast<int>(link.Length);
        if (!link.Holder && link.Length && (link.Post.x != 0.f || link.Post.y != 0.f)) // tied off somewhere
        {
            NiPoint3 at{};
            at.x = link.Post.x;
            at.y = link.Post.y;
            at.z = link.Post.z;
            if (link.Who == cMe)
            {
                stakeLength = static_cast<float>(link.Length);
                stake = at;
                continue;
            }
            Actor* pTied = Utils::GetByServerId<Actor>(link.Who);
            if (IsHere(pTied) && IsMine(pTied) && std::hypot(pTied->position.x - at.x, pTied->position.y - at.y) > static_cast<float>(link.Length))
                NpcTalkService::SendWalking(pTied, pPlayer, at.x, at.y, at.z);
        }
        if (!link.Holder)
            continue;
        isLed = isLed || link.Who == cMe;
        Actor* pActor = Utils::GetByServerId<Actor>(link.Who);
        Actor* pHolder = Utils::GetByServerId<Actor>(link.Holder);
        if (!IsHere(pActor) || !pHolder || !pHolder->parentCell || !pHolder->GetNiNode())
            continue;
        led.insert(link.Who);
        const bool cIsMine = IsMine(pActor);
        if (cIsMine && pActor != pPlayer && !m_dragged.count(link.Who))
            pActor->SetActorValue(ActorValueInfo::kSpeedMult, 45.f); // at a walk, as players in irons
        const bool cSameRoom = pActor->parentCell == pHolder->parentCell || (pActor->parentCell->worldspace && pActor->parentCell->worldspace == pHolder->parentCell->worldspace);
        const float cFar = Distance(pActor, pHolder);
        if (!cSameRoom || cFar > kTooFar)
        {
            if (cIsMine)
                pActor->MoveTo(pHolder->parentCell, pHolder->position);
            continue;
        }
        const bool cIsDown = pActor->actorState.IsKnockedDown();
        const float cLength = link.Length ? static_cast<float>(link.Length) : kLetOut, cTaut = std::max(90.f, cLength * 0.75f);
        if (cFar > cLength + 80.f || (cIsDown && cFar > cTaut))
        {
            if (!cIsDown) // off their feet, towards whoever pulls
                Call<TESObjectREFR, Actor*, float>("ObjectReference", "PushActorAway", pHolder, pActor, -1.f);
            else
                Call<TESObjectREFR, float, float, float, float>("ObjectReference", "ApplyHavokImpulse", pActor, (pHolder->position.x - pActor->position.x) / cFar, (pHolder->position.y - pActor->position.y) / cFar, 0.3f, kHaul);
            continue;
        }
        if (cIsDown || cFar <= cTaut)
            continue;
        if (pActor == pPlayer)
            Pull(pPlayer, pHolder->position, kWalkPull);
        else if (cIsMine)
            NpcTalkService::WalkBehind(pActor, pHolder, 0.f, -cTaut / 2.f);
    }
    // Whoever was let go walks by themselves again
    for (const uint32_t cId : m_dragged)
    {
        Actor* pActor = led.count(cId) ? nullptr : Utils::GetByServerId<Actor>(cId);
        if (IsHere(pActor) && IsMine(pActor) && pActor != pPlayer)
        {
            pActor->SetActorValue(ActorValueInfo::kSpeedMult, 100.f);
            NpcTalkService::WalkAlone(pActor);
        }
    }
    m_dragged = std::move(led);
    PrisonService::SetChain(isLed, stakeLength, stake.x, stake.y, stake.z);
}

// Whose chain this player looks at: the chain is thin and has no body, so it's where they look that counts
uint32_t ShackleService::LookedAtChain() const noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    constexpr float kEyes = 112.f, kNear = 40.f, kWithin = 330.f;
    const float cFlat = std::cos(pPlayer->rotation.x);
    const float cX = std::sin(pPlayer->rotation.z) * cFlat, cY = std::cos(pPlayer->rotation.z) * cFlat, cZ = -std::sin(pPlayer->rotation.x);
    float best = kNear;
    uint32_t whose = 0;
    for (const auto& [who, chain] : m_chains)
    {
        for (const uint32_t cRef : chain.Pieces)
        {
            const auto* pRef = cRef ? Cast<TESObjectREFR>(TESForm::GetById(cRef)) : nullptr;
            if (who & kLead)
                break; // a lead chain isn't picked up
            if (!pRef || !pRef->baseForm || pRef->baseForm->formID != m_world.GetModSystem().GetGameId(m_piece))
                continue;
            const float cLies = std::cos(pRef->rotation.x);
            for (const float cAlong : {0.f, 0.5f * kPieceLength, kPieceLength})
            {
                const float cAcross = pRef->position.x + std::sin(pRef->rotation.z) * cLies * cAlong - pPlayer->position.x;
                const float cAhead = pRef->position.y + std::cos(pRef->rotation.z) * cLies * cAlong - pPlayer->position.y;
                const float cUp = pRef->position.z - std::sin(pRef->rotation.x) * cAlong - pPlayer->position.z - kEyes;
                const float cFar = cAcross * cX + cAhead * cY + cUp * cZ;
                if (cFar < 0.f || cFar > kWithin)
                    continue;
                if (const float cOff = std::hypot(cAcross - cX * cFar, cAhead - cY * cFar, cUp - cZ * cFar); cOff < best)
                {
                    best = cOff;
                    whose = who;
                }
            }
        }
    }
    return whose;
}

void ShackleService::OnActivate(const ActivateEvent& acEvent) noexcept
{
    if (acEvent.pActivator == PlayerCharacter::Get())
        ++m_activations;
}

// E on the chain picks it up (when E opens, takes or talks to nothing). F ties the chain in the hand to the horse, or off where
// they stand, and takes it off a horse or a post again
void ShackleService::WatchUse(Clock::time_point aNow) noexcept
{
    constexpr float kAtHorse = 250.f;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const bool cCan = m_transport.IsOnline() && !PrisonService::IsChained() && !pPlayer->IsDead() && !UI::Get()->IsGamePaused() && !World::Get().GetOverlayService().GetActive() &&
                      !UI::Get()->GetMenuOpen(BSFixedString("Dialogue Menu"));
    const bool cHolds = cCan && HoldsChain();
    const uint32_t cSeen = cCan && !m_chains.empty() ? LookedAtChain() : 0;
    Actor* pAimed = cCan && !m_links.empty() ? InFront(kAtHorse) : nullptr;
    uint32_t aimedId = 0;
    if (pAimed)
    {
        for (const auto entity : m_world.view<FormIdComponent>())
        {
            if (m_world.get<FormIdComponent>(entity).Id == pAimed->formID)
                aimedId = Utils::GetServerId(entity).value_or(0);
        }
    }
    // A chain that is on the horse in front of them, or tied off where they look
    uint32_t tied = 0;
    for (const auto& link : m_links)
    {
        const bool cOnHorse = aimedId && pAimed->IsMount() && link.Holder == aimedId && link.Partner == aimedId;
        const bool cOnPost = link.Who == cSeen && !link.Holder && link.Length;
        if (cCan && !cHolds && (cOnHorse || cOnPost))
            tied = link.Who;
    }
    g_chainWantsF = cHolds || tied;
    if (const uint32_t cPressed = g_chainF; cPressed != m_sawF)
    {
        m_sawF = cPressed;
        if (cHolds)
            Send(RequestShackle::kDrag, HorseToTie(pAimed, aimedId));
        else if (tied)
            Send(RequestShackle::kDrag, tied);
    }
    if (const uint32_t cPressed = g_chainE; cPressed != m_sawE)
    {
        m_sawE = cPressed;
        if (cCan && !cHolds && cSeen)
        {
            m_take = cSeen;
            m_takeAt = aNow + 200ms;
            m_activationsAtE = m_activationsBefore;
        }
    }
    if (m_take && aNow >= m_takeAt)
    {
        if (cCan && m_activations == m_activationsAtE) // else E was for what stood there
            Send(RequestShackle::kDrag, m_take);
        m_take = 0;
    }
    m_activationsBefore = m_activations;
    if (cCan && !cHolds && cSeen && aNow > m_nextHint)
    {
        m_nextHint = aNow + 30s;
        Utils::ShowHudMessage("E: take up the chain.");
    }
}
void ShackleService::OnUpdate(const UpdateEvent&) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode())
        return;
    WatchKey();
    const auto cNow = Clock::now();
    std::erase_if(m_toFree, [&](Person& aOne) {
        if (!IsHere(Cast<Actor>(TESForm::GetById(aOne.FormId))))
            return false;
        Free(aOne);
        return true;
    });
    const double cSeconds = m_last == Clock::time_point{} ? 0. : std::min(std::chrono::duration<double>(cNow - m_last).count(), 0.5);
    m_last = cNow;
    for (auto& [id, cart] : m_carts)
        MoveCart(cart, cSeconds, cNow);
    KeepChains(cNow);
    KeepPlaces(cNow);
    KeepIrons(cNow);
    KeepLed(cNow);
    WatchWheel();
    WatchUse(cNow);
    if (!m_seats.empty() || !m_carts.empty())
        KeepSeats(cNow);

    if (cNow < m_nextStep)
        return;
    m_nextStep = cNow + kStep;
    // Whoever leads a player brings them to the cart, and waits when they fall behind
    for (const auto& [id, at] : m_walks)
    {
        Actor* pActor = Utils::GetByServerId<Actor>(id);
        if (!IsHere(pActor) || !IsMine(pActor))
            continue;
        const Actor* pLast = nullptr;
        for (const auto& [who, person] : m_people)
            pLast = person.What.By == id ? Utils::GetByServerId<Actor>(who) : pLast;
        if (pLast && Distance(pLast, pActor) > kRope)
            NpcTalkService::WalkAlone(pActor);
        else
        {
            float toX = at.X, toY = at.Y;
            const bool cIsThief = m_world.ctx().at<WorldActorsService>().GetSpawnTag(pActor->formID).ModId == NotifySpawnEnemies::kThiefTag;
            if (const auto cHunted = !cIsThief ? m_marks.find(id) : m_marks.end(); cHunted != m_marks.end())
            {
                if (Actor* pHunted = Utils::GetByServerId<Actor>(cHunted->second); IsHere(pHunted) && pActor->GetCombatTarget() != pHunted)
                    pActor->StartCombatEx(pHunted);
                continue;
            }
            if (cIsThief)
            {
#if __has_include(<Services/TakedownService.h>)
                // A guard who doesn't see them coming is taken down, and whoever is in that gets no other orders
                if (TakedownService::IsBusy(pActor))
                    continue;
                const auto cMark = m_marks.find(id);
                Actor* pMark = cMark != m_marks.end() ? Utils::GetByServerId<Actor>(cMark->second) : nullptr;
                if (auto& takedowns = m_world.ctx().at<TakedownService>(); pMark && takedowns.CanTakeDown(pActor, pMark) && takedowns.Start(pActor, pMark))
                    continue;
                if (pMark) // round to their back, from the front they see who is coming
                    toX = pMark->position.x - std::sin(pMark->rotation.z) * 90.f, toY = pMark->position.y - std::cos(pMark->rotation.z) * 90.f;
#endif
                NpcTalkService::Creep(pActor);
            }
            NpcTalkService::SendWalking(pActor, pPlayer, toX, toY, at.Z);
        }
    }
    const bool cIsTime = cNow >= m_nextPeace; // nobody goes on hitting somebody who is bound
    if (cIsTime)
        m_nextPeace = cNow + 3s;
    std::set<uint32_t> bound;
    std::map<uint32_t, int> places; // one behind the other they'd push each other over
    for (auto& [id, person] : m_people)
    {
        Actor* pActor = Utils::GetByServerId<Actor>(id);
        if (!IsHere(pActor))
        {
            person.Shown = kFree;
            continue;
        }
        bound.insert(pActor->formID);
        if (cIsTime)
            Call<Actor>("Actor", "StopCombatAlarm", pActor);
        const int cPlace = person.What.How == kFollows ? places[person.What.By]++ : 0;
        if (person.What.IsLent || m_seats.count(id))
        {
            StopSteering(person, pActor);
            continue;
        }
        if (person.SayAgain != Clock::time_point{} && cNow > person.SayAgain)
        {
            person.SayAgain = {};
            person.NextPose = {}; // the movement stood them up into their guard
        }
        // 1/1/2027: "guards pull the player off a horse first, bind hands and lead by rope"
        if (person.Shown == kFree && Ask<bool, Actor>("Actor", "IsOnMount", false, pActor))
        {
            if (IsMine(pActor) && cNow - person.PulledAt > 4s)
            {
                Ask<bool, Actor>("Actor", "Dismount", false, pActor);
                person.PulledAt = cNow;
                person.IsPulled = true;
                if (pActor == pPlayer)
                    Utils::ShowHudMessage("You're pulled off your horse.");
            }
            person.HeldUntil = std::max(person.HeldUntil, cNow + 1500ms);
            continue;
        }
        if (std::exchange(person.IsPulled, false) && IsMine(pActor))
        {
            Play(pActor, "staggerStart");
            person.HeldUntil = std::max(person.HeldUntil, cNow + 1200ms);
            continue;
        }
        if (person.IsToTie)
            ShowTying(person, pActor, cNow);
        if (cNow < person.HeldUntil)
            continue; // nothing poses or walks them while the rope goes on
        // This player is down: no pose and no rope pulls at them, or they never get up again. Put on anew once they're back
        if (pActor == pPlayer && (pPlayer->actorState.IsBleedingOut() || pPlayer->GetActorValue(ActorValueInfo::kHealth) <= 0.f))
        {
            person.Shown = kFree;
            continue;
        }
        Pose(person, pActor, cNow);
        if (pActor == pPlayer)
            HoldMe(person);
        else if (IsMine(pActor))
            Steer(person, pActor, cPlace, cNow);
    }
    std::scoped_lock _(s_lock);
    s_bound = std::move(bound);
}

void ShackleService::TestSeat(uint32_t aSeat, float aRight, float aAhead, float aUp, float aTurn) noexcept
{
    if (aSeat < std::size(s_places))
        s_places[aSeat] = {aRight, aAhead, aUp, aTurn * kPi / 180.f};
}

void ShackleService::TestReport() noexcept
{
    for (const auto& [id, person] : m_people)
        spdlog::info("Shackles: {:X} ({:X}) held by {:X}, how {}, shown {}, steered {}", id, person.FormId, person.What.By, person.What.How, person.Shown, person.IsSteered);
    for (const auto& [id, cart] : m_carts)
    {
        const auto* pRef = Cast<TESObjectREFR>(TESForm::GetById(cart.RefId));
        const auto cPose = PoseOf(cart);
        spdlog::info("Shackles: cart {} {:X} ready {}, way {:.1f} of {:.1f}, at {:.0f} {:.0f} {:.0f}, drawn at {:.0f} {:.0f} {:.0f}", id, cart.RefId, cart.IsReady, cart.Way, cart.What.Way / 10., cPose ? cPose->X : 0.f, cPose ? cPose->Y : 0.f, cPose ? cPose->Z : 0.f, pRef ? pRef->position.x : 0.f, pRef ? pRef->position.y : 0.f, pRef ? pRef->position.z : 0.f);
    }
    for (const auto& [id, seat] : m_seats)
        spdlog::info("Shackles: {:X} ({:X}) sits in {} on {}", id, seat.FormId, seat.Cart, seat.Place);
}
