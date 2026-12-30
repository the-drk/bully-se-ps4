// Host test of runtime/ps4/guest_memory_ps4.cpp's layout logic, with the Orbis
// calls faked over a memfd. It says nothing about how a real console behaves.
#include "guest_memory.h"
#include "fake_orbis_memory.h"
#define CHECK(x) do { if (!(x)) { std::printf("FAIL: %s\n", #x); return 1; } } while (0)
int main()
{
    CHECK(g_fd >= 0);
    CHECK(guest::Commit(0, 0));
    CHECK(!guest::Commit(0, 1) && g_allocations == 0);
    uint8_t* base = guest::Initialise();
    CHECK(base);
    CHECK(g_aliasingCalls == 1); // required even with MW2_NO_LOGGING
    base[0xA0001234u] = 42;  CHECK(base[0xC0001234u] == 42);   // the two windows alias
    base[0xDFFFFFFFu] = 7;   CHECK(base[0xBFFFFFFFu] == 7);
    CHECK(base[0] == 0);
    // XMA startup writes these registers before entering the guest. Access
    // without a test-side Commit: this caught the first hardware boot crash.
    auto* xma = reinterpret_cast<uint32_t*>(base + 0x7FEA1800u);
    CHECK(*xma == 0);
    *xma = 0x5000;
    CHECK(*xma == 0x5000);
    *reinterpret_cast<uint32_t*>(base + 0x7FEA1818u) = 0xFFFF;
    // Headless still polls the GPU write pointer and writes display status.
    CHECK(*reinterpret_cast<uint32_t*>(base + 0x7FC80714u) == 0);
    *reinterpret_cast<uint32_t*>(base + 0x7FC86544u) = 1;
    CHECK(*reinterpret_cast<uint32_t*>(base + 0x7FC86544u) == 1);
    base[0x7FC9400Bu] = 42; // last byte of the register file (0x5003 words)
    CHECK(base[0x7FC9400Bu] == 42);
    base[guest::kHeapBase] = 1; base[guest::kHeapEnd - 1] = 1;
    const off_t used = g_next;
    CHECK(!guest::IsMapped(0x81FFFFFAu, 9));
    CHECK(guest::IsMapped(0x82000000u, 9));
    CHECK(!guest::IsMapped(0xFFFFFFFFu, 2));
    CHECK(!guest::IsMapped(0x7000FFFFu, 2));
    CHECK(g_next == used);
    CHECK(guest::Commit(guest::kHeapBase, 4096) && g_next == used);   // no double mapping
    CHECK(guest::Commit(0x7000FFFFu, 2));                             // straddles two chunks
    CHECK(guest::IsMapped(0x7000FFFFu, 2));
    base[0x7000FFFFu] = 3; base[0x70010000u] = 4;
    CHECK(base[0x7000FFFFu] == 3 && base[0x70010000u] == 4);
    const int allocations = g_allocations;
    CHECK(!guest::Commit(0xFFFFFFFFu, 2));
    CHECK(!guest::Commit(0xFFFF0000u, 0x10001u));
    CHECK(g_allocations == allocations);
    CHECK(guest::Commit(0xFFFFFFFFu, 1));
    base[0xFFFFFFFFu] = 5;
    CHECK(base[0xFFFFFFFFu] == 5);

    const off_t beforeFailure = g_next;
    g_failAllocate = true;
    CHECK(!guest::Commit(0x71000000u, 1));
    CHECK(g_next == beforeFailure && g_releases == 0);
    g_failAllocate = false;
    g_failMap = true;
    CHECK(!guest::Commit(0x71000000u, 1));
    CHECK(g_next == beforeFailure && g_releases == 1);
    g_failMap = false;
    CHECK(guest::Commit(0x71000000u, 1)); // failed map must not mark the chunk committed
    base[0x71000000u] = 6;
    CHECK(base[0x71000000u] == 6);
    std::printf("ok: %lld MiB of direct memory\n", (long long)(g_next >> 20));
}
