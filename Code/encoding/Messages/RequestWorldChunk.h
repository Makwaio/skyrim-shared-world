#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// Shared world: One piece of the world save the world holder uploads after the server asked for it (NotifyWorldSaveRequest).
struct RequestWorldChunk final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestWorldChunk;

    RequestWorldChunk()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestWorldChunk& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && TransferId == acRhs.TransferId && Kind == acRhs.Kind && Index == acRhs.Index && Count == acRhs.Count && Data == acRhs.Data; }

    uint32_t TransferId{};
    uint8_t Kind{};
    uint32_t Index{};
    uint32_t Count{};
    TiltedPhoques::String Data{};
};
