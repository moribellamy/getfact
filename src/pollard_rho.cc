#include "pollard_rho.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include <gmp.h>

#include "mpz_val.h"
#include "small_primes.h"

namespace {

/* Pollard rho with Brent's cycle detection and batched gcd. Returns true and
 * stores a non-trivial factor of n (1 < d < n) into `out`, or returns false
 * if cancelled via the token. n must be odd composite. */
bool rho_split(mpz_t out, const mpz_t n, gmp_randstate_t rng, const std::atomic<bool> &cancel) {
    MpzVal x, y, ys, c, d, q, t;
    const long m = 128;
    while (true) {
        if (cancel.load(std::memory_order_relaxed)) {
            return false;
        }
        mpz_urandomm(y.val, rng, n);
        mpz_urandomm(c.val, rng, n);
        mpz_set_ui(q.val, 1);
        mpz_set_ui(d.val, 1);
        long r = 1;
        while (mpz_cmp_ui(d.val, 1) == 0) {
            if (cancel.load(std::memory_order_relaxed)) {
                return false;
            }
            mpz_set(x.val, y.val);
            for (long i = 0; i < r; i++) {
                mpz_mul(y.val, y.val, y.val);
                mpz_add(y.val, y.val, c.val);
                mpz_mod(y.val, y.val, n);
            }
            long k = 0;
            while (k < r && mpz_cmp_ui(d.val, 1) == 0) {
                mpz_set(ys.val, y.val);
                long lim = std::min(m, r - k);
                for (long i = 0; i < lim; i++) {
                    mpz_mul(y.val, y.val, y.val);
                    mpz_add(y.val, y.val, c.val);
                    mpz_mod(y.val, y.val, n);
                    mpz_sub(t.val, x.val, y.val);
                    mpz_abs(t.val, t.val);
                    mpz_mul(q.val, q.val, t.val);
                    mpz_mod(q.val, q.val, n);
                }
                mpz_gcd(d.val, q.val, n);
                k += lim;
            }
            r *= 2;
        }
        if (mpz_cmp(d.val, n) == 0) {
            /* Batch swallowed the factor; rewind from ys step-by-step. */
            mpz_set_ui(d.val, 1);
            do {
                mpz_mul(ys.val, ys.val, ys.val);
                mpz_add(ys.val, ys.val, c.val);
                mpz_mod(ys.val, ys.val, n);
                mpz_sub(t.val, x.val, ys.val);
                mpz_abs(t.val, t.val);
                mpz_gcd(d.val, t.val, n);
            } while (mpz_cmp_ui(d.val, 1) == 0);
        }
        if (mpz_cmp(d.val, n) != 0) {
            mpz_set(out, d.val);
            return true;
        }
        /* d == n: whole cycle collapsed; retry with fresh c, y. */
    }
}

/* Process a single composite: either fully factor it (via the 128-bit path
 * or primality/perfect-power shortcuts) or split it and push the two halves
 * back into composites for further processing. Returns true if work was
 * completed, false if cancelled during rho_split. */
bool factor_one(const MpzVal &cur, std::vector<MpzVal> &factors, std::vector<MpzVal> &composites,
                gmp_randstate_t rng, const std::atomic<bool> &cancel) {
    /* Once a cofactor fits in 128 bits, switch to the faster
     * Montgomery-accelerated path for the rest of its factorization. */
    if (mpz_sizeinbase(cur.val, 2) <= 128) {
        __uint128_t cur128 = 0;
        mpz_export(&cur128, nullptr, -1, sizeof(cur128), 0, 0, cur.val);
        auto sub = pollard_rho(cur128);
        factors.insert(factors.end(), std::make_move_iterator(sub.begin()),
                       std::make_move_iterator(sub.end()));
        return true;
    }

    if (mpz_probab_prime_p(cur.val, 25) != 0) {
        factors.push_back(std::move(cur));
        return true;
    }
    /* Perfect-power shortcut: if cur == r^k for some k >= 2, push k
     * copies of r. Handles e.g. p^2 inputs in microseconds instead of
     * grinding through O(sqrt(p)) rho steps. */
    if (mpz_perfect_power_p(cur.val) != 0) {
        MpzVal r;
        unsigned long bits = mpz_sizeinbase(cur.val, 2);
        for (unsigned long k : SMALL_PRIMES) {
            if (k > bits) {
                break;
            }
            if (mpz_root(r.val, cur.val, k) != 0) {
                for (unsigned long i = 0; i < k; i++) {
                    composites.emplace_back(r.val);
                }
                break;
            }
        }
        return true;
    }
    MpzVal d, other;
    if (!rho_split(d.val, cur.val, rng, cancel)) {
        return false; /* cancelled */
    }
    mpz_divexact(other.val, cur.val, d.val);
    composites.push_back(std::move(d));
    composites.push_back(std::move(other));
    return true;
}

/* A composite being worked on, possibly by multiple threads racing with
 * different RNG seeds. First to split it wins; losers see cancelled. */
struct SharedTask {
    MpzVal composite;
    std::atomic<bool> cancelled;
    int workers; /* protected by the pool mutex */

