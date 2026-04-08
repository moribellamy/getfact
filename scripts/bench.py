import argparse
import io
import os
import os.path
import random
import subprocess
import sys
import time

PRESETS = {
    "debug": "build/debug/getfact",
    "release": "build/release/getfact",
    "tsan": "build/tsan/getfact",
}

from scripts.utils import build_binary

FACTOR_THRESHOLD_SECS = 10.0


class _Tee(io.TextIOBase):
    def __init__(self, *streams):
        self._streams = streams

    def write(self, data):
        for s in self._streams:
            s.write(data)
            s.flush()
        return len(data)

    def flush(self):
        for s in self._streams:
            s.flush()


def _random_n(digits):
    lo = 10 ** (digits - 1)
    hi = 10**digits - 1
    return random.randint(lo, hi)


def _timed_run(cmd):
    t0 = time.perf_counter()
    result = subprocess.run(cmd, capture_output=True, text=True)
    elapsed = time.perf_counter() - t0
    return result.stdout.strip(), result.returncode, elapsed


def main():
    parser = argparse.ArgumentParser(
        description="Continuously benchmark getfact against factor on increasing digit lengths.",
    )
    parser.add_argument(
        "--preset",
        choices=list(PRESETS),
        default="release",
        help="Which build preset binary to benchmark (default: release).",
    )
    parser.add_argument(
        "--start-digits",
        type=int,
        default=10,
        help="Initial number of decimal digits (default: 10).",
    )
    parser.add_argument(
        "-j",
        "--threads",
        type=int,
        default=1,
        help="Number of threads to pass to getfact (default: 1).",
    )
    args = parser.parse_args()

    binary = PRESETS[args.preset]

    os.makedirs("build", exist_ok=True)
    log_file = open("build/bench.txt", "w")
    sys.stdout = _Tee(sys.stdout, log_file)

    try:
        build_binary(args.preset)
    except Exception as e:
        print(e)
        sys.exit(1)
    print()

    binary_cmd = [binary, "-j", str(args.threads)]
    digits = args.start_digits

    print(f"Benchmarking {binary} against factor")
    print(f"Starting at {digits} digits; threshold {FACTOR_THRESHOLD_SECS}s")
    print()

    iteration = 0
    while True:
        n = _random_n(digits)
        iteration += 1
        bits = n.bit_length()

        prefix = f"[{iteration:<4}] {bits:>3}b | n={str(n):<58} | "
        print(prefix, end="", flush=True)

        factor_out, factor_rc, factor_time = _timed_run(["factor", str(n)])
        binary_out, binary_rc, binary_time = _timed_run(binary_cmd + [str(n)])

        match = factor_out == binary_out and factor_rc == 0 and binary_rc == 0
        status = "OK" if match else "MISMATCH"
        print(
            f"factor={factor_time:.5f}s  {os.path.basename(binary)}={binary_time:.5f}s | "
            f"{status}"
        )

        if factor_time < FACTOR_THRESHOLD_SECS:
            digits += 1
        else:
            digits = max(1, digits - 1)
