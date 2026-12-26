#include <Messages/NotifyWorldMarks.h>

void NotifyWorldMarks::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    WorldMark::Write(aWriter, Marks);
}

void NotifyWorldMarks::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);
    WorldMark::Read(aReader, Marks);
}
