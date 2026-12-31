#pragma once

#include <Messages/NotifyMapUpdate.h>
#include <PlayerCharacter.h>

#include <deque>
#include <mutex>
#include <optional>

struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;

/**
 * Shared world, the map: every location this player finds goes to the server and onto everyone's map (fast travel
 * included), and the other players' names are drawn on the world map.
 */
struct SharedMapService
{
    SharedMapService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~SharedMapService() noexcept = default;

    TP_NOCOPYMOVE(SharedMapService);

    // Players on the same land who aren't loaded in this game, moved to where they are seen from this player
    [[nodiscard]] std::vector<std::pair<NiPoint3, std::string>> ListFarPlayers() noexcept;
    // Where this player is on the map of Skyrim, in a room where they went in. Nothing on other maps
    [[nodiscard]] std::optional<NiPoint3> GetOwnSpot() noexcept;
    // A point of that map as seen from the land they stand on, a city can lie elsewhere than on the map. Nothing in a room or on other maps
    [[nodiscard]] std::optional<NiPoint3> FromMap(NiPoint3 aPoint) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnMapUpdate(const NotifyMapUpdate& acMessage) noexcept;
    void OnDraw() noexcept;

  private:
    struct Marker
    {
        uint32_t FormId{};
        uint8_t Known{}; // 0 not on the map, 1 shown, 2 fast travel
    };
    struct MapWorld
    {
        uint32_t FormId{};
        uint32_t ParentFormId{};
        float Scale{};
        NiPoint3 Offset{};
    };
    struct Spot
    {
        std::string Name;
        uint32_t MapWorldId{};
        NiPoint3 Position{};
        bool IsDragonborn{};
        bool IsDangerous{};
    };

    void BuildTables() noexcept;
    void ApplyLocations() noexcept;
    void UpdateOwnSpot() noexcept;

    World& m_world;
    TransportService& m_transport;

    bool m_tablesBuilt{false};
    Vector<Marker> m_markers;
    Vector<MapWorld> m_mapWorlds;
    std::deque<MapLocation> m_incoming;
    std::optional<std::chrono::steady_clock::time_point> m_playingSince;
    std::chrono::steady_clock::time_point m_lastPoll{};
    std::chrono::steady_clock::time_point m_lastSpot{};

    // Shared with the render thread
    std::mutex m_drawLock;
    Vector<Spot> m_players;
    uint32_t m_ownMapWorldId{};
    NiPoint3 m_ownSpot{}; // on that map
    bool m_mapLogged{false};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_mapConnection;
    entt::scoped_connection m_drawConnection;
};
