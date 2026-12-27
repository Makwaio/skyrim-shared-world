#include <Messages/RequestInventorySnapshot.h>
#include <TiltedCore/Serialization.hpp>

void RequestInventorySnapshot::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ServerId);
    Serialization::WriteVarInt(aWriter, OwnershipEpoch);
    CurrentInventory.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Spares);
}

void RequestInventorySnapshot::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    OwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    CurrentInventory.Deserialize(aReader);
    Spares = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
