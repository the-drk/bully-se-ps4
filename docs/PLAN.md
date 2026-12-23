# Bully: Scholarship Edition (Xbox 360 → PS4) — Detailed Plan of Work

> **Goal:** Build a native, playable PlayStation 4 port of *Bully: Scholarship Edition* (Xbox 360, NTSC-U, Title ID `5454081A`, Media ID `0867AD86`) using the proven **XenonRecomp + C++20 Xbox 360 runtime + `ps4-kit` + Mesa 26.0.8 RADV** pipeline from `the-drk/mw3-recomp` and `the-drk/waw-ps4`, combined with the reverse-engineered *Bully* binary knowledge from `coole42-pixel/BullyRecomp`.
>
> **Data hygiene:** No copyrighted game executables, assets, ISOs, or generated recompilation C++ files are ever committed to this repository. Users supply their own legally dumped Xbox 360 disc (`default.xex` or `.iso`).

---

## Architecture Decision

| Component | Choice | Rationale |
|---|---|---|
| Static recompiler | `XenonRecomp` (`ddd128bc`) + `patches/xenonrecomp-mw2.patch` + `db16cyc` → `_mm_pause()` | Already proven on PS4 hardware (`mw3-recomp` v00.37) and cross-built for `waw-ps4` (`WAWT00001`). Avoids porting ReXGlue SDK `0.10.0` (Windows/D3D12/SDL3) to OpenOrbis. |
| GPU stack | Guest static D3D9 → PM4 ring → `runtime/gpu/` CP → Xenos-to-SPIR-V Vulkan → `ps4-kit` Mesa 26.0.8 RADV → `VK_EXT_headless_surface` VideoOut | Avoids `BullyRecomp`'s unresolved D3D12 RTV black-world bug and reuses `ps4-kit` patches 0027 (BE index swap), 0030–0031 (`VK_EXT_map_memory_placed` + `sceKernelEnableDmemAliasing`), and 0032 (stage-only pipeline switch). |
| Audio stack | Guest XAudio2 mixer → `runtime/apu/` + `third_party/ffmpeg-xenia` (XMA) → `ps4audio` 5.1 BE float → stereo `sceAudioOutOutput` | Already tested on PS4 hardware; includes late-callback safety guard and configurable `KPCR.CurrentProcessorNumber = 4` toggle for 2008-era XDK XAudio. |
| Input | `scePadReadState` → XInput (`runtime/ps4/input_ps4.cpp`), DS4 rumble | Reconnect-safe, zero-drift mapping. |
| Engine facts | Gamebryo (`NiStandardMaterial`, `NiShadowManager`), **not** RenderWare | Confirmed by `BullyRecomp` logs and vtable/shader probes. |
| On-console data | `/data/bully-se-ps4/` (auto-extracts retail `.iso` or reads `/data/bully-se-ps4/game/`) | Side-by-side install with MW3/WaW; package Title ID `BLYT00001`. |

---

## Target Milestones (Definition of "Working Playable Game Build")

| Phase | Milestone | Exit Criteria |
|---|---|---|
| **0** | Asset-free foundation & CI *(complete in initial push)* | Repo compiles host ASan/UBSan tests, Python config/XEX tests, and GitHub Actions PS4 cross-compile (`kit-test`, `vulkan-test` with zero IFUNC, `boot-compile`). |
| **1** | Host XEX inspection & clean XenonRecomp output | `default.xex` verified (`5454081A` / `0867AD86`); CRT helper addresses & import ordinals extracted; `XenonRecomp` outputs `ppc_bully/` with **0** switch-table jump errors, **0** missing initializers (2,748/2,748 present), and **0** unrecognized instructions. |
| **2** | Headless PS4 boot (`BULLY_PS4_RENDER=OFF`) | `bully_ps4_boot` links cleanly (`check-oelf`: 1 RW `PT_LOAD`, no IFUNCs), installs as `BLYT00001`, extracts `.iso` (if supplied), completes static initializers, spawns guest threads, opens game files, hits `VdSwap` at `0x828E6D84` with zero unresolved critical imports. |
| **3** | First frames & title menu (`BULLY_PS4_RENDER=ON`) | Rockstar logos, intro, and title menu render via Mesa RADV / VideoOut with no device loss, no black 3D world, and clean `boot-trace.log` memory numbers. |
| **4** | Audio, input, saves & timing parity | XAudio2/XMA dialogue, music, and SFX play cleanly (no garbled frames or post-unregister crashes); DS4 controls + sprint + camera + rumble work; save/load persists under `/data/bully-se-ps4/saves/`; 30 fps vs 60 fps physics/cutscene behavior validated. |
| **5** | Playable tutorial & Bullworth Academy yard | "Welcome to Bullworth" intro, dorm, yard wandering, fighting, classes, and bike riding all playable without crashes, missing textures, corrupted shadows, or hangs (10+ min soak). |
| **6** | Full campus, interiors, missions & saves | Town, interiors, Chapter 1+ missions, day/night transitions, cutscenes, and save reload verified; heap stays flat (no unbounded overflow-heap growth over 30+ min). |
| **7** | Jaguar performance & final playable PKG | Frame pacing steady (target locked 30 fps original parity or smooth 60 fps if physics verified safe), pipeline/shader caches warm cleanly, cold-scene hitching eliminated, final `BLYT00001` FPKG & release docs complete. |

