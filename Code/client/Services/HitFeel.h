#pragma once

#include <cstdint>
#include <vector>

struct Actor;

// Blows with weight: the blade stops for a moment where it strikes, the eyes and the shoulders go with the swing, whoever is
// struck bends away from the blow. Only how it looks in this game. Damage, reach and the length of a swing stay as they are
namespace HitFeel
{
// A blow the game has just worked out. Any thread
void OnBlow(Actor* apVictim, const void* apHit, bool aWasDead) noexcept;
// Right before a picture is drawn, after the game has moved everybody
void Draw() noexcept;
// A hand or a foot that has to get to somebody's body. The animation brings it close, this carries it the rest of the way, as
// tall as both of them are and wherever they stand
struct Touch
{
    uint32_t Who{}, Whom{}; // form ids
    uint8_t Limb{};         // 0 the right hand, 1 the left one, 2 the right foot, 3 the left one, 4 and 5 the elbows, 6 and 7 the knees, 9 only says where
    enum Kind : uint8_t
    {
        kHead,
        kChest,
        kBelly,
        kThigh, // the nearer leg
        kShin,
        kNeckHold, // both hands behind the neck of somebody who faces them
        kThroat,   // the right arm round the throat, from behind
        kWrist,     // round the wrist on the same side of them
        kWristOver, // the other one, of somebody who faces them
        kWrists,    // where both lie together
    } At{};
    float How{};            // 0 to 1
    float Most{};           // whatever is further off than that is left alone
    float Long{};           // from the wrist or the ankle to what strikes, 0 as usual
    float Side{}, Up{}, Hard{}; // how it sends them: to the left of whoever strikes, up under the chin, how hard. Hard 0: as any blow
};
// These, until it's called again. Main thread
void Reach(std::vector<Touch> aTouches) noexcept;
// Whose feet stay where they stand while a movement carries the body along, and step when it is too far. Until 0.35 s after the last call. Main thread
void Stand(const std::vector<uint32_t>& acWho) noexcept;
// Somebody who was felled gets up quicker than the game has it, this once. Main thread
void Rise(uint32_t aWho) noexcept;
// Who stands like a wrestler: hips low, chest ahead, both hands open before them. Softly in and out, until it is called again. Main thread
void Crouch(const std::vector<uint32_t>& acWho) noexcept;
// The own eyes and arms lean as long as a movement wants it (a crouch, a lunge): degrees down and over to the right, units ahead and
// up. It gets there softly and stays until it's called again, all zero ends it. Ends by itself after 1.2 s. Main thread
void Lean(float aDown, float aRight, float aAhead, float aUp) noexcept;
// How far somebody's movement is behind the clock because of the short stops at their blows, in seconds. It is made up for soon
float Behind(uint32_t aWho) noexcept;
// For tests, in the log: every blow and how it was shown
void Tell(bool aOn) noexcept;
} // namespace HitFeel
