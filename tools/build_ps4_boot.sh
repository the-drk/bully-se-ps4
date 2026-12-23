#!/usr/bin/env bash
# Cross-build bully_ps4_boot via ps4-kit + Mesa RADV.
# Usage:
#   BULLY_PPC_DIR=/path/to/ppc_bully \
#   BULLY_XEX=/path/to/default.xex \
#   BULLY_SIMDE=/path/to/XenonRecomp/thirdparty/simde \
#   BULLY_RENDER=ON \
#   tools/build_ps4_boot.sh
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PS4_KIT="${PS4_KIT:-$HOME/ps4-kit}"
PS4_BUILD_ROOT="${PS4_BUILD_ROOT:-$HOME/ps4kit-build}"
BUILD_DIR="${BULLY_BUILD_DIR:-$PS4_BUILD_ROOT/build/bully-boot}"
RENDER="${BULLY_RENDER:-OFF}"

: "${BULLY_PPC_DIR:?Set BULLY_PPC_DIR to your generated ppc_bully directory}"
: "${BULLY_XEX:?Set BULLY_XEX to your legal Bully SE default.xex}"
: "${BULLY_SIMDE:?Set BULLY_SIMDE to XenonRecomp/thirdparty/simde}"

source "$PS4_KIT/toolchain/env.sh"

ps4_cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja \
    -DPS4_KIT="$PS4_KIT" \
    -DPS4_KIT_NETFS=OFF \
    -DBULLY_PS4_BOOT=ON \
    -DBULLY_PS4_RENDER="$RENDER" \
    -DBULLY_PPC_DIR="$BULLY_PPC_DIR" \
    -DBULLY_XEX="$BULLY_XEX" \
    -DBULLY_SIMDE="$BULLY_SIMDE"

cmake --build "$BUILD_DIR" --parallel "${JOBS:-2}"
echo "Built: $BUILD_DIR/bully_ps4_boot_eboot/eboot.bin"