---

## Detailed Work Breakdown

### Phase 0 — Asset-Free Foundation & CI *(This commit)*
- Extract clean generic Xbox 360 → PS4 runtime from `the-drk/waw-ps4` (`runtime/kernel/`, `runtime/gpu/`, `runtime/apu/`, `runtime/install/`, `runtime/online/`, `runtime/ps4/`, `third_party/ffmpeg-xenia/`, `launcher/disc.cpp`).
- Strip all CoD/IW-specific gameplay patches (`mw3_*`, `waw_*`, `bo1_*`, `bo3_*`, `aw_*`, `iw3_*`, `ps4_health_light`, `ps4_radio_voices`, DS4 reload speaker).
- Add `BULLY_TITLE` / `PS4_GAME=bully` isolation across `title.h`, `guest_memory.h`, `runtime/ps4/title_gate.h`, `runtime/install/install.cpp`, `runtime/kernel/`, `runtime/gpu/`, and `runtime/apu/`.
- Carry over all `BullyRecomp` binary knowledge into `config/bully-*.toml`:
  - 10 function boundaries (`bully-function-boundaries.toml`)
  - 22 missed static initializers (`bully-static-initializers.toml`, table `0x82BF0014..0x82BF2B30`, 2,748 entries)
  - 14 missed audio vtables (`bully-audio-vtables.toml`, `0x820FC000..0x820FE000`)
  - 7 missed interface vtables (`bully-interface-vtables.toml`, `0x820314CC..0x82034610`)
  - 2 switch-table register overrides (`bully-switch-tables.toml`: `0x8235E4A0` and `0x8234C9B8`, index `r11`)
  - Reference hook addresses (`bully-hooks.toml`: `VdSwap` `0x828E6D84`, motion blur `0x82310DE8`, heap locks `sub_823BED50`/`sub_823BF300`, GPU fence loops `sub_828D3C90`/`sub_828D8DB8`)
- Pre-apply address-independent Bully runtime fixes:
  - `runtime/apu/audio.cpp`: guard `SubmitFrame` against inactive/unregistered client slots (`!c.inUse`) + optional `BULLY_XAUDIO_CORE4` (default controllable via env var `BULLY_AUDIO_CORE`, default `4` on XDK XAudio titles to prevent `KPCR+268` null frame bug observed in WaW).
  - `runtime/kernel/sync.cpp`: configurable spin-before-sleep in `RtlEnterCriticalSection` (`BULLY_CS_SPIN_US`, default `20` µs using `_mm_pause()` on x86_64) for Bully's zero-spin `malloc`/`free` heap lock.
  - `runtime/kernel/files.cpp`: log unknown `NtQueryInformationFile` info classes once per class and support returning `X_STATUS_INVALID_PARAMETER` via `BULLY_REJECT_FILE_INFO_CLASS` / once verified `XFileXctdCompressionInformation` enum ID is recorded.
  - `runtime/bully_hooks.cpp`: opt-in hooks gated on `BULLY_TITLE` (`VdSwap` frame telemetry, motion-blur disable hook at `0x82310DE8`).
- Add host tooling (`tools/check_bully_xex.py`, `tools/gen_bully_toml.py`, `tools/recomp_bully.sh`, `tools/build_ps4_boot.sh`, `tools/ps4/package-bully.sh`) and GitHub Actions workflow `.github/workflows/ps4-build.yml`.

