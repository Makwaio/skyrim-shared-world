#include <Messages/NotifyStep.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyStep::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Against);
    Serialization::WriteVarInt(aWriter, For);
    Serialization::WriteVarInt(aWriter, How);
    Serialization::WriteVarInt(aWriter, Lasts);
}

void NotifyStep::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Against = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    For = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    How = Serialization::ReadVarInt(aReader) & 0xFF;
    Lasts = Serialization::ReadVarInt(aReader) & 0xFF;
}
