#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

#include <array>

using TiltedPhoques::Vector;

// Where the Dragonborn is and what he's up to. The server decides that, the game of the player next to him does the walking.
struct NotifyDragonborn final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyDragonborn;

    enum Mode : uint8_t
    {
        kAway, // not near this player
        kStay,
        kWalk,
        kSleep,
        kFollow,
        kHunt, // after one player or NPC, until they died once
        kFly,
    };

    enum Look : uint16_t
    {
        kWings = 1 << 0,
        kWrath = 1 << 1,   // the strength of his days of retribution
        kHealing = 1 << 2, // on the ground after a flight, badly hurt
        kHalo = 1 << 3,    // the light behind his head
        kMild = 1 << 4,    // the last of those days: his eyes are his own again
        kGlimmer = 1 << 5, // they are over, a little of the light is still on him
        kAloof = 1 << 6,   // he helps none of the players near him in a fight
        kAims = 1 << 7,    // in the air above whoever he hunts: he shoots his bow at them
        kArmed = 1 << 8,   // his weapon stays in his hand, also while he talks and takes off
        kStands = 1 << 9,  // he doesn't fly away from this fight, however badly hurt
        kSnaps = 1 << 10,  // his fingers snap: he gives, takes or changes something
    };

    // What his hands do at Thing
    enum Work : uint8_t
    {
        kNoWork,
        kForge,
        kAnvil,
        kSmelter,
        kRack,
        kWheel,
        kBench,
        kEnchanter,
        kAlchemy,
        kChop,
        kMine,
        kCook,
        kHammer,
        kMill,
        kPray,
        kFarm,
        kSweep,
        kWarm,
        kLook,
        kPick, // a plant, he takes what grows on it
        kDesk, // over his books, in his own study
        kEat,
        kDrink,
        kBed,
        kShelve, // something goes back to its place
        // What came with his own wishes. At one of his things he looks at it, whichever way it was put down
        kOffer,   // his hand held out, with something in it or empty
        kSetDown, // something is put on the ground or on a bench
        kKnot,    // on the floor with something small in his lap
        kDig,
        kKneel,
        kLean, // with his whole weight on it
        kServe,
        kStool,
    };

    NotifyDragonborn()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyDragonborn& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Body == acRhs.Body && Marker == acRhs.Marker && Doing == acRhs.Doing && IsMover == acRhs.IsMover && HasJump == acRhs.HasJump && At == acRhs.At && Goal == acRhs.Goal &&
               PlayerServerId == acRhs.PlayerServerId && Shout == acRhs.Shout && Worn == acRhs.Worn && Spells == acRhs.Spells && Looks == acRhs.Looks && Height == acRhs.Height && Strike == acRhs.Strike && Health == acRhs.Health && Fine == acRhs.Fine && Might == acRhs.Might && Between == acRhs.Between && NotFor == acRhs.NotFor && Hand == acRhs.Hand && Task == acRhs.Task && Thing == acRhs.Thing && Calls == acRhs.Calls;
    }

    GameId Body{};
    GameId Marker{}; // his packages go to where this lies
    uint8_t Doing{kAway};
    bool IsMover{}; // this game brings him in and moves him
    bool HasJump{}; // put him at At, whatever the way there is
    Vector3_NetQuantize At{};
    Vector3_NetQuantize Goal{};
    uint32_t PlayerServerId{}; // whom he follows or hunts, an NPC too
    GameId Shout{};            // the spell of a shout he shows somebody, once
    Vector<GameId> Worn{};
    Vector<GameId> Spells{};
    uint16_t Looks{};
    float Height{};  // how high he flies before he comes down at Goal
    GameId Strike{}; // a spell he picked for the one he hunts, once
    float Health{};  // how much of it he has when he comes into a game, 0 when that isn't known
    Vector<uint8_t> Fine{}; // for every piece of Worn, how finely he has worked it, in tenths (6 is legendary)
    std::array<float, 5> Might{600.f, 1.f, 2.5f, 1.f, 1.f}; // his health, what his blows are worth, what a giant's blows do to him, what his blows are worth against players, what anybody else's blows do to him
    uint8_t Task{kNoWork}; // while he stays somewhere
    GameId Thing{};        // the forge, the chopping block, the plant
    uint8_t Between{};     // how surely he steps between a blow and whoever it's meant for, of a hundred. 0: he can't do it yet, or won't
    Vector<uint32_t> NotFor{}; // for these he doesn't do it, server ids
    bool Hand{};               // the last one he fights is offered his empty hand
    uint8_t Calls{};           // how surely he calls back a blow of his that was meant for the wrong one, of a hundred. 0: he hasn't learned it
};