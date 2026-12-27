#pragma once

#include <Structs/CityFloors.h>

#include <chrono>
#include <map>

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

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

  private:
    // Somebody another game runs, to put them back up from here
    void Ask(uint32_t aFormId) noexcept;

    using Clock = std::chrono::steady_clock;

    struct Fallen
    {
        float LastZ{};
        uint32_t Seen{};  // looks in a row at which they lay down there
        uint32_t Lifts{};
        Clock::time_point NextLift{};
    };

    World& m_world;
    CityFloors m_floors;
    std::map<uint32_t, Fallen> m_fallen;
    Clock::time_point m_nextLook{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
};