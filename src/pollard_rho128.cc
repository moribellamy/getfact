#include "pollard_rho.h"

#include <algorithm>
#include <cstdint>
#include <vector>

#include "montgomery128.h"
#include "mpz_val.h"
#include "small_primes.h"

using u128 = __uint128_t;

namespace {

/* ── Helpers ─────────────────────────────────────────────────────────── */

u128 gcd128(u128 a, u128 b) {
    while (b) {
        u128 t = b;
        b = a % b;
        a = t;
    }
    return a;
}

unsigned bit_length(u128 n) {
    if (n == 0) {
        return 0;
    }
    auto hi = static_cast<uint64_t>(n >> 64);
    if (hi) {
        return static_cast<unsigned>(128 - __builtin_clzll(hi));
    }
    return static_cast<unsigned>(64 - __builtin_clzll(static_cast<uint64_t>(n)));
}

MpzVal to_mpzval(u128 n) {
    MpzVal v;
    uint64_t parts[2] = {static_cast<uint64_t>(n), static_cast<uint64_t>(n >> 64)};
    size_t count = (parts[1] != 0) ? 2 : 1;
    mpz_import(v.val, count, -1, sizeof(uint64_t), 0, 0, parts);
    return v;
}

/* ── Perfect-power detection ─────────────────────────────────────────── */

/* True if base^exp <= target, with overflow detection. */
bool pow_le(u128 base, unsigned exp, u128 target) {
    if (base <= 1) {
        return true;
    }
    u128 result = 1;
    for (unsigned i = 0; i < exp; i++) {
        if (result > target / base) {
            return false;
        }
        result *= base;
    }
    return result <= target;
}

/* floor(n^{1/k}) via binary search. */
u128 iroot(u128 n, unsigned k) {
    if (n <= 1 || k == 1) {
        return n;
    }
    unsigned bits = bit_length(n);
    unsigned root_bits = (bits + k - 1) / k;
    u128 lo = 1;
    u128 hi = (root_bits < 128) ? (u128)1 << root_bits : ~(u128)0;

    while (lo < hi) {
        u128 mid = lo + (hi - lo + 1) / 2;
        if (pow_le(mid, k, n)) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    return lo;
}

/* If n == base^exp for some exp >= 2, store base and exp and return true. */
bool is_perfect_power(u128 n, u128 &base, unsigned &exp) {
    unsigned bits = bit_length(n);
    for (unsigned long k : SMALL_PRIMES) {
        if (k >= bits) {
            break;
        }
        u128 r = iroot(n, static_cast<unsigned>(k));
        if (r <= 1) {
            continue;
        }
        /* Verify r^k == n exactly. r = floor(n^{1/k}), so r^k <= n < 2^128. */
        u128 rk = 1;
        for (unsigned i = 0; i < k; i++) {
            rk *= r;
        }
        if (rk == n) {
            base = r;
            exp = static_cast<unsigned>(k);
            return true;
        }
    }
    return false;
}

/* ── Miller–Rabin primality test (Montgomery-accelerated) ────────────── */

bool is_prime(u128 n) {
    if (n < 2) {
        return false;
    }
    if (n == 2 || n == 3) {
        return true;
    }
    if (n % 2 == 0) {
        return false;
    }

    Montgomery128 mont(n);

    /* Write n − 1 = d · 2^r. */
    u128 d = n - 1;
    int r = 0;
    while ((d & 1) == 0) {
        d >>= 1;
        r++;
    }

    u128 one = mont.one();
    u128 neg_one = mont.sub(0, one); /* −1 in Montgomery form */

    /* 25 witnesses: deterministic for n < ~3.3 × 10^24; effectively
     * certain (error < 4^{-25}) for all 128-bit composites. */
    static constexpr uint64_t witnesses[] = {2,  3,  5,  7,  11, 13, 17, 19, 23, 29, 31, 37, 41,
                                             43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97};

    for (uint64_t a : witnesses) {
        if (a >= n) {
            continue;
        }
        u128 x = mont.pow(mont.to_mont(a), d);
        if (x == one || x == neg_one) {
            continue;
        }
        bool found = false;
        for (int i = 0; i < r - 1; i++) {
            x = mont.mul(x, x);
            if (x == neg_one) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

/* ── Pollard rho with Brent's cycle detection (Montgomery-accelerated) ─ */

struct SplitMix64 {
    uint64_t state;
    explicit SplitMix64(uint64_t seed) : state(seed) {}
    uint64_t next() {
        state += 0x9e3779b97f4a7c15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    u128 below(u128 n) {
        return ((u128)next() << 64 | next()) % n;
    }
};

/* Find a non-trivial factor of odd composite n. */
u128 rho_split(u128 n, SplitMix64 &rng) {
    Montgomery128 mont(n);
    constexpr long batch = 128;

    while (true) {
        u128 y = mont.to_mont(rng.below(n));
        u128 c = mont.to_mont(rng.below(n));
        u128 q = mont.one();
        u128 x = 0;
        u128 ys = 0;
        u128 d = 1;

        long r = 1;
        while (d == 1) {
            x = y;
            for (long i = 0; i < r; i++) {
                y = mont.add(mont.mul(y, y), c);
            }
            long k = 0;
            while (k < r && d == 1) {
                ys = y;
                long lim = std::min(batch, r - k);
                for (long i = 0; i < lim; i++) {
                    y = mont.add(mont.mul(y, y), c);
                    q = mont.mul(q, mont.sub(x, y));
                }
                /* gcd(x_mont, n) == gcd(x, n) since gcd(R, n) = 1. */
                d = gcd128(q, n);
                k += lim;
            }
            r *= 2;
        }

        if (d == n) {
            /* Batch swallowed the factor; rewind from ys step-by-step. */
            d = 1;
            do {
                ys = mont.add(mont.mul(ys, ys), c);
                d = gcd128(mont.sub(x, ys), n);
            } while (d == 1);
        }
        if (d != n) {
            return d;
        }
        /* d == n: whole cycle collapsed; retry with fresh c, y. */
    }
}

} // namespace

/* ── Public entry point ──────────────────────────────────────────────── */

std::vector<MpzVal> pollard_rho(u128 n_in) {
    std::vector<MpzVal> factors;

    if (n_in <= 1) {
        return factors;
    }

    /* Peel off small primes cheaply. */
    u128 n = n_in;
    for (unsigned long p : SMALL_PRIMES) {
        while (n % p == 0) {
            factors.emplace_back(p);
            n /= p;
        }
    }

    /* Factor remaining composites on a stack. */
    SplitMix64 rng(0xC0FFEE);
    std::vector<u128> stack;
    if (n > 1) {
        stack.push_back(n);
    }

    while (!stack.empty()) {
        u128 cur = stack.back();
        stack.pop_back();

        if (is_prime(cur)) {
            factors.push_back(to_mpzval(cur));
            continue;
        }

        /* Perfect-power shortcut: push k copies of the root. */
        u128 base;
        unsigned exp;
        if (is_perfect_power(cur, base, exp)) {
            for (unsigned i = 0; i < exp; i++) {
                stack.push_back(base);
            }
            continue;
        }

        u128 d = rho_split(cur, rng);
        stack.push_back(d);
        stack.push_back(cur / d);
    }

    std::sort(factors.begin(), factors.end());
    return factors;
}
