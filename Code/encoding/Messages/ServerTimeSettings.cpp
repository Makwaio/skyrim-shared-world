#include <Messages/ServerTimeSettings.h>

#include <bit>

void ServerTimeSettings::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    timeModel.Serialize(aWriter);
    aWriter.WriteBits(std::bit_cast<uint32_t>(DaysPassed), 32);
}

void ServerTimeSettings::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    timeModel.Deserialize(aReader);
    uint64_t days = 0;
    aReader.ReadBits(days, 32);
    DaysPassed = std::bit_cast<float>(static_cast<uint32_t>(days));
}
