#include <Messages/RequestWorldAreas.h>

void RequestWorldAreas::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    AreaChange::Write(aWriter, Changes);
}

void RequestWorldAreas::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);
    AreaChange::Read(aReader, Changes);
}
