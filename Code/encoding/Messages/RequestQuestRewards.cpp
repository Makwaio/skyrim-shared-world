#include <Structs/ReadCount.h>
#include "RequestQuestRewards.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void QuestReward::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Id);
    aWriter.WriteBits(RewardKind, 8);
    Quest.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Stage);
    Form.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(Count));
    Serialization::WriteString(aWriter, QuestName);
}

void QuestReward::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    uint64_t tmp = 0;
    aReader.ReadBits(tmp, 8);
    RewardKind = tmp & 0xFF;
    Quest.Deserialize(aReader);
    Stage = Serialization::ReadVarInt(aReader) & 0xFFFF;
    Form.Deserialize(aReader);
    Count = static_cast<int32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    QuestName = Serialization::ReadString(aReader);
}

void RequestQuestRewards::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Found.size());
    for (const auto& reward : Found)
        reward.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Received.size());
    for (uint32_t id : Received)
        Serialization::WriteVarInt(aWriter, id);
}

void RequestQuestRewards::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    const uint64_t cFound = ReadCount(aReader);
    Found.clear();
    for (uint64_t i = 0; i < cFound && i < 1024; ++i)
    {
        QuestReward reward{};
        reward.Deserialize(aReader);
        Found.push_back(std::move(reward));
    }
    const uint64_t cReceived = ReadCount(aReader);
    Received.clear();
    for (uint64_t i = 0; i < cReceived && i < 4096; ++i)
        Received.push_back(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
}
