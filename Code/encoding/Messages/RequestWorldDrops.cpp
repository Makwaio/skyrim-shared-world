#include <Messages/RequestWorldDrops.h>

void RequestWorldDrops::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    WorldDrop::Write(aWriter, Drops);
}

void RequestWorldDrops::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);
    WorldDrop::Read(aReader, Drops);
}
