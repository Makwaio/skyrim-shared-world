#pragma once

#include <functional>

/**
 * Being a vampire or a werewolf is one player's own business: catching it, the hunger, what it can do, getting cured.
 *
 * The powers and the race are on the character already (SharedCharacter). This is the rest, which the game keeps in the
 * world: numbers, the memory of two scripts, a faction and the quest to get cured. It's stored with the character, and
 * put in place of what the world's last holder left there.
 */
namespace OwnNature
{
struct State
{
    bool IsKnown{}; // false for characters from before version 8
    int32_t VampireStatus{}; // 0, or how hungry: 1 to 4
    float LastFed{};         // game day
    float TurnsOn{};         // game day the disease turns into the real thing, 0 without it
    Vector<float> Values;    // in the order of kValues

    // Rising at Dawn, the way to a cure
    bool IsCureRunning{};
    bool IsCureCompleted{};
    uint16_t CureStage{};
    Vector<uint16_t> CureDone;
    Vector<std::pair<uint16_t, uint8_t>> CureObjectives; // index, state
};

[[nodiscard]] State Capture() noexcept;
// Once the character's own powers and race are on
// acIsWanted: which powers this player should have. The game takes a moment to give and take them, so what they have right now
// can still be what the last player to save the world had.
void Apply(const State& acState, const std::function<bool(uint32_t)>& acIsWanted) noexcept;
// Someone new, who is neither
[[nodiscard]] State MakeNone() noexcept;

// For the Dragonborn, in the bits of NotifyBlessing: vampire, werewolf, about to become a vampire
[[nodiscard]] uint8_t WhatAmI() noexcept;
void Heal(uint8_t aWhat) noexcept;

// Powers that come with it: never a reward for anyone else
[[nodiscard]] bool IsOwnPower(uint32_t aFormId) noexcept;

// A stage somebody else reached. A few turn whoever plays them into a vampire, in every game that runs them.
void OnRemoteStage(uint32_t aQuestFormId) noexcept;
void OnOwnStage(uint32_t aQuestFormId) noexcept;

void OnUpdate() noexcept;
void Reset() noexcept;
} // namespace OwnNature
