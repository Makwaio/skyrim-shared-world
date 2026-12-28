#include <Messages/NotifyHome.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

namespace
{
constexpr uint64_t kMost = 1024;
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
}
