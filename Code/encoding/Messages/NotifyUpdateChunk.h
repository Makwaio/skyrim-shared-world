#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// One piece of a newer version of the mod, sent instead of a refusal to a client that's older than the server.
// Older games have to understand it: don't change its format or its number in Opcodes.h.
struct NotifyUpdateChunk final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyUpdateChunk;

    NotifyUpdateChunk()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyUpdateChunk& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Number == acRhs.Number && Index == acRhs.Index && Count == acRhs.Count && Data == acRhs.Data; }

    uint32_t Number{}; // the 8 in -map8
    uint32_t Index{};
    uint32_t Count{};
    TiltedPhoques::String Data{};
};
