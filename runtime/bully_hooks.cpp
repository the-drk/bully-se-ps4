// Bully: Scholarship Edition (Xbox 360 NTSC-U, 5454081A) guest hooks.
//
// Hook addresses come from coole42-pixel/BullyRecomp and are gated behind
// BULLY_USE_GUEST_HOOKS so asset-free builds and initial Phase 1/2 bring-up
// never reference missing generated sub_XXXXXXXX symbols.
#include "title.h"
#include "guest.h"
#include "kernel/kernel.h"
#include "log.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>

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
PPC_FUNC_IMPL(__imp__sub_821CE9B8);
PPC_FUNC_IMPL(__imp__sub_82192740);
PPC_FUNC_IMPL(__imp__sub_823105D0);
PPC_FUNC_IMPL(__imp__sub_823BD6A0);
PPC_FUNC_IMPL(__imp__sub_822BB940);
PPC_FUNC_IMPL(__imp__sub_8248FAF0);
PPC_FUNC_IMPL(__imp__sub_824B3DE8);

#define BULLY_TRACE_INIT(tag, addr)                                         \
    PPC_FUNC(sub_##addr)                                                    \
    {                                                                       \
        static std::atomic<uint32_t> s_cnt{0};                              \
        const uint32_t c = ++s_cnt;                                         \
        if (c <= 2) LOGI(tag " enter " #addr " (#%u, lr=%08X)", c, uint32_t(ctx.lr)); \
        __imp__sub_##addr(ctx, base);                                       \
        if (c <= 2) LOGI(tag " exit  " #addr " (#%u)", c);                  \
    }

BULLY_TRACE_INIT("b1", 821CE9B8)
BULLY_TRACE_INIT("b2", 82192740)
BULLY_TRACE_INIT("b3", 823105D0)
BULLY_TRACE_INIT("b4", 823BD6A0)
BULLY_TRACE_INIT("b5", 822BB940)
BULLY_TRACE_INIT("b6", 8248FAF0)
BULLY_TRACE_INIT("b7", 824B3DE8)
#undef BULLY_TRACE_INIT

PPC_FUNC_IMPL(__imp__sub_821904F8);
PPC_FUNC_IMPL(__imp__sub_82190498);
PPC_FUNC_IMPL(__imp__sub_821BCF20);
PPC_FUNC_IMPL(__imp__sub_825B6668);
PPC_FUNC_IMPL(__imp__sub_823BEEC0);

PPC_FUNC(sub_823BEEC0)
{
    const uint32_t req = ctx.r3.u32;
    const uint32_t caller = uint32_t(ctx.lr);
    __imp__sub_823BEEC0(ctx, base);
    if (ctx.r3.u32 == 0 && req != 0)
    {
        const uint32_t fb = kernel::AllocateGuest(req, 16);
        if (fb)
        {
            std::memset(base + fb, 0, req);
            ctx.r3.u64 = fb;
        }
        static std::atomic<uint32_t> s_fbCnt{0};
        if (s_fbCnt.fetch_add(1, std::memory_order_relaxed) < 16)
            LOGW("malloc fallback 823BEEC0: lr=%08X size=%u -> %08X", caller, req, fb);
    }
}

PPC_FUNC(sub_825B6668)
{
    const uint32_t table = ctx.r3.u32;
    const uint32_t idx   = ctx.r4.u32;
    if (idx <= 126 && table >= 0x80000000u && table < 0xC0000000u)
    {
        const uint32_t entry = table + idx * 12u;
        const uint32_t used  = *reinterpret_cast<const be32*>(base + entry + 0);
        const uint32_t fn    = *reinterpret_cast<const be32*>(base + entry + 4);
        const uint32_t param = *reinterpret_cast<const be32*>(base + entry + 8);
        if (used != 0 && (fn == 0 || PPC_LOOKUP_FUNC(base, fn) == nullptr))
        {
            static std::atomic<uint32_t> s_cnt{0};
            if (s_cnt.fetch_add(1, std::memory_order_relaxed) < 16)
                LOGW("bad dispatch 825B6668: lr=%08X table=%08X idx=%u entry=%08X fn=%08X param=%08X",
                     uint32_t(ctx.lr), table, idx, entry, fn, param);
            ctx.r3.u64 = 0x800700B6u;
            return;
        }
    }
    __imp__sub_825B6668(ctx, base);
}

PPC_FUNC(sub_821BCF20)
{
    __imp__sub_821BCF20(ctx, base);
    static std::atomic<uint32_t> s_cnt{0};
    if (s_cnt.fetch_add(1, std::memory_order_relaxed) < 8)
        LOGI("ftell 821BCF20: ret=%u (0x%08X)", ctx.r3.u32, ctx.r3.u32);
}

PPC_FUNC(sub_82190498)
{
    LOGI("shalloc 82190498 enter: r3=%08X size=%u", ctx.r3.u32, ctx.r4.u32);
    __imp__sub_82190498(ctx, base);
    LOGI("shalloc 82190498 exit:  ret=%u", ctx.r3.u32);
}

PPC_FUNC(sub_821904F8)
{
    constexpr uint32_t kState = 0x82DFAE00u; // lis r11,-32032 (0x82E00000); addi r31,r11,-20992
    const uint32_t buf0 = *reinterpret_cast<const be32*>(base + kState + 0);
    const uint32_t sz0  = *reinterpret_cast<const be32*>(base + kState + 4);
    const uint32_t rd0  = *reinterpret_cast<const be32*>(base + kState + 8);
    LOGI("t12 enter 821904F8: buf=%08X size=%u read=%u", buf0, sz0, rd0);
    __imp__sub_821904F8(ctx, base);
    const uint32_t buf1 = *reinterpret_cast<const be32*>(base + kState + 0);
    const uint32_t sz1  = *reinterpret_cast<const be32*>(base + kState + 4);
    const uint32_t rd1  = *reinterpret_cast<const be32*>(base + kState + 8);
    LOGI("t12 exit  821904F8: buf=%08X size=%u read=%u", buf1, sz1, rd1);
}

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
