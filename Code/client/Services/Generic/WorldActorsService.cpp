#include <Interface/LootWindow.h>
#include <TiltedOnlinePCH.h>

#include <Services/WorldActorsService.h>
#include <Services/DragonbornService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedWorldService.h>
#include <Games/Skyrim/SharedDeath.h>
#include <Services/TransportService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/RiderService.h>

#include <Events/ActorRemovedEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifyTradeItem.h>
#include <Messages/RequestInventorySnapshot.h>
#include <Messages/RequestTradeItem.h>

#include <Components/TESFullName.h>
#include <Forms/AlchemyItem.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/Overrides.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>

#include <Components.h>
#include <World.h>

#include <sstream>

namespace
{
constexpr auto kCheckInterval = 500ms;
constexpr auto kLootRolled = 1500ms; // the game puts it on the body a moment after the death
constexpr auto kLoadGrace = 15s;     // for the NPC next to it to load
constexpr uint32_t kClearedBodies = 0x1037E7; // Skyrim's room for bodies it clears away, without a door
constexpr auto kBodySettles = 4s;
constexpr float kFellThrough = 250.f;
constexpr auto kBodyFalls = 700ms;   // a body that was moved has its bones again after this
constexpr auto kPlaceLoads = 600s;   // for as long as this player may take to get close enough
constexpr float kBodyLies = 150.f;   // this close to its place is right, they roll a bit
constexpr auto kWakeUp = 3s;         // to climb out of a coffin before company turns up
constexpr auto kSettle = 5s;         // how long a new enemy is watched, it sometimes stays where the game made it
constexpr float kAstray = 1500.f;    // this far from where it belongs after that is wrong
constexpr float kNextToThem = 400.f; // in a room, where there is no more space
constexpr float kNearest = 2500.f;   // nobody appears closer than this to a player (about 115 feet),
constexpr float kFurthest = 14000.f; // or where the ground isn't loaded
constexpr uint32_t kHorses[] = {0x23AB2, 0x68CFA, 0x23AB2, 0x68D03}; // saddled, brown ones mostly

// Soldiers on their way into a player's platoon (server BattlePlatoon.inl): they're meant to appear right by the player
bool IsJoining(const GameId& acTag) noexcept
{
    return acTag.ModId == NotifySpawnEnemies::kBattleTag && acTag.BaseId > 0x200 && acTag.BaseId < 0x400;
}

// How many of them a room takes, by how far apart its furniture and doors are. The rest wait outside
uint32_t RoomFor(const TESObjectCELL* apCell) noexcept
{
    const Vector<FormType> cTypes{FormType::Door, FormType::Container, static_cast<FormType>(40)};
    float left = 1e9f, right = -1e9f, down = 1e9f, up = -1e9f;
    for (const TESObjectREFR* pRef : apCell->GetRefsByFormTypes(cTypes))
    {
        left = std::min(left, pRef->position.x), right = std::max(right, pRef->position.x);
        down = std::min(down, pRef->position.y), up = std::max(up, pRef->position.y);
    }
    const float cAcross = std::max(right - left, up - down);
    return cAcross < 1400.f ? 6u : cAcross < 2600.f ? 14u : 50u; // a house, a hall, a cave or keep
}

bool IsHostileTo(Actor* apActor, Actor* apOther) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsHostileToActor, Actor*);
    return s_pIsHostileToActor(apActor, apOther);
}

TESObjectREFR* PlaceAt(TESObjectREFR* apNear, TESForm* apBase, bool aHidden) noexcept
{
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(TESObjectREFR*, ObjectReference, PlaceAtMe, TESForm*, int32_t, bool, bool);
    return s_pPlaceAtMe(apNear, apBase, 1, false, aHidden);
}

// 1.7.104 ID 54766, latent: (vm, stack, actor, giving, filter list, show stolen, use favor points). Without the last one
// the menu doesn't count favors, it only moves items over.
// It never lists gold: that goes with !gold.
bool ShowGiftMenu(Actor* apActor) noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, ShowGiftMenu, bool, TESForm*, bool, bool);
    return s_pShowGiftMenu(apActor, true, nullptr, true, false);
}

void MoveItem(TESObjectREFR* apFrom, TESForm* apItem, int32_t aCount, TESObjectREFR* apTo) noexcept
{
    using ObjectReference = TESObjectREFR;
    PAPYRUS_FUNCTION(void, ObjectReference, RemoveItem, TESForm*, int32_t, bool, TESObjectREFR*);
    s_pRemoveItem(apFrom, apItem, aCount, true, apTo);
}

