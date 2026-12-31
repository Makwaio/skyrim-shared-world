#include <TiltedOnlinePCH.h>

#include <Services/SharedMapService.h>
#include <Services/SharedWorldService.h>
#include <Services/SharedCharacter.h>
#include <Services/TransportService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/ImguiService.h>

#include <Events/UpdateEvent.h>
#include <Messages/RequestMapUpdate.h>

#include <World.h>
#include <Games/TES.h>
#include <Misc/GameVM.h>
#include <PlayerCharacter.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/Skyrim/Interface/Menus/HUDMenuUtils.h>

#include <cmath>

#include <imgui.h>

#include "MapTables.h"

namespace
{
constexpr auto kSettleTime = 5s;   // after logging in, before this game's map counts
constexpr auto kPollInterval = 3s; // new locations
constexpr auto kSpotInterval = 2s; // where the player is

// Papyrus ObjectReference natives, called the way the VM calls them: (vm, stack id, self, args...)
using TMarkerCheck = bool(__fastcall*)(BSScript::IVirtualMachine*, uint32_t, TESObjectREFR*);
using TAddToMap = void(__fastcall*)(BSScript::IVirtualMachine*, uint32_t, TESObjectREFR*, bool);

struct MarkerNatives
{
    TMarkerCheck IsVisible{};
    TMarkerCheck CanTravel{};
    TAddToMap AddToMap{};
    BSScript::IVirtualMachine* pVM{};

    [[nodiscard]] bool Resolve() noexcept
    {
        const auto& papyrus = World::Get().ctx().at<PapyrusService>();
        IsVisible = reinterpret_cast<TMarkerCheck>(const_cast<void*>(papyrus.Get("ObjectReference", "IsMapMarkerVisible")));
        CanTravel = reinterpret_cast<TMarkerCheck>(const_cast<void*>(papyrus.Get("ObjectReference", "CanFastTravelToMarker")));
        AddToMap = reinterpret_cast<TAddToMap>(const_cast<void*>(papyrus.Get("ObjectReference", "AddToMap")));
        auto* pGameVM = GameVM::Get();
        pVM = pGameVM ? pGameVM->virtualMachine : nullptr;
        return IsVisible && CanTravel && AddToMap && pVM;
    }

    [[nodiscard]] uint8_t GetLevel(TESObjectREFR* apMarker) const noexcept
    {
        if (CanTravel(pVM, 0, apMarker))
            return 2;
        return IsVisible(pVM, 0, apMarker) ? 1 : 0;
    }
};

uint32_t GetPluginFormId(const char* acpPlugin, uint32_t aBaseId) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(acpPlugin);
    return pMod && pMod->IsLoaded() ? pMod->GetFormId(aBaseId) : 0;
}

TESObjectREFR* GetMarker(uint32_t aFormId) noexcept
{
    TESObjectREFR* pMarker = Cast<TESObjectREFR>(TESForm::GetById(aFormId));
    // 0x10 is the game's map marker object
    return pMarker && pMarker->baseForm && pMarker->baseForm->formID == 0x10 ? pMarker : nullptr;
}
} // namespace

SharedMapService::SharedMapService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&SharedMapService::OnUpdate>(this);
    m_mapConnection = aDispatcher.sink<NotifyMapUpdate>().connect<&SharedMapService::OnMapUpdate>(this);
    m_drawConnection = aImgui.OnDraw.connect<&SharedMapService::OnDraw>(this);
}

