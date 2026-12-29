#include <Messages/RequestHands.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestHands::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, What);
    Serialization::WriteVarInt(aWriter, Who);
}

void RequestHands::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    What = Serialization::ReadVarInt(aReader) & 0xFF;
    Who = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
