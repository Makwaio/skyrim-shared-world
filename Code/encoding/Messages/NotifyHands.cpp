#include <Messages/NotifyHands.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyHands::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, What);
    Serialization::WriteVarInt(aWriter, Who);
    Serialization::WriteVarInt(aWriter, Whom);
}

void NotifyHands::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    What = Serialization::ReadVarInt(aReader) & 0xFF;
    Who = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Whom = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
