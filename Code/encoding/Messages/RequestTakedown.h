#pragma once

#include "Message.h"

// A thief takes somebody down from behind. Only the game that owns the thief begins one
struct RequestTakedown final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestTakedown;

    enum Kinds : uint8_t
    {
        kHello,     // is there such a thing on this server
        kStart,
        kStop,      // the thief was driven off or is done. Dead: whether it was the end of the victim
        kShakenOff, // by the player it was done to
        kMax
    };

    RequestTakedown()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestTakedown& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Kind == acRhs.Kind && ById == acRhs.ById && VictimId == acRhs.VictimId && IsDead == acRhs.IsDead && X == acRhs.X && Y == acRhs.Y && Z == acRhs.Z && Yaw == acRhs.Yaw && Slope == acRhs.Slope && How == acRhs.How;
    }

    uint8_t Kind{};
    uint8_t How{}; // 0: from behind, with the dagger. Else held from the front and thrown, with that BrawlMove
    uint32_t ById{}, VictimId{};
    bool IsDead{};
    float X{}, Y{}, Z{}, Yaw{}, Slope{}; // where the thief stands, and how much higher the ground is a unit further
};
