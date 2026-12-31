#include <Messages/NotifySquad.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifySquad::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Leader);
    Serialization::WriteString(aWriter, Who);
    Serialization::WriteVarInt(aWriter, Men.size());
    for (const Man& man : Men)
    {
        Serialization::WriteVarInt(aWriter, man.Id);
        Serialization::WriteVarInt(aWriter, man.Group * 2u + man.IsCalm);
    }
    Serialization::WriteVarInt(aWriter, Groups.size());
    for (const Group& group : Groups)
    {
        Serialization::WriteVarInt(aWriter, group.Id);
        Serialization::WriteVarInt(aWriter, group.Serial);
        Serialization::WriteVarInt(aWriter, group.Steps.size());
        for (const SquadStep& step : group.Steps)
            step.Serialize(aWriter);
    }
}

void NotifySquad::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Leader = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Who = Serialization::ReadString(aReader);
    Men.clear();
    const uint64_t cMen = ReadCount(aReader);
    for (uint64_t i = 0; i < cMen; ++i)
    {
        Man man;
        man.Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        const uint64_t cRest = Serialization::ReadVarInt(aReader);
        man.Group = cRest >> 1 & 0xFF;
        man.IsCalm = cRest & 1;
        Men.push_back(man);
    }
    Groups.clear();
    const uint64_t cGroups = ReadCount(aReader);
    for (uint64_t i = 0; i < cGroups; ++i)
    {
        Group group;
        group.Id = Serialization::ReadVarInt(aReader) & 0xFF;
        group.Serial = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
        const uint64_t cSteps = ReadCount(aReader);
        for (uint64_t j = 0; j < cSteps; ++j)
            group.Steps.emplace_back().Deserialize(aReader);
        Groups.push_back(std::move(group));
    }
}
