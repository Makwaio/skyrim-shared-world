#include "NotifyModEffect.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyModEffect::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ActorId);
    Serialization::WriteVarInt(aWriter, What);
    Form.Serialize(aWriter);
    Serialization::WriteString(aWriter, Event);
    Serialization::WriteFloat(aWriter, Time);
}

void NotifyModEffect::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    ActorId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    What = Serialization::ReadVarInt(aReader) & 0xFF;
    Form.Deserialize(aReader);
    Event = Serialization::ReadString(aReader);
    Time = Serialization::ReadFloat(aReader);
}
