// Synthetic ABI buffers only; actual kernel delivery needs runtime-test on PS4.
#include "ps4/signal_context.h"
#include <cstdio>
#include <cstring>

int main()
{
    alignas(8) uint8_t context[512]{};
    alignas(8) uint8_t info[128]{};
    const uint64_t pc = 0x123456789ABCull, sp = 0xABCDEF001234ull, address = 0x1012340000ull;
    std::memcpy(context + 0x40 + 20 * 8, &pc, 8);
    std::memcpy(context + 0x40 + 23 * 8, &sp, 8);
    std::memcpy(info + 24, &address, 8);
    if (ps4signal::Pc(context) != pc || ps4signal::Sp(context) != sp || ps4signal::Address(info) != address)
        return 1;
    std::puts("ok: synthetic Orbis signal context");
}
