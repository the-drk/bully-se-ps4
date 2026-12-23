#pragma once
#include <algorithm>
#include <cstdint>

namespace ps4perf
{
    // Single observer; monotonic microseconds and cumulative render submissions.
    struct Rate
    {
        uint64_t startUs = 0, lastUs = 0, startFrames = 0, lastFrames = 0;
        double fps = 0, average = 0, minimum = 0, maximum = 0;
        bool started = false, measured = false;
        bool Sample(uint64_t nowUs, uint64_t frames)
        {
            if (!started || nowUs < lastUs || frames < lastFrames)
            {
                *this = Rate{};
                started = true;
                startUs = lastUs = nowUs;
                startFrames = lastFrames = frames;
                return false;
            }
            const uint64_t elapsed = nowUs - lastUs;
            if (elapsed < 1000000) return false;
            fps = double(frames - lastFrames) * 1000000.0 / double(elapsed);
            average = double(frames - startFrames) * 1000000.0 / double(nowUs - startUs);
            minimum = measured ? std::min(minimum, fps) : fps;
            maximum = measured ? std::max(maximum, fps) : fps;
            measured = true;
            lastUs = nowUs;
            lastFrames = frames;
            return true;
        }
    };
}
