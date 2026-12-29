#include <Messages/NotifyDragonborn.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
void Write(TiltedPhoques::Buffer::Writer& aWriter, const Vector<GameId>& acIds) noexcept
{
    Serialization::WriteVarInt(aWriter, acIds.size());
    for (const auto& id : acIds)
        id.Serialize(aWriter);
}

void Read(TiltedPhoques::Buffer::Reader& aReader, Vector<GameId>& aIds) noexcept
{
    const uint64_t cCount = ReadCount(aReader);
    aIds.clear();
    for (uint64_t i = 0; i < cCount && i < 256; ++i)
    {
        GameId id{};
        id.Deserialize(aReader);
        aIds.push_back(id);
    }
}
} // namespace

void NotifyDragonborn::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Body.Serialize(aWriter);
    Marker.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Doing);
    Serialization::WriteBool(aWriter, IsMover);
    Serialization::WriteBool(aWriter, HasJump);
    At.Serialize(aWriter);
    Goal.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, PlayerServerId);
    Shout.Serialize(aWriter);
    Write(aWriter, Worn);
    Write(aWriter, Spells);
    Serialization::WriteVarInt(aWriter, Looks);
    Serialization::WriteFloat(aWriter, Height);
    Strike.Serialize(aWriter);
    Serialization::WriteFloat(aWriter, Health);
    Serialization::WriteVarInt(aWriter, Fine.size());
    for (const uint8_t cFine : Fine)
        Serialization::WriteVarInt(aWriter, cFine);
    for (const float cMight : Might)
        Serialization::WriteFloat(aWriter, cMight);
    Serialization::WriteVarInt(aWriter, Task);
    Thing.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Between);
    Serialization::WriteVarInt(aWriter, NotFor.size());
    for (const uint32_t cWho : NotFor)
        Serialization::WriteVarInt(aWriter, cWho);
    Serialization::WriteBool(aWriter, Hand);
    Serialization::WriteVarInt(aWriter, Calls);
}

void NotifyDragonborn::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Body.Deserialize(aReader);
    Marker.Deserialize(aReader);
    Doing = Serialization::ReadVarInt(aReader) & 0xFF;
    IsMover = Serialization::ReadBool(aReader);
    HasJump = Serialization::ReadBool(aReader);
    At.Deserialize(aReader);
    Goal.Deserialize(aReader);
    PlayerServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Shout.Deserialize(aReader);
    Read(aReader, Worn);
    Read(aReader, Spells);
    Looks = Serialization::ReadVarInt(aReader) & 0xFFFF;
    Height = Serialization::ReadFloat(aReader);
    Strike.Deserialize(aReader);
    Health = Serialization::ReadFloat(aReader);
    const uint64_t cCount = ReadCount(aReader);
    Fine.clear();
    for (uint64_t i = 0; i < cCount && i < 256; ++i)
        Fine.push_back(Serialization::ReadVarInt(aReader) & 0xFF);
    for (float& might : Might)
        might = Serialization::ReadFloat(aReader);
    Task = Serialization::ReadVarInt(aReader) & 0xFF;
    Thing.Deserialize(aReader);
    Between = Serialization::ReadVarInt(aReader) & 0xFF;
    const uint64_t cNotFor = ReadCount(aReader);
    NotFor.clear();
    for (uint64_t i = 0; i < cNotFor && i < 256; ++i)
        NotFor.push_back(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    Hand = Serialization::ReadBool(aReader);
    Calls = Serialization::ReadVarInt(aReader) & 0xFF;
}