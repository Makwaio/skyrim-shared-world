#pragma once

#include "Message.h"
#include <Messages/RequestQuestRewards.h>

#include <TiltedCore/Stl.hpp>

// Shared world: quest rewards this player's account doesn't have yet, for their game to give them
struct NotifyQuestRewards final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyQuestRewards;

    NotifyQuestRewards()
        : ServerMessage(Opcode)
    {
    }

    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyQuestRewards& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Rewards == acRhs.Rewards; }

    TiltedPhoques::Vector<QuestReward> Rewards{};
};
