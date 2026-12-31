#include <Messages/RequestBattle.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestBattle::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, City);
    Serialization::WriteVarInt(aWriter, Frames);
    CityWorld.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Bird);
}

void RequestBattle::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    City = Serialization::ReadVarInt(aReader) & 0xFF;
    Frames = Serialization::ReadVarInt(aReader) & 0xFF;
    CityWorld.Deserialize(aReader);
    Bird = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
