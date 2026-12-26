#pragma once

#include "Message.h"
#include <Structs/AreaChange.h>

// Shared world: what changed in the places around this player
struct RequestWorldAreas final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestWorldAreas;

    RequestWorldAreas()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestWorldAreas& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Changes == acRhs.Changes; }

    TiltedPhoques::Vector<AreaChange> Changes{};
};
