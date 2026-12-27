#pragma once

#include "Message.h"

// Another player dodges (RequestDodge)
struct NotifyDodge final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyDodge;

    NotifyDodge()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyDodge& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && ActorId == acRhs.ActorId && Where == acRhs.Where; }

    uint32_t ActorId{};
    uint8_t Where{}; // RequestDodge::Way
};
