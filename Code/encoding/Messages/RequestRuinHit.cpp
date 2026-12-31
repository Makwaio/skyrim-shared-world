#include <Messages/RequestRuinHit.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void RequestRuinHit::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(Building, 16);
    aWriter.WriteBits(What, 8);
    Serialization::WriteFloat(aWriter, Damage);
}

void RequestRuinHit::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);
    uint64_t building{}, what{};
    aReader.ReadBits(building, 16);
    aReader.ReadBits(what, 8);
    Building = static_cast<uint16_t>(building);
    What = static_cast<uint8_t>(what);
    Damage = Serialization::ReadFloat(aReader);
}
