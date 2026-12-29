#pragma once

#include <chrono>
#include <string>
#include <unordered_map>
#include <vector>

struct Actor;
struct TESFaction;

// Things that move because an NPC wants them to: a cabbage that hops, an arrow that sings, a raven, a toy boat. And hands
// that stay blue from the dye. Every game shows them for itself, the server only says what and where (NpcTalkService::Gesture)
struct NpcShows
{
    // "fly <what> <flags or -> <sound, n and a pitch, or -> <shine> <burst> <scale> <hop> x,y,z,t;x,y,z,t;..."
    // "dye <rrggbb> <seconds>"
    // "fall <percent of the health> <seconds>": somebody walked into a cord. A rider goes down with the horse
    // "serves 1", "serves 0": a guard of the Dragonborn's town stands for its law, or for that of the old home again
    // False when it's none of them
    bool Start(Actor* apHost, const std::string& acWhat) noexcept;
    void Update() noexcept;
    void Clear() noexcept;

private:
    using Clock = std::chrono::steady_clock;

    struct Point
    {
        glm::vec3 At{};
        float When{}; // seconds after the start
    };

    struct Flight
    {
        uint32_t Base{};
        uint32_t Ref{};
        uint32_t Host{};
        std::string Flags{}; // y: turns where it goes, p: and points up and down as well, s: spins, b: rocks like a boat
        std::string Sound{};
        uint32_t Shine{}; // an effect shader
        uint32_t Burst{}; // an explosion at the end
        float Scale{1.f};
        float Hop{}; // how high it jumps between two points
        std::vector<Point> Path{};
        Clock::time_point Began{};
        Clock::time_point Next{};
        bool IsReady{};
    };

    struct Dyed
    {
        glm::vec3 Color{};
        glm::vec3 Own{}; // the color of their skin
        bool HasOwn{};
        Clock::time_point Until{};
    };

    struct Fallen
    {
        Clock::time_point Next{};
        Clock::time_point Until{}; // so long they are kept down
        uint32_t HorseId{};
        bool IsDown{};
        bool WasHelped{};
    };

    void Serve(Actor* apActor, bool aServes) noexcept;
    void Fall(Actor* apActor, uint32_t aPercent, uint32_t aSeconds) noexcept;
    void UpdateFallen() noexcept;
    bool Fly(Actor* apHost, const std::string& acWhat) noexcept;
    void Appear(Flight& aFlight) noexcept;
    static glm::vec3 PlaceAt(const Flight& acFlight, float aTime) noexcept;
    static void TakeAway(Flight& aFlight) noexcept;
    static void Whistle(Actor* apActor, int aPitch) noexcept;
    static void Paint(Actor* apActor, Dyed& aDyed, bool aIsOver) noexcept;

    std::vector<Flight> m_flights;
    std::unordered_map<uint32_t, Dyed> m_dyed; // by form id
    std::unordered_map<uint32_t, Fallen> m_fallen; // by form id
    std::unordered_map<uint32_t, TESFaction*> m_oldLaw; // of the guards of the Dragonborn's town, by form id
    Clock::time_point m_nextPaint{};
};
