#pragma once
#if defined(BULLY_PS4_BOOT) || defined(MW3_PS4_BOOT)
#include <atomic>
#include <cstdint>
namespace bootprogress
{
    // Independent relaxed counters: snapshots show activity, not a coherent
    // transaction or proof of menu arrival. Never walk guest/thread state here.
    inline std::atomic<uint64_t> opens{0}, openOk{0}, readRequests{0}, readsDone{0}, bytesRead{0};
    inline std::atomic<uint64_t> ringStarted{0}, ringDone{0}, dwordsDone{0}, swaps{0}, vblanks{0};
    // Mirrors stutters::Cost without enabling desktop signal/stack diagnostics.
    inline std::atomic<uint64_t> costUs[7]{};
    inline std::atomic<uint64_t> renderFrames{0};
}
#define MW3_BOOT_COUNT(counter, amount) \
    bootprogress::counter.fetch_add(amount, std::memory_order_relaxed)
#else
#define MW3_BOOT_COUNT(counter, amount) ((void)0)
#endif
