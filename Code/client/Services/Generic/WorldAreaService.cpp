#include <TiltedOnlinePCH.h>

#include <Services/WorldAreaService.h>
#include <Services/PapyrusService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedWorldService.h>
#include <Services/TransportService.h>

#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>

#include <Messages/NotifyWorldAreas.h>
#include <Messages/RequestWorldAreas.h>

#include <Forms/BGSEncounterZone.h>
#include <Forms/TESObjectCELL.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <World.h>

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

namespace
{
constexpr auto kScanInterval = 1s;
constexpr auto kSettle = 8s;   // scripts and physics put a place in order when it loads, in every game
constexpr float kMoved = 40.f; // less than this is a thing that found its balance
constexpr float kAtRest = 1.f;
constexpr float kBottom = -30000.f; // fell out of the world
constexpr uint32_t kNoRespawnFlag = 1 << 30;
constexpr uint32_t kNeverResets = 0xF90B1;                                // encounter zone of player homes
constexpr auto kEnableStateParent = static_cast<ExtraDataType>(0x37);     // comes and goes with another one, which is reported
constexpr uint8_t kRestless = 4;                                          // switched this often, it's a light or a trap

const Vector<FormType>& LooseTypes() noexcept
{
    static const Vector<FormType> s_types = []
    {
        Vector<FormType> types;
        for (const int cType : {23, 26, 27, 30, 32, 36, 41, 42, 45, 46, 52})
            types.push_back(static_cast<FormType>(cType));
        return types;
    }();
    return s_types;
}

const Vector<FormType>& SwitchedTypes() noexcept
{
    static const Vector<FormType> s_types = []
    {
        Vector<FormType> types;
        for (const int cType : {24, 29, 34, 36}) // activators, doors, statics (also the markers others hang on)
            types.push_back(static_cast<FormType>(cType));
        return types;
    }();
    return s_types;
}

float Distance2(const NiPoint3& acA, const NiPoint3& acB) noexcept
{
    const float cX = acA.x - acB.x, cY = acA.y - acB.y, cZ = acA.z - acB.z;
    return cX * cX + cY * cY + cZ * cZ;
}

bool IsCleared(const TESForm* apLocation) noexcept
{
    using Location = TESForm;
    PAPYRUS_FUNCTION(bool, Location, IsCleared);
    return s_pIsCleared(apLocation);
}

void SetCleared(const TESForm* apLocation) noexcept
{
    using Location = TESForm;
    PAPYRUS_FUNCTION(void, Location, SetCleared, bool);
    s_pSetCleared(apLocation, true);
}
} // namespace

WorldAreaService::WorldAreaService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&WorldAreaService::OnUpdate>(this);
    m_disconnectedConnection = aDispatcher.sink<DisconnectedEvent>().connect<&WorldAreaService::OnDisconnected>(this);
    m_areasConnection = aDispatcher.sink<NotifyWorldAreas>().connect<&WorldAreaService::OnAreas>(this);
}

void WorldAreaService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    std::scoped_lock lock(m_lock);
    m_wanted.clear();
    m_seen.clear();
    m_cells.clear();
    m_location = 0;
}

void WorldAreaService::OnAreas(const NotifyWorldAreas& acMessage) noexcept
{
    std::scoped_lock lock(m_lock);
    for (const auto& change : acMessage.Changes)
    {
        const uint32_t cFormId = m_world.GetModSystem().GetGameId(change.Id);
        if (!cFormId)
            continue;
        const std::pair cKey{cFormId, change.Slot()};
        if (change.Kind == AreaChange::kForget)
        {
            m_wanted.erase({cFormId, AreaChange::kPlaceSlot});
            m_wanted.erase({cFormId, AreaChange::kSwitchSlot});
            m_wanted.erase({cFormId, AreaChange::kClearedSlot});
        }
        else
            m_wanted[cKey] = {change, false};
    }
    spdlog::info("Shared world: {} changes in places from the server", acMessage.Changes.size());
}

