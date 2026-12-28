#pragma once

#include <Windows.h>
#include <cstdint>

// Windows' old sound library (XAudio2 2.7) stops by itself when the sound output is gone: a headset that switches off, another
// device. An order "carry out" can still be waiting in its list then. Its own thread leaves those out, but once that has ended
// whoever starts the next sound works through the list, doesn't look, and reads from nothing (28/12 07:42, a trader's coins).
// This does what its own thread does: it leaves the order out. There may be no sound until Skyrim starts again, but it goes on.
inline bool SkipStaleSoundOrder(PEXCEPTION_POINTERS apInfo) noexcept
{
    const auto& record = *apInfo->ExceptionRecord;
    if (record.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || record.NumberParameters < 2 || record.ExceptionInformation[0] != 0 || record.ExceptionInformation[1] != 0)
        return false;

    // mov rax, [rcx]; mov rdx, rbx; call [rax]; cmp dword ptr [rbx+8], 5
    static constexpr uint8_t kRunsOrder[]{0x48, 0x8B, 0x01, 0x48, 0x8B, 0xD3, 0xFF, 0x10, 0x83, 0x7B, 0x08, 0x05};
    constexpr DWORD64 kBehindCall = 8;
    constexpr int32_t kCarryOut = 3;
    auto& context = *apInfo->ContextRecord;
    const auto* pCode = reinterpret_cast<const uint8_t*>(context.Rip);
    for (size_t i = 0; i < sizeof(kRunsOrder); ++i)
    {
        if (pCode[i] != kRunsOrder[i])
            return false;
    }
    if (context.Rcx != 0 || context.Rbx == 0 || *reinterpret_cast<const int32_t*>(context.Rbx) != kCarryOut)
        return false;

    context.Rax = 0; // S_OK
    context.Rip += kBehindCall;
    return true;
}
