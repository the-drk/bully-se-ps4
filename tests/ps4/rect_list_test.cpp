#include "gpu/vulkan/rect_list.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace
{
    int g_failures = 0;

    void Check(bool ok, const char* what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++g_failures;
        }
    }

    uint32_t GuestFloat(float v, uint32_t endian)
    {
        return vk::rect_list::ToGuestWord(std::bit_cast<uint32_t>(v), endian);
    }

    float HostFloat(uint32_t w, uint32_t endian)
    {
        return std::bit_cast<float>(vk::rect_list::FromGuestWord(w, endian));
    }

    bool Near(float a, float b, float eps = 1e-3f)
    {
        return std::fabs(a - b) <= eps;
    }
}

int main()
{
    using namespace vk::rect_list;

    // 1. Standard D3D9 / Xbox 360 RECTLIST ordering: v0=TL, v1=TR, v2=BL (right angle at v0).
    // Multi-stream draw: slot 0 = XYZ position (stride 3, big-endian),
    // slot 1 = packed FLOAT16_2 UVs / D3DCOLOR (stride 1, white top -> black bottom).
    {
        const uint32_t posEndian = 2; // 8-in-32
        const uint32_t colorEndian = 2;
        std::vector<uint32_t> pos(4 * 3, 0);
        // v0 = TL (0, 0, 0.5)
        pos[0] = GuestFloat(0.0f, posEndian); pos[1] = GuestFloat(0.0f, posEndian); pos[2] = GuestFloat(0.5f, posEndian);
        // v1 = TR (1280, 0, 0.5)
        pos[3] = GuestFloat(1280.0f, posEndian); pos[4] = GuestFloat(0.0f, posEndian); pos[5] = GuestFloat(0.5f, posEndian);
        // v2 = BL (0, 720, 0.5)
        pos[6] = GuestFloat(0.0f, posEndian); pos[7] = GuestFloat(720.0f, posEndian); pos[8] = GuestFloat(0.5f, posEndian);

        std::vector<uint32_t> color(4 * 1, 0);
        // v0 = white (NaN bits as float!), v1 = white, v2 = black
        color[0] = ToGuestWord(0xFFFFFFFFu, colorEndian);
        color[1] = ToGuestWord(0xFFFFFFFFu, colorEndian);
        color[2] = ToGuestWord(0xFF000000u, colorEndian);

        const Detection d = DetectTurn(pos.data(), 3, 0, posEndian);
        Check(d.matched && d.turn == Turn::From0, "v0=TL, v1=TR, v2=BL detects From0");

        // Synchronized turn applied to both streams!
        ApplyTurn(pos.data(), 3, 0, d.turn);
        BuildFourthCorner(pos.data(), 3, 0, 3, posEndian);
        ApplyTurn(color.data(), 1, 0, d.turn);
        BuildFourthCorner(color.data(), 1, 0, 3, colorEndian);

        // After rotation (c, a, b) = (BL, TL, TR), v3 must be BR (1280, 720, 0.5).
        Check(Near(HostFloat(pos[0], posEndian), 0.0f) && Near(HostFloat(pos[1], posEndian), 720.0f), "pos[0] is BL");
        Check(Near(HostFloat(pos[3], posEndian), 0.0f) && Near(HostFloat(pos[4], posEndian), 0.0f), "pos[1] is TL");
        Check(Near(HostFloat(pos[6], posEndian), 1280.0f) && Near(HostFloat(pos[7], posEndian), 0.0f), "pos[2] is TR");
        Check(Near(HostFloat(pos[9], posEndian), 1280.0f) && Near(HostFloat(pos[10], posEndian), 720.0f), "pos[3] is BR");

        // Color rotated identically: (BL=black, TL=white, TR=white) -> v3 = BR = black (not NaN!).
        Check(FromGuestWord(color[0], colorEndian) == 0xFF000000u, "color[0] is BL (black)");
        Check(FromGuestWord(color[1], colorEndian) == 0xFFFFFFFFu, "color[1] is TL (white)");
        Check(FromGuestWord(color[2], colorEndian) == 0xFFFFFFFFu, "color[2] is TR (white)");
        Check(FromGuestWord(color[3], colorEndian) == 0xFF000000u, "color[3] is BR (black, no NaN)");
    }

    // 2. Multi-stream where slot 0 is 2D UV (rotated 90 deg or non-rect) and slot 1 is XYZ position.
    // Even if UVs alone didn't turn, slot 1's turn applies to UVs too.
    {
        const uint32_t endian = 2;
        std::vector<uint32_t> pos(4 * 3, 0);
        // Right angle at v2: v0=(1280,0), v1=(0,720), v2=(0,0)
        pos[0] = GuestFloat(1280.0f, endian); pos[1] = GuestFloat(0.0f, endian);
        pos[3] = GuestFloat(0.0f, endian);    pos[4] = GuestFloat(720.0f, endian);
        pos[6] = GuestFloat(0.0f, endian);    pos[7] = GuestFloat(0.0f, endian);

        std::vector<uint32_t> uv(4 * 2, 0);
        // Skewed/oblique UVs (no right angle -> DetectTurn abstains, must follow pos turn!)
        uv[0] = GuestFloat(0.2f, endian); uv[1] = GuestFloat(0.5f, endian);
        uv[2] = GuestFloat(0.0f, endian); uv[3] = GuestFloat(1.0f, endian);
        uv[4] = GuestFloat(0.0f, endian); uv[5] = GuestFloat(0.0f, endian);

        const Detection uvD = DetectTurn(uv.data(), 2, 0, endian);
        const Detection posD = DetectTurn(pos.data(), 3, 0, endian);
        Check(!uvD.matched, "skewed UV does not vote on turn");
        Check(posD.matched && posD.turn == Turn::From2, "v2 right angle detects From2");

        ApplyTurn(pos.data(), 3, 0, posD.turn);
        BuildFourthCorner(pos.data(), 3, 0, 3, endian);
        ApplyTurn(uv.data(), 2, 0, posD.turn);
        BuildFourthCorner(uv.data(), 2, 0, 3, endian);

        // (b, c, a) = (BL, TL, TR) -> v3 = BR (1280, 720)
        Check(Near(HostFloat(pos[9], endian), 1280.0f) && Near(HostFloat(pos[10], endian), 720.0f), "From2 v3 is BR");
        // UV rotated identically: (uv1, uv2, uv0) -> v3 = uv1 + uv0 - uv2 = (0+0.2-0, 1+0.5-0) = (0.2, 1.5)
        Check(Near(HostFloat(uv[6], endian), 0.2f) && Near(HostFloat(uv[7], endian), 1.5f), "UV rotated in lockstep");
    }

    // 3. Rotated quad & host-endian (endian 0) + 16-in-32 (endian 3).
    {
        for (uint32_t endian : { 0u, 1u, 2u, 3u })
        {
            std::vector<uint32_t> pos(4 * 2, 0);
            // Diamond rotated 45 deg, right angle at v0=(10, 0), v1=(20, 10), v2=(0, 10)
            pos[0] = GuestFloat(10.0f, endian); pos[1] = GuestFloat(0.0f, endian);
            pos[2] = GuestFloat(20.0f, endian); pos[3] = GuestFloat(10.0f, endian);
            pos[4] = GuestFloat(0.0f, endian);  pos[5] = GuestFloat(10.0f, endian);

            const Detection d = DetectTurn(pos.data(), 2, 0, endian);
            Check(d.matched && d.turn == Turn::From0, "rotated right angle detects From0 across endians");
            ApplyTurn(pos.data(), 2, 0, d.turn);
            BuildFourthCorner(pos.data(), 2, 0, 3, endian);
            // v3 must be (10, 20)
            Check(Near(HostFloat(pos[6], endian), 10.0f) && Near(HostFloat(pos[7], endian), 20.0f),
                  "rotated v3 matches (10, 20)");
        }
    }

    // 4. Right angle already at v1 -> Keep.
    {
        const uint32_t endian = 2;
        std::vector<uint32_t> pos(4 * 2, 0);
        pos[0] = GuestFloat(0.0f, endian);    pos[1] = GuestFloat(720.0f, endian);
        pos[2] = GuestFloat(0.0f, endian);    pos[3] = GuestFloat(0.0f, endian);
        pos[4] = GuestFloat(1280.0f, endian); pos[5] = GuestFloat(0.0f, endian);

        const Detection d = DetectTurn(pos.data(), 2, 0, endian);
        Check(d.matched && d.turn == Turn::Keep, "v1 right angle keeps order");
        ApplyTurn(pos.data(), 2, 0, d.turn);
        BuildFourthCorner(pos.data(), 2, 0, 3, endian);
        Check(Near(HostFloat(pos[6], endian), 1280.0f) && Near(HostFloat(pos[7], endian), 720.0f),
              "Keep v3 is BR (1280, 720)");
    }

    if (g_failures)
    {
        std::printf("%d rect_list checks failed\n", g_failures);
        return 1;
    }
    std::printf("rect_list_test: all checks passed\n");
    return 0;
}
