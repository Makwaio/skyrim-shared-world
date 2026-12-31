#include <Messages/NotifyShadows.h>
#include <Structs/ReadCount.h>

#include <TiltedCore/Serialization.hpp>

#include <algorithm>

using TiltedPhoques::Serialization;

namespace
{
constexpr int32_t kHalfShadow = 1 << 20; // so that no number is below 0
} // namespace

void NotifyShadows::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    const size_t cCount = std::min<size_t>(All.size(), kMost);
    Serialization::WriteVarInt(aWriter, cCount);
    for (size_t i = 0; i < cCount; ++i)
    {
        for (const int32_t cAt : {All[i].X, All[i].Y, All[i].Z})
            Serialization::WriteVarInt(aWriter, static_cast<uint32_t>(std::clamp(cAt, -kHalfShadow, kHalfShadow) + kHalfShadow));
        for (const uint32_t cNumber : {All[i].Who, All[i].Whom, uint32_t{All[i].Does}, uint32_t{All[i].Name}})
            Serialization::WriteVarInt(aWriter, cNumber);
    }
}

void NotifyShadows::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    const auto cNumber = [&]() { return static_cast<uint32_t>(Serialization::ReadVarInt(aReader)); };
    All.clear();
    const uint32_t cCount = std::min(ReadCount(aReader), kMost);
    for (uint32_t i = 0; i < cCount; ++i)
    {
        One& one = All.emplace_back();
        for (int32_t* pAt : {&one.X, &one.Y, &one.Z})
            *pAt = static_cast<int32_t>(std::min<uint32_t>(cNumber(), 2 * kHalfShadow)) - kHalfShadow;
        one.Who = cNumber();
        one.Whom = cNumber();
        one.Does = static_cast<uint8_t>(std::min<uint32_t>(cNumber(), One::kFights));
        one.Name = static_cast<uint8_t>(cNumber());
    }
}
