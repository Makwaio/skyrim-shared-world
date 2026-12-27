#include <Structs/ReadCount.h>
#include "NotifyMapUpdate.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyMapUpdate::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Locations.size());
    for (const auto& location : Locations)
        location.Serialize(aWriter);
    Serialization::WriteBool(aWriter, HasPlayers);
    Serialization::WriteVarInt(aWriter, Players.size());
    for (const auto& player : Players)
    {
        Serialization::WriteString(aWriter, player.Name);
        player.MapWorld.Serialize(aWriter);
        player.Position.Serialize(aWriter);
        Serialization::WriteBool(aWriter, player.IsDragonborn);
        Serialization::WriteBool(aWriter, player.IsDangerous);
    }
}

void NotifyMapUpdate::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    const uint64_t cCount = ReadCount(aReader);
    Locations.clear();
    for (uint64_t i = 0; i < cCount && i < 2048; ++i)
    {
        MapLocation location{};
        location.Deserialize(aReader);
        Locations.push_back(location);
    }
    HasPlayers = Serialization::ReadBool(aReader);
    const uint64_t cPlayers = ReadCount(aReader);
    Players.clear();
    for (uint64_t i = 0; i < cPlayers && i < 256; ++i)
    {
        PlayerSpot player{};
        player.Name = Serialization::ReadString(aReader);
        player.MapWorld.Deserialize(aReader);
        player.Position.Deserialize(aReader);
        player.IsDragonborn = Serialization::ReadBool(aReader);
        player.IsDangerous = Serialization::ReadBool(aReader);
        Players.push_back(std::move(player));
    }
}
