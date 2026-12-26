#include <Structs/QuestState.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void QuestState::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Id.Serialize(aWriter);
    aWriter.WriteBits(QuestType, 8);
    Serialization::WriteBool(aWriter, Running);
    Serialization::WriteBool(aWriter, Completed);
    Serialization::WriteVarInt(aWriter, Stages.size());
    for (const uint16_t cStage : Stages)
        aWriter.WriteBits(cStage, 16);
    Serialization::WriteVarInt(aWriter, Objectives.size());
    for (const Objective& objective : Objectives)
    {
        aWriter.WriteBits(objective.Index, 16);
        aWriter.WriteBits(objective.State, 8);
    }
    Serialization::WriteVarInt(aWriter, Roles.size());
    for (const Role& role : Roles)
    {
        aWriter.WriteBits(role.Index, 16);
        role.Target.Serialize(aWriter);
    }
}

void QuestState::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Id.Deserialize(aReader);
    uint64_t value = 0;
    aReader.ReadBits(value, 8);
    QuestType = static_cast<uint8_t>(value);
    Running = Serialization::ReadBool(aReader);
    Completed = Serialization::ReadBool(aReader);

    Stages.clear();
    const uint32_t cStages = ReadCount(aReader);
    for (uint32_t i = 0; i < cStages && i < 1024; ++i)
    {
        value = 0;
        aReader.ReadBits(value, 16);
        Stages.push_back(static_cast<uint16_t>(value));
    }

    Objectives.clear();
    const uint32_t cObjectives = ReadCount(aReader);
    for (uint32_t i = 0; i < cObjectives && i < 1024; ++i)
    {
        Objective objective{};
        value = 0;
        aReader.ReadBits(value, 16);
        objective.Index = static_cast<uint16_t>(value);
        value = 0;
        aReader.ReadBits(value, 8);
        objective.State = static_cast<uint8_t>(value);
        Objectives.push_back(objective);
    }

    Roles.clear();
    const uint32_t cRoles = ReadCount(aReader);
    for (uint32_t i = 0; i < cRoles && i < 1024; ++i)
    {
        Role role{};
        value = 0;
        aReader.ReadBits(value, 16);
        role.Index = static_cast<uint16_t>(value);
        role.Target.Deserialize(aReader);
        Roles.push_back(role);
    }
}
