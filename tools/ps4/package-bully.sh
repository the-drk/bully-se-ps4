#!/usr/bin/env bash
# Package a locally built Bully SE PS4 eboot.bin into an FPKG (BLYT00001).
# Never publish generated packages containing game-derived recompiled code.
set -euo pipefail

src="$(cd "$(dirname "$0")/../.." && pwd)"
build_root="${PS4_BUILD_ROOT:-$HOME/ps4kit-build}"
kit="${PS4_KIT:-$HOME/ps4-kit}"
stage="${BULLY_STAGE:-$build_root/build/bully-boot/bully_ps4_boot_eboot}"
version="${BULLY_VERSION:-00.01}"
out="$build_root/out/bully-$version"
mkdir -p "$out"

test -f "$stage/eboot.bin" || {
    echo "missing $stage/eboot.bin: run tools/build_ps4_boot.sh first or set BULLY_STAGE" >&2
    exit 1
}
test -f "$kit/scripts/make-pkg.sh" || {
    echo "missing $kit/scripts/make-pkg.sh: set PS4_KIT to your ps4-kit checkout" >&2
    exit 1
}

mkdir -p "$stage/sce_sys"
# Generate the project's own 512x512 Bully crest; never ship a generic sample icon.
python3 "$src/tools/render_bully_icon.py" "$stage/sce_sys/icon0.png"

export NO_RIGHT_SPRX=1
bash "$kit/scripts/make-pkg.sh" "$stage" BLYT00001 "Bully SE" "$version" BULLYBOOT "$out"
