#pragma once

#include "Message.h"
#include <Structs/Inventory.h>

// Shared world: an item from another player, or one's own back when it couldn't be handed over
struct NotifyTradeItem final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyTradeItem;

    NotifyTradeItem()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyTradeItem& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && PlayerName == acRhs.PlayerName && Returned == acRhs.Returned && Item == acRhs.Item; }

    TiltedPhoques::String PlayerName{};
    bool Returned{};
    Inventory::Entry Item{};
};
