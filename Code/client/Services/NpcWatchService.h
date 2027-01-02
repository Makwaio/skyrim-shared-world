#pragma once

#include <PlayerCharacter.h>

#include <array>
#include <chrono>
#include <map>
#include <set>
#include <string>
#include <unordered_map>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct HitEvent;
struct Actor;

/**
 * @brief Sees when somebody does what no living person would do, and puts it right without anybody asking for it (2/1/2027).
 *
 * Twice a second, and only for those this game runs: they slide, walk on the spot, have two bosses, forgot where they were going, fight
 * their own side, stand around with a weapon out, chase somebody for ever, or let themselves be hit. Every catch is one line in the log,
 * "Watch: <form id> <rule> <what was done>". The same repair comes at most once a minute for one of them, and after three that didn't
 * help it gives up. Everything goes through the handlers that are there already, and nobody is set down anywhere from here.
 */
struct NpcWatchService
{
    NpcWatchService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~NpcWatchService() noexcept = default;

    TP_NOCOPYMOVE(NpcWatchService);

    // One line in the log, at most once a minute for the same person and rule
    static void Tell(uint32_t aFormId, int aRule, const std::string& acWhat) noexcept;
    // "fake <rule> <npc>": as if it had gone wrong, "state <npc>": what is known about them, "on", "off"
    void Test(const std::string& acWhat) noexcept;

private:
    using Clock = std::chrono::steady_clock;
    static constexpr int kRules = 10;

    struct Try // of one rule
    {
        Clock::time_point Caught{}, Done{};
        int Count{};
        bool HasGivenUp{};
    };
    struct Seen
    {
        Clock::time_point At{};
        std::array<Try, kRules + 1> Tries{};
        std::set<int> Fakes;
        NiPoint3 Last{};  // where they were at the last look
        NiPoint3 Slid{};  // and at the beginning of this second
        Clock::time_point SlidAt{};
        NiPoint3 Stood{}; // since when they haven't got on
        Clock::time_point StoodAt{};
        int Bosses{};     // looks in a row with two of them
        bool HadGoal{}, IsPaused{}, WasFight{}; // on the way somewhere, and something came in between
        Clock::time_point PauseEnd{};
        NiPoint3 PauseAt{};
        Clock::time_point DrawnSince{};
        float PostBest{};
        Clock::time_point PostSince{};
        uint32_t HitBy{};
        Clock::time_point HitAt{}, FoughtAt{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnHit(const HitEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    void Look(Actor* apActor, Seen& aSeen, Clock::time_point aNow) noexcept;
    // Whether this one is to be repaired now
    bool Catches(uint32_t aFormId, Seen& aSeen, int aRule, Clock::time_point aNow) noexcept;
    void LookAtCrowds(Clock::time_point aNow) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::unordered_map<uint32_t, Seen> m_seen; // by form id
    Clock::time_point m_next{};
    bool m_isOn{true};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_hitConnection;
    entt::scoped_connection m_disconnectedConnection;
};