void SharedMapService::BuildTables() noexcept
{
    m_tablesBuilt = true;
    for (const auto& entry : kMapMarkers)
    {
        const uint32_t cFormId = GetPluginFormId(entry.Plugin, entry.BaseId);
        if (cFormId && GetMarker(cFormId))
            m_markers.push_back({cFormId, 0});
    }
    for (const auto& entry : kMapWorlds)
    {
        MapWorld world{};
        world.FormId = GetPluginFormId(entry.Plugin, entry.BaseId);
        world.ParentFormId = GetPluginFormId(entry.ParentPlugin, entry.ParentBaseId);
        if (!world.FormId || !world.ParentFormId)
            continue;
        world.Scale = entry.Scale;
        world.Offset.x = entry.X;
        world.Offset.y = entry.Y;
        world.Offset.z = entry.Z;
        m_mapWorlds.push_back(world);
    }
    spdlog::info("Shared map: {} of {} map markers found", m_markers.size(), std::size(kMapMarkers));
}

void SharedMapService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    if (!m_transport.IsOnline() || !m_world.ctx().at<SharedWorldService>().IsPlaying())
    {
        if (m_playingSince)
        {
            // The next world may have another map: compare everything again
            m_playingSince.reset();
            m_incoming.clear();
            for (auto& marker : m_markers)
                marker.Known = 0;
            std::scoped_lock _(m_drawLock);
            m_players.clear();
            m_ownMapWorldId = 0;
        }
        return;
    }
    if (!m_playingSince)
        m_playingSince = cNow;
    if (cNow - *m_playingSince < kSettleTime || !SharedCharacter::CanCapture())
        return;

    if (!m_tablesBuilt)
        BuildTables();

    if (!m_incoming.empty())
        ApplyLocations();

    if (cNow - m_lastSpot >= kSpotInterval)
    {
        m_lastSpot = cNow;
        UpdateOwnSpot();
    }

    if (cNow - m_lastPoll < kPollInterval)
        return;
    m_lastPoll = cNow;

    MarkerNatives natives;
    if (!natives.Resolve())
        return;

    RequestMapUpdate request{};
    for (auto& marker : m_markers)
    {
        if (marker.Known == 2)
            continue;
        TESObjectREFR* pMarker = GetMarker(marker.FormId);
        if (!pMarker)
            continue;
        const uint8_t cLevel = natives.GetLevel(pMarker);
        if (cLevel <= marker.Known)
            continue;
        MapLocation location{};
        if (!m_world.GetModSystem().GetServerModId(marker.FormId, location.Marker))
            continue;
        marker.Known = cLevel;
        location.CanTravel = cLevel == 2;
        request.Found.push_back(location);
    }
    if (!request.Found.empty())
    {
        spdlog::info("Shared map: sending {} locations", request.Found.size());
        m_transport.Send(request);
    }
}

void SharedMapService::UpdateOwnSpot() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const TESWorldSpace* pWorldSpace = pPlayer ? pPlayer->GetWorldSpace() : nullptr;
    if (!pWorldSpace)
        return; // inside: the last outdoor spot stays

    uint32_t worldId = pWorldSpace->formID;
    NiPoint3 position = pPlayer->position;
    // Cities and the like are drawn on their parent's map
    for (const auto& world : m_mapWorlds)
    {
        if (world.FormId != worldId)
            continue;
        position.x = position.x * world.Scale + world.Offset.x;
        position.y = position.y * world.Scale + world.Offset.y;
        position.z = position.z * world.Scale + world.Offset.z;
        worldId = world.ParentFormId;
        break;
    }

    {
        std::scoped_lock _(m_drawLock);
        m_ownMapWorldId = worldId;
        m_ownSpot = position;
    }

    RequestMapUpdate request{};
    request.HasPosition = true;
    if (!m_world.GetModSystem().GetServerModId(worldId, request.MapWorld))
        return;
    request.Position.x = position.x;
    request.Position.y = position.y;
    request.Position.z = position.z;
    m_transport.Send(request);
}

