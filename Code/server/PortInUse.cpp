#include <PortInUse.h>

#ifdef _WIN32
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <iphlpapi.h>
#include <vector>
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

namespace
{
template <class TTable> bool IsInTable(const uint16_t aPort, const ULONG aFamily) noexcept
{
    DWORD size = 0;
    GetExtendedUdpTable(nullptr, &size, FALSE, aFamily, UDP_TABLE_OWNER_PID, 0);
    std::vector<uint8_t> buffer(size + 4096);
    size = static_cast<DWORD>(buffer.size());
    if (GetExtendedUdpTable(buffer.data(), &size, FALSE, aFamily, UDP_TABLE_OWNER_PID, 0) != NO_ERROR)
        return false;
    const auto* pTable = reinterpret_cast<const TTable*>(buffer.data());
    for (DWORD i = 0; i < pTable->dwNumEntries; ++i)
    {
        if (ntohs(static_cast<u_short>(pTable->table[i].dwLocalPort)) == aPort)
            return true;
    }
    return false;
}
} // namespace

bool IsUdpPortTaken(const uint16_t aPort) noexcept
{
    return IsInTable<MIB_UDPTABLE_OWNER_PID>(aPort, AF_INET) || IsInTable<MIB_UDP6TABLE_OWNER_PID>(aPort, AF_INET6);
}
#else
bool IsUdpPortTaken(uint16_t) noexcept
{
    return false; // a second server can't take the port there
}
#endif
