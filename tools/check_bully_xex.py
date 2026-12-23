#!/usr/bin/env python3
"""Validate a Bully: Scholarship Edition (Xbox 360) XEX2 executable.

Checks the XEX2 magic header, extracts Title ID, Media ID, image base, image
size, and entry point from XEX2 optional headers without printing raw executable
bytes or derived keys, and optionally verifies an expected SHA-256 digest.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

EXPECTED_TITLE_ID = 0x5454081A
EXPECTED_MEDIA_IDS = (0x0867AD86,)  # NTSC-U retail disc (BullyRecomp)

# XEX2 optional header keys (Xbox 360 XEX2 format).
OPT_IMAGE_BASE = 0x00010201
OPT_ENTRY_POINT = 0x00010100
OPT_EXECUTION_ID = 0x00040006
OPT_PE_DATA = 0x000003FF
OPT_BASEFILE_FORMAT = 0x000003FF

# Verified retail NTSC-U Default.xex (BullyXbox360_Final.exe, XDK 2.0.6534.64).
SUPPORTED_SHA256: tuple[str, ...] = (
    "4d84dfb366a07d562969b03b550f7cde4c436e59c4ca457f4c6ca1ad932b069e",
)


def parse_xex2_header(data: bytes) -> dict:
    """Parse key metadata fields from an XEX2 header buffer."""
    if len(data) < 24:
        raise ValueError("File is too short to be a valid XEX2 executable")
    if data[:4] != b"XEX2":
        raise ValueError("Executable does not have an XEX2 header")

    module_flags, pe_data_offset, _reserved, sec_info_offset, opt_count = struct.unpack_from(
        ">IIIII", data, 4
    )
    info: dict = {
        "module_flags": module_flags,
        "pe_data_offset": pe_data_offset,
        "security_info_offset": sec_info_offset,
        "optional_header_count": opt_count,
        "title_id": None,
        "media_id": None,
        "version": None,
        "base_version": None,
        "entry_point": None,
        "image_base": None,
        "image_size": None,
    }

    if sec_info_offset and sec_info_offset + 8 <= len(data):
        # Security info: header_size (u32), image_size (u32)
        info["image_size"] = struct.unpack_from(">I", data, sec_info_offset + 4)[0]

    table_end = 24 + opt_count * 8
    if table_end > len(data):
        raise ValueError("Truncated XEX2 optional header table")

    for idx in range(opt_count):
        key, val = struct.unpack_from(">II", data, 24 + idx * 8)
        if key == OPT_ENTRY_POINT:
            info["entry_point"] = val
        elif key == OPT_IMAGE_BASE:
            info["image_base"] = val
        elif key == OPT_EXECUTION_ID and val + 24 <= len(data):
            media_id, version, base_version, title_id = struct.unpack_from(">IIII", data, val)
            info["media_id"] = media_id
            info["version"] = version
            info["base_version"] = base_version
            info["title_id"] = title_id

    return info


def verify(
    path: Path,
    expected_sha256: tuple[str, ...] | None = None,
    allow_other_media_id: bool = False,
) -> dict:
    with path.open("rb") as stream:
        header = stream.read(64 * 1024)
        info = parse_xex2_header(header)
        digest = hashlib.sha256(header)
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)

    if info["title_id"] is not None and info["title_id"] != EXPECTED_TITLE_ID:
        raise ValueError(
            f"Unexpected Title ID 0x{info['title_id']:08X}; "
            f"expected Bully: Scholarship Edition (0x{EXPECTED_TITLE_ID:08X})"
        )
    if (
        not allow_other_media_id
        and info["media_id"] is not None
        and info["media_id"] not in EXPECTED_MEDIA_IDS
    ):
        raise ValueError(
            f"Unexpected Media ID 0x{info['media_id']:08X}; expected NTSC-U 0x{EXPECTED_MEDIA_IDS[0]:08X} "
            f"(pass --allow-any-region for other retail pressings)"
        )

    sha_list = expected_sha256 if expected_sha256 is not None else SUPPORTED_SHA256
    if sha_list and digest.hexdigest() not in {s.lower() for s in sha_list}:
        raise ValueError("Executable SHA-256 does not match the configured whitelist")

    info["sha256_verified"] = bool(sha_list)
    info["file_size"] = path.stat().st_size
    return info


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xex", type=Path, nargs="?", default=Path("bully/default.xex"))
    parser.add_argument("--expected-sha256", action="append", default=None)
    parser.add_argument("--allow-any-region", action="store_true")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args()

    expected = tuple(args.expected_sha256) if args.expected_sha256 else None
    try:
        info = verify(args.xex, expected_sha256=expected, allow_other_media_id=args.allow_any_region)
    except OSError:
        print("Bully SE executable is missing or unreadable", file=sys.stderr)
        return 1
    except ValueError as err:
        print(str(err), file=sys.stderr)
        return 1

    if args.json:
        print(json.dumps(info, indent=2))
    else:
        tid = f"0x{info['title_id']:08X}" if info["title_id"] is not None else "unknown"
        mid = f"0x{info['media_id']:08X}" if info["media_id"] is not None else "unknown"
        entry = f"0x{info['entry_point']:08X}" if info["entry_point"] is not None else "unknown"
        img_base = f"0x{info['image_base']:08X}" if info["image_base"] is not None else "unknown"
        img_size = f"0x{info['image_size']:X}" if info["image_size"] is not None else "unknown"
        print(
            f"Verified Bully SE XEX2: title_id={tid} media_id={mid} "
            f"image_base={img_base} image_size={img_size} entry={entry}"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
