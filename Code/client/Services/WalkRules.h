#pragma once
#include <cstdint>
#include <chrono>
#include <cmath>
#include <unordered_map>

/**
 * @brief Two rules for NPCs that are steered by hand. Knows nothing of the game, so it can be tested without it.
 */
namespace WalkRules
{
using Clock = std::chrono::steady_clock;

// Who may tell them where to go. While one of a higher rank does, the lower ones are not heard: no NPC has two bosses
enum Rank : uint8_t
{
    kRoutine = 20,  // work, shelter: what they do by themselves
    kPlain = 40,    // whoever says nothing else
    kTalked = 50,   // out of bed or at a spot for a player, money owed
    kBody = 60,     // something done to or with their body, something picked up
    kFolk = 65,     // townsfolk under a player's orders
    kSaid = 70,     // a plan or a lead a player asked for
    kOrder = 75,    // the follower's order
    kCaptive = 80,  // a captive behind their player
    kLaw = 90,      // an arrest
    kRope = 100,    // on the rope, and soldiers under battle orders
};

class Bosses
{
public:
    static constexpr std::chrono::milliseconds kHolds{800}; // orders come every quarter of a second

    // True: this one is to be carried out, and its sender is the boss from now
    bool Hears(uint32_t aWho, uint8_t aRank, Clock::time_point aNow) noexcept
    {
        if (m_bosses.size() > 512)
            std::erase_if(m_bosses, [&](const auto& acEntry) { return aNow - acEntry.second.Told > kHolds; });
        Boss& boss = m_bosses[aWho];
        if (aNow - boss.Told < kHolds && aRank < boss.Rank)
            return false;
        boss = {aRank, aNow};
        return true;
    }
    // The same order again between two looks: heard only while nobody of a higher rank has spoken
    [[nodiscard]] bool StillHears(uint32_t aWho, uint8_t aRank, Clock::time_point aNow) const noexcept
    {
        const auto it = m_bosses.find(aWho);
        return it == m_bosses.end() || aNow - it->second.Told >= kHolds || aRank >= it->second.Rank;
    }
    void Forget(uint32_t aWho) noexcept { m_bosses.erase(aWho); }

private:
    struct Boss
    {
        uint8_t Rank{};
        Clock::time_point Told{};
    };
    std::unordered_map<uint32_t, Boss> m_bosses;
};

// Somebody who moves, but gets no closer: back and forth at a corner, round a table, against a wall sideways.
// Standing still is seen elsewhere, this is for the rest
struct Progress
{
    static constexpr float kCloser = 120.f; // so much closer counts
    static constexpr std::chrono::seconds kPatience{14};

    float ToX{}, ToY{}, Best{};
    Clock::time_point Since{};

    // acFar: how far they still have to go to (aX, aY). True once in every kPatience without getting closer
    bool IsGettingNowhere(float aX, float aY, float acFar, Clock::time_point aNow, bool aStartsAnew) noexcept
    {
        // A new target, or one that walks off, starts over
        if (aStartsAnew || std::hypot(aX - ToX, aY - ToY) > 250.f || acFar < 180.f || acFar < Best - kCloser)
        {
            ToX = aX;
            ToY = aY;
            Best = acFar;
            Since = aNow;
            return false;
        }
        if (aNow - Since < kPatience)
            return false;
        Best = acFar;
        Since = aNow;
        return true;
    }
};
} // namespace WalkRules