### Phase 1 — XEX Inspection & Clean Recompilation *(Requires user's own `default.xex`)*
1. Unpack legal NTSC-U ISO (`xdvdfs.py` or `xdvdfs unpack`) outside git:
   - Expected ~718 loose files, ~3.1 GB.
   - Verify `default.xex` with `python3 tools/check_bully_xex.py /path/to/bully/default.xex`.
   - Record its exact SHA-256 locally in `tools/check_bully_xex.py` (or pass `--expected-sha256`), XDK version, entry point, `PPC_IMAGE_BASE`, `PPC_IMAGE_SIZE`, `PPC_CODE_BASE`, `PPC_CODE_SIZE`.
2. Verify `guest::kHeapBase`:
   - `BullyRecomp` reports image end at `0x83160000` (`0x82000000..0x83160000`).
   - Confirm `PPC_IMAGE_BASE + PPC_IMAGE_SIZE + PPC_CODE_SIZE * 2 <= 0x85000000` (if larger, raise `guest::kHeapBase` in `runtime/guest_memory.h`).
3. Locate the XenonRecomp-required CRT/EH helper addresses in `default.pe` (not needed by ReXGlue, so absent from `BullyRecomp`):
   - `restgprlr_14_address`, `savegprlr_14_address`, `restfpr_14_address`, `savefpr_14_address`, `restvmx_14_address`, `savevmx_14_address`, `restvmx_64_address`, `savevmx_64_address`, `longjmp_address`, `setjmp_address`, and any `invalid_instructions` SEH data prefixes.
   - Use `tools/xexinfo.py` + capstone/objdump pattern matching (same method as `waw-ps4/docs/WAW-BRINGUP.md`).
4. Run `tools/recomp_bully.sh /path/to/bully/default.xex`:
   - Runs `xexdump.py` → `XenonAnalyse` → `tools/gen_bully_toml.py` (merges all 53 boundary/vtable/initializer entries + 2 switch-table overrides) → `XenonRecomp` (with `db16cyc` → `_mm_pause()` patched automatically by `tools/patch_xenonrecomp_db16cyc.py`).
5. Validate generated output:
   - Check `/tmp/ppc_bully_recomp.log` for `trying to jump outside function` (target **0**) and `Unrecognized instruction` (target **0**).
   - Run static-initializer coverage check confirming all **2,748** non-null entries in `0x82BF0014..0x82BF2B30` appear in `ppc_func_mapping.cpp`.
   - Record `kernel_imports.txt` diff against `runtime/kernel/*.cpp` via `tools/gen_kernel_stubs.py`; implement any Bully-only missing XboxKrnl/XAM imports.

### Phase 2 — Headless PS4 Boot (`BULLY_PS4_RENDER=OFF`)
1. Build `bully_ps4_boot` with `tools/build_ps4_boot.sh` (`ps4-kit` + clang-21 + libc++ 21 + OpenOrbis).
   - Verify `check-oelf.cmake` reports **1** RW `PT_LOAD` segment.
   - Verify `llvm-readelf-21 --symbols` reports **0** `IFUNC`/`GNU_IFUNC` symbols.
