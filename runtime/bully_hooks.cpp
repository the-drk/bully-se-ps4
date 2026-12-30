// Bully: Scholarship Edition (Xbox 360 NTSC-U, 5454081A) guest hooks.
//
// Hook addresses come from coole42-pixel/BullyRecomp and are gated behind
// BULLY_USE_GUEST_HOOKS so asset-free builds and initial Phase 1/2 bring-up
// never reference missing generated sub_XXXXXXXX symbols.
#include "bully_trace.h"
#include "title.h"
#include "guest.h"
#include "guest_memory.h"
#include "log.h"

#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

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
#include <chrono>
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

namespace
{
    // The latest disc requests, to say what filled a buffer a loader refuses.
    // Diagnostic only: a torn entry under contention does no harm.
    struct StreamRead { uint32_t n, sector, count, buf, lr; };
    constexpr uint32_t kReadRingSize = 64;
    StreamRead g_reads[kReadRingSize];
    std::atomic<uint32_t> g_readCount{0};
    thread_local uint32_t t_streamId = 0; // the id 822DB888 is converting
}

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
                bully::Trace("loader 824920E0 refused: slot=%u id=%u lr=%08X data=%08X", slot, t_streamId, uint32_t(ctx.lr), data);
                const uint32_t total = g_readCount.load(std::memory_order_relaxed);
                for (uint32_t i = total > 16 ? total - 16 : 0; i < total; ++i)
                {
                    const StreamRead& r = g_reads[i % kReadRingSize];
                    bully::Trace("  read #%u: sec=%u cnt=%u buf=%08X lr=%08X", r.n, r.sector, r.count, r.buf, r.lr);
                }
                for (uint32_t at = 0; at < 0x80u; at += 16)
                    bully::Trace("  data+%02X: %08X %08X %08X %08X", at,
                         uint32_t(*reinterpret_cast<const be32*>(base + data + at)),
                         uint32_t(*reinterpret_cast<const be32*>(base + data + at + 4)),
                         uint32_t(*reinterpret_cast<const be32*>(base + data + at + 8)),
                         uint32_t(*reinterpret_cast<const be32*>(base + data + at + 12)));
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
    const uint32_t outerId = t_streamId;
    t_streamId = ctx.r4.u32;
    __imp__sub_822DB888(ctx, base);
    t_streamId = outerId;
    --t_depth;
}

namespace
{
    struct NifLoadCtx
    {
        uint32_t stream = 0;
        uint32_t buf = 0;
        uint32_t size = 0;
        uint32_t mem = 0;
        uint64_t hash = 0;    // of the buffer as the load began
        uint32_t reads = 0;   // cdreads made by then
        uint32_t ntReads = 0; // NtReadFile calls made by then
        bool snapped = false;
        bool shortLinkRead = false;
    };
    thread_local NifLoadCtx t_nif{};
    thread_local uint32_t t_nifDepth = 0;
    thread_local std::vector<uint8_t> t_nifSnap;

    void DumpNifContext(const uint8_t* base, const char* tag, uint32_t memStream)
    {
        const uint32_t mem = (memStream >= 0x80000000u && memStream < 0xC0000000u) ? memStream : t_nif.mem;
        uint32_t buf = t_nif.buf, pos = 0, sz = t_nif.size;
        if (mem >= 0x80000000u && mem < 0xBFFFFFE0u)
        {
            const uint32_t mb = *reinterpret_cast<const be32*>(base + mem + 16);
            const uint32_t mp = *reinterpret_cast<const be32*>(base + mem + 20);
            const uint32_t ms = *reinterpret_cast<const be32*>(base + mem + 24);
            if (mb >= 0x80000000u && mb < 0xC0000000u) { buf = mb; pos = mp; sz = ms; }
        }
        LOGW("%s nif: id=%u stream=%08X mem=%08X buf=%08X pos=%u (0x%X) size=%u (0x%X)",
             tag, t_streamId, t_nif.stream, mem, buf, pos, pos, sz, sz);
        if (buf >= 0x80000000u && buf < 0xBFFFFFC0u && sz >= 32)
        {
            uint32_t h[8]{};
            for (int i = 0; i < 8; ++i)
                h[i] = *reinterpret_cast<const be32*>(base + buf + i * 4);
            LOGW("%s hdr: %08X %08X %08X %08X %08X %08X %08X %08X",
                 tag, h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]);
            if (pos + 16 <= sz && buf + pos >= 0x80000000u && buf + pos < 0xBFFFFFE0u)
            {
                const uint32_t back = pos >= 16 ? 16u : pos;
                const uint32_t at = buf + pos - back;
                uint32_t p[8]{};
                for (int i = 0; i < 8; ++i)
                    p[i] = *reinterpret_cast<const be32*>(base + at + i * 4);
                LOGW("%s cur(-%u): %08X %08X %08X %08X %08X %08X %08X %08X",
                     tag, back, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
            }
        }
    }
}

namespace
{
    // FNV-1a over the loaded file, a word at a time.
    uint64_t NifHash(const uint8_t* base, uint32_t buf, uint32_t size)
    {
        if (buf < 0x80000000u || buf >= 0xC0000000u || size > 0x2000000u || size > 0xC0000000u - buf)
            return 0;
        uint64_t hash = 1469598103934665603ull;
        for (uint32_t i = 0; i + 8 <= size; i += 8)
        {
            uint64_t word;
            std::memcpy(&word, base + buf + i, 8);
            hash = (hash ^ word) * 1099511628211ull;
        }
        return hash;
    }

