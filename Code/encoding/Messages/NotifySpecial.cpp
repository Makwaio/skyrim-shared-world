#include <Messages/NotifySpecial.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifySpecial::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Kind);
    Serialization::WriteVarInt(aWriter, Move);
    Serialization::WriteVarInt(aWriter, Blow);
    Serialization::WriteVarInt(aWriter, ById);
    Serialization::WriteVarInt(aWriter, TargetId);
    Serialization::WriteVarInt(aWriter, Amount);
    Serialization::WriteVarInt(aWriter, More);
    Serialization::WriteVarInt(aWriter, Ms);
}

void NotifySpecial::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Kind = Serialization::ReadVarInt(aReader) & 0xFF;
    Move = Serialization::ReadVarInt(aReader) & 0xFF;
    Blow = Serialization::ReadVarInt(aReader) & 0xFF;
    ById = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    TargetId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Amount = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    More = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Ms = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
