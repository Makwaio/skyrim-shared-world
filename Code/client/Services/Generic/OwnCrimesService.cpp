#include <TiltedOnlinePCH.h>

#include <Services/OwnCrimesService.h>
#include <Services/DragonbornService.h>
#include <Services/PapyrusService.h>
#include <Services/QuestService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/HitEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/RequestGamePause.h>
#include <Messages/RequestOwnershipClaim.h>

#include <ExtraData/ExtraAliasInstanceArray.h>
#include <Forms/TESFaction.h>
#include <Forms/TESQuest.h>
#include <Games/ActorExtension.h>
#include <Games/Misc/MenuTopicManager.h>
#include <Games/References.h>
#include <Games/Skyrim/Interface/IMenu.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <atomic>
#include <mutex>
#include <set>

namespace
{
constexpr auto kCheckInterval = 250ms;
constexpr auto kAskAgain = 3s;
constexpr auto kStillNeeded = 10s;    // the server gives them up after 30
constexpr auto kForgetsHits = 20s;
constexpr auto kProvokedFor = 120s;
constexpr auto kAfterBeast = 15s;     // people calm down once the wolf is gone
constexpr auto kPausedFor = 1500ms;   // a look at a letter bothers nobody
constexpr float kNear = 5000.f;
constexpr float kGuardSees = 2500.f;
constexpr float kFightsHere = 3000.f; // an enemy this close to this player ...
constexpr float kTooFar = 3500.f;     // ... and this far from all others wouldn't see anybody in their games
constexpr uint32_t kIsPerson = 0x13794; // keyword ActorTypeNPC
constexpr int32_t kEnemy = 1;         // Actor.GetFactionReaction
constexpr uint32_t kCureQuest = 0x5C625; // Rising at Dawn runs for one player only, and so do the people in it

std::atomic<bool> s_isBeast{false};
std::mutex s_angryLock;
std::set<uint32_t> s_angry; // people this player hit or provoked

const void* Find(std::initializer_list<const char*> aTypes, const char* acpName) noexcept
{
    for (const char* cpType : aTypes)
    {
        if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(cpType, acpName))
            return pFunction;
    }
    return nullptr;
}

template <class TReturn, class... TArgs> TReturn Ask(const char* acpName, TReturn aDefault, Actor* apActor, TArgs... aArgs) noexcept
{
    const void* pFunction = Find({"Actor", "ObjectReference"}, acpName);
    return pFunction ? PapyrusFunction<TReturn, Actor, TArgs...>(pFunction)(apActor, std::move(aArgs)...) : aDefault;
}

TESFaction* CrimeFactionOf(Actor* apActor) noexcept
{
    return Ask<TESFaction*>("GetCrimeFaction", nullptr, apActor);
}

int32_t Bounty(const TESFaction* apFaction) noexcept
{
    const void* pGet = Find({"Faction"}, "GetCrimeGold");
    return apFaction && pGet ? PapyrusFunction<int32_t, TESFaction>(pGet)(apFaction) : 0;
}

float Distance(const Actor* apA, const Actor* apB) noexcept
{
    const float cX = apA->position.x - apB->position.x, cY = apA->position.y - apB->position.y, cZ = apA->position.z - apB->position.z;
    return std::sqrt(cX * cX + cY * cY + cZ * cZ);
}

std::set<uint32_t> PeopleOfMyCure() noexcept
{
    std::set<uint32_t> people;
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(kCureQuest));
    if (!pQuest || pQuest->IsStopped())
        return people;
    for (uint32_t i = 0; i < pQuest->aliases.length; ++i)
    {
        const auto* pAlias = static_cast<BGSBaseAlias*>(pQuest->aliases.data[i]);
        if (const TESObjectREFR* pRef = pAlias ? pQuest->GetAliasedRef(pAlias->aliasId) : nullptr)
            people.insert(pRef->formID);
    }
    return people;
}
} // namespace

OwnCrimesService::OwnCrimesService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&OwnCrimesService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&OwnCrimesService::OnDisconnected>(this);
    m_hitConnection = aDispatcher.sink<HitEvent>().connect<&OwnCrimesService::OnHit>(this);
}

void OwnCrimesService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_victims.clear();
    m_claimed.clear();
    m_provoked.clear();
    m_questioner = {};
    m_hired.clear();
    m_beastUntil = {};
    s_isBeast = false;
    m_business.clear();
    m_pausedSince.reset();
    m_isPauseKnown = false;
    m_idle.clear();
}