std::string NameOf(uint32_t aFormId) noexcept
{
    const auto* pName = Cast<TESFullName>(TESForm::GetById(aFormId));
    const char* cpName = pName ? pName->value.AsAscii() : nullptr;
    return cpName && *cpName ? cpName : "something";
}

NiPoint3 Point(float aX, float aY, float aZ) noexcept
{
    NiPoint3 point;
    point.x = aX;
    point.y = aY;
    point.z = aZ;
    return point;
}

float Distance(const NiPoint3& acLeft, const NiPoint3& acRight) noexcept
{
    const float cX = acLeft.x - acRight.x, cY = acLeft.y - acRight.y, cZ = acLeft.z - acRight.z;
    return std::sqrt(cX * cX + cY * cY + cZ * cZ);
}
} // namespace

WorldActorsService::WorldActorsService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&WorldActorsService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&WorldActorsService::OnDisconnected>(this);
    m_removedConnection = aDispatcher.sink<ActorRemovedEvent>().connect<&WorldActorsService::OnActorRemoved>(this);
    m_spawnConnection = aDispatcher.sink<NotifySpawnEnemies>().connect<&WorldActorsService::OnSpawnEnemies>(this);
    m_killedConnection = aDispatcher.sink<NotifyActorsKilled>().connect<&WorldActorsService::OnActorsKilled>(this);
    m_tradeConnection = aDispatcher.sink<NotifyTradeItem>().connect<&WorldActorsService::OnTradeItem>(this);
}

GameId WorldActorsService::GetSpawnTag(uint32_t aFormId) const noexcept
{
    const auto it = m_spawned.find(aFormId);
    return it == m_spawned.end() ? GameId{} : it->second;
}

std::optional<NiPoint3> WorldActorsService::GetPostOf(uint32_t aFormId) const noexcept
{
    const auto it = m_mineGuards.find(aFormId);
    const GameId cTag = it == m_mineGuards.end() ? GameId{} : GetSpawnTag(aFormId);
    // Such a number has the 30th bit, see Chains::GuardNumber on the server
    return cTag.ModId == NotifySpawnEnemies::kCartTag && cTag.BaseId >> 29 == 1 ? std::optional(it->second) : std::nullopt;
}

void WorldActorsService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_spawns.clear();
    m_kills.clear();
    m_back.clear();
    m_laying.clear();
    m_toldPlaces.clear();
    m_placing.clear();
    m_spawned.clear();
}

void WorldActorsService::OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept
{
    m_spawned.erase(acEvent.FormId);
    std::erase_if(m_spawns, [&](const PendingSpawn& acPending) { return acPending.Message.NearId && m_world.GetModSystem().GetGameId(acPending.Message.NearId) == acEvent.FormId; });
}

void WorldActorsService::OnSpawnEnemies(const NotifySpawnEnemies& acMessage) noexcept
{
    m_spawns.push_back({acMessage, std::chrono::steady_clock::now(), std::nullopt});
}

void WorldActorsService::OnActorsKilled(const NotifyActorsKilled& acMessage) noexcept
{
    for (const auto& actor : acMessage.Actors)
    {
        const auto& modSystem = m_world.GetModSystem();
        const uint32_t cFormId = modSystem.GetGameId(actor.Id);
        std::erase_if(m_laying, [&](const Laying& acLaying) { return acLaying.FormId == cFormId; });
        m_back.erase(cFormId);
        if (actor.Alive && cFormId)
            m_back[cFormId] = actor.IsGone;
        if (actor.Alive && actor.IsGone)
            continue;
        bool isTooOften = false;
        if (actor.HasPlace && !actor.Alive)
        {
            const NiPoint3 cPlace = Point(actor.Position.x, actor.Position.y, actor.Position.z);
            const auto cToldAt = std::chrono::steady_clock::now();
            ToldPlace& told = m_toldPlaces[cFormId];
            if (!told.Times || Distance(told.Position, cPlace) > 100.f || cToldAt - told.Since > 10min)
                told = {cPlace, cToldAt, 0};
            isTooOften = ++told.Times > 4;
            if (told.Times == 5)
                spdlog::info("Shared world: the body of {:X} keeps going back to where it fell, it stays there in this game", cFormId);
        }
        if (actor.HasPlace && !actor.Alive && !isTooOften)
            m_laying.push_back({cFormId, actor.Cell ? modSystem.GetGameId(actor.Cell) : 0, actor.World ? modSystem.GetGameId(actor.World) : 0, Point(actor.Position.x, actor.Position.y, actor.Position.z), std::chrono::steady_clock::now()});
        m_kills.push_back({m_world.GetModSystem().GetGameId(actor.Id), actor.Strip, std::chrono::steady_clock::now(), actor.HasBody ? std::optional<Inventory>(actor.Body) : std::nullopt, std::nullopt, actor.Alive, false, actor.IsHere});
    }
}

