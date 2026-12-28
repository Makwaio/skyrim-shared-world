#include <TiltedOnlinePCH.h>

#include <Services/WorldDropsService.h>
#include <Services/OverlayService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedWorldService.h>
#include <Services/TransportService.h>

#include <Events/ActivateEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifyWorldDrops.h>
#include <Messages/RequestWorldDrops.h>

#include <Forms/AlchemyItem.h>
#include <Forms/BGSEncounterZone.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/Overrides.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <random>

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

namespace
{
constexpr auto kCheckInterval = 500ms;
constexpr uint32_t kNeverResets = 0xF90B1; // encounter zone of player homes
constexpr float kNear = 6000.f;            // outdoors: well inside what is loaded
constexpr float kSame = 400.f;             // how far a thing may have rolled
constexpr float kCellSize = 4096.f;

uint32_t NewId() noexcept
{
    static std::mt19937 s_random{std::random_device{}()};
    return std::uniform_int_distribution<uint32_t>(1, 0xFFFFFFFE)(s_random);
}

bool IsAlive(const TESObjectREFR* apObject, uint32_t aBaseId) noexcept
{
    return apObject && apObject->baseForm && !apObject->IsDeleted() && !apObject->IsDisabled() && (!aBaseId || apObject->baseForm->formID == aBaseId);
}

// Is the player where this lies, so it can be put there
bool IsHere(const WorldDrop& acDrop) noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    const auto* pCell = pPlayer ? pPlayer->parentCell : nullptr;
    if (!pCell || !pCell->IsAttached())
        return false;
    const ModSystem& modSystem = World::Get().GetModSystem();
    if (acDrop.Cell)
        return modSystem.GetGameId(acDrop.Cell) == pCell->formID;
    return pCell->worldspace && modSystem.GetGameId(acDrop.World) == pCell->worldspace->formID && std::abs(pPlayer->position.x - acDrop.Position[0]) < kNear && std::abs(pPlayer->position.y - acDrop.Position[1]) < kNear;
}
} // namespace

WorldDropsService::WorldDropsService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&WorldDropsService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&WorldDropsService::OnDisconnected>(this);
    m_dropsConnection = aDispatcher.sink<NotifyWorldDrops>().connect<&WorldDropsService::OnDrops>(this);
    m_activateConnection = aDispatcher.sink<ActivateEvent>().connect<&WorldDropsService::OnActivate>(this);
}

bool WorldDropsService::IsSharing() noexcept
{
    return World::Get().GetTransport().IsOnline() && World::Get().ctx().at<SharedWorldService>().IsPlaying();
}

void WorldDropsService::Dropped(Actor* apActor, Inventory::Entry aItem, TESObjectREFR* apObject) noexcept
{
    spdlog::info("Dropped by {:X}: {:X} x{}, object {:X}, quest item {}", apActor->formID, aItem.BaseId.BaseId, aItem.Count, apObject ? apObject->formID : 0, aItem.IsQuestItem);
    if (!apObject || !apObject->baseForm || aItem.IsQuestItem || aItem.Count <= 0 || (aItem.BaseId.ModId == 0xFFFFFFFF && aItem.EnchantData.Effects.empty()))
        return;
    const TESObjectCELL* pCell = apObject->parentCell ? apObject->parentCell : apActor->parentCell;
    if (!pCell)
        return;
    const ModSystem& modSystem = World::Get().GetModSystem();
    WorldDrop drop{};
    drop.Kind = WorldDrop::kDropped;
    // What it really is: the game may have picked the one with the poison on it
    aItem.Count = 1; // unless it says otherwise
    apActor->GetItemFromExtraData(aItem, &apObject->extraData);
    if (aItem.IsQuestItem)
        return;
    aItem.ExtraWorn = aItem.ExtraWornLeft = false;
    drop.Item = std::move(aItem);
    if (!modSystem.GetServerModId(pCell->worldspace ? pCell->worldspace->formID : pCell->formID, pCell->worldspace ? drop.World : drop.Cell))
        return;
    drop.Keep = pCell->loadedCellData && pCell->loadedCellData->encounterZone && pCell->loadedCellData->encounterZone->formID == kNeverResets;
    if (apActor != PlayerCharacter::Get() && !apActor->IsTemporary())
        modSystem.GetServerModId(apActor->formID, drop.From);
    const NiPoint3 cAt = apObject->position, cTurn = apObject->rotation;
    const float cPosition[3]{cAt.x, cAt.y, cAt.z}, cRotation[3]{cTurn.x, cTurn.y, cTurn.z};
    std::copy(cPosition, cPosition + 3, drop.Position);
    std::copy(cRotation, cRotation + 3, drop.Rotation);
    World::Get().GetRunner().Queue(
        [drop, cRefId = apObject->formID]() mutable
        {
            if (!IsSharing())
                return;
            auto& service = World::Get().ctx().at<WorldDropsService>();
            drop.Id = NewId();
            service.m_things[drop.Id] = {drop, cRefId, true, false, {}};
            service.Send(drop);
            spdlog::info("Shared world: {:X} x{} dropped here as {:X}, number {:X}", drop.Item.BaseId.BaseId, drop.Item.Count, cRefId, drop.Id);
        });
}