    // A large file can still be arriving when the game starts to parse it: the
    // 2026-12-30 runs show a 7 MB NIF changing during its own load, with no new
    // cdread. Start only once the buffer has stayed the same for a while.
    void SettleNif(const uint8_t* base, uint32_t buf, uint32_t size)
    {
        constexpr auto kQuiet = std::chrono::milliseconds(200);
        constexpr auto kLimit = std::chrono::seconds(10);
        const auto start = std::chrono::steady_clock::now();
        auto changedAt = start;
        uint64_t last = NifHash(base, buf, size);
        uint32_t changes = 0;
        for (;;)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            const uint64_t hash = NifHash(base, buf, size);
            const auto now = std::chrono::steady_clock::now();
            if (hash != last) { last = hash; changedAt = now; ++changes; }
            if (now - changedAt >= kQuiet || now - start >= kLimit) break;
        }
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        LOGI("nif settle: buf=%08X size=%u changes=%u waited=%lldms", buf, size, changes, ms);
        bully::Trace("nif settle: buf=%08X size=%u changes=%u waited=%lldms", buf, size, changes, ms);
    }

    // A lost NIF parse ends in a 64 MB allocation and a write through null.
    // Zero what is left of the file, so every later count and size reads as 0.
    void AbandonNif(uint8_t* base)
    {
        const uint32_t mem = t_nif.mem, buf = t_nif.buf, size = t_nif.size;
        if (mem < 0x80000000u || mem >= 0xBFFFFFE0u || buf < 0x80000000u || buf >= 0xC0000000u ||
            size > 0x2000000u || size > 0xC0000000u - buf)
            return;
        // Only the in-memory stream of the load in progress.
        if (uint32_t(*reinterpret_cast<const be32*>(base + mem + 16)) != buf) return;
        const uint32_t pos = *reinterpret_cast<const be32*>(base + mem + 20);
        if (pos >= size) return;
        // Did the file change under the parser? Check overlapping CdStream and NtReadFile calls.
        const uint64_t now = NifHash(base, buf, size);
        const uint64_t bufStart = buf, bufEnd = uint64_t(buf) + size;
        const uint32_t total = g_readCount.load(std::memory_order_relaxed);
        const uint32_t cdSince = total - t_nif.reads;
        uint32_t cdOverlap = 0;
        const uint32_t cdScan = total > kReadRingSize ? total - kReadRingSize : 0;
        for (uint32_t i = cdScan; i < total; ++i)
        {
            const StreamRead& r = g_reads[i % kReadRingSize];
            const uint64_t rStart = r.buf;
            const uint64_t rEnd = uint64_t(r.buf) + uint64_t(r.count) * 2048ull;
            if (rStart < bufEnd && rEnd > bufStart)
            {
                ++cdOverlap;
                if (cdOverlap <= 4)
                    LOGW("  nif overlap cdread #%u: buf=%08X len=%u sec=%u lr=%08X",
                         r.n, r.buf, r.count * 2048u, r.sector, r.lr);
            }
        }
        const uint32_t ntTotal = bully::g_ntReadCount.load(std::memory_order_relaxed);
        const uint32_t ntSince = ntTotal - t_nif.ntReads;
        uint32_t ntOverlap = 0;
        const uint32_t ntScan = ntTotal > bully::kNtReadRingSize ? ntTotal - bully::kNtReadRingSize : 0;
        for (uint32_t i = ntScan; i < ntTotal; ++i)
        {
            const bully::NtReadEntry& nr = bully::g_ntReads[i % bully::kNtReadRingSize];
            const uint64_t rStart = nr.buf;
            const uint64_t rEnd = uint64_t(nr.buf) + uint64_t(nr.len);
            if (rStart < bufEnd && rEnd > bufStart)
            {
                ++ntOverlap;
                if (ntOverlap <= 4)
                    LOGW("  nif overlap ntread #%u: buf=%08X len=%u off=%lld lr=%08X done=%u",
                         nr.n, nr.buf, nr.len, (long long)nr.off, nr.lr, nr.done);
            }
        }
        LOGW("nif buffer check: id=%u start=%016llX now=%016llX changed=%d cd_since=%u cd_ov=%u nt_since=%u nt_ov=%u",
             t_streamId, (unsigned long long)t_nif.hash, (unsigned long long)now,
             t_nif.hash != now ? 1 : 0, cdSince, cdOverlap, ntSince, ntOverlap);
        if (t_nif.hash != now && t_nif.snapped && t_nifSnap.size() >= size)
        {
            uint32_t firstOff = UINT32_MAX, lastOff = 0, changedBytes = 0;
            for (uint32_t i = 0; i < size; ++i)
            {
                if (t_nifSnap[i] != base[buf + i])
                {
                    if (firstOff == UINT32_MAX) firstOff = i;
                    lastOff = i;
                    ++changedBytes;
                }
            }
            if (firstOff != UINT32_MAX)
            {
                const uint32_t at = firstOff & ~3u;
                const uint32_t nWords = std::min<uint32_t>(4u, (size - at) / 4u);
                uint32_t oldW[4]{}, newW[4]{};
                for (uint32_t w = 0; w < nWords; ++w)
                {
                    std::memcpy(&oldW[w], &t_nifSnap[at + w * 4u], 4);
                    std::memcpy(&newW[w], base + buf + at + w * 4u, 4);
                    oldW[w] = __builtin_bswap32(oldW[w]);
                    newW[w] = __builtin_bswap32(newW[w]);
                }
                LOGW("nif diff: first=0x%X (%u) last=0x%X (%u) bytes=%u/%u old=[%08X %08X %08X %08X] new=[%08X %08X %08X %08X]",
                     firstOff, firstOff, lastOff, lastOff, changedBytes, size,
                     oldW[0], oldW[1], oldW[2], oldW[3], newW[0], newW[1], newW[2], newW[3]);
            }
        }
        std::memset(base + buf + pos, 0, size - pos);
        LOGW("nif abandoned: id=%u at pos=%u of %u", t_streamId, pos, size);
    }
}

PPC_FUNC_IMPL(__imp__sub_826B7E38);

