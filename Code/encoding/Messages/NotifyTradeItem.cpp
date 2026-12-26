#include "NotifyTradeItem.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyTradeItem::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteString(aWriter, PlayerName);
    Serialization::WriteBool(aWriter, Returned);
    Item.Serialize(aWriter);
}

void NotifyTradeItem::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    PlayerName = Serialization::ReadString(aReader);
    Returned = Serialization::ReadBool(aReader);
    Item = {};
    Item.Deserialize(aReader);
}
