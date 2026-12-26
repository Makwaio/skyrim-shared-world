#pragma once

#include "Message.h"
#include <Structs/WorldMark.h>

// Shared world: things this player just took, picked, unlocked, opened or closed
struct RequestWorldMarks final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestWorldMarks;

    RequestWorldMarks()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestWorldMarks& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Marks == acRhs.Marks; }

    TiltedPhoques::Vector<WorldMark> Marks{};
};
