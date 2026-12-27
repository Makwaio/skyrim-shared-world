#include <Messages/RequestBattle.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestBattle::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, What);
    Serialization::WriteVarInt(aWriter, City);
    Serialization::WriteVarInt(aWriter, Kind);
    CityWorld.Serialize(aWriter);
}

void RequestBattle::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    What = Serialization::ReadVarInt(aReader) & 0xFF;
    City = Serialization::ReadVarInt(aReader) & 0xFF;
    Kind = Serialization::ReadVarInt(aReader) & 0xFF;
    CityWorld.Deserialize(aReader);
}
