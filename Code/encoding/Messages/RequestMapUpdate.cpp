#include <Structs/ReadCount.h>
#include "RequestMapUpdate.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void MapLocation::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Marker.Serialize(aWriter);
    Serialization::WriteBool(aWriter, CanTravel);
}

void MapLocation::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Marker.Deserialize(aReader);
    CanTravel = Serialization::ReadBool(aReader);
}

void RequestMapUpdate::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Found.size());
    for (const auto& location : Found)
        location.Serialize(aWriter);
    Serialization::WriteBool(aWriter, HasPosition);
    MapWorld.Serialize(aWriter);
    Position.Serialize(aWriter);
}

void RequestMapUpdate::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    const uint64_t cCount = ReadCount(aReader);
    Found.clear();
    for (uint64_t i = 0; i < cCount && i < 2048; ++i)
    {
        MapLocation location{};
        location.Deserialize(aReader);
        Found.push_back(location);
    }
    HasPosition = Serialization::ReadBool(aReader);
    MapWorld.Deserialize(aReader);
    Position.Deserialize(aReader);
}
