#pragma once

#include <Structs/CityFloors.h>

#include <chrono>
#include <map>
#include <set>

struct World;
struct UpdateEvent;
struct DisconnectedEvent;

/**
 * @brief Puts people of the open cities who fell through their floor while the game was loading back on it (see CityFloors).
 * Each game does it for the ones it runs, the others see them move.
 */
struct CityFloorService
{
    CityFloorService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~CityFloorService() noexcept = default;

    TP_NOCOPYMOVE(CityFloorService);

    // Stands below a street that isn't loaded, until it is
    [[nodiscard]] static bool IsWaiting(uint32_t aFormId) noexcept { return s_waiting.count(aFormId); }

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

  private:
    // Somebody another game runs, to put them back up from here
    void Ask(uint32_t aFormId) noexcept;
    // Whoever isn't in there anymore walks on
    void KeepWaiting(const std::set<uint32_t>& acWho) noexcept;

    using Clock = std::chrono::steady_clock;

    struct Fallen
    {
        float LastZ{};
        uint32_t Seen{};  // looks in a row at which they lay down there
        uint32_t Lifts{};
        uint32_t Below{}; // looks in a row at which they were below it, also while they walk there
        uint32_t RimLifts{}; // two map squares away from the player
        Clock::time_point NextLift{};
    };

    World& m_world;
    CityFloors m_floors;
    std::map<uint32_t, Fallen> m_fallen;
    static inline std::set<uint32_t> s_waiting; // below a street that isn't loaded
    Clock::time_point m_nextLook{};
    Clock::time_point m_rimSince{}; // since when the squares around the player are the same
    int32_t m_centerX{};
    int32_t m_centerY{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
};