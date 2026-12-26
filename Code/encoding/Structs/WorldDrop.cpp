#include <Structs/WorldDrop.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

#include <cmath>

using TiltedPhoques::Serialization;

void WorldDrop::Write(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<WorldDrop>& acDrops) noexcept
{
    Serialization::WriteVarInt(aWriter, acDrops.size());
    for (const auto& drop : acDrops)
    {
        Serialization::WriteVarInt(aWriter, drop.Id);
        aWriter.WriteBits(drop.Kind, 8);
        if (drop.Kind >= kGone)
            continue;
        Serialization::WriteBool(aWriter, drop.Keep);
        drop.Cell.Serialize(aWriter);
        drop.World.Serialize(aWriter);
        drop.From.Serialize(aWriter);
        for (const float cValue : drop.Position)
            Serialization::WriteFloat(aWriter, cValue);
        for (const float cValue : drop.Rotation)
            Serialization::WriteFloat(aWriter, cValue);
        drop.Item.Serialize(aWriter);
    }
}

void WorldDrop::Read(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<WorldDrop>& aDrops) noexcept
{
    aDrops.clear();
    const uint32_t cCount = ReadCount(aReader);
    for (uint32_t i = 0; i < cCount && i < 256; ++i)
    {
        WorldDrop drop{};
        drop.Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        uint64_t kind = 0;
        aReader.ReadBits(kind, 8);
        drop.Kind = static_cast<uint8_t>(kind);
        if (drop.Kind >= kTypeCount)
            return;
        if (drop.Kind < kGone)
        {
            drop.Keep = Serialization::ReadBool(aReader);
            drop.Cell.Deserialize(aReader);
            drop.World.Deserialize(aReader);
            drop.From.Deserialize(aReader);
            bool good = true;
            for (float& value : drop.Position)
                good &= std::isfinite(value = Serialization::ReadFloat(aReader));
            for (float& value : drop.Rotation)
                good &= std::isfinite(value = Serialization::ReadFloat(aReader));
            drop.Item.Deserialize(aReader);
            if (!good || drop.Item.Count <= 0)
                continue;
        }
        aDrops.push_back(drop);
    }
}
