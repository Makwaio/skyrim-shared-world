#pragma once

#include "Message.h"
#include <Structs/WorldMark.h>

// Shared world: things in the world the others changed, also while this player was elsewhere
struct NotifyWorldMarks final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyWorldMarks;

    NotifyWorldMarks()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyWorldMarks& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Marks == acRhs.Marks; }

    TiltedPhoques::Vector<WorldMark> Marks{};
};
