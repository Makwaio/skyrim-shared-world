#pragma once

#include <array>
#include <cstdint>

// The bare-hand martial arts, the same for the game and the server. The order is that of the states in the behavior files
// (361 and up, see the patch tgfst). The times belong to the animations, which are our own.
struct BrawlMove
{
    enum Kind : uint8_t
    {
        kJab, kCross, kElbow, kHook, kBackfist, kUpper, kRound, kBlows, kBurst, kFront, kSpin, kFly, kTornado, kSomersault, kSweep, kKnee, kHeel, kSide, kSuperman, kSlam, kPalm, kStomp,
        kGrab, kHold, kHoldKnee, kButt, kThrow, kTakedown, kTackle, kMount, kPoundRight, kPoundLeft, kRise, kChoke, kSuplex,
        // What is done to somebody who is held
        kHeld, kKneed, kButted, kThrown, kTaken, kChoked, kSuplexed,
        kSoar,        // out of a second jump, all the way to somebody
        kSlay, kSlain, // a thief takes somebody down from behind, see TakedownService
        kStabRight, kStabLeft, // on top of somebody with a dagger in that hand
        kSweepSlam, kPileDriver, // out of a hold from the front
        kSwept, kPiled,          // and what is done to whoever is held
        kElbowDrop,              // out of the air onto somebody who lies
        kUnderBack, kUnderFront, kStruckBack, kStruckFront, // an NPC somebody sits on, on their back or their front
        kBuckBack, kBuckFront, kTossedBack, kTossedFront,   // they throw them off, and whoever sat there flies
        kLowKick, kRoundLeft,
        kPushOff, kPushedOff, // whoever is held shoves whoever holds them away
        kFreed, kJolted,      // a blow of somebody else breaks the hold
        kGroin, kPress, kMonkey, kHipLeft, kHipRight, kSnap, // out of a hold from the front
        kGroined, kPressed, kMonkeyed, kHippedLeft, kHippedRight, kSnapped,
        kBehead, kBeheaded, // the last cut on top of somebody
        kPounce,            // out of a dash with blades
        kTie, kTiedBack, kTiedFront, // the hands of whoever one sits on
        kYieldBack, kYieldFront,     // they gave up. Said as a movement of whoever sits there, it is theirs
        kFelledBack, kFelledFront,   // leapt onto: down on their back or their face, to where they lie then
        kBind, kBound, kBindLow, kBoundLow, // the hands of somebody who stands or kneels, from behind
        kForearm, kForearmLeft, kChop, kEuro, kBoot, kKneeLift, kLariat, kDropkick, kLegDrop, // the other style
        kMax,
        kNone = 0xFF
    };

    // What a blow does beyond its harm
    enum Effect : uint8_t
    {
        kNothing,
        kFlinch,     // a small stagger
        kReel,       // a big one
        kShove,      // back, away from whoever strikes
        kBreakGuard, // reels, and can't block for a moment
        kDown,       // off their feet
        kLaunch,     // off their feet and up
        kHurled,     // out of a throw, to the left of whoever throws
        kDropped,    // lies where they are
        kPinned,     // stays down
        kHurledOn,   // out of a throw: ahead, back over whoever throws, or to their right
        kHurledBack,
        kHurledRight,
        kPlays, // Move is theirs: they are tied, or an NPC ties somebody
        kEffectMax
    };

    const char* cpEvent;
    float Seconds;               // how long it takes
    float Next;                  // from here on the next one may follow
    uint8_t Blows;
    std::array<float, 8> At;     // when each of them lands
    float Damage;                // each, of a plain punch
    float Reach;                 // from the middle of whoever strikes to the skin of whoever is struck
    float Step;                  // how far it carries them towards somebody
    float Stamina;
    Effect Does;                 // the last blow
    uint8_t Most;                // that one blow meets
    bool IsSeen;                 // there are arms for one's own eyes, the others need the view from outside
    bool IsLeft;
    uint8_t Victim;              // what whoever is held does meanwhile
};

