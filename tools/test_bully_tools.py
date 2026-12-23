#!/usr/bin/env python3
"""Asset-free unit tests for Bully SE host tooling (synthetic inputs only)."""
from __future__ import annotations

import hashlib
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import check_bully_xex  # noqa: E402
import gen_bully_toml  # noqa: E402
import patch_xenonrecomp_db16cyc  # noqa: E402
import check_bully_soak  # noqa: E402


def build_synthetic_xex2(title_id: int, media_id: int, entry: int = 0x82300000, image_base: int = 0x82000000, image_size: int = 0x01160000) -> bytes:
    """Construct a minimal synthetic XEX2 header with zero game content."""
    opt_count = 3
    exec_id_off = 24 + opt_count * 8
    sec_info_off = exec_id_off + 24
    total_len = sec_info_off + 16
    buf = bytearray(total_len)
    buf[0:4] = b"XEX2"
    struct.pack_into(">IIIII", buf, 4, 0, total_len, 0, sec_info_off, opt_count)
    struct.pack_into(">II", buf, 24, check_bully_xex.OPT_ENTRY_POINT, entry)
    struct.pack_into(">II", buf, 32, check_bully_xex.OPT_IMAGE_BASE, image_base)
    struct.pack_into(">II", buf, 40, check_bully_xex.OPT_EXECUTION_ID, exec_id_off)
    struct.pack_into(">IIII", buf, exec_id_off, media_id, 0x00000001, 0x00000001, title_id)
    struct.pack_into(">II", buf, sec_info_off, 16, image_size)
    return bytes(buf)


class CheckBullyXexTests(unittest.TestCase):
    def test_valid_ntsc_u(self) -> None:
        raw = build_synthetic_xex2(0x5454081A, 0x0867AD86)
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "default.xex"
            p.write_bytes(raw)
            digest = hashlib.sha256(raw).hexdigest()
            info = check_bully_xex.verify(p, expected_sha256=(digest,))
            self.assertEqual(info["title_id"], 0x5454081A)
            self.assertEqual(info["media_id"], 0x0867AD86)
            self.assertEqual(info["image_base"], 0x82000000)
            self.assertEqual(info["image_size"], 0x01160000)
            self.assertTrue(info["sha256_verified"])

    def test_rejects_wrong_title_id(self) -> None:
        raw = build_synthetic_xex2(0x4156081C, 0x0867AD86)
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "default.xex"
            p.write_bytes(raw)
            with self.assertRaises(ValueError):
                check_bully_xex.verify(p)

    def test_rejects_other_media_id_unless_allowed(self) -> None:
        raw = build_synthetic_xex2(0x5454081A, 0x12345678)
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "default.xex"
            p.write_bytes(raw)
            with self.assertRaises(ValueError):
                check_bully_xex.verify(p)
            info = check_bully_xex.verify(p, expected_sha256=(), allow_other_media_id=True)
            self.assertEqual(info["media_id"], 0x12345678)


