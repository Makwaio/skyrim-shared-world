#pragma once

#include <Structs/GameId.h>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Stl.hpp>

// Shared world: what became of a thing in the world. There is one mark per thing, the latest one counts.
struct WorldMark
{
    enum Type : uint8_t
    {
        kBack,      // it's there again, or it grew back
        kTaken,     // someone picked it up
        kHarvested, // a plant, a coin purse
        kUnlocked,  // a door a player unlocked
        kOpen,      // a door left standing open (so it's unlocked too), a lever pulled
        kClosed,    // a door that got closed, a lever put back
        kTurned,    // a pillar of a puzzle, one side further. Turns: how often in all, from 0 to 2
        kTurnedBefore, // the same, to a player who just came in: their world has it already
        // Not kept: whose follower someone is
        kHired,     // this player hired them, or came back with them
        kDismissed, // this player let them go. From the server: they're with someone else already
        kRolled,    // the game picked this one from a list, at random: Base is what it became. Without one: forget it
        kMined,     // a vein with nothing left in it
        kValue,     // not a thing but one of the game's shared numbers (global variables), quests count and time with them
        kScript,    // a trap or a coffin: the state its script is in (State), and how often it went off (Value)
        kTypeCount
    };

    GameId Id{};
    uint8_t Kind{};
    bool Keep{}; // the game never brings it back
    bool Interior{};
    uint8_t Turns{}; // for doors and gates: 1 if a button moved it, not a player
    GameId Base{};
    float Value{};
    TiltedPhoques::String State{};

    bool operator==(const WorldMark& acRhs) const noexcept { return Id == acRhs.Id && Kind == acRhs.Kind && Keep == acRhs.Keep && Interior == acRhs.Interior && Turns == acRhs.Turns && Base == acRhs.Base && Value == acRhs.Value && State == acRhs.State; }

    static void Write(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<WorldMark>& acMarks) noexcept;
    static void Read(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<WorldMark>& aMarks) noexcept;
};
