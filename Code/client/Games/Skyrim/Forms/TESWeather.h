#pragma once

#include <forms/TESForm.h>

struct TESWeather : TESForm
{
    // Neither rain nor snow: pleasant or cloudy (DATA, flags)
    [[nodiscard]] bool IsCalm() const noexcept { return (reinterpret_cast<const uint8_t*>(this)[0x664 + 0xB] & 0x3) != 0; }
};
