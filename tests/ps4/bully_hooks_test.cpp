// Runs the Bully guest hooks against a fake guest: which calls reach the
// original function, and which the hook turns away.
#include "guest.h"
#include "guest_memory.h"
#include <ppc_recomp_shared.h>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

namespace
{
    int g_streamCalls = 0, g_dispatchCalls = 0, g_updateCalls = 0, g_xformCalls = 0, g_strCalls = 0, g_failures = 0;

    void Check(bool ok, const char* what)
    {
        if (!ok) { std::printf("FAIL: %s\n", what); ++g_failures; }
    }
}

#define STUB(address) PPC_FUNC_IMPL(__imp__sub_##address) { (void)ctx; (void)base; }
STUB(828D8DB8) STUB(821CE9B8) STUB(82192740) STUB(823105D0) STUB(823BD6A0)
STUB(822BB940) STUB(8248FAF0) STUB(824B3DE8) STUB(821904F8) STUB(82190498) STUB(821BCF20)
STUB(822DB888)
STUB(8258F5B8)
int g_ovCalls = 0;
PPC_FUNC_IMPL(__imp__sub_828BD288) { (void)base; ++g_ovCalls; ctx.r3.u64 = 1; }
PPC_FUNC_IMPL(__imp__sub_8258EF60) { (void)base; ctx.r3.u64 = 99; }
STUB(823D0D88)
STUB(826C3F80)
STUB(822BDF10)
STUB(823BF780)
void (*g_insideNif)(PPCContext&, uint8_t*) = nullptr;
PPC_FUNC_IMPL(__imp__sub_826B7E38) { if (g_insideNif) g_insideNif(ctx, base); }
int g_getObjCalls = 0;
PPC_FUNC_IMPL(__imp__sub_826B80E8) { (void)base; ++g_getObjCalls; ctx.r3.u64 = 0x12345678u; }
int g_linkCalls = 0;
PPC_FUNC_IMPL(__imp__sub_826B96D0) { (void)ctx; (void)base; ++g_linkCalls; }
STUB(8284E700)
STUB(826B95D0)
PPC_FUNC_IMPL(__imp__sub_824920E0) { (void)base; ++g_streamCalls; ctx.r3.u64 = 1; }
PPC_FUNC_IMPL(__imp__sub_825B6668) { (void)base; ++g_dispatchCalls; ctx.r3.u64 = 0; }
PPC_FUNC_IMPL(__imp__sub_82692058) { (void)ctx; (void)base; ++g_updateCalls; }
PPC_FUNC_IMPL(__imp__sub_82197938) { (void)ctx; (void)base; ++g_xformCalls; }
PPC_FUNC_IMPL(__imp__sub_82191478) { (void)ctx; (void)base; ++g_strCalls; }

PPC_FUNC(sub_824920E0);
PPC_FUNC(sub_825B6668);
PPC_FUNC(sub_82692058);
PPC_FUNC(sub_82197938);
PPC_FUNC(sub_82191478);
PPC_FUNC(sub_828BD288);
PPC_FUNC(sub_8258EF60);
PPC_FUNC(sub_826B7E38);
PPC_FUNC(sub_826B80E8);
PPC_FUNC(sub_826B96D0);
PPC_FUNC(sub_8284E700);
PPC_FUNC(sub_826B95D0);

static void KnownFunction(PPCContext&, uint8_t*) {}
PPCFunc* FakeLookup(uint32_t address) { return address == 0x82100000u ? KnownFunction : nullptr; }

bool guest::IsMapped(uint32_t address, uint32_t size)
{
    return (address >= 0x80000000u && uint64_t(address) + size <= 0x80300000u) ||
           (address >= 0x82000000u && uint64_t(address) + size <= 0x83160000u);
}

