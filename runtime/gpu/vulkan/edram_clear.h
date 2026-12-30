#pragma once
// Pure EDRAM clear geometry and format-packing helpers.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace vk::edram_clear
{
    inline uint32_t TilesPerRow(uint32_t surfacePitch, uint32_t msaaSamples)
    {
        const uint32_t wide = msaaSamples == 2 ? 1u : 0u;
        return ((surfacePitch << wide) + 79u) / 80u;
    }

    // Half-open EDRAM tile span [fromTile, endTile) covered by a clearing
    // rectangle over [0, acrossSamples) x [0, downSamples) at `fromTile`.
    inline uint32_t EndTileForSampleRect(uint32_t fromTile, uint32_t tilesPerRow, uint32_t downSamples)
    {
        if (!tilesPerRow || !downSamples) return fromTile;
        const uint32_t tilesDown = (downSamples + 15u) / 16u;
        const uint64_t end = uint64_t(fromTile) + uint64_t(tilesPerRow) * uint64_t(tilesDown);
        return end >= UINT32_MAX ? UINT32_MAX : uint32_t(end);
    }

    inline bool TargetInTileRange(uint32_t targetBaseTile, uint32_t fromTile, uint32_t endTile)
    {
        return targetBaseTile >= fromTile && targetBaseTile < endTile;
    }

    inline float ComputeClearDepth(bool hasVertexZ, float vertexZ, bool zScaleOn, float zScale,
                                   bool zOffsetOn, float zOffset, uint32_t rbDepthClear)
    {
        float z = hasVertexZ ? vertexZ : (float(rbDepthClear >> 8) / float(0xFFFFFF));
        if (hasVertexZ)
        {
            if (zScaleOn) z *= zScale;
            if (zOffsetOn) z += zOffset;
        }
        if (!std::isfinite(z)) return 0.0f;
        return std::clamp(z, 0.0f, 1.0f);
    }

    inline uint32_t PackedDepth24(float z)
    {
        return uint32_t(std::lround(double(std::clamp(z, 0.0f, 1.0f)) * 0xFFFFFF));
    }

    // Unpacks a 32-bit EDRAM colour word written through the D24S8 depth/stencil
    // alias for Vulkan colour clears; returns false for unsupported formats.
    inline bool UnpackAliasedClearColor(uint32_t vkFormat, uint32_t packed, float (&rgba)[4])
    {
        // VK_FORMAT_R8G8B8A8_UNORM == 37, VK_FORMAT_R32_SFLOAT == 100
        if (vkFormat == 37u)
        {
            rgba[0] = ((packed >> 16) & 0xFF) / 255.0f;
            rgba[1] = ((packed >>  8) & 0xFF) / 255.0f;
            rgba[2] = ((packed >>  0) & 0xFF) / 255.0f;
            rgba[3] = ((packed >> 24) & 0xFF) / 255.0f;
            return true;
        }
        if (vkFormat == 100u)
        {
            rgba[0] = std::bit_cast<float>(packed);
            rgba[1] = 0.0f;
            rgba[2] = 0.0f;
            rgba[3] = 1.0f;
            return true;
        }
        return false;
    }
}
