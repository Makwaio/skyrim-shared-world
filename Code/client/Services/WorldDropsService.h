#pragma once

#include <Structs/WorldDrop.h>

#include <map>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyWorldDrops;
struct ActivateEvent;
struct Actor;
struct TESObjectREFR;
struct TESBoundObject;
struct ExtraDataList;

/**
 * Shared world, things on the ground: what a player drops, or an enemy loses when it dies, lies there in every game, and
 * whoever picks it up takes it from all of them. The server keeps the list, this puts it in place as places load.
 */
struct WorldDropsService
{
    WorldDropsService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~WorldDropsService() noexcept = default;

    TP_NOCOPYMOVE(WorldDropsService);

    // From the hooks, on any thread
    static bool IsSharing() noexcept;
    static void Dropped(Actor* apActor, Inventory::Entry aItem, TESObjectREFR* apObject) noexcept;

    // For a list of what this game knows
    void Describe(std::string& aOut) const noexcept;
    // The number of a thing on the ground is the same in every game. 0 when it isn't one of them, or not here
    [[nodiscard]] uint32_t NumberOf(uint32_t aRefId) const noexcept;
    [[nodiscard]] uint32_t RefOf(uint32_t aNumber) const noexcept;
    // Somebody this game runs has just taken it. Without that, a thing seen for only a moment would be put down once more.
    void OnTakenByNpc(uint32_t aRefId) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnActivate(const ActivateEvent& acEvent) noexcept;
    void OnDrops(const NotifyWorldDrops& acMessage) noexcept;

  private:
    using TimePoint = std::chrono::steady_clock::time_point;

    struct Thing
    {
        WorldDrop Drop{};
        uint32_t RefId{};  // in this game, 0 when it isn't there (yet)
        bool MayExist{};   // look for it before making one: it can be in the world save
        bool Placing{};
        bool Used{};       // the player just reached for it
        TimePoint Seen{};  // since when the place is loaded
    };

    void Send(const WorldDrop& acDrop) noexcept;
    void TakeAway(uint32_t aRefId) noexcept;
    static uint32_t Place(const WorldDrop& acDrop, bool aMayExist, const Vector<uint32_t>& acTaken) noexcept;

    World& m_world;
    TransportService& m_transport;

    std::map<uint32_t, Thing> m_things;                                          // by the number of the drop
    std::map<uint32_t, std::pair<Inventory::Entry, TimePoint>> m_pickedUp;       // until the server had time to object
    TimePoint m_lastCheck{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_dropsConnection;
    entt::scoped_connection m_activateConnection;
};
