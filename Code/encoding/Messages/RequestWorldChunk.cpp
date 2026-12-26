#include "RequestWorldChunk.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestWorldChunk::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, TransferId);
    Serialization::WriteVarInt(aWriter, Kind);
    Serialization::WriteVarInt(aWriter, Index);
    Serialization::WriteVarInt(aWriter, Count);
    Serialization::WriteString(aWriter, Data);
}

void RequestWorldChunk::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    TransferId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Kind = Serialization::ReadVarInt(aReader) & 0xFF;
    Index = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Count = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Data = Serialization::ReadString(aReader);
}
