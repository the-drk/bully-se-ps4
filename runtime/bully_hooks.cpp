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
#include <cstdio>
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
PPC_FUNC_IMPL(__imp__sub_824920E0);

PPC_FUNC(sub_824920E0)
{
    const uint32_t slot = ctx.r4.u32;
    const uint32_t data = ctx.r5.u32;
    if (slot <= 491 && data >= 0x80000000u && data < 0xC0000000u)
    {
        const uint16_t count1 = *reinterpret_cast<const be16*>(base + data + 0);
        const uint16_t count2 = *reinterpret_cast<const be16*>(base + data + 2);
        const uint32_t bytes1 = uint32_t(count1) * 24u;
        if (bytes1 > 0x10000u)
        {
            static std::atomic<uint32_t> s_badCnt{0};
            if (s_badCnt.fetch_add(1, std::memory_order_relaxed) < 8)
            {
                const uint32_t w0 = *reinterpret_cast<const be32*>(base + data + 0);
                const uint32_t w1 = *reinterpret_cast<const be32*>(base + data + 4);
                const uint32_t w2 = *reinterpret_cast<const be32*>(base + data + 8);
                const uint32_t w3 = *reinterpret_cast<const be32*>(base + data + 12);
                LOGW("bad stream 824920E0: slot=%u count1=%u (%u B) count2=%u data=%08X [%08X %08X %08X %08X]",
                     slot, uint32_t(count1), bytes1, uint32_t(count2), data, w0, w1, w2, w3);
            }
            ctx.r3.u64 = 0;
            return;
        }
    }
    __imp__sub_824920E0(ctx, base);
}

PPC_FUNC_IMPL(__imp__sub_82692058);

PPC_FUNC(sub_82692058)
{
    const uint32_t obj = ctx.r3.u32;
    if (obj >= 0x80000000u && obj < 0xC0000000u)
    {
        const uint32_t vtbl = *reinterpret_cast<const be32*>(base + obj);
        if (vtbl >= 0x80000000u && vtbl < 0xC0000000u)
        {
            const uint32_t fn = *reinterpret_cast<const be32*>(base + vtbl + 100u);
            if (fn >= 0x82000000u && fn < 0x83160000u && PPC_LOOKUP_FUNC(base, fn) != nullptr)
            {
                __imp__sub_82692058(ctx, base);
                return;
            }
            static std::atomic<uint32_t> s_badCnt{0};
            if (s_badCnt.fetch_add(1, std::memory_order_relaxed) < 8)
                LOGW("bad vcall 82692058: lr=%08X obj=%08X vtbl=%08X fn=%08X",
                     uint32_t(ctx.lr), obj, vtbl, fn);
            return;
        }
    }
    static std::atomic<uint32_t> s_badObj{0};
    if (s_badObj.fetch_add(1, std::memory_order_relaxed) < 8)
        LOGW("bad obj 82692058: lr=%08X obj=%08X", uint32_t(ctx.lr), obj);
}

PPC_FUNC_IMPL(__imp__sub_82197938);

PPC_FUNC(sub_82197938)
{
    const uint32_t obj = ctx.r3.u32;
    if (obj < 0x80000000u || obj >= 0xC0000000u)
    {
        static std::atomic<uint32_t> s_badObj{0};
        if (s_badObj.fetch_add(1, std::memory_order_relaxed) < 8)
            LOGW("bad obj 82197938: lr=%08X obj=%08X", uint32_t(ctx.lr), obj);
        return;
    }
    __imp__sub_82197938(ctx, base);
}

PPC_FUNC_IMPL(__imp__sub_822DB888);

PPC_FUNC(sub_822DB888)
{
    thread_local uint32_t t_depth = 0;
    if (t_depth >= 16)
    {
        static std::atomic<uint32_t> s_recCnt{0};
        if (s_recCnt.fetch_add(1, std::memory_order_relaxed) < 8)
            LOGW("stream recursion 822DB888: depth=%u id=%u lr=%08X",
                 t_depth, ctx.r4.u32, uint32_t(ctx.lr));
        ctx.r3.u64 = 0;
        return;
    }
    ++t_depth;
    __imp__sub_822DB888(ctx, base);
    --t_depth;
}

PPC_FUNC_IMPL(__imp__sub_82191478);

