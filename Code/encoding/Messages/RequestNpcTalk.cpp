#include <Messages/RequestNpcTalk.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestNpcTalk::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ServerId);
    Serialization::WriteString(aWriter, Text);
    Serialization::WriteString(aWriter, Name);
    Serialization::WriteString(aWriter, Race);
    Serialization::WriteBool(aWriter, IsFemale);
    Serialization::WriteBool(aWriter, IsFighting);
    Serialization::WriteString(aWriter, PlayerRace);
    Serialization::WriteBool(aWriter, IsPlayerFemale);
    Serialization::WriteString(aWriter, Place);
    Serialization::WriteString(aWriter, Nearby);
    Serialization::WriteString(aWriter, Traits);
    Serialization::WriteString(aWriter, Carries);
    Serialization::WriteBool(aWriter, IsEvent);
    Serialization::WriteString(aWriter, Has);
}

void RequestNpcTalk::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Text = Serialization::ReadString(aReader);
    Name = Serialization::ReadString(aReader);
    Race = Serialization::ReadString(aReader);
    IsFemale = Serialization::ReadBool(aReader);
    IsFighting = Serialization::ReadBool(aReader);
    PlayerRace = Serialization::ReadString(aReader);
    IsPlayerFemale = Serialization::ReadBool(aReader);
    Place = Serialization::ReadString(aReader);
    Nearby = Serialization::ReadString(aReader);
    Traits = Serialization::ReadString(aReader);
    Carries = Serialization::ReadString(aReader);
    IsEvent = Serialization::ReadBool(aReader);
    Has = Serialization::ReadString(aReader);
}