void WorldActorsService::OnUpdate(const UpdateEvent&) noexcept
{
    if (m_spawns.empty() && m_kills.empty() && m_placing.empty() && m_laying.empty() && m_back.empty())
        return;
    const auto cNow = std::chrono::steady_clock::now();
    if (!m_placing.empty() && cNow - m_lastPlacing >= 100ms)
    {
        m_lastPlacing = cNow;
        std::erase_if(m_placing, [&](Placing& aPlacing) { return TryPlace(aPlacing, cNow); });
    }
    if (cNow - m_lastCheck < kCheckInterval || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    m_lastCheck = cNow;
    LookForGone(cNow);
    std::erase_if(m_kills, [&](PendingKill& aPending) { return TryKill(aPending, cNow); });
    std::erase_if(m_laying, [&](Laying& aLaying) { return TryLay(aLaying, cNow); });
    std::erase_if(m_spawns, [&](PendingSpawn& aPending) { return TrySpawn(aPending, cNow); });
}

// The game clears bodies away after some days, for good: nobody loads those any more, so nothing would ever get them up. And
// some people are only there once their house is (Wilmuth, Agnis and the guards of Morthal, 28/12)
void WorldActorsService::LookForGone(TimePoint aNow) noexcept
{
    if (aNow - m_lastBack < 2s)
        return;
    m_lastBack = aNow;
    std::erase_if(
        m_back,
        [&](const auto& acBack)
        {
            const Actor* pActor = Cast<Actor>(TESForm::GetById(acBack.first));
            if (!pActor || std::any_of(m_kills.begin(), m_kills.end(), [&](const PendingKill& acKill) { return acKill.FormId == acBack.first; }))
                return false;
            if (!pActor->IsDeleted() && !pActor->IsDead())
                return true;
            // Soldiers live in that fort now, for instance: the story took them away, not their death
            if (acBack.second && (!pActor->IsDeleted() || pActor->IsDisabled()))
                return false;
            m_kills.push_back({acBack.first, false, aNow, std::nullopt, std::nullopt, true, false, false});
            return true;
        });
}

// Killed earlier by someone: this game may still have them alive, and rolls loot of its own for the body
bool WorldActorsService::TryKill(PendingKill& aPending, TimePoint aNow) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aPending.FormId));
    if (pActor && aPending.Revive)
    {
        static TimePoint s_lastUp{};
        if (pActor->IsDeleted())
        {
            if (aNow - s_lastUp < kCheckInterval)
                return false;
            s_lastUp = aNow;
            pActor->SetDelete(false);
            spdlog::info("Shared world: {:X} was cleared away by the game, there again{}", aPending.FormId, pActor->IsDeleted() ? ", but still deleted" : "");
            if (pActor->IsDeleted())
                return true;
            // Up first and home then: whoever gets up while the body is just being loaded there takes the game along (Wilmuth, 28/12)
            const bool cWasDead = pActor->IsDead();
            if (cWasDead && !pActor->GetNiNode())
                pActor->GetUp(true);
            if (pActor->IsDisabled())
                pActor->EnableImpl();
            pActor->MoveHome();
            if (!cWasDead)
                return true;
            aPending.IsSentHome = true;
            aPending.Since = aPending.LastMove = aNow;
            if (!pActor->IsDead())
                aPending.KilledAt = aNow;
            return false;
        }
        if (aPending.KilledAt)
        {
            // Up again, with new gear. The server still has what was left on the body.
            if (aNow - *aPending.KilledAt < kLootRolled)
                return false;
            const auto cLocal = m_world.view<FormIdComponent, LocalComponent>();
            const auto own = std::find_if(cLocal.begin(), cLocal.end(), [&](auto aEntity) { return cLocal.get<FormIdComponent>(aEntity).Id == aPending.FormId; });
            if (own != cLocal.end() && !pActor->IsDead())
            {
                RequestInventorySnapshot request{};
                request.ServerId = cLocal.get<LocalComponent>(*own).Id;
                request.OwnershipEpoch = cLocal.get<LocalComponent>(*own).OwnershipEpoch;
                request.CurrentInventory = pActor->GetActorInventory();
                m_transport.Send(request);
            }
            return true;
        }
        if (!pActor->IsDead())
        {
            if (!aPending.IsSentHome && !pActor->GetNiNode() && pActor->parentCell && pActor->parentCell->formID == kClearedBodies)
            {
                spdlog::info("Shared world: {:X} is alive where the bodies go, there's no way out: home", aPending.FormId);
                pActor->MoveHome();
            }
            return true;
        }
        // The body is only just being loaded
        if (pActor->GetNiNode() && aPending.IsSentHome && aNow - aPending.LastMove < 4s)
            return false;
        if (!pActor->GetNiNode())
        {
            // Their body may lie where nobody comes. It goes home first, and there they get up, whether somebody sees it or not:
            // whoever has a shop or walks the streets has to come out of the house by themselves (Whiterun, 28/12)
            if (!aPending.IsSentHome)
            {
                aPending.IsSentHome = true;
                aPending.Since = aPending.LastMove = aNow;
                spdlog::info("Shared world: {:X} is back, the body goes home first (disabled {})", aPending.FormId, pActor->IsDisabled());
                if (pActor->IsDisabled())
                    pActor->EnableImpl();
                pActor->MoveHome();
                return false;
            }
            if (aNow - s_lastUp < kCheckInterval) // one at a time, there can be a whole city of them
                return false;
            s_lastUp = aNow;
            pActor->GetUp(true);
            spdlog::info("Shared world: {:X} is alive again at home, out of sight{}", aPending.FormId, pActor->IsDead() ? ", but doesn't get up" : "");
            pActor->MoveHome(); // a body the game had cleared away isn't shown where it lies, somebody alive is
            aPending.KilledAt = aNow;
            return false;
        }
        spdlog::info("Shared world: {:X} is alive again{}", aPending.FormId, aPending.IsHere ? ", right here" : "");
        pActor->GetUp(true);
        if (aPending.IsHere)
            DragonbornService::OnRaised(pActor);
        else
            pActor->MoveHome();
        aPending.KilledAt = aNow;
        return false;
    }
    if (!pActor || (pActor->IsDead() && !aPending.Body && !aPending.KilledAt))
        return true;

    const auto cView = m_world.view<FormIdComponent, LocalComponent>();
    const auto it = std::find_if(cView.begin(), cView.end(), [&](auto aEntity) { return cView.get<FormIdComponent>(aEntity).Id == aPending.FormId; });
    if (it == cView.end() || !pActor->GetNiNode())
        return aNow - aPending.Since > kLoadGrace;

    if (!pActor->IsDead())
    {
        spdlog::info("Shared world: {:X} was killed before", aPending.FormId);
        pActor->Kill();
        aPending.KilledAt = aNow;
    }
    if (!aPending.Strip && !aPending.Body)
        return true;
    if ((aPending.KilledAt && aNow - *aPending.KilledAt < kLootRolled) || IsLootWindowOpen())
        return false;

    if (aPending.Body)
        pActor->SetActorInventory(*aPending.Body);
    else
    {
        ScopedInventoryOverride _;
        pActor->RemoveAllItems();
    }
    const auto& local = cView.get<LocalComponent>(*it);
    RequestInventorySnapshot request{};
    request.ServerId = local.Id;
    request.OwnershipEpoch = local.OwnershipEpoch;
    request.CurrentInventory = pActor->GetActorInventory();
    m_transport.Send(request);
    return true;
}

