#include "../../runtime/ps4/audio_ps4.h"
#include <array>
#include <limits>

int main()
{
    std::array<uint8_t, 6 * 256 * 4> planes{};
    std::array<float, 512> out{};
    auto set = [&](unsigned channel, float value)
    {
        uint32_t bits;
        std::memcpy(&bits, &value, 4);
        bits = __builtin_bswap32(bits);
        for (unsigned i = 0; i < 256; ++i)
            std::memcpy(planes.data() + (channel * 256 + i) * 4, &bits, 4);
    };
    ps4audio::Convert(planes.data(), out.data());
    for (float value : out) if (value != 0) return 1;
    set(0, 1);
    ps4audio::Convert(planes.data(), out.data());
    if (std::abs(out[0] - 1.0f / 3) > 0.00001f || out[1] != 0) return 2;
    set(0, 0); set(2, 1);
    ps4audio::Convert(planes.data(), out.data());
    if (std::abs(out[0] - 0.70710678f / 3) > 0.00001f || out[0] != out[1]) return 3;
    for (unsigned c = 0; c < 6; ++c) set(c, 1);
    ps4audio::Convert(planes.data(), out.data());
    for (float value : out) if (value < 0.97f || value > 1) return 4;
    for (unsigned c = 0; c < 6; ++c) set(c, std::numeric_limits<float>::quiet_NaN());
    ps4audio::Convert(planes.data(), out.data());
    for (float value : out) if (value != 0) return 5;
    for (unsigned c = 0; c < 6; ++c) set(c, -10);
    ps4audio::Convert(planes.data(), out.data());
    for (float value : out) if (value != -1) return 6;
}
