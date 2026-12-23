#pragma once
// Fake XenonRecomp ppc_config.h matching Bully SE NTSC-U (5454081A) image bounds
// (0x82000000..0x83160000 per BullyRecomp inspect-xex) for asset-free tests.
#define PPC_IMAGE_BASE 0x82000000u
#define PPC_IMAGE_SIZE 0x01160000u
#define PPC_CODE_BASE  0x82090000u
#define PPC_CODE_SIZE  0x00B80000u