bool WorldActorsService::IsNearPlayer(const NiPoint3& acPosition) const noexcept
{
    if (Distance(PlayerCharacter::Get()->position, acPosition) < kNearest)
        return true;
    const auto cView = m_world.view<FormIdComponent, PlayerComponent>();
    return std::any_of(cView.begin(), cView.end(), [&](auto aEntity) {
        const Actor* pOther = Cast<Actor>(TESForm::GetById(cView.get<FormIdComponent>(aEntity).Id));
        return pOther && Distance(pOther->position, acPosition) < kNearest;
    });
}

// The piece of the map at this spot, if it's loaded and in use
static TESObjectCELL* AttachedCellAt(TESWorldSpace* apWorldSpace, const NiPoint3& acPosition) noexcept
{
    if (!apWorldSpace) // in a room that's all there is
        return PlayerCharacter::Get()->parentCell;
    const auto cGrid = [](float aValue) { return static_cast<int32_t>(std::floor(aValue / 4096.f)); };
    TESObjectCELL* pCell = apWorldSpace ? ModManager::Get()->GetCellFromCoordinates(cGrid(acPosition.x), cGrid(acPosition.y), apWorldSpace, false) : nullptr;
    return pCell && pCell->IsAttached() ? pCell : nullptr;
}

bool WorldActorsService::IsLaying(const uint32_t aFormId) const noexcept
{
    return std::any_of(m_laying.begin(), m_laying.end(), [aFormId](const Laying& acLaying) { return acLaying.FormId == aFormId; });
}

