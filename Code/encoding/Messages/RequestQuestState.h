#pragma once

#include "Message.h"
#include <Structs/QuestState.h>

// Shared world: how far a quest is in this game, once nothing has happened in it for a while
struct RequestQuestState final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestQuestState;

    RequestQuestState()
        : ClientMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const RequestQuestState& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && State == acRhs.State; }

    QuestState State{};
};
