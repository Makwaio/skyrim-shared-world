#include <Structs/ReadCount.h>
#include "NotifyActorsKilled.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyActorsKilled::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Actors.size());
    for (const auto& actor : Actors)
    {
        actor.Id.Serialize(aWriter);
        Serialization::WriteBool(aWriter, actor.Strip);
        Serialization::WriteBool(aWriter, actor.HasBody);
        if (actor.HasBody)
            actor.Body.Serialize(aWriter);
        Serialization::WriteBool(aWriter, actor.Alive);
        if (actor.Alive)
        {
            Serialization::WriteBool(aWriter, actor.IsHere);
            Serialization::WriteBool(aWriter, actor.IsGone);
        }
        Serialization::WriteBool(aWriter, actor.HasPlace);
        if (actor.HasPlace)
        {
            actor.Cell.Serialize(aWriter);
            actor.World.Serialize(aWriter);
            actor.Position.Serialize(aWriter);
        }
    }
}

void NotifyActorsKilled::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    const uint64_t cCount = ReadCount(aReader);
    Actors.clear();
    for (uint64_t i = 0; i < cCount && i < 512; ++i)
    {
        Entry entry{};
        entry.Id.Deserialize(aReader);
        entry.Strip = Serialization::ReadBool(aReader);
        entry.HasBody = Serialization::ReadBool(aReader);
        if (entry.HasBody)
            entry.Body.Deserialize(aReader);
        entry.Alive = Serialization::ReadBool(aReader);
        if (entry.Alive)
        {
            entry.IsHere = Serialization::ReadBool(aReader);
            entry.IsGone = Serialization::ReadBool(aReader);
        }
        entry.HasPlace = Serialization::ReadBool(aReader);
        if (entry.HasPlace)
        {
            entry.Cell.Deserialize(aReader);
            entry.World.Deserialize(aReader);
            entry.Position.Deserialize(aReader);
        }
        Actors.push_back(entry);
    }
}
