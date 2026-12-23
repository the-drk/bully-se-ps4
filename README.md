# Bully: Scholarship Edition — PlayStation 4 Port

Native PS4 homebrew port effort for *Bully: Scholarship Edition* (Xbox 360, NTSC-U, Title ID `5454081A`, Media ID `0867AD86`), built on the **XenonRecomp + C++20 Xbox 360 runtime + `ps4-kit` + Mesa 26.0.8 RADV** pipeline proven in [`mw3-recomp`](https://github.com/the-drk/mw3-recomp) and [`waw-ps4`](https://github.com/the-drk/waw-ps4), incorporating reverse-engineered *Bully* binary findings from [`BullyRecomp`](https://github.com/coole42-pixel/BullyRecomp).

![Bully: Scholarship Edition — PS4 project icon](docs/media/ps4/bully-se-ps4-icon.svg)

*Custom Bullworth crest artwork · 512 × 512 master artwork; the FPKG build generates the PS4-compatible PNG automatically.*

> **No game files included.** You must supply your own legally dumped *Bully: Scholarship Edition* Xbox 360 disc (`default.xex` or `.iso`). Never commit copyrighted executables, assets, ISOs, or generated C++ files.

## Status

**Phases 0–2 complete; Phase 3 render build produced and still awaiting first-console validation; Phase 4 code-side timing/audio/input/save work is in place but hardware validation remains open.** Phase 5 telemetry now covers heap usage and descriptor headroom; the soak validator enforces continuous 5-second sampling and complete descriptor scans; no playable yard milestone is claimed until the tutorial and 10-minute console soak pass. See [docs/PLAN.md](docs/PLAN.md) for the full 8-phase engineering plan, verified `Default.xex` metadata, and handoff checklist.

| Phase | Status | Key Result |
|---|---|---|
| **0 — Foundation & CI** | Done | Asset-free runtime, host tests (12/12), GitHub Actions `ps4-build` green |
| **1 — Recompilation** | Done | `XenonRecomp` exit `0`, **0** unrecognized ops (18 VMX/CR added), **0** `vcmpgtuh.` warnings, `164` boundaries, `2,748/2,748` static initializers |
| **2 — Headless PS4 Boot Build** | Done | `175` imports (`146` impl / `29` stubbed), `eboot.bin` (42 MB, `check-oelf: segments OK`), `BLYT00001` v`00.01` (93 MB) w/ PS4 `.iso` auto-extraction |
| **3 — RADV Render Build & HW Bring-up** | Built; HW unverified | Mesa 26.0.8 RADV + VideoOut linked (`check-oelf: segments OK`), `eboot.bin` (65 MB), `BLYT00001` v`00.02` (139 MB) |
| **4 — Audio, Input, Saves & Timing** | Code-side progress; HW pending | 30 fps default + opt-in 60 fps, audio callback guard and configurable XAudio core; gameplay parity not yet verified on console |
| **5 — Tutorial & Yard Soak** | Instrumentation in progress | Strict asset-free soak gate (memory, descriptor limits/headroom, sample continuity); tutorial and 10-minute PS4 soak still require console testing |

## Repository Layout

- `docs/PLAN.md` — Full 8-phase porting plan, exit criteria, risks, and Jaguar optimization roadmap.
- `config/bully-*.toml` — 53 verified function boundary overrides (10 boundaries, 22 static initializers in `0x82BF0014..0x82BF2B30`, 14 audio vtables, 7 interface vtables), 2 `rand()*N/32767` switch-table register fixes (`r11`), and hook references (`VdSwap` `0x828E6D84`, motion blur `0x82310DE8`, heap locks, GPU-fence spins).
- `config/BULLY.toml.template` — XenonRecomp config template (Phase 1 CRT/setjmp/longjmp placeholders).
- `runtime/` — Extracted generic Xbox 360 kernel, Xenos PM4 → SPIR-V Vulkan renderer, XAudio2/XMA decoder, and `runtime/ps4/` Orbis backend (CoD/IW-specific gameplay patches stripped). The PS4 executable carries explicit `BULLY_TITLE`, `BULLY_PS4_BOOT`, and (render builds) `BULLY_PS4_RENDER` identity; legacy `MW3_PS4_*` defines remain only where shared runtime code still consumes them.
- `runtime/bully_hooks.cpp` — Bully-specific hook module gated behind `BULLY_USE_GUEST_HOOKS`.
- `tools/check_bully_xex.py` — Validates XEX2 magic, Title ID `5454081A`, Media ID `0867AD86`, and optional SHA-256.
- `tools/check_bully_soak.py` — Checks a PS4 `boot-trace.log` for a 10-minute memory-soak window and configurable heap/overflow/file-descriptor bounds, sample continuity, complete descriptor scans, and FD headroom.
- `tools/render_bully_icon.py` — Generates the native 512×512 Bully crest PNG used in the FPKG. The README preview source is `docs/media/ps4/bully-se-ps4-icon.svg`.
- `tools/gen_bully_toml.py` — Merges `config/bully-*.toml` and `XenonAnalyse` output into XenonRecomp `config/BULLY.toml` + `config/BULLY_switch_tables.toml`.
- `tools/patch_xenonrecomp_db16cyc.py` — Ensures `XenonRecomp` emits `__builtin_ia32_pause()` for `db16cyc` (`0x7FFFFB78`).
- `tools/recomp_bully.sh` — Host recompilation pipeline (`XenonAnalyse` → `gen_bully_toml.py` → `XenonRecomp`).
- `tools/build_ps4_boot.sh` & `tools/ps4/package-bully.sh` — PS4 cross-build and `BLYT00001` FPKG packaging via `ps4-kit`.
- `tests/ps4/` — Asset-free host ASan/UBSan tests and PS4 cross-compile probe packages (`boot-compile`, `vulkan-test`).

## Quick Start (Host Tests)

```bash
cmake -S . -B build-host -G Ninja -DBULLY_TESTS_ONLY=ON -DBUILD_TESTING=ON \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
cmake --build build-host --parallel
ctest --test-dir build-host --output-on-failure
```

## Build & Run Outline (User-Supplied Disc)

```bash
# Phase 1: Inspect and recompile your own legal default.xex (outside git)
python3 tools/check_bully_xex.py /path/to/bully/default.xex
bash tools/recomp_bully.sh /path/to/bully/default.xex ../ppc_bully

# Phase 2/3: Cross-build for PS4 via ps4-kit + Mesa RADV
BULLY_PPC_DIR=../ppc_bully \
BULLY_XEX=/path/to/bully/default.xex \
BULLY_SIMDE=../XenonRecomp/thirdparty/simde \
BULLY_RENDER=ON \
bash tools/build_ps4_boot.sh

# Package BLYT00001 locally (never publish builds containing game-derived code)
bash tools/ps4/package-bully.sh

# After a PS4 yard run, validate the 10-minute memory + descriptor soak from its trace:
python3 tools/check_bully_soak.py /path/to/boot-trace.log
# Optional stricter file-descriptor ceiling:
python3 tools/check_bully_soak.py /path/to/boot-trace.log --max-open-fds 200 --max-sample-gap 15
```

On the PS4, place extracted disc files in `/data/bully-se-ps4/game/` (or drop your `.iso` in `/data/bully-se-ps4/`). Optional marker files:
- `/data/bully-se-ps4/disable-motion-blur` — disables motion blur strength via hook (`BULLY_MOTION_BLUR=0`).
- `/data/bully-se-ps4/xaudio-core0` — overrides `KPCR.CurrentProcessorNumber` from `4` to `0` for XAudio testing.

Frame limit: Bully paces to **30 fps** by default (Phase 4). Set `BULLY_FPS_LIMIT=60` to opt into 60 fps once missions are verified; `MW2_FPS_LIMIT` is still read when `BULLY_FPS_LIMIT` is unset.

## License

MIT — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
