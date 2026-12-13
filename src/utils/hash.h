/* hash.h
   Rémi Attab (remi.attab@gmail.com), 27 Nov 2021
   FreeBSD-style copyright and disclaimer apply

   PCG: A Family of Simple Fast Space-Efficient Statistically Good Algorithms for Random Number Generation
     Author: Melissa E. O'Neill
     Institution: Harvey Mudd College
     Address: Claremont, CA
     Number: HMC-CS-2014-0905
     Year: 2014
     Month: Sep
     Xurl: https://www.cs.hmc.edu/tr/hmc-cs-2014-0905.pdf
     Implementation:
       Repo: https://github.com/imneme/pcg-c
       License: MIT-style license

   wyhash (final4.2): Fast, high-quality 64-bit non-cryptographic hash function
     Author: Wang Yi <godspeed_china@yeah.net>
     Year: 2023
     Repo: https://github.com/wangyi-fudan/wyhash
     License: The Unlicense (public domain, https://unlicense.org/)
*/

#pragma once


// -----------------------------------------------------------------------------
// type
// -----------------------------------------------------------------------------

typedef uint64_t hash_val;


// -----------------------------------------------------------------------------
// hash pcg
// -----------------------------------------------------------------------------

// Reproduction of PCG-RXS-M-XS taken from pcg-c. All credits goes to the
// original author (see header).
static inline hash_val hash_u64(uint64_t value)
{
    // ref: pcg-c/include/pcg_variants.h
    //   math: pcg_oneseq_64_step_r
    //   const: PCG_DEFAULT_MULTIPLIER_64, PCG_DEFAULT_INCREMENT_64
    value = value * 6364136223846793005ULL + 1442695040888963407ULL;

    // ref: pcg-c/include/pcg_variants.h
    //   math: pcg_output_rxs_m_xs_64_64
    //   const: nil
    value = ((value >> ((value >> 59U) + 5U)) ^ value) * 12605985483714917081ULL;
    return (value >> 43u) ^ value;
}


// -----------------------------------------------------------------------------
// hash wyhash (final4.2)
// -----------------------------------------------------------------------------
// Implemented in utils/hash.c (adapted from wyhash final4.2 by Wang Yi, 2023).
// At Locus's scale (tens to hundreds of thousands of assets, paths, and tags),
// 64-bit wyhash collisions are negligible (~10^-9 at 10^5 keys). Callers using
// str_hash_key() / str_hash_key_ci() as htable/hset keys intentionally rely on
// hash uniqueness without storing duplicate string keys or collision fallbacks.

static inline hash_val hash_init(void) { return 0; }
hash_val hash_bytes(hash_val seed, const void *raw, size_t len);

static inline hash_val hash_str(const char *str, size_t len)
{
    return hash_bytes(hash_init(), str, len);
}

// In GCC 13.1.1 using --std=gnu2x, we get an unitialized variable warning if we
// don't use GCC's approved type-puning method: unions.
#define hash_value(hash, value)                 \
    ({                                          \
        hash_val __hash = (hash);               \
        union {                                 \
            typeof_unqual(value) v;             \
            uint8_t r[sizeof(value)];           \
        } t = { .v = (value) };                 \
        hash_bytes(__hash, t.r, sizeof(t.r));  \
    })
