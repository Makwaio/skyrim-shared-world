#include <Structs/SquadStep.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
// Small on both sides of zero
uint64_t Folded(int32_t aNumber) noexcept
{
    return static_cast<uint32_t>(aNumber) << 1 ^ static_cast<uint32_t>(aNumber >> 31);
}

int32_t Unfolded(uint64_t aNumber) noexcept
{
    const auto cNumber = static_cast<uint32_t>(aNumber & 0xFFFFFFFF);
    return static_cast<int32_t>(cNumber >> 1 ^ (~(cNumber & 1) + 1));
}
} // namespace

void SquadStep::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, What);
    Serialization::WriteVarInt(aWriter, Target);
    for (const int32_t cNumber : {Place, Flag, X, Y, Z, Angle})
        Serialization::WriteVarInt(aWriter, Folded(cNumber));
    Serialization::WriteString(aWriter, Name);
}

void SquadStep::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    What = Serialization::ReadVarInt(aReader) & 0xFF;
    Target = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    for (int32_t* pNumber : {&Place, &Flag, &X, &Y, &Z, &Angle})
        *pNumber = Unfolded(Serialization::ReadVarInt(aReader));
    Name = Serialization::ReadString(aReader);
}