PPC_FUNC(sub_826B7E38)
{
    const NifLoadCtx outer = t_nif;
    t_nif = { ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, 0 };
    t_nif.reads = g_readCount.load(std::memory_order_relaxed);
    t_nif.ntReads = bully::g_ntReadCount.load(std::memory_order_relaxed);
    if (t_nifDepth == 0 && t_nif.buf >= 0x80000000u && t_nif.buf < 0xC0000000u &&
        t_nif.size <= 0x2000000u && t_nif.size <= 0xC0000000u - t_nif.buf)
    {
        if (t_nif.size >= 0x100000u)
            SettleNif(base, t_nif.buf, t_nif.size);
        else if (t_streamId && t_nif.size && !(t_nif.size % 2048u))
        {
            // Sector-sized streamed assets can still be changing too. Only
            // pay the long settling delay when a short probe sees a write.
            const uint64_t before = NifHash(base, t_nif.buf, t_nif.size);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            if (before != NifHash(base, t_nif.buf, t_nif.size))
                SettleNif(base, t_nif.buf, t_nif.size);
        }
    }
    t_nif.hash = NifHash(base, t_nif.buf, t_nif.size);
    if (t_nifDepth == 0 && t_nif.buf >= 0x80000000u && t_nif.buf < 0xC0000000u &&
        t_nif.size <= 0x800000u && t_nif.size <= 0xC0000000u - t_nif.buf)
    {
        t_nifSnap.resize(t_nif.size);
        std::memcpy(t_nifSnap.data(), base + t_nif.buf, t_nif.size);
        t_nif.snapped = true;
    }
    ++t_nifDepth;
    // The same file should hash the same in every run.
    if (t_nif.size >= 0x400000u)
        LOGI("nif load: buf=%08X size=%u hash=%016llX", t_nif.buf, t_nif.size, (unsigned long long)t_nif.hash);
    __imp__sub_826B7E38(ctx, base);
    --t_nifDepth;
    t_nif = outer;
}

PPC_FUNC_IMPL(__imp__sub_826B80E8);

// NiStream::GetObjectFromLinkID. Indexes m_kLinkIDs[m_uiLoadIndex++] (+400/+412)
// and then m_kObjects[linkId] (+300) with no bounds check; a desynced NIF hands
// raw texture bytes (e.g. 0x3525352D) as linkId and faults on m_kObjects[linkId].
PPC_FUNC(sub_826B80E8)
{
    static std::atomic<uint32_t> s_badLinkId{0};
    const uint32_t stream = ctx.r3.u32;
    if (stream < 0x80000000u || stream >= 0xBFFFFE00u)
    {
        ctx.r3.u64 = 0;
        return;
    }
    const uint32_t linkBase = *reinterpret_cast<const be32*>(base + stream + 400);
    const uint32_t linkCnt  = *reinterpret_cast<const be32*>(base + stream + 408);
    const uint32_t idx      = *reinterpret_cast<const be32*>(base + stream + 412);
    if (linkBase < 0x80000000u || linkBase >= 0xC0000000u ||
        idx >= linkCnt || idx >= (0xC0000000u - linkBase) / 4u)
    {
        if (s_badLinkId.fetch_add(1, std::memory_order_relaxed) < 8)
            LOGW("bad linkIdx 826B80E8: id=%u idx=%u/%u linkBase=%08X lr=%08X",
                 t_streamId, idx, linkCnt, linkBase, uint32_t(ctx.lr));
        ctx.r3.u64 = 0;
        return;
    }
    const uint32_t linkId = *reinterpret_cast<const be32*>(base + linkBase + idx * 4u);
    if (linkId != 0xFFFFFFFFu)
    {
        const uint32_t objBase = *reinterpret_cast<const be32*>(base + stream + 300);
        const uint32_t objCnt  = *reinterpret_cast<const be32*>(base + stream + 308);
        if (objBase < 0x80000000u || objBase >= 0xC0000000u ||
            linkId >= objCnt || linkId >= (0xC0000000u - objBase) / 4u)
        {
            *reinterpret_cast<be32*>(base + stream + 412) = idx + 1u;
            if (s_badLinkId.fetch_add(1, std::memory_order_relaxed) < 8)
                LOGW("bad linkId 826B80E8: id=%u idx=%u/%u linkId=%08X objBase=%08X objCnt=%u lr=%08X",
                     t_streamId, idx, linkCnt, linkId, objBase, objCnt, uint32_t(ctx.lr));
            ctx.r3.u64 = 0;
            return;
        }
    }
    __imp__sub_826B80E8(ctx, base);
}

PPC_FUNC_IMPL(__imp__sub_826B96D0);

