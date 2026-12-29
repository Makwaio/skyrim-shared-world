#pragma once

#include "Message.h"

// What the Dragonborn may know about this player and only their own game sees: what they are, and what they take or whom they strike
struct RequestSoul final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestSoul;

    enum Kind : uint8_t
    {
        kNature,   // Nature changed
        kStole,    // something that isn't theirs
        kPocketed, // out of the pockets of Who
        kStruck,   // Who, and they were at peace
        kSpared,   // Who was nearly dead, and they let them live
        kYielded,  // Who is on their knees in front of the Dragonborn, in the game that moves him. Told: race, sex and name
        kCornered, // the Dragonborn himself, in the game that moves him: he won't stand this for long
        kStepped,  // the Dragonborn between Who and somebody, in the game that moves him. Told: the server id of that somebody (0 when it was a drill), NotifyStep::Way
        kServed,   // they sat out their sentence, neither broken out nor paid. Told: the town
    };

    RequestSoul()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestSoul& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && What == acRhs.What && Nature == acRhs.Nature && Who == acRhs.Who && Told == acRhs.Told; }

    uint8_t What{};
    uint8_t Nature{}; // the bits of NotifyBlessing::Kind
    uint32_t Who{};   // server id
    String Told{};
};
