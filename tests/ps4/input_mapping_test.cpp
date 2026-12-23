#include "../../runtime/ps4/input_ps4.h"

static_assert(ps4input::Axis(128) == 0);
static_assert(ps4input::Axis(0) == -32768);
static_assert(ps4input::Axis(255) == 32767);
static_assert(ps4input::Axis(128, true) == 0);
static_assert(ps4input::Axis(0, true) == 32767);
static_assert(ps4input::Axis(255, true) < -32000);
static_assert(ps4input::Buttons(0) == 0);
static_assert(ps4input::Buttons(0x08) == 0x10); // OPTIONS -> Start
static_assert(ps4input::Buttons(0x100000) == 0x20); // touchpad -> Back
static_assert(ps4input::Buttons(0x4000) == 0x1000); // cross -> A
static_assert(ps4input::Buttons(0x2000) == 0x2000); // circle -> B
static_assert(ps4input::Buttons(0x8000) == 0x4000); // square -> X
static_assert(ps4input::Buttons(0x1000) == 0x8000); // triangle -> Y
static_assert(ps4input::Buttons(0x10 | 0x40 | 0x80 | 0x20) == 0xF);
static_assert(ps4input::Buttons(0x02 | 0x04 | 0x400 | 0x800) == 0x3C0);
static_assert(ps4input::Buttons(0x100 | 0x200) == 0); // analog triggers, not buttons
static_assert(ps4input::Motor(0) == 0);
static_assert(ps4input::Motor(1) == 1); // a light pulse is not rounded away
static_assert(ps4input::Motor(0x8000) == 128);
static_assert(ps4input::Motor(0xFFFF) == 255);
int main() {}
