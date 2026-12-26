#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// One piece of the pack with the other mods this server uses (common/ModPack.h), sent instead of letting a game in without them.
struct NotifyModPackChunk final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyModPackChunk;

    NotifyModPackChunk()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyModPackChunk& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Number == acRhs.Number && Index == acRhs.Index && Count == acRhs.Count && Data == acRhs.Data && Left == acRhs.Left; }

    uint32_t Number{}; // of the pack
    uint32_t Index{};
    uint32_t Count{};
    uint32_t Left{}; // to come after this one, pieces the game has are left out
    TiltedPhoques::String Data{};
};
