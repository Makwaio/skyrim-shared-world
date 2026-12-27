#include <Interface/LootWindow.h>
#include <TiltedOnlinePCH.h>

#include <Services/WorldActorsService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedWorldService.h>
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
constexpr auto kWakeUp = 3s;         // to climb out of a coffin before company turns up
constexpr auto kSettle = 5s;         // how long a new enemy is watched, it sometimes stays where the game made it
constexpr float kAstray = 1500.f;    // this far from where it belongs after that is wrong
constexpr float kNearest = 2500.f;   // nobody appears closer than this to a player (about 115 feet),
constexpr float kFurthest = 14000.f; // or where the ground isn't loaded
constexpr uint32_t kHorses[] = {0x23AB2, 0x68CFA, 0x23AB2, 0x68D03}; // saddled, brown ones mostly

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

void WorldActorsService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_spawns.clear();
    m_kills.clear();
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
        m_kills.push_back({m_world.GetModSystem().GetGameId(actor.Id), actor.Strip, std::chrono::steady_clock::now(), actor.HasBody ? std::optional<Inventory>(actor.Body) : std::nullopt, std::nullopt, actor.Alive});
}

void WorldActorsService::OnUpdate(const UpdateEvent&) noexcept
{
    if (m_spawns.empty() && m_kills.empty() && m_placing.empty())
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
    std::erase_if(m_kills, [&](PendingKill& aPending) { return TryKill(aPending, cNow); });
    std::erase_if(m_spawns, [&](PendingSpawn& aPending) { return TrySpawn(aPending, cNow); });
}

// Killed earlier by someone: this game may still have them alive, and rolls loot of its own for the body
bool WorldActorsService::TryKill(PendingKill& aPending, TimePoint aNow) noexcept
{
    Actor* pActor = Cast<Actor>(TESForm::GetById(aPending.FormId));
    if (pActor && aPending.Revive)
    {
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
            return true;
        if (!pActor->GetNiNode())
        {
            // Their body may lie where nobody comes. At home they are found, and the rest happens once someone is there.
            if (!aPending.IsSentHome)
            {
                aPending.IsSentHome = true;
                aPending.Since = aNow;
                spdlog::info("Shared world: {:X} is back, the body goes home first (disabled {})", aPending.FormId, pActor->IsDisabled());
                if (pActor->IsDisabled())
                    pActor->EnableImpl();
                pActor->MoveHome();
            }
            return aNow - aPending.Since > kLoadGrace;
        }
        spdlog::info("Shared world: {:X} is alive again", aPending.FormId);
        pActor->GetUp(true);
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
    const auto cGrid = [](float aValue) { return static_cast<int32_t>(std::floor(aValue / 4096.f)); };
    TESObjectCELL* pCell = apWorldSpace ? ModManager::Get()->GetCellFromCoordinates(cGrid(acPosition.x), cGrid(acPosition.y), apWorldSpace, false) : nullptr;
    return pCell && pCell->IsAttached() ? pCell : nullptr;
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
        if (pWorldSpace && pWorldSpace->formID == modSystem.GetGameId(message.WorldSpaceId) && cDistance < kFurthest && !IsNearPlayer(cPosition))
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
    for (const auto& member : acMessage.Members)
    {
        TESNPC* pBase = Cast<TESNPC>(TESForm::GetById(m_world.GetModSystem().GetGameId(member.BaseId)));
        for (uint32_t i = 0; pBase && i < std::min(member.Count, 6u); ++i)
        {
            const float cAngle = 1.05f * static_cast<float>(placed);
            const float cSpread = placed ? (member.OnHorse ? 330.f : 130.f) : 0.f;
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
