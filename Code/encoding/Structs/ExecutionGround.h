#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

/**
 * @brief Where somebody loses their head: the block and the places around it, one for each city of BattleGround and in its order.
 *
 * Picked on the walkable ground of Skyrim.esm and The Great Cities with Tools/executions/ground.py: flat, open, nothing in the
 * way. The same numbers count inside a closed city and outside it.
 */
struct ExecutionGround
{
    struct Point
    {
        int32_t X{}, Y{}, Z{};
    };
    struct Place
    {
        float X{}, Y{}, Z{}, Turn{};
    };
    // As the model of the block has them
    enum Mark : uint8_t
    {
        kVictim,
        kHeadsman,
        kWarden,
    };
    static constexpr size_t kOnlookers = 16, kInLine = 6;
    static constexpr uint8_t kInTheWay = 5; // of Before: right in front of the block

    Point Block;    // where whoever kneels stands first, the block itself is an arm's length ahead of that
    float Turn{};   // they look this way
    bool IsThere{}; // Skyrim or The Great Cities has put a block there already
    std::array<Point, kOnlookers> Onlookers; // the best places first
    std::array<Point, kInLine> Line;         // where those stand who are to die, the next one first

    [[nodiscard]] Place At(Mark aMark) const noexcept;
    [[nodiscard]] Place Middle() const noexcept; // where everybody looks
    [[nodiscard]] Place Before(size_t aIndex) const noexcept; // for those who don't just watch, facing the block
    [[nodiscard]] static std::span<const ExecutionGround> All() noexcept;
};
