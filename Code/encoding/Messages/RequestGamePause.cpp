#include <Messages/RequestGamePause.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestGamePause::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteBool(aWriter, IsPaused);
    const size_t cCount = std::min<size_t>(Idle.size(), kMost);
    Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(cCount));
    for (size_t i = 0; i < cCount; ++i)
        Serialization::WriteVarInt(aWriter, Idle[i]);
}

void RequestGamePause::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    IsPaused = Serialization::ReadBool(aReader);
    const size_t cCount = std::min<size_t>(Serialization::ReadVarInt(aReader), kMost);
    Idle.clear();
    for (size_t i = 0; i < cCount; ++i)
        Idle.push_back(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
}