PPC_FUNC(sub_82191478)
{
    const uint32_t dst = ctx.r3.u32;
    const uint32_t src = ctx.r4.u32;
    if (dst >= 0x80000000u && dst < 0xC0000000u &&
        src >= 0x80000000u && src < 0xC0000000u)
    {
        const uint32_t str = *reinterpret_cast<const be32*>(base + src);
        if (str != 0 && (str < 0x80000008u || str >= 0xC0000000u))
        {
            static std::atomic<uint32_t> s_badStr{0};
            if (s_badStr.fetch_add(1, std::memory_order_relaxed) < 8)
                LOGW("bad str 82191478: lr=%08X dst=%08X src=%08X str=%08X",
                     uint32_t(ctx.lr), dst, src, str);
            return;
        }
        __imp__sub_82191478(ctx, base);
        return;
    }
    static std::atomic<uint32_t> s_badArg{0};
    if (s_badArg.fetch_add(1, std::memory_order_relaxed) < 8)
        LOGW("bad arg 82191478: lr=%08X dst=%08X src=%08X",
             uint32_t(ctx.lr), dst, src);
}

PPC_FUNC_IMPL(__imp__sub_8258F5B8);
PPC_FUNC_IMPL(__imp__sub_8258EF60);

PPC_FUNC(sub_8258F5B8)
{
    const uint32_t ch = ctx.r3.u32;
    const uint32_t buf = ctx.r4.u32;
    const uint32_t sector = ctx.r5.u32;
    const uint32_t count = ctx.r6.u32;
    const uint32_t lr = uint32_t(ctx.lr);
    const uint32_t hdl = uint32_t(*reinterpret_cast<const be32*>(base + 0x830FB550u));
#ifdef BULLY_TITLE
    if (hdl != 0 && hdl != 0xFFFFFFFFu && buf >= 0x80000000u && buf < 0xC0000000u && count != 0)
    {
        const uint32_t offAddr = ctx.r1.u32 - 32u;
        const uint64_t byteOff = uint64_t(sector) << 11;
        *reinterpret_cast<be64*>(base + offAddr) = byteOff;
        const uint64_t savedLr = ctx.lr;
        ctx.r3.u64 = hdl;
        ctx.r4.u64 = 0;
        ctx.r5.u64 = 0;
        ctx.r6.u64 = 0;
        ctx.r7.u64 = 0;
        ctx.r8.u64 = buf;
        ctx.r9.u64 = uint64_t(count) << 11;
        ctx.r10.u64 = offAddr;
        __imp__NtReadFile(ctx, base);
        const uint32_t st = ctx.r3.u32;
        ctx.lr = savedLr;
        uint32_t ok = (st == 0u) ? 1u : 0u;
        if (!ok && st == 0xC000000Du)
        {
            static FILE* s_worldImg = std::fopen("/data/bully-se-ps4/game/Stream/World.img", "rb");
            if (s_worldImg)
            {
                const size_t want = size_t(count) << 11;
                if (std::fseek(s_worldImg, long(byteOff), SEEK_SET) == 0 &&
                    std::fread(base + buf, 1, want, s_worldImg) > 0)
                {
                    ok = 1u;
                }
            }
        }
        ctx.r3.u64 = ok;
        static std::atomic<uint32_t> s_cdLogs{0};
        if (s_cdLogs.fetch_add(1, std::memory_order_relaxed) < 8)
        {
            const uint32_t w0 = uint32_t(*reinterpret_cast<const be32*>(base + buf));
            LOGI("cdread direct: lr=%08X hdl=%08X ch=%u buf=%08X sec=%u cnt=%u st=%08X ok=%u w0=%08X",
                 lr, hdl, ch, buf, sector, count, st, ok, w0);
        }
        return;
    }
#endif
    __imp__sub_8258F5B8(ctx, base);
    const uint32_t ret = ctx.r3.u32;
    static std::atomic<uint32_t> s_cdFallbackLogs{0};
    if (s_cdFallbackLogs.fetch_add(1, std::memory_order_relaxed) < 8)
    {
        const uint32_t w0 = (buf >= 0x80000000u && buf < 0xC0000000u)
                                ? uint32_t(*reinterpret_cast<const be32*>(base + buf))
                                : 0u;
        LOGI("cdread fallback: lr=%08X hdl=%08X ch=%u buf=%08X sec=%u cnt=%u ret=%u w0=%08X",
             lr, hdl, ch, buf, sector, count, ret, w0);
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