// True when the body lies where it belongs, or can't be brought there
bool WorldActorsService::TryLay(Laying& aLaying, TimePoint aNow) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aLaying.FormId));
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pActor || !pPlayer || !pPlayer->parentCell || pActor->GetExtension()->IsPlayer())
        return true;
    // Killed before for everybody else, and TryKill is at it
    if (!pActor->IsDead())
        return aNow - aLaying.Since > kLoadGrace;
    if (IsLootWindowOpen())
        return false;
    if (aLaying.MovedAt)
    {
        if (aNow - *aLaying.MovedAt < kBodyFalls)
            return false;
        // It may stand there like it did when it was alive: nothing holds it up after this
        if (pActor->GetNiNode())
        {
            if (!aLaying.IsDown)
            {
                aLaying.IsDown = true;
                SharedDeath::LayDown(pActor);
            }
            if (aNow - *aLaying.MovedAt < kBodySettles)
                return false;
            if (aLaying.Position.z - pActor->position.z < kFellThrough || aLaying.Moves >= 3)
                return true;
            aLaying.MovedAt.reset(); // the floor wasn't there yet
            aLaying.IsDown = false;
            aLaying.Position.z += 40.f;
            return false;
        }
        return aNow - *aLaying.MovedAt > kLoadGrace;
    }

    TESWorldSpace* pHere = pPlayer->GetWorldSpace();
    const bool cIsHere = aLaying.CellId ? pPlayer->parentCell->formID == aLaying.CellId : pHere && pHere->formID == aLaying.WorldId;
    TESObjectCELL* pCell = !cIsHere ? nullptr : aLaying.CellId ? pPlayer->parentCell : AttachedCellAt(pHere, aLaying.Position);
    if (!pCell)
    {
        // Carried to where nobody here can see it. It's out of the way until this player gets there
        if (pActor->GetNiNode() && !pActor->IsDisabled())
        {
            spdlog::info("Shared world: the body of {:X} was carried away", aLaying.FormId);
            pActor->Disable();
        }
        return !cIsHere || aNow - aLaying.Since > kPlaceLoads;
    }
    const TESWorldSpace* pTheirs = pActor->GetWorldSpace();
    const bool cIsSamePlace = aLaying.CellId ? pActor->parentCell == pCell : pTheirs == pHere;
    if (!pActor->IsDisabled() && cIsSamePlace && Distance(pActor->position, aLaying.Position) < kBodyLies)
        return true;
    if (aLaying.Moves >= 3)
    {
        if (pActor->IsDisabled())
            pActor->EnableImpl();
        return true;
    }
    // As long as it has its bones it goes back to where they lie, whatever it's told
    if (pActor->GetNiNode())
    {
        if (!pActor->IsDisabled())
            pActor->Disable();
        return false;
    }
    ++aLaying.Moves;
    spdlog::info("Shared world: the body of {:X} lies at {:.0f} {:.0f} {:.0f} now", aLaying.FormId, aLaying.Position.x, aLaying.Position.y, aLaying.Position.z);
    pActor->MoveTo(pCell, aLaying.Position);
    if (pActor->IsDisabled())
        pActor->EnableImpl();
    aLaying.MovedAt = aNow;
    return false;
}

