#!/usr/bin/env python3
"""
Turn Geiger-counter pulse intervals into random bits / bytes / strings.

Method (the conservative, easy-to-justify one):
  Take non-overlapping pairs of consecutive inter-arrival intervals (T1, T2).
  Emit 1 if T1 < T2, 0 if T1 > T2, discard the pair if T1 == T2.
  The comparison sense is alternated for successive bits to cancel small
  systematic drifts. Each interval is used in exactly one comparison, so
  adjacent output bits do not share an input interval.

  If the intervals are iid (the Poisson-process idealisation), each emitted
  bit is exactly fair regardless of the count rate. That is the whole point:
  you do not need to know lambda, the median interval, or the detector
  efficiency.

Optional conditioning:
  --condition sha256 collects raw comparison bits and hashes them down to
  256 bits. Hashing concentrates entropy; it does not create entropy.
  Collecting 512 raw bits for a 256-bit output gives a 2x margin.

Examples:
  # Tonight, no hardware: simulate a 20 CPM background source
  python3 geiger_trng.py --simulate-cpm 20 --bits 64

  # From a CSV saved from the MCU serial output
  python3 geiger_trng.py --csv pulses.csv --bits 512 --condition sha256

  # Live from the MCU over USB serial (needs: pip install pyserial)
  python3 geiger_trng.py --port COM3 --bits 512 --condition sha256 --save-csv pulses.csv
  python3 geiger_trng.py --port /dev/ttyUSB0 --bits 128

CSV format expected (extra columns are ignored):
  seq,timestamp_us,interval_us
Rows with interval_us = 0 (the first pulse) are skipped. A plain
one-interval-per-line file also works if the header names the column
interval_us, interval_ms, or interval_s.
"""

from __future__ import annotations

import argparse
import base64
import csv
import hashlib
import math
import random
import statistics
import sys
import time
from typing import Iterable, Iterator, List, Optional, Sequence


# --------------------------------------------------------------------------
# Bit extraction
# --------------------------------------------------------------------------

def intervals_to_bits(intervals_us: Sequence[float]) -> List[int]:
    """Non-overlapping interval-pair comparison -> fair bits (iid assumption)."""
    bits: List[int] = []
    usable = [t for t in intervals_us if t and t > 0]
    flip = False
    for i in range(0, len(usable) - 1, 2):
        t1, t2 = usable[i], usable[i + 1]
        if t1 == t2:
            continue
        bit = 1 if t1 < t2 else 0
        if flip:
            bit ^= 1
        flip = not flip
        bits.append(bit)
    return bits


def bits_to_bytes(bits: Sequence[int]) -> bytes:
    """Pack bits MSB-first; the final partial byte is zero-padded on the right."""
    out = bytearray()
    for i in range(0, len(bits), 8):
        chunk = bits[i : i + 8]
        value = 0
        for b in chunk:
            value = (value << 1) | b
        value <<= 8 - len(chunk)
        out.append(value)
    return bytes(out)


def condition_sha256(bits: Sequence[int]) -> bytes:
    """Hash the raw bit string (as packed bytes + bit length) to 32 bytes."""
    packed = bits_to_bytes(bits)
    return hashlib.sha256(b"geiger-trng-v1:" + str(len(bits)).encode() + b":" + packed).digest()


def bytes_to_password(data: bytes, length: int) -> str:
    """Map bytes to an unambiguous alphanumeric string via rejection sampling.

    If `data` does not contain enough usable bytes, the result is shorter
    than `length`; the caller reports that instead of silently recycling.
    """
    alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789"  # 57 chars
    limit = 256 - (256 % len(alphabet))
    chars = []
    for byte in data:
        if byte >= limit:
            continue
        chars.append(alphabet[byte % len(alphabet)])
        if len(chars) >= length:
            break
    return "".join(chars)


# --------------------------------------------------------------------------
# Input sources
# --------------------------------------------------------------------------

def read_csv_intervals(path: str) -> List[float]:
    intervals: List[float] = []
    with open(path, newline="", encoding="utf-8-sig") as fh:
        rows = [line for line in fh if line.strip() and not line.lstrip().startswith("#")]
    if not rows:
        return intervals
    reader = csv.DictReader(rows)
    if reader.fieldnames is None:
        return intervals
    fields = {name.strip().lower(): name for name in reader.fieldnames if name}
    column = None
    scale = 1.0
    for candidate, factor in (("interval_us", 1.0), ("interval_ms", 1_000.0), ("interval_s", 1_000_000.0)):
        if candidate in fields:
            column = fields[candidate]
            scale = factor
            break
    if column is None:
        raise SystemExit(
            f"No interval column found in {path}. Expected one of: "
            "interval_us, interval_ms, interval_s. "
            f"Got columns: {reader.fieldnames}"
        )
    for row in reader:
        raw = (row.get(column) or "").strip()
        if not raw:
            continue
        try:
            value = float(raw) * scale
        except ValueError:
            continue
        if value > 0:
            intervals.append(value)
    return intervals


def simulate_intervals(cpm: float, count: int, seed: Optional[int] = None) -> List[float]:
    """Exponential inter-arrival times for a Poisson process at `cpm` counts/min."""
    rng = random.Random(seed)
    rate_per_us = cpm / 60.0 / 1_000_000.0
    return [rng.expovariate(rate_per_us) for _ in range(count)]


