#pragma once

#include <Messages/NotifyRuins.h>

#include <chrono>
#include <map>
#include <mutex>
#include <vector>

struct World;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct ProjectileLaunchedEvent;
struct NotifyRuins;
struct Building;
struct Actor;
struct ImguiService;

/**
 * @brief Shows the houses and walls the way the server says they stand: whole, burning, burnt, ruined, being built again (see Building).
 *
 * Everything for that is in TogetherRuins.esp and switched off there. This switches it on and the house of the game off, wherever the land is
 * loaded, and says it again when it loads the next time. Nobody stays in a wall that was just put up.
 */
struct RuinService
{
    RuinService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~RuinService() noexcept = default;

    TP_NOCOPYMOVE(RuinService);

    // For "@ruins" in the test commands
    [[nodiscard]] std::string Describe() noexcept;

  private:
    using Clock = std::chrono::steady_clock;

    struct Shown
    {
        uint8_t Look{}, Fire{};
        bool Smokes{}, IsWorkedOn{};
        bool operator==(const Shown&) const noexcept = default;
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnRuins(const NotifyRuins& acMessage) noexcept;
    void OnLaunched(const ProjectileLaunchedEvent& acEvent) noexcept;

    void OnDraw() noexcept;
    // A swing of this player's that meets a house or a wall
    void Strike() noexcept;
    // The house the player just struck: its health is shown
    void Struck(size_t aBuilding) noexcept;

    // Between two frames
    void Look() noexcept;
    // How many things it switched. aLeft: so many it may
    uint32_t Show(const Building& acBuilding, const Shown& acShown, bool& aIsThere, uint32_t aLeft) noexcept;
    void ClearOut(const Building& acBuilding) noexcept;
    void Burn(const Building& acBuilding, uint8_t aFire) noexcept;
    void TellRain(const Building& acBuilding) noexcept;
    [[nodiscard]] uint32_t IdOf(const char* acpPlugin, uint32_t aId) noexcept;

    World& m_world;
    TransportService& m_transport;
    std::mutex m_lock;
    std::map<size_t, Shown> m_wanted; // the others are whole
    std::map<size_t, Shown> m_done;   // since its land loaded
    std::map<std::string, uint32_t> m_files; // the first number of each of them in this game
    size_t m_turn{};
    uint32_t m_swing{};
    size_t m_barOf{static_cast<size_t>(-1)};
    int m_barHealth{-1};
    Clock::time_point m_barUntil{};
    bool m_isOnline{}, m_isMissing{};
    Clock::time_point m_next{}, m_nextRain{}, m_nextHit{};

    entt::scoped_connection m_updateConnection, m_disconnectedConnection, m_ruinsConnection, m_launchedConnection, m_drawConnection;
};
