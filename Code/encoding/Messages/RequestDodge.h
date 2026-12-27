#pragma once

#include "Message.h"

// This player dodges, for the others to see
struct RequestDodge final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestDodge;

    enum Way : uint8_t
    {
        kLeft,
        kRight,
        kBack,
        kWayMax
    };

    RequestDodge()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestDodge& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Where == acRhs.Where; }

    uint8_t Where{};
};
