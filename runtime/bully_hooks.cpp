// Bully: Scholarship Edition (Xbox 360 NTSC-U, 5454081A) guest hooks.
//
// Hook addresses come from coole42-pixel/BullyRecomp and are gated behind
// BULLY_USE_GUEST_HOOKS so asset-free builds and initial Phase 1/2 bring-up
// never reference missing generated sub_XXXXXXXX symbols.
#include "title.h"
#include "guest.h"
#include "log.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>

namespace bully
{
    namespace
    {
        std::atomic<uint64_t> g_swapCount{0};
    }

    uint64_t SwapCount()
    {
        return g_swapCount.load(std::memory_order_relaxed);
    }

    void NoteSwap()
    {
        g_swapCount.fetch_add(1, std::memory_order_relaxed);
    }

    bool MotionBlurEnabled()
    {
        static const bool enabled = []() -> bool {
            if (const char* v = std::getenv("BULLY_MOTION_BLUR"))
                return std::atoi(v) != 0;
            return true;
        }();
        return enabled;
    }
}

#if defined(BULLY_TITLE) && defined(BULLY_USE_GUEST_HOOKS)
#include <ppc_recomp_shared.h>

// Single VdSwap caller (BullyRecomp perf-hooks.toml: 0x828E6D84).
// Hook target function must be confirmed in Phase 1 XenonRecomp output before
// enabling BULLY_USE_GUEST_HOOKS.
// Motion-blur strength hook (BullyRecomp perf-hooks.toml: 0x82310DE8, r3).
// When BULLY_MOTION_BLUR=0, zeroing r3 preserves the render pass and history
// bookkeeping while disabling blur strength.
#endif