def serial_intervals(port: str, baud: int, save_csv: Optional[str]) -> Iterator[float]:
    try:
        import serial  # type: ignore
    except ImportError:
        raise SystemExit("pyserial is not installed. Run: pip install pyserial")

    out_fh = open(save_csv, "w", encoding="utf-8", newline="") if save_csv else None
    try:
        with serial.Serial(port, baud, timeout=1) as ser:
            print(f"Listening on {port} at {baud} baud. Ctrl+C to stop early.", file=sys.stderr)
            while True:
                line = ser.readline().decode("utf-8", errors="replace").strip()
                if not line:
                    continue
                if out_fh:
                    out_fh.write(line + "\n")
                    out_fh.flush()
                if line.startswith("#") or line.startswith("seq,"):
                    print(line, file=sys.stderr)
                    continue
                parts = line.split(",")
                if len(parts) >= 3:
                    try:
                        interval = float(parts[2])
                    except ValueError:
                        continue
                    if interval > 0:
                        yield interval
    finally:
        if out_fh:
            out_fh.close()


# --------------------------------------------------------------------------
# Reporting
# --------------------------------------------------------------------------

def report(intervals_us: Sequence[float], bits: Sequence[int]) -> None:
    if intervals_us:
        seconds = [t / 1e6 for t in intervals_us]
        mean = statistics.fmean(seconds)
        stdev = statistics.pstdev(seconds) if len(seconds) > 1 else 0.0
        cpm = 60.0 / mean if mean > 0 else float("inf")
        print(f"intervals collected : {len(intervals_us)}")
        print(f"mean interval       : {mean:.3f} s  (~{cpm:.1f} CPM)")
        print(f"std of intervals    : {stdev:.3f} s  (exponential ideal: std == mean)")
        print(f"min / max interval  : {min(seconds)*1000:.1f} ms / {max(seconds):.1f} s")
    if bits:
        ones = sum(bits)
        print(f"raw bits            : {len(bits)}  (ones={ones}, zeros={len(bits)-ones}, "
              f"ones fraction={ones/len(bits):.3f})")
        # Rough rate estimate: one bit per two intervals.
        if intervals_us:
            mean_s = statistics.fmean([t / 1e6 for t in intervals_us])
            print(f"approx. bit rate    : {30.0/mean_s:.1f} bits/min")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--csv", help="CSV file with an interval_us column")
    source.add_argument("--port", help="Serial port of the MCU, e.g. COM3 or /dev/ttyUSB0")
    source.add_argument("--simulate-cpm", type=float, help="Simulate a Poisson source at this CPM (no hardware)")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--bits", type=int, default=256, help="Raw comparison bits to collect (default 256)")
    parser.add_argument("--condition", choices=["none", "sha256"], default="none",
                        help="sha256: hash raw bits down to a 256-bit output")
    parser.add_argument("--password-length", type=int, default=20)
    parser.add_argument("--save-csv", help="With --port: also save the raw serial CSV here")
    parser.add_argument("--seed", type=int, default=None, help="Simulation only: fixed seed for reproducibility")
    args = parser.parse_args()

    if args.bits <= 0:
        parser.error("--bits must be positive")

    intervals: List[float] = []
    needed_intervals = args.bits * 2 + 2

    if args.csv:
        intervals = read_csv_intervals(args.csv)
    elif args.simulate_cpm:
        intervals = simulate_intervals(args.simulate_cpm, needed_intervals, seed=args.seed)
        print(f"[simulation] Poisson source at {args.simulate_cpm:g} CPM — not real entropy.",
              file=sys.stderr)
    else:  # serial
        started = time.time()
        try:
            for interval in serial_intervals(args.port, args.baud, args.save_csv):
                intervals.append(interval)
                got_bits = len(intervals_to_bits(intervals))
                elapsed = time.time() - started
                print(f"\rintervals={len(intervals)} bits={got_bits}/{args.bits} "
                      f"elapsed={elapsed:.0f}s", end="", file=sys.stderr, flush=True)
                if got_bits >= args.bits:
                    break
        except KeyboardInterrupt:
            print("\nStopped early.", file=sys.stderr)
        print(file=sys.stderr)

    bits = intervals_to_bits(intervals)[: args.bits]
    report(intervals, bits)

    if len(bits) < args.bits:
        print(f"\nNot enough data: got {len(bits)} bits, wanted {args.bits}. "
              f"Need about {needed_intervals} intervals total.", file=sys.stderr)
        if not bits:
            return 1

    if args.condition == "sha256":
        digest = condition_sha256(bits)
        print(f"\nconditioned output  : {len(digest)*8} bits (SHA-256 of {len(bits)} raw bits)")
        print(f"hex                 : {digest.hex()}")
        print(f"base64              : {base64.b64encode(digest).decode()}")
        password = bytes_to_password(digest, args.password_length)
        print(f"password ({len(password)} chars) : {password}")
        if len(bits) < 512:
            print("note: for a 256-bit claim, collect >=512 raw bits (2x margin).",
                  file=sys.stderr)
    else:
        packed = bits_to_bytes(bits)
        print(f"\nraw bit string      : {''.join(str(b) for b in bits)}")
        print(f"hex                 : {packed.hex()}")
        print(f"base64              : {base64.b64encode(packed).decode()}")
        password = bytes_to_password(packed, args.password_length)
        print(f"password ({len(password)} chars) : {password}")

    print("\nReminder: anyone holding the raw interval CSV can reproduce this output. "
          "For a real secret, do not keep the raw log.", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