// The world map, the journal, a book, a lock: this game stands still for good reasons, and everyone it runs stood still with it,
// for the others too (40 seconds in Riverwood, 14:53, 27/12). After a moment the server hears who can do without this game,
// and gives them to a player close by. With nobody close they wait like before. They aren't given back afterwards.
void OwnCrimesService::ReportPause() noexcept
{
    const auto cNow = Clock::now();
    const UI* pUI = UI::Get();
    // Behind a loading screen everyone is let go of anyway
    if (!m_transport.IsOnline() || !pUI || !pUI->IsGamePaused() || SharedCharacter::IsLoadingScreenUp())
    {
        if (std::exchange(m_isPauseKnown, false) && m_transport.IsOnline())
        {
            m_transport.Send(RequestGamePause{});
            spdlog::info("Own crimes: this game goes on after {:.0f} seconds", std::chrono::duration<float>(cNow - *m_pausedSince).count());
        }
        m_pausedSince.reset();
        return;
    }
    if (!m_pausedSince)
        m_pausedSince = cNow;
    if (cNow - *m_pausedSince < kPausedFor || cNow < m_nextPauseReport)
        return;
    m_nextPauseReport = cNow + 1s;

    RequestGamePause request{};
    request.IsPaused = true;
    request.Idle = FindIdle();
    if (m_isPauseKnown && request.Idle == m_idle)
        return;
    if (!m_isPauseKnown)
        spdlog::info("Own crimes: this game stands still, {} can go on without it", request.Idle.size());
    m_isPauseKnown = true;
    m_idle = request.Idle;
    m_transport.Send(request);
}

// Everyone this game runs, but for those who need it: they'd do something else in another game, or lose their place
Vector<uint32_t> OwnCrimesService::FindIdle() const noexcept
{
    Vector<uint32_t> idle{};
    const UI* pUI = UI::Get();
    const auto* pTopics = MenuTopicManager::Get();
    const bool cTalks = pTopics && (pTopics->menuOpen || pUI->GetMenuOpen(BSFixedString("BarterMenu")) || pUI->GetMenuOpen(BSFixedString("GiftMenu")) || pUI->GetMenuOpen(BSFixedString("Training Menu")));
    for (const auto view = m_world.view<FormIdComponent, LocalComponent>(entt::exclude<ObjectComponent, PlayerComponent>); const auto entity : view)
    {
        const uint32_t cFormId = view.get<FormIdComponent>(entity).Id;
        Actor* pActor = Cast<Actor>(TESForm::GetById(cFormId));
        if (!pActor || pActor == PlayerCharacter::Get() || !pActor->GetNiNode() || pActor->IsDead() || pActor->IsDisabled() || pActor->IsDeleted() || !pActor->GetExtension() || pActor->GetExtension()->IsPlayer())
            continue;
        // Sitting, asleep or waiting in a coffin they look the same either way, and would get up on the way to another game
        if (pActor->actorState.IsInFurniture() || pActor->actorState.IsKnockedDown() || pActor->actorState.IsBleedingOut())
            continue;
        // Horses, riders and whoever was conjured up. In the air, he'd fall
        if (pActor->IsMount() || pActor->GetCommandingActor() || DragonbornService::IsCarried(pActor) || Ask<bool>("IsOnMount", false, pActor))
            continue;
        // Follows this player, talks or trades with this player, or is after this player
        if (m_business.count(cFormId) || SharedCharacter::GetFollower(0) == cFormId || SharedCharacter::GetFollower(1) == cFormId || Ask<bool>("IsPlayerTeammate", false, pActor))
            continue;
        if (cTalks && pTopics->speaker.handle.iBits == pActor->GetHandle().handle.iBits)
            continue;
        // In the middle of a scene of a quest that's in the journal
        const BGSScene* pScene = pActor->GetCurrentScene();
        if (pScene && pScene->isPlaying && pScene->owningQuest && QuestService::GetSharedType(pScene->owningQuest) != TESQuest::Type::None)
            continue;
        idle.push_back(view.get<LocalComponent>(entity).Id);
    }
    std::sort(idle.begin(), idle.end());
    return idle;
}

// To the game all players' bodies are one party. Whoever hates this player's wolf would go for the others as well.
bool OwnCrimesService::IsNoneOfTheirBusiness(Actor* apActor, Actor* apTarget) noexcept
{
    if (!s_isBeast || !apActor || !apTarget || !apTarget->GetExtension())
        return false;
    return apTarget->GetExtension()->IsRemotePlayer() && CrimeFactionOf(apActor);
}

// A sword swung at the player next to this one hits both. Damage to this player counts in this game, so it's left out here.
bool OwnCrimesService::IsMeantForSomeoneElse(Actor* apHitter) noexcept
{
    auto* pExtension = apHitter ? apHitter->GetExtension() : nullptr;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!pExtension || !pMe || !pExtension->IsRemote() || pExtension->IsPlayer() || apHitter->GetCombatTarget() == pMe)
        return false;
    {
        std::scoped_lock lock(s_angryLock);
        if (s_angry.count(apHitter->formID))
            return false;
    }
    const TESFaction* pFaction = CrimeFactionOf(apHitter);
    return pFaction && Bounty(pFaction) == 0 && Ask<int32_t, Actor*>("GetFactionReaction", 0, apHitter, pMe) != kEnemy;
}

