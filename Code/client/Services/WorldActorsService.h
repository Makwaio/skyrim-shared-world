#pragma once

#include <Messages/NotifyActorsKilled.h>
#include <Messages/NotifySpawnEnemies.h>
#include <Structs/Inventory.h>

#include <map>
#include <optional>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct ActorRemovedEvent;
struct NotifyTradeItem;
struct Actor;
struct TESNPC;

/**
 * Shared world, NPCs and players: whoever was killed before drops dead in this game too, the extra enemies the server
 * asks for are made here, and items go from one player to another (activate a player to give them something).
 */
struct WorldActorsService
{
    WorldActorsService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~WorldActorsService() noexcept = default;

    TP_NOCOPYMOVE(WorldActorsService);

    // What the server called this actor, when it's one of its extra enemies
    [[nodiscard]] GameId GetSpawnTag(uint32_t aFormId) const noexcept;
    // Where a guard of the slaves was put down, he stays there. Nothing for everybody else
    [[nodiscard]] std::optional<NiPoint3> GetPostOf(uint32_t aFormId) const noexcept;

    // Its body is on the way to another place and only out of sight for a moment
    [[nodiscard]] bool IsLaying(uint32_t aFormId) const noexcept;

    // The game's own gift menu, for another player's character
    void OpenGiveMenu(uint32_t aActorId) noexcept;
    // !gold 100, or !gold 100 name: the game's gift menu doesn't list gold
    void GiveGold(const std::string& acArguments) noexcept;
    // An item just went from this player into the local copy of another player
    void OnItemGiven(uint32_t aActorId, Inventory::Entry aItem) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnActorRemoved(const ActorRemovedEvent& acEvent) noexcept;
    void OnSpawnEnemies(const NotifySpawnEnemies& acMessage) noexcept;
    void OnActorsKilled(const NotifyActorsKilled& acMessage) noexcept;
    void OnTradeItem(const NotifyTradeItem& acMessage) noexcept;

  private:
    using TimePoint = std::chrono::steady_clock::time_point;

    struct PendingSpawn
    {
        NotifySpawnEnemies Message;
        TimePoint Since{};
        std::optional<TimePoint> FightingSince;
    };
    struct PendingKill
    {
        uint32_t FormId{};
        bool Strip{};
        TimePoint Since{};
        std::optional<Inventory> Body; // what was left on it
        std::optional<TimePoint> KilledAt;
        bool Revive{};
        bool IsSentHome{};
        bool IsHere{}; // they stand up where they lie
        TimePoint LastMove{};
    };

    // True when there's nothing left to wait for
    [[nodiscard]] bool IsNearPlayer(const NiPoint3& acPosition) const noexcept;
    bool TrySpawn(PendingSpawn& aPending, TimePoint aNow) noexcept;
    bool TryKill(PendingKill& aPending, TimePoint aNow) noexcept;
    void LookForGone(TimePoint aNow) noexcept;

    // A body that belongs somewhere else: carried away, or fallen where another game saw it
    struct Laying
    {
        uint32_t FormId{};
        uint32_t CellId{};
        uint32_t WorldId{};
        NiPoint3 Position{};
        TimePoint Since{};
        std::optional<TimePoint> MovedAt;
        uint32_t Moves{};
        bool IsDown{};
    };
    bool TryLay(Laying& aLaying, TimePoint aNow) noexcept;
    void Place(const NotifySpawnEnemies& acMessage, Actor* apNear, const NiPoint3* apPosition) noexcept;
    void PlaceHorse(Actor* apRider, Actor* apNear, const NiPoint3& acPosition) noexcept;

    // An extra enemy on its way from next to the player, where the game makes it, to where it belongs
    struct Placing
    {
        uint32_t FormId{};
        NiPoint3 Position{};
        TimePoint Since{};
        uint32_t Moves{1};
        bool Shown{};
    };
    bool TryPlace(Placing& aPlacing, TimePoint aNow) noexcept;

    World& m_world;
    TransportService& m_transport;
    Vector<Placing> m_placing;

    Vector<PendingSpawn> m_spawns;
    Vector<PendingKill> m_kills;
    Vector<Laying> m_laying;
    struct ToldPlace // where a body belongs, and how often this game was told so
    {
        NiPoint3 Position{};
        TimePoint Since{};
        uint32_t Times{};
    };
    std::map<uint32_t, ToldPlace> m_toldPlaces;
    std::map<uint32_t, bool> m_back; // brought back, not seen alive in this game yet: form id, only if the game cleared the body away
    TimePoint m_lastBack{};
    std::map<uint32_t, GameId> m_spawned; // form id in this game, tag
    std::map<uint32_t, NiPoint3> m_mineGuards; // where they stand
    TimePoint m_lastCheck{};
    TimePoint m_lastPlacing{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_removedConnection;
    entt::scoped_connection m_spawnConnection;
    entt::scoped_connection m_killedConnection;
    entt::scoped_connection m_tradeConnection;
};