2. Package `BLYT00001` via `tools/ps4/package-bully.sh` (`NO_RIGHT_SPRX=1` or with OpenOrbis `right.sprx` as needed) and install on PS4 (GoldHEN).
3. Supply either `/data/bully-se-ps4/game/` (~3.1 GB extracted) or drop the NTSC-U `.iso` into `/data/bully-se-ps4/` (note: verify `runtime/install/install.cpp`'s `InstallFrom()` PS4 guard — inherited from `waw-ps4`, parts of `install.cpp` are still gated by `MW2_ANDROID` and must be enabled for on-console `.iso` extraction!).
4. Inspect `/data/bully-se-ps4/boot-trace.log` and `/data/bully-se-ps4/bully-boot.log`:
   - Confirm `sceKernelEnableDmemAliasing()` succeeds and both `0xA0000000` and `0xC0000000` map cleanly.
   - Confirm all 2,748 static initializers finish without `MW2ReportBadIndirectCall` or `crash.log`.
   - Capture the exact `infoClass` value of `XFileXctdCompressionInformation` from logs and add explicit `X_STATUS_INVALID_PARAMETER` handling in `runtime/kernel/files.cpp`.
   - Verify whether `VdHSIOCalibrationLock`, `KeTimeStampBundle`, `KeDebugMonitorData`, and `XexExecutableModuleHandle` ordinals resolve cleanly.
   - Confirm harmless Gamebryo probes (`D:\Shaders\Generated\Ni*.cache`, `SURFTEST.sea`, `\Device\Image`) fail gracefully with file-not-found (`0xC000000F`).
   - Confirm guest reaches `VdSwap` (`0x828E6D84`) and ring buffer starts executing.

### Phase 3 — Rendering Bring-Up (`BULLY_PS4_RENDER=ON`)
1. Rebuild with `BULLY_PS4_RENDER=ON` linking Mesa 26.0.8 RADV static libs (`ps4_kit_link_mesa`).
   - Set `MESA_SHADER_CACHE_DIR=/data/bully-se-ps4/cache/mesa` before Vulkan device creation (per `ps4-kit/docs/rexglue-ports.md`).
   - Call `ps4kit::set_force_vsync(true)` to prevent immediate-mode scanline tearing on VideoOut.
   - Note: `runtime/gpu/vulkan/bindings.h` sets `kPiecewiseReadBack = false` initially for `BULLY_TITLE`; verify Bully's glow/bloom resolve passes and toggle if gamma looks crushed or washed out.
2. Validate 2D → 3D Gamebryo rendering progression:
   - Rockstar / Mad Doc intro screens & FMV (Bink runs as recompiled guest PPC + D3D9).
   - Title menu UI & fonts.
   - First 3D scene ("Welcome to Bullworth" / tutorial yard).
3. Specific Gamebryo / Xenos checks (from `BullyRecomp` findings):
   - **Depth / reverse-Z / ROV check:** `BullyRecomp` hit a black 3D world on D3D12 RTV when depth/stencil ran (working under ROV). Since our Vulkan backend uses Xenos-to-SPIR-V directly on RADV, test early whether Bully's 0..0.5 viewport depth remap + reverse-Z draws render properly with `D24S8`→`D32S8` fallback.
   - **1024×1024 shadow map:** Keep native 1× (1280×720) default first (`MW2_ANISOTROPY=4` or `8`). If resolution scaling (>1×) is enabled later, port `BullyRecomp`'s two GPU fixes:
     1. Skip scaled-resolve lookups for compressed DXT textures (fixes speckled NPC clothing).
     2. Scale pixel-shader float constants matching `TexSizeShadow` (`w`, `h`, `1/w`, `1/h`) for PCF shadow filtering (fixes checkered shadows).
   - **Motion blur:** Test default on; verify `0x82310DE8` hook (`BULLY_MOTION_BLUR=0`) cleanly zeros `r3` without breaking history buffers.
   - **Occlusion queries:** Check `[cp2]` / query counters; `BullyRecomp` saw 0 occlusion queries in the yard, so no blocking query stall expected there (re-check town & interiors).
   - **Pipeline & shader caches:** Ensure `/data/bully-se-ps4/cache/pipeline.vkcache` and `shaders.bin` persist across launches and `SaveCache()` stays off the hot draw lock.

### Phase 4 — Audio, Input, Saves & Frame Timing
1. **Audio (`XAudio2` + `XMA` + `ps4audio`):**
   - Test both `KPCR.CurrentProcessorNumber = 4` (XDK XAudio default, matching `waw-ps4` findings) and `0` if audio glitches or fails to init.
   - Confirm late `XAudioSubmitRenderDriverFrame` callbacks after `UnregisterClient` are silently ignored without crashes or corrupt buffers.
   - Verify dialogue, campus music, ambient audio, and Bink FMV audio stay in sync without underruns on the 24-block AudioOut ring.
2. **Input (`scePadReadState` → XInput):**
   - Verify menus, movement sticks (no sticky directions on rapid reversals while holding Cross/A to sprint — `BullyRecomp` hit this bug on SDL), camera, lock-on, fighting buttons, L2/R2 triggers, and DS4 rumble.
3. **Saves & profile:**
   - Test offline signed-in profile creation, manual save at dorm book, autosave, reload after cold restart (`/data/bully-se-ps4/saves/`).
   - Note: Bully writes relative paths only if `--allow_game_relative_writes` is needed — verify from `bully-boot.log` whether any game-root write fails and route writable scratch files to `/data/bully-se-ps4/saves/` or a writable overlay directory.
4. **Frame timing (30 fps vs 60 fps):**
   - Original Xbox 360 *Bully SE* targets **30 fps** (`mftb` clock, no vblank callback registered).
   - First lock cleanly to **30 fps** (interval 2 on 60 Hz display, or `ps4kit::wait_vblank()` display-synced cadence) so cutscene lip-sync, mini-games (classes, arcade), and physics are 100% verified.
   - Then test **60 fps** mode (`BULLY_FPS_LIMIT=60`) across tutorials, classes, fighting, and bikes; gate 60 fps as opt-in until verified bug-free across missions.

### Phase 5 — Playable Tutorial & Bullworth Academy Yard Soak
- Complete the opening sequence through the dormitory and Bullworth Academy yard.
- Asset-free log gate: run `python3 tools/check_bully_soak.py /path/to/boot-trace.log` after the console session. It requires paired progress-heartbeat, memory, and descriptor snapshots spanning at least 600 seconds; enforces peak `heap_live` (4608 MiB), `overflow_heaps` (64), `open_fds` (220), at least 16 free descriptors, a stable descriptor soft limit, complete descriptor scans, and no telemetry gap above 15 seconds (expected monitor cadence is 5 seconds). Override with `--minimum-seconds`, `--max-heap-mib`, `--max-overflow-heaps`, `--max-open-fds`, and `--max-sample-gap`. This is a telemetry gate, not a substitute for visual/audio/gameplay QA.
- Run a 10+ minute unattended/manual soak monitoring `bully progress`, `bully memory`, and `bully descriptors` in `boot-trace.log`:
  - `heap_live` and `overflow_heaps` remain bounded (tune `ps4memory::kTextureBudgetMiB=384`, `kArenaMiB=256`, `kScratchBytes=4 MiB` if needed).
  - Check open-file count stays below the validator's default 220-fd safety ceiling (with the process soft limit recorded alongside it).
  - Check for missing textures, inverted faces, depth fighting, audio dropouts, or thread starvation (enable `ps4_kit_start_starvation_guard()` if strict Orbis priority starves a streaming thread).

### Phase 6 — Full Campus, Interiors, Missions & Regression Suite
- Test key gameplay subsystems:
  - Bullworth Town & New Coventry streaming transitions (worst-case RAM + texture eviction + I/O stalls).
  - Interiors (dorm, main school building, shops, gym).
  - Classes (Chemistry, English, Art, Shop, Gym, Geography — sensitive to input latency and frame rate).
  - Day/night cycle & dynamic shadows.
  - Bike/skateboard/go-kart physics & NPC crowd combat.
  - Multiple save/load cycles and quitting/restarting cleanly via `ps4_kit_exit`.

### Phase 7 — AMD Jaguar Performance Tuning & Release PKG
1. Profile on real PS4 hardware with `ps4-kit`'s sampler (`ps4_sampler_set_enabled`, `scripts/profile.sh`, `scripts/self-time.py`) and 100 ms stage sampler in `boot_main.cpp`.
2. Attack verified bottlenecks in order:
   - GPU-fence spin loops (`sub_828D3C90`, `sub_828D8DB8`): confirm `_mm_pause()` is emitted by `XenonRecomp` and verify CPU share drops drastically.
   - Heap lock (`sub_823BED50`, `sub_823BF300`): tune `BULLY_CS_SPIN_US` (compare `0`, `10`, `20`, `50` µs).
   - Hot PPC library routines (compare with `BullyRecomp`: `sub_8289E0B0` copy routine, `sub_82722348` scalar math): add native fast-paths if >2% of Jaguar main thread.
   - Code layout: generate `--symbol-ordering-file` with `ps4-kit/scripts/make-order.py` from burst profiles.
   - Synchronous file reads on main thread: add small read-ahead cache if streaming hitches exceed 16 ms.
   - Check `ps4-kit` `gpu-thread-performance.md` findings (avoid `ATTR_MS_ABI` overhead; ensure Mesa patch 0032 stage-only pipeline binds are active).
   - Keep `ps4_heap_trim()` cadence tuned so overflow heaps reclaim cleanly without stalling gameplay.
3. Optional polish:
   - Native PS4 PKG icon (`icon0.png` 512×512) & background (`pic1.png` 1920×1080).
   - Config toggles in `/data/bully-se-ps4/` (e.g. `30fps` / `60fps`, `disable-motion-blur`, `xaudio-core0`).
   - Document verified SHA-256, PS4 model (Fat/Slim/Pro), firmware, frame times, and known issues in `README.md`.

---

## Key Risks & Mitigations

| Risk | Likelihood | Mitigation |
|---|---|---|
| Missing CRT/EH helper addresses in `BULLY.toml` during Phase 1 | Certain (must be extracted once from `default.xex`) | `tools/recomp_bully.sh` + `tools/xexinfo.py` + `tools/gen_bully_toml.py` automate validation and merge of all 53 `BullyRecomp` boundaries & 2 switch tables; add pattern-finder once real `default.pe` is inspected. |
| Unknown XboxKrnl/XAM imports unique to Bully SE | Medium | `gen_kernel_stubs.py` generates logging stubs automatically; `boot-trace.log` reveals every hit on first boot. |
| Gamebryo reverse-Z / depth / EDRAM rendering bug on RADV | Medium–High | Test 1× native depth path early; capture draw stage stats & shader dumps; cross-reference `BullyRecomp`'s depth diagnosis (`PERF_ISSUES.md` Issue 1). |
| XDK XAudio `KPCR+268` hardware thread mismatch | Medium | Configurable `BULLY_AUDIO_CORE` (`4` default, matching `waw-ps4`'s XDK 7645 fix; fallback `0`). |
| 60 fps breaking Bully physics / classes / cutscenes | Medium | Default to locked 30 fps parity first; expose 60 fps only after mission QA. |
| Unified RAM exhaustion (5 GB usable on PS4 incl. RADV + 512 MiB guest RAM + PPC code) | Medium | Reuse `ps4memory` caps (`384 MiB` textures, `256 MiB` arena, `4 MiB` scratch), `ps4_heap_trim()` every 5 s, and heap profiler in `boot_main.cpp`. |
| Unaligned atomic / `mprotect` write-watch fault ABI mismatch | Low (already solved) | Reuses `waw-ps4`'s FreeBSD/Orbis `signal_context.h`, 16 KiB `memory_watch.h`, and `UnalignedLock()` in `sync.cpp`. |
| OpenOrbis v0.5.4 vs PacBrew differences | Low | CI workflow pins PacBrew + `ps4-kit` commit; `docs/PLAN.md` preserves `waw-ps4`'s OpenOrbis v0.5.4 notes (`-lkernel_sys`, `u_qsort.h`, `create-gp4 --files`, `libz.a`, `PkgTool.Core`). |

---

## Immediate Next Step After This Push

1. Watch GitHub Actions `ps4-build.yml` run to verify the asset-free PS4 cross-compile (`kit-test`, `vulkan-test` with zero IFUNC, `boot-compile`) and host ASan/UBSan test suite.
2. Supply your legally dumped *Bully: Scholarship Edition* (Xbox 360 NTSC-U, `5454081A`) `default.xex` locally (outside git) and execute Phase 1 (`tools/check_bully_xex.py` + `tools/recomp_bully.sh`).

---

## Current Verified Progress (Agent Handoff State)

Last updated at commit `dccc732` on `main`.

### Verified Retail Input (`Default.xex` — kept strictly outside git)
- **Original PE:** `BullyXbox360_Final.exe` (XDK `2.0.6534.64`)
- **Title ID / Media ID:** `0x5454081A` (`TT-2074`) / `0x0867AD86` (NTSC-U, Version `1`)
- **SHA-256:** `4d84dfb366a07d562969b03b550f7cde4c436e59c4ca457f4c6ca1ad932b069e`
- **Entry Point:** `0x828BE1A0` (`T_ENTRY_POINT`)
- **Memory Layout:** `PPC_IMAGE_BASE=0x82000000`, `PPC_IMAGE_SIZE=0x1160000` (`18.2 MB`), `PPC_CODE_BASE=0x82190000`, `PPC_CODE_SIZE=0xA5A330` — lookup table ends at `0x84614660`, safely below `guest::kHeapBase=0x85000000`.
- **Static Libraries:** `LIBCPMT`, `VCOMP`, `XMEDIA`, `XNET`, `XACT`, `XAUD`, `XONLINE`, `XAPILIB`, `XBOXKRNL`, `D3D9`, `D3DX9`, `XGRAPHC`, `X3DAUD` (`2.0.6534.64`).

### Verified Phase 1 Results
- **CRT / EH helpers (`config/BULLY.toml.template`):**
  - `savegprlr_14=0x8289DFB0`, `restgprlr_14=0x8289E000`
  - `savefpr_14=0x8289F440`, `restfpr_14=0x8289F48C`
  - `savevmx_14=0x828A4EE0`, `restvmx_14=0x828A5178`
  - `savevmx_64=0x828A4F74`, `restvmx_64=0x828A520C`
  - `longjmp=0x828A3780`, `setjmp=0x828A3AA4`
- **XboxKrnl data imports (`runtime/title.h`):**
  - `XboxHardwareInfo=0x82000694` (`0x156`), `KeDebugMonitorData=0x82000754` (`0x059`), `XexExecutableModuleHandle=0x82000788` (`0x193`), `XboxKrnlVersion=0x820007AC` (`0x158`), `VdGlobalDevice=0x8200087C` (`0x1BE`), `KeCertMonitorData=0x82000890` (`0x266`), `VdGpuClockInMHz=0x820008D8` (`0x1C0`), `VdHSIOCalibrationLock=0x820008E8` (`0x1C1`).
  - Note: `ord 0x095` (`KeTimeStampBundle`) is not imported in XDK 6534 (`T_DATA_TimeStampBundlePtr=0x0`).
- **Missing XDK 6534 instructions added (`tools/patch_xenonrecomp_bully.py`):** 18 ops (`vaddsws`, `vmaxsh`, `vminsh`, `vandc`, `vctuxs`, `vcmpgtsh`/`vcmpgtsh.`, `vcmpgtsw.`, `vslo`/`vslo128`, `vpkswus`, `vpkuhus`, `vaddsbs`, `vrlh`, `vsububm`, `vsrab`, `cror`, `crorc`) + `vcmpgtuh.` RC-bit `cr6.setFromMask`.
- **Boundary overrides (`config/bully-*.toml`):** `164` total (`10` function-boundaries, `22` static-initializers, `14` audio-vtables, `7` interface-vtables, `111` `bully-fixbounds.toml`) + `2` switch-table register fixes (`r11`). False-positive `0x823F8B80` filtered in `tools/gen_bully_toml.py`.
- **Output:** `257` files, `64,406` functions, `2,748/2,748` static initializers mapped, **`0`** unrecognized instructions, **`0`** `vcmpgtuh.` warnings, **`0`** real switch errors.

### Phase 4 Progress (code-side; hardware validation pending)
- **Frame timing:** Bully defaults to 30 fps (`runtime/frame_rate.h`, gated on `BULLY_TITLE`); `BULLY_FPS_LIMIT` overrides it, read ahead of `MW2_FPS_LIMIT`. Covered by `tests/ps4/frame_rate_limit_test.cpp`.
- **Audio:** `SubmitFrame`/`UnregisterClient` already ignore inactive client slots (`runtime/apu/audio.cpp`); `BULLY_AUDIO_CORE` and the `xaudio-core0` marker switch `KPCR+268`.
- **Heap lock:** `BULLY_CS_SPIN_US` spin-before-sleep present in `runtime/kernel/sync.cpp`.
- **Still open, needs PS4 hardware:** dialogue/music/FMV sync on the 24-block ring, DS4 sprint/stick behaviour and rumble, save/load across a cold restart under `saves/`, and 30 vs 60 fps validation of physics and cutscenes.

### Verified Phase 2 Results
- **Kernel/XAM imports (`tools/extract_kernel_imports.py`):** `175` unique (`146` implemented in `runtime/kernel/*.cpp`, `29` auto-stubbed in `stubs_generated.cpp`).
- **PS4 `.iso` auto-extraction:** enabled in `runtime/install/install.cpp` (`defined(MW2_ANDROID) || defined(MW3_PS4_BOOT)`) matching WaW/MW3.
- **Headless build:** `eboot.bin` (`42 MB`, `check-oelf: segments OK`), `IV0000-BLYT00001_00-BULLYBOOT0000000.pkg` (`93 MB`).
- **GitHub Actions:** `ps4-build` workflow green on `main` (host tests + asset-free PS4 cross-build + `vulkan-test` zero-IFUNC gate).

### Exact Next Steps for Continuing Agents
1. **Finish Phase 3 (`BULLY_RENDER=ON`):** Link Mesa 26.0.8 RADV / VideoOut into `bully_ps4_boot` (`BLYT00001` v`00.02`), verify `check-oelf` and zero `IFUNC` symbols.
2. **First PS4 Hardware Boot:** Install `BLYT00001` on GoldHEN PS4, place extracted files in `/data/bully-se-ps4/game/` (or drop NTSC-U `.iso` into `/data/bully-se-ps4/`), pull `/data/bully-se-ps4/boot-trace.log` and `bully-boot.log`.
3. **Triage first-boot logs:**
   - Capture the numeric `infoClass` of `XFileXctdCompressionInformation` and pass/hardcode `BULLY_REJECT_FILE_INFO_CLASS`.
   - Implement any critical calls among the `29` auto-stubbed imports (`ExAllocatePoolTypeWithTag`/`ExFreePool`, `RtlUpcaseUnicodeChar`, `NtQueueApcThread`, etc.) if hit during boot.
   - Verify `XAUD` audio (`BULLY_AUDIO_CORE=4` default; test `/data/bully-se-ps4/xaudio-core0` if needed).
   - Verify Gamebryo reverse-Z/depth rendering, `kPiecewiseReadBack`, 1024×1024 shadow map, and 30 fps vs 60 fps pacing.


---

## Continuation Update — 2026-12-23 (Phase 5 preparation)

- Work is isolated on `phase5-yard-soak`; `main` is unchanged.
- Phase 4's 30 fps default and `BULLY_FPS_LIMIT` override are merged on `main`. The current source tree already emits periodic progress and memory records, including `heap_live` and `overflow_heaps`.
- Added `tools/check_bully_soak.py` to enforce a 600-second trace window and configurable memory ceilings, with synthetic unit coverage in `tools/test_bully_tools.py`. This makes the existing telemetry objectively checkable without claiming a console soak has passed.
- Added `tools/render_bully_icon.py`, a dependency-free 512×512 crest renderer, and wired it into `tools/ps4/package-bully.sh` so the FPKG receives a project-specific `sce_sys/icon0.png`.
- Still blocked on physical PS4 evidence: first rendered boot, playable tutorial/yard, file-descriptor headroom, stable memory over 10+ minutes, audio/input/save checks, and any crash/visual defect triage. No Phase 5 gameplay completion is claimed.
- The latest Actions run on `main` reports failure, but GitHub currently exposes no jobs/check-runs for that run; the failure cause cannot be diagnosed from the available run metadata. Re-run CI after this branch's host-test changes and inspect runner logs before attributing it to source.


---

## Continuation Update — 2026-12-23 (Phase 5 telemetry + visible artwork)

- PR #2 is merged to `main`. The earlier README omitted an actual image embed, so the crest existed only as a package-generation script and was not visible on the repository landing page.
- Added `docs/media/ps4/bully-se-ps4-icon.svg` as the visible 512×512 master artwork and embedded it near the top of README. The FPKG continues to generate the corresponding PNG at package time.
- Extended the PS4 progress monitor to sample open file descriptors using `getrlimit(RLIMIT_NOFILE)` + `fcntl(F_GETFD)`, emitting `descriptors: open=… limit=… scanned=…` every telemetry interval. The scan is capped at 4096 descriptors.
- Extended `tools/check_bully_soak.py` and synthetic tests to require paired memory + descriptor samples and enforce a default 220-open-fd safety ceiling in addition to heap/overflow limits.
- Hardware acceptance is still pending: confirm Orbis supports the descriptor scan path as linked, then capture real tutorial/yard traces. No gameplay milestone is marked complete.


---

## Continuation Update — 2026-12-23 (Phase 5 soak-gate hardening)

- PR #3 is merged. README status now reflects that descriptor telemetry and the project icon are present on `main`.
- Tightened `tools/check_bully_soak.py`: rejects incomplete descriptor scans, telemetry gaps above 15 seconds, non-increasing sample timestamps, changes to the process descriptor soft limit, and less than 16 descriptors of headroom.
- Added regression cases for telemetry gaps, descriptor-limit changes, low headroom, and partial scans. The default 10-minute duration and heap/overflow/FD ceilings remain unchanged.
- GitHub Actions runs following PR #3 show failed conclusions with zero jobs and zero check-runs. This does not identify a compiler/test failure; workflow dispatch/configuration needs separate repository-side diagnosis.
- No real PS4 trace has yet been supplied, so no yard soak is claimed to pass.
