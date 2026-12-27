#pragma once

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct HitEvent;
struct Actor;

/**
 * @brief Every player answers for their own crimes, and nobody for somebody else's.
 *
 * A game knows the bounty, the shape and the enemies of its own player only. So whoever is after a player is run by that
 * player's game: it asks the server for the guards and townspeople around who want something from them, and the game's own
 * rules do the rest, on every screen. In the other games they leave everybody else alone.
 *
 * While this game stands still, whoever has no business with this player goes on in the game of somebody close by.
 */
struct OwnCrimesService
{
    OwnCrimesService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~OwnCrimesService() noexcept = default;

    TP_NOCOPYMOVE(OwnCrimesService);

    // On any thread: a fight with another player that this game's NPC shouldn't start
    [[nodiscard]] static bool IsNoneOfTheirBusiness(Actor* apActor, Actor* apTarget) noexcept;

    // On any thread: a hit on this player by somebody who is after another one
    [[nodiscard]] static bool IsMeantForSomeoneElse(Actor* apHitter) noexcept;

    // An NPC decided to fight a player, whatever the law says
    void OnProvoked(uint32_t aFormId, uint32_t aPlayerFormId) noexcept;
    void OnPeace(uint32_t aFormId) noexcept;
    // A guard comes to question this player: from this game, for as long as it keeps saying so
    void OnQuestioned(uint32_t aFormId) noexcept;
    // Someone this player hired, and who it's about: both from this game, or they can't touch each other
    void OnHired(uint32_t aFormId) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnHit(const HitEvent& acEvent) noexcept;

  private:
    using Clock = std::chrono::steady_clock;

    struct Victim
    {
        int Hits{};
        Clock::time_point LastHit{};
        bool HasReacted{};
    };

    // Asks for an NPC, or says it's still needed. False when it asked not long ago.
    bool Claim(uint32_t aFormId) noexcept;
    void ReportPause() noexcept;
    [[nodiscard]] Vector<uint32_t> FindIdle() const noexcept;
    [[nodiscard]] bool IsOnlyMyFight(Actor* apActor, float aDistance) const noexcept;
    void LeaveOthersAlone(Actor* apActor) noexcept;

    World& m_world;
    TransportService& m_transport;

    std::unordered_map<uint32_t, Victim> m_victims;                         // by form id
    std::unordered_map<uint32_t, Clock::time_point> m_claimed;              // by form id
    std::unordered_map<uint32_t, std::pair<uint32_t, Clock::time_point>> m_provoked; // by form id: which player, until when
    std::pair<uint32_t, Clock::time_point> m_questioner{};
    std::unordered_map<uint32_t, Clock::time_point> m_hired; // by form id, until when
    Clock::time_point m_nextCheck{};
    Clock::time_point m_beastUntil{};
    std::unordered_set<uint32_t> m_business;        // form ids: after this player or wanted by this player, as of the last look around
    std::optional<Clock::time_point> m_pausedSince; // how long this game has been standing still
    Clock::time_point m_nextPauseReport{};
    bool m_isPauseKnown{}; // the server has heard of it
    Vector<uint32_t> m_idle{}; // and was told about these, server ids

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_hitConnection;
};
