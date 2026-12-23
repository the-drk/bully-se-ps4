// Bully SE's frame limit: 30 by default (Phase 4 locks 30 fps first), with
// BULLY_FPS_LIMIT and SetLimit as the ways to move it. The first Limit() call
// caches the environment, so the default is checked before anything else.
#include "frame_rate.h"
#include <cassert>
#include <cstdlib>

int main()
{
    unsetenv("BULLY_FPS_LIMIT");
    unsetenv("MW2_FPS_LIMIT");

    assert(frame_rate::Limit() == 30);
    assert(frame_rate::ConsoleBlanks() == 2); // a frame held for two blanks
    assert(frame_rate::Console());
    assert(frame_rate::Mode() == frame_rate::kByConsole);

    frame_rate::SetLimit(60);
    assert(frame_rate::Limit() == 60);
    assert(frame_rate::ConsoleBlanks() == 1);

    frame_rate::SetLimit(45);
    assert(frame_rate::ConsoleBlanks() == 0);
    assert(!frame_rate::Console());

    frame_rate::SetLimit(5000);
    assert(frame_rate::Limit() == 1000); // the most the title takes
    return 0;
}
