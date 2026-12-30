#include "gpu/vulkan/edram_clear.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>

static bool Approx(float a, float b, float eps = 1e-5f)
{
    return std::fabs(a - b) <= eps;
}

int main()
{
    // TilesPerRow: 80 samples/tile wide; 2x/4x MSAA doubles columns in 2x (Wait: msaa=2 -> 4x? msaa=1 -> 2x).
    assert(vk::edram_clear::TilesPerRow(1280, 0) == 16);
    assert(vk::edram_clear::TilesPerRow(640, 0) == 8);
    assert(vk::edram_clear::TilesPerRow(320, 0) == 4);
    assert(vk::edram_clear::TilesPerRow(1040, 0) == 13);

    // EndTileForSampleRect: matches observed Bully clear spans at baseTile=0.
    // 1280x720 1x = 720 tiles, 640x360 1x = 184 tiles, 320x184 1x = 48 tiles.
    assert(vk::edram_clear::EndTileForSampleRect(0, 16, 720) == 720);
    assert(vk::edram_clear::EndTileForSampleRect(0, 8, 360) == 184);
    assert(vk::edram_clear::EndTileForSampleRect(0, 4, 184) == 48);
    assert(vk::edram_clear::EndTileForSampleRect(0, 13, 1024) == 832);

    // TargetInTileRange: tile 0 clear [0, 832) must NOT hit tile 1280 (depth target 13230000).
    assert(vk::edram_clear::TargetInTileRange(0, 0, 832));
    assert(vk::edram_clear::TargetInTileRange(720, 0, 832));
    assert(!vk::edram_clear::TargetInTileRange(1280, 0, 832));
    assert(!vk::edram_clear::TargetInTileRange(1312, 0, 832));
    assert(!vk::edram_clear::TargetInTileRange(1824, 0, 832));
    assert(vk::edram_clear::TargetInTileRange(1280, 0, UINT32_MAX));

    // ComputeClearDepth: respects rect Z (e.g. 1.0f or 0.0f) and falls back to packed D24S8 RB_DEPTH_CLEAR.
    assert(Approx(vk::edram_clear::ComputeClearDepth(true, 1.0f, false, 1.0f, false, 0.0f, 0), 1.0f));
    assert(Approx(vk::edram_clear::ComputeClearDepth(true, 0.0f, false, 1.0f, false, 0.0f, 0xFFFFFF00u), 0.0f));
    assert(Approx(vk::edram_clear::ComputeClearDepth(true, 0.5f, true, 0.5f, true, 0.75f, 0), 1.0f));
    assert(Approx(vk::edram_clear::ComputeClearDepth(false, 0.0f, false, 1.0f, false, 0.0f, 0xFFFFFF00u), 1.0f));
    assert(Approx(vk::edram_clear::ComputeClearDepth(false, 0.0f, false, 1.0f, false, 0.0f, 0u), 0.0f));

    // PackedDepth24
    assert(vk::edram_clear::PackedDepth24(1.0f) == 0x00FFFFFFu);
    assert(vk::edram_clear::PackedDepth24(0.0f) == 0u);

    // UnpackAliasedClearColor: RGBA8 (37) unpacks 0xAARRGGBB and R32F (100) unpacks float bits.
    {
        float out[4]{};
        assert(vk::edram_clear::UnpackAliasedClearColor(37u, 0x804020FFu, out));
        assert(Approx(out[0], 0x40 / 255.0f));
        assert(Approx(out[1], 0x20 / 255.0f));
        assert(Approx(out[2], 0xFF / 255.0f));
        assert(Approx(out[3], 0x80 / 255.0f));
    }
    {
        float out[4]{};
        vk::edram_clear::UnpackAliasedClearColor(100u, 0x3F800000u, out);
        assert(Approx(out[0], 1.0f));
    }

    std::puts("edram_clear_test passed");
    return 0;
}
