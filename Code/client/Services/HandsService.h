#pragma once

#include <chrono>
#include <vector>

struct World;
struct TransportService;
struct NotifyHands;
struct UpdateEvent;
struct DisconnectedEvent;
struct Actor;

/**
 * @brief Two who walk hand in hand.
 *
 * The server says who holds whose hand. Every game bends their arms to one place between them, right before a picture is
 * drawn and after the game has moved everybody, so whatever the rest of the body does stays as it is. Whoever is led is
 * kept beside the other one by the game that moves them.
 */
struct HandsService
{
    using Clock = std::chrono::steady_clock;

    HandsService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~HandsService() noexcept = default;

    TP_NOCOPYMOVE(HandsService);

    // Before a picture is drawn, every body stands where it stands in it
    void Bend() noexcept;
    // Both hands of somebody on something, and the whole of them moved by acShift. Right before a picture is drawn. aLeftAt keeps
    // where the body was left, so that nothing is done twice while the game stands still
    static void Hold(Actor* apActor, const glm::vec3& acLeft, const glm::vec3& acRight, const glm::vec3& acShift, float aHow, std::array<float, 3>& aLeftAt) noexcept;
    // Somebody on a ladder: where the hands take hold of it, where the ankles are, and which way it goes up
    static void Climb(Actor* apActor, const glm::vec3& acLeft, const glm::vec3& acRight, const glm::vec3& acLeftFoot, const glm::vec3& acRightFoot, const glm::vec3& acAhead, float aHow, std::array<float, 3>& aLeftAt) noexcept;
    // Somebody moves them already, by the hand of somebody else
    [[nodiscard]] bool IsLed(uint32_t aFormId) const noexcept;

private:
    struct Pair
    {
        uint32_t Who{}, Whom{};           // server ids
        uint32_t WhoId{}, WhomId{};       // the same two in this game, 0 while they aren't in it
        bool IsLed{};                     // Who goes where Whom goes
        bool IsOver{};                    // let go, only the arms still have to come down
        bool IsOffer{};                   // Who holds out a hand, Whom hasn't taken it
        bool IsOnRight{};                 // Whom walks to the right of Who
        bool HasSide{};
        float Holds{};                    // 0 to 1, how far the hands have come together
        std::array<float, 9> Bent[2]{};   // how the two upper arms were left: still the same means that nothing has moved since
        Clock::time_point Began{}, Hindered{}, NextStep{};
    };

    void OnHands(const NotifyHands& acMessage) noexcept;
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;

    void UpdateKey() noexcept;
    void HoldOut() noexcept;
    void Lead(Pair& aPair, Actor* apWho, Actor* apWhom) noexcept;
    void LetGo(uint32_t aServerId) const noexcept;
    void BendPair(Pair& aPair, float aDelta) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::vector<Pair> m_pairs;
    Clock::time_point m_lastBend{}, m_nextLook{}, m_nextOffer{};
    bool m_isKeyDown{};

    entt::scoped_connection m_handsConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
};
