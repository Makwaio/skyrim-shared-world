#include <Messages/RequestSight.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestSight::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Place);
}

void RequestSight::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Place = Serialization::ReadVarInt(aReader) & 0xFF;
}
