#pragma once

#include "Message.h"
#include <Structs/WorldDrop.h>

// Shared world: things this player (or an NPC their game runs) dropped, or picked up again
struct RequestWorldDrops final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestWorldDrops;

    RequestWorldDrops()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestWorldDrops& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Drops == acRhs.Drops; }

    TiltedPhoques::Vector<WorldDrop> Drops{};
};
