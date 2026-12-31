#pragma once

#include "Message.h"

// The player looks at their world map: which soldiers can they know of? Asked again as long as it's open. With a place
// they have clicked on: what do they know of it
struct RequestSight final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestSight;

    RequestSight()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestSight& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Place == acRhs.Place; }

    uint8_t Place{255}; // of BattleRoad, 255: none
};
