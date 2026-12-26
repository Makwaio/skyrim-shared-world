#pragma once

#include <Structs/GameId.h>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Stl.hpp>

// Shared world: something about a place that isn't how the game made it
struct AreaChange
{
    enum Type : uint8_t
    {
        kMoved,   // a loose thing lies somewhere else
        kHidden,  // a script took it away
        kShown,   // a script made it appear
        kCleared, // Id is a location: its boss is dead
        kForget,  // from the server: the place has reset
        kTypeCount
    };
    // One change of each kind per thing, the latest one counts
    enum SlotType : uint8_t
    {
        kPlaceSlot,
        kSwitchSlot,
        kClearedSlot
    };
    static constexpr size_t kPerMessage = 500;

    GameId Id{};
    uint8_t Kind{};
    bool Interior{};
    bool Keep{}; // the game never resets it
    float Position[3]{};
    float Rotation[3]{};

    [[nodiscard]] SlotType Slot() const noexcept { return Kind == kMoved ? kPlaceSlot : Kind == kCleared ? kClearedSlot : kSwitchSlot; }

    bool operator==(const AreaChange& acRhs) const noexcept = default;

    static void Write(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<AreaChange>& acChanges) noexcept;
    static void Read(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<AreaChange>& aChanges) noexcept;
};
