#ifndef MONTGOMERY128_H
#define MONTGOMERY128_H

#include <cstdint>

/**
 * Montgomery modular arithmetic for odd moduli that fit in 128 bits.
 *
 * Values passed to mul/add/sub/pow must be in Montgomery form (obtained via
 * to_mont). Use from_mont to convert back. Because gcd(R, n) = 1 for odd n,
 * gcd(x_mont, n) == gcd(x, n) — Montgomery-form values can be passed directly
 * to a gcd routine without conversion.
 */
class Montgomery128 {
  public:
    explicit Montgomery128(__uint128_t n) : mod_(n) {
        /* -n^{-1} mod 2^128 via Hensel lifting.
         * Invariant: after iteration i, x * n ≡ 1 (mod 2^{2^i}).
         * Seven iterations: 2^1 → 2^2 → … → 2^128. */
        __uint128_t x = 1;
        for (int i = 0; i < 7; i++) {
            x *= 2 - n * x;
        }
        inv_ = -x;

        /* R mod n = 2^128 mod n.  2^128 overflows u128, so halve and double. */
        __uint128_t half = ((__uint128_t)1 << 127) % n;
        one_ = half + half;
        if (one_ < half || one_ >= n) {
            one_ -= n;
        }

        /* R^2 mod n: double R mod n 128 times. */
        r2_ = one_;
        for (int i = 0; i < 128; i++) {
            __uint128_t prev = r2_;
            r2_ <<= 1;
            if (r2_ < prev || r2_ >= n) {
                r2_ -= n;
            }
        }
    }

    __uint128_t mod() const {
        return mod_;
    }
    __uint128_t one() const {
        return one_;
    }

    __uint128_t to_mont(__uint128_t a) const {
        return mul(a % mod_, r2_);
    }
    __uint128_t from_mont(__uint128_t a) const {
        return redc(0, a);
    }

    __uint128_t mul(__uint128_t a, __uint128_t b) const {
        __uint128_t hi, lo;
        wide_mul(a, b, hi, lo);
        return redc(hi, lo);
    }

    __uint128_t add(__uint128_t a, __uint128_t b) const {
        __uint128_t r = a + b;
        if (r < a || r >= mod_) {
            r -= mod_;
        }
        return r;
    }

    __uint128_t sub(__uint128_t a, __uint128_t b) const {
        __uint128_t r = a - b;
        if (a < b) {
            r += mod_;
        }
        return r;
    }

    /** base^exp mod n.  base must be in Montgomery form; exp is plain. */
    __uint128_t pow(__uint128_t base, __uint128_t exp) const {
        __uint128_t result = one_;
        while (exp > 0) {
            if (exp & 1) {
                result = mul(result, base);
            }
            base = mul(base, base);
            exp >>= 1;
        }
        return result;
    }

  private:
    __uint128_t mod_;
    __uint128_t inv_;
    __uint128_t one_; /* R mod n  (represents 1) */
    __uint128_t r2_;  /* R^2 mod n (for to_mont) */

    /* 128 × 128 → 256 bit multiply, split into (hi, lo). */
    static void wide_mul(__uint128_t a, __uint128_t b, __uint128_t &hi, __uint128_t &lo) {
        auto a0 = static_cast<uint64_t>(a);
        auto a1 = static_cast<uint64_t>(a >> 64);
        auto b0 = static_cast<uint64_t>(b);
        auto b1 = static_cast<uint64_t>(b >> 64);

        __uint128_t p00 = (__uint128_t)a0 * b0;
        __uint128_t p01 = (__uint128_t)a0 * b1;
        __uint128_t p10 = (__uint128_t)a1 * b0;
        __uint128_t p11 = (__uint128_t)a1 * b1;

        __uint128_t mid = p01 + p10;
        __uint128_t carry_mid = (mid < p01) ? (__uint128_t)1 << 64 : (__uint128_t)0;

        lo = p00 + (mid << 64);
        __uint128_t carry_lo = (lo < p00) ? (__uint128_t)1 : (__uint128_t)0;

        hi = p11 + (mid >> 64) + carry_mid + carry_lo;
    }

    /* Montgomery reduction: (t_hi * 2^128 + t_lo) * R^{-1} mod n.
     * By construction the low 128 bits cancel, leaving a result in [0, 2n). */
    __uint128_t redc(__uint128_t t_hi, __uint128_t t_lo) const {
        __uint128_t m = t_lo * inv_;
        __uint128_t mn_hi, mn_lo;
        wide_mul(m, mod_, mn_hi, mn_lo);

        __uint128_t carry = (t_lo + mn_lo < t_lo) ? (__uint128_t)1 : (__uint128_t)0;
        __uint128_t result = t_hi + mn_hi;
        bool overflow = result < t_hi;
        result += carry;
        overflow |= (result < carry);
        if (overflow || result >= mod_) {
            result -= mod_;
        }
        return result;
    }
};

#endif
