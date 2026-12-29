#include <Services/WeatherService.h>

#include <Events/UpdateEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/PartyJoinedEvent.h>
#include <Events/PartyLeftEvent.h>

#include <Messages/RequestWeatherChange.h>
#include <Messages/NotifyWeatherChange.h>
#include <Messages/RequestCurrentWeather.h>

#include <Sky/Sky.h>
#include <Forms/TESWeather.h>
#include <Forms/TESWorldSpace.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <Services/DragonbornService.h>
#include <Services/TransportService.h>

namespace
{
// His farm and the ground for his town, west of Whiterun
constexpr uint32_t kTamriel = 0x3C;
constexpr float kWest = 9600.f, kEast = 20900.f, kSouth = -1700.f, kNorth = 12100.f;
constexpr float kBorder = 500.f; // so far one has to go out before it's over, or it would change with every step along the edge

bool IsOnHisLand(const Actor* apActor, bool aWasThere) noexcept
{
    const auto* pWorld = apActor->GetWorldSpace();
    const float cMore = aWasThere ? kBorder : 0.f;
    const auto& cAt = apActor->position;
    return pWorld && pWorld->formID == kTamriel && cAt.x > kWest - cMore && cAt.x < kEast + cMore && cAt.y > kSouth - cMore && cAt.y < kNorth + cMore;
}

// One of the weathers of his farm's plugin, 5900 to 595F
bool IsHisSky(uint32_t aId) noexcept
{
    static uint32_t s_plugin = 0;
    if (!s_plugin)
        if (const auto* pMods = ModManager::Get())
            if (const auto* pHome = pMods->GetByName("TogetherDragonbornHome.esp"); pHome && !pHome->IsLite())
                s_plugin = static_cast<uint32_t>(pHome->standardId) << 24;
    return s_plugin && (aId & 0xFF000000) == s_plugin && (aId & 0xFFFFFF) >= 0x5900 && (aId & 0xFFFFFF) < 0x5960;
}
} // namespace

WeatherService::WeatherService(World& aWorld, TransportService& aTransport, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&WeatherService::OnUpdate>(this);
    m_disconnectConnection = aDispatcher.sink<DisconnectedEvent>().connect<&WeatherService::OnDisconnected>(this);
    m_partyJoinedConnection = aDispatcher.sink<PartyJoinedEvent>().connect<&WeatherService::OnPartyJoinedEvent>(this);
    m_partyLeftConnection = aDispatcher.sink<PartyLeftEvent>().connect<&WeatherService::OnPartyLeftEvent>(this);
    m_playerAddedConnection = m_world.on_destroy<WaitingFor3D>().connect<&WeatherService::OnWaitingFor3DRemoved>(this);
    m_playerRemovedConnection = m_world.on_destroy<PlayerComponent>().connect<&WeatherService::OnPlayerComponentRemoved>(this);
    m_weatherChangeConnection = aDispatcher.sink<NotifyWeatherChange>().connect<&WeatherService::OnWeatherChange>(this);
}

void WeatherService::OnUpdate(const UpdateEvent& acEvent) noexcept
{
    RunWeatherUpdates(acEvent.Delta);
}

void WeatherService::OnDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    ToggleGameWeatherSystem(true);
}

void WeatherService::OnPartyJoinedEvent(const PartyJoinedEvent& acEvent) noexcept
{
    if (!acEvent.IsLeader)
    {
        // TODO: why is this loop here? Party should always have a leader.
        auto view = m_world.view<PlayerComponent>();
        const auto& partyService = m_world.GetPartyService();

        for (auto entity : view)
        {
            const auto& playerComponent = view.get<PlayerComponent>(entity);
            if (playerComponent.Id == partyService.GetLeaderPlayerId())
            {
                ToggleGameWeatherSystem(false);
                break;
            }
        }
    }
    else
    {
        Sky* pSky = Sky::Get();
        if (!pSky)
            return;

        TESWeather* pWeather = pSky->GetWeather();
        if (!pWeather)
        {
            m_cachedWeatherId = 0;
            return;
        }

        // The Dragonborn's own sky is nobody else's: they hear what the weather really is
        if (IsHisSky(pWeather->formID))
        {
            pWeather = Cast<TESWeather>(TESForm::GetById(m_realWeather));
            if (!pWeather)
            {
                m_cachedWeatherId = 0;
                return;
            }
        }

        // Potentially sets cached weather to map weather.
        // When the player closes the map, it'll send out the proper weather on the next update.
        m_cachedWeatherId = pWeather->formID;

        // This is the map weather, should not be synced.
        if (pWeather->formID == 0xA6858)
            return;

        RequestWeatherChange request{};

        auto& modSystem = m_world.GetModSystem();
        if (!modSystem.GetServerModId(pWeather->formID, request.Id))
        {
            spdlog::error(__FUNCTION__ ": weather server ID not found, form id: {:X}", pWeather->formID);
            return;
        }

        m_transport.Send(request);
    }
}

void WeatherService::OnPartyLeftEvent(const PartyLeftEvent& acEvent) noexcept
{
    ToggleGameWeatherSystem(true);
}

// TODO: OnPlayerComponentAdded() instead? Does PlayerComponent exist already by then?
void WeatherService::OnWaitingFor3DRemoved(entt::registry& aRegistry, entt::entity aEntity) noexcept
{
    const auto* pPlayerComponent = m_world.try_get<PlayerComponent>(aEntity);
    if (!pPlayerComponent)
        return;

    const auto& partyService = m_world.GetPartyService();
    if (!partyService.IsInParty() || partyService.IsLeader())
        return;

    if (partyService.GetLeaderPlayerId() == pPlayerComponent->Id)
        ToggleGameWeatherSystem(false);
}

