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

#if defined(BULLY_TITLE) && (defined(BULLY_USE_GUEST_HOOKS) || defined(BULLY_PS4_RENDER))
#include <ppc_recomp_shared.h>
#include <thread>

PPC_FUNC_IMPL(__imp__sub_828D8DB8);
PPC_FUNC_IMPL(__imp__sub_821CE948);
PPC_FUNC_IMPL(__imp__sub_821C0D20);
PPC_FUNC_IMPL(__imp__sub_821CDC30);
PPC_FUNC_IMPL(__imp__sub_821CE9B8);
PPC_FUNC_IMPL(__imp__sub_82192740);

#define BULLY_TRACE_INIT(addr)                                      \
    PPC_FUNC(sub_##addr)                                            \
    {                                                               \
        static std::atomic<uint32_t> s_cnt{0};                      \
        const uint32_t c = ++s_cnt;                                 \
        if (c <= 3) LOGI("init enter " #addr " (#%u, lr=%08X)", c, uint32_t(ctx.lr)); \
        __imp__sub_##addr(ctx, base);                               \
        if (c <= 3) LOGI("init exit  " #addr " (#%u)", c);          \
    }

BULLY_TRACE_INIT(821CE948)
BULLY_TRACE_INIT(821C0D20)
BULLY_TRACE_INIT(821CDC30)
BULLY_TRACE_INIT(821CE9B8)
BULLY_TRACE_INIT(82192740)
#undef BULLY_TRACE_INIT

PPC_FUNC(sub_828D8DB8)
{
    static std::atomic<uint64_t> s_calls{0};
    const uint64_t n = ++s_calls;
    if (n <= 3 || n == 10 || n == 100 || (n % 100000u) == 0)
    {
        const uint32_t obj = ctx.r3.u32;
        uint32_t dev = 0, target = 0, readPtr = 0, readVal = 0;
        if (obj >= 0x80000000u && obj < 0xC0000000u)
        {
            dev = *reinterpret_cast<const be32*>(base + obj);
            target = *reinterpret_cast<const be32*>(base + obj + 8);
            if (dev >= 0x80000000u && dev < 0xC0000000u)
            {
                readPtr = *reinterpret_cast<const be32*>(base + dev + 10896);
                if (readPtr >= 0x80000000u && readPtr < 0xC0000000u)
                    readVal = *reinterpret_cast<const be32*>(base + readPtr);
            }
        }
        LOGI("fence wait 828D8DB8 #%llu: lr=%08X obj=%08X dev=%08X target=%08X rptr=%08X rval=%08X",
             static_cast<unsigned long long>(n), uint32_t(ctx.lr), obj, dev, target, readPtr, readVal);
    }
    if ((n & 0x3Fu) == 0)
        std::this_thread::yield();
    __imp__sub_828D8DB8(ctx, base);
}

// Single VdSwap caller (BullyRecomp perf-hooks.toml: 0x828E6D84).
// Motion-blur strength hook (BullyRecomp perf-hooks.toml: 0x82310DE8, r3).
#endif
