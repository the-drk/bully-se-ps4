#!/usr/bin/env python3
"""Validate a Bully PS4 yard-soak boot trace without requiring game assets."""
from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path

ALIVE = re.compile(r"progress monitor alive:\s*(\d+)\s+seconds", re.I)
MEMORY = re.compile(r"memory:\s*heap_live=(\d+)\s*MiB\s+overflow_heaps=(\d+)", re.I)


@dataclass(frozen=True)
class Snapshot:
    seconds: int
    heap_mib: int
    overflow_heaps: int


def parse_trace(text: str) -> list[Snapshot]:
    """Pair each memory report with the latest elapsed-time heartbeat."""
    elapsed: int | None = None
    snapshots: list[Snapshot] = []
    for line in text.splitlines():
        alive = ALIVE.search(line)
        if alive:
            value = int(alive.group(1))
            if elapsed is not None and value < elapsed:
                raise ValueError(f"elapsed-time heartbeat moved backwards: {elapsed} -> {value}")
            elapsed = value
            continue
        memory = MEMORY.search(line)
        if memory and elapsed is not None:
            snapshots.append(Snapshot(elapsed, int(memory.group(1)), int(memory.group(2))))
    return snapshots


def validate(snapshots: list[Snapshot], minimum_seconds: int = 600,
             max_heap_mib: int = 4608, max_overflow_heaps: int = 64) -> list[str]:
    errors: list[str] = []
    if len(snapshots) < 2:
        return ["fewer than two paired memory snapshots; check that boot-trace.log contains progress and memory reports"]
    if snapshots[-1].seconds - snapshots[0].seconds < minimum_seconds:
        errors.append(
            f"soak span is {snapshots[-1].seconds - snapshots[0].seconds}s; "
            f"requires at least {minimum_seconds}s"
        )
    previous = -1
    for item in snapshots:
        if item.seconds < previous:
            errors.append(f"memory snapshot time moved backwards at {item.seconds}s")
            break
        previous = item.seconds
    peak_heap = max(item.heap_mib for item in snapshots)
    peak_overflow = max(item.overflow_heaps for item in snapshots)
    if peak_heap > max_heap_mib:
        errors.append(f"peak heap_live {peak_heap} MiB exceeds limit {max_heap_mib} MiB")
    if peak_overflow > max_overflow_heaps:
        errors.append(f"peak overflow_heaps {peak_overflow} exceeds limit {max_overflow_heaps}")
    if not errors:
        print(
            f"PASS: {len(snapshots)} memory snapshots over "
            f"{snapshots[-1].seconds - snapshots[0].seconds}s; "
            f"peak heap_live={peak_heap} MiB, peak overflow_heaps={peak_overflow}"
        )
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path, help="PS4 boot-trace.log")
    parser.add_argument("--minimum-seconds", type=int, default=600)
    parser.add_argument("--max-heap-mib", type=int, default=4608)
    parser.add_argument("--max-overflow-heaps", type=int, default=64)
    args = parser.parse_args(argv)
    try:
        snapshots = parse_trace(args.trace.read_text(encoding="utf-8", errors="replace"))
        errors = validate(snapshots, args.minimum_seconds, args.max_heap_mib, args.max_overflow_heaps)
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2
    for error in errors:
        print(f"FAIL: {error}", file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