std::vector<std::pair<NiPoint3, std::string>> SharedMapService::ListFarPlayers() noexcept
{
    std::vector<std::pair<NiPoint3, std::string>> all;
    PlayerCharacter* const pMe = PlayerCharacter::Get();
    const TESWorldSpace* const cpLand = pMe ? pMe->GetWorldSpace() : nullptr;
    if (!cpLand)
        return all; // in a house there's no north to go by
    std::vector<NiPoint3> loaded;
    const auto cView = m_world.view<FormIdComponent, PlayerComponent>();
    for (const auto entity : cView)
    {
        if (const Actor* pOther = Cast<Actor>(TESForm::GetById(cView.get<FormIdComponent>(entity).Id)))
            loaded.push_back(pOther->position);
    }
    std::scoped_lock _(m_drawLock);
    for (const Spot& spot : m_players)
    {
        if (spot.IsDragonborn || spot.MapWorldId != m_ownMapWorldId)
            continue;
        // A city's own land can lie elsewhere than on the map
        NiPoint3 at = spot.Position;
        if (cpLand->formID != m_ownMapWorldId)
        {
            at.x += pMe->position.x - m_ownSpot.x;
            at.y += pMe->position.y - m_ownSpot.y;
        }
        if (std::none_of(loaded.begin(), loaded.end(), [&](const NiPoint3& acOne) { return std::hypot(acOne.x - at.x, acOne.y - at.y) < 3000.f; }))
            all.emplace_back(at, spot.Name);
    }
    return all;
}

namespace
{
constexpr uint32_t kSkyrim = 0x3C;
}

std::optional<NiPoint3> SharedMapService::GetOwnSpot() noexcept
{
    std::scoped_lock _(m_drawLock);
    return m_ownMapWorldId == kSkyrim ? std::optional(m_ownSpot) : std::nullopt;
}

std::optional<NiPoint3> SharedMapService::FromMap(NiPoint3 aPoint) noexcept
{
    PlayerCharacter* const pMe = PlayerCharacter::Get();
    const TESWorldSpace* const cpLand = pMe ? pMe->GetWorldSpace() : nullptr;
    if (!cpLand)
        return std::nullopt;
    if (cpLand->formID == kSkyrim)
        return aPoint;
    std::scoped_lock _(m_drawLock);
    if (m_ownMapWorldId != kSkyrim)
        return std::nullopt;
    aPoint.x += pMe->position.x - m_ownSpot.x;
    aPoint.y += pMe->position.y - m_ownSpot.y;
    return aPoint;
}

void SharedMapService::OnMapUpdate(const NotifyMapUpdate& acMessage) noexcept
{
    for (const auto& location : acMessage.Locations)
        m_incoming.push_back(location);

    if (!acMessage.HasPlayers)
        return;
    Vector<Spot> players;
    for (const auto& player : acMessage.Players)
    {
        Spot spot{};
        spot.Name.assign(player.Name.c_str(), player.Name.size());
        spot.MapWorldId = m_world.GetModSystem().GetGameId(player.MapWorld);
        spot.Position.x = player.Position.x;
        spot.Position.y = player.Position.y;
        spot.Position.z = player.Position.z;
        spot.IsDragonborn = player.IsDragonborn;
        spot.IsDangerous = player.IsDangerous;
        players.push_back(std::move(spot));
    }
    std::scoped_lock _(m_drawLock);
    m_players = std::move(players);
}

void SharedMapService::ApplyLocations() noexcept
{
    MarkerNatives natives;
    if (!natives.Resolve())
    {
        spdlog::error("Shared map: the map marker functions aren't available");
        m_incoming.clear();
        return;
    }

    uint32_t added = 0;
    while (!m_incoming.empty())
    {
        const MapLocation cLocation = m_incoming.front();
        m_incoming.pop_front();
        const uint32_t cFormId = m_world.GetModSystem().GetGameId(cLocation.Marker);
        const auto it = std::find_if(m_markers.begin(), m_markers.end(), [cFormId](const Marker& acMarker) { return acMarker.FormId == cFormId; });
        TESObjectREFR* pMarker = it != m_markers.end() ? GetMarker(cFormId) : nullptr;
        if (!pMarker)
            continue;

        const uint8_t cWanted = cLocation.CanTravel ? 2 : 1;
        if (natives.GetLevel(pMarker) < cWanted)
        {
            natives.AddToMap(natives.pVM, 0, pMarker, cLocation.CanTravel);
            ++added;
        }
        // The server has it already, no need to report it back
        it->Known = std::max(it->Known, cWanted);
    }
    if (added)
    {
        spdlog::info("Shared map: {} locations added", added);
        m_world.GetOverlayService().SendSystemMessage(fmt::format("Map: {} new location{} from the other players", added, added == 1 ? "" : "s"));
    }
}

