#include <Messages/NotifyRuins.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyRuins::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteBool(aWriter, IsAll);
    Serialization::WriteVarInt(aWriter, Entries.size());
    for (const Entry& entry : Entries)
    {
        aWriter.WriteBits(entry.Building, 16);
        aWriter.WriteBits(entry.Look, 4);
        aWriter.WriteBits(entry.Fire, 2);
        aWriter.WriteBits((entry.Smokes ? 1 : 0) | (entry.IsWorkedOn ? 2 : 0), 2);
        aWriter.WriteBits(entry.Health, 8);
    }
}

void NotifyRuins::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);
    IsAll = Serialization::ReadBool(aReader);
    const uint32_t cCount = ReadCount(aReader);
    Entries.clear();
    for (uint32_t i = 0; i < cCount; ++i)
    {
        uint64_t building{}, look{}, fire{}, flags{}, health{};
        aReader.ReadBits(building, 16);
        aReader.ReadBits(look, 4);
        aReader.ReadBits(fire, 2);
        aReader.ReadBits(flags, 2);
        aReader.ReadBits(health, 8);
        Entries.push_back({static_cast<uint16_t>(building), static_cast<uint8_t>(look), static_cast<uint8_t>(fire), (flags & 1) != 0, (flags & 2) != 0, static_cast<uint8_t>(health)});
    }
}
