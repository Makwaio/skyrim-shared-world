#include <Messages/RequestGate.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestGate::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    for (const uint32_t cNumber : {uint32_t{Gate}, uint32_t{With}, Ram, Damage})
        Serialization::WriteVarInt(aWriter, cNumber);
}

void RequestGate::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Gate = Serialization::ReadVarInt(aReader) & 0xFF;
    With = Serialization::ReadVarInt(aReader) & 0xFF;
    Ram = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Damage = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
