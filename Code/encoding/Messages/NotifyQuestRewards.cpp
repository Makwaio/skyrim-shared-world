#include <Structs/ReadCount.h>
#include "NotifyQuestRewards.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyQuestRewards::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Rewards.size());
    for (const auto& reward : Rewards)
        reward.Serialize(aWriter);
}

void NotifyQuestRewards::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    const uint64_t cCount = ReadCount(aReader);
    Rewards.clear();
    for (uint64_t i = 0; i < cCount && i < 1024; ++i)
    {
        QuestReward reward{};
        reward.Deserialize(aReader);
        Rewards.push_back(std::move(reward));
    }
}
