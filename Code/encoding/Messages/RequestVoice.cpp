#include <Messages/RequestVoice.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestVoice::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Id);
    Serialization::WriteVarInt(aWriter, Index);
    Serialization::WriteVarInt(aWriter, Count);
    Serialization::WriteString(aWriter, Data);
    Serialization::WriteString(aWriter, Names);
}

void RequestVoice::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Index = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Count = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Data = Serialization::ReadString(aReader);
    Names = Serialization::ReadString(aReader);
}