#pragma once

#include <Events/PacketEvent.h>
#include <Messages/RequestAround.h>
#include <Services/Around.h>
#include <Structs/GameId.h>

#include <map>
#include <string>
#include <unordered_map>

struct World;
struct Player;
struct UpdateEvent;
struct PlayerLeaveEvent;

/**
 * @brief Finds out when a game isn't like the others any more, and puts it right before the player notices.
 *
 * Every game says once a second how it sees the people around its player: who is there, alive or dead, where, and who runs them. That
 * is compared with what the server knows and with the game that runs them. Only the part that differs is repaired (see Around for
 * the rules). Everything it finds goes to world/differences.txt with what happened just before, so the cause can be found:
 * tools/around/causes.py counts them.
 */
struct AroundService
{
    AroundService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~AroundService() noexcept = default;

    TP_NOCOPYMOVE(AroundService);

    // The server window's /around: what was found so far, most frequent first. "now": what is wrong at the moment, "hangs":
    // where people walked on the spot. "repair", "reload" and "free" with "on" or "off"
    void Command(const std::string& acLine) noexcept;

  protected:
    void OnAround(const PacketEvent<RequestAround>& acMessage) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;

  private:
    using Seen = RequestAround::Seen;
    struct Report
    {
        Around::Time At{};
        GameId CellId{}, WorldSpaceId{};
        GridCellCoords Center{};
        std::unordered_map<uint32_t, Seen> People;
        GameId Weather{};
    };
    // Clock and weather of a game
    struct Off
    {
        uint32_t Looks{}, Tries{}; // how often in a row it was different, and how often it was told since
        Around::Time Since{};
        std::string Text;
    };
    // The last thing the server knew about somebody, to notice when it changes
    struct Known
    {
        uint32_t OwnerId{}, Epoch{};
        bool IsDead{};
        GameId Place{};
        glm::vec3 Position{};
        Around::Time Changed{}, Checked{};
    };
    struct Trouble
    {
        Around::Time Since{}, Reloaded{};
    };

    void WatchPeople(Around::Time aNow) noexcept;
    void Look(Player* apPlayer, const RequestAround& acMessage, const Report& acReport, Around::Time aNow) noexcept;
    void Mend(Player* apPlayer, entt::entity aEntity, const Around::Case& acCase, const Seen* apSeen) noexcept;
    void LastResort(Player* apPlayer, bool aIsInFight, Around::Time aNow) noexcept;
    void AddToFile(const char* acpName, std::string& aLines) const noexcept;
    void KeepHangs(const Player* apPlayer, const RequestAround& acMessage) noexcept;
    void KeepThings(const Player* apPlayer, const RequestAround& acMessage) noexcept;
    void LookUp(Player* apPlayer, const RequestAround& acMessage, Around::Time aNow) noexcept;
    [[nodiscard]] bool IsOff(Off& aOff, const char* acpWhat, const Player* apPlayer, bool aIsOff, const std::string& acText, Around::Time aNow) noexcept;
    void TellHangs(const Player* apPlayer) const noexcept;
    [[nodiscard]] std::string Describe(const Player* apPlayer, entt::entity aEntity, const Seen* apSeen) const noexcept;
    void Write(const Around::Case& acCase, const std::string& acEnd) noexcept;

    World& m_world;
    Around m_rules;
    std::unordered_map<uint32_t, Report> m_reports; // by player
    std::unordered_map<uint32_t, Known> m_known;    // by server id
    std::unordered_map<uint32_t, Trouble> m_trouble;
    std::unordered_map<uint32_t, std::pair<Off, Off>> m_sky; // clock and weather
    std::string m_lines, m_hangLines; // for the files
    struct Spot // where people hang, squares of 150 units
    {
        uint32_t Times{}, Stays{};
        std::string Text;
    };
    std::map<std::string, Spot> m_spots;
    Around::Time m_nextWatch{}, m_nextWrite{}, m_began{};

    entt::scoped_connection m_aroundConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_leaveConnection;
};