void WeatherService::OnPlayerComponentRemoved(entt::registry& aRegistry, entt::entity aEntity) noexcept
{
    const auto& playerComponent = m_world.get<PlayerComponent>(aEntity);

    const auto& partyService = m_world.GetPartyService();
    if (!partyService.IsInParty() || partyService.IsLeader())
        return;

    if (partyService.GetLeaderPlayerId() == playerComponent.Id)
        ToggleGameWeatherSystem(true);
}

void WeatherService::OnWeatherChange(const NotifyWeatherChange& acMessage) noexcept
{
    auto& modSystem = m_world.GetModSystem();
    const uint32_t weatherId = modSystem.GetGameId(acMessage.Id);
    TESWeather* pWeather = Cast<TESWeather>(TESForm::GetById(weatherId));

    if (!pWeather)
    {
        spdlog::error(__FUNCTION__ ": weather not found, form id: {:X}", acMessage.Id.ModId + acMessage.Id.BaseId);
        return;
    }

    // Under his sky: a calm one changes nothing, any other one comes slowly (TendHisSky)
    if (const TESWeather* pSeen = Sky::Get()->GetWeather(); pSeen && IsHisSky(pSeen->formID))
        m_realWeather = weatherId;
    else
        Sky::Get()->ForceWeather(pWeather);

    m_cachedWeatherId = weatherId;
}

void WeatherService::RunWeatherUpdates(const double acDelta) noexcept
{
    Sky* pSky = Sky::Get();
    if (!pSky)
        return;

    TESWeather* pWeather = pSky->GetWeather();
    if (!pWeather)
    {
        if (m_world.GetPartyService().IsLeader())
            m_cachedWeatherId = 0;
        else
            SetCachedWeather();

        return;
    }

    // This is the map weather, should not be synced.
    if (pWeather->formID == 0xA6858)
        return;

    // Nobody hears of his sky, the party goes on by the real one
    if (TendHisSky(pSky))
        return;

    // Have to manually check each frame because there's no singular SetWeather being used in-game.
    if (pWeather->formID == m_cachedWeatherId)
        return;

    if (m_world.GetPartyService().IsLeader())
    {
        m_cachedWeatherId = pWeather->formID;

        RequestWeatherChange request{};

        auto& modSystem = m_world.GetModSystem();
        if (!modSystem.GetServerModId(pWeather->formID, request.Id))
        {
            spdlog::error(__FUNCTION__ ": weather server ID not found, form id: {:X}", pWeather->formID);
            return;
        }

        m_transport.Send(request);
    }
    else
    {
        SetCachedWeather();
    }
}

uint32_t WeatherService::GetRealWeather() const noexcept
{
    const Sky* pSky = Sky::Get();
    const TESWeather* pSeen = pSky ? pSky->GetWeather() : nullptr;
    return !pSeen ? 0 : IsHisSky(pSeen->formID) ? m_realWeather : pSeen->formID;
}

bool WeatherService::TendHisSky(Sky* apSky) noexcept
{
    TESWeather* pSeen = apSky->GetWeather();
    const bool cIsHis = IsHisSky(pSeen->formID);
    if (!cIsHis)
        m_realWeather = pSeen->formID;

    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextLook)
        return cIsHis;
    m_nextLook = cNow + std::chrono::milliseconds(500);

    // Under a roof nobody sees it, and whoever comes out of one finds it the way it should be there
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (!pMe || !pMe->parentCell || !pMe->GetNiNode() || !pMe->GetWorldSpace())
    {
        m_isThroughADoor = true;
        return cIsHis;
    }

    m_isOnHisLand = m_transport.IsOnline() && IsOnHisLand(pMe, m_isOnHisLand);
    TESWeather* pReal = Cast<TESWeather>(TESForm::GetById(m_realWeather));
    const uint32_t cHis = m_isOnHisLand && (!pReal || pReal->IsCalm()) ? m_world.ctx().at<DragonbornService>().SkyOfHisLand() : 0;
    TESWeather* pWanted = cHis ? Cast<TESWeather>(TESForm::GetById(cHis)) : nullptr;
    if (!pWanted && cIsHis)
    {
        if (!pReal) // the save was made under his sky
        {
            apSky->ResetWeather();
            return true;
        }
        pWanted = pReal;
    }
    if (!pWanted || pWanted == pSeen)
    {
        m_isThroughADoor = false;
        return cIsHis;
    }
    if (!m_isThroughADoor && apSky->weatherPart < 1.f) // one change after the other, or the clouds would jump
        return cIsHis;

    const auto& party = m_world.GetPartyService();
    apSky->ChangeWeather(pWanted, party.IsInParty() && !party.IsLeader(), m_isThroughADoor);
    spdlog::info("{} {:X} after {:X}{}, the weather is really {:X}", pWanted == pReal ? "The sky as it is comes back:" : "The Dragonborn's sky over his land:", pWanted->formID, pSeen->formID, m_isThroughADoor ? " at once" : "", m_realWeather);
    m_isThroughADoor = false;
    return cIsHis || pWanted != pReal;
}

void WeatherService::ToggleGameWeatherSystem(bool aToggle) noexcept
{
    if (aToggle)
        Sky::Get()->ReleaseWeatherOverride();
    else
        m_transport.Send(RequestCurrentWeather());

    m_cachedWeatherId = 0;
}

void WeatherService::SetCachedWeather() noexcept
{
    if (m_cachedWeatherId == 0)
        return;

    TESWeather* pWeather = Cast<TESWeather>(TESForm::GetById(m_cachedWeatherId));

    if (!pWeather)
    {
        spdlog::error(__FUNCTION__ ": weather not found, form id: {:X}", m_cachedWeatherId);
        return;
    }

    Sky::Get()->ForceWeather(pWeather);
}
