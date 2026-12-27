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
    SerializeRoles(aWriter, Roles);
    Serialization::WriteVarInt(aWriter, Journal.size());
    for (const uint16_t cStage : Journal)
        aWriter.WriteBits(cStage, 16);
}

void QuestState::SerializeRoles(TiltedPhoques::Buffer::Writer& aWriter, const TiltedPhoques::Vector<Role>& acRoles) noexcept
{
    Serialization::WriteVarInt(aWriter, acRoles.size());
    for (const Role& role : acRoles)
    {
        aWriter.WriteBits(role.Index, 16);
        role.Target.Serialize(aWriter);
    }
}

void QuestState::DeserializeRoles(TiltedPhoques::Buffer::Reader& aReader, TiltedPhoques::Vector<Role>& aRoles) noexcept
{
    aRoles.clear();
    const uint32_t cRoles = ReadCount(aReader);
    for (uint32_t i = 0; i < cRoles && i < 1024; ++i)
    {
        Role role{};
        uint64_t value = 0;
        aReader.ReadBits(value, 16);
        role.Index = static_cast<uint16_t>(value);
        role.Target.Deserialize(aReader);
        aRoles.push_back(role);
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

    DeserializeRoles(aReader, Roles);

    Journal.clear();
    const uint32_t cJournal = ReadCount(aReader);
    for (uint32_t i = 0; i < cJournal && i < 1024; ++i)
    {
        value = 0;
        aReader.ReadBits(value, 16);
        Journal.push_back(static_cast<uint16_t>(value));
    }
}
