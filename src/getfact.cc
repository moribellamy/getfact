#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include <gmp.h>

#include "config.h"
#include "mpz_val.h"
#include "pollard_rho.h"
#include "trial_division.h"

namespace {

void print_mpz(const mpz_t a) {
    /* Avoid gmp_printf("%Zd"): on MinGW it hooks the MSVC runtime's printf,
     * which silently drops the %Zd conversion and nothing gets emitted.
     * Also allocate our own buffer — passing NULL to mpz_get_str uses GMP's
     * allocator, and on Windows freeing that via the MSVC runtime's free()
     * crosses heap boundaries. */
    size_t len = mpz_sizeinbase(a, 10) + 2; /* sign + null terminator */
    char *s = static_cast<char *>(malloc(len));
    mpz_get_str(s, 10, a);
    printf("%s", s);
    free(s);
}

void print_result(const mpz_t input, const std::vector<MpzVal> &factors, bool exponents) {
    print_mpz(input);
    printf(":");
    if (exponents) {
        size_t i = 0;
        while (i < factors.size()) {
            size_t j = i + 1;
            while (j < factors.size() && mpz_cmp(factors[j].val, factors[i].val) == 0) {
                j++;
            }
            printf(" ");
            print_mpz(factors[i].val);
            size_t e = j - i;
            if (e > 1) {
                printf("^%zu", e);
            }
            i = j;
        }
    } else {
        for (const auto &f : factors) {
            printf(" ");
            print_mpz(f.val);
        }
    }
    printf("\n");
}

bool process(const char *input, bool exponents, unsigned num_threads) {
    /* Fast path for 0 and 1: skip all mpz_* machinery. */
    if (strcmp(input, "0") == 0) {
        printf("0:\n");
        return true;
    }
    if (strcmp(input, "1") == 0) {
        printf("1:\n");
        return true;
    }
    MpzVal n;
    if (mpz_set_str(n.val, input, 10) != 0 || mpz_sgn(n.val) < 0) {
        fprintf(stderr, "%s: '%s' is not a valid positive integer\n", PROGRAM_NAME, input);
        return false;
    }

    const size_t bits = mpz_sizeinbase(n.val, 2);
    std::vector<MpzVal> factors;
    if (bits <= POLLARD_RHO_THRESHOLD_BITS) {
        uint64_t n64 = 0;
        mpz_export(&n64, nullptr, -1, sizeof(n64), 0, 0, n.val);
        factors = trial_division(n64);
    } else {
        factors = pollard_rho(n, num_threads);
    }
    print_result(n.val, factors, exponents);
    return true;
}

void print_help() {
    printf("Usage: %s [OPTION] [NUMBER]...\n", PROGRAM_NAME);
    puts("Print the prime factors of each specified integer NUMBER.  If none");
    puts("are specified on the command line, read them from standard input.");
    puts("");
    puts("  -h, --exponents   print repeated factors in form p^e unless e is 1");
    puts("  -j, --threads N   number of threads (0 = auto, defaults to 1)");
    puts("      --help        display this help and exit");
    puts("      --version     output version information and exit");
    puts("");
    puts("Environment:");
    printf("  %-16s  default thread count (overridden by -j/--threads)\n", THREADS_ENV_VAR);
}

} // namespace

int main(int argc, char *argv[]) {
    /* Env var provides a default; CLI flag overrides. */
    unsigned num_threads = 1;
    const char *env_threads = getenv(THREADS_ENV_VAR);
    if (env_threads != nullptr) {
        num_threads = static_cast<unsigned>(strtoul(env_threads, nullptr, 10));
    }

    bool exponents = false;
    bool end_of_options = false;
    std::vector<const char *> positionals;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!end_of_options) {
            if (strcmp(a, "--") == 0) {
                end_of_options = true;
                continue;
            }
            if (a[0] == '-' && a[1] != '\0') {
                if (strcmp(a, "--help") == 0) {
                    print_help();
                    return EXIT_SUCCESS;
                }
                if (strcmp(a, "--version") == 0) {
                    printf("%s %s\n", PROGRAM_NAME, PROGRAM_VERSION);
                    return EXIT_SUCCESS;
                }
                if (strcmp(a, "--exponents") == 0 || strcmp(a, "-h") == 0) {
                    exponents = true;
                    continue;
                }
                if (strcmp(a, "--threads") == 0 || strcmp(a, "-j") == 0) {
                    if (i + 1 >= argc) {
                        fprintf(stderr, "%s: option '%s' requires an argument\n", PROGRAM_NAME, a);
                        return EXIT_FAILURE;
                    }
                    num_threads = static_cast<unsigned>(strtoul(argv[++i], nullptr, 10));
                    continue;
                }
                fprintf(stderr, "%s: invalid option -- '%s'\n", PROGRAM_NAME, a);
                fprintf(stderr, "Try '%s --help' for more information.\n", PROGRAM_NAME);
                return EXIT_FAILURE;
            }
        }
        positionals.push_back(a);
    }

    bool ok = true;
    if (!positionals.empty()) {
        for (const char *p : positionals) {
            ok &= process(p, exponents, num_threads);
        }
    } else {
        /* No numbers on the command line: read whitespace-separated tokens
         * from stdin, like GNU factor. */
        std::string line;
        while (std::getline(std::cin, line)) {
            size_t start = 0;
            while (start < line.size()) {
                while (start < line.size() &&
                       std::isspace(static_cast<unsigned char>(line[start]))) {
                    start++;
                }
                if (start >= line.size()) {
                    break;
                }
                size_t end = start;
                while (end < line.size() && !std::isspace(static_cast<unsigned char>(line[end]))) {
                    end++;
                }
                ok &= process(line.substr(start, end - start).c_str(), exponents, num_threads);
                start = end;
            }
        }
    }

    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
