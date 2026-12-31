#include <Messages/RequestCut.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestCut::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ActorId);
    Serialization::WriteVarInt(aWriter, ById);
    Serialization::WriteVarInt(aWriter, Weapon);
    Serialization::WriteBool(aWriter, IsPower);
    Serialization::WriteVarInt(aWriter, Parts);
    Serialization::WriteVarInt(aWriter, Armor);
    Serialization::WriteVarInt(aWriter, Height);
    Serialization::WriteVarInt(aWriter, Side);
    Serialization::WriteVarInt(aWriter, Way);
}

void RequestCut::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    ActorId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    ById = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Weapon = Serialization::ReadVarInt(aReader) & 0xFF;
    IsPower = Serialization::ReadBool(aReader);
    Parts = Serialization::ReadVarInt(aReader) & 0xFFFF;
    Armor = Serialization::ReadVarInt(aReader) & 0xFFFF;
    Height = Serialization::ReadVarInt(aReader) & 0xFF;
    Side = Serialization::ReadVarInt(aReader) & 0xFF;
    Way = Serialization::ReadVarInt(aReader) & 0xFF;
}
