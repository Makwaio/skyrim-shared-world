#include <Messages/NotifyHome.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
constexpr uint64_t kMost = 1024, kMostThings = 256;
}

void NotifyHome::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    for (const auto* pList : {&Shown, &Hidden})
    {
        const uint64_t cCount = std::min<uint64_t>(pList->size(), kMost);
        Serialization::WriteVarInt(aWriter, cCount);
        for (uint64_t i = 0; i < cCount; ++i)
            (*pList)[i].Serialize(aWriter);
    }
    const uint64_t cThings = std::min<uint64_t>(Things.size(), kMostThings);
    Serialization::WriteVarInt(aWriter, cThings);
    for (uint64_t i = 0; i < cThings; ++i)
    {
        Things[i].Base.Serialize(aWriter);
        Things[i].At.Serialize(aWriter);
        Serialization::WriteVarInt(aWriter, Things[i].Turn);
        Things[i].Room.Serialize(aWriter);
    }
}

void NotifyHome::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    for (auto* pList : {&Shown, &Hidden})
    {
        const uint64_t cCount = Serialization::ReadVarInt(aReader);
        if (cCount > kMost)
            return;
        pList->resize(cCount);
        for (auto& id : *pList)
            id.Deserialize(aReader);
    }
    const uint64_t cThings = Serialization::ReadVarInt(aReader);
    if (cThings > kMostThings)
        return;
    Things.resize(cThings);
    for (auto& thing : Things)
    {
        thing.Base.Deserialize(aReader);
        thing.At.Deserialize(aReader);
        thing.Turn = static_cast<uint16_t>(Serialization::ReadVarInt(aReader));
        thing.Room.Deserialize(aReader);
    }
}
