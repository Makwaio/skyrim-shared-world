#include <Messages/NotifyCaptivity.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyCaptivity::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    for (const uint32_t cNumber : {uint32_t{Now}, uint32_t{Why}, Seconds, OreLeft, Ransom})
        Serialization::WriteVarInt(aWriter, cNumber);
    Serialization::WriteBool(aWriter, IsMine);
    Serialization::WriteBool(aWriter, IsHall);
    Law.Serialize(aWriter);
    Cell.Serialize(aWriter);
    At.Serialize(aWriter);
    Gear.Serialize(aWriter);
    Serialization::WriteBool(aWriter, IsChained);
    World.Serialize(aWriter);
    Post.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Reach);
    Serialization::WriteVarInt(aWriter, Partner);
}

void NotifyCaptivity::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    for (uint8_t* pNumber : {&Now, &Why})
        *pNumber = Serialization::ReadVarInt(aReader) & 0xFF;
    for (uint32_t* pNumber : {&Seconds, &OreLeft, &Ransom})
        *pNumber = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    IsMine = Serialization::ReadBool(aReader);
    IsHall = Serialization::ReadBool(aReader);
    Law.Deserialize(aReader);
    Cell.Deserialize(aReader);
    At.Deserialize(aReader);
    Gear.Deserialize(aReader);
    IsChained = Serialization::ReadBool(aReader);
    World.Deserialize(aReader);
    Post.Deserialize(aReader);
    Reach = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Partner = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
