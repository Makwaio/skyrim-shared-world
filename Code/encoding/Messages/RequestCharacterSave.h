#pragma once

#include "Message.h"

#include <TiltedCore/Stl.hpp>

// Shared world: one piece (Index of Count) of the logged-in player's character, stored by the server in its player file.
struct RequestCharacterSave final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestCharacterSave;

    RequestCharacterSave()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestCharacterSave& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && SaveId == acRhs.SaveId && Index == acRhs.Index && Count == acRhs.Count && Data == acRhs.Data;
    }

    uint32_t SaveId{};
    uint32_t Index{};
    uint32_t Count{};
    TiltedPhoques::String Data{};
};
