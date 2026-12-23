#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

namespace ps4audio
{
    // Guest channel order: FL FR FC LFE BL BR. Fold centre/surround at
    // -3 dB and LFE at -6 dB, with headroom for correlated full-scale input.
    inline float Sample(const uint8_t* source)
    {
        uint32_t bits;
        std::memcpy(&bits, source, 4);
        bits = __builtin_bswap32(bits);
        float value;
        std::memcpy(&value, &bits, 4);
        return std::isfinite(value) ? value : 0.0f;
    }
    inline float Clamp(float value)
    {
        return value < -1.0f ? -1.0f : value > 1.0f ? 1.0f : value;
    }
    inline void Convert(const uint8_t* planes, float* stereo)
    {
        for (unsigned s = 0; s < 256; ++s)
        {
            float c[6];
            for (unsigned ch = 0; ch < 6; ++ch) c[ch] = Sample(planes + (ch * 256 + s) * 4);
            stereo[s * 2] = Clamp((c[0] + 0.70710678f * (c[2] + c[4]) + 0.5f * c[3]) / 3.0f);
            stereo[s * 2 + 1] = Clamp((c[1] + 0.70710678f * (c[2] + c[5]) + 0.5f * c[3]) / 3.0f);
        }
    }
    bool Open();
    unsigned QueuedFrames();
    void Write(const uint8_t* guestPlanes);
}
