#pragma once

#include "Message.h"

// What a game has to say about an execution, see NotifyExecution
struct RequestExecution final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestExecution;

    enum What : uint8_t
    {
        kUseBlock, // this player wants to use the block of City, on whoever they lead
        kNotThem,  // whoever Who is can't be part of it: a child, needed by a quest, busy with a fight
        kFight,    // whoever has the axe, or the guard beside them, is in a fight
        kSpare,    // this player wants Who to live
        kTest,     // Who on the block, By with the axe (0: a guard). Once more with others while people gather: they stand in the line too. Only on a test server
        kMax,
    };

    RequestExecution()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestExecution& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Kind == acRhs.Kind && City == acRhs.City && Who == acRhs.Who && By == acRhs.By; }

    uint8_t Kind{};
    uint8_t City{};
    uint32_t Who{}, By{};
};
