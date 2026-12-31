#include <Messages/NotifyTakedown.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyTakedown::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Kind);
    Serialization::WriteVarInt(aWriter, How);
    Serialization::WriteVarInt(aWriter, ById);
    Serialization::WriteVarInt(aWriter, VictimId);
    Serialization::WriteBool(aWriter, IsDead);
    for (const float cValue : {X, Y, Z, Yaw, Slope})
        Serialization::WriteFloat(aWriter, cValue);
}

void NotifyTakedown::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Kind = Serialization::ReadVarInt(aReader) & 0xFF;
    How = Serialization::ReadVarInt(aReader) & 0xFF;
    ById = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    VictimId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    IsDead = Serialization::ReadBool(aReader);
    for (float* pValue : {&X, &Y, &Z, &Yaw, &Slope})
        *pValue = Serialization::ReadFloat(aReader);
}
