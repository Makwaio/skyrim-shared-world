#include <Structs/WorldMark.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

#include <bit>

using TiltedPhoques::Serialization;

void WorldMark::Write(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<WorldMark>& acMarks) noexcept
{
    Serialization::WriteVarInt(aWriter, acMarks.size());
    for (const auto& mark : acMarks)
    {
        mark.Id.Serialize(aWriter);
        aWriter.WriteBits(mark.Kind, 8);
        Serialization::WriteBool(aWriter, mark.Keep);
        Serialization::WriteBool(aWriter, mark.Interior);
        aWriter.WriteBits(mark.Turns, 8);
        if (mark.Kind == kRolled)
            mark.Base.Serialize(aWriter);
        if (mark.Kind == kScript)
            Serialization::WriteString(aWriter, mark.State);
        if (mark.Kind == kValue || mark.Kind == kScript)
            aWriter.WriteBits(std::bit_cast<uint32_t>(mark.Value), 32);
    }
}

void WorldMark::Read(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<WorldMark>& aMarks) noexcept
{
    aMarks.clear();
    const uint32_t cCount = ReadCount(aReader);
    for (uint32_t i = 0; i < cCount && i < 2048; ++i)
    {
        WorldMark mark{};
        mark.Id.Deserialize(aReader);
        uint64_t kind = 0;
        aReader.ReadBits(kind, 8);
        mark.Kind = static_cast<uint8_t>(kind);
        mark.Keep = Serialization::ReadBool(aReader);
        mark.Interior = Serialization::ReadBool(aReader);
        uint64_t turns = 0;
        aReader.ReadBits(turns, 8);
        mark.Turns = static_cast<uint8_t>(turns % 3);
        if (mark.Kind == kRolled)
            mark.Base.Deserialize(aReader);
        if (mark.Kind == kScript)
            mark.State = Serialization::ReadString(aReader);
        if (mark.Kind == kValue || mark.Kind == kScript)
        {
            uint64_t value = 0;
            aReader.ReadBits(value, 32);
            mark.Value = std::bit_cast<float>(static_cast<uint32_t>(value));
        }
        if (mark.Kind < kTypeCount)
            aMarks.push_back(mark);
    }
}
