#pragma once

#include <cstddef>
#include <cstdint>

struct BattleRoad;

/**
 * @brief Where a prisoner cart is and who sits where on it, from nothing but how far it has come on its road.
 *
 * Every game works this out for itself from the same numbers, so there is nothing in it that could be somewhere else for
 * somebody else. No weight, no wheels on the ground: the game's own cart is thrown about by its physics, in each game differently.
 */
struct PrisonerCart
{
    struct Pose
    {
        float X{}, Y{}, Z{};
        float Pitch{}, Turn{}; // radians, as the game has them: up is negative, 0 is north, to the right is more
    };

    enum Seat : uint8_t
    {
        kPrisonerA, // the four of the ride to Helgen
        kPrisonerB,
        kPrisonerC,
        kPrisonerD,
        kFloor,
        kDriver,
        kSeats,
        kNoSeat = 0xFF,
    };
    static constexpr uint8_t kPrisoners = kDriver; // seats for them

    static constexpr double kHalfBase = 107.;   // from the middle to each axle, as the model has them
    static constexpr double kHorseAhead = 300.; // from the middle to the horse, on the road and not straight ahead
    static constexpr float kWalks = 125.f;      // a second. A horse at a walk, and guards can keep up

    static constexpr float kTurns = 0.9f;      // radians a second, the cart
    static constexpr float kHorseTurns = 2.f;  // and the horse
    static constexpr float kSteepest = 0.5f;

    [[nodiscard]] static Pose On(const BattleRoad& acRoad, double aWay) noexcept;
    [[nodiscard]] static Pose HorseOn(const BattleRoad& acRoad, double aWay) noexcept;
    // A place on the cart, seen from its middle: to the right, ahead, up
    [[nodiscard]] static Pose Beside(const Pose& acCart, float aRight, float aAhead, float aUp, float aTurn) noexcept;

    // Of a side's cart until it's there, from what the server said last and how long ago that was
    [[nodiscard]] static double WayAfter(double aWay, float aSpeed, double aSeconds, double aLength) noexcept;
    // The road has corners sharper than any cart takes: it comes about no faster than this, from how it stood a picture ago
    [[nodiscard]] static Pose Ease(const Pose& acWas, const Pose& acRoad, float aMost) noexcept;
    // One picture further. Small differences are made up for on the way and nobody sees them, for large ones it's put there
    [[nodiscard]] static double Follow(double aShown, double aReal, float aSpeed, double aSeconds) noexcept;
};
