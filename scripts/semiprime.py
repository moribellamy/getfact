"""Generate a balanced semiprime where each factor is about N bits."""

import random
import sys

from scripts.primes import rand_prime


def main():
    if len(sys.argv) != 2:
        print(f"Usage: {sys.argv[0]} <bits>", file=sys.stderr)
        sys.exit(1)

    bits = int(sys.argv[1])
    rng = random.SystemRandom()
    p = rand_prime(rng, bits)
    q = rand_prime(rng, bits)
    while q == p:
        q = rand_prime(rng, bits)
    lo, hi = sorted((p, q))
    n = lo * hi
    print(f"{n}: {lo} {hi}")


if __name__ == "__main__":
    main()
