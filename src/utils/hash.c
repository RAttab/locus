/* hash.c
   Rémi Attab (remi.attab@gmail.com), 13 Dec 2026
   FreeBSD-style copyright and disclaimer apply

   wyhash (final4.2): Fast, high-quality 64-bit non-cryptographic hash function
     Author: Wang Yi <godspeed_china@yeah.net>
     Year: 2023
     Repo: https://github.com/wangyi-fudan/wyhash
     License: The Unlicense (public domain, https://unlicense.org/)
*/


// -----------------------------------------------------------------------------
// hash wyhash (final4.2)
// -----------------------------------------------------------------------------
// Adapted from wyhash final4.2 by Wang Yi (2023, The Unlicense).

static constexpr uint64_t hash_wy_secret[4] = {
    0xA0761D6478BD642FULL,
    0xE7037ED1A0B428DBULL,
    0x8EBC6AF09C88C6E3ULL,
    0x589965CC75374CC3ULL,
};

static inline uint64_t hash_wy_mix(uint64_t a, uint64_t b)
{
    unsigned __int128 r = (unsigned __int128) a * b;
    return (uint64_t) r ^ (uint64_t) (r >> 64);
}

static inline uint64_t hash_wy_r3(const uint8_t *p, size_t k)
{
    return ((uint64_t) p[0] << 16) | ((uint64_t) p[k >> 1] << 8) | p[k - 1];
}

hash_val hash_bytes(hash_val seed, const void *raw, size_t len)
{
    const uint8_t *p = raw;
    seed ^= hash_wy_mix(seed ^ hash_wy_secret[0], hash_wy_secret[1]);
    uint64_t a = 0, b = 0;

    if (likely(len <= 16)) {
        if (likely(len >= 4)) {
            a = ((uint64_t) read_u32_le(p) << 32) | read_u32_le(p + ((len >> 3) << 2));
            b = ((uint64_t) read_u32_le(p + len - 4) << 32)
              | read_u32_le(p + len - 4 - ((len >> 3) << 2));
        }
        else if (likely(len > 0)) {
            a = hash_wy_r3(p, len);
            b = 0;
        }
    }
    else {
        size_t i = len;
        if (unlikely(i > 48)) {
            uint64_t see1 = seed, see2 = seed;
            do {
                seed = hash_wy_mix(read_u64_le(p)      ^ hash_wy_secret[1], read_u64_le(p + 8)  ^ seed);
                see1 = hash_wy_mix(read_u64_le(p + 16) ^ hash_wy_secret[2], read_u64_le(p + 24) ^ see1);
                see2 = hash_wy_mix(read_u64_le(p + 32) ^ hash_wy_secret[3], read_u64_le(p + 40) ^ see2);
                p += 48;
                i -= 48;
            } while (likely(i > 48));
            seed ^= see1 ^ see2;
        }
        while (unlikely(i > 16)) {
            seed = hash_wy_mix(read_u64_le(p) ^ hash_wy_secret[1], read_u64_le(p + 8) ^ seed);
            i -= 16;
            p += 16;
        }
        a = read_u64_le(p + i - 16);
        b = read_u64_le(p + i - 8);
    }

    a ^= hash_wy_secret[1];
    b ^= seed;
    unsigned __int128 r = (unsigned __int128) a * b;
    a = (uint64_t) r;
    b = (uint64_t) (r >> 64);
    return hash_wy_mix(a ^ hash_wy_secret[0] ^ len, b ^ hash_wy_secret[1]);
}
