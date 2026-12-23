#!/usr/bin/env python3
"""Validate Bully PS4 yard-soak memory and file-descriptor telemetry."""
from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path

ALIVE = re.compile(r"progress monitor alive:\s*(\d+)\s+seconds", re.I)
MEMORY = re.compile(r"memory:\s*heap_live=(\d+)\s*MiB\s+overflow_heaps=(\d+)", re.I)
DESCRIPTORS = re.compile(r"descriptors:\s*valid=(\d+)\s+open=(\d+)\s+limit=(\d+)\s+scanned=(\d+)", re.I)
MAX_DESCRIPTOR_SCAN = 4096


@dataclass(frozen=True)
class Snapshot:
    seconds: int
    heap_mib: int
    overflow_heaps: int
    open_fds: int
    fd_limit: int
    scanned_fds: int = 0


def parse_trace(text: str) -> list[Snapshot]:
    """Pair memory and descriptor reports with the latest elapsed heartbeat."""
    elapsed: int | None = None
    memory: tuple[int, int] | None = None
    snapshots: list[Snapshot] = []
    for line in text.splitlines():
        alive = ALIVE.search(line)
        if alive:
            value = int(alive.group(1))
            if elapsed is not None and value < elapsed:
                raise ValueError(f"elapsed-time heartbeat moved backwards: {elapsed} -> {value}")
            elapsed = value
            memory = None
            continue
        mem = MEMORY.search(line)
        if mem and elapsed is not None:
            memory = (int(mem.group(1)), int(mem.group(2)))
            continue
        fds = DESCRIPTORS.search(line)
        if fds and elapsed is not None and memory is not None:
            valid, opened, limit, scanned = map(int, fds.groups())
            if valid != 1:
                raise ValueError(f"descriptor scan unavailable at {elapsed}s (getrlimit failed)")
            if opened > scanned or scanned > limit:
                raise ValueError(
                    f"invalid descriptor sample at {elapsed}s: open={opened}, scanned={scanned}, limit={limit}"
                )
            expected_scan = min(limit, MAX_DESCRIPTOR_SCAN)
            if scanned != expected_scan:
                raise ValueError(
                    f"incomplete descriptor scan at {elapsed}s: scanned={scanned}, expected={expected_scan}"
                )
            snapshots.append(Snapshot(elapsed, memory[0], memory[1], opened, limit, scanned))
            memory = None
    return snapshots


def validate(snapshots: list[Snapshot], minimum_seconds: int = 600,
             max_heap_mib: int = 4608, max_overflow_heaps: int = 64,
             max_open_fds: int = 220, max_sample_gap: int = 15) -> list[str]:
    errors: list[str] = []
    if len(snapshots) < 2:
        return ["fewer than two paired memory/descriptor snapshots; check boot-trace.log telemetry"]
    span = snapshots[-1].seconds - snapshots[0].seconds
    if span < minimum_seconds:
        errors.append(f"soak span is {span}s; requires at least {minimum_seconds}s")

    previous = snapshots[0].seconds
    first_limit = snapshots[0].fd_limit
    for item in snapshots:
        if item.seconds <= previous and item is not snapshots[0]:
            errors.append(f"snapshot time is not strictly increasing at {item.seconds}s")
            break
        if item is not snapshots[0] and item.seconds - previous > max_sample_gap:
            errors.append(
                f"telemetry gap is {item.seconds - previous}s before {item.seconds}s; "
                f"maximum allowed is {max_sample_gap}s"
            )
        if item.fd_limit != first_limit:
            errors.append(
                f"descriptor soft limit changed during soak: {first_limit} -> {item.fd_limit} at {item.seconds}s"
            )
        if item.scanned_fds != min(item.fd_limit, MAX_DESCRIPTOR_SCAN):
            errors.append(
                f"descriptor scan incomplete at {item.seconds}s: "
                f"scanned={item.scanned_fds}, limit={item.fd_limit}"
            )
        previous = item.seconds

    peak_heap = max(item.heap_mib for item in snapshots)
    peak_overflow = max(item.overflow_heaps for item in snapshots)
    peak_fds = max(item.open_fds for item in snapshots)
    min_headroom = min(item.fd_limit - item.open_fds for item in snapshots)
    if peak_heap > max_heap_mib:
        errors.append(f"peak heap_live {peak_heap} MiB exceeds limit {max_heap_mib} MiB")
    if peak_overflow > max_overflow_heaps:
        errors.append(f"peak overflow_heaps {peak_overflow} exceeds limit {max_overflow_heaps}")
    if peak_fds > max_open_fds:
        errors.append(f"peak open_fds {peak_fds} exceeds safety limit {max_open_fds}")
    if min_headroom < 16:
        errors.append(f"minimum descriptor headroom is {min_headroom}; requires at least 16")

    if not errors:
        print(
            f"PASS: {len(snapshots)} snapshots over {span}s; peak heap_live={peak_heap} MiB, "
            f"overflow_heaps={peak_overflow}, open_fds={peak_fds}, fd_headroom={min_headroom}"
        )
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path, help="PS4 boot-trace.log")
    parser.add_argument("--minimum-seconds", type=int, default=600)
    parser.add_argument("--max-heap-mib", type=int, default=4608)
    parser.add_argument("--max-overflow-heaps", type=int, default=64)
    parser.add_argument("--max-open-fds", type=int, default=220)
    parser.add_argument("--max-sample-gap", type=int, default=15)
    args = parser.parse_args(argv)
    if min(args.minimum_seconds, args.max_heap_mib, args.max_overflow_heaps,
           args.max_open_fds, args.max_sample_gap) <= 0:
        parser.error("all limits must be positive")
    try:
        snapshots = parse_trace(args.trace.read_text(encoding="utf-8", errors="replace"))
        errors = validate(snapshots, args.minimum_seconds, args.max_heap_mib,
                          args.max_overflow_heaps, args.max_open_fds, args.max_sample_gap)
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2
    for error in errors:
        print(f"FAIL: {error}", file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
