#pragma once

#include "Message.h"

// A thief takes somebody down from behind, for every game around them, the thief's own too
struct NotifyTakedown final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyTakedown;

    enum Kinds : uint8_t
    {
        kOn, // IsDead: whether there is
        kStart,
        kStop,
        kShakenOff, // by the player it was done to
        kRefused, // only to the game that asked
        kMax
    };

    NotifyTakedown()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyTakedown& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Kind == acRhs.Kind && ById == acRhs.ById && VictimId == acRhs.VictimId && IsDead == acRhs.IsDead && X == acRhs.X && Y == acRhs.Y && Z == acRhs.Z && Yaw == acRhs.Yaw && Slope == acRhs.Slope && How == acRhs.How;
    }

    uint8_t Kind{};
    uint8_t How{}; // 0: from behind, with the dagger. Else held from the front and thrown, with that BrawlMove
    uint32_t ById{}, VictimId{};
    bool IsDead{};
    float X{}, Y{}, Z{}, Yaw{}, Slope{};
};
