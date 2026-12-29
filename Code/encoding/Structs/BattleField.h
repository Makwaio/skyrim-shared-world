#pragma once

#include "BattleGround.h"

#include <cstddef>
#include <span>

/**
 * @brief Open, flat and dry land next to the roads, where two armies who meet fight it out.
 *
 * Measured from the game's own heights (npc-ideas-chatgpt/next/war-barracks.md, 12), the ones first that most roads pass.
 */
struct BattleField
{
    const char* cpName{}; // what's close to it
    BattleGround::Point Middle;

    [[nodiscard]] static std::span<const BattleField> All() noexcept;
    // The closest one, and how far that is
    [[nodiscard]] static size_t Nearest(double aX, double aY, double* apAway = nullptr) noexcept;
};