bool WorldActorsService::TrySpawn(PendingSpawn& aPending, TimePoint aNow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const auto& message = aPending.Message;
    const auto& modSystem = m_world.GetModSystem();
    if (!pPlayer || !pPlayer->parentCell)
        return false;

    if (!message.NearId)
    {
        const TESWorldSpace* pWorldSpace = pPlayer->GetWorldSpace();
        const NiPoint3 cPosition = Point(message.Position.x, message.Position.y, message.Position.z);
        const float cDistance = Distance(pPlayer->position, cPosition);
        // Moved on in the meantime: the server asks again if it's still due
        const uint32_t cPlaceId = modSystem.GetGameId(message.WorldSpaceId);
        // Captives who go along with the player come through the door with them
        const bool cIsCaptive = message.Tag.ModId == NotifySpawnEnemies::kCaptiveTag || message.Tag.ModId == NotifySpawnEnemies::kCartTag || message.Tag.ModId == NotifySpawnEnemies::kThiefTag || message.Tag.ModId == NotifySpawnEnemies::kPartnerTag;
        const bool cIsJoining = IsJoining(message.Tag); // and so do a player's own men
        const bool cIsHere = pWorldSpace ? pWorldSpace->formID == cPlaceId && (cIsCaptive || cIsJoining || !IsNearPlayer(cPosition)) : pPlayer->parentCell->formID == cPlaceId && (cIsJoining || cDistance > kNextToThem || (cIsCaptive && cDistance < kNextToThem * .75f));
        if (cIsHere && cDistance < kFurthest)
            Place(message, pPlayer, &cPosition);
        return true;
    }

    Actor* pNear = Cast<Actor>(TESForm::GetById(modSystem.GetGameId(message.NearId)));
    if (!pNear || pNear->IsDead())
        return true;
    if (!pNear->GetNiNode())
        return aNow - aPending.Since > kLoadGrace;
    if (message.WaitForCombat)
    {
        if (!pNear->IsInCombat())
            return false;
        if (!aPending.FightingSince)
            aPending.FightingSince = aNow;
        if (aNow - *aPending.FightingSince < kWakeUp)
            return false;
    }
    // Only enemies: whoever isn't one may still turn into one
    if (!IsHostileTo(pNear, pPlayer))
        return false;
    // Not on top of someone (24/12): this one may only have turned hostile, or climbed out of a coffin, next to a
    // player. Its company comes when there's room, or not at all.
    if (IsNearPlayer(pNear->position))
        return false;
    Place(message, pNear, nullptr);
    return true;
}

// True when it's where it belongs, or gone. One of two giants stayed next to the player after a single MoveTo (24/12)
bool WorldActorsService::TryPlace(Placing& aPlacing, TimePoint aNow) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aPlacing.FormId));
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pActor || !pPlayer || !pPlayer->parentCell)
        return true;

    // Once shown it may run off by itself, but not this close to the player that quickly
    if (Distance(pActor->position, aPlacing.Position) < kAstray || (aPlacing.Shown && Distance(pActor->position, pPlayer->position) > kNearest))
    {
        if (!aPlacing.Shown)
        {
            aPlacing.Shown = true;
            aPlacing.Since = aNow;
            pActor->Enable();
        }
        // Far off, the server only knows about how high the ground is there (a platoon's man who walked to his player)
        const auto cTag = m_spawned.find(aPlacing.FormId);
        if (cTag != m_spawned.end() && IsJoining(cTag->second) && pPlayer->GetWorldSpace() && Distance(pPlayer->position, aPlacing.Position) > 3000.f)
        {
            if (!pActor->GetNiNode())
                return aNow - aPlacing.Since > kSettle;
            if (const void* pSnap = World::Get().ctx().at<PapyrusService>().Get("ObjectReference", "MoveToNearestNavmeshLocation"))
            {
                const PapyrusFunction<void, TESObjectREFR> cSnap(pSnap);
                cSnap(pActor);
            }
            return true;
        }
        return aNow - aPlacing.Since > kSettle;
    }

    spdlog::warn("Shared world: extra enemy {:X} strayed {:.0f} from its spot, {:.0f} from the player, move {}", aPlacing.FormId, Distance(pActor->position, aPlacing.Position), Distance(pActor->position, pPlayer->position), aPlacing.Moves);
    TESObjectCELL* pCell = AttachedCellAt(pPlayer->GetWorldSpace(), aPlacing.Position);
    if (++aPlacing.Moves > 5 || !pCell || Distance(pPlayer->position, aPlacing.Position) > kFurthest)
    {
        pActor->Delete();
        return true;
    }
    pActor->MoveTo(pCell, aPlacing.Position);
    aPlacing.Since = aNow;
    return false;
}

