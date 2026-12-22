/* rng.h
   Rémi Attab (remi.attab@gmail.com), 25 Feb 2016
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// rng
// -----------------------------------------------------------------------------

struct [[gnu::packed]] rng { uint64_t x; };
struct rng make_rng(uint64_t seed);

static inline uint64_t rng_max(void) { return (uint64_t) -1UL; }


// -----------------------------------------------------------------------------
// gen
// -----------------------------------------------------------------------------

uint64_t rng_step(struct rng *rng);
bool rng_prob(struct rng *rng, double prob);
double rng_f64(struct rng *rng); // Uniform [0.0, 1.0)

// min: inclusive, max: exclusive
uint64_t rng_uni(struct rng *rng, uint64_t min, uint64_t max);
uint64_t rng_exp(struct rng *rng, uint64_t min, uint64_t max);
uint64_t rng_norm(struct rng *rng, uint64_t min, uint64_t max);

