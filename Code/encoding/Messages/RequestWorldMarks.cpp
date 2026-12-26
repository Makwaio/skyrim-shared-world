#include <Messages/RequestWorldMarks.h>

void RequestWorldMarks::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    WorldMark::Write(aWriter, Marks);
}

void RequestWorldMarks::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);
    WorldMark::Read(aReader, Marks);
}
