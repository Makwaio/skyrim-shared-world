#include <Messages/NotifyWorldAreas.h>

void NotifyWorldAreas::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    AreaChange::Write(aWriter, Changes);
}

void NotifyWorldAreas::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);
    AreaChange::Read(aReader, Changes);
}
