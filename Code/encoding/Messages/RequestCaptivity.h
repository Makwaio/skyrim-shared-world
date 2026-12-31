#pragma once

#include "Message.h"
#include <Structs/Inventory.h>

// What the game of somebody locked up reports, and a friend who pays for them
struct RequestCaptivity final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestCaptivity;

    enum Report : uint8_t
    {
        kGear,   // everything they carry, before it's taken away
        kOre,    // so many pieces were handed in
        kServed, // slept off, as the game's own jail has it
        kIsBack, // everything is in their bag again
        kRansom, // for the player called Name, by whoever sends this
        kMax,
    };

    RequestCaptivity()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestCaptivity& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && What == acRhs.What && Count == acRhs.Count && Name == acRhs.Name && Gear == acRhs.Gear; }

    uint8_t What{};
    uint32_t Count{};
    TiltedPhoques::String Name{};
    Inventory Gear{};
};
