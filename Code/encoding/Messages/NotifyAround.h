#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

// Something about somebody isn't right in this game (see RequestAround), and this puts it right
struct NotifyAround final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyAround;

    enum : uint8_t
    {
        kPlace, // they are there
        kAnew,  // build them anew where they stand
        kFloor, // onto the floor above or under them
        kHangs, // about nobody: people who walk on the spot get freed (ServerId 1) or left alone (0)
        kStandUp, // on their feet in the game that runs them, still in a chair or a bed here
        kSayPose // to the game that runs them: how do they sit or lie? Nobody said so
    };

    NotifyAround()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyAround& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && ServerId == acRhs.ServerId && What == acRhs.What && WorldSpaceId == acRhs.WorldSpaceId && CellId == acRhs.CellId && Position == acRhs.Position;
    }

    uint32_t ServerId{};
    uint8_t What{};
    GameId WorldSpaceId{};
    GameId CellId{};
    Vector3_NetQuantize Position{};
};
