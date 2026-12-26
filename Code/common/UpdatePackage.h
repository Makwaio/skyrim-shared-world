#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

// A signed update: magic, Ed25519 signature of everything after it, number, size once unpacked, zlib data.
// Made by mapwork/updatepack.py, read by the client's UpdateService. The server only looks at the number.
namespace UpdatePackage
{
constexpr char kMagic[] = "STUPDT01";
constexpr size_t kMagicSize = 8;
constexpr size_t kSignatureSize = 64;
constexpr size_t kBodyOffset = kMagicSize + kSignatureSize;
constexpr size_t kHeaderSize = kBodyOffset + 2 * sizeof(uint32_t);
constexpr size_t kChunkSize = 48 * 1024;
constexpr size_t kMaxSize = 128 * 1024 * 1024;
constexpr uint32_t kFirstWithUpdates = 8; // games before -map8 can't take one

// 8 for "v1.8.4-map8", 0 when there's none
inline uint32_t NumberOf(const char* apVersion) noexcept
{
    const char* pNumber = apVersion ? std::strstr(apVersion, "-map") : nullptr;
    return pNumber ? static_cast<uint32_t>(std::strtoul(pNumber + 4, nullptr, 10)) : 0;
}

inline uint32_t ReadUInt(const std::string& acData, size_t aOffset) noexcept
{
    uint32_t value = 0;
    if (aOffset + sizeof(value) <= acData.size())
        std::memcpy(&value, acData.data() + aOffset, sizeof(value));
    return value;
}

inline uint32_t NumberIn(const std::string& acPackage) noexcept
{
    if (acPackage.size() <= kHeaderSize || std::memcmp(acPackage.data(), kMagic, kMagicSize) != 0)
        return 0;
    return ReadUInt(acPackage, kBodyOffset);
}
} // namespace UpdatePackage
