#pragma once

#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <algorithm>

// How many things follow in a message. Each of them takes at least a byte, so a damaged message can't ask for more
// than there is left of it (it used to end in a crash, or a loop that never does).
inline uint32_t ReadCount(TiltedPhoques::Buffer::Reader& aReader, size_t aPerByte = 1) noexcept
{
    const uint64_t cCount = TiltedPhoques::Serialization::ReadVarInt(aReader);
    const size_t cSize = aReader.GetBuffer()->GetSize(), cAt = aReader.GetBytePosition();
    return static_cast<uint32_t>(std::min<uint64_t>(cCount, cSize > cAt ? (cSize - cAt) * aPerByte : 0));
}
