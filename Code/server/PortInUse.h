#pragma once

#include <cstdint>

// Whether any program on this PC has this UDP port, IPv4 or IPv6. Windows lets a second server onto the same port and gives it the
// players of the first, so the server has to look by itself before it listens.
bool IsUdpPortTaken(uint16_t aPort) noexcept;
