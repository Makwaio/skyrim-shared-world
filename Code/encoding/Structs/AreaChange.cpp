#include <Structs/AreaChange.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

#include <cmath>

using TiltedPhoques::Serialization;

void AreaChange::Write(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<AreaChange>& acChanges) noexcept
{
    Serialization::WriteVarInt(aWriter, acChanges.size());
    for (const auto& change : acChanges)
    {
        change.Id.Serialize(aWriter);
        aWriter.WriteBits(change.Kind, 8);
        Serialization::WriteBool(aWriter, change.Interior);
        Serialization::WriteBool(aWriter, change.Keep);
        if (change.Kind != kMoved)
            continue;
        for (const float cValue : change.Position)
            Serialization::WriteFloat(aWriter, cValue);
        for (const float cValue : change.Rotation)
            Serialization::WriteFloat(aWriter, cValue);
    }
}

void AreaChange::Read(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<AreaChange>& aChanges) noexcept
{
    aChanges.clear();
    const uint32_t cCount = ReadCount(aReader);
    for (uint32_t i = 0; i < cCount && i < kPerMessage; ++i)
    {
        AreaChange change{};
        change.Id.Deserialize(aReader);
        uint64_t kind = 0;
        aReader.ReadBits(kind, 8);
        change.Kind = static_cast<uint8_t>(kind);
        change.Interior = Serialization::ReadBool(aReader);
        change.Keep = Serialization::ReadBool(aReader);
        bool valid = change.Kind < kTypeCount;
        if (change.Kind == kMoved)
        {
            for (float& value : change.Position)
            {
                value = Serialization::ReadFloat(aReader);
                valid &= std::isfinite(value) && std::abs(value) < 1000000.f;
            }
            for (float& value : change.Rotation)
            {
                value = Serialization::ReadFloat(aReader);
                valid &= std::isfinite(value) && std::abs(value) < 100.f;
            }
        }
        if (valid)
            aChanges.push_back(change);
    }
}
