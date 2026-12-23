#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// Orbis/FreeBSD ABI, as used by the pinned ps4-kit's crash diagnostics.
// Do not use Linux musl's ucontext_t/siginfo_t layouts from OpenOrbis headers.
namespace ps4signal
{
    struct Action
    {
        void (*handler)(int, void*, void*);
        int flags;
        uint32_t mask[4];
    };
    static_assert(offsetof(Action, flags) == 8 && offsetof(Action, mask) == 12);
    constexpr int kSegv = 11, kBus = 10;
    constexpr int kSiginfo = 0x40, kOnStack = 1;
    inline uint64_t Read(const void* data, size_t offset)
    {
        uint64_t value;
        std::memcpy(&value, static_cast<const uint8_t*>(data) + offset, sizeof value);
        return value;
    }
    inline uint64_t Address(const void* info) { return Read(info, 24); }
    inline uint64_t Pc(const void* context) { return Read(context, 0x40 + 20 * 8); }
    inline uint64_t Sp(const void* context) { return Read(context, 0x40 + 23 * 8); }
}
extern "C" int mw3_ps4_sigaction(int, const ps4signal::Action*, ps4signal::Action*) __asm__("sigaction");
