#pragma once

#include "Message.h"
#include <Structs/AreaChange.h>

// Shared world: how places are for everyone
struct NotifyWorldAreas final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyWorldAreas;

    NotifyWorldAreas()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyWorldAreas& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Changes == acRhs.Changes; }

    TiltedPhoques::Vector<AreaChange> Changes{};
};
