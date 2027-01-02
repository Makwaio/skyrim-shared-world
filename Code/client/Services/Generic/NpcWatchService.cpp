#include <TiltedOnlinePCH.h>

#include <Services/NpcWatchService.h>

#include <Services/BattleService.h>
#include <Services/BrawlService.h>
#include <Services/DragonbornService.h>
#include <Services/NpcTalkService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>
#include <Services/ShackleService.h>
#include <Services/SharedCharacter.h>
#include <Services/TakedownService.h>
#include <Services/TransportService.h>
#include <Services/WalkRules.h>

#include <Events/DisconnectedEvent.h>
#include <Events/HitEvent.h>
#include <Events/UpdateEvent.h>

#include <AI/AIProcess.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/TESNPC.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <Interface/UI.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace
{
constexpr auto kLooks = 500ms;
constexpr auto kAgain = 60s;       // the same repair for the same one
constexpr int kTries = 3;
constexpr auto kIsWell = 90s;      // nothing seen of it for so long: it helped, and everything counts anew
constexpr auto kForgets = 5min;

constexpr float kSlides = 60.f, kTooFar = 700.f; // units in a second. Further than that they were set down somewhere
constexpr float kSlideSeen = 6000.f;
constexpr float kAStep = 50.f;
constexpr auto kStands = 12s;
constexpr auto kAfterwards = 5s;   // after a fight or a talk
constexpr auto kHoldsWeapon = 20s;
constexpr float kFoeIsNear = 2500.f, kFoeIsLeft = 3000.f;
constexpr float kLeash = 3900.f, kShortLeash = 3000.f; // from a post, and from where a player had them hold or defend
constexpr auto kNotCloser = 10s;
constexpr float kInReach = 300.f;
constexpr auto kLetsItself = 3s, kWasHit = 8s;
constexpr size_t kCrowd = 2;       // with a blade on the same one
constexpr float kOthersNear = 1500.f;
constexpr uint32_t kIsPerson = 0x13794; // keyword
constexpr size_t kOnGround = 0x200;     // of a character controller, as in FeetGuard.cpp: 0 on the ground

const char* const kNames[] = {"", "slides", "is stuck", "has two bosses", "forgot where to go", "fights their own side", "holds a weapon for nothing", "chases for ever", "talks when they can't", "crowds", "lets itself be hit"};

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

void Evaluate(Actor* apActor) noexcept
{
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "EvaluatePackage"))
    {
        const PapyrusFunction<void, Actor> cFunction(pFunction);
        cFunction(apActor);
    }
}

float Flat(const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    return std::hypot(acA.x - acB.x, acA.y - acB.y);
}

bool IsPerson(const Actor* apActor) noexcept
{
    TESForm* pKeyword = TESForm::GetById(kIsPerson);
    return pKeyword && Ask<bool, TESForm, TESForm*>("Form", "HasKeyword", false, static_cast<const TESForm*>(apActor), pKeyword);
}

bool IsHostile(const Actor* apActor, Actor* apOther) noexcept
{
    return Ask<bool, Actor, Actor*>("Actor", "IsHostileToActor", false, apActor, apOther);
}

bool Is(Actor* apActor, const char* acpName) noexcept
{
    BSFixedString name(acpName);
    bool is = false;
    return apActor->animationGraphHolder.GetVariableBool(&name, &is) && is;
}

bool Play(Actor* apActor, const char* acpEvent) noexcept
{
    BSFixedString event(acpEvent);
    return apActor->SendAnimationEvent(&event);
}

bool IsHere(Actor* apActor) noexcept
{
    return apActor && apActor->baseForm && apActor->currentProcess && apActor->parentCell && apActor->GetNiNode() && !apActor->IsDead() && !apActor->IsDisabled();
}

// This game decides what they do
bool IsOurs(Actor* apActor) noexcept
{
    const auto* pExtension = apActor ? apActor->GetExtension() : nullptr;
    return pExtension && !pExtension->IsRemote() && !pExtension->IsPlayer() && IsHere(apActor);
}

template <class T> void ForEachNear(const T& acCallback) noexcept
{
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (pActor && pActor != PlayerCharacter::Get() && IsHere(pActor))
            acCallback(pActor);
    }
}

