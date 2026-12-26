#include <Messages/NotifyNpcVoice.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyNpcVoice::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ServerId);
    Serialization::WriteVarInt(aWriter, Index);
    Serialization::WriteVarInt(aWriter, Count);
    Serialization::WriteString(aWriter, Data);
}

void NotifyNpcVoice::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Index = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Count = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Data = Serialization::ReadString(aReader);
}