#pragma once

#include "Message.h"
#include <Structs/SquadStep.h>

#include <TiltedCore/Stl.hpp>

// A player tells some of the men they lead what to do, takes men in or lets them go
struct RequestSquad final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestSquad;
    static constexpr size_t kMostMen = 64;

    enum Which : uint8_t
    {
        kRecruit,  // Men come along
        kDismiss,  // Men go their own way
        kOrder,    // Men have Step for their job
        kThen,     // the same after what they're at
        kCalm,     // Men put their weapons away and start no fight
        kDraw,     // and take them out again
        kIsDone,   // Group has done what it was sent for and comes back
        kIsLost,   // Men are dead or haven't been seen for long
        kPower,    // a commander casts the power of their side (BattleService)
        kOutpost,  // Men put up an outpost where their player stands (BattleService)
        kMend,     // and repair what is broken around there
    };

    RequestSquad()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestSquad& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && What == acRhs.What && Group == acRhs.Group && Serial == acRhs.Serial && Men == acRhs.Men && Step == acRhs.Step; }

    uint8_t What{};
    uint8_t Group{};
    uint32_t Serial{}; // of its order, an older one doesn't count any more
    TiltedPhoques::Vector<uint32_t> Men{}; // server ids
    SquadStep Step{};
};
