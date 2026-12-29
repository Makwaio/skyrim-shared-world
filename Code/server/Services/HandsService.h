#pragma once

#include <Events/PacketEvent.h>

#include <chrono>
#include <vector>

struct World;
struct UpdateEvent;
struct RequestHands;

/**
 * @brief Who holds whose hand.
 *
 * Two players when one of them holds out a hand and the other one takes it, and whoever else decides to: the Dragonborn and
 * the NPCs say so themselves. It ends when one of them lets go, dies or is somewhere else.
 */
struct HandsService
{
    using Clock = std::chrono::steady_clock;

    HandsService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~HandsService() noexcept = default;

    TP_NOCOPYMOVE(HandsService);

    // aWho goes along with aWhom from now on, hand in hand. False: they aren't close enough, or have only just let go
    bool Take(entt::entity aWho, entt::entity aWhom) noexcept;
    // Whoever it was that aWho held, on either side
    void LetGo(entt::entity aWho) noexcept;
    [[nodiscard]] bool AreHolding(entt::entity aWho, entt::entity aWhom) const noexcept;
    [[nodiscard]] bool IsHolding(entt::entity aWho) const noexcept;

private:
    struct Pair
    {
        entt::entity Who{}, Whom{};
        bool IsLed{}, IsOffer{};
        Clock::time_point Began{}, ApartSince{};
    };
    struct Ended
    {
        entt::entity Who{}, Whom{};
        Clock::time_point At{};
    };

    void OnRequest(const PacketEvent<RequestHands>& acMessage) noexcept;
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void Begin(const Pair& acPair) noexcept;
    void Tell(uint8_t aWhat, entt::entity aWho, entt::entity aWhom) const noexcept;
    [[nodiscard]] bool AreClose(entt::entity aWho, entt::entity aWhom, float aHowFar) const noexcept;

    World& m_world;
    std::vector<Pair> m_pairs;
    std::vector<Ended> m_ended;
    Clock::time_point m_nextLook{};

    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_updateConnection;
};