void SharedMapService::OnDraw() noexcept
{
    std::scoped_lock _(m_drawLock);
    if (m_players.empty() || !m_ownMapWorldId || !SharedCharacter::IsMenuOpen("MapMenu"))
    {
        m_mapLogged = false;
        return;
    }

    const ImVec2 cSize = ImGui::GetIO().DisplaySize;
    auto* pDrawList = ImGui::GetBackgroundDrawList();
    ImFont* pFont = ImGui::GetFont();
    const float cFontSize = std::max(16.f, cSize.y / 50.f);
    constexpr float cOutline[][2] = {{-1.f, 0.f}, {1.f, 0.f}, {0.f, -1.f}, {0.f, 1.f}};

    for (const auto& player : m_players)
    {
        if (player.MapWorldId != m_ownMapWorldId)
            continue;
        NiPoint3 screen{};
        const bool cVisible = HUDMenuUtils::WorldPtToScreenPt3(player.Position, screen);
        if (!m_mapLogged)
            spdlog::info("Shared map: {} at {:.0f} {:.0f} {:.0f} drawn at {:.3f} {:.3f} depth {:.3f} ({})", player.Name, player.Position.x, player.Position.y, player.Position.z, screen.x, screen.y, screen.z, cVisible);
        if (!cVisible || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
            continue;

        const ImVec2 cPoint(cSize.x * screen.x, cSize.y * (1.f - screen.y));
        const float cRadius = cFontSize * (player.IsDragonborn ? 0.5f : 0.35f);
        if (player.IsDangerous) // a glow that breathes, thin enough to read the map through it
        {
            const float cBreath = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.f);
            constexpr int cRings = 6;
            for (int i = 0; i < cRings; ++i)
                pDrawList->AddCircleFilled(cPoint, cRadius * (1.6f + (0.55f + 0.12f * cBreath) * static_cast<float>(i)), IM_COL32(255, 30, 20, 20 + static_cast<int>(10.f * cBreath)), 48);
            pDrawList->AddCircle(cPoint, cRadius * (2.6f + 1.6f * cBreath), IM_COL32(255, 60, 40, 130 - static_cast<int>(100.f * cBreath)), 48, 2.f);
        }
        pDrawList->AddCircleFilled(cPoint, cRadius + 2.f, IM_COL32(0, 0, 0, 220));
        pDrawList->AddCircleFilled(cPoint, cRadius, player.IsDangerous ? IM_COL32(235, 25, 20, 255) : player.IsDragonborn ? IM_COL32(170, 60, 255, 255) : IM_COL32(80, 200, 255, 255));

        const char* cpName = player.Name.c_str();
        const ImVec2 cTextSize = pFont->CalcTextSizeA(cFontSize, FLT_MAX, 0.f, cpName);
        const ImVec2 cText(cPoint.x - cTextSize.x / 2.f, cPoint.y - cRadius - cTextSize.y - 4.f);
        for (const auto& offset : cOutline)
            pDrawList->AddText(pFont, cFontSize, ImVec2(cText.x + offset[0], cText.y + offset[1]), IM_COL32(0, 0, 0, 230), cpName);
        pDrawList->AddText(pFont, cFontSize, cText, player.IsDangerous ? IM_COL32(255, 140, 125, 255) : player.IsDragonborn ? IM_COL32(215, 160, 255, 255) : IM_COL32(255, 255, 255, 255), cpName);
    }
    m_mapLogged = true;
}