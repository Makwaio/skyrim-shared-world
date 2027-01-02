#pragma once

#include <chrono>
#include <unordered_map>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct Actor;
struct NiPoint3;

/**
 * @brief People and enemies who dodge a blow, jump at whoever they fight, and take the bow from far away and the blade up close.
 *
 * The game that runs somebody decides it. A jump and the blow in the air go to the others like every other move of theirs, a dodge
 * goes through CombatMovesService.
 */
struct NpcMovesService
{
    NpcMovesService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~NpcMovesService() noexcept = default;

    TP_NOCOPYMOVE(NpcMovesService);

    // A jump towards acTo, aFar along the ground: for whoever the game can't walk off a rock
    bool HopOff(Actor* apActor, const NiPoint3& acTo, float aFar, float aHigh = 0.f) noexcept; // aHigh 0: as high as a player
    // Now, whatever the dice say. For tests
    void TestJump(uint32_t aFormId, bool aFlips) noexcept;
    void TestDodge(uint32_t aFormId, uint8_t aWay) noexcept;
    // Writes down every second what the game has to choose from for them. 0 for nobody
    static void TestArms(uint32_t aFormId) noexcept;

private:
    using Clock = std::chrono::steady_clock;

    struct Fighter
    {
        uint32_t Id{}; // the server's
        Clock::time_point Seen{};
        Clock::time_point NextDodge{};
        Clock::time_point NextJump{};
        Clock::time_point JumpedAt{}; // not zero while they are in the middle of it
        Clock::time_point NextLanding{}, LandsUntil{};
        bool HasStruck{};
        bool WantsFlip{}, HasFlipped{}; // in this jump
        int32_t Holds{-1}; // see NameOfArms
        std::chrono::steady_clock::time_point NextLook{};
        bool IsInReach{}; // the dice are thrown once each time they come within reach
        bool IsInFlipReach{}; // the same from farther away
    };

    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;

    void ThinkOfDodge(Actor* apActor, Fighter& aFighter, const Actor* apAttacker, Clock::time_point aNow) noexcept;
    void ThinkOfJump(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;
    bool Dodge(Actor* apActor, Fighter& aFighter, uint8_t aWay, Clock::time_point aNow) noexcept;
    bool Jump(Actor* apActor, Fighter& aFighter, const Actor* apTarget, bool aFlips, Clock::time_point aNow) noexcept;
    // In the air: the blow comes with it
    void LookAtArms(Actor* apActor, Fighter& aFighter, std::chrono::steady_clock::time_point aNow) noexcept;
    void Fly(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;
    void Land(Actor* apActor, Fighter& aFighter, Clock::time_point aNow) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::unordered_map<uint32_t, Fighter> m_fighters; // by form
    std::unordered_map<uint32_t, uint32_t> m_swings;  // how far everybody's swing was the last time, by form
    Clock::time_point m_nextStep{};
    Clock::time_point m_nextHeal{};
    void HealTheIdle(uint32_t aPercent) noexcept;
    std::unordered_map<uint32_t, Clock::time_point> m_hops; // by form, since when. They are told when they're down (HopOff)
    Clock::time_point m_nextJump{}; // for all of them, so that a big battle doesn't hop
    Clock::time_point m_nextFlip{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
};