constexpr std::array<BrawlMove, BrawlMove::kMax> kBrawlMoves{{
    {"TgFstJab", 0.40f, 0.22f, 1, {0.14f}, 0.6f, 105.f, 60.f, 2.f, BrawlMove::kNothing, 1, true, true, BrawlMove::kNone},
    {"TgFstCross", 0.47f, 0.26f, 1, {0.16f}, 0.9f, 110.f, 70.f, 3.f, BrawlMove::kFlinch, 1, true, false, BrawlMove::kNone},
    {"TgFstElbow", 0.47f, 0.29f, 1, {0.16f}, 1.f, 85.f, 60.f, 4.f, BrawlMove::kFlinch, 1, true, true, BrawlMove::kNone},
    {"TgFstHook", 0.50f, 0.29f, 1, {0.18f}, 1.1f, 95.f, 60.f, 5.f, BrawlMove::kFlinch, 1, true, true, BrawlMove::kNone},
    {"TgFstBackfist", 0.73f, 0.48f, 1, {0.33f}, 1.4f, 105.f, 70.f, 7.f, BrawlMove::kReel, 2, false, false, BrawlMove::kNone},
    {"TgFstUpper", 0.73f, 0.44f, 1, {0.28f}, 1.7f, 95.f, 60.f, 8.f, BrawlMove::kReel, 1, true, false, BrawlMove::kNone},
    {"TgFstRound", 0.83f, 0.62f, 1, {0.36f}, 1.8f, 120.f, 115.f, 9.f, BrawlMove::kReel, 2, true, true, BrawlMove::kNone},
    {"TgFstBlows", 0.97f, 0.75f, 4, {0.17f, 0.31f, 0.44f, 0.64f}, 0.55f, 90.f, 85.f, 9.f, BrawlMove::kReel, 1, true, false, BrawlMove::kNone},
    {"TgFstBurst", 1.60f, 1.31f, 8, {0.18f, 0.27f, 0.37f, 0.46f, 0.55f, 0.64f, 0.73f, 1.10f}, 0.6f, 110.f, 130.f, 0.f, BrawlMove::kLaunch, 2, true, false, BrawlMove::kNone},
    {"TgFstFront", 0.83f, 0.56f, 1, {0.28f}, 1.3f, 120.f, 105.f, 7.f, BrawlMove::kShove, 1, true, false, BrawlMove::kNone},
    {"TgFstSpin", 0.93f, 0.75f, 1, {0.42f}, 2.1f, 125.f, 115.f, 12.f, BrawlMove::kDown, 3, false, false, BrawlMove::kNone},
    {"TgFstFly", 0.97f, 0.66f, 1, {0.40f}, 2.3f, 130.f, 160.f, 13.f, BrawlMove::kDown, 3, false, false, BrawlMove::kNone},
    {"TgFstTornado", 1.03f, 0.74f, 1, {0.52f}, 2.5f, 130.f, 130.f, 14.f, BrawlMove::kDown, 3, false, false, BrawlMove::kNone},
    {"TgFstSomersault", 1.10f, 0.88f, 1, {0.28f}, 2.f, 105.f, 50.f, 13.f, BrawlMove::kLaunch, 1, false, false, BrawlMove::kNone},
    {"TgFstSweep", 0.83f, 0.61f, 1, {0.33f}, 0.9f, 120.f, 50.f, 9.f, BrawlMove::kDown, 3, false, false, BrawlMove::kNone},
    {"TgFstKnee", 0.77f, 0.50f, 1, {0.30f}, 1.7f, 100.f, 140.f, 8.f, BrawlMove::kReel, 1, true, false, BrawlMove::kNone},
    {"TgFstHeel", 0.93f, 0.67f, 1, {0.42f}, 2.4f, 110.f, 110.f, 12.f, BrawlMove::kDown, 1, true, false, BrawlMove::kNone},
    {"TgFstSide", 0.87f, 0.57f, 1, {0.31f}, 2.1f, 130.f, 190.f, 10.f, BrawlMove::kDown, 1, true, false, BrawlMove::kNone},
    {"TgFstSuperman", 0.80f, 0.51f, 1, {0.29f}, 2.1f, 125.f, 190.f, 10.f, BrawlMove::kReel, 1, true, false, BrawlMove::kNone},
    {"TgFstSlam", 0.67f, 0.42f, 1, {0.22f}, 1.4f, 95.f, 170.f, 10.f, BrawlMove::kDown, 2, true, false, BrawlMove::kNone},
    {"TgFstPalm", 0.83f, 0.53f, 1, {0.30f}, 1.5f, 105.f, 100.f, 11.f, BrawlMove::kBreakGuard, 2, true, false, BrawlMove::kNone},
    {"TgFstStomp", 0.67f, 0.45f, 1, {0.26f}, 1.9f, 90.f, 170.f, 7.f, BrawlMove::kNothing, 1, true, false, BrawlMove::kNone},
    {"TgFstGrab", 0.50f, 0.30f, 1, {0.20f}, 0.f, 95.f, 170.f, 5.f, BrawlMove::kNothing, 1, false, false, BrawlMove::kNone},
    {"TgFstHold", 1.6f, 0.f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kHeld},
    {"TgFstHoldKnee", 0.63f, 0.43f, 1, {0.26f}, 1.1f, 0.f, 0.f, 4.f, BrawlMove::kNothing, 1, false, false, BrawlMove::kKneed},
    {"TgFstButt", 0.63f, 0.47f, 1, {0.28f}, 1.2f, 0.f, 0.f, 4.f, BrawlMove::kNothing, 1, false, false, BrawlMove::kButted},
    {"TgFstThrow", 1.45f, 1.10f, 1, {1.07f}, 2.5f, 0.f, 0.f, 9.f, BrawlMove::kHurled, 1, false, false, BrawlMove::kThrown},
    {"TgFstTakedown", 1.2f, 1.04f, 1, {0.73f}, 3.f, 0.f, 0.f, 11.f, BrawlMove::kDropped, 1, false, false, BrawlMove::kTaken},
    {"TgFstTackle", 0.73f, 0.56f, 1, {0.32f}, 1.2f, 110.f, 200.f, 10.f, BrawlMove::kDropped, 1, false, false, BrawlMove::kNone},
    {"TgFstMount", 1.4f, 0.f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone},
    {"TgFstPoundRight", 0.47f, 0.29f, 1, {0.18f}, 1.4f, 0.f, 0.f, 4.f, BrawlMove::kPinned, 1, false, false, BrawlMove::kNone},
    {"TgFstPoundLeft", 0.47f, 0.29f, 1, {0.18f}, 1.4f, 0.f, 0.f, 4.f, BrawlMove::kPinned, 1, false, true, BrawlMove::kNone},
    {"TgFstRise", 0.67f, 0.52f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone},
    {"TgFstChoke", 1.6f, 0.f, 0, {}, 0.7f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kChoked},
    {"TgFstSuplex", 1.47f, 1.34f, 1, {0.97f}, 4.2f, 0.f, 0.f, 14.f, BrawlMove::kDropped, 1, false, false, BrawlMove::kSuplexed},
    {"TgFstHeld", 1.6f}, {"TgFstKneed", 0.63f}, {"TgFstButted", 0.63f}, {"TgFstThrown", 1.45f}, {"TgFstTaken", 1.2f}, {"TgFstChoked", 1.6f}, {"TgFstSuplexed", 1.4f},
    {"TgFstSoar", 1.40f, 1.12f, 1, {0.24f}, 2.8f, 110.f, 0.f, 14.f, BrawlMove::kLaunch, 2, false, true, BrawlMove::kNone},
    {"TgFstSlay", 5.2f}, {"TgFstSlain", 5.2f},
    {"TgFstStabRight", 0.48f, 0.32f, 1, {0.17f}, 1.6f, 0.f, 0.f, 4.f, BrawlMove::kPinned, 1, false, false, BrawlMove::kNone}, // of the weapon's own blow
    {"TgFstStabLeft", 0.48f, 0.32f, 1, {0.17f}, 1.6f, 0.f, 0.f, 4.f, BrawlMove::kPinned, 1, false, true, BrawlMove::kNone},
    {"TgFstSweepSlam", 3.0f, 2.6f, 2, {1.46f, 2.50f}, 4.4f, 0.f, 0.f, 13.f, BrawlMove::kDropped, 1, false, false, BrawlMove::kSwept},
    {"TgFstPileDriver", 3.27f, 2.85f, 2, {1.62f, 2.45f}, 5.4f, 0.f, 0.f, 16.f, BrawlMove::kDropped, 1, false, false, BrawlMove::kPiled},
    {"TgFstSwept", 2.9f}, {"TgFstPiled", 3.1f},
    {"TgFstElbowDrop", 2.50f, 2.05f, 1, {0.74f}, 3.8f, 150.f, 0.f, 12.f, BrawlMove::kNothing, 1, false, false, BrawlMove::kNone},
    {"TgFstUnderBack", 1.4f}, {"TgFstUnderFront", 1.4f}, {"TgFstStruckBack", 0.47f}, {"TgFstStruckFront", 0.47f}, {"TgFstBuckBack", 2.0f}, {"TgFstBuckFront", 1.33f},
    {"TgFstTossedBack", 2.33f, 2.0f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone},
    {"TgFstTossedFront", 2.33f, 2.0f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone},
    {"TgFstLowKick", 0.63f, 0.46f, 1, {0.24f}, 1.2f, 115.f, 70.f, 6.f, BrawlMove::kFlinch, 1, true, false, BrawlMove::kNone},
    {"TgFstRoundLeft", 0.83f, 0.62f, 1, {0.36f}, 1.8f, 120.f, 115.f, 9.f, BrawlMove::kReel, 2, true, true, BrawlMove::kNone},
    {"TgFstPushOff", 1.0f, 0.8f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone},
    {"TgFstPushedOff", 1.13f, 0.85f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone},
    {"TgFstFreed", 0.93f, 0.8f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone},
    {"TgFstJolted", 0.93f, 0.7f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone},
    {"TgFstGroin", 0.80f, 0.56f, 1, {0.28f}, 1.3f, 0.f, 0.f, 5.f, BrawlMove::kNothing, 1, false, false, BrawlMove::kGroined},
    {"TgFstPress", 2.70f, 2.35f, 1, {2.31f}, 2.9f, 0.f, 0.f, 14.f, BrawlMove::kHurledOn, 1, false, false, BrawlMove::kPressed},
    {"TgFstMonkey", 2.40f, 2.0f, 1, {1.35f}, 2.3f, 0.f, 0.f, 11.f, BrawlMove::kHurledBack, 1, false, false, BrawlMove::kMonkeyed},
    {"TgFstHipLeft", 1.42f, 1.15f, 1, {1.00f}, 2.f, 0.f, 0.f, 9.f, BrawlMove::kHurled, 1, false, false, BrawlMove::kHippedLeft},
    {"TgFstHipRight", 1.42f, 1.15f, 1, {1.00f}, 2.f, 0.f, 0.f, 9.f, BrawlMove::kHurledRight, 1, false, false, BrawlMove::kHippedRight},
    {"TgFstSnap", 1.35f, 1.0f, 1, {0.52f}, 2.5f, 0.f, 0.f, 10.f, BrawlMove::kDropped, 1, false, false, BrawlMove::kSnapped},
    {"TgFstGroined", 0.80f}, {"TgFstPressed", 2.7f}, {"TgFstMonkeyed", 1.73f}, {"TgFstHippedLeft", 1.38f}, {"TgFstHippedRight", 1.38f}, {"TgFstSnapped", 1.5f},
    {"TgFstBehead", 1.25f, 1.05f, 1, {0.56f}, 1.6f, 0.f, 0.f, 4.f, BrawlMove::kPinned, 1, false, false, BrawlMove::kBeheaded},
    {"TgFstBeheaded", 1.25f},
    {"TgFstPounce", 0.73f, 0.56f, 1, {0.30f}, 1.6f, 110.f, 210.f, 10.f, BrawlMove::kDropped, 1, false, false, BrawlMove::kNone},
    {"TgFstTie", 2.63f, 2.63f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone},
    {"TgFstTiedBack", 2.9f}, {"TgFstTiedFront", 2.9f}, {"TgFstYieldBack", 1.4f}, {"TgFstYieldFront", 1.4f},
    {"TgFstFelledBack", 0.8f}, {"TgFstFelledFront", 0.8f},
    {"TgFstBind", 2.6f, 2.6f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone}, {"TgFstBound", 2.8f},
    {"TgFstBindLow", 2.6f, 2.6f, 0, {}, 0.f, 0.f, 0.f, 0.f, BrawlMove::kNothing, 0, false, false, BrawlMove::kNone}, {"TgFstBoundLow", 2.8f},
    {"TgFstForearm", 0.53f, 0.31f, 1, {0.20f}, 1.f, 95.f, 65.f, 4.f, BrawlMove::kFlinch, 1, true, false, BrawlMove::kNone},
    {"TgFstForearmLeft", 0.50f, 0.29f, 1, {0.17f}, 1.f, 95.f, 60.f, 4.f, BrawlMove::kFlinch, 1, true, true, BrawlMove::kNone},
    {"TgFstChop", 0.70f, 0.42f, 1, {0.27f}, 1.4f, 100.f, 65.f, 6.f, BrawlMove::kReel, 1, true, false, BrawlMove::kNone},
    {"TgFstEuro", 0.80f, 0.46f, 1, {0.30f}, 1.7f, 95.f, 65.f, 8.f, BrawlMove::kReel, 1, true, false, BrawlMove::kNone},
    {"TgFstBoot", 0.93f, 0.62f, 1, {0.33f}, 2.1f, 125.f, 110.f, 10.f, BrawlMove::kDown, 1, true, false, BrawlMove::kNone},
    {"TgFstKneeLift", 0.77f, 0.47f, 1, {0.28f}, 1.6f, 95.f, 90.f, 7.f, BrawlMove::kReel, 1, true, false, BrawlMove::kNone},
    {"TgFstLariat", 1.0f, 0.74f, 1, {0.50f}, 2.3f, 110.f, 120.f, 11.f, BrawlMove::kDown, 3, false, false, BrawlMove::kNone},
    {"TgFstDropkick", 2.0f, 1.72f, 1, {0.36f}, 2.6f, 130.f, 130.f, 14.f, BrawlMove::kLaunch, 1, false, false, BrawlMove::kNone},
    {"TgFstLegDrop", 2.17f, 1.80f, 1, {0.62f}, 3.2f, 150.f, 0.f, 11.f, BrawlMove::kNothing, 1, false, false, BrawlMove::kNone},
}};

constexpr const char* kBrawlOut = "TgFstOut"; // back to standing, only heard while in one of these
constexpr float kBrawlBackIn = 0.22f;         // that long before the end
