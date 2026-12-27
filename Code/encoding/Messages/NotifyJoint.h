#pragma once

#include "Message.h"
#include <Structs/GameId.h>

// Someone hands a lit joint to someone else (RequestJoint). Every game shows it, the games they belong to move it
struct NotifyJoint final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyJoint;

    NotifyJoint()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyJoint& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && FromId == acRhs.FromId && ToId == acRhs.ToId && Form == acRhs.Form && Seconds == acRhs.Seconds; }

    uint32_t FromId{};
    uint32_t ToId{};
    GameId Form{};      // what hangs in the mouth
    uint32_t Seconds{}; // until it's burnt up
};
