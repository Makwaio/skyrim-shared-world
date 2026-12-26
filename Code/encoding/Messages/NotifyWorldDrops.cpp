#include <Messages/NotifyWorldDrops.h>

void NotifyWorldDrops::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    WorldDrop::Write(aWriter, Drops);
}

void NotifyWorldDrops::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);
    WorldDrop::Read(aReader, Drops);
}
