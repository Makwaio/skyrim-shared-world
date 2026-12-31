#pragma once

#include <Events/PacketEvent.h>
#include <Services/Squads.h>

#include <chrono>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct World;
struct Player;
struct UpdateEvent;
struct PlayerLeaveEvent;
struct PlayerEnterWorldEvent;

/**
 * @brief The men each player leads (see Squads): takes what the players tell them, lets every game know, and forgets the dead.
 */
struct SquadService
{
    using Clock = std::chrono::steady_clock;

    SquadService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~SquadService() noexcept = default;

    TP_NOCOPYMOVE(SquadService);

    // Soldiers who came to join this player
    void Take(Player& aPlayer, const std::vector<uint32_t>& acMen) noexcept;

    // One who came after his player, back into the platoon and back to what he was told
    void Send(uint32_t aLeader, const std::vector<uint32_t>& acMen, const SquadStep& acStep) noexcept; // one job for these of theirs
    void Rejoin(Player& aPlayer, uint32_t aMan, const std::optional<SquadStep>& acStep) noexcept;
    // One who couldn't go along: not with his player until he has caught up
    void Strand(uint32_t aLeader, uint32_t aMan) noexcept;
    // How many this player leads right now
    [[nodiscard]] size_t CountOf(const Player& acPlayer) const noexcept;
    [[nodiscard]] const Squads& GetSquads() const noexcept { return m_squads; }
    // Who and what they do, for the server's window
    [[nodiscard]] std::string Report() const noexcept;

    // For the helper that hears the players (npchelper.py): who leads how many, whose man somebody is ("led:Name" for their traits,
    // the helper lets those only answer), and a line of it. "wheelsay", number, @login, a sentence in the words of the wheel: what
    // that player said in words of their own. Their game carries it out like anything they say themselves
    void Report(std::multimap<std::string, std::string>& aFacts) const noexcept;
    [[nodiscard]] std::string TraitOf(uint32_t aMan) const noexcept;
    bool Hear(const std::vector<std::string>& acLine) noexcept;

private:
    void OnRequest(const PacketEvent<RequestSquad>& acMessage) noexcept;
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;
    void OnPlayerEnterWorld(const PlayerEnterWorldEvent& acEvent) noexcept;
    void Tell(uint32_t aLeader) const noexcept;
    void Say(Player& aPlayer, const std::string& acText) const noexcept;

    World& m_world;
    Squads m_squads;
    Clock::time_point m_nextLook{};
    std::map<uint32_t, Clock::time_point> m_orderedAt;
    std::set<std::string> m_said; // numbers of the helper's sentences
    std::optional<Clock::time_point> m_tellsAllAt; // somebody came in and knows nothing of them yet

    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_leaveConnection;
    entt::scoped_connection m_enterConnection;
};
