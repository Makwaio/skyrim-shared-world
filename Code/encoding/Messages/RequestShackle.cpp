#include <Messages/RequestShackle.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestShackle::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    for (const uint32_t cNumber : {uint32_t{What}, uint32_t{How}, uint32_t{Facts}, TargetId, CartId})
        Serialization::WriteVarInt(aWriter, cNumber);
}

void RequestShackle::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    for (uint8_t* pNumber : {&What, &How, &Facts})
        *pNumber = Serialization::ReadVarInt(aReader) & 0xFF;
    for (uint32_t* pNumber : {&TargetId, &CartId})
        *pNumber = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
