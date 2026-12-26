#include "NotifyWorldSaveRequest.h"

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void NotifyWorldSaveRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, TransferId);
}

void NotifyWorldSaveRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    TransferId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
