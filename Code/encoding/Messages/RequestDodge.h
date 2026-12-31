#pragma once

#include "Message.h"

// This player dodges, or somebody this game runs, for the others to see
struct RequestDodge final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestDodge;

    enum Way : uint8_t
    {
        kLeft,
        kRight,
        kBack,
        kFlip, // the second jump, in the air
        kFall, // no dodge: this player was hit out of a front flip and is thrown off their feet
        kBackFlip, // the second jump of somebody who was moving backwards
        kSideLeft, // of somebody who was moving to their left
        kSideRight,
        kLeapForward, // no key held: a leap the way they fly
        kLeapBack,
        kLeapLeft,
        kLeapRight,
        kLeapUp,
        kDash,   // the forward dash
        kSlashUp, // the leaping slash: up with the weapon
        kSlashLand,
        kDashCut, // a blow cuts the dash short: out of the move at once
        kSlashSwing, // a two-hander comes down in the leaping slash: to be heard
        kMapOut,    // no movement of the game: a map comes out of the belt and is opened (MapHands)
        kScrollOut, // the scroll and the quill of the War Table
        kPutAway,
        kWayMax
    };

    RequestDodge()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestDodge& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && ActorId == acRhs.ActorId && Where == acRhs.Where; }

    uint32_t ActorId{}; // 0 for the player
    uint8_t Where{};
};
