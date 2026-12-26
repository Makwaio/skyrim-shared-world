#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// Shared world: One piece of the server's world save, sent to a player after they log in.
struct NotifyWorldChunk final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyWorldChunk;

    NotifyWorldChunk()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyWorldChunk& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && TransferId == acRhs.TransferId && Kind == acRhs.Kind && Index == acRhs.Index && Count == acRhs.Count && Data == acRhs.Data; }

    uint32_t TransferId{};
    uint8_t Kind{};
    uint32_t Index{};
    uint32_t Count{};
    TiltedPhoques::String Data{};
};
