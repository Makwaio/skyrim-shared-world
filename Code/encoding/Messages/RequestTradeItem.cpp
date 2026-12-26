#include "RequestTradeItem.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestTradeItem::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, TargetServerId);
    Item.Serialize(aWriter);
}

void RequestTradeItem::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    TargetServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Item = {};
    Item.Deserialize(aReader);
}
