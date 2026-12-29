#include <Messages/RequestDodge.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestDodge::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ActorId);
    Serialization::WriteVarInt(aWriter, Where);
}

void RequestDodge::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    ActorId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Where = Serialization::ReadVarInt(aReader) & 0xFF;
}
