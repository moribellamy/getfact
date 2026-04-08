#ifndef TRIAL_DIVISION_H
#define TRIAL_DIVISION_H

#include <cstdint>
#include <vector>

#include "mpz_val.h"

/**
 * Factorize n into its prime factors using trial division.
 */
std::vector<MpzVal> trial_division(uint64_t n);

#endif