// Somebody alive who means them harm, or whom they do
bool HasFoeNear(Actor* apActor, float aReach) noexcept
{
    const auto cIsFoe = [&](Actor* apOther) { return apOther != apActor && Flat(apOther->position, apActor->position) < aReach && !ShackleService::IsBound(apOther->formID) && !apOther->actorState.IsBleedingOut() && IsHostile(apActor, apOther); };
    if (PlayerCharacter* pMe = PlayerCharacter::Get(); pMe && !pMe->IsDead() && cIsFoe(pMe))
        return true;
    bool has = false;
    ForEachNear([&](Actor* apOther) { has = has || cIsFoe(apOther); });
    return has;
}

bool IsOnTheirFeet(Actor* apActor) noexcept
{
    const auto& state = apActor->actorState;
    return !state.IsKnockedDown() && !state.IsBleedingOut() && !state.IsSwimming();
}

// The body travels and the animation believes that it stands, and nothing of ours or of the game's carries them
bool IsSliding(Actor* apActor) noexcept
{
    const PlayerCharacter* const pMe = PlayerCharacter::Get();
    if (!pMe || Flat(pMe->position, apActor->position) > kSlideSeen || !IsOnTheirFeet(apActor) || apActor->actorState.IsInFurniture() || apActor->actorState.GetAttackState() != 0 || !apActor->animationGraphHolder.IsReady())
        return false;
    if (RiderService::StaysUp(apActor) || Ask<bool, Actor>("Actor", "IsOnMount", false, apActor) || BrawlService::IsHeld(apActor) || ShackleService::IsSeated(apActor) || DragonbornService::IsCarried(apActor) || TakedownService::IsBusy(apActor))
        return false;
    const auto* const pController = reinterpret_cast<const uint8_t*>(apActor->currentProcess->GetCharController());
    if (!pController || *reinterpret_cast<const uint32_t*>(pController + kOnGround) != 0) // jumps or falls
        return false;
    if (Is(apActor, "bIsSynced") || Is(apActor, "bAnimationDriven") || Is(apActor, "IsStaggering") || Is(apActor, "bInJumpState"))
        return false;
    BSFixedString speed("Speed");
    float is = 0.f;
    return apActor->animationGraphHolder.GetVariableFloat(&speed, &is) && std::abs(is) < 1.f;
}

// Not bows, staffs or spells: as FightsClose in NpcTurns.inl
bool HasBlade(Actor* apActor) noexcept
{
    const int32_t cRight = Ask<int32_t, Actor, int32_t>("Actor", "GetEquippedItemType", 0, apActor, 1);
    return cRight <= 6;
}

void Log(uint32_t aFormId, int aRule, const std::string& acWhat) noexcept
{
    spdlog::info("Watch: {:X} W{} {}", aFormId, aRule, acWhat);
}
} // namespace

NpcWatchService::NpcWatchService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&NpcWatchService::OnUpdate>(this);
    m_hitConnection = aDispatcher.sink<HitEvent>().connect<&NpcWatchService::OnHit>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&NpcWatchService::OnDisconnected>(this);
}

void NpcWatchService::Tell(uint32_t aFormId, int aRule, const std::string& acWhat) noexcept
{
    static std::map<std::pair<uint32_t, int>, Clock::time_point> s_told;
    const auto cNow = Clock::now();
    if (s_told.size() > 500)
        std::erase_if(s_told, [&](const auto& acOne) { return cNow - acOne.second > kAgain; });
    const auto [it, isNew] = s_told.try_emplace({aFormId, aRule}, cNow);
    if (!isNew && cNow - it->second < kAgain)
        return;
    it->second = cNow;
    Log(aFormId, aRule, acWhat);
}

void NpcWatchService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_seen.clear();
}

