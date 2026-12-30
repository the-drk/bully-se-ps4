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