void WorldActorsService::Place(const NotifySpawnEnemies& acMessage, Actor* apNear, const NiPoint3* apPosition) noexcept
{
    uint32_t placed = 0;
    const bool cIsJoining = IsJoining(acMessage.Tag);
    const TESObjectCELL* pRoom = cIsJoining && !PlayerCharacter::Get()->GetWorldSpace() ? PlayerCharacter::Get()->parentCell : nullptr;
    const uint32_t cMost = pRoom ? RoomFor(pRoom) : 50u;
    if (pRoom) // they come one or two at a time, those already in count
    {
        for (const auto& [formId, tag] : m_spawned)
        {
            Actor* pThere = IsJoining(tag) ? Cast<Actor>(TESForm::GetById(formId)) : nullptr;
            if (pThere && pThere->parentCell == pRoom && !pThere->IsDead())
                ++placed;
        }
    }
    for (const auto& member : acMessage.Members)
    {
        TESNPC* pBase = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(member.BaseId)));
        for (uint32_t i = 0; pBase && i < std::min(member.Count, cIsJoining ? 50u : 6u) && (!cIsJoining || placed < cMost); ++i)
        {
            const float cAngle = 1.05f * static_cast<float>(placed);
            // a platoon stands in rings of six, closer together in a room
            const float cRing = static_cast<float>(placed / 6);
            const float cSpread = cIsJoining ? (pRoom ? 60.f + 45.f * cRing : 130.f + 100.f * cRing + (member.OnHorse ? 200.f : 0.f)) : placed ? (member.OnHorse ? 330.f : 130.f) : 0.f;
            const NiPoint3 cPosition = apPosition ? Point(apPosition->x + cSpread * std::cos(cAngle), apPosition->y + cSpread * std::sin(cAngle), apPosition->z + 10.f) : NiPoint3{};
            // At the edge of the map there's nothing there to stand on, and the game went down on it (25/12, Tamriel 35 34)
            TESObjectCELL* pCell = apPosition ? AttachedCellAt(PlayerCharacter::Get()->GetWorldSpace(), cPosition) : nullptr;
            if (apPosition && !pCell)
                continue;
            Actor* pActor = Cast<Actor>(PlaceAt(apNear, pBase, apPosition != nullptr));
            if (!pActor)
                continue;
            // Never part of a save: the world everyone loads would fill up with them
            pActor->SetSkipSaveFlag(true);
            m_spawned[pActor->formID] = acMessage.Tag;
            if (apPosition)
            {
                const uint32_t cFormId = pActor->formID;
                pActor->MoveTo(pCell, cPosition);
                if (TESForm::GetById(cFormId) != pActor) // the game deletes what it can't move
                {
                    m_spawned.erase(cFormId);
                    spdlog::warn("Shared world: extra enemy {:X} couldn't be put at its spot", cFormId);
                    continue;
                }
                m_placing.push_back({pActor->formID, cPosition, std::chrono::steady_clock::now()}); // seen once it's there
                if (acMessage.Tag.ModId == NotifySpawnEnemies::kCartTag)
                    m_mineGuards[cFormId] = cPosition;
                if (member.OnHorse)
                    PlaceHorse(pActor, apNear, Point(cPosition.x + 90.f, cPosition.y, cPosition.z));
            }
            ++placed;
            spdlog::info("Shared world: extra enemy {:X} ({}) for {:X}:{:X}", pActor->formID, NameOf(pBase->formID), acMessage.Tag.ModId, acMessage.Tag.BaseId);
        }
    }
}

void WorldActorsService::PlaceHorse(Actor* apRider, Actor* apNear, const NiPoint3& acPosition) noexcept
{
    TESNPC* pBase = Cast<TESNPC>(TESForm::GetById(kHorses[apRider->formID % std::size(kHorses)]));
    TESObjectCELL* pCell = AttachedCellAt(PlayerCharacter::Get()->GetWorldSpace(), acPosition);
    Actor* pHorse = pBase && pCell ? Cast<Actor>(PlaceAt(apNear, pBase, true)) : nullptr;
    if (!pHorse)
        return;
    pHorse->SetSkipSaveFlag(true);
    const uint32_t cFormId = pHorse->formID;
    pHorse->MoveTo(pCell, acPosition);
    if (TESForm::GetById(cFormId) != pHorse)
        return; // they walk
    m_placing.push_back({cFormId, acPosition, std::chrono::steady_clock::now()});
    m_world.ctx().at<RiderService>().Pair(apRider->formID, cFormId);
    constexpr uint32_t cImperialSword = 0x135B8;
    if (auto* pSword = Cast<TESBoundObject>(TESForm::GetById(cImperialSword)); pSword && !apRider->GetItemCountInInventory(pSword))
        apRider->AddObjectToContainer(pSword, nullptr, 1, nullptr);
    spdlog::info("Shared world: horse {:X} for {:X}", cFormId, apRider->formID);
}
// ---- Giving items to each other ---------------------------------------------------------------------------------

void WorldActorsService::OpenGiveMenu(uint32_t aActorId) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aActorId));
    if (!pActor || pActor->IsDead() || !m_transport.IsOnline() || !pActor->GetExtension()->IsRemotePlayer())
        return;
    ShowGiftMenu(pActor);
}

