#pragma once

#include "Message.h"
#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>

#include <TiltedCore/Stl.hpp>

// Shared world: a location on the map someone knows about
struct MapLocation
{
    GameId Marker{};
    bool CanTravel{}; // discovered (fast travel works), otherwise only shown

    bool operator==(const MapLocation& acRhs) const noexcept { return Marker == acRhs.Marker && CanTravel == acRhs.CanTravel; }

    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;
};

// Shared world: locations this player's game just got on its map, and where the player is on the map
struct RequestMapUpdate final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestMapUpdate;

    RequestMapUpdate()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestMapUpdate& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && Found == acRhs.Found && HasPosition == acRhs.HasPosition && MapWorld == acRhs.MapWorld && Position == acRhs.Position;
    }

    TiltedPhoques::Vector<MapLocation> Found{};
    bool HasPosition{};
    GameId MapWorld{}; // the worldspace whose map they're on
    Vector3_NetQuantize Position{};
};