void WorldDropsService::OnActivate(const ActivateEvent& acEvent) noexcept
{
    if (!acEvent.pObject || acEvent.pActivator != PlayerCharacter::Get() || !acEvent.pObject->IsTemporary())
        return;
    for (auto& [id, thing] : m_things)
        thing.Used |= thing.RefId == acEvent.pObject->formID;
}

void WorldDropsService::Send(const WorldDrop& acDrop) noexcept
{
    RequestWorldDrops request{};
    request.Drops.push_back(acDrop);
    m_transport.Send(request);
}

void WorldDropsService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    m_things.clear();
    m_pickedUp.clear();
}

void WorldDropsService::TakeAway(uint32_t aRefId) noexcept
{
    QueueMainLoopTask([aRefId]() {
        auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(aRefId));
        if (!IsAlive(pObject, 0) || !pObject->IsTemporary())
            return;
        pObject->DisableImpl();
        pObject->Delete();
    });
}

void WorldDropsService::OnDrops(const NotifyWorldDrops& acMessage) noexcept
{
    for (const auto& drop : acMessage.Drops)
    {
        if (drop.Kind < WorldDrop::kGone)
        {
            m_things.try_emplace(drop.Id, Thing{drop, 0, drop.Kind != WorldDrop::kDropped, false, {}});
        }
        else if (drop.Kind == WorldDrop::kGone)
        {
            const auto it = m_things.find(drop.Id);
            if (it == m_things.end())
                continue;
            if (it->second.RefId)
                TakeAway(it->second.RefId);
            m_things.erase(it);
        }
        else if (const auto it = m_pickedUp.find(drop.Id); it != m_pickedUp.end())
        {
            Inventory::Entry item = it->second.first;
            m_pickedUp.erase(it);
            item.Count = -item.Count;
            QueueMainLoopTask([item]() { PlayerCharacter::Get()->AddOrRemoveItem(item); });
            m_world.GetOverlayService().SendSystemMessage("Someone else picked that up first.");
        }
    }
    if (acMessage.Drops.size() > 1)
        spdlog::info("Shared world: {} things on the ground", acMessage.Drops.size());
}

