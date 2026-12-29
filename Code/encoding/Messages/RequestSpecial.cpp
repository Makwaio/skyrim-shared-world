#include <Messages/RequestSpecial.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestSpecial::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Kind);
    Serialization::WriteVarInt(aWriter, Move);
    Serialization::WriteVarInt(aWriter, Blow);
    Serialization::WriteVarInt(aWriter, ById);
    Serialization::WriteVarInt(aWriter, TargetId);
    Serialization::WriteVarInt(aWriter, Amount);
}

void RequestSpecial::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Kind = Serialization::ReadVarInt(aReader) & 0xFF;
    Move = Serialization::ReadVarInt(aReader) & 0xFF;
    Blow = Serialization::ReadVarInt(aReader) & 0xFF;
    ById = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    TargetId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Amount = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
