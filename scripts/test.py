import argparse
import json
import random
import statistics
import subprocess
import sys
import textwrap
import time
from dataclasses import dataclass
from typing import List

from tabulate import tabulate

from scripts.primes import rand_prime
from scripts.utils import build_binary, run


@dataclass
class TestCase:
    n: int
    factors: list  # prime factors with multiplicity, ascending
    comment: str


def _factor_unknown(cases):
    """Fill in .factors via one `factor` subprocess for cases where it's None."""
    todo = [c for c in cases if c.factors is None]
    if not todo:
        return
    result = subprocess.run(
        ["factor", "--"] + [str(c.n) for c in todo],
        capture_output=True,
        text=True,
        check=True,
    )
    for c, line in zip(todo, result.stdout.strip().split("\n")):
        rhs = line.split(":", 1)[1]
        c.factors = [int(x) for x in rhs.split()]


def difficult_test_numbers() -> List[TestCase]:
    """Hand-picked cases likely to trip up the current implementation.

    Deterministic via a seeded Mersenne Twister (stable across Python versions).
    """
    rng = random.Random(0xC0FFEE)
    cases: List[TestCase] = []

    # 1. Tiny / edge inputs. 0, 1, 2 hit the fast path. Small primes and
    #    prime powers exercise the trial-division inner loop.
    for n in (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13):
        cases.append(TestCase(n, None, "Tiny input: fast-path sanity sweep"))
    for k in range(1, 40):
        cases.append(
            TestCase(
                2**k,
                [2] * k,
                f"Pure power of two (2^{k}): trial-division peel only",
            )
        )
    for k in range(1, 25):
        cases.append(
            TestCase(
                3**k,
                [3] * k,
                f"Pure power of three (3^{k}): trial-division peel only",
            )
        )
    cases.append(
        TestCase(
            2**20 * 3**10 * 5**5 * 7**3,
            [2] * 20 + [3] * 10 + [5] * 5 + [7] * 3,
            "Highly composite: multiple small primes stripped sequentially",
        )
    )

    # 2. POLLARD_RHO_THRESHOLD_BITS = 40. Values straddling the dispatcher
    #    cutoff catch off-by-one errors in the bits <= threshold test.
    for b in (39, 40, 41):
        for delta, sign in ((-1, "-"), (0, ""), (1, "+")):
            cases.append(
                TestCase(
                    (1 << b) + delta,
                    None,
                    f"40-bit dispatcher boundary: 2^{b}{sign}{abs(delta) or ''}",
                )
            )

    # 3. Values above unsigned-long range. pollard_rho is mpz-only, so there
    #    is no backend switch at 64 bits, but these catch any accidental
    #    mpz_get_ui / mpz_set_ui truncation and exercise SMALL_PRIMES peel
    #    + mpz rho with multi-limb operands.
    for b in (63, 64, 65):
        for delta, sign in ((-1, "-"), (0, ""), (1, "+")):
            cases.append(
                TestCase(
                    (1 << b) + delta,
                    None,
                    f"Multi-limb sanity: 2^{b}{sign}{abs(delta) or ''}",
                )
            )

    # 4. Large primes in the rho range. Rho must fail every cycle and fall
    #    through to the primality test.
    for bits in (41, 50, 60, 64, 80, 120):
        p = rand_prime(rng, bits)
        cases.append(
            TestCase(
                p,
                [p],
                f"Random {bits}-bit prime: rho fails, primality test succeeds",
            )
        )

    # 5. Prime squares. Rho's |x - y| converges to the same factor and gcd
    #    hits n more often — retry path gets exercised.
    for bits in (21, 25, 30, 35, 40, 50):
        p = rand_prime(rng, bits)
        cases.append(
            TestCase(
                p * p,
                [p, p],
                f"Prime square ({bits}-bit)^2: rho cycle collapse, retry path",
            )
        )

    # 6. Prime powers p^k with k > 2. Splitting produces a composite
    #    cofactor that must be requeued.
    for bits, k in [(15, 3), (20, 3), (15, 4), (25, 3)]:
        p = rand_prime(rng, bits)
        cases.append(
            TestCase(
                p**k,
                [p] * k,
                f"Prime power ({bits}-bit)^{k}: repeated re-splitting of same factor",
            )
        )

    # 7. Balanced semiprimes across the rho range. Cost scales with the
    #    smaller factor — the main rho stress test.
    schedule = [(22, 3), (26, 3), (30, 2), (34, 2), (40, 1)]
    for bits, count in schedule:
        for _ in range(count):
            p = rand_prime(rng, bits)
            q = rand_prime(rng, bits)
            while q == p:
                q = rand_prime(rng, bits)
            lo, hi = sorted((p, q))
            cases.append(
                TestCase(
                    lo * hi,
                    [lo, hi],
                    f"Balanced semiprime ({bits}-bit × {bits}-bit): rho stress test",
                )
            )

    # 8. Unbalanced semiprimes. Small factor is above SMALL_PRIMES (max 997,
    #    ~10 bits), so rho must find it; once split, the large cofactor goes
    #    straight to the primality test.
    for small_bits, big_bits in [(12, 50), (14, 70), (18, 90), (20, 110)]:
        p = rand_prime(rng, small_bits)
        q = rand_prime(rng, big_bits)
        lo, hi = sorted((p, q))
        cases.append(
            TestCase(
                lo * hi,
                [lo, hi],
                f"Unbalanced semiprime ({small_bits}-bit × {big_bits}-bit): "
                "rho finds small factor fast, big cofactor is prime",
            )
        )

    # 9. 3- and 4-prime composites. After rho finds one factor, both halves
    #    land back on the stack and recurse.
    for _ in range(3):
        p = rand_prime(rng, 20)
        q = rand_prime(rng, 28)
        r = rand_prime(rng, 36)
        fs = sorted((p, q, r))
        cases.append(
            TestCase(
                fs[0] * fs[1] * fs[2],
                fs,
                "3-prime composite: stack-based re-splitting",
            )
        )
    for _ in range(2):
        primes = sorted(rand_prime(rng, b) for b in (18, 22, 26, 30))
        n = 1
        for x in primes:
            n *= x
        cases.append(
            TestCase(
                n,
                list(primes),
                "4-prime composite: multiple splits requeued",
            )
        )

    # 10. Large mpz inputs (> 128 bits). Multi-limb GMP arithmetic where
    #     per-iteration rho cost scales with the operand's limb count.
    for small_bits, big_bits in [(40, 120), (45, 125), (50, 130)]:
        p = rand_prime(rng, small_bits)
        q = rand_prime(rng, big_bits)
        lo, hi = sorted((p, q))
        cases.append(
            TestCase(
                lo * hi,
                [lo, hi],
                f"Large mpz semiprime ({small_bits}-bit × {big_bits}-bit): "
                "multi-limb GMP, per-iter cost scales with limbs",
            )
        )

    # 11. Extra cases, constrained to largest prime factor <= 50 bits.

    # Balanced semiprime pushed to the 50-bit ceiling: both factors maximal.
    for _ in range(2):
        p = rand_prime(rng, 50)
        q = rand_prime(rng, 50)
        while q == p:
            q = rand_prime(rng, 50)
        lo, hi = sorted((p, q))
        cases.append(
            TestCase(
                lo * hi,
                [lo, hi],
                "Balanced semiprime (50-bit × 50-bit): rho at the 50-bit cap",
            )
        )

    # Perfect powers with 50-bit base: exercises the perfect-power shortcut
    # in pollard_rho.cc (p^k is detected before any rho iteration).
    for k in (2, 3, 4):
        p = rand_prime(rng, 50)
        cases.append(
            TestCase(
                p**k,
                [p] * k,
                f"Prime power (50-bit)^{k}: perfect-power shortcut",
            )
        )

    # 5-prime composite: deeper stack recursion, all factors <= 50 bits.
    primes = sorted(rand_prime(rng, b) for b in (22, 28, 34, 42, 50))
    n = 1
    for x in primes:
        n *= x
    cases.append(
        TestCase(
            n,
            list(primes),
            "5-prime composite (all <= 50-bit): deep stack recursion",
        )
    )

    # Unbalanced semiprime with big factor exactly at 50 bits.
    for small_bits in (14, 20, 28):
        p = rand_prime(rng, small_bits)
        q = rand_prime(rng, 50)
        lo, hi = sorted((p, q))
        cases.append(
            TestCase(
                lo * hi,
                [lo, hi],
                f"Unbalanced semiprime ({small_bits}-bit × 50-bit): "
                "rho finds small factor, 50-bit cofactor is prime",
            )
        )

    _factor_unknown(cases)
    return cases


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--easy",
        action="store_true",
        help="Values 1..100.",
    )
    parser.add_argument(
        "--rho_easy",
        action="store_true",
        help="1000 consecutive values in the rho range (> 2^40) that should "
        "mostly be easy to factor.",
    )
    parser.add_argument(
        "--difficult",
        action="store_true",
        help="Hand-picked cases from difficult_test_numbers().",
    )
    parser.add_argument(
        "--all",
        action="store_true",
        help="Shortcut: enables all named ranges.",
    )
    parser.add_argument(
        "--emit",
        action="store_true",
        help="Print difficult_test_numbers() as a table and exit.",
    )
    parser.add_argument(
        "-j",
        "--threads",
        type=int,
        default=None,
        help="Number of threads to pass to getfact (-j). 0 = auto.",
    )
    args = parser.parse_args()

    if args.emit:

        def _exp_form(factors):
            parts = []
            i = 0
            while i < len(factors):
                j = i
                while j < len(factors) and factors[j] == factors[i]:
                    j += 1
                e = j - i
                parts.append(f"{factors[i]}^{e}" if e > 1 else str(factors[i]))
                i = j
            return " ".join(parts)

        cases = difficult_test_numbers()
        rows = [
            [c.n, _exp_form(c.factors), textwrap.fill(c.comment, width=40)]
            for c in cases
        ]
        print(
            tabulate(
                rows,
                headers=["n", "factors", "comment"],
                tablefmt="github",
            )
        )
        return

    if args.all:
        args.easy = True
        args.rho_easy = True
        args.difficult = True

    # Build
    try:
        binary = build_binary("release")
    except Exception as e:
        print(e)
        sys.exit(1)
    binary_extra_args = []
    if args.threads is not None:
        binary_extra_args = ["-j", str(args.threads)]
    failed_numbers = []
    perf_entries = []
    col = 0

    test_numbers = []
    if args.easy:
        test_numbers.extend(range(1, 101))
    if args.rho_easy:
        base = (1 << 41) | 1
        test_numbers.append(
            84367362297963201524168526817540726608520
        )  # correctness regression
        test_numbers.extend(range(base, base + 1000))
    if args.difficult:
        test_numbers.extend(c.n for c in difficult_test_numbers())
    if not test_numbers:
        parser.error("no range flags given (see --help)")

    bench_start = time.perf_counter()
    for n in test_numbers:
        t0 = time.perf_counter()
        expected, expected_err, expected_rc = run("factor", str(n))
        t1 = time.perf_counter()
        actual, actual_err, actual_rc = run(binary, *binary_extra_args, str(n))
        t2 = time.perf_counter()

        factor_time = t1 - t0
        binary_time = t2 - t1

        failed = (
            expected_rc != 0 or actual_rc != 0 or expected.strip() != actual.strip()
        )

        if failed:
            failed_numbers.append(n)
            print(f"\nFAIL {n}:")
            print(f"  expected (rc={expected_rc}): {expected.strip()}")
            print(f"  actual   (rc={actual_rc}): {actual.strip()}")
            if expected_err.strip():
                print(f"  expected stderr: {expected_err.strip()}")
            if actual_err.strip():
                print(f"  actual stderr: {actual_err.strip()}")
        perf_entries.append(
            {
                "binary": "factor",
                "input": str(n),
                "time_ms": round(factor_time * 1000, 3),
            }
        )
        perf_entries.append(
            {
                "binary": binary,
                "input": str(n),
                "time_ms": round(binary_time * 1000, 3),
            }
        )

        print("x" if failed else ".", end="", flush=True)
        col += 1
        if col == 80:
            print()
            col = 0

    if col:
        print()

    total_time = time.perf_counter() - bench_start
    print(f"\nTotal benchmark time: {total_time:.3f}s")

    # Per-binary statistical summaries.
    factor_times = [e["time_ms"] for e in perf_entries if e["binary"] == "factor"]
    binary_times = [e["time_ms"] for e in perf_entries if e["binary"] == binary]
    summary_rows = []
    for name, times in [("factor", factor_times), ("getfact", binary_times)]:
        q = statistics.quantiles(times, n=10)
        summary_rows.append(
            [
                name,
                statistics.mean(times),
                q[0],
                statistics.median(times),
                q[8],
            ]
        )
    print()
    print(
        tabulate(
            summary_rows,
            headers=["binary", "avg ms", "p10 ms", "p50 ms", "p90 ms"],
            floatfmt=".3f",
            tablefmt="github",
        )
    )

    # Top 5 inputs with largest absolute time difference.
    factor_by_input = {
        e["input"]: e["time_ms"] for e in perf_entries if e["binary"] == "factor"
    }
    binary_by_input = {
        e["input"]: e["time_ms"] for e in perf_entries if e["binary"] == binary
    }
    diffs = sorted(
        (
            (
                inp,
                factor_by_input[inp],
                binary_by_input[inp],
                binary_by_input[inp] - factor_by_input[inp],
            )
            for inp in factor_by_input
        ),
        key=lambda x: abs(x[3]),
        reverse=True,
    )
    print("\nTop 5 most different inputs:")
    print(
        tabulate(
            diffs[:5],
            headers=["input", "factor ms", "getfact ms", "delta ms"],
            floatfmt=(".0f", ".3f", ".3f", "+.3f"),
            tablefmt="github",
        )
    )

    with open("build/perf.json", "w") as f:
        json.dump(perf_entries, f, indent=2)
        f.write("\n")
    print(f"Wrote {len(perf_entries)} perf entries to build/perf.json")

    if failed_numbers:
        print(f"\n{len(failed_numbers)} failure(s): {failed_numbers}")
        sys.exit(1)
    else:
        print("\nAll tests passed")
