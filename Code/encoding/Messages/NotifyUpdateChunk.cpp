#include "NotifyUpdateChunk.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyUpdateChunk::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Number);
    Serialization::WriteVarInt(aWriter, Index);
    Serialization::WriteVarInt(aWriter, Count);
    Serialization::WriteString(aWriter, Data);
}

void NotifyUpdateChunk::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Number = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Index = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Count = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Data = Serialization::ReadString(aReader);
}