// NiStream::ReadMultipleLinkIDs. Reads a 32-bit link count via mem->m_pfnRead
// into uninitialized stack slot r1+80 (entry_r1 - 64) and pushes that many
// entries into m_kLinkIDs (growing 1->2->...->4M = 16 MB) with no EOF check.
PPC_FUNC(sub_826B96D0)
{
    auto dumpRecentReads = []() {
        const uint32_t total = g_readCount.load(std::memory_order_relaxed);
        for (uint32_t i = total > 4 ? total - 4 : 0; i < total; ++i)
        {
            const StreamRead& r = g_reads[i % kReadRingSize];
            LOGW("  recent cdread #%u: sec=%u cnt=%u buf=%08X lr=%08X",
                 r.n, r.sector, r.count, r.buf, r.lr);
        }
    };
    static std::atomic<uint32_t> s_badLinks{0};
    // Pre-zero the callee's local count slot (entry_r1 - 144 + 80) so an EOF
    // short read cannot leave stale stack garbage as the loop bound.
    if (ctx.r1.u32 >= 0x80000040u && ctx.r1.u32 < 0xC0000000u)
        *reinterpret_cast<be32*>(base + ctx.r1.u32 - 64u) = 0u;

    const uint32_t stream = ctx.r3.u32;
    if (stream >= 0x80000000u && stream < 0xBFFFFE00u)
    {
        const uint32_t mem = *reinterpret_cast<const be32*>(base + stream + 392);
        t_nif.mem = mem;
        if (mem >= 0x80000000u && mem < 0xBFFFFFE0u)
        {
            const uint32_t fn  = *reinterpret_cast<const be32*>(base + mem + 8);
            const uint32_t buf = *reinterpret_cast<const be32*>(base + mem + 16);
            const uint32_t pos = *reinterpret_cast<const be32*>(base + mem + 20);
            const uint32_t sz  = *reinterpret_cast<const be32*>(base + mem + 24);
            const bool knownFn = (fn == 0x82B449E8u || fn == 0x82B44840u || fn == 0x82B44970u);
            if (buf >= 0x80000000u && buf < 0xBFFFFFE0u && sz >= 4u &&
                pos <= sz - 4u && pos < 0xBFFFFFE0u - buf)
            {
                const uint32_t raw = *reinterpret_cast<const be32*>(base + buf + pos);
                // 0x82B449E8 is NiMemStream::MemReadAndSwap (byte-swaps 4-byte count).
                const bool swapped = (fn == 0x82B449E8u);
                const uint32_t count = swapped ? __builtin_bswap32(raw) : raw;
                const uint32_t rem = sz - pos - 4u;
                const bool bad = count > 65536u || uint64_t(count) * 4ull > rem ||
                                 (!knownFn && (__builtin_bswap32(raw) > 65536u && raw > 65536u));
                if (bad)
                {
                    if (s_badLinks.fetch_add(1, std::memory_order_relaxed) < 8)
                    {
                        LOGW("bad links 826B96D0: id=%u fn=%08X raw=%08X count=%u (0x%X) rem=%u pos=%u sz=%u lr=%08X",
                             t_streamId, fn, raw, count, count, rem, pos, sz, uint32_t(ctx.lr));
                        DumpNifContext(base, "bad links", mem);
                        dumpRecentReads();
                    }
                    *reinterpret_cast<be32*>(base + buf + pos) = 0u;
                }
            }
            else if (fn != 0x82688ED8u && s_badLinks.fetch_add(1, std::memory_order_relaxed) < 8)
            {
                // Ignore 0x82688ED8 (NiFile stream, where +16 is buffer size 0x8000, not a pointer).
                LOGW("bad links 826B96D0 (eof/buf): id=%u fn=%08X buf=%08X pos=%u sz=%u lr=%08X",
                     t_streamId, fn, buf, pos, sz, uint32_t(ctx.lr));
                DumpNifContext(base, "bad links", mem);
                dumpRecentReads();
            }
            // A memory stream needs a complete count. At EOF even reading
            // that count fails, leaving the caller's old stack data in use.
            const bool shortRead = pos > sz || sz - pos < 4u;
            if (knownFn && t_nifDepth && stream == t_nif.stream && buf == t_nif.buf)
                t_nif.shortLinkRead = shortRead;
            if (knownFn && shortRead) return;
        }
    }
    __imp__sub_826B96D0(ctx, base);
}

PPC_FUNC_IMPL(__imp__sub_8284E700);

// Diagnostic hook on NiTPrimitiveArray<uint32_t>::SetSize to capture any
// unexpected huge array growth (e.g. m_kLinkIDs from sub_826B96D0).
PPC_FUNC(sub_8284E700)
{
    const uint32_t newCap = ctx.r4.u32;
    if (newCap > 65536u)
    {
        static std::atomic<uint32_t> s_badGrow{0};
        if (s_badGrow.fetch_add(1, std::memory_order_relaxed) < 8)
        {
            const uint32_t arr = ctx.r3.u32;
            uint32_t oldCap = 0, cnt = 0;
            if (arr >= 0x80000000u && arr < 0xBFFFFFF0u)
            {
                oldCap = *reinterpret_cast<const be32*>(base + arr + 4);
                cnt    = *reinterpret_cast<const be32*>(base + arr + 8);
            }
            LOGW("bad grow 8284E700: lr=%08X arr=%08X newCap=%u (0x%X) oldCap=%u cnt=%u",
                 uint32_t(ctx.lr), arr, newCap, newCap, oldCap, cnt);
            DumpNifContext(base, "bad grow", t_nif.mem);
            const uint32_t total = g_readCount.load(std::memory_order_relaxed);
            for (uint32_t i = total > 4 ? total - 4 : 0; i < total; ++i)
            {
                const StreamRead& r = g_reads[i % kReadRingSize];
                LOGW("  recent cdread #%u: sec=%u cnt=%u buf=%08X lr=%08X",
                     r.n, r.sector, r.count, r.buf, r.lr);
            }
        }
    }
    __imp__sub_8284E700(ctx, base);
}

PPC_FUNC_IMPL(__imp__sub_826B95D0);

// NiStream::LoadLinkID. When called from NiPixelData::LoadBinary (0x826A36C4),
// the next dword read is m_uiMipmapLevels, which indexes three 16-entry stack
// arrays with no bounds check; a corrupt/desynced NIF smashes NiMemStream::m_pfnRead.
PPC_FUNC(sub_826B95D0)
{
    const uint32_t lr = uint32_t(ctx.lr);
    const uint32_t stream = ctx.r3.u32;
    if (stream >= 0x80000000u && stream < 0xBFFFFE00u)
        t_nif.mem = *reinterpret_cast<const be32*>(base + stream + 392);
    __imp__sub_826B95D0(ctx, base);
    if (lr == 0x826A36C4u && stream >= 0x80000000u && stream < 0xBFFFFE00u)
    {
        const uint32_t mem = *reinterpret_cast<const be32*>(base + stream + 392);
        if (mem >= 0x80000000u && mem < 0xBFFFFFE0u)
        {
            const uint32_t buf = *reinterpret_cast<const be32*>(base + mem + 16);
            const uint32_t pos = *reinterpret_cast<const be32*>(base + mem + 20);
            const uint32_t sz  = *reinterpret_cast<const be32*>(base + mem + 24);
            if (buf >= 0x80000000u && pos + 8 <= sz && buf + pos < 0xBFFFFFE0u)
            {
                const uint32_t mips = *reinterpret_cast<const be32*>(base + buf + pos);
                if (mips > 16u)
                {
                    static std::atomic<uint32_t> s_badMips{0};
                    if (s_badMips.fetch_add(1, std::memory_order_relaxed) < 8)
                    {
                        LOGW("bad mips 826A3698: mips=%u (0x%X) stride=%u",
                             mips, mips, uint32_t(*reinterpret_cast<const be32*>(base + buf + pos + 4)));
                        DumpNifContext(base, "bad mips", mem);
                    }
                    // Skip the unbounded 16-entry stack loop and prevent stack smash.
                    *reinterpret_cast<be32*>(base + buf + pos) = 0u;
                    t_nif.mem = mem;
                    AbandonNif(base);
                }
            }
        }
    }
}

