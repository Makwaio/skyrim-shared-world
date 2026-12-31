#include <Messages/RequestCaptivity.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestCaptivity::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, What);
    Serialization::WriteVarInt(aWriter, Count);
    Serialization::WriteString(aWriter, Name);
    Gear.Serialize(aWriter);
}

void RequestCaptivity::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    What = Serialization::ReadVarInt(aReader) & 0xFF;
    Count = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Name = Serialization::ReadString(aReader);
    Gear.Deserialize(aReader);
}
