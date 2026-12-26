#pragma once

#include <Structs/GameId.h>
#include <Structs/Inventory.h>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Stl.hpp>

// Shared world: something lying on the ground that a player dropped, or an enemy lost when it died
struct WorldDrop
{
    enum Type : uint8_t
    {
        kDropped, // just now
        kThere,   // was there already when this player came in: their world save may have it too
        kWasThere, // was picked up a while ago: an older world save may still have it
        kGone,    // someone picked it up
        kTooLate, // to a player who picked up what someone else had taken a moment before
        kTypeCount
    };

    uint32_t Id{}; // picked by the game it was dropped in
    uint8_t Kind{};
    bool Keep{}; // in a place that never resets
    GameId Cell{};  // indoors
    GameId World{}; // outdoors
    GameId From{};  // the NPC that had it, if it wasn't a player
    float Position[3]{};
    float Rotation[3]{};
    Inventory::Entry Item{};

    bool operator==(const WorldDrop& acRhs) const noexcept
    {
        return Id == acRhs.Id && Kind == acRhs.Kind && Keep == acRhs.Keep && Cell == acRhs.Cell && World == acRhs.World && From == acRhs.From && Item == acRhs.Item && std::equal(Position, Position + 3, acRhs.Position) &&
               std::equal(Rotation, Rotation + 3, acRhs.Rotation);
    }

    static void Write(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<WorldDrop>& acDrops) noexcept;
    static void Read(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<WorldDrop>& aDrops) noexcept;
};
