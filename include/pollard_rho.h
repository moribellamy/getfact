#ifndef POLLARD_RHO_H
#define POLLARD_RHO_H

#include <vector>

#include "mpz_val.h"

/**
 * Factorize n into its sorted prime factors using Pollard's rho algorithm
 * with Brent's cycle detection and batched GCD.
 *
 * The __uint128_t overload uses Montgomery multiplication for all modular
 * arithmetic, avoiding GMP overhead.  The MpzVal overload handles
 * arbitrarily large inputs via GMP, but delegates cofactors to the
 * __uint128_t path as soon as they fit in 128 bits.
 */
std::vector<MpzVal> pollard_rho(const MpzVal &n, unsigned num_threads = 0);
std::vector<MpzVal> pollard_rho(__uint128_t n);

#endif
