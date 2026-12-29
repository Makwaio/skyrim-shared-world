#pragma once

#include <chrono>
#include <cstdint>
#include <unordered_map>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyAround;
struct Actor;

/**
 * @brief Tells the server once a second how this game sees everybody around the player, and puts right what the server finds wrong
 * with that (see AroundService on the server).
 */
struct AroundService
{
    AroundService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~AroundService() noexcept = default;

    TP_NOCOPYMOVE(AroundService);

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNotifyAround(const NotifyAround& acMessage) noexcept;

  private:
    using Clock = std::chrono::steady_clock;

    // The same number for the same clothes in every game. Only looked at every few seconds
    uint16_t ClothesOf(const Actor* apActor, Clock::time_point aNow) noexcept;

    struct Clothes
    {
        uint16_t Number{};
        Clock::time_point At{};
    };

    World& m_world;
    TransportService& m_transport;
    std::unordered_map<uint32_t, Clothes> m_clothes; // by form id
    Clock::time_point m_next{}, m_from{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_aroundConnection;
};
