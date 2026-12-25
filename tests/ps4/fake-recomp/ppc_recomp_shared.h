// Stand-in for XenonRecomp's generated header, so that the guest hooks can be
// compiled and run with no game files. Only what bully_hooks.cpp and kernel/files.cpp use.
#pragma once
#include <cstdint>

union PPCRegister { uint32_t u32; uint64_t u64; };
struct PPCContext { PPCRegister r1{}, r2{}, r3{}, r4{}, r5{}, r6{}, r7{}, r8{}, r9{}, r10{}, r13{}; uint64_t lr = 0; };
using PPCFunc = void(PPCContext&, uint8_t*);

// The test says which guest addresses have recompiled code behind them.
PPCFunc* FakeLookup(uint32_t address);

#define PPC_LOOKUP_FUNC(base, address) FakeLookup(address)
#define PPC_FUNC(name) extern "C" void name(PPCContext& ctx, uint8_t* base)
#define PPC_FUNC_IMPL(name) extern "C" void name(PPCContext& ctx, uint8_t* base)