class GenBullyTomlTests(unittest.TestCase):
    def test_loads_all_bully_recomp_overrides(self) -> None:
        entries = gen_bully_toml.load_function_boundaries(ROOT / "config")
        switches = gen_bully_toml.load_switch_tables(ROOT / "config")
        # 10 function-boundaries + 22 static-initializers + 14 audio-vtables + 7 interface-vtables + 111 fixbounds = 164
        self.assertEqual(len(entries), 164)
        self.assertEqual(len(switches), 2)
        self.assertEqual({s["address"] for s in switches}, {0x8235E4A0, 0x8234C9B8})
        self.assertTrue(all(s["register"] == 11 for s in switches))

    def test_merges_and_replaces_switch_blocks(self) -> None:
        base_switches = (
            "[[switch]]\nbase = 0x8235E4A0\nr = 3\nlabels = [0x8235E4B8]\n\n"
            "[[switch]]\nbase = 0x82001000\nr = 5\nlabels = [0x82001010, 0x82001020]\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            base_path = tmp_path / "base_switches.toml"
            out_toml = tmp_path / "BULLY.toml"
            out_sw = tmp_path / "BULLY_switch_tables.toml"
            base_path.write_text(base_switches, encoding="utf-8")
            n_f, n_s = gen_bully_toml.generate(
                ROOT / "config",
                ROOT / "config" / "BULLY.toml.template",
                out_toml,
                out_sw,
                base_switches=base_path,
                crt_overrides={"setjmp_address": "0x82123456"},
            )
            self.assertEqual(n_f, 164)
            self.assertEqual(n_s, 2)
            toml_text = out_toml.read_text(encoding="utf-8")
            sw_text = out_sw.read_text(encoding="utf-8")
            self.assertIn("setjmp_address = 0x82123456", toml_text)
            self.assertIn("0x82001000", sw_text)
            self.assertIn("r = 11", sw_text)
            self.assertNotIn("r = 3", sw_text)

    def test_writes_requested_ppc_output_directory(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            output = tmp_path / "custom ppc output"
            out_toml = tmp_path / "BULLY.toml"
            out_sw = tmp_path / "BULLY_switch_tables.toml"
            gen_bully_toml.generate(
                ROOT / "config", ROOT / "config" / "BULLY.toml.template",
                out_toml, out_sw, ppc_output_dir=output,
            )
            import tomllib
            generated = tomllib.loads(out_toml.read_text(encoding="utf-8"))
            self.assertEqual(generated["main"]["out_directory_path"], str(output.resolve()))


class Db16cycPatcherTests(unittest.TestCase):
    def test_patches_grouped_and_is_idempotent(self) -> None:
        sample = "switch (id) {\n    case PPC_INST_DB16CYC:\n    case PPC_INST_NOP:\n        break;\n}\n"
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "recompiler.cpp"
            p.write_text(sample, encoding="utf-8")
            s1 = patch_xenonrecomp_db16cyc.patch_file(p)
            self.assertNotEqual(s1, "already-patched")
            self.assertIn("__builtin_ia32_pause", p.read_text(encoding="utf-8"))
            s2 = patch_xenonrecomp_db16cyc.patch_file(p)
            self.assertEqual(s2, "already-patched")


class BullySoakTests(unittest.TestCase):
    def test_accepts_ten_minute_stable_yard_soak(self) -> None:
        lines = []
        for seconds in range(0, 601, 5):
            lines.append(f"Bully progress monitor alive: {seconds} seconds")
            lines.append("Bully memory: heap_live=1024 MiB overflow_heaps=2; heap report")
            lines.append("Bully descriptors: valid=1 open=42 limit=256 scanned=256")
        snapshots = check_bully_soak.parse_trace("\n".join(lines))
        self.assertEqual(len(snapshots), 121)
        self.assertEqual(check_bully_soak.validate(snapshots), [])

    def test_rejects_short_soak_and_heap_or_fd_growth(self) -> None:
        snapshots = [
            check_bully_soak.Snapshot(0, 1000, 1, 42, 256, 256),
            check_bully_soak.Snapshot(300, 4700, 70, 238, 256, 256),
        ]
        errors = check_bully_soak.validate(snapshots)
        self.assertTrue(any("requires at least 600s" in item for item in errors))
        self.assertTrue(any("peak heap_live" in item for item in errors))
        self.assertTrue(any("peak overflow_heaps" in item for item in errors))
        self.assertTrue(any("peak open_fds" in item for item in errors))

    def test_rejects_elapsed_clock_rollback(self) -> None:
        with self.assertRaises(ValueError):
            check_bully_soak.parse_trace(
                "Bully progress monitor alive: 120 seconds\n"
                "Bully progress monitor alive: 60 seconds"
            )

    def test_rejects_unavailable_descriptor_probe(self) -> None:
        trace = (
            "Bully progress monitor alive: 0 seconds\n"
            "Bully memory: heap_live=100 MiB overflow_heaps=1\n"
            "Bully descriptors: valid=0 open=0 limit=0 scanned=0"
        )
        with self.assertRaisesRegex(ValueError, "descriptor scan unavailable"):
            check_bully_soak.parse_trace(trace)


    def test_rejects_missing_telemetry_interval(self) -> None:
        snapshots = [
            check_bully_soak.Snapshot(0, 1000, 1, 42, 256, 256),
            check_bully_soak.Snapshot(30, 1000, 1, 42, 256, 256),
        ]
        errors = check_bully_soak.validate(snapshots, minimum_seconds=1)
        self.assertTrue(any("telemetry gap is 30s" in item for item in errors))

    def test_rejects_descriptor_limit_change_and_low_headroom(self) -> None:
        snapshots = [
            check_bully_soak.Snapshot(0, 1000, 1, 240, 256, 256),
            check_bully_soak.Snapshot(5, 1000, 1, 245, 250, 250),
        ]
        errors = check_bully_soak.validate(snapshots, minimum_seconds=1)
        self.assertTrue(any("soft limit changed" in item for item in errors))
        self.assertTrue(any("headroom" in item for item in errors))

    def test_rejects_incomplete_descriptor_scan(self) -> None:
        trace = (
            "Bully progress monitor alive: 0 seconds\\n"
            "Bully memory: heap_live=100 MiB overflow_heaps=1\\n"
            "Bully descriptors: valid=1 open=42 limit=8192 scanned=4096"
        )
        with self.assertRaisesRegex(ValueError, "incomplete descriptor scan"):
            check_bully_soak.parse_trace(trace)



    def test_rejects_duplicate_sample_timestamps(self) -> None:
        snapshot = check_bully_soak.Snapshot(5, 1000, 1, 42, 256, 256)
        errors = check_bully_soak.validate([snapshot, snapshot], minimum_seconds=1)
        self.assertTrue(any("not strictly increasing" in item for item in errors))


if __name__ == "__main__":
    unittest.main()