void OwnCrimesService::OnProvoked(uint32_t aFormId, uint32_t aPlayerFormId) noexcept
{
    m_provoked[aFormId] = {aPlayerFormId, Clock::now() + kProvokedFor};
}

void OwnCrimesService::OnPeace(uint32_t aFormId) noexcept
{
    m_provoked.erase(aFormId);
    m_victims.erase(aFormId);
}

void OwnCrimesService::OnQuestioned(uint32_t aFormId) noexcept
{
    m_questioner = {aFormId, Clock::now() + 5s};
}

void OwnCrimesService::OnHired(uint32_t aFormId) noexcept
{
    m_hired[aFormId] = Clock::now() + 5s;
}

void OwnCrimesService::OnHit(const HitEvent& acEvent) noexcept
{
    if (acEvent.HitterId != 0x14 || acEvent.HitteeId == 0x14 || !m_transport.IsOnline())
        return;
    auto& victim = m_victims[acEvent.HitteeId];
    ++victim.Hits;
    victim.LastHit = Clock::now();
}

bool OwnCrimesService::Claim(uint32_t aFormId) noexcept
{
    m_business.insert(aFormId);
    const auto cNow = Clock::now();
    const auto view = m_world.view<FormIdComponent>();
    const auto it = std::find_if(view.begin(), view.end(), [&](const entt::entity aEntity) { return view.get<FormIdComponent>(aEntity).Id == aFormId; });
    if (it == view.end())
        return false;
    RequestOwnershipClaim request{};
    request.ForCrime = true;
    const auto* pLocal = m_world.try_get<LocalComponent>(*it);
    if (pLocal)
    {
        request.ServerId = pLocal->Id;
        request.ExpectedOwnershipEpoch = pLocal->OwnershipEpoch;
    }
    else if (const auto* pRemote = m_world.try_get<RemoteComponent>(*it))
    {
        request.ServerId = pRemote->Id;
        request.ExpectedOwnershipEpoch = pRemote->OwnershipEpoch;
    }
    if (!request.ExpectedOwnershipEpoch || (m_isPauseKnown && !pLocal)) // a game that stands still gets nobody
        return false;
    // The server gives nobody away who only exists for now (soldiers of a battle, extra enemies). One game asked 1256 times in one raid.
    if (!pLocal && aFormId >> 24 == 0xFF)
        return false;
    auto& last = m_claimed[aFormId];
    if (cNow - last < (pLocal ? Clock::duration(kStillNeeded) : Clock::duration(kAskAgain)))
        return false;
    last = cNow;
    m_transport.Send(request);
    if (!pLocal)
        spdlog::info("Own crimes: {:X} has business with this player, asking for them", aFormId);
    return true;
}

// Enemies only see and fight who is near the player whose game runs them. The spider in Bleak Falls Barrow came down for the
// one who walked in and then just stood there, because she belonged to the other, back at the entrance (26/12). So whoever
// has them all to themselves asks for them, also while they still wait in ambush: they only wake up properly at home.
bool OwnCrimesService::IsOnlyMyFight(Actor* apActor, float aDistance) const noexcept
{
    if (aDistance > kFightsHere)
        return false;
    PlayerCharacter* pMe = PlayerCharacter::Get();
    const bool cIsAfterMe = apActor->IsInCombat() && apActor->GetCombatTarget() == pMe;
    if (!cIsAfterMe && apActor->GetActorValue(ActorValueInfo::kAggression) <= 0.f)
    {
        const bool cWaits = (apActor->actorState.flags1 >> 14 & 0xF) != 0; // in a coffin, under the ceiling, asleep
        const void* pHasKeyword = Find({"Form"}, "HasKeyword");
        if (!cWaits || !pHasKeyword || PapyrusFunction<bool, TESForm, TESForm*>(pHasKeyword)(apActor, TESForm::GetById(kIsPerson)))
            return false;
    }
    for (const auto view = m_world.view<FormIdComponent, PlayerComponent>(); const auto entity : view)
    {
        Actor* pOther = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (pOther && pOther != pMe && pOther->GetNiNode() && Distance(pOther, apActor) < kTooFar)
            return false;
    }
    return true;
}

// Somebody else's crime: their own game takes care of it
void OwnCrimesService::LeaveOthersAlone(Actor* apActor) noexcept
{
    Actor* pTarget = apActor->IsInCombat() ? apActor->GetCombatTarget() : nullptr;
    if (!pTarget || !pTarget->GetExtension() || !pTarget->GetExtension()->IsRemotePlayer())
        return;
    if (const auto it = m_provoked.find(apActor->formID); it != m_provoked.end() && it->second.first == pTarget->formID)
        return;
    // People of a side in a war, or of a gang, do have something against them all
    if (!s_isBeast && Ask<int32_t, Actor*>("GetFactionReaction", 0, apActor, pTarget) == kEnemy)
        return;
    spdlog::info("Own crimes: {:X} went for {:X}, who did nothing here", apActor->formID, pTarget->formID);
    apActor->StopCombat();
}

