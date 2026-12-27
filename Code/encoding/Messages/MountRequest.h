#pragma once

#include "Message.h"

struct MountRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kMountRequest;

    MountRequest()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const MountRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Kind == acRhs.Kind && RiderId == acRhs.RiderId && RiderOwnershipEpoch == acRhs.RiderOwnershipEpoch && MountId == acRhs.MountId && MountOwnershipEpoch == acRhs.MountOwnershipEpoch;
    }

    enum What : uint8_t
    {
        kGetsOn, // the game's own riders, told once
        kRides,  // somebody the server had come on a horse is up there and stays there
        kGotOff,
    };

    uint8_t Kind{kGetsOn};
    uint32_t RiderId{};
    uint32_t RiderOwnershipEpoch{};
    uint32_t MountId{};
    uint32_t MountOwnershipEpoch{};
};