PPC_FUNC_IMPL(__imp__sub_82191478);

namespace
{
    bool StringRange(uint32_t address, uint32_t bytes)
    {
        if (address < 0x80000000u || address > 0xC0000000u - bytes) return false;
#ifdef MW3_PS4_BOOT
        return guest::IsMapped(address, bytes);
#else
        return true;
#endif
    }

    bool ValidString(uint32_t str)
    {
        // The guest touches the reference count eight bytes before the
        // characters. 0x82000002 passes a pointer-only check but its
        // header starts at 0x81FFFFFA, outside the mapped image.
        return !str || (str >= 8 && StringRange(str - 8, 9));
    }
}

PPC_FUNC(sub_82191478)
{
    // After a short link read the next NiStream string index can be stale
    // even when the computed slot happens to be mapped. Only suppress this
    // caller while the same memory stream still lacks a complete index.
    if (t_nif.shortLinkRead && uint32_t(ctx.lr) == 0x826B9F9Cu &&
        t_nif.mem && StringRange(t_nif.mem, 28))
    {
        const uint32_t mem = t_nif.mem;
        const uint32_t buf = *reinterpret_cast<const be32*>(base + mem + 16);
        const uint32_t pos = *reinterpret_cast<const be32*>(base + mem + 20);
        const uint32_t size = *reinterpret_cast<const be32*>(base + mem + 24);
        if (buf == t_nif.buf && (pos > size || size - pos < 4u)) return;
    }
    const uint32_t dst = ctx.r3.u32;
    const uint32_t src = ctx.r4.u32;
    if (!(dst & 3) && !(src & 3) && StringRange(dst, 4) && StringRange(src, 4))
    {
        const uint32_t str = *reinterpret_cast<const be32*>(base + src);
        const uint32_t old = *reinterpret_cast<const be32*>(base + dst);
        if (!ValidString(str) || !ValidString(old))
        {
            static std::atomic<uint32_t> s_badStr{0};
            if (s_badStr.fetch_add(1, std::memory_order_relaxed) < 8)
            {
                LOGW("bad str 82191478: lr=%08X dst=%08X src=%08X str=%08X old=%08X",
                     uint32_t(ctx.lr), dst, src, str, old);
                DumpNifContext(base, "bad str", 0);
            }
            // Leave a valid destination intact. Do not let destruction
            // later release an invalid reference already in the object.
            if (!ValidString(old)) *reinterpret_cast<be32*>(base + dst) = 0u;
            return;
        }
        __imp__sub_82191478(ctx, base);
        return;
    }
    static std::atomic<uint32_t> s_badArg{0};
    if (s_badArg.fetch_add(1, std::memory_order_relaxed) < 8)
    {
        LOGW("bad arg 82191478: lr=%08X dst=%08X src=%08X",
             uint32_t(ctx.lr), dst, src);
        DumpNifContext(base, "bad arg", 0);
    }
    if (src != 0 && (src < 0x80000000u || src >= 0xC0000000u))
        AbandonNif(base);
}

PPC_FUNC_IMPL(__imp__sub_823D0D88);

PPC_FUNC(sub_823D0D88)
{
    const uint32_t data = ctx.r4.u32;
    if (data >= 0x80000000u && data < 0xC0000000u)
    {
        const uint32_t end = *reinterpret_cast<const be32*>(base + data + 0);
        const uint32_t start = *reinterpret_cast<const be32*>(base + data + 4);
        const uint32_t len = end - start;
        if (end >= start && len <= 0x04000000u)
        {
            __imp__sub_823D0D88(ctx, base);
            return;
        }
        static std::atomic<uint32_t> s_badCopy{0};
        if (s_badCopy.fetch_add(1, std::memory_order_relaxed) < 8)
            LOGW("bad stream 823D0D88: lr=%08X data=%08X end=%08X start=%08X len=%08X",
                 uint32_t(ctx.lr), data, end, start, len);
        ctx.r3.u64 = 0;
        return;
    }
    ctx.r3.u64 = 0;
}

PPC_FUNC_IMPL(__imp__sub_826C3F80);

PPC_FUNC(sub_826C3F80)
{
    const uint32_t obj = ctx.r3.u32;
    const uint32_t mode = ctx.r4.u32;
    if (mode != 1 && mode != 2 && obj >= 0x80000000u && obj < 0xC0000000u)
    {
        const uint32_t p1 = *reinterpret_cast<const be32*>(base + obj + 12);
        if (p1 >= 0x80000000u && p1 < 0xC0000000u)
        {
            const uint32_t p2 = *reinterpret_cast<const be32*>(base + p1 + 8);
            const uint32_t p3 = *reinterpret_cast<const be32*>(base + p1 + 12);
            if (p2 != 0 && p3 >= 0x80000000u && p3 < 0xC0000000u)
            {
                const uint32_t target = *reinterpret_cast<const be32*>(base + p3 + 40);
                if (target >= 0x80000000u && target < 0xC0000000u)
                {
                    const uint32_t vt = *reinterpret_cast<const be32*>(base + target + 0);
                    const uint32_t fn = (vt >= 0x80000000u && vt < 0xC0000000u)
                                            ? uint32_t(*reinterpret_cast<const be32*>(base + vt + 4))
                                            : 0u;
                    if (fn < 0x82000000u || fn >= 0x83160000u || PPC_LOOKUP_FUNC(base, fn) == nullptr)
                    {
                        static std::atomic<uint32_t> s_badFn{0};
                        if (s_badFn.fetch_add(1, std::memory_order_relaxed) < 8)
                            LOGW("bad vtbl 826C3F80: lr=%08X obj=%08X target=%08X vt=%08X fn=%08X",
                                 uint32_t(ctx.lr), obj, target, vt, fn);
                        ctx.r3.u64 = 0;
                        return;
                    }
                }
            }
        }
    }
    __imp__sub_826C3F80(ctx, base);
}

