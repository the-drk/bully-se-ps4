#!/usr/bin/env python3
"""Ensure XenonRecomp emits a host pause hint for PowerPC/Xenon db16cyc.

Bully SE's GPU-fence spin loops (sub_828D3C90, sub_828D8DB8) emit 8x db16cyc
(0x7FFFFB78) per iteration. Leaving db16cyc as a no-op burns 31-95% of a core
(BullyRecomp PERF_ISSUES.md). This script patches XenonRecomp/recompiler.cpp
idempotently after patches/xenonrecomp-mw2.patch has been applied.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

MARKER = "BULLY_DB16CYC_PAUSE"
SNIPPET = (
    f"case PPC_INST_DB16CYC:  // {MARKER}\n"
    "        println(\"#if defined(__x86_64__) || defined(_M_X64)\");\n"
    "        println(\"\\t__builtin_ia32_pause();\");\n"
    "        println(\"#endif\");\n"
    "        break;"
)


def patch_file(path: Path) -> str:
    text = path.read_text(encoding="utf-8")
    if MARKER in text:
        return "already-patched"

    pattern = re.compile(r"case\s+PPC_INST_DB16CYC\s*:(?:(?!case\s+PPC_INST_|default\s*:).)*?break\s*;", re.S)
    match = pattern.search(text)
    if match:
        updated = text[: match.start()] + SNIPPET + text[match.end() :]
        path.write_text(updated, encoding="utf-8")
        return "replaced-existing"

    # If db16cyc is grouped with no-ops (e.g. `case PPC_INST_DB16CYC:\n case PPC_INST_NOP:`),
    # split it cleanly right before the grouped case label.
    grouped = re.search(r"case\s+PPC_INST_DB16CYC\s*:\s*\n", text)
    if grouped:
        updated = text[: grouped.start()] + SNIPPET + "\n    " + text[grouped.end() :]
        path.write_text(updated, encoding="utf-8")
        return "split-from-group"

    anchor = re.search(r"case\s+PPC_INST_EIEIO\s*:", text)
    if anchor:
        updated = text[: anchor.start()] + SNIPPET + "\n    " + text[anchor.start() :]
        path.write_text(updated, encoding="utf-8")
        return "inserted-before-eieio"

    raise ValueError(f"Could not find PPC_INST_DB16CYC or PPC_INST_EIEIO anchor in {path}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recompiler_cpp", type=Path)
    args = parser.parse_args()
    try:
        status = patch_file(args.recompiler_cpp)
    except (OSError, ValueError) as err:
        print(str(err), file=sys.stderr)
        return 1
    print(f"patch_xenonrecomp_db16cyc: {status}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
