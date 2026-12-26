#include "RequestModPack.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestModPack::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Number);
    Serialization::WriteVarInt(aWriter, PartNumber);
    Serialization::WriteVarInt(aWriter, PartSize);
    Serialization::WriteVarInt(aWriter, Have.size());
    for (const auto& key : Have)
        Serialization::WriteString(aWriter, key);
}

void RequestModPack::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Number = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    PartNumber = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    PartSize = Serialization::ReadVarInt(aReader);
    const auto cCount = std::min<uint64_t>(Serialization::ReadVarInt(aReader), 20000);
    for (uint64_t i = 0; i < cCount; ++i)
        Have.push_back(Serialization::ReadString(aReader));
}
