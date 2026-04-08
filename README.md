A multithreaded integer factorization tool. Outputs prime factors in
GNU `factor` format.

```
$ getfact 360 23 444
360: 2 2 2 3 3 5
23: 23
444: 2 2 3 37
```

## How it works

getfact uses a three-stage pipeline, switching algorithms based on the
size of the number being factored.

### Stage 1: Trial division (up to 40 bits)

Numbers up to ~10^12 are factored with 64-bit trial division using a
mod-30 wheel. The wheel skips multiples of 2, 3, and 5, eliminating
75% of candidate divisors. A single x86 `div` instruction produces
both quotient and remainder per step.

### Stage 2: Pollard's rho (above 40 bits)

Larger numbers use Pollard's rho with Brent cycle detection. Before
rho begins, the first 168 primes (up to 997) are peeled off via trial
division.

The rho loop batches 128 iterations of |x - y| products into a single
GCD, amortizing the cost of GMP's `mpz_gcd`. When a non-trivial factor
is found, both halves are pushed onto a work stack and factored
recursively.

A perfect-power check (`n = p^k?`) runs before rho to short-circuit
prime powers.

Two arithmetic backends handle the rho inner loop:

- **128-bit Montgomery multiplication** for numbers that fit in 128
  bits. Modular reduction is replaced with multiplies and shifts,
  avoiding any division in the hot loop. Conversion to/from Montgomery
  form uses precomputed constants (R mod n, R^2 mod n, -n^-1 mod 2^128).
- **GMP arbitrary precision** for numbers above 128 bits.

Primality is checked with 25 rounds of Miller-Rabin, which is
deterministic for numbers below ~3.3 x 10^24 and has error probability
below 4^-25 for larger inputs.

### Stage 3: Multithreaded work-stealing (optional)

With `-j N` (or the `GETFACT_THREADS` environment variable), multiple
threads race to factor each composite using independent random seeds.
The first thread to find a factor wins; siblings cancel via an atomic
flag and move on. When no fresh composites are available, idle threads
join the task with the fewest active workers.

## Comparison with GNU `factor`

GNU `factor` (coreutils) uses the same core techniques: mod-30 wheel
trial division for small inputs, Pollard's rho with Montgomery
multiplication for large ones. The algorithmic approach is essentially
identical, so **single-threaded performance is comparable** across all
input sizes.

| Input size | Notes |
|------------|-------|
| < 10^12 (< 40 bits) | Both tools use trial division. Effectively identical. |
| 10^12 to 10^38 (40-128 bits) | Both use Pollard's rho with 128-bit Montgomery math. Similar performance. |
| > 10^38 (> 128 bits) | Both fall back to GMP. Similar single-threaded performance. |

Where getfact differs:

- **Concurrency.** GNU `factor` is single-threaded. getfact's `-j`
  flag lets multiple rho instances race with different random seeds,
  which helps on hard inputs (large semiprimes) where one seed may
  converge much faster than another.

For typical interactive use the two are interchangeable. The
multithreading is most useful when factoring numbers with large prime
factors (40+ bit semiprimes), where rho runtime is dominated by seed
luck.

## Dependencies

- [GMP](https://gmplib.org/) (`brew install gmp` / `apt install libgmp-dev`)

## Building

Requires CMake 3.25+ and Ninja.

```sh
cmake --preset release
cmake --build --preset release
```

The binary is output to `build/release/getfact`.

Other presets: `debug`, `tsan` (ThreadSanitizer).

## Usage

```
getfact [OPTIONS] <integer>...
```

| Flag | Description |
|------|-------------|
| `-h`, `--exponents` | Print repeated factors as `p^e` |
| `-j N`, `--threads N` | Use N threads (0 = auto) |
| `--help` | Print help message |
| `--version` | Print version |

## Testing

The Python test/benchmark harness lives in `scripts/` and is managed
with [uv](https://docs.astral.sh/uv/):

```sh
uv run test --all        # correctness tests against GNU factor
uv run bench             # continuous benchmark, increasing digit length
uv run gauntlet          # fuzz with random inputs until interrupted
```