void NpcWatchService::OnHit(const HitEvent& acEvent) noexcept
{
    if (!m_isOn || acEvent.HitteeId == 0x14 || acEvent.HitterId == acEvent.HitteeId || !IsOurs(Cast<Actor>(TESForm::GetById(acEvent.HitteeId))))
        return;
    Seen& seen = m_seen[acEvent.HitteeId];
    const auto cNow = Clock::now();
    if (cNow - seen.HitAt > kWasHit)
        seen.FoughtAt = std::max(seen.FoughtAt, cNow); // three seconds from the first blow on
    seen.HitBy = acEvent.HitterId;
    seen.HitAt = cNow;
}

bool NpcWatchService::Catches(uint32_t aFormId, Seen& aSeen, int aRule, Clock::time_point aNow) noexcept
{
    Try& tried = aSeen.Tries[static_cast<size_t>(aRule)];
    if (tried.Caught != Clock::time_point{} && aNow - tried.Caught > std::max<Clock::duration>(kIsWell, kAgain))
        tried = {};
    tried.Caught = aNow;
    if (aSeen.Fakes.erase(aRule))
    {
        Log(aFormId, aRule, fmt::format("{} (made up for a test)", kNames[aRule]));
        ++tried.Count;
        return true;
    }
    if (tried.HasGivenUp || (tried.Done != Clock::time_point{} && aNow - tried.Done < kAgain))
        return false;
    if (tried.Count >= kTries)
    {
        tried.HasGivenUp = true;
        Log(aFormId, aRule, "gave up");
        return false;
    }
    ++tried.Count;
    tried.Done = aNow;
    return true;
}

void NpcWatchService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_next)
        return;
    m_next = cNow + kLooks;
    PlayerCharacter* const pMe = PlayerCharacter::Get();
    const auto* const pUi = UI::Get();
    if (!m_isOn || !NpcTalkService::IsWatching() || !m_transport.IsOnline() || !pMe || !pMe->parentCell || !pMe->GetNiNode() || SharedCharacter::IsLoadingScreenUp() || !pUi || pUi->IsGamePaused())
        return; // whoever wasn't looked at for a while is looked at anew
    std::vector<Actor*> people;
    ForEachNear([&](Actor* apActor) {
        if (IsOurs(apActor) && !DragonbornService::IsHim(apActor) && IsPerson(apActor))
            people.push_back(apActor);
    });
    for (Actor* pActor : people)
        Look(pActor, m_seen[pActor->formID], cNow);
    LookAtCrowds(cNow);
    std::erase_if(m_seen, [&](const auto& acOne) { return cNow - std::max(acOne.second.At, acOne.second.HitAt) > kForgets; });
}

