#pragma once

#include <PlayerCharacter.h>

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;
struct NotifyBattle;

/**
 * @brief Dots on the game's own compass, drawn like its red ones for enemies (31/12/2026): other players blue, enemy soldiers in the color of
 * their side, and the men this player leads in a lighter shade of their own, with a hem.
 *
 * Where the compass is, how far it's turned and whether it shows at all is read from the game's HUD while that is being drawn, so the dots stay on
 * it whatever the size of the screen is, and go away with it.
 *
 * And a gold sign where a commander has sent this player. It stays at the end of the compass while they look somewhere else.
 */
struct CompassService
{
    CompassService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~CompassService() noexcept = default;

    TP_NOCOPYMOVE(CompassService);

    enum class Is : uint8_t
    {
        kFoe,
        kMine,
        kPlayer,
    };
    struct Mark
    {
        uint32_t FormId{}; // 0: somebody who isn't loaded here, only At is known
        Is What{};
        uint8_t Side{0xFF}; // see TerritorySides.h
        NiPoint3 At{};
    };

    // From the HUD itself, right after it was drawn
    void ReadCompass(void* apMovie) noexcept;

  protected:
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDraw() noexcept;
    void OnBattle(const NotifyBattle& acMessage) noexcept;

  private:
    using Clock = std::chrono::steady_clock;
    struct Dot
    {
        float Heading{}, Away{}; // in degrees from the north, and how far
        Is What{};
        uint8_t Side{0xFF};
        bool IsLoaded{};
    };
    struct Goal
    {
        NiPoint3 At{}; // on the map
        uint8_t Side{0xFF};
        std::string Says;
    };
    struct Sign
    {
        float Heading{}, Away{};
        uint8_t Side{0xFF};
        std::string Says; // empty while they fight
    };
    void DrawSigns() const noexcept;
    struct Compass // in pixels
    {
        float X{}, Y{}, Half{}; // its middle, and how far it goes to each side
        float Unit{};           // of the game's own stage
        float Turned{}, Shows{}; // degrees: where its middle points, and how much of the circle one half of it shows
        float Alpha{};
        Clock::time_point SeenAt{};
    };

    World& m_world;
    TransportService& m_transport;
    std::vector<Mark> m_marks;
    std::vector<Goal> m_goals;
    Clock::time_point m_nextLook{}, m_nextWord{};

    std::mutex m_drawLock;
    std::vector<Dot> m_dots;
    std::vector<Sign> m_signs;
    Compass m_compass;

    entt::scoped_connection m_updateConnection, m_drawConnection, m_battleConnection;
};
