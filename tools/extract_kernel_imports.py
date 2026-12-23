#!/usr/bin/env python3
"""Extract XboxKrnl/XAM import names from a XenonRecomp ppc_bully directory.

Excludes recompiled guest originals (__imp__sub_*) and PPC save/restore
millicode helpers (__imp____save*/__rest*), which XenonRecomp lowers directly.
"""
from __future__ import annotations

import argparse
import re
from pathlib import Path

IMP_RE = re.compile(r"__imp__([A-Za-z0-9_]+)")
MILLICODE_RE = re.compile(r"^__(save|rest)(gprlr|fpr|vmx)_")


def extract_imports(ppc_dir: Path) -> list[str]:
    names: set[str] = set()
    for path in sorted(ppc_dir.glob("*.cpp")):
        text = path.read_text(encoding="utf-8", errors="ignore")
        for m in IMP_RE.finditer(text):
            name = m.group(1)
            if name.startswith("sub_") or MILLICODE_RE.match(name):
                continue
            names.add(name)
    return sorted(names)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ppc_dir", type=Path)
    parser.add_argument("-o", "--output", type=Path, required=True)
    args = parser.parse_args()
    names = extract_imports(args.ppc_dir)
    args.output.write_text("\n".join(names) + ("\n" if names else ""), encoding="utf-8")
    print(f"Wrote {len(names)} kernel/XAM imports to {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