// Finds the thing in this game's world, or makes it. Between two frames.
uint32_t WorldDropsService::Place(const WorldDrop& acDrop, bool aMayExist, const Vector<uint32_t>& acTaken) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const ModSystem& modSystem = World::Get().GetModSystem();
    TESBoundObject* pBase = Cast<TESBoundObject>(TESForm::GetById(modSystem.GetGameId(acDrop.Item.BaseId)));
    if (acDrop.Item.BaseId.ModId == 0xFFFFFFFF)
        pBase = AlchemyItem::Create(acDrop.Item.EnchantData);
    if (!pBase || !IsHere(acDrop))
        return 0;

    NiPoint3 position, rotation;
    position.x = acDrop.Position[0];
    position.y = acDrop.Position[1];
    position.z = acDrop.Position[2];
    rotation.x = acDrop.Rotation[0];
    rotation.y = acDrop.Rotation[1];
    rotation.z = acDrop.Rotation[2];

    if (aMayExist)
    {
        TESObjectCELL* pCell = pPlayer->parentCell;
        if (acDrop.World)
            pCell = ModManager::Get()->GetCellFromCoordinates(static_cast<int32_t>(std::floor(position.x / kCellSize)), static_cast<int32_t>(std::floor(position.y / kCellSize)), pPlayer->parentCell->worldspace, false);
        TESObjectREFR* pFound = nullptr;
        float best = kSame * kSame;
        Vector<TESObjectREFR*> refs;
        if (pCell)
            refs = pCell->GetRefsByFormTypes({pBase->formType});
        for (TESObjectREFR* pRef : refs)
        {
            if (!pRef->IsTemporary() || !IsAlive(pRef, pBase->formID) || std::find(acTaken.begin(), acTaken.end(), pRef->formID) != acTaken.end())
                continue;
            const float cX = pRef->position.x - position.x, cY = pRef->position.y - position.y, cZ = pRef->position.z - position.z;
            const float cDistance = cX * cX + cY * cY + cZ * cZ;
            if (cDistance < best)
            {
                best = cDistance;
                pFound = pRef;
            }
        }
        if (pFound)
        {
            spdlog::info("Shared world: number {:X} is {:X} here", acDrop.Id, pFound->formID);
            return pFound->formID;
        }
    }

    if (acDrop.Kind == WorldDrop::kWasThere)
        return 0;

    // The body it came from still has it when this game made its own
    if (Actor* pFrom = acDrop.From ? Cast<Actor>(TESForm::GetById(modSystem.GetGameId(acDrop.From))) : nullptr)
    {
        if (pFrom->IsDead() && pFrom->GetExtension()->IsLocal() && pFrom->IsItemInInventory(pBase->formID))
        {
            Inventory::Entry item{};
            item.BaseId = acDrop.Item.BaseId;
            item.Count = -acDrop.Item.Count;
            pFrom->AddOrRemoveItem(item);
        }
    }

    // Out of the player's own bag: that's the one way that keeps enchantment, upgrade, poison, name and number
    ScopedInventoryOverride inventoryOverride;
    pPlayer->AddOrRemoveItem(acDrop.Item, true);
    ExtraDataList* pExtra = nullptr;
    if (acDrop.Item.ContainsExtraData())
        pExtra = pPlayer->FindExtraData(pBase, acDrop.Item);
    const uint32_t cHandle = pPlayer->DropObject(pBase, pExtra, acDrop.Item.Count, &position, &rotation);
    const auto* pObject = cHandle ? TESObjectREFR::GetByHandle(cHandle) : nullptr;
    if (!pObject)
    {
        spdlog::warn("Shared world: number {:X} ({:X}) couldn't be put on the ground", acDrop.Id, pBase->formID);
        Inventory::Entry item = acDrop.Item;
        item.Count = -item.Count;
        pPlayer->AddOrRemoveItem(item, true);
        return 0;
    }
    spdlog::info("Shared world: number {:X} put down as {:X} ({:X} x{})", acDrop.Id, pObject->formID, pBase->formID, acDrop.Item.Count);
    return pObject->formID;
}

