#pragma once

#include <cstdint>

// Every move of the fighting style in one table, for the page "Combos" in Settings, Controls. Belongs to BrawlService (which button leads to which
// move is decided in BrawlService::Choose): a new move gets its row here and shows up on the page by itself.
//
// Keys: {L} left attack, {R} right attack, {Jump}, {Sprint}, {W} {A} {S} {D} = Skyrim's own forward, left, back, right, as the player has set them.
// {Kick} {Upper} {Flip} {Spin} {Grab} {Sweep} {Palm} {Body} {Special} {Claws} {Style} {Bind} = ModKeys::kKick and so on. "hold " before a key means held,
// "+" means together, a space means one after the other. Where the player's key is a plain letter show just the letter.
namespace BrawlCombos
{
enum Section : uint8_t
{
    kStart,      // how a fight is won: from the first punch to the execution
    kPunches,    // bare fists
    kKicks,      // bare fists
    kAnyWeapon,  // with any weapon in hand
    kBlades,     // daggers or claws
    kAir,
    kDash,
    kClench,     // somebody held from the front
    kBehind,     // somebody held from behind
    kGround,     // on top of somebody
    kWrestling,  // the other style, bare fists
    kSections
};

struct Title
{
    const char* cpName;
    const char* cpWhen;
};

constexpr Title kTitles[kSections]{
    {"FROM FIRST PUNCH TO FINISH", "One way to chain it all"},
    {"PUNCHES", "Bare fists"},
    {"KICKS", "Bare fists. Punches and kicks mix freely"},
    {"KICKS WITH A WEAPON", "Any weapon in hand"},
    {"DAGGERS AND CLAWS", "Left and right attack are the blades. Kicks as with fists, but stronger. No grabbing, jump on them instead"},
    {"IN THE AIR", "After a jump"},
    {"OUT OF A DASH", "Tap sprint while walking, then"},
    {"GRAB", "Bare fists only. Move within 1.5 seconds or they shove you off. A hit on you breaks the grab"},
    {"GRAB FROM BEHIND", "Bare fists only. Walk up behind them"},
    {"GROUND AND POUND", "On top of them. Above 40% health they can throw you off, until they give up"},
    {"WRESTLING STYLE", "Bare fists. Hold {Style} to switch, and again to go back to kung fu. Same buttons, other moves"},
};

struct Row
{
    Section In;
    const char* cpKeys;
    const char* cpName;
    const char* cpDoes; // what it does and when, "" for nothing worth saying
    const char* cpNext; // what goes well after it, "" for nothing special
};

constexpr Row kRows[]{
    {kStart, "{L} {L} {R}", "1. Jab, cross, round kick", "Two punches make the kick knock them down more easily", "grab them, or get on top if they are down"},
    {kStart, "{Grab} {L} {L}", "2. Grab, knee, headbutt", "Each hit buys another 1.5 seconds", "throw or slam"},
    {kStart, "{Upper} or {Sweep}", "3. Big splash or pile driver", "Or {Spin} at 40% health or less: neck snap", "get on top"},
    {kStart, "{Grab}, {L} {L} {L}", "4. Ground and pound", "At 40% health or less they can't throw you off", "until it is over"},

    {kPunches, "{L} {L} {L} {L} {L} {L}", "Jab, cross, elbow, hook, backfist, uppercut", "Stop anywhere and go on with a kick or a grab", "{R} round kick"},
    {kPunches, "{Upper}", "Uppercut", "", "{R}"},
    {kPunches, "{Body}", "Body blows", "Costs them stamina", "{Upper}"},
    {kPunches, "hold {Palm}", "Palm push", "Pushes them away", ""},
    {kPunches, "{Special}", "Flurry of Fists", "Uses the special bar", "{R}"},

    {kKicks, "{R} {R} {R}", "Low kick, round kick, spinning back kick", "", "{Spin} tornado kick"},
    {kKicks, "{L} {L} {R}", "Two punches into a round kick", "Knocks down more easily", "{Grab} get on top"},
    {kKicks, "{W} + {R}", "Front kick", "Shoves them back. Step forward and kick", ""},
    {kKicks, "{A} + {R}", "Round kick with the left leg", "", ""},
    {kKicks, "{D} + {R}", "Round kick with the right leg", "", ""},
    {kKicks, "{S} + {R}", "Leg sweep", "Takes them off their feet", "{Grab} get on top"},
    {kKicks, "{Sweep}", "Leg sweep", "Takes them off their feet", "{Grab} get on top"},
    {kKicks, "{Spin}", "Spinning back kick", "", "{Spin} again: tornado kick"},
    {kKicks, "hold {Flip}", "Somersault kick", "", ""},
    {kKicks, "{R}", "Stomp", "On somebody lying down in front of you", ""},

    {kAnyWeapon, "{Kick}", "Front kick", "Between two swings of any weapon", "{L}"},
    {kAnyWeapon, "{Kick}", "Stomp", "On somebody lying down in front of you", ""},

    {kBlades, "{L} {Kick} {R}", "Slash, front kick, slash", "Kicks fit between any two slashes", ""},
    {kBlades, "{L} {L} {Spin} {R}", "Two slashes, spinning back kick, slash", "", ""},

    {kBlades, "{Sprint} {Grab}", "Pounce", "Out of a dash, from the front or from behind: both blades first, you land on top", "{L} stab, or {Bind}"},
    {kBlades, "{Grab}", "Get on top", "Of somebody lying down or still getting up", "{L} stab"},

    {kAir, "{Jump} {L}", "Flying knee", "", ""},
    {kAir, "{Jump}, hold {L}", "Heel drop", "", ""},
    {kAir, "{Jump} {R}", "Flying kick", "", ""},
    {kAir, "{Jump} {Jump}", "Long flying kick", "Carries you to somebody further away", ""},
    {kAir, "{Jump} {L}", "Flying elbow drop", "On somebody lying down", "{Grab} get on top"},

    {kDash, "{Sprint} {L}", "Superman punch", "", ""},
    {kDash, "{Sprint} {R}", "Flying side kick", "", ""},
    {kDash, "{Sprint} {Kick}", "Shoulder slam", "", ""},
    {kDash, "{Sprint} {Grab}", "Pounce", "From the front or from behind: takes them down, you end up on top", "{L} pound, or {Bind}"},

    {kClench, "{Grab}", "Grab", "Nearly anybody, guards too. That counts as an assault", ""},
    {kClench, "{L}", "Knee, then headbutt", "Buys another 1.5 seconds", "any throw"},
    {kClench, "{R}", "Groin kick", "Buys another 1.5 seconds", "any throw"},
    {kClench, "{W}", "Overhead press and slam", "Tap it. Good damage, knocks others over", "{Grab} get on top"},
    {kClench, "{S}", "Monkey flip", "Tap it. A back roll, they fly over you", ""},
    {kClench, "{A} or {D}", "Hip toss to that side", "Tap it. Knocks others over", ""},
    {kClench, "{Spin}", "Neck snap", "Kills at 40% health or less. Above that they break free", ""},
    {kClench, "{Kick}", "Throw", "", ""},
    {kClench, "{Upper}", "Leg sweep into the big splash", "Good damage, twice", "{Grab} get on top"},
    {kClench, "{Sweep}", "Pile driver", "Good damage", "{Grab} get on top"},
    {kClench, "{Grab}", "Takedown", "", "{Grab} get on top"},

    {kBehind, "{Grab}", "Choke", "Squeezes until they drop. Left attack squeezes harder", ""},
    {kBehind, "{Grab}, then {Grab}", "Suplex", "", ""},
    {kBehind, "{Grab}, then {Kick}", "Kick them away", "", ""},

    {kGround, "{Grab}", "Get on top", "Of somebody lying down or still getting up", "{L} or {R}"},
    {kGround, "{L} {R}", "Punches", "With daggers or claws: stabs, much stronger", "until it is over"},
    {kGround, "{Bind}", "Bind their hands", "Once they give up: after one stab, or at 40% health or less from punches", ""},
    {kGround, "{L} {R}", "Final cut", "With daggers or claws: the last stab takes the head off", ""},
    {kGround, "{Grab} or {Jump}", "Get up", "Lets them go, any time, also between two punches", ""},
    {kGround, "{L} {L} {L}", "Shake them off", "Somebody holds you or sits on you: any attack button, fast", ""},
    {kGround, "{L}", "Up again sooner", "You were thrown or kicked over: any attack button", ""},

    {kWrestling, "hold {Style}", "Switch style", "Your screen shows WRESTLING while it is on", ""},
    {kWrestling, "{L} {L} {L} {L} {L}", "Forearm smash right, left, European uppercut, chest chop, spinning clothesline", "Stop anywhere and go on with a kick or a grab", "{R}"},
    {kWrestling, "{R} {R} {R}", "Leg kick, high knee, big boot", "", "{R} leg drop"},
    {kWrestling, "{L} {L} {R}", "Two forearms into the high knee", "Knocks down more easily", "{Grab} get on top"},
    {kWrestling, "{W} + {R}", "Big boot", "The sole in their face", "{R} leg drop"},
    {kWrestling, "{A} or {D} + {R}", "High knee", "", ""},
    {kWrestling, "{S} + {R}", "Leg sweep", "Takes them off their feet", "{R} leg drop"},
    {kWrestling, "{R}", "Leg drop", "On somebody lying down", "{Grab} get on top"},
    {kWrestling, "{Upper}", "European uppercut", "", "{L} chop"},
    {kWrestling, "hold {Palm}", "Chest chop", "", ""},
    {kWrestling, "{Sweep}", "Double leg takedown", "Both legs, you land on top", "{L} pound"},
    {kWrestling, "hold {Flip}", "Dropkick", "Both feet in the chest, then back up in one go", ""},
    {kWrestling, "{Spin}", "Spinning clothesline", "", "{R} leg drop"},
    {kWrestling, "{Kick}", "Big boot", "", ""},
    {kWrestling, "{Jump} {R}", "Dropkick", "Over somebody lying down: leg drop", ""},
    {kWrestling, "{Sprint} {L}", "Running clothesline", "", ""},
    {kWrestling, "{Sprint} {R}", "Running big boot", "", ""},
    {kWrestling, "{Sprint} {Grab}", "Spear", "You land on top", "{L} pound"},
    {kWrestling, "{Grab}", "Grab", "Every slam and throw of the grab page, on the same keys", ""},
};
} // namespace BrawlCombos
