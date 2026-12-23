# Third-Party Notices

This repository contains **no copyrighted game code or assets**. It builds on the following open-source projects:

- **[the-drk/mw3-recomp](https://github.com/the-drk/mw3-recomp)** and **[the-drk/waw-ps4](https://github.com/the-drk/waw-ps4)** (derived from `yassinsolim/mw3-recomp` / `PaulCombal/mw2-recompiled`): shared Xbox 360 kernel/XAM/APU/Xenos-Vulkan runtime, `runtime/ps4/` Orbis backend, `patches/xenonrecomp-mw2.patch`, and host XEX/ISO tools.
- **[the-drk/ps4-kit](https://github.com/the-drk/ps4-kit)** (upstream **[iHaiDeeZ/ps4-kit](https://github.com/iHaiDeeZ/ps4-kit)**): OpenOrbis toolchain (clang 21 + libc++ 21), runtime (dlmalloc, file layer, crash log, profiler), Mesa 26.0.8 RADV on GNM, VideoOut WSI, and PKG scripts (MIT).
- **[coole42-pixel/BullyRecomp](https://github.com/coole42-pixel/BullyRecomp)**: *Bully: Scholarship Edition* (Xbox 360, NTSC-U, `5454081A`) function boundary overrides (`config/bully-*.toml`), switch-table register fixes, Gamebryo engine observations, XAudio/heap-lock/`db16cyc`/motion-blur findings.
- **[hedge-dev/XenonRecomp](https://github.com/hedge-dev/XenonRecomp)**: Xbox 360 PowerPC static recompiler (cloned at commit `ddd128bcca99fe8bfbb99bea583c972351fa6ace`, not vendored).
- **FFmpeg (`has207/FFmpeg` `xmaframes`)**: fetched at build time via `third_party/ffmpeg-xenia/CMakeLists.txt` for XMA2 audio decoding.
