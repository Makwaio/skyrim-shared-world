#include "RequestCharacterSave.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestCharacterSave::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, SaveId);
    Serialization::WriteVarInt(aWriter, Index);
    Serialization::WriteVarInt(aWriter, Count);
    Serialization::WriteString(aWriter, Data);
}

void RequestCharacterSave::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    SaveId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Index = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Count = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Data = Serialization::ReadString(aReader);
}