PPC_FUNC_IMPL(__imp__sub_822BDF10);

PPC_FUNC(sub_822BDF10)
{
    const uint32_t obj = ctx.r3.u32;
    if (obj >= 0x80000000u && obj < 0xC0000000u)
    {
        const uint32_t sub = *reinterpret_cast<const be32*>(base + obj + 232);
        if (sub >= 0x80000000u && sub < 0xC0000000u)
        {
            const uint32_t vt = *reinterpret_cast<const be32*>(base + sub + 0);
            const uint32_t fn = (vt >= 0x80000000u && vt < 0xC0000000u)
                                    ? uint32_t(*reinterpret_cast<const be32*>(base + vt + 76))
                                    : 0u;
            if (fn >= 0x82000000u && fn < 0x83160000u && PPC_LOOKUP_FUNC(base, fn) != nullptr)
            {
                __imp__sub_822BDF10(ctx, base);
                return;
            }
            static std::atomic<uint32_t> s_badFn{0};
            if (s_badFn.fetch_add(1, std::memory_order_relaxed) < 8)
                LOGW("bad vtbl 822BDF10: lr=%08X obj=%08X sub=%08X vt=%08X fn=%08X",
                     uint32_t(ctx.lr), obj, sub, vt, fn);
        }
    }
    ctx.r3.u64 = 0;
}

PPC_FUNC_IMPL(__imp__sub_8258F5B8);