void OwnCrimesService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextCheck)
        return;
    m_nextCheck = cNow + kCheckInterval;
    ReportPause();
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !pMe || !pMe->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;

    if (SharedCharacter::IsInBeastForm())
        m_beastUntil = cNow + kAfterBeast;
    s_isBeast = cNow < m_beastUntil;

    std::erase_if(m_victims, [&](const auto& acEntry) { return cNow - acEntry.second.LastHit > kForgetsHits; });
    std::erase_if(m_provoked, [&](const auto& acEntry) { return cNow > acEntry.second.second; });
    std::erase_if(m_hired, [&](const auto& acEntry) { return cNow > acEntry.second; });
    std::erase_if(m_claimed, [&](const auto& acEntry) { return cNow - acEntry.second > 60s; });
    {
        std::scoped_lock lock(s_angryLock);
        s_angry.clear();
        for (const auto& [id, victim] : m_victims)
            s_angry.insert(id);
        for (const auto& [id, provoked] : m_provoked)
        {
            if (provoked.first == pMe->formID)
                s_angry.insert(id);
        }
    }
    if (pMe->IsDead())
        return;

    m_business.clear();
    const std::set<uint32_t> cCure = PeopleOfMyCure();
    ProcessLists* const pLists = ProcessLists::Get();
    for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
    {
        Actor* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
        if (!pActor || pActor == pMe || !pActor->baseForm || pActor->IsDead() || pActor->IsDisabled() || pActor->IsDeleted() || !pActor->GetNiNode())
            continue;
        auto* pExtension = pActor->GetExtension();
        const float cDistance = Distance(pActor, pMe);
        if (!pExtension || pExtension->IsPlayer() || cDistance > kNear || pActor->IsPlayerSummon())
            continue;

        if (cCure.count(pActor->formID) || m_hired.count(pActor->formID))
        {
            Claim(pActor->formID);
            continue;
        }

        // Only people who live by a law. Bandits and animals go for whoever is there.
        const TESFaction* pFaction = CrimeFactionOf(pActor);
        if (Ask<bool>("IsPlayerTeammate", false, pActor))
            continue;
        if (!pFaction)
        {
            if (IsOnlyMyFight(pActor, cDistance))
                Claim(pActor->formID);
            continue;
        }

        // The other side of a war is everybody's enemy, and stays with whoever has them
        if (!s_isBeast && Ask<int32_t, Actor*>("GetFactionReaction", 0, pActor, pMe) == kEnemy)
        {
            if (IsOnlyMyFight(pActor, cDistance))
                Claim(pActor->formID);
            continue;
        }

        const auto victimIt = m_victims.find(pActor->formID);
        const auto provokedIt = m_provoked.find(pActor->formID);
        const bool cIsProvoked = provokedIt != m_provoked.end() && provokedIt->second.first == pMe->formID;
        // While they fight another player they count as hostile to all players
        const bool cIsHostile = (pActor->IsInCombat() && pActor->GetCombatTarget() == pMe) || (Bounty(pFaction) > 0 && Ask<bool, Actor*>("IsHostileToActor", false, pActor, pMe));
        const bool cIsGuardWithAReason = cDistance < kGuardSees && Ask<bool>("IsGuard", false, pActor) && Bounty(pFaction) > 0;
        const bool cHasQuestions = m_questioner.first == pActor->formID && cNow < m_questioner.second;
        if (victimIt != m_victims.end() || cIsProvoked || cIsHostile || cIsGuardWithAReason || cHasQuestions)
            Claim(pActor->formID);

        if (pExtension->IsRemote())
            continue;

        LeaveOthersAlone(pActor);
        // Hit while they belonged to another game, where nobody hit them
        const bool cFightsBack = victimIt != m_victims.end() && !victimIt->second.HasReacted && victimIt->second.Hits > 1 && cNow - victimIt->second.LastHit < 8s;
        if ((cFightsBack || cIsProvoked) && !pActor->IsInCombat())
        {
            spdlog::info("Own crimes: {:X} fights back, {} hits, provoked {}, hostile {}, bounty {}", pActor->formID, victimIt != m_victims.end() ? victimIt->second.Hits : 0, cIsProvoked, cIsHostile, Bounty(pFaction));
            pActor->StartCombat(pMe);
            if (victimIt != m_victims.end())
                victimIt->second.HasReacted = true;
            if (cIsProvoked)
                m_provoked.erase(provokedIt);
        }
    }
}
