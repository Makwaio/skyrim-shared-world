#include <Messages/RequestSoul.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestSoul::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, What);
    Serialization::WriteVarInt(aWriter, Nature);
    Serialization::WriteVarInt(aWriter, Who);
    Serialization::WriteString(aWriter, Told);
}

void RequestSoul::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    What = Serialization::ReadVarInt(aReader) & 0xFF;
    Nature = Serialization::ReadVarInt(aReader) & 0xFF;
    Who = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Told = Serialization::ReadString(aReader);
}
