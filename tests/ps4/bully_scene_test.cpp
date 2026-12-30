#include "gpu/vulkan/bully_scene.h"

using namespace bully::scene;

// Last frame ended with a 640x336 bottom-right tile. Reset all rows
// needed by the next top-left tile, including the extra 48 rows.
static_assert(ClearRows(All, 0, 640, 2, false, 1200, 1203) == 384);
static_assert(ClearRows(All, 1280, 640, 2, true, 1200, 1203) == 384);
static_assert(ClearRows(All, 0, 1280, 0, false, 1200, 1203) == 720);
// Later passes, including a target explicitly cleared this frame.
static_assert(!ClearRows(All, 0, 640, 2, false, 1203, 1203));
static_assert(!ClearRows(All, 1280, 640, 2, true, 1203, 1203));
static_assert(!ClearRows(All, 0, 1280, 0, false, 1203, 1203));
// Unrelated images and selective overrides.
static_assert(!ClearRows(All, 1312, 640, 2, true, 0, 1));
static_assert(!ClearRows(All, 0, 640, 0, false, 0, 1));
static_assert(!ClearRows(All, 0, 1040, 0, false, 0, 1));
static_assert(!ClearRows(All, 64, 1280, 0, false, 0, 1));
static_assert(!ClearRows(TileColour, 1280, 640, 2, true, 0, 1));
static_assert(!ClearRows(TileDepth, 0, 640, 2, false, 0, 1));
static_assert(!ClearRows(0, 0, 1280, 0, false, 0, 1));

int main() {}

// Replay frame 1407's tile order and the five full-screen resolves.
constexpr bool ReplayComposite()
{
    CompositePass pass;
    constexpr uint32_t scene = 0x10000, front = 0xAD8000;
    pass.Tile(1407, scene, 0, 0, 640, 384);
    pass.Tile(1407, scene, 0, 384, 640, 336);
    pass.Tile(1407, scene, 640, 0, 640, 384);
    if (pass.Ready(1407)) return false;
    pass.Tile(1407, scene, 640, 384, 640, 336);
    if (!pass.Ready(1407) || pass.Ready(1408)) return false;
    if (pass.BeforeHud(1407, front, 1) || pass.BeforeHud(1407, front, 2) ||
        pass.BeforeHud(1407, front, 2) || pass.BeforeHud(1407, 0x740000, 3)) return false;
    if (!pass.BeforeHud(1407, front, 3) || pass.BeforeHud(1407, front, 3) ||
        pass.BeforeHud(1407, front, 36)) return false;
    pass.Tile(1408, scene, 0, 0, 640, 384);
    pass.Tile(1408, scene, 0, 384, 640, 336);
    pass.Tile(1408, scene, 640, 0, 640, 384);
    pass.Tile(1408, 0x3A8000, 640, 384, 640, 336);
    return !pass.Ready(1408);
}
static_assert(ReplayComposite());
