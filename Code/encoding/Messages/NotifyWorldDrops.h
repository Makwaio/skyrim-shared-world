#pragma once

#include "Message.h"
#include <Structs/WorldDrop.h>

// Shared world: things others dropped or picked up
struct NotifyWorldDrops final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyWorldDrops;

    NotifyWorldDrops()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyWorldDrops& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Drops == acRhs.Drops; }

    TiltedPhoques::Vector<WorldDrop> Drops{};
};