namespace
{
    // The guest's own instructions, so the streaming routines can be read
    // without the generated sources. Eight big-endian words a line.
    void DumpGuestWords(const uint8_t* base, const char* tag, uint32_t address, uint32_t bytes)
    {
        for (uint32_t at = address; at < address + bytes; at += 32)
        {
            uint32_t w[8];
            for (uint32_t i = 0; i < 8; ++i)
                w[i] = *reinterpret_cast<const be32*>(base + at + i * 4);
            bully::Trace("%s %08X: %08X %08X %08X %08X %08X %08X %08X %08X", tag, at,
                 w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
        }
    }
}

// CdStreamRead. The game's own routine runs: reading World.img here instead
// left its streaming thread (8258F028) asleep and its channel state untouched.
PPC_FUNC(sub_8258F5B8)
{
    const uint32_t ch = ctx.r3.u32;
    const uint32_t buf = ctx.r4.u32;
    const uint32_t sector = ctx.r5.u32;
    const uint32_t count = ctx.r6.u32;
    const uint32_t lr = uint32_t(ctx.lr);

    static std::atomic<uint32_t> s_calls{0};
    const uint32_t n = s_calls.fetch_add(1, std::memory_order_relaxed);
    g_reads[g_readCount.load(std::memory_order_relaxed) % kReadRingSize] = { n, sector, count, buf, lr };
    g_readCount.fetch_add(1, std::memory_order_relaxed);
    if (n == 0)
    {
        DumpGuestWords(base, "code CdStreamRead", 0x8258F5B8u, 0x200u);
        DumpGuestWords(base, "code CdStreamSync", 0x8258EF60u, 0x140u);
        DumpGuestWords(base, "code CdStreamThread", 0x8258F028u, 0x240u);
        // The loader that was handed a script, what calls it, and the chain
        // that faulted afterwards (named from funcmap.txt).
        static constexpr struct { uint32_t at, size; } kCode[] = {
            { 0x824920E0u, 0x100u }, { 0x822DB888u, 0x400u }, { 0x822DE500u, 0x3A0u },
            { 0x823C4F88u, 0xE0u },  { 0x826B7E38u, 0xE0u },  { 0x826BABD8u, 0x5A0u },
            { 0x826A2020u, 0x460u }, { 0x82696698u, 0x80u },  { 0x826B96D0u, 0x100u },
            { 0x8284E700u, 0xA0u },
            // Queuing a read, and the XDK's ReadFile and GetOverlappedResult.
            { 0x8258F478u, 0x140u }, { 0x828BCB08u, 0x140u }, { 0x828BD288u, 0xC0u },
        };
        for (const auto& c : kCode) DumpGuestWords(base, "code loader", c.at, c.size);
    }
    if (n < 4) DumpGuestWords(base, "CdStream globals", 0x830FB540u, 0x60u);

    __imp__sub_8258F5B8(ctx, base);

    if (n < 32 || (n % 10000u) == 0)
        bully::Trace("cdread #%u: lr=%08X ch=%u buf=%08X sec=%u cnt=%u ret=%u",
             n, lr, ch, buf, sector, count, ctx.r3.u32);
}

PPC_FUNC_IMPL(__imp__sub_828BD288);

// GetOverlappedResult(hFile, lpOverlapped, lpNumberOfBytesTransferred, bWait).
// The XDK waits once, on ov.hEvent or else hFile, and does not look at
// ov.Internal again. A file handle is AlwaysSignalled here, and an event can
// still be set from an earlier request, so the wait returns while XCompress
// (guest thread 11) is still decompressing into the caller's buffer. Wait
// until ov.Internal leaves STATUS_PENDING (0x103), with or without an event.
PPC_FUNC(sub_828BD288)
{
    const uint32_t hFile = ctx.r3.u32;
    const uint32_t ov = ctx.r4.u32;
    const uint32_t bWait = ctx.r6.u32;
    // The marker file goes back to leaving event requests to the guest, to
    // compare the two without a rebuild.
    static const bool skipEvents = access("/data/bully-se-ps4/no-read-wait", F_OK) == 0;
    if (bWait != 0 && ov >= 0x80000000u && ov < 0xBFFFFFE0u)
    {
        const uint32_t* internal = reinterpret_cast<const uint32_t*>(base + ov);
        const uint32_t hEvent = *reinterpret_cast<const be32*>(base + ov + 16u);
        if (!(skipEvents && hEvent != 0) &&
            __builtin_bswap32(__atomic_load_n(internal, __ATOMIC_ACQUIRE)) == 0x103u)
        {
            // However short the wait, say that a request was still pending.
            static std::atomic<uint32_t> s_pendingLogs{0};
            if (s_pendingLogs.fetch_add(1, std::memory_order_relaxed) < 32)
                LOGI("ovpending 828BD288: h=%08X ev=%08X ov=%08X lr=%08X", hFile, hEvent, ov, uint32_t(ctx.lr));
            const auto start = std::chrono::steady_clock::now();
            auto nextLog = start + std::chrono::seconds(2);
            uint32_t logs = 0;
            while (__builtin_bswap32(__atomic_load_n(internal, __ATOMIC_ACQUIRE)) == 0x103u)
            {
                const auto now = std::chrono::steady_clock::now();
                const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
                std::this_thread::sleep_for(elapsedMs < 50 ? std::chrono::microseconds(100)
                                                           : std::chrono::microseconds(500));
                if (now >= nextLog && logs < 20)
                {
                    ++logs;
                    nextLog = now + std::chrono::seconds(2);
                    const uint32_t bytes = *reinterpret_cast<const be32*>(base + ov + 4u);
                    LOGW("ovwait 828BD288: h=%08X ev=%08X ov=%08X bytes=%u elapsed=%lldms lr=%08X",
                         hFile, hEvent, ov, bytes, (long long)elapsedMs, uint32_t(ctx.lr));
                    bully::Trace("ovwait 828BD288: h=%08X ev=%08X ov=%08X bytes=%u elapsed=%lldms lr=%08X",
                                 hFile, hEvent, ov, bytes, (long long)elapsedMs, uint32_t(ctx.lr));
                }
            }
            const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count();
            if (elapsedMs >= 50)
            {
                const uint32_t st = *reinterpret_cast<const be32*>(base + ov);
                const uint32_t bytes = *reinterpret_cast<const be32*>(base + ov + 4u);
                static std::atomic<uint32_t> s_doneLogs{0};
                if (s_doneLogs.fetch_add(1, std::memory_order_relaxed) < 128)
                {
                    LOGI("ovdone 828BD288: h=%08X ev=%08X ov=%08X st=%08X bytes=%u elapsed=%lldms lr=%08X",
                         hFile, hEvent, ov, st, bytes, (long long)elapsedMs, uint32_t(ctx.lr));
                    bully::Trace("ovdone 828BD288: h=%08X ev=%08X ov=%08X st=%08X bytes=%u elapsed=%lldms lr=%08X",
                                 hFile, hEvent, ov, st, bytes, (long long)elapsedMs, uint32_t(ctx.lr));
                }
            }
        }
    }
    __imp__sub_828BD288(ctx, base);
}

PPC_FUNC_IMPL(__imp__sub_8258EF60);

// CdStreamSync(channel). The guest's version reads the sector count, then sets
// "I am waiting" and sleeps on the channel's semaphore. The streaming thread
// clears the count and only then looks at that flag, so a read finishing in
// between wakes nobody, and the main thread sleeps for good. Watch the count
// instead, and leave the flag clear so the semaphore is never used.
PPC_FUNC(sub_8258EF60)
{
    if (base[0x830FB54Cu] == 0) // streaming without its thread: nothing to race
    {
        __imp__sub_8258EF60(ctx, base);
        return;
    }
    const uint32_t channel = *reinterpret_cast<const be32*>(base + 0x830FB544u) + ctx.r3.u32 * 0x38u;
    const uint32_t* count = reinterpret_cast<const uint32_t*>(base + channel + 4u);
    const auto word = [&](uint32_t at) { return uint32_t(*reinterpret_cast<const be32*>(base + at)); };
    const auto start = std::chrono::steady_clock::now();
    auto nextReport = start + std::chrono::seconds(5);
    uint32_t reports = 0;
    // Zero reads the same in either byte order.
    while (__atomic_load_n(count, __ATOMIC_ACQUIRE) != 0)
    {
        std::this_thread::sleep_for(std::chrono::microseconds(100));
        const auto now = std::chrono::steady_clock::now();
        if (now >= nextReport && reports < 20)
        {
            ++reports;
            nextReport = now + std::chrono::seconds(5);
            const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
            LOGW("cdsync waiting: ch=%u lr=%08X cnt=%u ov=%08X bytes=%u elapsed=%lldms",
                 ctx.r3.u32, uint32_t(ctx.lr), word(channel + 4u), word(channel + 0x20u),
                 word(channel + 0x24u), (long long)elapsedMs);
            bully::Trace("cdsync stuck: ch=%u lr=%08X cnt=%u ov=%08X bytes=%u elapsed=%lldms",
                         ctx.r3.u32, uint32_t(ctx.lr), word(channel + 4u), word(channel + 0x20u),
                         word(channel + 0x24u), (long long)elapsedMs);
            if (reports == 1)
            {
                DumpGuestWords(base, "CdStream channel", channel, 0x40u);
                DumpGuestWords(base, "CdStream globals", 0x830FB540u, 0x60u);
            }
        }
    }
    // Wait without a premature timeout until OVERLAPPED.Internal leaves
    // STATUS_PENDING (0x103): timing out at 10s previously returned a buffer
    // while guest thread 11 was still decompressing a 7 MB NIF into it.
    const uint32_t* internal = reinterpret_cast<const uint32_t*>(base + channel + 0x20u);
    const uint32_t atSync = word(channel + 0x20u);
    auto nextOvLog = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    uint32_t ovLogs = 0;
    while (__builtin_bswap32(__atomic_load_n(internal, __ATOMIC_ACQUIRE)) == 0x103u)
    {
        std::this_thread::sleep_for(std::chrono::microseconds(100));
        const auto now = std::chrono::steady_clock::now();
        if (now >= nextOvLog && ovLogs < 20)
        {
            ++ovLogs;
            nextOvLog = now + std::chrono::seconds(2);
            const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
            LOGW("cdsync ovwait: ch=%u lr=%08X bytes=%u elapsed=%lldms",
                 ctx.r3.u32, uint32_t(ctx.lr), word(channel + 0x24u), (long long)elapsedMs);
            bully::Trace("cdsync ovwait: ch=%u lr=%08X bytes=%u elapsed=%lldms",
                         ctx.r3.u32, uint32_t(ctx.lr), word(channel + 0x24u), (long long)elapsedMs);
        }
    }

    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    static std::atomic<uint32_t> s_logged{0};
    const uint32_t buffer = word(channel + 8u);
    const uint32_t reads = g_readCount.load(std::memory_order_relaxed);
    if (reads != 0 && buffer >= 0x80000000u && buffer < 0xC0000000u)
    {
        const uint32_t n = s_logged.load(std::memory_order_relaxed);
        if ((n < 80 || atSync == 0x103u || elapsedMs >= 50) && n < 200)
        {
            s_logged.fetch_add(1, std::memory_order_relaxed);
            const StreamRead& r = g_reads[(reads - 1) % kReadRingSize];
            bully::Trace("cdsync #%u: sec=%u st=%08X ov=%08X->%08X bytes=%u elapsed=%lldms data=%08X %08X %08X",
                 r.n, r.sector, word(channel + 0x10u), atSync, word(channel + 0x20u),
                 word(channel + 0x24u), (long long)elapsedMs, word(buffer), word(buffer + 4u), word(buffer + 8u));
        }
    }
    *reinterpret_cast<be32*>(base + channel + 0x18u) = 0u;
    ctx.r3.u64 = uint32_t(*reinterpret_cast<const be32*>(base + channel + 0x10u));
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

PPC_FUNC_IMPL(__imp__sub_823BF780);

PPC_FUNC(sub_823BF780)
{
    struct AllocFrame { uint32_t heap, size; };
    thread_local AllocFrame t_frames[64];
    thread_local uint32_t t_allocDepth = 0;

    const uint32_t heap = ctx.r3.u32;
    const uint32_t size = ctx.r4.u32;
    uint32_t same = 0;
    for (uint32_t i = 0; i < t_allocDepth && i < 64; ++i)
        if (t_frames[i].heap == heap && t_frames[i].size == size)
            ++same;

    if (same == 1 || same == 13 || t_allocDepth >= 48)
    {
        static std::atomic<uint32_t> s_logCnt{0};
        if (s_logCnt.fetch_add(1, std::memory_order_relaxed) < 12)
        {
            uint32_t hStart = 0, hEnd = 0, hUsed = 0, hTotal = 0;
            if (heap >= 0x80000000u && heap < 0xBFFFFF00u)
            {
                hStart = *reinterpret_cast<const be32*>(base + heap + 4);
                hEnd   = *reinterpret_cast<const be32*>(base + heap + 8);
                hUsed  = *reinterpret_cast<const be32*>(base + heap + 144);
                hTotal = *reinterpret_cast<const be32*>(base + heap + 148);
            }
            char trace[256];
            int pos = std::snprintf(trace, sizeof trace, "stack:");
            uint32_t sp = ctx.r1.u32;
            for (int d = 0; d < 10 && sp >= 0x80000000u && sp < 0xC0000000u && pos < int(sizeof(trace)) - 12; ++d)
            {
                const uint32_t nextSp = *reinterpret_cast<const be32*>(base + sp);
                if (nextSp <= sp || nextSp >= 0xC0000000u || nextSp - sp > 0x100000u) break;
                const uint32_t ret = *reinterpret_cast<const be32*>(base + nextSp - 8u);
                if (!ret) break;
                pos += std::snprintf(trace + pos, sizeof(trace) - pos, " %08X", ret);
                sp = nextSp;
            }
            LOGW("alloc retry 823BF780: depth=%u same=%u heap=%08X size=%u (0x%X) r5=%08X lr=%08X range=%08X..%08X used=%u total=%u %s",
                 t_allocDepth, same, heap, size, size, ctx.r5.u32, uint32_t(ctx.lr),
                 hStart, hEnd, hUsed, hTotal, trace);
        }
    }

    if (same >= 14 || t_allocDepth >= 48)
    {
        static std::atomic<uint32_t> s_recCnt{0};
        if (s_recCnt.fetch_add(1, std::memory_order_relaxed) < 8)
            LOGW("alloc recursion cap 823BF780: depth=%u same=%u heap=%08X size=%u (0x%X) lr=%08X",
                 t_allocDepth, same, heap, size, size, uint32_t(ctx.lr));
        ctx.r3.u64 = 0;
        return;
    }

    if (t_allocDepth < 64)
        t_frames[t_allocDepth] = { heap, size };
    ++t_allocDepth;
    __imp__sub_823BF780(ctx, base);
    --t_allocDepth;
}

// Single VdSwap caller (BullyRecomp perf-hooks.toml: 0x828E6D84).
// Motion-blur strength hook (BullyRecomp perf-hooks.toml: 0x82310DE8, r3).
#endif
