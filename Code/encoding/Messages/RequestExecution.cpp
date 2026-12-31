#include <Messages/RequestExecution.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestExecution::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Kind);
    Serialization::WriteVarInt(aWriter, City);
    Serialization::WriteVarInt(aWriter, Who);
    Serialization::WriteVarInt(aWriter, By);
}

void RequestExecution::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Kind = Serialization::ReadVarInt(aReader) & 0xFF;
    City = Serialization::ReadVarInt(aReader) & 0xFF;
    Who = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    By = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
