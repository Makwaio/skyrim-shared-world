#include "RequestJoint.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestJoint::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, FromId);
    Serialization::WriteVarInt(aWriter, ToId);
    Form.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Seconds);
}

void RequestJoint::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    FromId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    ToId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Form.Deserialize(aReader);
    Seconds = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
