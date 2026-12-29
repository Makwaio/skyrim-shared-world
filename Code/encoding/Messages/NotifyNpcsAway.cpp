#include <Messages/NotifyNpcsAway.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyNpcsAway::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Parts);
    Serialization::WriteVarInt(aWriter, MoreParts);
    Serialization::WriteVarInt(aWriter, TalkDistance);
    Serialization::WriteVarInt(aWriter, Npcs.size());
    for (const auto& npc : Npcs)
    {
        npc.Id.Serialize(aWriter);
        Serialization::WriteBool(aWriter, npc.IsAway);
        Serialization::WriteBool(aWriter, npc.IsVisit);
        if (npc.IsVisit)
        {
            npc.Cell.Serialize(aWriter);
            npc.World.Serialize(aWriter);
            npc.Position.Serialize(aWriter);
            Serialization::WriteVarInt(aWriter, npc.Turn);
        }
    }
}

void NotifyNpcsAway::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Parts = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    MoreParts = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    TalkDistance = Serialization::ReadVarInt(aReader) & 0xFF;
    const uint64_t cCount = ReadCount(aReader);
    Npcs.clear();
    for (uint64_t i = 0; i < cCount && i < 512; ++i)
    {
        Entry entry{};
        entry.Id.Deserialize(aReader);
        entry.IsAway = Serialization::ReadBool(aReader);
        entry.IsVisit = Serialization::ReadBool(aReader);
        if (entry.IsVisit)
        {
            entry.Cell.Deserialize(aReader);
            entry.World.Deserialize(aReader);
            entry.Position.Deserialize(aReader);
            entry.Turn = static_cast<uint16_t>(Serialization::ReadVarInt(aReader) % 360);
        }
        Npcs.push_back(entry);
    }
}