// Between two frames, for one cell around the player
void WorldAreaService::Scan(uint32_t aTurn) noexcept
{
    TES* pTES = TES::Get();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pTES || !pPlayer || !pPlayer->parentCell || SharedCharacter::IsLoadingScreenUp())
        return;
    TESObjectCELL* pCell = pPlayer->parentCell;
    const bool cInterior = !pCell->worldspace;
    if (!cInterior && (aTurn & 1) && pTES->cells && pTES->cells->arr && pTES->cells->dimension)
        pCell = pTES->cells->arr[(aTurn / 2) % (pTES->cells->dimension * pTES->cells->dimension)];
    if (!pCell || !pCell->IsAttached())
        return;

    const auto cNow = std::chrono::steady_clock::now();
    const ModSystem& modSystem = m_world.GetModSystem();
    const bool cHome = pCell->loadedCellData && pCell->loadedCellData->encounterZone && pCell->loadedCellData->encounterZone->formID == kNeverResets;
    Vector<AreaChange> changes;

    std::scoped_lock lock(m_lock);
    auto& cell = m_cells[pCell->formID];
    // Away for a while: a new visit
    if (cNow - cell.LastScan > (cInterior ? 10s : 3min))
        cell.Since = cNow;
    cell.LastScan = cNow;
    const bool cSettled = cNow - cell.Since > kSettle;

    const auto cReport = [&](const TESObjectREFR* apObject, uint8_t aKind)
    {
        AreaChange change{};
        if (!modSystem.GetServerModId(apObject->formID, change.Id))
            return;
        change.Kind = aKind;
        change.Interior = cInterior;
        change.Keep = cHome || (apObject->flags & kNoRespawnFlag) != 0;
        const float cPosition[3]{apObject->position.x, apObject->position.y, apObject->position.z}, cRotation[3]{apObject->rotation.x, apObject->rotation.y, apObject->rotation.z};
        std::copy(cPosition, cPosition + 3, change.Position);
        std::copy(cRotation, cRotation + 3, change.Rotation);
        m_wanted[{apObject->formID, change.Slot()}] = {change, true};
        changes.push_back(change);
    };

    for (TESObjectREFR* pObject : pCell->GetRefsByFormTypes(LooseTypes()))
    {
        // What a quest is about is moved by the quest
        if (pObject->IsTemporary() || pObject->IsDisabled() || pObject->IsDeleted() || !pObject->GetNiNode() || pObject->extraData.Contains(ExtraDataType::AliasInstanceArray))
            continue;
        auto [it, cNew] = m_seen.try_emplace(pObject->formID);
        auto& seen = it->second;
        if (cNew)
            seen.Rest = seen.Last = pObject->position;

        const auto wantedIt = m_wanted.find({pObject->formID, AreaChange::kPlaceSlot});
        if (wantedIt != m_wanted.end() && !wantedIt->second.Applied)
        {
            if (!cSettled && cNow - cell.Since < 2s)
                continue;
            wantedIt->second.Applied = true;
            const auto& change = wantedIt->second.Change;
            NiPoint3 position;
            position.x = change.Position[0];
            position.y = change.Position[1];
            position.z = change.Position[2];
            if (Distance2(position, pObject->position) > kMoved * kMoved)
            {
                pObject->SetRotation(change.Rotation[0], change.Rotation[1], change.Rotation[2]);
                pObject->MoveTo(pCell, position);
                spdlog::info("Shared world: {:X} was moved by someone else, doing it here too", pObject->formID);
            }
            seen.Rest = seen.Last = position;
            seen.Quiet = cNow + 10s;
            continue;
        }

        const bool cAtRest = Distance2(pObject->position, seen.Last) < kAtRest * kAtRest;
        seen.Last = pObject->position;
        if (!cAtRest || Distance2(pObject->position, seen.Rest) < kMoved * kMoved)
            continue;
        seen.Rest = pObject->position;
        if (cSettled && cNow > seen.Quiet && pObject->position.z > kBottom)
            cReport(pObject, AreaChange::kMoved);
    }

    // Outdoors that's the time of day, markets and camps
    if (cInterior)
    {
        for (TESObjectREFR* pObject : pCell->GetRefsByFormTypes(SwitchedTypes()))
        {
            if (pObject->IsTemporary() || pObject->IsDeleted() || pObject->extraData.Contains(kEnableStateParent) || pObject->extraData.Contains(ExtraDataType::AliasInstanceArray))
                continue;
            auto [it, cNew] = m_switched.try_emplace(pObject->formID);
            auto& known = it->second;
            const bool cHidden = pObject->IsDisabled();
            if (cNew)
                known.Hidden = cHidden;

            const auto wantedIt = m_wanted.find({pObject->formID, AreaChange::kSwitchSlot});
            if (wantedIt != m_wanted.end() && !wantedIt->second.Applied)
            {
                if (!cSettled)
                    continue;
                wantedIt->second.Applied = true;
                known.Hidden = wantedIt->second.Change.Kind == AreaChange::kHidden;
                if (known.Hidden != cHidden)
                {
                    known.Hidden ? pObject->Disable() : pObject->Enable();
                    spdlog::info("Shared world: {:X} is {} for the others, doing it here too", pObject->formID, known.Hidden ? "gone" : "there");
                }
                continue;
            }
            if (known.Hidden == cHidden)
                continue;
            known.Hidden = cHidden;
            if (cSettled && ++known.Changes <= kRestless)
                cReport(pObject, cHidden ? AreaChange::kHidden : AreaChange::kShown);
        }
    }

    if (aTurn % 8 == 0)
    {
        using ObjectReference = TESObjectREFR;
        PAPYRUS_FUNCTION(TESForm*, ObjectReference, GetCurrentLocation);
        const TESForm* pLocation = s_pGetCurrentLocation(pPlayer);
        const uint32_t cLocation = pLocation ? pLocation->formID : 0;
        const bool cCleared = pLocation && IsCleared(pLocation);
        const std::pair cKey{cLocation, AreaChange::kClearedSlot};
        // Only what happens while the player is there. What a save says already is in the world save.
        if (cCleared && cLocation == m_location && !m_wasCleared && !m_wanted.count(cKey))
        {
            AreaChange change{};
            change.Kind = AreaChange::kCleared;
            change.Interior = true;
            if (modSystem.GetServerModId(cLocation, change.Id))
            {
                m_wanted[cKey] = {change, true};
                changes.push_back(change);
            }
        }
        m_location = cLocation;
        m_wasCleared = cCleared;
        for (auto& [key, wanted] : m_wanted)
        {
            if (key.second != AreaChange::kClearedSlot || wanted.Applied)
                continue;
            wanted.Applied = true;
            const TESForm* pOther = TESForm::GetById(key.first);
            if (pOther && static_cast<int>(pOther->formType) == 104 && !IsCleared(pOther))
                SetCleared(pOther);
        }
    }

    if (changes.empty())
        return;
    spdlog::info("Shared world: {} changes in cell {:X}", changes.size(), pCell->formID);
    m_world.GetRunner().Queue(
        [this, changes]()
        {
            if (!m_transport.IsOnline())
                return;
            for (size_t i = 0; i < changes.size(); i += AreaChange::kPerMessage)
            {
                RequestWorldAreas request{};
                request.Changes.assign(changes.begin() + i, changes.begin() + std::min<size_t>(changes.size(), i + AreaChange::kPerMessage));
                m_transport.Send(request);
            }
        });
}

void WorldAreaService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow - m_lastScan < kScanInterval)
        return;
    m_lastScan = cNow;
    if (!m_transport.IsOnline() || !m_world.ctx().at<SharedWorldService>().IsPlaying() || SharedCharacter::IsLoadingScreenUp())
        return;

    {
        // Again when the place loads the next time: the game may have reset it
        std::scoped_lock lock(m_lock);
        for (auto& [key, wanted] : m_wanted)
        {
            if (!wanted.Applied || key.second == AreaChange::kClearedSlot)
                continue;
            const auto* pObject = Cast<TESObjectREFR>(TESForm::GetById(key.first));
            if (!pObject || !pObject->parentCell || !pObject->parentCell->IsAttached())
            {
                wanted.Applied = false;
                m_seen.erase(key.first);
                m_switched.erase(key.first);
            }
        }
    }
    QueueMainLoopTask([this, cTurn = m_turn++]() { Scan(cTurn); });
}