void NpcWatchService::Look(Actor* apActor, Seen& aSeen, Clock::time_point aNow) noexcept
{
    auto& battle = m_world.ctx().at<BattleService>();
    auto& talk = m_world.ctx().at<NpcTalkService>();
    const uint32_t cId = apActor->formID;
    const NiPoint3 cAt = apActor->position;
    const auto cWas = std::exchange(aSeen.At, aNow);
    const bool cIsNew = cWas == Clock::time_point{} || aNow - cWas > 2s || Flat(aSeen.Last, cAt) > kTooFar; // the game stood still, or they came through a door
    aSeen.Last = cAt;
    const bool cIsFighting = apActor->IsInCombat();
    if (cIsFighting)
        aSeen.FoughtAt = aNow;
    if (cIsNew || Ask<void*, Actor>("ObjectReference", "GetCurrentScene", nullptr, apActor)) // in a scene everything they do is written down
    {
        aSeen.Slid = aSeen.Stood = cAt;
        aSeen.SlidAt = aSeen.StoodAt = aNow;
        aSeen.DrawnSince = aSeen.PostSince = {};
        aSeen.Bosses = 0;
        aSeen.HadGoal = aSeen.IsPaused = false;
        return;
    }
    const auto cIsFake = [&](int aRule) { return aSeen.Fakes.count(aRule) != 0; };
    const BattleService::Duty cDuty = battle.DutyOf(apActor);
    const NpcTalkService::Errand cErrand = talk.ErrandOf(apActor);
    const bool cIsBound = ShackleService::IsBound(cId), cIsHeld = talk.IsStandingStill(cId), cIsFollower = SharedCharacter::GetFollower(0) == cId || SharedCharacter::GetFollower(1) == cId;
    const bool cWaits = apActor->actorValueOwner.GetValue(ActorValueInfo::kWaitingForPlayer) > 0.f;
    const bool cHasGoal = cDuty.IsOurs ? cDuty.HasGoal && !cDuty.IsPlaced : cErrand.HasGoal;
    const std::string cWhere = cDuty.IsOurs && !cDuty.Where.empty() ? cDuty.Where : !cDuty.IsOurs && !cErrand.Where.empty() ? cErrand.Where : std::string("where your orders send you");

    // W1: they slide. FeetGuard starts the walk of most of them before anybody can see it, this is for the rest
    if (aNow - aSeen.SlidAt >= 950ms || cIsFake(1))
    {
        const float cWay = Flat(aSeen.Slid, cAt) / std::max(std::chrono::duration<float>(aNow - aSeen.SlidAt).count(), 0.5f);
        aSeen.Slid = cAt;
        aSeen.SlidAt = aNow;
        const bool cSlides = cWay > kSlides && cWay < kTooFar && !cIsFighting && !(cDuty.IsPlaced && !cDuty.HasGoal) && IsSliding(apActor);
        if ((cSlides || cIsFake(1)) && Catches(cId, aSeen, 1, aNow))
        {
            if (aSeen.Tries[1].Count <= 1)
            {
                Evaluate(apActor);
                Log(cId, 1, fmt::format("slid {:.0f} in a second, plans the way anew", cWay));
            }
            else
            {
                Play(apActor, "moveStop");
                const bool cWalks = Play(apActor, "moveStart");
                Log(cId, 1, fmt::format("slid {:.0f} in a second, the walk starts anew: {}", cWay, cWalks));
            }
        }
    }

    // W2: on the way somewhere, and not a step further. Whoever is walked by hand is seen to by what walks them (NextCorner, NpcHangs.inl)
    const bool cGoes = cHasGoal && !cIsFighting && !cErrand.IsTalking && !cWaits && !cErrand.IsSteered && !cErrand.IsFreed && !cIsBound && !cIsHeld && IsOnTheirFeet(apActor);
    if (!cGoes || Flat(aSeen.Stood, cAt) > kAStep)
    {
        aSeen.Stood = cAt;
        aSeen.StoodAt = aNow;
    }
    if ((aNow - aSeen.StoodAt >= kStands || cIsFake(2)) && Catches(cId, aSeen, 2, aNow))
    {
        aSeen.StoodAt = aNow;
        const bool cGetsOn = cDuty.IsOurs ? battle.GetsOn(apActor) : talk.FreeNow(apActor);
        if (!cGetsOn)
            Evaluate(apActor);
        Log(cId, 2, fmt::format("stuck at {:.0f} {:.0f} {:.0f} on the way to {}, {}", cAt.x, cAt.y, cAt.z, cWhere, cGetsOn ? "goes round it" : "plans the way anew"));
        if (cGetsOn)
            talk.Watched(cId, fmt::format("You got stuck on the way to {} and are going round what held you up.", cWhere));
    }

    // W3: under orders, and walked by something of ours that has less to say. A player's own men and followers do what that player asks for
    const bool cIsSoldier = cDuty.IsOurs && !cDuty.IsParty && (cDuty.HasGoal || cDuty.HasPost || cDuty.IsPlaced);
    const bool cIsOwned = !cIsFollower && (cIsBound || cIsSoldier || (!cDuty.IsOurs && cErrand.HasFolkOrder));
    const uint8_t cOwner = cIsBound || cIsSoldier ? WalkRules::kCaptive : WalkRules::kFolk;
    aSeen.Bosses = cIsOwned && cErrand.IsSteered && cErrand.Rank < cOwner && !cErrand.IsFreed && !cErrand.IsTalking && !cErrand.IsOnDuty ? aSeen.Bosses + 1 : 0;
    if (aSeen.Bosses >= 2 && Catches(cId, aSeen, 3, aNow))
    {
        talk.EndErrand(apActor);
        aSeen.Bosses = 0;
        Log(cId, 3, fmt::format("{}, let go of the other one (rank {})", cIsBound ? "is on a rope" : cIsSoldier ? "has orders of the war" : "has an order of their leader", cErrand.Rank));
        talk.Watched(cId, "You were drawn into something else and dropped it because your orders come first.");
    }

    // W4: something came in between, it's over, and they don't go on
    if (cIsFighting || cErrand.IsTalking)
    {
        if (aSeen.HadGoal || aSeen.IsPaused)
        {
            aSeen.IsPaused = true;
            aSeen.WasFight = cIsFighting || (aSeen.WasFight && !aSeen.HadGoal);
            aSeen.PauseEnd = {};
        }
        aSeen.HadGoal = false;
    }
    else if (aSeen.IsPaused || cIsFake(4))
    {
        if (aSeen.PauseEnd == Clock::time_point{})
        {
            aSeen.PauseEnd = aNow;
            aSeen.PauseAt = cAt;
        }
        if (!cIsFake(4) && (Flat(aSeen.PauseAt, cAt) > kAStep || !cHasGoal || cErrand.IsSteered))
            aSeen.IsPaused = false; // they go on by themselves, or there is nothing to go on to
        else if (aNow - aSeen.PauseEnd >= kAfterwards || cIsFake(4))
        {
            aSeen.IsPaused = false;
            if (Catches(cId, aSeen, 4, aNow))
            {
                const bool cGoesOn = cDuty.IsOurs ? battle.GoesOn(apActor) : talk.GoesOn(apActor);
                aSeen.StoodAt = aNow;
                Log(cId, 4, fmt::format("stood there after a {}, {} {}", aSeen.WasFight ? "fight" : "talk", cGoesOn ? "is sent again to" : "has no order any more to", cWhere));
                if (cGoesOn)
                    talk.Watched(cId, fmt::format("You stopped to {} and are going on to {}.", aSeen.WasFight ? "fight" : "talk", cWhere));
            }
        }
    }
    else
        aSeen.HadGoal = cGoes;

    // W5: blows for somebody of their own side
    if (Actor* pTarget = cIsFighting ? apActor->GetCombatTarget() : nullptr; pTarget && pTarget != PlayerCharacter::Get() && !pTarget->IsDead() && battle.AreComrades(apActor, pTarget) && !cErrand.IsAtPeace && Catches(cId, aSeen, 5, aNow))
    {
        apActor->StopCombat();
        if (!cDuty.IsInBattle) // there the next enemy is close
            apActor->SetWeaponDrawnEx(false);
        Log(cId, 5, fmt::format("went for {:X} of their own side, stops it", pTarget->formID));
        talk.Watched(cId, "You went for one of your own by mistake and let it be.");
    }

    // W6: a weapon out and nobody to use it on
    const PlayerCharacter* const pMe = PlayerCharacter::Get();
    const bool cIsLed = cIsFollower || Ask<bool, Actor>("Actor", "IsPlayerTeammate", false, apActor);
    const bool cMayHold = cErrand.MayDraw || cErrand.IsOnDuty || cErrand.IsAtPeace || cIsHeld || (cDuty.IsOurs && (cDuty.IsInBattle || cDuty.IsPlaced)) || (cIsLed && pMe->actorState.IsWeaponDrawn()) || (cDuty.IsParty && pMe->actorState.IsWeaponDrawn());
    if (!apActor->actorState.IsWeaponDrawn() || cIsFighting || cMayHold || apActor->actorState.GetAttackState() != 0 || apActor->actorState.IsInFurniture() || TakedownService::IsBusy(apActor)) // whoever practises at a dummy swings now and then
        aSeen.DrawnSince = {};
    else if (aSeen.DrawnSince == Clock::time_point{})
        aSeen.DrawnSince = aNow;
    else if (aNow - aSeen.DrawnSince >= kHoldsWeapon)
    {
        aSeen.DrawnSince = aNow - kHoldsWeapon + 5s; // another look in a while
        if (!HasFoeNear(apActor, kFoeIsNear) && Catches(cId, aSeen, 6, aNow))
        {
            apActor->SetWeaponDrawnEx(false);
            Log(cId, 6, "nobody to fight for 20 s, puts the weapon away");
        }
    }

    // W7: away from a post, not on the way back, and nobody left to chase
    const float cFromPost = cDuty.HasPost ? Flat(cDuty.Post, cAt) : 0.f;
    const Actor* const pFoe = cIsFighting ? apActor->GetCombatTarget() : nullptr;
    if (!cDuty.HasPost || cFromPost < (cDuty.IsParty ? kShortLeash : kLeash) || (pFoe && !pFoe->IsDead()) || cErrand.IsTalking || cErrand.IsSteered)
        aSeen.PostSince = {};
    else if (aSeen.PostSince == Clock::time_point{} || cFromPost < aSeen.PostBest - 100.f)
    {
        aSeen.PostSince = aNow;
        aSeen.PostBest = cFromPost;
    }
    if (cIsFake(7) || (aSeen.PostSince != Clock::time_point{} && aNow - aSeen.PostSince >= kNotCloser))
    {
        aSeen.PostSince = {};
        if ((cIsFake(7) || !HasFoeNear(apActor, kFoeIsLeft)) && Catches(cId, aSeen, 7, aNow))
        {
            const bool cGoesBack = battle.GoesBack(apActor);
            Log(cId, 7, cGoesBack ? fmt::format("{:.0f} from the post and no enemy left, goes back", cFromPost) : std::string("has no post to go back to"));
            if (cGoesBack)
                talk.Watched(cId, "Nobody you were after is left and you are going back to your post.");
        }
    }

    // W10: somebody strikes them and they just stand there
    Actor* const pHitter = aSeen.HitBy && aNow - aSeen.HitAt < kWasHit ? (aSeen.HitBy == 0x14 ? PlayerCharacter::Get() : Cast<Actor>(TESForm::GetById(aSeen.HitBy))) : nullptr;
    if (!pHitter)
        return;
    if (cIsFighting || aNow - aSeen.FoughtAt < kLetsItself || pHitter->IsDead() || !pHitter->GetNiNode() || Flat(pHitter->position, cAt) > kInReach || std::abs(pHitter->position.z - cAt.z) > 150.f)
        return;
    // Who gave up, was told to hold still, or wouldn't fight anyway
    if (cDuty.IsCalm || cIsBound || cIsHeld || cErrand.IsAtPeace || cErrand.IsSteered || BattleService::HasGivenUp(cId) || !IsOnTheirFeet(apActor) || battle.AreComrades(apActor, pHitter) || BrawlService::IsHeld(apActor) || TakedownService::IsBusy(apActor) || Ask<bool, Actor>("Actor", "IsChild", true, apActor))
        return;
    const bool cIsFighter = cDuty.IsOurs || cIsLed || Ask<bool, Actor>("Actor", "IsGuard", false, apActor) || apActor->GetActorValue(ActorValueInfo::kConfidence) >= 3.f;
    if (!cIsFighter || !IsHostile(apActor, pHitter) || !Catches(cId, aSeen, 10, aNow))
        return;
    apActor->StartCombat(pHitter);
    Log(cId, 10, fmt::format("was hit by {:X} and did nothing, fights back", pHitter->formID));
    talk.Watched(cId, "You were struck and stood there for a moment and now you fight back.");
}

