#include <cstdint>
#include <utility>
#include <vector>

#include <gmp.h>

#include "mpz_val.h"
#include "trial_division.h"

namespace {

/* mpz_set_ui takes unsigned long, which is 32 bits on MinGW. Go through
 * mpz_import so the full 64 bits survive. */
void set_u64(mpz_t dst, uint64_t v) {
    mpz_import(dst, 1, -1, sizeof(uint64_t), 0, 0, &v);
    if (v == 0) {
        mpz_set_ui(dst, 0);
    }
}

void push_prime(std::vector<MpzVal> &factors, uint64_t p) {
    MpzVal f;
    set_u64(f.val, p);
    factors.push_back(std::move(f));
}

} // namespace

std::vector<MpzVal> trial_division(uint64_t n) {
    std::vector<MpzVal> factors;

    if (n <= 1) {
        return factors;
    }

    /* Upper bound on prime factors of a 64-bit integer is 63 (2^63). Avoid
     * reallocations during division. */
    factors.reserve(16);

    /* Peel off 2, 3, 5 so the wheel below can skip every multiple of them. */
    auto peel = [&](uint64_t p) {
        while ((n % p) == 0) {
            push_prime(factors, p);
            n /= p;
        }
    };
    peel(2);
    peel(3);
    peel(5);

    /* Wheel of 30: the 8 residues coprime to 2*3*5 in [1, 30] are
     * {1, 7, 11, 13, 17, 19, 23, 29}. Starting at 7, the gaps cycle
     * 4,2,4,2,4,6,2,6 -> skips 75% of odd candidates. */
    static constexpr uint64_t wheel_inc[8] = {4, 2, 4, 2, 4, 6, 2, 6};

    uint64_t d = 7;
    unsigned wi = 0;
    while (d * d <= n) {
        /* Combined n/d + n%d — compilers emit a single divq. */
        uint64_t q = n / d;
        uint64_t r = n - q * d;
        if (r == 0) {
            do {
                push_prime(factors, d);
                n = q;
                q = n / d;
                r = n - q * d;
            } while (r == 0);
        }
        d += wheel_inc[wi];
        wi = (wi + 1) & 7u;
    }

    if (n > 1) {
        push_prime(factors, n);
    }

    return factors;
}
