#pragma once

struct TESWeather;

struct Sky
{
    static Sky* Get() noexcept;

    static inline bool s_shouldUpdateWeather = true;

    virtual ~Sky();

    void SetWeather(TESWeather* apWeather) noexcept;
    void ForceWeather(TESWeather* apWeather) noexcept;
    void ReleaseWeatherOverride() noexcept;
    // Slowly, or at once when nobody sees it. aHolds: the game doesn't choose another one by itself
    void ChangeWeather(TESWeather* apWeather, bool aHolds, bool aAtOnce) noexcept;
    void ResetWeather() noexcept;

    TESWeather* GetWeather() const noexcept;

    uint8_t unk8[0x48 - 0x8];
    TESWeather* pCurrentWeather;
    uint8_t unk50[0x1B8 - 0x50];
    float weatherPart; // how far it is from the last weather to this one, 1: all of it
    uint8_t unk1BC[0x2C8 - 0x1BC];
};

static_assert(offsetof(Sky, weatherPart) == 0x1B8);
static_assert(sizeof(Sky) == 0x2C8);
