#pragma once

#include "Message.h"
#include <Structs/SquadStep.h>

#include <TiltedCore/Stl.hpp>

// Whom a player leads and what each group of them is doing, all of it each time. Without men they lead nobody any more
struct NotifySquad final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifySquad;
    static constexpr size_t kMostMen = 50, kMostGroups = 12, kMostSteps = 4;

    struct Man
    {
        bool operator==(const Man&) const noexcept = default;

        uint32_t Id{};    // server id
        uint8_t Group{};  // 0: with their player
        bool IsCalm{};    // told to put the weapon away
    };
    struct Group
    {
        bool operator==(const Group&) const noexcept = default;

        uint8_t Id{};      // 1 and up, 0 has no job
        uint32_t Serial{}; // another one when they're told again
        TiltedPhoques::Vector<SquadStep> Steps{};
    };

    NotifySquad()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifySquad& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Leader == acRhs.Leader && Who == acRhs.Who && Men == acRhs.Men && Groups == acRhs.Groups; }

    uint32_t Leader{};         // server id of the player's character
    TiltedPhoques::String Who; // and what they're called
    TiltedPhoques::Vector<Man> Men{};
    TiltedPhoques::Vector<Group> Groups{};
};
