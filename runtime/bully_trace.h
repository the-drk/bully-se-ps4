// Disc-streaming trace for Bully, in a file of its own: the runtime log folds
// lines that differ only in their numbers (log.h), which would eat a code dump.
#pragma once
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <mutex>

namespace bully
{
    __attribute__((format(printf, 1, 2))) inline void Trace(const char* format, ...)
    {
        static std::mutex lock;
        std::lock_guard guard(lock);
        static std::FILE* file = std::fopen("/data/bully-se-ps4/cdstream-trace.txt", "w");
        if (!file) return;
        va_list args;
        va_start(args, format);
        std::vfprintf(file, format, args);
        va_end(args);
        std::fputc('\n', file);
        std::fflush(file);
    }

    // Recent NtReadFile calls, to detect reads overlapping a NIF buffer mid-load.
    struct NtReadEntry
    {
        uint32_t n = 0;
        uint32_t buf = 0;
        uint32_t len = 0;
        uint32_t lr = 0;
        int64_t off = 0;
        uint32_t done = 0;
    };
    inline constexpr uint32_t kNtReadRingSize = 64;
    inline NtReadEntry g_ntReads[kNtReadRingSize]{};
    inline std::atomic<uint32_t> g_ntReadCount{0};

    inline uint32_t NoteNtReadStart(uint32_t buf, uint32_t len, int64_t off, uint32_t lr)
    {
        const uint32_t n = g_ntReadCount.fetch_add(1, std::memory_order_relaxed);
        g_ntReads[n % kNtReadRingSize] = { n, buf, len, lr, off, 0 };
        return n;
    }

    inline void NoteNtReadDone(uint32_t n)
    {
        NtReadEntry& e = g_ntReads[n % kNtReadRingSize];
        if (e.n == n) __atomic_store_n(&e.done, 1u, __ATOMIC_RELEASE);
    }

    // Per-tile PM4 draw/predication counters (GPU ring consumer thread only).
    struct TileDiag
    {
        uint32_t predRun = 0;
        uint32_t predSkip = 0;
        uint32_t drawPkts = 0;
        uint32_t drawColour = 0;
        uint32_t drawOther = 0;
        uint32_t drawPredSkip = 0;
        uint64_t binMask = 0;
        uint64_t binSelect = 0;
        uint64_t skipMask = 0;
        uint64_t skipSelect = 0;
    };
    inline TileDiag g_tileDiag{};

    inline TileDiag TakeTileDiag()
    {
        const TileDiag d = g_tileDiag;
        g_tileDiag = {};
        return d;
    }

    // One-shot PM4 predication/draw/resolve dump (GPU ring consumer thread only)
    // to inspect why TR/BL/BR are skipped on quarter-screen frames and run on others.
    struct Pm4PredEvent
    {
        uint8_t kind = 0;    // 1=BIN_MASK, 2=BIN_SELECT, 3=DRAW, 4=RESOLVE
        uint8_t skipped = 0;
        uint8_t prim = 0;
        uint8_t mode = 0;
        uint32_t op = 0;
        uint32_t cnt = 0;
        uint32_t mask = 0;
        uint32_t win = 0;
        uint32_t tl = 0;
        uint32_t br = 0;
        uint32_t dst = 0;
        uint64_t binMask = 0;
        uint64_t binSelect = 0;
        uint64_t vh = 0;
        uint64_t ph = 0;
    };
    inline constexpr uint32_t kMaxPm4PredEvents = 256;
    inline Pm4PredEvent g_pm4PredEvents[kMaxPm4PredEvents]{};
    inline uint32_t g_pm4PredCount = 0;
    inline bool g_pm4PredOverflow = false;
    inline bool g_pm4DumpedQuarter = false;
    inline bool g_pm4DumpedMulti = false;

    inline bool Pm4DumpDone()
    {
        return g_pm4DumpedQuarter && g_pm4DumpedMulti;
    }

    inline void ResetPm4PredEvents()
    {
        g_pm4PredCount = 0;
        g_pm4PredOverflow = false;
    }

    inline void NotePm4PredEvent(const Pm4PredEvent& ev)
    {
        if (Pm4DumpDone()) return;
        if (g_pm4PredCount < kMaxPm4PredEvents)
            g_pm4PredEvents[g_pm4PredCount++] = ev;
        else
            g_pm4PredOverflow = true;
    }

    inline void DumpPm4PredEvents(const char* label, uint64_t frame)
    {
        Trace("pm4dump %s f=%llu count=%u overflow=%d", label, (unsigned long long)frame,
              g_pm4PredCount, g_pm4PredOverflow ? 1 : 0);
        for (uint32_t i = 0; i < g_pm4PredCount; ++i)
        {
            const Pm4PredEvent& e = g_pm4PredEvents[i];
            if (e.kind == 1 || e.kind == 2)
                Trace("  [%03u] %s op=%02X sk=%u bm=%llX bs=%llX", i,
                      e.kind == 1 ? "BM" : "BS", e.op, e.skipped,
                      (unsigned long long)e.binMask, (unsigned long long)e.binSelect);
            else if (e.kind == 3)
                Trace("  [%03u] DRW op=%02X sk=%u bm=%llX bs=%llX p=%u c=%u md=%u mk=%X win=%08X tl=%08X br=%08X vh=%016llX ph=%016llX",
                      i, e.op, e.skipped, (unsigned long long)e.binMask, (unsigned long long)e.binSelect,
                      e.prim, e.cnt, e.mode, e.mask, e.win, e.tl, e.br,
                      (unsigned long long)e.vh, (unsigned long long)e.ph);
            else if (e.kind == 4)
                Trace("  [%03u] RES dst=%08X bm=%llX bs=%llX win=%08X tl=%08X br=%08X",
                      i, e.dst, (unsigned long long)e.binMask, (unsigned long long)e.binSelect,
                      e.win, e.tl, e.br);
        }
    }
}
