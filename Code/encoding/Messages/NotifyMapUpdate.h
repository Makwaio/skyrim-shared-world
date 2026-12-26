#pragma once

#include "Message.h"
#include <Messages/RequestMapUpdate.h>

#include <TiltedCore/Stl.hpp>

// Shared world: locations for this player's map, and where everyone else is on it
struct NotifyMapUpdate final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyMapUpdate;

    struct PlayerSpot
    {
        TiltedPhoques::String Name{};
        GameId MapWorld{};
        Vector3_NetQuantize Position{};

        bool operator==(const PlayerSpot& acRhs) const noexcept { return Name == acRhs.Name && MapWorld == acRhs.MapWorld && Position == acRhs.Position; }
    };

    NotifyMapUpdate()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyMapUpdate& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Locations == acRhs.Locations && HasPlayers == acRhs.HasPlayers && Players == acRhs.Players; }

    TiltedPhoques::Vector<MapLocation> Locations{};
    bool HasPlayers{}; // Players is the whole list, also when it's empty
    TiltedPhoques::Vector<PlayerSpot> Players{};
};
