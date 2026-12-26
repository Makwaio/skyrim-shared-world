#pragma once

#include "Message.h"
#include <Structs/Inventory.h>

// Shared world: this player gave another player an item (it already left their inventory)
struct RequestTradeItem final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestTradeItem;

    RequestTradeItem()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestTradeItem& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && TargetServerId == acRhs.TargetServerId && Item == acRhs.Item; }

    uint32_t TargetServerId{}; // the other player's character
    Inventory::Entry Item{};
};
