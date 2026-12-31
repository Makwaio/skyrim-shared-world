#pragma once

#include "Message.h"

// Something a player's game launched ended at a house or a wall
struct RequestRuinHit final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestRuinHit;

    enum Kind : uint8_t
    {
        kBlow,
        kFire,
        kCold, // puts a fire out
        kRain, // nothing hit it: it rains there. Damage is how much, 0 to 1
        kCount
    };

    RequestRuinHit()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestRuinHit& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Building == acRhs.Building && What == acRhs.What && Damage == acRhs.Damage; }

    uint16_t Building{};
    uint8_t What{};
    float Damage{};
};
