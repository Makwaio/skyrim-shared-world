#include <Messages/RequestSquad.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestSquad::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, What);
    Serialization::WriteVarInt(aWriter, Group);
    Serialization::WriteVarInt(aWriter, Serial);
    Serialization::WriteVarInt(aWriter, Men.size());
    for (const uint32_t cMan : Men)
        Serialization::WriteVarInt(aWriter, cMan);
    Step.Serialize(aWriter);
}

void RequestSquad::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    What = Serialization::ReadVarInt(aReader) & 0xFF;
    Group = Serialization::ReadVarInt(aReader) & 0xFF;
    Serial = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    const uint64_t cCount = ReadCount(aReader);
    Men.clear();
    for (uint64_t i = 0; i < cCount; ++i)
    {
        const uint32_t cMan = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        if (i < kMostMen)
            Men.push_back(cMan);
    }
    Step.Deserialize(aReader);
}