void WorldDropsService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - m_lastCheck < kCheckInterval)
        return;
    m_lastCheck = cNow;
    std::erase_if(m_pickedUp, [&](const auto& acPicked) { return cNow - acPicked.second.second > 30s; });
    if (m_things.empty() || !IsSharing() || SharedCharacter::IsLoadingScreenUp())
        return;

    const ModSystem& modSystem = m_world.GetModSystem();
    Vector<uint32_t> taken;
    for (const auto& [id, thing] : m_things)
    {
        if (thing.RefId)
            taken.push_back(thing.RefId);
    }
    Vector<uint32_t> pickedUp;
    // Old ones last, when everything that should be here has been found
    const bool cBusy = std::any_of(m_things.begin(), m_things.end(), [](const auto& acThing) { return acThing.second.Drop.Kind != WorldDrop::kWasThere && !acThing.second.RefId && IsHere(acThing.second.Drop); });
    for (auto& [id, thing] : m_things)
    {
        if (thing.Placing || (cBusy && thing.Drop.Kind == WorldDrop::kWasThere))
            continue;
        if (!IsHere(thing.Drop))
        {
            thing.Seen = {};
            continue;
        }
        if (thing.Seen == TimePoint{})
            thing.Seen = cNow;
        if (thing.RefId)
        {
            const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(thing.RefId));
            // The game gives the number of something that's gone to the next new thing
            const uint32_t cBaseId = thing.Drop.Item.BaseId.ModId == 0xFFFFFFFF ? 0 : modSystem.GetGameId(thing.Drop.Item.BaseId);
            if (IsAlive(pObject, cBaseId) && pObject->parentCell)
                continue;
            if (thing.Used || cNow - thing.Seen > 3s)
            {
                pickedUp.push_back(id);
                continue;
            }
            // Places forget what lies in them after a while
            thing.RefId = 0;
            thing.MayExist = true;
        }
        if (thing.MayExist && cNow - thing.Seen < 2s)
            continue;
        // Whoever lost it still has to die here first
        const auto* pFrom = thing.Drop.From ? Cast<Actor>(TESForm::GetById(modSystem.GetGameId(thing.Drop.From))) : nullptr;
        if (pFrom && !pFrom->IsDead() && !pFrom->IsDisabled() && cNow - thing.Seen < 10s)
            continue;

        thing.Placing = true;
        QueueMainLoopTask(
            [cId = id, drop = thing.Drop, cMayExist = thing.MayExist, taken]()
            {
                const uint32_t cRefId = Place(drop, cMayExist, taken);
                World::Get().GetRunner().Queue(
                    [cId, cRefId]()
                    {
                        auto& service = World::Get().ctx().at<WorldDropsService>();
                        const auto it = service.m_things.find(cId);
                        if (it == service.m_things.end())
                        {
                            if (cRefId)
                                service.TakeAway(cRefId);
                            return;
                        }
                        if (it->second.Drop.Kind == WorldDrop::kWasThere)
                        {
                            if (cRefId)
                                service.TakeAway(cRefId);
                            service.m_things.erase(it);
                            return;
                        }
                        it->second.Placing = false;
                        it->second.RefId = cRefId;
                        it->second.MayExist = true;
                    });
            });
        break; // one at a time, so two of the same kind don't end up as one
    }

    // By the player, or by an NPC this game runs
    for (const uint32_t id : pickedUp)
    {
        WorldDrop gone{};
        gone.Id = id;
        gone.Kind = WorldDrop::kGone;
        Send(gone);
        if (m_things[id].Used)
            m_pickedUp[id] = {m_things[id].Drop.Item, cNow};
        m_things.erase(id);
        spdlog::info("Shared world: number {:X} picked up", id);
    }
}

uint32_t WorldDropsService::NumberOf(uint32_t aRefId) const noexcept
{
    const auto it = std::find_if(m_things.begin(), m_things.end(), [&](const auto& acThing) { return acThing.second.RefId == aRefId; });
    return aRefId && it != m_things.end() ? it->first : 0;
}

uint32_t WorldDropsService::RefOf(uint32_t aNumber) const noexcept
{
    const auto it = m_things.find(aNumber);
    return it != m_things.end() ? it->second.RefId : 0;
}

void WorldDropsService::OnTakenByNpc(uint32_t aRefId) noexcept
{
    for (auto& [id, thing] : m_things)
    {
        if (thing.RefId == aRefId)
            thing.Seen = std::chrono::steady_clock::now() - 1min;
    }
}

void WorldDropsService::Describe(std::string& aOut) const noexcept
{
    for (const auto& [id, thing] : m_things)
        aOut += fmt::format("drop {:X} {:X} x{} ref {:X} here {}\n", id, thing.Drop.Item.BaseId.BaseId, thing.Drop.Item.Count, thing.RefId, IsHere(thing.Drop));
}
