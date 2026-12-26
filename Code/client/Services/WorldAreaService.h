#pragma once

#include <Structs/AreaChange.h>

#include <map>
#include <mutex>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyWorldAreas;

/**
 * Shared world, places: loose things someone knocked over or carried off, what a script made appear or disappear in a
 * dungeon, and which dungeons are cleared. Whoever is there reports it, the server keeps it, and this puts it in place for
 * the others, whenever they get there.
 */
struct WorldAreaService
{
    WorldAreaService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~WorldAreaService() noexcept = default;

    TP_NOCOPYMOVE(WorldAreaService);

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnAreas(const NotifyWorldAreas& acMessage) noexcept;

  private:
    using TimePoint = std::chrono::steady_clock::time_point;

    struct Wanted
    {
        AreaChange Change{};
        bool Applied{}; // since the place loaded
    };
    struct Seen
    {
        NiPoint3 Rest{}; // where it lay
        NiPoint3 Last{};
        TimePoint Quiet{}; // just put there: it may still roll
    };
    struct Switched
    {
        bool Hidden{};
        uint8_t Changes{};
    };
    struct Cell
    {
        TimePoint Since{};
        TimePoint LastScan{};
    };

    void Scan(uint32_t aTurn) noexcept;

    World& m_world;
    TransportService& m_transport;

    std::mutex m_lock; // Scan runs between two frames, the rest on the update thread
    std::map<std::pair<uint32_t, AreaChange::SlotType>, Wanted> m_wanted; // form id in this game
    std::map<uint32_t, Seen> m_seen;
    std::map<uint32_t, Switched> m_switched;
    std::map<uint32_t, Cell> m_cells;
    uint32_t m_location{};
    bool m_wasCleared{};
    uint32_t m_turn{};
    TimePoint m_lastScan{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_areasConnection;
};