void WorldActorsService::OnItemGiven(uint32_t aActorId, Inventory::Entry aItem) noexcept
{
    Actor* pTarget = Cast<Actor>(TESForm::GetById(aActorId));
    aItem.Count = std::abs(aItem.Count);
    aItem.ExtraWorn = aItem.ExtraWornLeft = aItem.IsQuestItem = false;

    // Gone, or the connection is, with the menu still open: nobody would get it
    if (!pTarget || !m_transport.IsOnline())
    {
        PlayerCharacter::Get()->AddOrRemoveItem(aItem);
        m_world.GetOverlayService().SendSystemMessage("They're not here any more, so it's back in your bag.");
        return;
    }

    // Their own game adds it, and the copy of them here gets it from there
    {
        Inventory::Entry taken = aItem;
        taken.Count = -aItem.Count;
        ScopedInventoryOverride _;
        pTarget->AddOrRemoveItem(taken);
    }

    const auto cView = m_world.view<FormIdComponent, RemoteComponent>();
    const auto it = std::find_if(cView.begin(), cView.end(), [&](auto aEntity) { return cView.get<FormIdComponent>(aEntity).Id == aActorId; });
    RequestTradeItem request{};
    request.Item = aItem;
    request.TargetServerId = it != cView.end() ? cView.get<RemoteComponent>(*it).Id : std::numeric_limits<uint32_t>::max();
    m_transport.Send(request);
}

void WorldActorsService::GiveGold(const std::string& acArguments) noexcept
{
    constexpr uint32_t cGoldId = 0xF;
    constexpr float cNearby = 4096.f;
    auto& overlay = m_world.GetOverlayService();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !m_transport.IsOnline())
        return;

    std::istringstream arguments(acArguments);
    int32_t amount = 0;
    std::string wanted;
    arguments >> amount;
    std::getline(arguments >> std::ws, wanted);
    if (amount <= 0)
    {
        overlay.SendSystemMessage("Give gold to whoever is next to you: !gold 100. Or by name: !gold 100 name");
        return;
    }

    Actor* pTarget = nullptr;
    std::string name;
    float nearest = cNearby;
    const auto cView = m_world.view<FormIdComponent, RemoteComponent, PlayerComponent>();
    for (auto entity : cView)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(cView.get<FormIdComponent>(entity).Id));
        if (!pActor || !pActor->baseForm)
            continue;
        const std::string cName = NameOf(pActor->baseForm->formID);
        const float cDistance = Distance(pActor->position, pPlayer->position);
        if (cDistance >= nearest || (!wanted.empty() && _strnicmp(cName.c_str(), wanted.c_str(), wanted.size()) != 0))
            continue;
        nearest = cDistance;
        name = cName;
        pTarget = pActor;
    }
    if (!pTarget)
    {
        overlay.SendSystemMessage(wanted.empty() ? "There's no other player near you." : fmt::format("{} isn't near you.", wanted));
        return;
    }
    const int32_t cHeld = SharedCharacter::CountItem(cGoldId);
    if (cHeld < amount)
    {
        overlay.SendSystemMessage(fmt::format("You only have {} gold.", cHeld));
        return;
    }

    // Into the local copy of them, like the gift menu does: from there it goes on its way (OnItemGiven)
    MoveItem(pPlayer, TESForm::GetById(cGoldId), amount, pTarget);
    overlay.SendSystemMessage(fmt::format("You gave {} {} gold.", name, amount));
}

void WorldActorsService::OnTradeItem(const NotifyTradeItem& acMessage) noexcept
{
    uint32_t formId = m_world.GetModSystem().GetGameId(acMessage.Item.BaseId);
    if (acMessage.Item.BaseId.ModId == std::numeric_limits<uint32_t>::max() && !acMessage.Item.EnchantData.Effects.empty())
    {
        // A home-made potion, made again here from its effects
        if (const AlchemyItem* pPotion = AlchemyItem::Create(acMessage.Item.EnchantData))
            formId = pPotion->formID;
    }
    const uint32_t cFormId = formId;
    if (!cFormId || acMessage.Item.Count <= 0)
        return;
    m_world.ctx().at<SharedWorldService>().NoteGiven(cFormId);
    PlayerCharacter::Get()->AddOrRemoveItem(acMessage.Item);

    std::string item = NameOf(cFormId);
    if (acMessage.Item.Count > 1)
        item += fmt::format(" ({})", acMessage.Item.Count);
    m_world.GetOverlayService().SendSystemMessage(acMessage.Returned ? fmt::format("Couldn't hand over {}, it's back in your bag.", item) : fmt::format("{} gave you {}.", acMessage.PlayerName.c_str(), item));
    spdlog::info("Shared world: {} {:X} x{} {}", acMessage.Returned ? "got back" : "was given", cFormId, acMessage.Item.Count, acMessage.PlayerName.c_str());
}
