#!/usr/bin/env bash
# End-to-end host recompilation pipeline for Bully: Scholarship Edition (Xbox 360).
# Usage: tools/recomp_bully.sh /path/to/bully/default.xex [out_ppc_dir]
# Keep all game files and generated C++ strictly outside git.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
XEX="${1:-$ROOT/../bully/default.xex}"
PPC="${2:-$ROOT/../ppc_bully}"
PPC="$(python3 -c 'import pathlib,sys; print(pathlib.Path(sys.argv[1]).resolve())' "$PPC")"
ROOT="$(python3 -c 'import pathlib,sys; print(pathlib.Path(sys.argv[1]).resolve())' "$ROOT")"
case "$PPC/" in
    "$ROOT/"*) echo "PPC output must be outside the git worktree: $PPC" >&2; exit 1 ;;
esac
LOG="/tmp/ppc_bully_recomp.log"
XENON_DIR="${XENON_RECOMP_DIR:-$ROOT/../XenonRecomp}"
XENON_COMMIT="ddd128bcca99fe8bfbb99bea583c972351fa6ace"

python3 "$ROOT/tools/check_bully_xex.py" "$XEX" ${BULLY_ALLOW_ANY_REGION:+--allow-any-region}

if [ ! -d "$XENON_DIR" ]; then
    git clone --recursive https://github.com/hedge-dev/XenonRecomp.git "$XENON_DIR"
    git -C "$XENON_DIR" checkout -q "$XENON_COMMIT"
    git -C "$XENON_DIR" submodule update --init --recursive
    git -C "$XENON_DIR" apply "$ROOT/patches/xenonrecomp-mw2.patch"
fi
python3 "$ROOT/tools/patch_xenonrecomp_db16cyc.py" "$XENON_DIR/XenonRecomp/recompiler.cpp"
python3 "$ROOT/tools/patch_xenonrecomp_bully.py" "$XENON_DIR/XenonRecomp/recompiler.cpp"

cmake -B "$XENON_DIR/build" -S "$XENON_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER="${HOST_CC:-clang-18}" -DCMAKE_CXX_COMPILER="${HOST_CXX:-clang++-18}"
cmake --build "$XENON_DIR/build" -j"${JOBS:-$(nproc)}"

WORK_DIR="$(dirname "$XEX")"
python3 "$ROOT/tools/xexdump.py" "$XEX" "$WORK_DIR/default.pe"

ANALYSE_TOML="$WORK_DIR/BULLY_analyse_switches.toml"
"$XENON_DIR/build/XenonAnalyse/XenonAnalyse" "$XEX" "$ANALYSE_TOML"

if [ ! -f "$ROOT/config/BULLY.toml" ]; then
    python3 "$ROOT/tools/gen_bully_toml.py" \
        --config-dir "$ROOT/config" \
        --template "$ROOT/config/BULLY.toml.template" \
        --base-switches "$ANALYSE_TOML" \
        --out-toml "$ROOT/config/BULLY.toml" \
        --out-switches "$ROOT/config/BULLY_switch_tables.toml" \
        --ppc-output-dir "$PPC"
    echo "NOTE: Fill Phase 1 CRT/setjmp/longjmp addresses in config/BULLY.toml before final recompilation."
else
    python3 "$ROOT/tools/gen_bully_toml.py" \
        --config-dir "$ROOT/config" \
        --template "$ROOT/config/BULLY.toml.template" \
        --base-switches "$ANALYSE_TOML" \
        --out-toml "$ROOT/config/BULLY.toml" \
        --out-switches "$ROOT/config/BULLY_switch_tables.toml" \
        --ppc-output-dir "$PPC"
fi

rm -rf "$PPC" && mkdir -p "$PPC"
( cd "$ROOT/config" && "$XENON_DIR/build/XenonRecomp/XenonRecomp" BULLY.toml "$XENON_DIR/XenonUtils/ppc_context.h" ) > "$LOG" 2>&1

switch_errors="$(grep -c 'trying to jump outside function' "$LOG" || true)"
unrecognized="$(grep -c 'Unrecognized instruction' "$LOG" || true)"
printf "switch-case errors: %s\\nunrecognized instructions: %s\\n" "$switch_errors" "$unrecognized"
if [ "$switch_errors" -ne 0 ] || [ "$unrecognized" -ne 0 ]; then
    echo "XenonRecomp reported unresolved control-flow or instruction errors; see $LOG" >&2
    exit 1
fi
for required in ppc_config.h ppc_context.h ppc_recomp_shared.h ppc_func_mapping.cpp kernel_imports.txt; do
    if [ ! -s "$PPC/$required" ]; then
        echo "XenonRecomp output is incomplete: missing $PPC/$required (log: $LOG)" >&2
        exit 1
    fi
done
if ! compgen -G "$PPC/ppc_recomp.*.cpp" > /dev/null; then
    echo "XenonRecomp produced no PPC translation units in $PPC (log: $LOG)" >&2
    exit 1
fi
echo "XenonRecomp output validated in $PPC (log: $LOG)"