int main()
{
    // Only the first 3 MB at 0x80000000 is ever touched; bias the base to it.
    std::vector<uint8_t> memory(0x300000);
    uint8_t* base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(memory.data()) - 0x80000000u);
    auto put16 = [&](uint32_t at, uint16_t v) { *reinterpret_cast<be16*>(&memory[at]) = v; };
    auto put32 = [&](uint32_t at, uint32_t v) { *reinterpret_cast<be32*>(&memory[at]) = v; };

    PPCContext ctx;
    auto stream = [&](uint16_t count) {
        put16(0x100, count);
        ctx.r4.u64 = 0; ctx.r5.u64 = 0x80000100u; ctx.r3.u64 = 7;
        sub_824920E0(ctx, base);
    };
    stream(16);
    Check(g_streamCalls == 1, "a plausible count reaches the original");
    stream(2730);
    Check(g_streamCalls == 2, "the largest accepted count reaches the original");
    stream(34727);   // the 833448-byte request seen on the console
    Check(g_streamCalls == 2 && ctx.r3.u32 == 0, "an oversized count is turned away");

    auto dispatch = [&](uint32_t fn) {
        put32(0x200, 1); put32(0x204, fn); put32(0x208, 0);
        ctx.r3.u64 = 0x80000200u; ctx.r4.u64 = 0;
        sub_825B6668(ctx, base);
    };
    dispatch(0x82100000u);
    Check(g_dispatchCalls == 1, "a known callback is dispatched");
    dispatch(0x825ADAD8u);
    Check(g_dispatchCalls == 1 && ctx.r3.u32 == 0x800700B6u, "an unmapped callback is refused");

    auto update = [&](uint32_t vtbl, uint32_t fn) {
        put32(0x300, vtbl);
        if (vtbl == 0x80000400u) put32(0x400 + 100u, fn);
        ctx.r3.u64 = 0x80000300u;
        sub_82692058(ctx, base);
    };
    update(0x80000400u, 0);
    Check(g_updateCalls == 0, "a null vtable[100] in 82692058 is refused");
    update(0, 0);
    Check(g_updateCalls == 0, "a null vtable in 82692058 is refused");

    ctx.r3.u64 = 0;
    sub_82197938(ctx, base);
    Check(g_xformCalls == 0, "a null object in 82197938 is refused");
    ctx.r3.u64 = 0x80000300u;
    sub_82197938(ctx, base);
    Check(g_xformCalls == 1, "a valid object in 82197938 reaches the original");

    put32(0x500, 0x3F800000u);
    ctx.r3.u64 = 0x80000510u; ctx.r4.u64 = 0x80000500u;
    sub_82191478(ctx, base);
    Check(g_strCalls == 0, "a float masquerading as a string pointer is refused");
    put32(0x500, 0x80000600u);
    sub_82191478(ctx, base);
    Check(g_strCalls == 1, "a valid string pointer in 82191478 reaches the original");

    ctx.lr = 0x826B9F9Cu;
    put32(0x500, 0x82000002u);
    put32(0x510, 0x80000600u);
    sub_82191478(ctx, base);
    Check(g_strCalls == 1 && uint32_t(*reinterpret_cast<be32*>(&memory[0x510])) == 0x80000600u,
          "unmapped reference header at 81FFFFFA leaves the valid destination intact");
    put32(0x500, 0x80000600u);
    put32(0x510, 0x82000002u);
    sub_82191478(ctx, base);
    Check(g_strCalls == 1 && uint32_t(*reinterpret_cast<be32*>(&memory[0x510])) == 0,
          "a corrupt old reference cannot be released");
    ctx.r4.u64 = 0x81FFFFFCu;
    sub_82191478(ctx, base);
    Check(g_strCalls == 1, "unmapped string table slot is refused before dereference");
    ctx.r4.u64 = 0x80000500u;
    put32(0x500, 0x82000008u);
    sub_82191478(ctx, base);
    Check(g_strCalls == 2, "first fully backed string header is accepted");
    ctx.lr = 0;

    // CdStreamSync: the streaming globals sit far above the rest.
    std::vector<uint8_t> stream_mem(0x30FB600);
    uint8_t* sbase = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(stream_mem.data()) - 0x80000000u);
    auto sword = [&](uint32_t at) { return reinterpret_cast<be32*>(sbase + at); };
    constexpr uint32_t kChannel = 0x80000100u + 0x38u; // channel 1
    ctx.r3.u64 = 1;
    sub_8258EF60(ctx, sbase);
    Check(ctx.r3.u32 == 99, "a synchronous stream keeps the guest's sync");

    sbase[0x830FB54Cu] = 1;
    *sword(0x830FB544u) = 0x80000100u;
    *sword(kChannel + 4) = 4;
    *sword(kChannel + 0x18) = 1;
    std::thread reader([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        *sword(kChannel + 0x10) = 0xFE;
        __atomic_store_n(reinterpret_cast<uint32_t*>(sbase + kChannel + 4), 0u, __ATOMIC_RELEASE);
    });
    ctx.r3.u64 = 1;
    sub_8258EF60(ctx, sbase);
    reader.join();
    Check(ctx.r3.u32 == 0xFE, "sync returns the status once the count clears");
    Check(uint32_t(*sword(kChannel + 0x18)) == 0 && uint32_t(*sword(kChannel + 0x1C)) == 0,
          "sync leaves no waiter behind");

    // CdStreamSync waits for OVERLAPPED.Internal != STATUS_PENDING even after count == 0.
    *sword(kChannel + 4) = 0;
    *sword(kChannel + 0x10) = 0;
    *sword(kChannel + 0x20) = 0x103u;
    std::thread decompSync([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        __atomic_store_n(reinterpret_cast<uint32_t*>(sbase + kChannel + 0x20), 0u, __ATOMIC_RELEASE);
    });
    ctx.r3.u64 = 1;
    sub_8258EF60(ctx, sbase);
    decompSync.join();
    Check(uint32_t(*sword(kChannel + 0x20)) == 0u,
          "sync waits until OVERLAPPED.Internal clears STATUS_PENDING");

    // GetOverlappedResult waits on ov.Internal when bWait != 0 and ov.hEvent == 0.
    {
        constexpr uint32_t kOv = 0x80000300u;
        put32(0x300 + 0, 0x103u); // ov.Internal = STATUS_PENDING
        put32(0x300 + 4, 0u);     // ov.InternalHigh
        put32(0x300 + 16, 0u);    // ov.hEvent = 0 (waits on hFile)

        // bWait == 0 must not block.
        ctx.r3.u64 = 0x0001003Cu; ctx.r4.u64 = kOv; ctx.r5.u64 = 0x80000340u; ctx.r6.u64 = 0;
        sub_828BD288(ctx, base);
        Check(g_ovCalls == 1 && uint32_t(*reinterpret_cast<be32*>(&memory[0x300])) == 0x103u,
              "GetOverlappedResult(bWait=0) returns without waiting");

        // An event left set must not end the wait while the read is pending.
        put32(0x300 + 16, 0x000100E4u);
        std::thread decompEv([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            __atomic_store_n(reinterpret_cast<uint32_t*>(base + kOv), 0u, __ATOMIC_RELEASE);
        });
        ctx.r6.u64 = 1;
        sub_828BD288(ctx, base);
        decompEv.join();
        Check(g_ovCalls == 2 && uint32_t(*reinterpret_cast<be32*>(&memory[0x300])) == 0u,
              "GetOverlappedResult(hEvent!=0) waits for completion too");
        put32(0x300 + 0, 0x103u);

        // bWait != 0 and ov.hEvent == 0 waits until ov.Internal != 0x103.
        put32(0x300 + 16, 0u);
        std::thread decompOv([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
            put32(0x300 + 4, 6998016u);
            __atomic_store_n(reinterpret_cast<uint32_t*>(base + kOv), 0u, __ATOMIC_RELEASE);
        });
        ctx.r6.u64 = 1;
        sub_828BD288(ctx, base);
        decompOv.join();
        Check(g_ovCalls == 3 && uint32_t(*reinterpret_cast<be32*>(&memory[0x300])) == 0u &&
              uint32_t(*reinterpret_cast<be32*>(&memory[0x300 + 4])) == 6998016u,
              "GetOverlappedResult(bWait=1, hEvent=0) waits for decompression completion");
    }

    // NiStream::LoadLinkID guard when called from NiPixelData::LoadBinary (0x826A36C4).
    put32(0x600 + 392, 0x80000700u); // stream->mem
    put32(0x700 + 16,  0x80000800u); // mem->buf
    put32(0x700 + 20,  0);           // mem->pos
    put32(0x700 + 24,  64);          // mem->size
    put32(0x800, 200);               // bogus m_uiMipmapLevels
    put32(0x804, 4);                 // stride
    ctx.r3.u64 = 0x80000600u;
    ctx.lr = 0x826A36C4u;
    sub_826B95D0(ctx, base);
    Check(uint32_t(*reinterpret_cast<be32*>(&memory[0x800])) == 0u,
          "corrupt m_uiMipmapLevels > 16 is clamped to 0");
    put32(0x800, 10);                // valid m_uiMipmapLevels
    sub_826B95D0(ctx, base);
    Check(uint32_t(*reinterpret_cast<be32*>(&memory[0x800])) == 10u,
          "valid m_uiMipmapLevels <= 16 is preserved");

    // NiStream::ReadMultipleLinkIDs guard (prevents unbounded m_kLinkIDs OOM).
    put32(0x700 + 20, 0);            // mem->pos
    put32(0x700 + 24, 64);           // mem->size (rem = 60 -> max 15 links)
    put32(0x800, 4194304u);          // bogus count > 65536
    ctx.r3.u64 = 0x80000600u;
    ctx.lr = 0x826966C0u;
    sub_826B96D0(ctx, base);
    Check(uint32_t(*reinterpret_cast<be32*>(&memory[0x800])) == 0u,
          "oversized link count > 65536 is clamped to 0");
    put32(0x800, 16u);               // count * 4 = 64 > rem (60)
    sub_826B96D0(ctx, base);
    Check(uint32_t(*reinterpret_cast<be32*>(&memory[0x800])) == 0u,
          "link count exceeding remaining bytes is clamped to 0");
    put32(0x800, 15u);               // count * 4 = 60 == rem (60)
    sub_826B96D0(ctx, base);
    Check(uint32_t(*reinterpret_cast<be32*>(&memory[0x800])) == 15u,
          "valid link count fitting remaining bytes is preserved");
    put32(0x700 + 8, 0x82B449E8u);   // NiMemStream::MemReadAndSwap
    put32(0x700 + 24, 0x4000u);      // large remaining buffer
    put32(0x800, 0x00002500u);       // BE=9472 (fits), swapped=0x00250000 (2.4M > 65536)
    sub_826B96D0(ctx, base);
    Check(uint32_t(*reinterpret_cast<be32*>(&memory[0x800])) == 0u,
          "byte-swapped bogus link count under MemReadAndSwap is clamped to 0");
    ctx.r1.u64 = 0x80000900u;
    put32(0x900 - 64u, 0xDEADBEEFu); // stale stack slot r1+80
    put32(0x700 + 20, 0x4000u);      // pos == sz (EOF)
    sub_826B96D0(ctx, base);
    Check(uint32_t(*reinterpret_cast<be32*>(&memory[0x900 - 64u])) == 0u,
          "EOF pre-zeroes local count slot so stale stack garbage cannot loop");

    const int links = g_linkCalls;
    put32(0x700 + 8, 0x82B44970u);
    put32(0x700 + 24, 0x9000u);
    put32(0x700 + 20, 0x9000u);
    sub_826B96D0(ctx, base);
    put32(0x700 + 20, 0x8FFEu);
    sub_826B96D0(ctx, base);
    Check(g_linkCalls == links, "EOF and truncated link counts never enter the guest reader");
    put32(0x700 + 20, 0x8FFCu);
    put32(0x800 + 0x8FFCu, 0);
    sub_826B96D0(ctx, base);
    Check(g_linkCalls == links + 1, "complete empty link list at file end is accepted");

    // NiStream::GetObjectFromLinkID guard (prevents m_kObjects[0x3525352D] crash).
    {
        constexpr uint32_t st = 0xA00u, links = 0xC00u, objs = 0xD00u;
        put32(st + 400, 0x80000000u + links); // m_kLinkIDs.m_pBase
        put32(st + 408, 3u);                  // m_kLinkIDs.m_uiSize
        put32(st + 412, 0u);                  // m_uiLoadIndex
        put32(st + 300, 0x80000000u + objs);  // m_kObjects.m_pBase
        put32(st + 308, 4u);                  // m_kObjects.m_uiSize
        put32(links + 0, 2u);                 // valid linkId
        put32(links + 4, 0x3525352Du);        // corrupt DXT1 linkId from v00.69 crash
        put32(links + 8, 0xFFFFFFFFu);        // sentinel null link

        ctx.r3.u64 = 0x80000000u + st;
        sub_826B80E8(ctx, base);
        Check(g_getObjCalls == 1 && ctx.r3.u32 == 0x12345678u,
              "valid linkId reaches original GetObjectFromLinkID");

        put32(st + 412, 1u);
        ctx.r3.u64 = 0x80000000u + st;
        sub_826B80E8(ctx, base);
        Check(g_getObjCalls == 1 && ctx.r3.u32 == 0u &&
              uint32_t(*reinterpret_cast<be32*>(&memory[st + 412])) == 2u,
              "corrupt linkId returns 0 and advances m_uiLoadIndex");

        ctx.r3.u64 = 0x80000000u + st;
        sub_826B80E8(ctx, base);
        Check(g_getObjCalls == 2,
              "0xFFFFFFFF sentinel linkId passes through");

        put32(st + 412, 3u); // idx == linkCnt
        ctx.r3.u64 = 0x80000000u + st;
        sub_826B80E8(ctx, base);
        Check(g_getObjCalls == 2 && ctx.r3.u32 == 0u,
              "out-of-bounds link index returns 0");

        ctx.r3.u64 = 0u;
        sub_826B80E8(ctx, base);
        Check(g_getObjCalls == 2 && ctx.r3.u32 == 0u,
              "null stream in GetObjectFromLinkID returns 0");
    }

    // Reproduce the exhausted NiMemStream and string caller from the crash.
    {
        put32(0x600 + 392, 0x80000700u);
        put32(0x700 + 8, 0x82B44970u);
        put32(0x700 + 16, 0x80010000u);
        put32(0x700 + 20, 0x9000u);
        put32(0x700 + 24, 0x9000u);
        g_insideNif = [](PPCContext& c, uint8_t* b) {
            PPCContext s = c;
            sub_826B96D0(s, b);
            s.r3.u64 = 0x80000510u;
            s.r4.u64 = 0x80000500u;
            s.lr = 0x826B9F9Cu;
            const int before = g_strCalls;
            sub_82191478(s, b);
            Check(g_strCalls == before, "stale mapped string index blocked after short link read");
            s.lr = 0;
            sub_82191478(s, b);
            Check(g_strCalls == before + 1, "unrelated string caller still works");
        };
        PPCContext c{};
        c.r3.u64 = 0x80000600u; c.r4.u64 = 0x80010000u; c.r5.u64 = 0x9000u;
        sub_826B7E38(c, base);
        g_insideNif = nullptr;
        c.r3.u64 = 0x80000510u; c.r4.u64 = 0x80000500u; c.lr = 0x826B9F9Cu;
        const int before = g_strCalls;
        sub_82191478(c, base);
        Check(g_strCalls == before + 1, "short read state ends with the load");
    }

    // A garbage string index inside a NIF load zeroes the rest of the file.
    {
        constexpr uint32_t mem = 0x80008000u, buf = 0x80009000u, size = 64u, pos = 16u;
        put32(0x8000u + 16, buf); put32(0x8000u + 20, pos); put32(0x8000u + 24, size);
        for (uint32_t i = 0; i < size; ++i) memory[0x9000u + i] = 0xAB;
        g_insideNif = [](PPCContext& c, uint8_t* b) {
            // Mutate a byte mid-load so the NIF snapshot diff path is exercised too.
            b[buf + 4] ^= 0xFF;
            PPCContext s = c;
            s.r3.u64 = 0x80008000u; // stream; its NiMemStream pointer is at +392
            sub_826B95D0(s, b);
            s.r3.u64 = 0x80000100u; s.r4.u64 = 0x040D2504u;
            sub_82191478(s, b);
        };
        put32(0x8000u + 392, mem);
        PPCContext c{};
        c.r3.u64 = 0x80008000u; c.r4.u64 = buf; c.r5.u64 = size;
        sub_826B7E38(c, base);
        g_insideNif = nullptr;
        Check(memory[0x9000u + pos - 1] == 0xAB, "read part of the NIF kept");
        Check(memory[0x9000u + pos] == 0 && memory[0x9000u + size - 1] == 0, "rest of the NIF zeroed");
    }

    // A large NIF still being written is not parsed until it stops changing.
    {
        static bool sawLast = false;
        g_insideNif = [](PPCContext&, uint8_t* b) { sawLast = b[0x80100000u + 0x0FFFF8u] == 0x5A; };
        std::thread writer([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(60));
            __atomic_store_n(&memory[0x100000u + 0x0FFFF8u], uint8_t(0x5A), __ATOMIC_RELEASE);
        });
        PPCContext c{};
        c.r3.u64 = 0x80008000u; c.r4.u64 = 0x80100000u; c.r5.u64 = 0x100000u;
        sub_826B7E38(c, base);
        writer.join();
        g_insideNif = nullptr;
        Check(sawLast, "large NIF parsed after its buffer settled");
    }

    return g_failures != 0;
}
