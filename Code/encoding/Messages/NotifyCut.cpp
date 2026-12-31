#include <Messages/NotifyCut.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyCut::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ActorId);
    Serialization::WriteVarInt(aWriter, Parts);
    Serialization::WriteBool(aWriter, IsOld);
    Serialization::WriteVarInt(aWriter, Way);
    Serialization::WriteVarInt(aWriter, Force);
    Serialization::WriteVarInt(aWriter, Seed);
}

void NotifyCut::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    ActorId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Parts = Serialization::ReadVarInt(aReader) & 0xFFFF;
    IsOld = Serialization::ReadBool(aReader);
    Way = Serialization::ReadVarInt(aReader) & 0xFF;
    Force = Serialization::ReadVarInt(aReader) & 0xFF;
    Seed = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
