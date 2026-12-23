#define MW3_PS4_BOOT 1
#define MW2_DIAGNOSTICS 0
#include "../../runtime/stutters.h"

int main()
{
    {
        stutters::Timed timed(stutters::kPipelines);
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(2);
        while (std::chrono::steady_clock::now() < end) {}
    }
    if (bootprogress::costUs[stutters::kPipelines].load() < 1000) return 1;
    for (unsigned i = 0; i < stutters::kCostCount; ++i)
        if (i != stutters::kPipelines && bootprogress::costUs[i].load() != 0) return 2;
    if (stutters::On()) return 3; // No desktop stall monitor or signal dispatch.
}
