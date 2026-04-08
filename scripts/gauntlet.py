"""Continuously invoke getfact on random inputs and verify correctness."""

import argparse
import math
import random
import sys
import time

from scripts.primes import is_prime
from scripts.utils import build_binary, run


def _verify(n, output):
    """Verify getfact output. Returns None on success, error string on failure."""
    line = output.strip()
    if ":" not in line:
        return f"unexpected output format: {line!r}"
    lhs, rhs = line.split(":", 1)
    if int(lhs) != n:
        return f"echoed number {lhs} != input {n}"
    if n <= 1:
        if rhs.strip():
            return f"expected no factors for {n}, got {rhs.strip()!r}"
        return None
    factors = [int(x) for x in rhs.split()]
    product = math.prod(factors)
    if product != n:
        return f"product of factors {factors} = {product} != {n}"
    for f in factors:
        if not is_prime(f):
            return f"factor {f} is not prime"
    return None


def main():
    parser = argparse.ArgumentParser(
        description="Continuously test getfact on random inputs <= 10^50.",
    )
    parser.add_argument(
        "-p",
        "--preset",
        choices=["debug", "release", "tsan"],
        default="release",
    )
    parser.add_argument(
        "-j",
        "--threads",
        type=int,
        default=None,
    )
    parser.add_argument(
        "-b",
        "--bits",
        default="40:170",
        help="Bit range as lo:hi (default: 40:170).",
    )
    args = parser.parse_args()

    lo_bits, hi_bits = (int(x) for x in args.bits.split(":"))

    try:
        binary = build_binary(args.preset)
    except Exception as e:
        print(e)
        sys.exit(1)

    cmd_extra = []
    if args.threads is not None:
        cmd_extra = ["-j", str(args.threads)]

    rng = random.SystemRandom()
    iteration = 0

    print(f"Gauntlet: {binary} (preset={args.preset})")
    print()

    try:
        while True:
            bits = rng.randint(lo_bits, hi_bits)
            n = rng.randint(1 << (bits - 1), (1 << bits) - 1)
            iteration += 1
            bits = n.bit_length()
            print(
                f"\033[2K[{iteration:<6}] {bits:>3}b n={n}",
                end="\r",
                flush=True,
            )

            stdout, stderr, rc = run(binary, *cmd_extra, str(n))

            if rc != 0:
                print(f"\nFAIL #{iteration}: n={n} rc={rc}")
                print(f"  stdout: {stdout.strip()}")
                print(f"  stderr: {stderr.strip()}")
                sys.exit(1)

            err = _verify(n, stdout)
            if err:
                print(f"\nFAIL #{iteration}: n={n}")
                print(f"  {err}")
                print(f"  output: {stdout.strip()}")
                sys.exit(1)

    except KeyboardInterrupt:
        print(f"\n\n{iteration} iterations passed.")


if __name__ == "__main__":
    main()
