#pragma once

#include <array>
#include <cstdint>

/**
 * @brief What can come off somebody who is killed with a blade or an axe.
 *
 * Shared by the server, which picks, and the games, which show it.
 */
namespace GoreCut
{
enum Part : uint8_t
{
    kHead,
    kLeftArm,
    kRightArm,
    kLeftForearm,
    kRightForearm,
    kLeftLeg,
    kRightLeg,
    kLeftShin,
    kRightShin,
    kHalf, // everything below the waist
    kPartMax
};

enum Weapon : uint8_t
{
    kNoBlade,
    kDagger,
    kSword,
    kAxe,
    kGreatsword,
    kBattleaxe,
    kCleaver, // the godswords and the dragon two-hander: cut right through
    kWeaponMax
};

constexpr uint8_t kThroat = 255; // as the height of a blow: a cut to the throat, only the head comes off

constexpr uint16_t Bit(uint8_t aPart) noexcept
{
    return static_cast<uint16_t>(1u << aPart);
}
constexpr uint16_t kAllParts = (1u << kPartMax) - 1;

// What is gone from the body once this part is, itself included
constexpr std::array<uint16_t, kPartMax> kGoesAlong{
    Bit(kHead),
    Bit(kLeftArm) | Bit(kLeftForearm),
    Bit(kRightArm) | Bit(kRightForearm),
    Bit(kLeftForearm),
    Bit(kRightForearm),
    Bit(kLeftLeg) | Bit(kLeftShin),
    Bit(kRightLeg) | Bit(kRightShin),
    Bit(kLeftShin),
    Bit(kRightShin),
    Bit(kHalf) | Bit(kLeftLeg) | Bit(kRightLeg) | Bit(kLeftShin) | Bit(kRightShin),
};

constexpr const char* kNames[kPartMax]{"head", "left arm", "right arm", "left forearm", "right forearm", "left leg", "right leg", "left shin", "right shin", "lower half"};
} // namespace GoreCut