    explicit SharedTask(MpzVal c) : composite(std::move(c)), cancelled(false), workers(0) {}
};

/* ── Thread pool with speculative work-sharing ───────────────────── */
void factor_pool(std::vector<MpzVal> &factors, std::vector<MpzVal> &composites,
                 unsigned num_threads) {
    if (num_threads == 0) {
        num_threads = std::max(1u, std::thread::hardware_concurrency());
    }
    std::mutex mtx;
    std::condition_variable cv;
    std::vector<std::shared_ptr<SharedTask>> active_tasks;
    bool done = false;

    auto worker = [&](unsigned id) {
        gmp_randstate_t rng;
        gmp_randinit_default(rng);
        gmp_randseed_ui(rng, 0xC0FFEE + id);

        while (true) {
            std::shared_ptr<SharedTask> task;

            {
                std::unique_lock<std::mutex> lock(mtx);
                cv.wait(lock, [&] {
                    if (done || !composites.empty()) {
                        return true;
                    }
                    for (auto &t : active_tasks) {
                        if (!t->cancelled.load()) {
                            return true;
                        }
                    }
                    return false;
                });

                if (done) {
                    gmp_randclear(rng);
                    return;
                }

                if (!composites.empty()) {
                    /* Fresh composite — create a new task. */
                    task = std::make_shared<SharedTask>(std::move(composites.back()));
                    composites.pop_back();
                    task->workers = 1;
                    active_tasks.push_back(task);
                } else {
                    /* No fresh work — speculate on the non-cancelled task
                     * with the fewest workers. */
                    for (auto &t : active_tasks) {
                        if (!t->cancelled.load() && (!task || t->workers < task->workers)) {
                            task = t;
                        }
                    }
                    if (!task) {
                        continue;
                    }
                    task->workers++;
                }
            }

            /* Work outside the lock. Each worker operates on a copy of the
             * composite with its own RNG and local result vectors. */
            std::vector<MpzVal> new_factors;
            std::vector<MpzVal> new_composites;
            bool completed = factor_one(MpzVal(task->composite.val), /* copy */
                                        new_factors, new_composites, rng, task->cancelled);

            {
                std::lock_guard<std::mutex> lock(mtx);
                if (completed && !task->cancelled.load()) {
                    /* We won the race — publish results, cancel siblings. */
                    task->cancelled.store(true);
                    for (auto &f : new_factors) {
                        factors.push_back(std::move(f));
                    }
                    for (auto &c : new_composites) {
                        composites.push_back(std::move(c));
                    }
                }
                task->workers--;
                if (task->workers == 0) {
                    for (size_t i = 0; i < active_tasks.size(); i++) {
                        if (active_tasks[i] == task) {
                            active_tasks.erase(active_tasks.begin() + static_cast<long>(i));
                            break;
                        }
                    }
                }
                if (composites.empty() && active_tasks.empty()) {
                    done = true;
                }
            }
            cv.notify_all();
        }
    };

    std::vector<std::thread> threads;
    for (unsigned i = 0; i < num_threads; i++) {
        threads.emplace_back(worker, i);
    }
    for (auto &t : threads) {
        t.join();
    }
}

} // namespace

std::vector<MpzVal> pollard_rho(const MpzVal &n_in, unsigned num_threads) {
    std::vector<MpzVal> factors;

    if (mpz_cmp_ui(n_in.val, 1) <= 0) {
        return factors;
    }

    /* Peel off small primes — cheap, and removes tiny factors that pollard
     * rho handles slowly. */
    MpzVal n(n_in.val);
    for (unsigned long p : SMALL_PRIMES) {
        while (mpz_divisible_ui_p(n.val, p)) {
            factors.emplace_back(p);
            mpz_divexact_ui(n.val, n.val, p);
        }
    }

    std::vector<MpzVal> composites;
    if (mpz_cmp_ui(n.val, 1) > 0) {
        composites.push_back(std::move(n));
    }
    if (composites.empty()) {
        std::sort(factors.begin(), factors.end());
        return factors;
    }

    if (num_threads == 1) {
        gmp_randstate_t rng;
        gmp_randinit_default(rng);
        gmp_randseed_ui(rng, 0xC0FFEE);
        while (!composites.empty()) {
            std::atomic<bool> cancelled{false};
            MpzVal composite = std::move(composites.back());
            composites.pop_back();
            factor_one(composite, factors, composites, rng, cancelled);
        }
        std::sort(factors.begin(), factors.end());
        return factors;
    }

    factor_pool(factors, composites, num_threads);
    std::sort(factors.begin(), factors.end());
    return factors;
}
