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
