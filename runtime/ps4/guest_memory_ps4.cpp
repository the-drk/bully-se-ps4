// PS4 backend for runtime/guest_memory.h. Guest test 2 passed on console (5 Dec 2026).
// The PS4 has no memfd and no overcommit, so the guest space is reserved once
// and backed with direct memory: the physical bank is one allocation mapped at
// both windows, everything else is mapped in 64 KiB chunks.
#include "guest_memory.h"
#include "gpu/registers.h"
#ifdef MW3_PS4_MEMORY_TEST_LOG
// Asset-free probes need allocation errors in their results file, even when
// the rest of the runtime's logging is disabled.
extern void mw3_ps4_memory_log(const char*, ...) __attribute__((format(printf, 1, 2)));
#define LOGI(...) mw3_ps4_memory_log(__VA_ARGS__)
#define LOGE(...) mw3_ps4_memory_log(__VA_ARGS__)
#else
#include "log.h"
#endif
#include <ppc_config.h>
#include <sys/types.h>
#include <mutex>
#include <atomic>

extern "C" {
size_t sceKernelGetDirectMemorySize(void);
int32_t sceKernelEnableDmemAliasing(void);
int32_t sceKernelReserveVirtualRange(void** addr, size_t len, int flags, size_t align);
int32_t sceKernelAllocateDirectMemory(off_t start, off_t end, size_t len, size_t align, int type, off_t* out);
int32_t sceKernelReleaseDirectMemory(off_t start, size_t len);
int32_t sceKernelMapDirectMemory(void** addr, size_t len, int prot, int flags, off_t phys, size_t align);
}

static_assert(PPC_IMAGE_BASE + PPC_IMAGE_SIZE + PPC_CODE_SIZE * 2 <= guest::kHeapBase,
              "Guest image/function table overlaps the general heap");

namespace
{
    constexpr uint64_t kSpace = 0x100000000ull;
    constexpr uint64_t kChunk = 0x10000;       // a multiple of the 16 KiB page
    constexpr int kCpuReadWrite = 0x02;
    constexpr int kMapFixed = 0x10;
    constexpr int kWriteBackOnion = 0;

    uint8_t* g_base = nullptr;
    std::atomic<bool> g_mapped[kSpace / kChunk]{};
    std::mutex g_lock;

    bool Allocate(size_t size, off_t& phys)
    {
        const size_t available = sceKernelGetDirectMemorySize();
        const int32_t result = sceKernelAllocateDirectMemory(0, off_t(available), size,
                                                             kChunk, kWriteBackOnion, &phys);
        if (result != 0) LOGE("ps4: no %zu bytes of direct memory (0x%x; total %zu)", size, unsigned(result), available);
        return result == 0;
    }

    bool Map(uint64_t address, size_t size, off_t phys)
    {
        void* at = g_base + address;
        const int32_t result = sceKernelMapDirectMemory(&at, size, kCpuReadWrite, kMapFixed, phys, kChunk);
        if (result != 0 || at != g_base + address)
        {
            LOGE("ps4: mapping %zu bytes at guest %08llX failed (0x%x)", size,
                 (unsigned long long)address, unsigned(result));
            return false;
        }
        for (uint64_t c = address / kChunk; c < (address + size) / kChunk; ++c) g_mapped[c] = true;
        return true;
    }
}

uint8_t* guest::Base() { return g_base; }
extern "C" uint8_t* mw2_guest_base() { return g_base; }

// Chunks stay mapped for the lifetime of the guest. Publish completed
// mappings to the loader without taking the allocator lock on each string.
bool guest::IsMapped(uint32_t address, uint32_t size)
{
    const uint64_t end = uint64_t(address) + size;
    if (!g_base || !size || end > kSpace) return false;
    for (uint64_t c = address / kChunk; c <= (end - 1) / kChunk; ++c)
        if (!g_mapped[c].load(std::memory_order_acquire)) return false;
    return true;
}

bool guest::Commit(uint32_t address, uint32_t size)
{
    if (!size) return true;
    std::lock_guard<std::mutex> guard(g_lock);
    // Check before rounding or indexing: a 32-bit start and size can describe
    // a range past the reservation. The final byte at 0xFFFFFFFF is valid.
    if (!g_base || uint64_t(address) + size > kSpace) return false;
    const uint64_t end = (uint64_t(address) + size + kChunk - 1) / kChunk;
    for (uint64_t c = address / kChunk; c < end; )
    {
        if (g_mapped[c]) { ++c; continue; }
        uint64_t last = c;
        while (last < end && !g_mapped[last]) ++last;
        const size_t length = size_t((last - c) * kChunk);
        off_t phys = 0;
        if (!Allocate(length, phys)) return false;
        if (!Map(c * kChunk, length, phys))
        {
            const int32_t result = sceKernelReleaseDirectMemory(phys, length);
            if (result != 0) LOGE("ps4: releasing unmapped direct memory failed (0x%x)", unsigned(result));
            return false;
        }
        c = last;
    }
    return true;
}

// Called from a fault handler on Windows only; unused here.
bool guest::CommitOnTouch(const void*) { return false; }

uint8_t* guest::Initialise()
{
    void* base = reinterpret_cast<void*>(0x1000000000ull);   // a hint
    const int32_t reserved = sceKernelReserveVirtualRange(&base, kSpace, 0, kChunk);
    if (reserved != 0)
    {
        LOGE("ps4: could not reserve the 4 GiB guest space (0x%x; address %p)", unsigned(reserved), base);
        return nullptr;
    }
    g_base = static_cast<uint8_t*>(base);
    LOGI("ps4: reserved 4 GiB at %p", base);

    // Without this the kernel answers EBUSY to a second mapping of direct memory.
    // Logging can compile to nothing: the required kernel call must not be
    // hidden in a log argument (runtime test 2 exposed this with logging off).
    const int32_t aliasing = sceKernelEnableDmemAliasing();
    LOGI("ps4: sceKernelEnableDmemAliasing = 0x%x", unsigned(aliasing));

    const size_t bank = size_t(kPhysicalEnd - kPhysicalBase);
    off_t phys = 0;
    if (!Allocate(bank, phys) || !Map(kPhysicalBase, bank, phys) || !Map(kApertureBase, bank, phys))
        return nullptr;

    // The first chunk too: Linux gives a null guest read zeroes, and titles rely on it.
    const uint32_t imageAndTable = uint32_t(PPC_IMAGE_SIZE + PPC_CODE_SIZE * 2);
    if (!Commit(0, uint32_t(kChunk)) ||
        // The command processor and vblank worker run even without rendering.
        !Commit(0x7FC80000u, gpu::kRegisterCount * 4) ||
        // XMA register reads/writes are ordinary guest memory accesses. Unlike
        // desktop demand paging, reserved Orbis pages need explicit backing.
        !Commit(0x7FEA0000u, uint32_t(kChunk)) ||
        !Commit(uint32_t(PPC_IMAGE_BASE), imageAndTable) ||
        !Commit(kHeapBase, kHeapEnd - kHeapBase))
        return nullptr;
    return g_base;
}
