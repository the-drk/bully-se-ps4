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

    // Recognise a complete scene, then the full-size resolves seen before
    // the HUD. The duplicate at draw 2 does not advance the sequence.
    struct CompositePass
    {
        uint64_t frame = UINT64_MAX;
        uint32_t scene = 0, front = 0, tiles = 0, draws = 0;

        constexpr void Tile(uint64_t now, uint32_t address, uint32_t x, uint32_t y,
                            uint32_t width, uint32_t height)
        {
            if (now != frame || scene != address || (!x && !y))
                *this = { now, address };
            if ((x == 0 || x == 640) && (y == 0 || y == 384) &&
                width == 640 && height == (y ? 336u : 384u))
                tiles |= 1u << ((x ? 1 : 0) + (y ? 2 : 0));
        }

        constexpr bool Ready(uint64_t now) const
        {
            return frame == now && tiles == 15 && scene;
        }

        constexpr bool BeforeHud(uint64_t now, uint32_t destination, uint64_t count)
        {
            if (!Ready(now) || destination == scene || !destination) return false;
            if (count == 1 && !draws) front = destination;
            if (destination != front || count != draws + 1) return false;
            return ++draws == 3;
        }
    };
}
