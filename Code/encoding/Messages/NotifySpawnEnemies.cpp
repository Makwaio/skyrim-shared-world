#include <Structs/ReadCount.h>
#include "NotifySpawnEnemies.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifySpawnEnemies::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Tag.Serialize(aWriter);
    NearId.Serialize(aWriter);
    WorldSpaceId.Serialize(aWriter);
    Position.Serialize(aWriter);
    Serialization::WriteBool(aWriter, WaitForCombat);
    Serialization::WriteVarInt(aWriter, Members.size());
    for (const auto& member : Members)
    {
        member.BaseId.Serialize(aWriter);
        Serialization::WriteVarInt(aWriter, member.Count);
        Serialization::WriteBool(aWriter, member.OnHorse);
    }
}

void NotifySpawnEnemies::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Tag.Deserialize(aReader);
    NearId.Deserialize(aReader);
    WorldSpaceId.Deserialize(aReader);
    Position.Deserialize(aReader);
    WaitForCombat = Serialization::ReadBool(aReader);
    const uint64_t cCount = ReadCount(aReader);
    Members.clear();
    for (uint64_t i = 0; i < cCount && i < 8; ++i)
    {
        Member member{};
        member.BaseId.Deserialize(aReader);
        member.Count = Serialization::ReadVarInt(aReader) & 0xFF;
        member.OnHorse = Serialization::ReadBool(aReader);
        Members.push_back(member);
    }
}