// W9: NpcTurns.inl gives everybody in a fight an enemy and room, so this only says when it didn't
void NpcWatchService::LookAtCrowds(Clock::time_point aNow) noexcept
{
    std::map<uint32_t, std::vector<Actor*>> after;
    ForEachNear([&](Actor* apActor) {
        Actor* pTarget = IsOurs(apActor) && apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
        if (pTarget && !pTarget->IsDead() && HasBlade(apActor))
            after[pTarget->formID].push_back(apActor);
    });
    for (const auto& [cTarget, cMen] : after)
    {
        const auto cIt = m_seen.find(cTarget);
        const bool cIsFake = cIt != m_seen.end() && cIt->second.Fakes.erase(9) != 0;
        if (cMen.size() <= kCrowd && !cIsFake)
            continue;
        Actor* const pOne = cMen.front();
        uint32_t isFree = 0; // somebody none of them goes for
        ForEachNear([&](Actor* apOther) {
            if (!isFree && apOther->formID != cTarget && !after.count(apOther->formID) && Flat(apOther->position, pOne->position) < kOthersNear && IsHostile(pOne, apOther))
                isFree = apOther->formID;
        });
        if (isFree || cIsFake)
            Tell(cTarget, 9, fmt::format("{} with a blade go for this one while {:X} is free, only noted", cMen.size(), isFree));
    }
}

