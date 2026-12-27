#pragma once

#include "Message.h"

struct NotifyMount final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyMount;

    NotifyMount()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyMount& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Kind == acRhs.Kind && RiderId == acRhs.RiderId && MountId == acRhs.MountId; }

    uint8_t Kind{}; // MountRequest::What. kRides comes again and again, for whoever gets there later
    uint32_t RiderId{};
    uint32_t MountId{};
};
