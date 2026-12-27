#include "NotifyJoint.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyJoint::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, FromId);
    Serialization::WriteVarInt(aWriter, ToId);
    Form.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Seconds);
}

void NotifyJoint::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    FromId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    ToId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Form.Deserialize(aReader);
    Seconds = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