void NpcWatchService::Test(const std::string& acWhat) noexcept
{
    std::istringstream words(acWhat);
    std::string what, rule, who;
    words >> what;
    if (what == "on" || what == "off")
    {
        m_isOn = what == "on";
        m_seen.clear();
        spdlog::info("Watch: {}", what);
        return;
    }
    if (what == "fake")
        words >> rule;
    words >> who;
    if (!rule.empty() && std::toupper(static_cast<unsigned char>(rule[0])) == 'W')
        rule.erase(0, 1);
    const int cRule = std::atoi(rule.c_str());
    const auto cId = static_cast<uint32_t>(std::strtoul(who.c_str(), nullptr, 16));
    Actor* pActor = cId ? Cast<Actor>(TESForm::GetById(cId)) : nullptr;
    if (!pActor || !IsOurs(pActor) || (what == "fake" && (cRule < 1 || cRule > kRules)) || (what != "fake" && what != "state"))
    {
        spdlog::info("Watch: '{}' can't be done: fake <1 to 10> <npc>, state <npc>, on or off, and only for somebody alive whom this game runs", acWhat);
        return;
    }
    auto& battle = m_world.ctx().at<BattleService>();
    auto& talk = m_world.ctx().at<NpcTalkService>();
    Seen& seen = m_seen[cId];
    const auto cNow = Clock::now();
    if (what == "state")
    {
        const BattleService::Duty cDuty = battle.DutyOf(pActor);
        const NpcTalkService::Errand cErrand = talk.ErrandOf(pActor);
        spdlog::info("Watch: {:X} at {:.0f} {:.0f}: soldier {}, led by a player {}, calm {}, placed {}, goal {}, post {}, where '{}'; talks {}, walked by hand {} (rank {}), town order {} with a goal {}; paused {}, on {}", cId, pActor->position.x, pActor->position.y, cDuty.IsOurs,
                     cDuty.IsParty, cDuty.IsCalm, cDuty.IsPlaced, cDuty.HasGoal, cDuty.HasPost, cDuty.IsOurs ? cDuty.Where : cErrand.Where, cErrand.IsTalking, cErrand.IsSteered, cErrand.Rank, cErrand.HasFolkOrder, cErrand.HasGoal, seen.IsPaused, m_isOn && NpcTalkService::IsWatching());
        return;
    }
    spdlog::info("Watch: test, {:X} W{} {}", cId, cRule, kNames[cRule]);
    Actor* pOther = nullptr; // the nearest one of the kind that is needed
    const auto cFind = [&](const auto& acIsRight) {
        float best = 1e9f;
        ForEachNear([&](Actor* apOther) {
            if (const float cFar = Flat(apOther->position, pActor->position); apOther != pActor && cFar < best && acIsRight(apOther))
                best = cFar, pOther = apOther;
        });
    };
    switch (cRule)
    {
    case 3: // it is made to happen, the watcher has to find it by itself
    case 8:
        talk.TestWatch(pActor, cRule);
        return;
    case 5:
        cFind([&](Actor* apOther) { return battle.AreComrades(pActor, apOther); });
        if (pOther)
            pActor->StartCombat(pOther);
        spdlog::info("Watch: test, goes for {:X}", pOther ? pOther->formID : 0);
        return;
    case 6:
        pActor->SetWeaponDrawnEx(true); // and in twenty seconds it's away again
        return;
    case 10:
        cFind([&](Actor* apOther) { return IsHostile(pActor, apOther); });
        if (pOther)
        {
            seen.HitBy = pOther->formID;
            seen.HitAt = cNow;
            seen.FoughtAt = cNow - kLetsItself;
        }
        spdlog::info("Watch: test, as if hit by {:X}", pOther ? pOther->formID : 0);
        return;
    default: seen.Fakes.insert(cRule); return;
    }
}
