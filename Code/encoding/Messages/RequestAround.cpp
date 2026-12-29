#include <Messages/RequestAround.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestAround::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    CellId.Serialize(aWriter);
    WorldSpaceId.Serialize(aWriter);
    Center.Serialize(aWriter);
    Serialization::WriteBool(aWriter, IsInFight);
    Serialization::WriteBool(aWriter, IsAll);
    Serialization::WriteVarInt(aWriter, Minutes);
    Weather.Serialize(aWriter);
    const size_t cCount = std::min<size_t>(People.size(), kMost);
    Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(cCount));
    for (size_t i = 0; i < cCount; ++i)
    {
        const Seen& cSeen = People[i];
        Serialization::WriteVarInt(aWriter, cSeen.Id);
        Serialization::WriteVarInt(aWriter, cSeen.Epoch);
        Serialization::WriteVarInt(aWriter, cSeen.Flags);
        cSeen.Position.Serialize(aWriter);
        Serialization::WriteVarInt(aWriter, cSeen.Wears);
        Serialization::WriteVarInt(aWriter, cSeen.Odd);
        Serialization::WriteVarInt(aWriter, cSeen.Head);
        Serialization::WriteVarInt(aWriter, cSeen.Hips);
    }
    const size_t cHangs = std::min<size_t>(Hangs.size(), kMostHangs);
    Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(cHangs));
    for (size_t i = 0; i < cHangs; ++i)
    {
        Hangs[i].FormId.Serialize(aWriter);
        Hangs[i].Position.Serialize(aWriter);
        Serialization::WriteVarInt(aWriter, Hangs[i].Step);
        Serialization::WriteVarInt(aWriter, Hangs[i].End);
        Serialization::WriteVarInt(aWriter, Hangs[i].Took);
    }
    const size_t cThings = std::min<size_t>(Things.size(), kMostThings);
    Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(cThings));
    for (size_t i = 0; i < cThings; ++i)
    {
        Things[i].FormId.Serialize(aWriter);
        Serialization::WriteVarInt(aWriter, Things[i].Kind);
        Serialization::WriteVarInt(aWriter, Things[i].Tries);
        Serialization::WriteVarInt(aWriter, Things[i].Took);
    }
}

void RequestAround::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    CellId.Deserialize(aReader);
    WorldSpaceId.Deserialize(aReader);
    Center.Deserialize(aReader);
    IsInFight = Serialization::ReadBool(aReader);
    IsAll = Serialization::ReadBool(aReader);
    Minutes = static_cast<uint16_t>(Serialization::ReadVarInt(aReader));
    Weather.Deserialize(aReader);
    People.clear();
    const uint64_t cCount = Serialization::ReadVarInt(aReader);
    if (cCount > kMost)
    {
        IsAll = false;
        return;
    }
    People.resize(cCount);
    for (Seen& seen : People)
    {
        seen.Id = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        seen.Epoch = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        seen.Flags = static_cast<uint32_t>(Serialization::ReadVarInt(aReader));
        seen.Position.Deserialize(aReader);
        seen.Wears = static_cast<uint16_t>(Serialization::ReadVarInt(aReader));
        seen.Odd = static_cast<uint8_t>(Serialization::ReadVarInt(aReader));
        seen.Head = static_cast<uint8_t>(Serialization::ReadVarInt(aReader));
        seen.Hips = static_cast<uint8_t>(Serialization::ReadVarInt(aReader));
    }
    Hangs.clear();
    const uint64_t cHangs = Serialization::ReadVarInt(aReader);
    if (cHangs > kMostHangs)
        return;
    Hangs.resize(cHangs);
    for (Hang& hang : Hangs)
    {
        hang.FormId.Deserialize(aReader);
        hang.Position.Deserialize(aReader);
        hang.Step = static_cast<uint8_t>(Serialization::ReadVarInt(aReader));
        hang.End = static_cast<uint8_t>(Serialization::ReadVarInt(aReader));
        hang.Took = static_cast<uint16_t>(Serialization::ReadVarInt(aReader));
    }
    Things.clear();
    const uint64_t cThings = Serialization::ReadVarInt(aReader);
    if (cThings > kMostThings)
        return;
    Things.resize(cThings);
    for (Thing& thing : Things)
    {
        thing.FormId.Deserialize(aReader);
        thing.Kind = static_cast<uint8_t>(Serialization::ReadVarInt(aReader));
        thing.Tries = static_cast<uint8_t>(Serialization::ReadVarInt(aReader));
        thing.Took = static_cast<uint16_t>(Serialization::ReadVarInt(aReader));
    }
}
