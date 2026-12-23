/* b64.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// tables
// -----------------------------------------------------------------------------

static constexpr char b64_alphabet[65] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// Lookup table for RFC 4648 decoding:
//   0..63 = valid 6-bit value
//   0xFE  = ASCII whitespace (' ', '\t', '\n', '\r')
//   0xFD  = padding ('=')
//   0xFF  = invalid byte
static constexpr uint8_t b64_ws = 0xFE;
static constexpr uint8_t b64_pad = 0xFD;
static constexpr uint8_t b64_inv = 0xFF;

static const uint8_t b64_decode_lut[256] = {
    ['\t'] = b64_ws, ['\n'] = b64_ws, ['\r'] = b64_ws, [' '] = b64_ws,
    ['=']  = b64_pad,
    ['+']  = 62, ['/'] = 63,
    ['0']  = 52, ['1'] = 53, ['2'] = 54, ['3'] = 55, ['4'] = 56,
    ['5']  = 57, ['6'] = 58, ['7'] = 59, ['8'] = 60, ['9'] = 61,
    ['A']  =  0, ['B'] =  1, ['C'] =  2, ['D'] =  3, ['E'] =  4, ['F'] =  5,
    ['G']  =  6, ['H'] =  7, ['I'] =  8, ['J'] =  9, ['K'] = 10, ['L'] = 11,
    ['M']  = 12, ['N'] = 13, ['O'] = 14, ['P'] = 15, ['Q'] = 16, ['R'] = 17,
    ['S']  = 18, ['T'] = 19, ['U'] = 20, ['V'] = 21, ['W'] = 22, ['X'] = 23,
    ['Y']  = 24, ['Z'] = 25,
    ['a']  = 26, ['b'] = 27, ['c'] = 28, ['d'] = 29, ['e'] = 30, ['f'] = 31,
    ['g']  = 32, ['h'] = 33, ['i'] = 34, ['j'] = 35, ['k'] = 36, ['l'] = 37,
    ['m']  = 38, ['n'] = 39, ['o'] = 40, ['p'] = 41, ['q'] = 42, ['r'] = 43,
    ['s']  = 44, ['t'] = 45, ['u'] = 46, ['v'] = 47, ['w'] = 48, ['x'] = 49,
    ['y']  = 50, ['z'] = 51,
};

static inline uint8_t b64_lut_get(uint8_t c)
{
    uint8_t v = b64_decode_lut[c];
    // Designated-initializer gaps in b64_decode_lut default to 0, which matches
    // 'A' (65). Only 'A' is valid 0; every other zero slot is invalid.
    return (v == 0 && c != 'A') ? b64_inv : v;
}


// -----------------------------------------------------------------------------
// encode & decode
// -----------------------------------------------------------------------------

size_t b64_encoded_len(size_t raw_len)
{
    size_t blocks = (raw_len / 3) + (raw_len % 3 ? 1 : 0);
    size_t out_len = 0;
    if (unlikely(ckd_mul(&out_len, blocks, (size_t) 4))) abort();
    return out_len;
}

void b64_encode(const void *src, size_t len, struct strbuf *out)
{
    assert(out);
    assert(src || !len);

    locus_cleanup(strbuf_free) struct strbuf aliased = {0};
    if (len && strbuf_aliases(out, src)) {
        strbuf_set(&aliased, make_str((const char *) src, len));
        src = aliased.str;
    }

    strbuf_clear(out);
    if (!len) return;

    size_t out_len = b64_encoded_len(len);
    char *dst = strbuf_grow_tail(out, out_len);
    const uint8_t *in = (const uint8_t *) src;

    size_t i = 0;
    size_t j = 0;
    for (; i + 3 <= len; i += 3, j += 4) {
        uint32_t v = ((uint32_t) in[i] << 16)
                   | ((uint32_t) in[i + 1] << 8)
                   | (uint32_t) in[i + 2];
        dst[j]     = b64_alphabet[(v >> 18) & 0x3F];
        dst[j + 1] = b64_alphabet[(v >> 12) & 0x3F];
        dst[j + 2] = b64_alphabet[(v >> 6) & 0x3F];
        dst[j + 3] = b64_alphabet[v & 0x3F];
    }

    size_t rem = len - i;
    if (rem == 1) {
        uint32_t v = (uint32_t) in[i] << 16;
        dst[j]     = b64_alphabet[(v >> 18) & 0x3F];
        dst[j + 1] = b64_alphabet[(v >> 12) & 0x3F];
        dst[j + 2] = '=';
        dst[j + 3] = '=';
    }
    else if (rem == 2) {
        uint32_t v = ((uint32_t) in[i] << 16) | ((uint32_t) in[i + 1] << 8);
        dst[j]     = b64_alphabet[(v >> 18) & 0x3F];
        dst[j + 1] = b64_alphabet[(v >> 12) & 0x3F];
        dst[j + 2] = b64_alphabet[(v >> 6) & 0x3F];
        dst[j + 3] = '=';
    }

    strbuf_commit(out, out_len);
}

static bool b64_emit_quantum(const uint8_t q[4], size_t pad, u8_arr *out)
{
    if (pad == 0) {
        uint8_t *dst = arr_grow(out, 3);
        assert(dst);
        dst[0] = (uint8_t) ((q[0] << 2) | (q[1] >> 4));
        dst[1] = (uint8_t) ((q[1] << 4) | (q[2] >> 2));
        dst[2] = (uint8_t) ((q[2] << 6) | q[3]);
        out->len += 3;
        return true;
    }
    if (pad == 1) {
        if (q[2] & 0x03U) return false;
        uint8_t *dst = arr_grow(out, 2);
        assert(dst);
        dst[0] = (uint8_t) ((q[0] << 2) | (q[1] >> 4));
        dst[1] = (uint8_t) ((q[1] << 4) | (q[2] >> 2));
        out->len += 2;
        return true;
    }
    if (pad == 2) {
        if (q[1] & 0x0FU) return false;
        uint8_t *dst = arr_grow(out, 1);
        assert(dst);
        dst[0] = (uint8_t) ((q[0] << 2) | (q[1] >> 4));
        out->len += 1;
        return true;
    }
    return false;
}

bool b64_decode(struct str src, u8_arr *out)
{
    assert(out);
    assert(src.str || !src.len);

    locus_cleanup(strbuf_free) struct strbuf aliased = {0};
    if (src.len && arr_raw_aliases(out->v, out->cap, sizeof(*out->v), src.str)) {
        strbuf_set(&aliased, src);
        src = strbuf_str(&aliased);
    }

    arr_clear(out);

    uint8_t q[4] = {0};
    size_t qlen = 0;
    size_t pad = 0;
    bool seen_pad = false;

    for (size_t i = 0; i < src.len; ++i) {
        uint8_t v = b64_lut_get((uint8_t) src.str[i]);
        if (v == b64_ws) continue;
        if (v == b64_inv) goto fail;

        if (v == b64_pad) {
            if (qlen < 2) goto fail;
            seen_pad = true;
            pad++;
            q[qlen++] = 0;
        }
        else {
            if (seen_pad) goto fail;
            q[qlen++] = v;
        }

        if (qlen == 4) {
            if (!b64_emit_quantum(q, pad, out)) goto fail;
            qlen = 0;
            pad = 0;
        }
    }

    if (qlen != 0) goto fail;
    return true;

fail:
    arr_clear(out);
    return false;
}
