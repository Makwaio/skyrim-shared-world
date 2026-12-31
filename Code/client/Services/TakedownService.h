#pragma once

struct Actor;
struct DisconnectedEvent;
struct NotifyTakedown;
struct TransportService;
struct UpdateEvent;
struct World;

/**
 * @brief How a thief takes a guard out: from behind, a stab, down on the ground, on top of them and stabbed until they are dead.
 *
 * For whoever leads the thieves: ask CanTakeDown, then Start, in the game that owns the thief, once. Everything after that goes by itself:
 * the dagger, the last steps, the server, every other game, and the end, which always comes (TakedownEndedEvent).
 * Its animations are our own (TgFstSlay and TgFstSlain), the server's setting is Gameplay:bTakedowns.
 */
struct TakedownService
{
    TakedownService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~TakedownService() noexcept = default;

    TP_NOCOPYMOVE(TakedownService);

    // Both the size of a person and on their feet, near enough, and the victim doesn't see it coming. Never a child
    [[nodiscard]] bool CanTakeDown(const Actor* apWho, const Actor* apVictim) const noexcept;
    // True: it begins, and TakedownEndedEvent comes in any case
    bool Start(Actor* apWho, Actor* apVictim) noexcept;
    // From the front, in an open fight: takes hold of them and throws them, with BrawlMove::kHipLeft or kHipRight
    bool Grab(Actor* apWho, Actor* apVictim) noexcept;
    // For tests: this one fights as the thieves do
    void MakeFighter(uint32_t aId) noexcept { m_fighters[aId] = {Clock::now(), true}; }
    // On any thread. In a takedown on either side: no orders for them, and where they are comes from here
    [[nodiscard]] static bool IsBusy(const Actor* apActor) noexcept;
    // Where a blow arrives, a HitData: how much a stab does. True: it is one of ours
    static bool Weigh(const Actor* apVictim, void* apHit) noexcept;
    // This player lies under a thief and hits a button
    void Shake() noexcept;

private:
    using Clock = std::chrono::steady_clock;

    // The last steps, only in the thief's own game
    struct Sneaking
    {
        uint32_t By, Victim;
        Clock::time_point Since;
        float Slope;
        bool HasAsked{};
        Clock::time_point AskedAt{};
        uint8_t How{}; // as in RequestTakedown
    };

    struct Takedown
    {
        uint32_t By, Victim;
        Clock::time_point Since;
        NiPoint3 At;
        float Yaw, Slope;
        float VictimYaw;     // before it began
        uint8_t Stabs{};     // so many are done
        uint8_t Heard{};     // of the other sounds
        bool HasKilled{};
        bool IsOver{};       // the thief is off them again
        float Shaken{};
        uint8_t How{};       // as in RequestTakedown
        uint8_t Did{};       // of a throw: 1 holds, 2 throws, 3 has landed them
        float ShovedAt{};    // when the victim got loose
    };

    // A thief in an open fight
    struct Fighter
    {
        Clock::time_point Next;
        bool IsTest{};
    };

    [[nodiscard]] bool IsInReach(Actor* apWho, Actor* apVictim) const noexcept;
    void Approach(Actor* apWho, Actor* apVictim, uint8_t aHow) noexcept;
    void WatchFighters() noexcept;
    bool WatchThrow(Takedown& aOne) noexcept; // false: it's over
    void Perform(uint8_t aKind, uint8_t aMove, const Actor* apBy, const Actor* apVictim, uint32_t aAmount = 0) noexcept; // here, as if another player did it

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnNotify(const NotifyTakedown& acMessage) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    void WatchSneaking() noexcept;
    bool Watch(Takedown& aOne) noexcept; // false: it's over
    void Stab(Takedown& aOne) noexcept;
    void End(const Takedown& acOne, bool aIsThrownOff) noexcept;
    void Fail(size_t aSneaking) noexcept;
    void Send(uint8_t aKind, const Actor* apBy, const Actor* apVictim, bool aIsDead = false) noexcept;
    static void Mark(uint32_t aId, bool aIsBusy) noexcept;

    World& m_world;
    entt::dispatcher& m_dispatcher;
    TransportService& m_transport;
    std::vector<Sneaking> m_sneaking;
    std::vector<Takedown> m_takedowns;
    std::unordered_map<uint32_t, Fighter> m_fighters;
    Clock::time_point m_lastFrame{}, m_nextHello{}, m_nextFight{};
    bool m_isOn{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_notifyConnection;
    entt::scoped_connection m_disconnectedConnection;
};
