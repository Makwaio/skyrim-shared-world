#pragma once

#include <array>
#include <cstdint>
#include <iterator>

// The special attacks of the weapons in TogetherRelics.esp, the same for the game and the server. The order is that of the
// weapons there (0x810 and up), Ice Barrage follows as the only spell.
struct SpecialMove
{
    enum Kind : uint8_t
    {
        kJudgement, // Armadyl godsword: a much harder blow
        kWarstrike, // Bandos godsword: breaks the armor of whoever it meets
        kHealing,   // Saradomin godsword: gives health and magicka back
        kIceCleave, // Zamorak godsword: freezes
        kSacrifice, // Ancient godsword: a mark that takes blood unless its bearer gets away
        kPowerstab, // dragon two-handed sword: everybody around
        kSmash,     // dragon maul: breaks armor even more
        kQuickSmash, // granite maul: at once
        kSliceAndDice, // dragon claws: four blows
        kDragonArrows, // dark bow: the next shot, two dragons
        kIceBarrage,
        kSever,       // dragon scimitar (TogetherRuneDragon.esp): no guard, no ward
        kFists,       // bare hands (BrawlService): eight blows, the last one throws them up
        kWheelAir,    // any two-hander out of a jump: the weapon drawn back over the head, held there while they fly
        kWheelLand,   // and all the way round, down into the ground
        kLash,        // abyssal whip: takes stamina and gives it to whoever strikes
        kMax
    };

    struct Blow
    {
        float At; // seconds from the start of the movement
        float Damage; // of a normal blow with that weapon
        bool IsLeft;
        // A blow that bursts: everybody within Area of a spot Ahead of whoever strikes. With Cone (radians to each side) it fans out from them instead
        float Area{}, Ahead{}, Cone{};
    };

    const char* cpName;
    const char* cpEvent; // of the behavior files, null for the bow
    uint8_t Cost;        // of 100
    float Seconds;       // how long it takes
    uint8_t Blows;
    std::array<Blow, 4> Hits;
    float Reach;    // from the middle of whoever strikes to the skin of whoever is struck
    uint8_t Most;   // that one blow meets
    uint8_t Breaks; // so many percent more damage for a while
};

constexpr std::array<SpecialMove, SpecialMove::kMax> kSpecialMoves{{
    // the cut, then the landing and the two booms that roll after it
    {"The Judgement", "TgSpec01", 50, 2.3f, 4, {{{0.66f, 1.375f, false}, {1.50f, 0.2f, false, 200.f, 40.f}, {1.72f, 0.12f, false, 230.f, 40.f}, {1.86f, 0.15f, false, 260.f, 40.f}}}, 190.f, 1, 0},
    {"Warstrike", "TgSpec02", 50, 1.8f, 2, {{{0.80f, 1.21f, false}, {1.06f, 0.5f, false, 330.f, 60.f}}}, 190.f, 1, 25}, // the blow, and the shockwave
    {"Healing Blade", "TgSpec03", 50, 1.8f, 2, {{{0.57f, 1.1f, false}, {1.15f, 0.3f, false, 250.f, 60.f}}}, 190.f, 1, 0}, // the cut, and the bolt into the blade
    {"Ice Cleave", "TgSpec04", 50, 1.8f, 2, {{{0.62f, 1.1f, false}, {1.22f, 0.35f, false, 170.f, 80.f}}}, 190.f, 1, 0},    // the cut, and the ice bursting
    {"Blood Sacrifice", "TgSpec05", 50, 1.8f, 3, {{{0.60f, 1.1f, false}, {0.74f, 0.2f, false}, {1.10f, 0.3f, false}}}, 190.f, 1, 0}, // in, turned, torn out
    // a fan of 90 degrees, a foot beyond the blade's reach, driven home three times
    {"Powerstab", "TgSpec06", 60, 1.9f, 3, {{{0.58f, 1.f, false, 235.f, 0.f, 0.7854f}, {0.84f, 0.3f, false, 235.f, 0.f, 0.7854f}, {1.22f, 0.25f, false, 235.f, 0.f, 0.7854f}}}, 235.f, 14, 0},
    // the maul strikes once, then the ground bursts (30/12)
    {"Smash", "TgSpec07", 50, 2.2f, 2, {{{0.80f, 1.2f, false, 170.f, 100.f}, {1.20f, 1.25f, false, 290.f, 111.f}}}, 190.f, 1, 30},
    {"Quick Smash", "TgSpec08", 50, 1.0f, 2, {{{0.23f, 1.f, false}, {0.48f, 0.35f, false, 130.f, 70.f}}}, 180.f, 1, 0}, // there, and down
    {"Slice and Dice", "TgSpec09", 50, 1.8f, 4, {{{0.20f, 1.3f, false}, {0.44f, 0.65f, true}, {0.70f, 0.35f, false}, {1.04f, 0.35f, true}}}, 150.f, 1, 0},
    {"Descent of Dragons", nullptr, 55, 0.f, 0, {}, 0.f, 0, 0},
    {"Ice Barrage", "TgSpec10", 0, 1.6f, 1, {{{0.90f, 0.f, false}}}, 200.f, 9, 0},
    {"Sever", "TgSpec09", 55, 0.6f, 1, {{{0.20f, 1.25f, false}}}, 175.f, 1, 0}, // the first cut of the claws' movement, then out of it
    {"Flurry of Fists", nullptr, 50, 2.1f, 0, {}, 0.f, 0, 0},
    {"Leap", "TgWheelAir", 0, 3.0f, 0, {}, 0.f, 0, 0},
    {"Ground Slam", "TgWheelLand", 0, 1.6f, 2, {{{0.20f, 1.5f, false, 160.f, 90.f}, {0.60f, 0.5f, false, 270.f, 97.f}}}, 190.f, 1, 0}, // paid with stamina
    {"Energy Drain", "TgSpec09", 50, 0.6f, 1, {{{0.20f, 1.25f, false}}}, 230.f, 1, 0}, // as the scimitar's cut, from farther away
}};

constexpr uint8_t kMostArea = 10;      // that a bursting blow meets
constexpr uint32_t kDrainedStamina = 60; // that a lash of the whip takes
constexpr uint32_t kSeveredMs = 5000; // so long whoever is severed cannot raise a guard
constexpr uint32_t kBloodMarkMs = 4800; // from the blow to the moment the mark takes its blood
constexpr float kBloodMarkFar = 640.f;  // so far from whoever struck, nothing happens
