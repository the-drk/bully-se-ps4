#pragma once
#include <cstdint>

namespace ps4input
{
    struct Pad
    {
        uint16_t buttons = 0;
        uint8_t leftTrigger = 0, rightTrigger = 0;
        int16_t leftX = 0, leftY = 0, rightX = 0, rightY = 0;
    };

    // DS4's unsigned axes have their neutral at 128; XInput points up on Y.
    constexpr int16_t Axis(uint8_t value, bool invert = false)
    {
        const int delta = int(value) - 128;
        const int axis = delta < 0 ? delta * 256 : delta * 32767 / 127;
        return int16_t(invert ? (axis == -32768 ? 32767 : -axis) : axis);
    }

    constexpr uint16_t Buttons(uint32_t b)
    {
        return uint16_t(((b & 0x10) ? 0x0001 : 0) | ((b & 0x40) ? 0x0002 : 0) |
            ((b & 0x80) ? 0x0004 : 0) | ((b & 0x20) ? 0x0008 : 0) |
            ((b & 0x08) ? 0x0010 : 0) | ((b & 0x100000) ? 0x0020 : 0) |
            ((b & 0x02) ? 0x0040 : 0) | ((b & 0x04) ? 0x0080 : 0) |
            ((b & 0x400) ? 0x0100 : 0) | ((b & 0x800) ? 0x0200 : 0) |
            ((b & 0x4000) ? 0x1000 : 0) | ((b & 0x2000) ? 0x2000 : 0) |
            ((b & 0x8000) ? 0x4000 : 0) | ((b & 0x1000) ? 0x8000 : 0));
    }

    // XInput motor speeds are 0..65535; the DualShock 4's are 0..255. Any
    // non-zero request stays at least 1 so a light pulse is not dropped.
    constexpr uint8_t Motor(uint16_t speed)
    {
        const uint32_t scaled = (uint32_t(speed) + 128u) >> 8;
        return speed == 0 ? uint8_t(0) : uint8_t(scaled == 0 ? 1u : (scaled > 255u ? 255u : scaled));
    }

    bool Poll(uint32_t user, Pad& pad);
    bool Connected(uint32_t user);
    // Player one only; false when no pad is open. Repeated values are not resent.
    bool Rumble(uint32_t user, uint16_t left, uint16_t right);
}
