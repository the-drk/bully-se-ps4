#!/usr/bin/env python3
"""Merge BullyRecomp boundary and switch-table TOML files into XenonRecomp format.

Reads ReXGlue-style TOML overrides from config/bully-*.toml and outputs:
  1. XenonRecomp `functions = [...]` entries merged into config/BULLY.toml
  2. XenonRecomp `[[switch]]` overrides merged into config/BULLY_switch_tables.toml
"""
from __future__ import annotations

import argparse
import json
import re
import sys
import tomllib
from pathlib import Path

BOUNDARY_FILES = (
    "bully-function-boundaries.toml",
    "bully-static-initializers.toml",
    "bully-audio-vtables.toml",
    "bully-interface-vtables.toml",
    "bully-fixbounds.toml",
)
SWITCH_FILE = "bully-switch-tables.toml"


def load_function_boundaries(config_dir: Path) -> list[dict]:
    """Return sorted [{address, size, source}] entries from all boundary TOMLs."""
    entries: dict[int, dict] = {}
    for name in BOUNDARY_FILES:
        path = config_dir / name
        if not path.is_file():
            raise FileNotFoundError(f"Missing boundary config: {path}")
        data = tomllib.loads(path.read_text(encoding="utf-8"))
        funcs = data.get("functions", {})
        for addr_str, spec in funcs.items():
            addr = int(str(addr_str), 0)
            if "size" in spec:
                size = int(spec["size"])
            elif "end" in spec:
                end = int(spec["end"])
                if end <= addr:
                    raise ValueError(f"{name}: end 0x{end:08X} <= start 0x{addr:08X}")
                size = end - addr
            else:
                raise ValueError(f"{name}: function 0x{addr:08X} lacks 'size' or 'end'")
            if addr in entries:
                raise ValueError(f"Duplicate function boundary 0x{addr:08X} in {name}")
            entries[addr] = {"address": addr, "size": size, "source": name}
    return [entries[k] for k in sorted(entries)]


def load_switch_tables(config_dir: Path) -> list[dict]:
    """Return switch-table override dicts from bully-switch-tables.toml."""
    path = config_dir / SWITCH_FILE
    if not path.is_file():
        raise FileNotFoundError(f"Missing switch-table config: {path}")
    data = tomllib.loads(path.read_text(encoding="utf-8"))
    raw = data.get("switch_tables", [])
    result = []
    for item in raw:
        addr = int(item["address"])
        reg = int(item["register"])
        labels = [int(lbl) for lbl in item["labels"]]
        result.append({"address": addr, "register": reg, "labels": labels})
    return result


def format_functions_toml(entries: list[dict]) -> str:
    lines = ["functions = ["]
    for entry in entries:
        lines.append(
            f"    {{ address = 0x{entry['address']:08X}, size = 0x{entry['size']:X} }},  # {entry['source']}"
        )
    lines.append("]")
    return "\n".join(lines)


def format_switch_tables_toml(overrides: list[dict]) -> str:
    blocks = []
    for ov in overrides:
        labels = ", ".join(f"0x{lbl:08X}" for lbl in ov["labels"])
        blocks.append(
            "\n".join(
                [
                    "[[switch]]",
                    f"base = 0x{ov['address']:08X}",
                    f"r = {ov['register']}",
                    f"labels = [{labels}]",
                ]
            )
        )
    return "\n\n".join(blocks)


def merge_switch_tables(base_toml: str, overrides: list[dict]) -> str:
    """Replace any matching XenonAnalyse [[switch]] blocks by base address."""
    override_addrs = {ov["address"] for ov in overrides}
    kept_blocks: list[str] = []
    if base_toml.strip():
        parts = re.split(r"(?m)^(?=\[\[switch\]\])", base_toml)
        for part in parts:
            stripped = part.strip()
            if not stripped:
                continue
            m = re.search(r"(?m)^base\s*=\s*(0x[0-9A-Fa-f]+|\d+)", stripped)
            if m and int(m.group(1), 0) in override_addrs:
                continue
            lm = re.search(r"(?m)^labels\s*=\s*\[([^\]]*)\]", stripped)
            if lm:
                raw_labels = [tok.strip() for tok in lm.group(1).split(",") if tok.strip()]
                if any(not (0x82000000 <= int(tok, 0) < 0x83200000) for tok in raw_labels):
                    continue
            kept_blocks.append(stripped)
    kept_blocks.append("# BullyRecomp verified register overrides (r11 instead of rand() r3)")
    kept_blocks.append(format_switch_tables_toml(overrides))
    return "\n\n".join(kept_blocks) + "\n"


def generate(
    config_dir: Path,
    template_path: Path,
    out_toml: Path,
    out_switches: Path,
    base_switches: Path | None = None,
    crt_overrides: dict[str, str] | None = None,
    ppc_output_dir: Path | None = None,
) -> tuple[int, int]:
    entries = load_function_boundaries(config_dir)
    switches = load_switch_tables(config_dir)
    template = template_path.read_text(encoding="utf-8")

    if "functions = []" not in template:
        raise ValueError("Template is missing 'functions = []' placeholder")
    rendered = template.replace("functions = []", format_functions_toml(entries), 1)
    if ppc_output_dir is not None:
        output_line = re.compile(r'(?m)^out_directory_path\\s*=\\s*"[^"]*"')
        if not output_line.search(rendered):
            raise ValueError("Template is missing 'out_directory_path'")
        rendered = output_line.sub("out_directory_path = " + json.dumps(str(ppc_output_dir.resolve())), rendered, count=1)
    if crt_overrides:
        for key, value in crt_overrides.items():
            pattern = rf"(?m)^{re.escape(key)}\s*=\s*0x[0-9A-Fa-f]+"
            if not re.search(pattern, rendered):
                raise ValueError(f"Unknown template key: {key}")
            rendered = re.sub(pattern, f"{key} = {value}", rendered, count=1)

    base_switch_text = base_switches.read_text(encoding="utf-8") if base_switches and base_switches.is_file() else ""
    merged_switches = merge_switch_tables(base_switch_text, switches)

    out_toml.write_text(rendered, encoding="utf-8")
    out_switches.write_text(merged_switches, encoding="utf-8")
    return len(entries), len(switches)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config-dir", type=Path, default=Path("config"))
    parser.add_argument("--template", type=Path, default=Path("config/BULLY.toml.template"))
    parser.add_argument("--base-switches", type=Path, default=None)
    parser.add_argument("--ppc-output-dir", type=Path, default=None,
                        help="Generated XenonRecomp output directory (absolute path written into TOML)")
    parser.add_argument("--out-toml", type=Path, default=Path("config/BULLY.toml"))
    parser.add_argument("--out-switches", type=Path, default=Path("config/BULLY_switch_tables.toml"))
    parser.add_argument("--set", dest="sets", action="append", default=[], metavar="KEY=0xADDR")
    args = parser.parse_args()

    crt_overrides: dict[str, str] = {}
    for item in args.sets:
        if "=" not in item:
            print(f"Invalid --set value (expected KEY=0xADDR): {item}", file=sys.stderr)
            return 1
        k, v = item.split("=", 1)
        int(v.strip(), 0)
        crt_overrides[k.strip()] = v.strip()

    n_funcs, n_switches = generate(
        args.config_dir, args.template, args.out_toml, args.out_switches, args.base_switches, crt_overrides,
        args.ppc_output_dir
    )
    print(f"Generated {args.out_toml} ({n_funcs} boundaries) and {args.out_switches} ({n_switches} switch overrides)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
