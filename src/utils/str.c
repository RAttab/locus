/* str.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2020
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// inline externs
// -----------------------------------------------------------------------------

extern inline struct str make_str(const char *str, size_t len);
extern inline struct str make_str_cstr(const char *cstr);
extern inline struct str make_str_cstr_n(const char *cstr, size_t max);
extern inline struct str str_nil(void);
extern inline bool str_is_nil(struct str s);
extern inline bool str_empty(struct str s);
extern inline bool str_has_char(struct str s, char c);
extern inline size_t str_utf8_len(uint32_t cp);


// -----------------------------------------------------------------------------
// str
// -----------------------------------------------------------------------------

struct str str_slice(struct str s, size_t start, size_t end)
{
    if (!s.str) {
        assert(!s.len);
        return str_nil();
    }
    end = locus_min(end, s.len);
    start = locus_min(start, end);
    return make_str(s.str + start, end - start);
}

struct str str_sub(struct str s, size_t pos, size_t len)
{
    if (!s.str) {
        assert(!s.len);
        return str_nil();
    }
    pos = locus_min(pos, s.len);
    len = locus_min(len, s.len - pos);
    return make_str(s.str + pos, len);
}

struct str str_head(struct str s, size_t n)
{
    return str_sub(s, 0, n);
}

struct str str_tail(struct str s, size_t n)
{
    size_t len = locus_min(s.len, n);
    return str_sub(s, s.len - len, len);
}

struct str str_drop_head(struct str s, size_t n)
{
    return str_sub(s, n, s.len);
}

struct str str_drop_tail(struct str s, size_t n)
{
    size_t drop = locus_min(s.len, n);
    return make_str(s.str, s.len - drop);
}

struct str str_trim_left(struct str s)
{
    return str_drop_head(s, str_skip_spaces(s));
}

struct str str_trim_right(struct str s)
{
    while (s.len && str_is_space(s.str[s.len - 1])) s.len--;
    return s;
}

struct str str_trim(struct str s)
{
    return str_trim_right(str_trim_left(s));
}

struct str str_trim_left_char(struct str s, char c)
{
    size_t i = 0;
    while (i < s.len && s.str[i] == c) i++;
    return str_drop_head(s, i);
}

struct str str_trim_right_char(struct str s, char c)
{
    size_t len = s.len;
    while (len > 0 && s.str[len - 1] == c) len--;
    return str_head(s, len);
}

struct str str_strip_prefix(struct str s, struct str prefix)
{
    return str_starts_with(s, prefix) ? str_drop_head(s, prefix.len) : s;
}

struct str str_strip_suffix(struct str s, struct str suffix)
{
    return str_ends_with(s, suffix) ? str_drop_tail(s, suffix.len) : s;
}

struct str str_strip_suffix_ci(struct str s, struct str suffix)
{
    return str_ends_with_ci(s, suffix) ? str_drop_tail(s, suffix.len) : s;
}

int str_cmp(struct str lhs, struct str rhs)
{
    size_t min_len = locus_min(lhs.len, rhs.len);
    if (min_len) {
        int ret = memcmp(lhs.str, rhs.str, min_len);
        if (ret) return ret < 0 ? -1 : 1;
    }
    return (lhs.len > rhs.len) - (lhs.len < rhs.len);
}

bool str_eq(struct str lhs, struct str rhs)
{
    if (lhs.len != rhs.len) return false;
    if (!lhs.len) return true;
    return memcmp(lhs.str, rhs.str, lhs.len) == 0;
}

int str_cmp_ci(struct str lhs, struct str rhs)
{
    size_t min_len = locus_min(lhs.len, rhs.len);
    for (size_t i = 0; i < min_len; ++i) {
        unsigned char a = (unsigned char) str_lower_case(lhs.str[i]);
        unsigned char b = (unsigned char) str_lower_case(rhs.str[i]);
        if (a != b) return a < b ? -1 : 1;
    }
    return (lhs.len > rhs.len) - (lhs.len < rhs.len);
}

int str_cmp_ci_tie(struct str lhs, struct str rhs)
{
    int ci = str_cmp_ci(lhs, rhs);
    return ci ? ci : str_cmp(lhs, rhs);
}

bool str_eq_ci(struct str lhs, struct str rhs)
{
    return lhs.len == rhs.len && str_cmp_ci(lhs, rhs) == 0;
}

bool str_starts_with(struct str s, struct str prefix)
{
    if (s.len < prefix.len) return false;
    if (!prefix.len) return true;
    return memcmp(s.str, prefix.str, prefix.len) == 0;
}

bool str_starts_with_ci(struct str s, struct str prefix)
{
    return s.len >= prefix.len && str_eq_ci(str_head(s, prefix.len), prefix);
}

bool str_ends_with(struct str s, struct str suffix)
{
    if (s.len < suffix.len) return false;
    if (!suffix.len) return true;
    return memcmp(s.str + (s.len - suffix.len), suffix.str, suffix.len) == 0;
}

bool str_ends_with_ci(struct str s, struct str suffix)
{
    return s.len >= suffix.len && str_eq_ci(str_tail(s, suffix.len), suffix);
}

hash_val str_hash_ci(struct str s)
{
    if (!s.len) return hash_init();
    if (s.len <= 256) {
        char buf[256];
        for (size_t i = 0; i < s.len; ++i)
            buf[i] = str_lower_case(s.str[i]);
        return hash_bytes(hash_init(), buf, s.len);
    }

    locus_cleanup(strbuf_free) struct strbuf tmp = strbuf_from(s);
    strbuf_to_lower(&tmp);
    return hash_bytes(hash_init(), tmp.str, tmp.len);
}

bool str_contains(struct str s, struct str needle)
{
    return !needle.len || str_find(s, needle) < s.len;
}

bool str_contains_ci(struct str s, struct str needle)
{
    if (!needle.len) return true;
    if (s.len < needle.len) return false;

    char lo0 = str_lower_case(needle.str[0]);
    struct str tail = make_str(needle.str + 1, needle.len - 1);
    for (size_t i = 0; i + needle.len <= s.len; ++i) {
        if (str_lower_case(s.str[i]) != lo0) continue;
        if (str_eq_ci(make_str(s.str + i + 1, tail.len), tail))
            return true;
    }
    return false;
}

// 36-bit ASCII case-insensitive character-presence mask (bits 0..25 = 'a'..'z',
// bits 26..35 = '0'..'9'). Because every distinct character present in `q` and
// absent from `w` costs at least 1 deletion/substitution—and adjacent
// transpositions never change the character multiset—`u64_pop(M(q) & ~M(w))`
// is an O(1) lower bound on `str_osa_dist_ci(q, w, k)`.
// See algos/search.html (Length & 36-Bit Mask Prefilters).
uint64_t str_alnum_mask_ci(struct str s)
{
    uint64_t mask = 0;
    for (size_t i = 0; i < s.len; ++i) {
        unsigned char c = (unsigned char) str_lower_case(s.str[i]);
        if (c >= 'a' && c <= 'z') mask |= 1ULL << (c - 'a');
        else if (c >= '0' && c <= '9') mask |= 1ULL << (26U + (c - '0'));
    }
    return mask;
}

// Banded Optimal String Alignment (restricted Damerau-Levenshtein: insertion,
// deletion, substitution, and adjacent transposition all cost 1), ASCII
// case-insensitive. Returns `inf = max_dist + 1` early whenever true distance
// exceeds `max_dist`.
//
// Invariants (see algos/search.html — OSA Edit Distance & Ukkonen Banded DP):
// - Inputs are swapped so `b.len <= a.len` (symmetry minimizes row width).
// - Only cells within diagonal band `j in [max(1, i - max_dist), min(b.len, i + max_dist)]`
//   are evaluated; leaving the band already costs > max_dist indels.
// - Explicit `inf` sentinels at `cur[j_lo - 1]` and `cur[j_hi + 1]` prevent
//   out-of-band reads on the next row; `prev2[j - 2]` is always inside row
//   `i - 2`'s band because `j_lo(i - 2) = j_lo(i) - 2`.
// - Uses a 3-row rolling window (`prev2`, `prev1`, `cur`) on the stack for
//   `b.len <= 64`, falling back to `arr(size_t)` for longer strings, and aborts
//   immediately when an entire row has `row_min > max_dist`.
//
// Citations: Lowrance & Wagner (JACM 1975); Ukkonen (Information & Control 1985).
static size_t str_osa_step_row(
        struct str a, struct str b, size_t i, size_t max_dist, size_t inf,
        const size_t *prev2, const size_t *prev1, size_t *cur)
{
    // Ukkonen diagonal band [i - max_dist, i + max_dist] plus edge sentinels.
    size_t j_lo = (i > max_dist) ? (i - max_dist) : 1U;
    size_t j_hi = locus_min(b.len, i + max_dist);
    cur[0] = i;
    if (j_lo > 1U) cur[j_lo - 1U] = inf;
    if (j_hi < b.len) cur[j_hi + 1U] = inf;

    char la = str_lower_case(a.str[i - 1U]);
    char la_prev = (i >= 2U) ? str_lower_case(a.str[i - 2U]) : 0;
    size_t row_min = inf;

    for (size_t j = j_lo; j <= j_hi; ++j) {
        char lb = str_lower_case(b.str[j - 1U]);
        size_t cost = prev1[j - 1U] + (size_t) (la != lb); // Match (0) or substitute (+1)
        cost = locus_min(cost, prev1[j] + 1U);             // Delete a[i - 1]
        cost = locus_min(cost, cur[j - 1U] + 1U);          // Insert b[j - 1]

        // Adjacent transposition: swap a[i-2..i-1] <-> b[j-2..j-1] at cost +1.
        if (i >= 2U && j >= 2U && la != lb
         && la == str_lower_case(b.str[j - 2U]) && la_prev == lb)
            cost = locus_min(cost, prev2[j - 2U] + 1U);

        cur[j] = cost;
        row_min = locus_min(row_min, cost);
    }
    return row_min;
}

size_t str_osa_dist_ci(struct str a, struct str b, size_t max_dist)
{
    if (b.len > a.len) b = locus_xchg(&a, b);
    if (max_dist > a.len) max_dist = a.len;
    size_t inf = max_dist + 1U;

    if (!b.len) return a.len <= max_dist ? a.len : inf;
    if (a.len - b.len > max_dist) return inf;
    if (!max_dist) return str_eq_ci(a, b) ? 0U : 1U;

    // 3 rolling rows of width (b.len + 1); zero heap allocs for normal words (<= 64 chars).
    size_t cols = b.len + 1U;
    size_t stack_buf[3U * 65U];
    locus_cleanup(arr_cleanup) arr(size_t) heap_buf = {0};
    size_t *buf = stack_buf;
    if (cols > 65U) {
        arr_resize(&heap_buf, 3U * cols);
        buf = heap_buf.v;
    }

    size_t *prev2 = buf;
    size_t *prev1 = buf + cols;
    size_t *cur = buf + 2U * cols;
    for (size_t j = 0; j < cols; ++j) {
        prev2[j] = inf;
        prev1[j] = j;
    }

    for (size_t i = 1; i <= a.len; ++i) {
        // Monotonicity: if every cell in row i exceeds max_dist, no path can recover.
        if (str_osa_step_row(a, b, i, max_dist, inf, prev2, prev1, cur) > max_dist)
            return inf;
        size_t *tmp = prev2;
        prev2 = prev1;
        prev1 = cur;
        cur = tmp;
    }

    return prev1[b.len] <= max_dist ? prev1[b.len] : inf;
}

size_t str_find(struct str s, struct str needle)
{
    if (!needle.len) return 0;
    if (s.len < needle.len) return s.len;

    for (size_t it = 0; it + needle.len <= s.len; ++it) {
        if (s.str[it] == needle.str[0] &&
            memcmp(s.str + it, needle.str, needle.len) == 0)
            return it;
    }

    return s.len;
}

size_t str_find_char(struct str s, char c)
{
    if (!s.len) return 0;
    const char *p = memchr(s.str, (unsigned char) c, s.len);
    return p ? (size_t) (p - s.str) : s.len;
}

size_t str_rfind_char(struct str s, char c)
{
    for (size_t i = s.len; i > 0; --i)
        if (s.str[i - 1] == c) return i - 1;
    return s.len;
}

size_t str_skip_spaces(struct str s)
{
    size_t i = 0;
    for (; i < s.len; ++i)
        if (!str_is_space(s.str[i])) break;
    return i;
}

struct str_split str_cut_char(struct str s, char delim)
{
    size_t idx = str_find_char(s, delim);
    if (idx == s.len)
        return (struct str_split) { .ok = false, .head = s, .tail = str_nil() };

    return (struct str_split) {
        .ok = true,
        .head = str_head(s, idx),
        .tail = str_drop_head(s, idx + 1),
    };
}

struct str_split str_rcut_char(struct str s, char delim)
{
    size_t idx = str_rfind_char(s, delim);
    if (idx == s.len)
        return (struct str_split) { .ok = false, .head = s, .tail = str_nil() };

    return (struct str_split) {
        .ok = true,
        .head = str_head(s, idx),
        .tail = str_drop_head(s, idx + 1),
    };
}

struct str_split str_cut_str(struct str s, struct str delim)
{
    if (!delim.len)
        return (struct str_split) { .ok = false, .head = s, .tail = str_nil() };

    size_t idx = str_find(s, delim);
    if (idx == s.len)
        return (struct str_split) { .ok = false, .head = s, .tail = str_nil() };

    return (struct str_split) {
        .ok = true,
        .head = str_head(s, idx),
        .tail = str_drop_head(s, idx + delim.len),
    };
}

bool str_next_line(struct str *it, struct str *line)
{
    if (!it->len) {
        *line = str_nil();
        return false;
    }

    struct str_split cut = str_cut_char(*it, '\n');
    *line = cut.head;
    if (cut.ok && line->len && line->str[line->len - 1] == '\r')
        line->len--;

    *it = cut.tail;
    return true;
}

bool str_next_token(struct str *it, char delim, struct str *tok)
{
    while (it->len && it->str[0] == delim)
        *it = str_drop_head(*it, 1);

    if (!it->len) {
        *tok = str_nil();
        return false;
    }

    struct str_split cut = str_cut_char(*it, delim);
    *tok = cut.head;
    *it = cut.tail;
    return true;
}


// -----------------------------------------------------------------------------
// utf8
// -----------------------------------------------------------------------------

// Decodes one UTF-8 codepoint from [*it, end), rejecting overlong sequences,
// UTF-16 surrogates, and values > U+10FFFF. Invalid bytes advance by 1 and
// yield str_utf8_replacement (U+FFFD) so callers never overread or stall.
uint32_t str_utf8_decode(const char **it, const char *end)
{
    assert(*it < end);
    const uint8_t *p = (const uint8_t *) *it;
    size_t avail = (size_t) (end - *it);
    uint8_t b0 = p[0];

    if (b0 < 0x80) {
        *it += 1;
        return b0;
    }

    if ((b0 & 0xE0) == 0xC0 && avail >= 2) {
        uint8_t b1 = p[1];
        if ((b1 & 0xC0) == 0x80) {
            uint32_t cp = ((uint32_t) (b0 & 0x1F) << 6) | (uint32_t) (b1 & 0x3F);
            if (cp >= 0x80) {
                *it += 2;
                return cp;
            }
        }
    }
    else if ((b0 & 0xF0) == 0xE0 && avail >= 3) {
        uint8_t b1 = p[1], b2 = p[2];
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
            uint32_t cp = ((uint32_t) (b0 & 0x0F) << 12)
                        | ((uint32_t) (b1 & 0x3F) << 6)
                        | (uint32_t) (b2 & 0x3F);
            if (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) {
                *it += 3;
                return cp;
            }
        }
    }
    else if ((b0 & 0xF8) == 0xF0 && avail >= 4) {
        uint8_t b1 = p[1], b2 = p[2], b3 = p[3];
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
            uint32_t cp = ((uint32_t) (b0 & 0x07) << 18)
                        | ((uint32_t) (b1 & 0x3F) << 12)
                        | ((uint32_t) (b2 & 0x3F) << 6)
                        | (uint32_t) (b3 & 0x3F);
            if (cp >= 0x10000 && cp <= 0x10FFFF) {
                *it += 4;
                return cp;
            }
        }
    }

    *it += 1;
    return str_utf8_replacement;
}

size_t str_utf8_encode(uint32_t cp, char out[4])
{
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        return 0;

    if (cp <= 0x7F) {
        out[0] = (char) cp;
        return 1;
    }
    if (cp <= 0x7FF) {
        out[0] = (char) (0xC0 | (cp >> 6));
        out[1] = (char) (0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp <= 0xFFFF) {
        out[0] = (char) (0xE0 | (cp >> 12));
        out[1] = (char) (0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char) (0x80 | (cp & 0x3F));
        return 3;
    }

    out[0] = (char) (0xF0 | (cp >> 18));
    out[1] = (char) (0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char) (0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char) (0x80 | (cp & 0x3F));
    return 4;
}

size_t str_utf8_prev(struct str s, size_t pos)
{
    pos = locus_min(pos, s.len);
    if (!pos) return 0;
    pos--;
    while (pos > 0 && ((unsigned char) s.str[pos] & 0xC0) == 0x80)
        pos--;
    return pos;
}

size_t str_utf8_next(struct str s, size_t pos)
{
    if (pos >= s.len) return s.len;
    pos++;
    while (pos < s.len && ((unsigned char) s.str[pos] & 0xC0) == 0x80)
        pos++;
    return pos;
}

static inline size_t str_utf8_lead_len(uint8_t b)
{
    if (b >= 0xC2 && b <= 0xDF) return 2;
    if (b >= 0xE0 && b <= 0xEF) return 3;
    if (b >= 0xF0 && b <= 0xF4) return 4;
    return 0;
}

struct str str_utf8_trunc(struct str s, size_t max_bytes)
{
    if (s.len <= max_bytes) return s;
    if (((uint8_t) s.str[max_bytes] & 0xC0) == 0x80) {
        size_t i = max_bytes;
        for (size_t back = 0; back < 3 && i > 0 && ((uint8_t) s.str[i - 1] & 0xC0) == 0x80; ++back)
            i--;
        if (i > 0) {
            size_t seq_len = str_utf8_lead_len((uint8_t) s.str[i - 1]);
            if (seq_len > max_bytes - (i - 1))
                return make_str(s.str, i - 1);
        }
    }
    return make_str(s.str, max_bytes);
}

void str_append_slug(
        struct str in, size_t max_len, bool keep_sep, struct str fallback,
        struct strbuf *out)
{
    assert(out);
    size_t start_len = out->len;
    bool prev_sep = false;

    for (size_t i = 0; i < in.len; ++i) {
        if (max_len && out->len - start_len >= max_len) break;
        char c = str_lower_case(in.str[i]);
        if (str_is_alnum(c) || (keep_sep && (c == '-' || c == '_'))) {
            strbuf_push(out, c);
            prev_sep = false;
        }
        else if (out->len > start_len && !prev_sep) {
            strbuf_push(out, '_');
            prev_sep = true;
        }
    }

    while (out->len > start_len) {
        char tail = out->str[out->len - 1U];
        if (tail != '_' && (!keep_sep || tail != '-')) break;
        strbuf_trunc(out, out->len - 1U);
    }
    if (out->len == start_len && fallback.len)
        strbuf_append(out, fallback);
}
