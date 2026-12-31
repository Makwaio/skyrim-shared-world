#pragma once

#include "Patrols.h"

#include <cstdint>
#include <list>
#include <vector>

/**
 * @brief The soldiers who wait outside of a city, a village or a camp until there are enough of them, as far as a player is close
 * enough to see any: nothing else, no world, no players' games, no clock of its own.
 *
 * War knows how many wait where, wherever nobody looks they're only that number. Around a player they come out of the doors of
 * BattleMuster, walk to where the others are and around that place. When an army leaves from there those who were seen walk off with it
 * until nobody looks any more: the army has them as a number already.
 */
struct Musters
{
    struct Crowd
    {
        uint32_t Id{}; // never one of War's armies or of a patrol
        uint8_t Side{};
        size_t Post{}; // of BattleMuster::All()
        std::optional<size_t> Goal; // they leave for there
        std::vector<uint8_t> Via;   // over these places first
        March Walk;
        double Alone{}; // seconds without any body or player

        // As for BattleRoad::Of
        [[nodiscard]] size_t GetFrom() const noexcept { return Goal ? BattleMuster::All()[Post].Hold : BattleRoad::kRounds + Post; }
        [[nodiscard]] size_t GetTo() const noexcept { return Goal.value_or(0); }
    };

    static constexpr uint32_t kFirstId = Patrols::kFirstId + Patrols::kMost;

    void SetRules(const March::Rules& acRules) noexcept { m_rules = acRules; }
    [[nodiscard]] std::list<Crowd>& All() noexcept { return m_crowds; }
    [[nodiscard]] const std::list<Crowd>& All() const noexcept { return m_crowds; }
    [[nodiscard]] Crowd* Find(uint32_t aId) noexcept;
    [[nodiscard]] const Crowd* Find(uint32_t aId) const noexcept { return const_cast<Musters*>(this)->Find(aId); }
    // Once a second, before they walk. acPlayers are outdoors in Skyrim
    void Tick(War& aWar, const std::vector<Battle::Spot>& acPlayers) noexcept;
    // They fight for their city now, whoever has a body does that by himself
    void Disband(size_t aPlace) noexcept;
    // Some of that army are in front of somebody already: those who came out of the barracks walk for it
    [[nodiscard]] bool WalksFor(const War::Army& acArmy) const noexcept;

  private:
    March::Rules m_rules;
    std::list<Crowd> m_crowds;
    std::mt19937 m_random{std::random_device{}()};
    uint32_t m_lastId{};
};
