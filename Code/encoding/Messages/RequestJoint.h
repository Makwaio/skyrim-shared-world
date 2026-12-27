#pragma once

#include "Message.h"
#include <Structs/GameId.h>

// This player, or an NPC of this game, hands a lit joint to someone else
struct RequestJoint final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestJoint;

    RequestJoint()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestJoint& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && FromId == acRhs.FromId && ToId == acRhs.ToId && Form == acRhs.Form && Seconds == acRhs.Seconds; }

    uint32_t FromId{};
    uint32_t ToId{};
    GameId Form{};      // what hangs in the mouth
    uint32_t Seconds{}; // until it's burnt up
};
