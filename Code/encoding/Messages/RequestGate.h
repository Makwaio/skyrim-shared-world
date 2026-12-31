#pragma once

#include "Message.h"

// A player has hit a shut gate or a ram, or pulls an alarm bell (see Gates on the server)
struct RequestGate final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestGate;
    static constexpr uint8_t kRing = 255; // as With: ring the bell. Gate is the place then

    RequestGate()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestGate& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Gate == acRhs.Gate && With == acRhs.With && Ram == acRhs.Ram && Damage == acRhs.Damage; }

    uint8_t Gate{}; // in CityGate::All(). Without a meaning for a ram
    uint8_t With{}; // Gates::Hit
    uint32_t Ram{}; // its number, 0 for the gate
    uint32_t Damage{};
};
