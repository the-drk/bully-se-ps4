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
}

