#pragma once

#include <Events/PacketEvent.h>
#include <Structs/SpecialMoves.h>

struct NotifySpecial;
struct Player;
struct PlayerLeaveEvent;
struct RequestSpecial;
struct UpdateEvent;
struct World;

/**
 * @brief The special attacks of the relics: who has how much energy, and what a blow does besides the damage.
 *
 * The game of whoever strikes deals the damage to NPCs, the game of whoever is struck if that's a player. Either tells what
 * the blow did, and the freezing, the broken armor, the healing and the blood mark come from here, for everybody the same.
 */
struct SpecialAttackService
{
    SpecialAttackService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~SpecialAttackService() noexcept = default;

    TP_NOCOPYMOVE(SpecialAttackService);

private:
    using Clock = std::chrono::steady_clock;

    struct Energy
    {
        float Left{100.f};
        Clock::time_point At{Clock::now()};
    };

    struct Attack
    {
        uint8_t Move;
        Clock::time_point Until;
        uint32_t Strikes; // that may still be told
    };

    struct Mark
    {
        entt::entity By, Target;
        uint32_t Amount;
        Clock::time_point At;
        bool IsTaken; // the blood, whoever dealt it may still tell how much it was
    };

    void OnRequest(const PacketEvent<RequestSpecial>& acMessage) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnLeave(const PlayerLeaveEvent& acEvent) noexcept;

    float& EnergyOf(const Player& acPlayer) noexcept;
    void TellEnergy(const Player& acPlayer) noexcept;
    void Start(Player& aPlayer, entt::entity aBody, uint8_t aMove) noexcept;
    // What a blow does besides the damage
    void Follow(entt::entity aBy, entt::entity aTarget, uint8_t aMove, uint8_t aBlow, uint32_t aAmount) noexcept;
    void Heal(entt::entity aBy, uint8_t aMove, uint32_t aHealth, uint32_t aMagicka) const noexcept;
    void Freeze(entt::entity aBy, entt::entity aTarget, uint8_t aMove) noexcept;
    [[nodiscard]] std::optional<float> Between(entt::entity aOne, entt::entity aOther) const noexcept;
    void Tell(const NotifySpecial& acMessage, entt::entity aWhere, const Player* apNot = nullptr) const noexcept;

    World& m_world;
    std::unordered_map<std::string, Energy> m_energy; // by name, or leaving and coming back would fill it up
    std::unordered_map<uint32_t, Attack> m_attacks;   // by player, the last one of each
    std::unordered_map<entt::entity, Clock::time_point> m_thawed; // from when on they can be frozen again
    std::vector<Mark> m_marks;
    std::unordered_map<entt::entity, Clock::time_point> m_zapped; // from when on their sword's lightning is passed on again
    std::unordered_map<entt::entity, std::pair<Clock::time_point, uint32_t>> m_knocks; // of the last second

    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_leaveConnection;
};
