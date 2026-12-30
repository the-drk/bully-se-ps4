#pragma once
#include <cstdint>

namespace bully::scene
{
    // The four 4x tiles reuse one scratch surface. The final 1x composite
    // occupies the same EDRAM base but has a separate Vulkan image.
    constexpr uint32_t TileColour = 1, TileDepth = 2, Composite = 4;
    constexpr uint32_t All = TileColour | TileDepth | Composite;

    constexpr uint32_t ClearRows(uint32_t mode, uint32_t baseTile, uint32_t pitch,
                                 uint32_t guestMsaa, bool depth, uint64_t lastUse, uint64_t frame)
    {
        if (lastUse == frame) return 0;
        if (pitch == 640 && guestMsaa == 2)
        {
            if (depth) return baseTile == 1280 && (mode & TileDepth) ? 384 : 0;
            return baseTile == 0 && (mode & TileColour) ? 384 : 0;
        }
        if (!depth && baseTile == 0 && pitch == 1280 && guestMsaa == 0 && (mode & Composite))
            return 720;
        return 0;
    }
}
