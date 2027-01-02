#pragma once

#include <Structs/PrisonerCart.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

/**
 * @brief Who has bound hands, who has them, and what they were told last. Nothing else: no world and no bodies, those are in
 * ShackleService. People are numbers the server gave them, 0 is nobody.
 *
 * Captives (of the war) says whose prisoner somebody is and what becomes of them. This here is only the rope.
 */
struct Shackles
{
    enum class How : uint8_t
    {
        kStays,
        kFollows, // whoever holds the rope
        kSits,
        kKneels,
        kGetsIn, // on the way to a cart
        kRides,  // sits in it
        kMax,
    };
    static constexpr uint8_t kNoSide = 0xFF;
    static constexpr size_t kMostBehind = 10; // follow the same one: two carts full

    struct Rules
    {
        double PlayerFreeAfter{300.}; // seconds. A bound player works the rope loose by then, whoever holds them
        double GetsInWithin{25.};     // seconds, or they're put on their seat
        double PlayerKeptFor{900.};   // a side's own men hold them longer, but not for good either
    };
    struct Bond
    {
        uint32_t Who{};
        uint32_t By{};           // the player who holds the rope, 0 when it's a side's own men
        uint8_t Side{kNoSide};
        How Now{};
        uint32_t Cart{};
        uint8_t Seat{PrisonerCart::kNoSeat};
        bool IsPlayer{}, IsLent{}; // lent: somebody else moves them, see ShackleService::Hand
        double Since{}, NowSince{}; // seconds
    };
    struct End
    {
        uint32_t Who{}, By{}; // by whom, 0 when nobody did it
    };

    void SetRules(const Rules& acRules) noexcept { m_rules = acRules; }
    [[nodiscard]] const std::vector<Bond>& All() const noexcept { return m_all; }
    [[nodiscard]] const Bond* Find(uint32_t aWho) const noexcept;

    bool Bind(uint32_t aWho, uint32_t aBy, uint8_t aSide, bool aIsPlayer) noexcept;
    bool Untie(uint32_t aWho, uint32_t aBy) noexcept;
    // An order of whoever holds the rope, or of a side with aBy 0. Not into a cart, that's GetIn
    bool Tell(uint32_t aWho, uint32_t aBy, How aHow) noexcept;
    // Gives them a seat. No value when there is none left. aHasGuests: seats somebody has who isn't bound
    std::optional<uint8_t> GetIn(uint32_t aWho, uint32_t aBy, uint32_t aCart, const std::array<bool, PrisonerCart::kSeats>& acTaken = {}) noexcept;
    bool IsIn(uint32_t aWho) noexcept; // their game says they sit
    // Everybody gets off, and stays there or follows whoever still has the rope
    void Empty(uint32_t aCart) noexcept;
    bool Lend(uint32_t aWho, bool aIsLent) noexcept;
    // The time they're kept starts anew: they are on their way somewhere, nobody works a rope loose on a carriage that's still coming
    void Keep(uint32_t aWho) noexcept
    {
        if (Bond* pBond = Get(aWho))
            pBond->Since = 0.;
    }
    // Whoever takes over, by a purchase for example
    bool Pass(uint32_t aWho, uint32_t aBy, uint8_t aSide) noexcept;
    void Gone(uint32_t aWho) noexcept; // dead, or left the game. A holder who is gone lets go of the rope, the hands stay bound
    void Tick(double aSeconds) noexcept;

    [[nodiscard]] size_t CountBehind(uint32_t aBy) const noexcept;
    [[nodiscard]] std::vector<End> TakeEnded() noexcept { return std::exchange(m_ended, {}); }
    // Whether anything is different since the last time this was asked
    [[nodiscard]] bool TakeChanged() noexcept { return std::exchange(m_hasChanged, false); }

    // Whether somebody stands behind somebody else, close enough for their hands. Angles as the game has them
    [[nodiscard]] static bool IsBehind(float aX, float aY, float aZ, float aHisX, float aHisY, float aHisZ, float aHisTurn, float aReach) noexcept;

  private:
    Bond* Get(uint32_t aWho) noexcept;
    void Set(Bond& aBond, How aHow) noexcept;
    void Drop(size_t aIndex, uint32_t aBy) noexcept;

    Rules m_rules;
    std::vector<Bond> m_all;
    std::vector<End> m_ended;
    bool m_hasChanged{};
};
