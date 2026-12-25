#pragma once
// Guest addresses and title metadata for Bully: Scholarship Edition (Xbox 360).
//
// Retail NTSC-U release:
//   Title ID: 0x5454081A (5454081A)
//   Media ID: 0x0867AD86 (0867AD86)
//   Image:    0x82000000 .. 0x83160000 (verified via BullyRecomp inspect-xex)
//
// All Call of Duty / IW engine hook macros (T_D3D_*, T_Memcard_*, etc.) are
// intentionally left undefined so IW-specific hooks compile out cleanly.
// Bully-specific addresses documented from BullyRecomp are listed below as
// reference constants and gated by BULLY_USE_GUEST_HOOKS until verified on the
// recompiled XenonRecomp output.

#if !defined(BULLY_TITLE)
#define BULLY_TITLE 1
#endif

#define T_TITLE_ID                  0x5454081Au
#define MW2_TITLE_NAME              "Bully SE"
#define T_ENTRY_POINT               0x828BE1A0u
#define T_NET_TAG                   "BLY"
#define T_NET_NAME                  "Bully SE"
#define T_PROTOCOL_LOW              0u

// Per-XEX XboxKrnl data import record pointers (verified in Default.xex .rdata):
//   0x82000694: 00010156 -> XboxHardwareInfo
//   0x82000754: 00010059 -> KeDebugMonitorData
//   0x82000788: 00010193 -> XexExecutableModuleHandle
//   0x820007A8: 000100AD -> KeTimeStampBundle (verified via sub_828BCDD8)
//   0x820007AC: 00010158 -> XboxKrnlVersion
//   0x8200087C: 000101BE -> VdGlobalDevice
//   0x82000890: 00010266 -> KeCertMonitorData
//   0x820008D8: 000101C0 -> VdGpuClockInMHz
//   0x820008E8: 000101C1 -> VdHSIOCalibrationLock
#define T_DATA_ModuleHandlePtr      0x82000788u
#define T_DATA_TimeStampBundlePtr   0x820007A8u  // ord 0x0AD in XDK 6534
#define T_DATA_DebugMonitorPtr      0x82000754u
#define T_DATA_DeviceTable          0x00000000u
#define T_DATA_Processor1Free       0x00000000u

// Reference Bully SE NTSC-U guest addresses (from coole42-pixel/BullyRecomp).
// Used by runtime/bully_hooks.cpp when BULLY_USE_GUEST_HOOKS is enabled.
#define BULLY_ADDR_VDSWAP_CALLSITE  0x828E6D84u
#define BULLY_ADDR_MOTION_BLUR_HOOK 0x82310DE8u
#define BULLY_ADDR_MOTION_BLUR_DIAG 0x8230F1F0u
#define BULLY_ADDR_HEAP_MALLOC      0x823BED50u
#define BULLY_ADDR_HEAP_FREE        0x823BF300u
#define BULLY_ADDR_GPU_FENCE_WAIT_1 0x828D3C90u
#define BULLY_ADDR_GPU_FENCE_WAIT_2 0x828D8DB8u
#define BULLY_ADDR_INIT_TABLE_BEGIN 0x82BF0014u
#define BULLY_ADDR_INIT_TABLE_END   0x82BF2B30u

// Default guest scheduler parameters.
#define T_FRAME_PROCESSORS          0b111111u
#define T_POLL_YIELD                0
#define T_YIELD_SLEEP_US            0
#define T_JOB_IDLE_WAIT_US          0

// Helper macros compatible with the shared Xbox 360 runtime.
#define MW2_CAT_(a, b) a##b
#define MW2_CAT(a, b) MW2_CAT_(a, b)
#define MW2_STR_(x) #x
#define MW2_STR(x) MW2_STR_(x)
#define GUEST_ADDR(name) MW2_CAT(0x, name)
#define GUEST_NAME(name) "sub_" MW2_STR(name)
#define GUEST_FUNC(name) MW2_CAT(sub_, name)
#define GUEST_ORIG(name) MW2_CAT(__imp__sub_, name)
#define GUEST_ORIGINAL(name) PPC_FUNC_IMPL(GUEST_ORIG(name))
#define GUEST_HOOK(name) GUEST_ORIGINAL(name); PPC_FUNC(GUEST_FUNC(name))
