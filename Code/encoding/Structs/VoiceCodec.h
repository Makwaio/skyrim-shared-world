#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

// Speech over the network: 16000 samples a second, one channel, IMA ADPCM (half a byte per sample, 8 KB per second).
// The first four bytes are the first sample and the step the decoder starts with.
namespace VoiceCodec
{
constexpr uint32_t kRate = 16000;

namespace Detail
{
constexpr int kSteps[89] = {7,    8,    9,    10,   11,   12,   13,   14,   16,   17,   19,   21,   23,   25,   28,    31,    34,    37,    41,    45,    50,    55,    60,
                            66,   73,   80,   88,   97,   107,  118,  130,  143,  157,  173,  190,  209,  230,  253,   279,   307,   337,   371,   408,   449,   494,   544,
                            598,  658,  724,  796,  876,  963,  1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,
                            5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr int kIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

struct State
{
    int Sample{};
    int Step{};

    int Decode(int aCode) noexcept
    {
        const int cStep = kSteps[Step];
        const int cDiff = (cStep >> 3) + ((aCode & 4) ? cStep : 0) + ((aCode & 2) ? cStep >> 1 : 0) + ((aCode & 1) ? cStep >> 2 : 0);
        Sample = std::clamp(Sample + ((aCode & 8) ? -cDiff : cDiff), -32768, 32767);
        Step = std::clamp(Step + kIndex[aCode & 7], 0, 88);
        return Sample;
    }

    int Encode(int aSample) noexcept
    {
        int step = kSteps[Step], diff = aSample - Sample, code = 0;
        if (diff < 0)
        {
            code = 8;
            diff = -diff;
        }
        for (int bit = 4; bit; bit >>= 1, step >>= 1)
        {
            if (diff >= step)
            {
                code |= bit;
                diff -= step;
            }
        }
        Decode(code);
        return code;
    }
};
} // namespace Detail

inline std::string Encode(const int16_t* apSamples, size_t aCount)
{
    std::string out;
    if (!aCount)
        return out;
    out.reserve(4 + aCount / 2 + 1);
    Detail::State state{apSamples[0], 0};
    out.push_back(static_cast<char>(apSamples[0] & 0xFF));
    out.push_back(static_cast<char>((apSamples[0] >> 8) & 0xFF));
    out.append(2, '\0');
    for (size_t i = 0; i < aCount; i += 2)
    {
        const int cLow = state.Encode(apSamples[i]);
        const int cHigh = state.Encode(i + 1 < aCount ? apSamples[i + 1] : apSamples[i]);
        out.push_back(static_cast<char>(cLow | (cHigh << 4)));
    }
    return out;
}

inline std::vector<int16_t> Decode(const std::string& acData)
{
    std::vector<int16_t> out;
    if (acData.size() < 5)
        return out;
    const auto at = [&](size_t aIndex) { return static_cast<uint8_t>(acData[aIndex]); };
    Detail::State state{static_cast<int16_t>(at(0) | (at(1) << 8)), std::min<int>(at(2), 88)};
    out.reserve((acData.size() - 4) * 2);
    for (size_t i = 4; i < acData.size(); ++i)
    {
        out.push_back(static_cast<int16_t>(state.Decode(at(i) & 15)));
        out.push_back(static_cast<int16_t>(state.Decode(at(i) >> 4)));
    }
    return out;
}
} // namespace VoiceCodec