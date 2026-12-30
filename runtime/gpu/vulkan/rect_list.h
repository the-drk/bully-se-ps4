#pragma once
// Rectangle-list (Xenos DI_PT_RECTLIST) vertex ordering and 4th-corner helpers.
//
// Xenos accepts 3 vertices per rectangle and reconstructs the 4th corner by
// mirroring the diagonal across the right-angle corner:
//   - if v1 is the right angle: v3 = v0 + v2 - v1  (kept as-is)
//   - if v0 is the right angle: rotate to (v2, v0, v1), then v3 = v2 + v1 - v0
//   - if v2 is the right angle: rotate to (v1, v2, v0), then v3 = v1 + v0 - v2
//
// All vertex fetch streams in a rectangle draw MUST share the exact same
// per-rectangle rotation chosen from the position stream, otherwise positions
// rotate while UVs/colors do not (causing misaligned/warped quads).
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace vk::rect_list
{
    enum class Turn : uint8_t
    {
        From0 = 0, // v0 is the right-angle corner -> rotate (v2, v0, v1)
        Keep  = 1, // v1 is the right-angle corner (or non-rectangular) -> keep (v0, v1, v2)
        From2 = 2, // v2 is the right-angle corner -> rotate (v1, v2, v0)
    };

    inline uint32_t FromGuestWord(uint32_t word, uint32_t endian)
    {
        switch (endian & 3u)
        {
        case 1: return ((word & 0x00FF00FFu) << 8) | ((word >> 8) & 0x00FF00FFu); // 8-in-16
        case 2:
#if defined(__GNUC__) || defined(__clang__)
            return __builtin_bswap32(word);                                        // 8-in-32
#else
            return ((word & 0x000000FFu) << 24) | ((word & 0x0000FF00u) << 8) |
                   ((word & 0x00FF0000u) >> 8)  | ((word & 0xFF000000u) >> 24);
#endif
        case 3: return (word >> 16) | (word << 16);                                // 16-in-32
        default: return word;                                                      // none
        }
    }

    inline uint32_t ToGuestWord(uint32_t word, uint32_t endian)
    {
        return FromGuestWord(word, endian);
    }

    struct Detection
    {
        Turn turn = Turn::Keep;
        bool matched = false;
        float span = 0.0f;
    };

    // Inspects words 0 and 1 of 3 consecutive vertices (as floats in `guestEndian`)
    // to determine which vertex holds the right angle of the rectangle.
    inline Detection DetectTurn(const uint32_t* vertices, uint32_t stride, uint32_t rect,
                                uint32_t guestEndian)
    {
        Detection out{};
        if (stride < 2) return out;
        const uint32_t* first = vertices + rect * 3 * stride;
        float x[3], y[3];
        for (uint32_t i = 0; i < 3; i++)
        {
            x[i] = std::bit_cast<float>(FromGuestWord(first[i * stride], guestEndian));
            y[i] = std::bit_cast<float>(FromGuestWord(first[i * stride + 1], guestEndian));
            if (!std::isfinite(x[i]) || !std::isfinite(y[i])) return out;
        }

        const float minX = std::min({ x[0], x[1], x[2] });
        const float maxX = std::max({ x[0], x[1], x[2] });
        const float minY = std::min({ y[0], y[1], y[2] });
        const float maxY = std::max({ y[0], y[1], y[2] });
        const float spanX = maxX - minX;
        const float spanY = maxY - minY;
        if (!(spanX > 0.0f) || !(spanY > 0.0f)) return out;

        const auto exactCorner = [&](uint32_t at) {
            const uint32_t n = (at + 1) % 3, p = (at + 2) % 3;
            return (x[at] == x[n] && y[at] == y[p] && y[at] != y[n] && x[at] != x[p]) ||
                   (y[at] == y[n] && x[at] == x[p] && x[at] != x[n] && y[at] != y[p]);
        };
        uint32_t matchCount = 0;
        uint32_t matchedAt = 1;
        for (uint32_t at = 0; at < 3; at++)
        {
            if (exactCorner(at))
            {
                matchCount++;
                matchedAt = at;
            }
        }
        if (matchCount == 1)
        {
            out.matched = true;
            out.span = spanX + spanY;
            out.turn = matchedAt == 0 ? Turn::From0 : matchedAt == 2 ? Turn::From2 : Turn::Keep;
            return out;
        }

        // Near-axis-aligned right angle (tiny floating-point rounding difference).
        const float tolX = 1e-4f * std::max({ spanX, std::fabs(maxX), std::fabs(minX), 1.0f });
        const float tolY = 1e-4f * std::max({ spanY, std::fabs(maxY), std::fabs(minY), 1.0f });
        const auto nearAxisCorner = [&](uint32_t at) {
            const uint32_t n = (at + 1) % 3, p = (at + 2) % 3;
            return (std::fabs(x[at] - x[n]) <= tolX && std::fabs(y[at] - y[p]) <= tolY &&
                    std::fabs(y[at] - y[n]) > tolY  && std::fabs(x[at] - x[p]) > tolX) ||
                   (std::fabs(y[at] - y[n]) <= tolY && std::fabs(x[at] - x[p]) <= tolX &&
                    std::fabs(x[at] - x[n]) > tolX  && std::fabs(y[at] - y[p]) > tolY);
        };
        matchCount = 0;
        for (uint32_t at = 0; at < 3; at++)
        {
            if (nearAxisCorner(at))
            {
                matchCount++;
                matchedAt = at;
            }
        }
        if (matchCount == 1)
        {
            out.matched = true;
            out.span = spanX + spanY;
            out.turn = matchedAt == 0 ? Turn::From0 : matchedAt == 2 ? Turn::From2 : Turn::Keep;
            return out;
        }

        // Rotated / arbitrary right-angle quad in XY.
        const auto perpCorner = [&](uint32_t at) {
            const uint32_t n = (at + 1) % 3, p = (at + 2) % 3;
            const float ax = x[n] - x[at], ay = y[n] - y[at];
            const float bx = x[p] - x[at], by = y[p] - y[at];
            const float a2 = ax * ax + ay * ay;
            const float b2 = bx * bx + by * by;
            if (!(a2 > 0.0f) || !(b2 > 0.0f)) return false;
            const float dot = ax * bx + ay * by;
            return (dot * dot) <= 1e-5f * a2 * b2;
        };
        matchCount = 0;
        for (uint32_t at = 0; at < 3; at++)
        {
            if (perpCorner(at))
            {
                matchCount++;
                matchedAt = at;
            }
        }
        if (matchCount == 1)
        {
            out.matched = true;
            out.span = spanX + spanY;
            out.turn = matchedAt == 0 ? Turn::From0 : matchedAt == 2 ? Turn::From2 : Turn::Keep;
            return out;
        }

        return out;
    }

    inline void ApplyTurn(uint32_t* vertices, uint32_t stride, uint32_t rect, Turn turn)
    {
        if (!stride || turn == Turn::Keep) return;
        uint32_t* first = vertices + rect * 3 * stride;
        if (turn == Turn::From0)
            std::rotate(first, first + 2 * stride, first + 3 * stride); // (c, a, b)
        else if (turn == Turn::From2)
            std::rotate(first, first + stride, first + 3 * stride);     // (b, c, a)
    }

    // Reconstructs the 4th corner v3 = v0 + v2 - v1 in guest byte order.
    // Equal-word shortcuts (a == b -> c, b == c -> a) preserve packed colors
    // (such as 0xFFFFFFFF white, which is NaN as float32) along horizontal or
    // vertical gradients.
    inline void BuildFourthCorner(uint32_t* vertices, uint32_t stride, uint32_t rect,
                                  uint32_t at, uint32_t guestEndian)
    {
        const uint32_t* v0 = vertices + (rect * 3 + 0) * stride;
        const uint32_t* v1 = vertices + (rect * 3 + 1) * stride;
        const uint32_t* v2 = vertices + (rect * 3 + 2) * stride;
        uint32_t* out = vertices + at * stride;
        for (uint32_t d = 0; d < stride; d++)
        {
            const uint32_t a = FromGuestWord(v0[d], guestEndian);
            const uint32_t b = FromGuestWord(v1[d], guestEndian);
            const uint32_t c = FromGuestWord(v2[d], guestEndian);
            uint32_t value;
            if (a == b) value = c;
            else if (b == c) value = a;
            else
                value = std::bit_cast<uint32_t>(std::bit_cast<float>(a) +
                                                  std::bit_cast<float>(c) -
                                                  std::bit_cast<float>(b));
            out[d] = ToGuestWord(value, guestEndian);
        }
    }
}
