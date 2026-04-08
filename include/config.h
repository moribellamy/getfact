#ifndef CONFIG_H
#define CONFIG_H

/* Program name used in help, version, and error output. Hardcoded so messages
 * don't change based on how the binary was invoked. */
constexpr const char *PROGRAM_NAME = "getfact";
constexpr const char *PROGRAM_VERSION = "0.1.0";

/* Use Pollard's rho for numbers above ~10^12 (40 bits). Below this, synchronous
 * trial division beats spinning up a thread pool. Must be <= 64 */
constexpr unsigned long POLLARD_RHO_THRESHOLD_BITS = 40;

/* Environment variable for default thread count. */
constexpr const char *THREADS_ENV_VAR = "GETFACT_THREADS";

#endif
