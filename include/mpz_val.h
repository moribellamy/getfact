#ifndef MPZ_VAL_H
#define MPZ_VAL_H

#include <gmp.h>

/** RAII wrapper so mpz_t can live in STL containers (mpz_t is a C array typedef). */
struct MpzVal {
    mpz_t val;
    MpzVal() {
        mpz_init(val);
    }
    explicit MpzVal(const mpz_t src) {
        mpz_init_set(val, src);
    }
    explicit MpzVal(unsigned long src) {
        mpz_init_set_ui(val, src);
    }
    ~MpzVal() {
        mpz_clear(val);
    }
    MpzVal(const MpzVal &o) {
        mpz_init_set(val, o.val);
    }
    MpzVal(MpzVal &&o) noexcept {
        val[0] = o.val[0];
        mpz_init(o.val);
    }
    MpzVal &operator=(const MpzVal &o) {
        if (this != &o) {
            mpz_set(val, o.val);
        }
        return *this;
    }
    MpzVal &operator=(MpzVal &&o) noexcept {
        if (this != &o) {
            mpz_clear(val);
            val[0] = o.val[0];
            mpz_init(o.val);
        }
        return *this;
    }
    bool operator<(const MpzVal &o) const {
        return mpz_cmp(val, o.val) < 0;
    }
};

#endif
