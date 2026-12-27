#pragma once

#include "Message.h"
#include <Structs/QuestState.h>

// Shared world: how far a quest is for everybody together, to a game that is behind
struct NotifyQuestState final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyQuestState;

    NotifyQuestState()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyQuestState& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && State == acRhs.State && JournalOnly == acRhs.JournalOnly; }

    QuestState State{};
    bool JournalOnly{}; // nothing is missing, the lines in the journal are only in another order than the stages in State
};
