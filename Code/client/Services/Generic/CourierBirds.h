#pragma once

#include <glm/glm.hpp>

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

struct NotifyBattle;
struct ProjectileLaunchedEvent;
struct TransportService;
struct TESObjectREFR;

/**
 * @brief The birds that commanders send to their rulers, in the world: a small hawk with a scroll in its claws takes off, flies over the land and
 * comes down where the ruler sits. The server says where from and where to, every game flies it by itself, and only close to its player there is
 * anything of it. An arrow of this player that hits it is told to the server, and it falls from the sky in everybody's game.
 * The bird has no physics (with them the game crashed when one appeared): whether a shot hits it is worked out from the way the shot takes.
 */
struct CourierBirds final
{
    explicit CourierBirds(TransportService& aTransport) noexcept;
    ~CourierBirds() noexcept;
    TP_NOCOPYMOVE(CourierBirds);

    void Hear(const NotifyBattle& acMessage) noexcept;
    void Update() noexcept;
    void Clear() noexcept;
    // Something was shot in this game, an arrow or a spell
    void Shot(const ProjectileLaunchedEvent& acEvent) noexcept;
    // Test only: "bird" lets one fly from in front of the player to the east for 40 seconds, "birds" says where they are, "shoot" brings the first one down
    bool Test(const std::string& acWhat) noexcept;

  private:
    using Clock = std::chrono::steady_clock;
    struct Bird
    {
        glm::vec3 From{}, To{};
        float All{};               // seconds
        Clock::time_point Began{}; // so much of it is over
        uint32_t Ref{};            // its body here
        float Height{};            // over the land of this player, while it's close
        Clock::time_point Heard{}, Next{}, Told{}, HitAt{}; // HitAt: when a shot that's on its way gets there
        bool IsDead{}, IsOver{}, IsTest{};
    };
    struct Flying
    {
        glm::vec3 From{};
        float Heading{}, Pitch{}, Power{};
        bool IsArrow{};
    };

    // So many seconds after the shot it gets to the bird, or less than 0
    [[nodiscard]] static float Meets(const Flying& acShot, const Bird& acBird, float aTime, float& aNearest) noexcept;
    [[nodiscard]] static glm::vec3 PlaceAt(const Bird& acBird, float aTime, float aGround) noexcept;
    TESObjectREFR* Appear(const glm::vec3& acAt) noexcept;
    void Fall(Bird& aBird) noexcept;

    TransportService& m_transport;
    std::map<uint32_t, Bird> m_birds; // by the number the server gave them
    std::vector<std::pair<uint32_t, Clock::time_point>> m_fallen; // what lies on the ground, and since when
    std::mutex m_shotLock; // the game tells of shots whenever it likes
    std::vector<Flying> m_shots;
};
