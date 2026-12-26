#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// Shared world: Asks the world holder to save the game and upload it with RequestWorldChunk.
struct NotifyWorldSaveRequest final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyWorldSaveRequest;

    NotifyWorldSaveRequest()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyWorldSaveRequest& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && TransferId == acRhs.TransferId; }

    uint32_t TransferId{};
};
