#pragma once

#include "Message.h"
#include <TiltedCore/Stl.hpp>

using TiltedPhoques::String;
using TiltedPhoques::Vector;

// Sent right before AuthenticationRequest: which pack of other mods this game has, and how much of the next one from a
// download that broke off. Files it already has don't come again.
struct RequestModPack final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestModPack;

    RequestModPack()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestModPack& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Number == acRhs.Number && PartNumber == acRhs.PartNumber && PartSize == acRhs.PartSize && Have == acRhs.Have; }

    uint32_t Number{};
    uint32_t PartNumber{};
    uint64_t PartSize{};
    Vector<String> Have{}; // ModPack::KeyOf
};
