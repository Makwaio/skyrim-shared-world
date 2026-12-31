#include <Messages/RequestBrawl.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestBrawl::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Kind);
    Serialization::WriteVarInt(aWriter, Move);
    Serialization::WriteVarInt(aWriter, ById);
    Serialization::WriteVarInt(aWriter, TargetId);
    Serialization::WriteVarInt(aWriter, Amount);
}

void RequestBrawl::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Kind = Serialization::ReadVarInt(aReader) & 0xFF;
    Move = Serialization::ReadVarInt(aReader) & 0xFF;
    ById = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    TargetId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Amount = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
