/* str.h
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2020
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// str (non-owning immutable slice)
// -----------------------------------------------------------------------------

struct str { const char *str; size_t len; };
static_assert(sizeof(struct str) == 16);

[[nodiscard]] inline struct str make_str(const char *str, size_t len)
{
    assert(str || !len);
    return (struct str) { .str = str, .len = len };
}

[[nodiscard]] inline struct str make_str_cstr(const char *cstr)
{
    return cstr ? make_str(cstr, strlen(cstr)) : (struct str) {0};
}

[[nodiscard]] inline struct str make_str_cstr_n(const char *cstr, size_t max)
{
    if (!cstr) return (struct str) {0};
    // Avoid strnlen() here: inlined calls with max > sizeof(lit) trigger
    // GCC -Wstringop-overread under -O1/ASan even when cstr is NUL-terminated.
    size_t len = 0;
    while (len < max && cstr[len]) len++;
    return make_str(cstr, len);
}

#define str_lit(lit) ((struct str) { .str = ("" lit), .len = sizeof("" lit) - 1 })

// Safe printf("%.*s") argument pair (clamped precision, nullptr-safe).
// Evaluates `s` twice; pass a local `struct str` variable.
#define str_fmt_n(s, max) \
    (int) locus_min((s).len, locus_min((size_t) (max), (size_t) INT_MAX)), \
    ((s).str ? (s).str : "")
#define str_fmt(s) str_fmt_n((s), 256)

[[nodiscard]] inline struct str str_nil(void) { return (struct str) {0}; }
[[nodiscard]] inline bool str_is_nil(struct str s) { return !s.str && !s.len; }
[[nodiscard]] inline bool str_empty(struct str s) { return !s.len; }

// slicing & trimming
[[nodiscard]] struct str str_slice(struct str s, size_t start, size_t end);
[[nodiscard]] struct str str_sub(struct str s, size_t pos, size_t len);
[[nodiscard]] struct str str_head(struct str s, size_t n);
[[nodiscard]] struct str str_tail(struct str s, size_t n);
[[nodiscard]] struct str str_drop_head(struct str s, size_t n);
[[nodiscard]] struct str str_drop_tail(struct str s, size_t n);

[[nodiscard]] struct str str_trim_left(struct str s);
[[nodiscard]] struct str str_trim_right(struct str s);
[[nodiscard]] struct str str_trim(struct str s);
[[nodiscard]] struct str str_trim_left_char(struct str s, char c);
[[nodiscard]] struct str str_trim_right_char(struct str s, char c);
[[nodiscard]] struct str str_strip_prefix(struct str s, struct str prefix);
[[nodiscard]] struct str str_strip_suffix(struct str s, struct str suffix);
[[nodiscard]] struct str str_strip_suffix_ci(struct str s, struct str suffix);

// comparison, search, & hashing
[[nodiscard]] int str_cmp(struct str lhs, struct str rhs);
[[nodiscard]] bool str_eq(struct str lhs, struct str rhs);
[[nodiscard]] int str_cmp_ci(struct str lhs, struct str rhs);
[[nodiscard]] int str_cmp_ci_tie(struct str lhs, struct str rhs);
[[nodiscard]] bool str_eq_ci(struct str lhs, struct str rhs);

[[nodiscard]] bool str_starts_with(struct str s, struct str prefix);
[[nodiscard]] bool str_starts_with_ci(struct str s, struct str prefix);
[[nodiscard]] bool str_ends_with(struct str s, struct str suffix);
[[nodiscard]] bool str_ends_with_ci(struct str s, struct str suffix);
[[nodiscard]] bool str_contains(struct str s, struct str needle);
[[nodiscard]] bool str_contains_ci(struct str s, struct str needle);
[[nodiscard]] uint64_t str_alnum_mask_ci(struct str s);
[[nodiscard]] size_t str_osa_dist_ci(struct str a, struct str b, size_t max_dist);
[[nodiscard]] inline bool str_has_char(struct str s, char c)
{
    return s.len && memchr(s.str, (unsigned char) c, s.len) != nullptr;
}

[[nodiscard]] size_t str_find(struct str s, struct str needle);
[[nodiscard]] size_t str_find_char(struct str s, char c);
[[nodiscard]] size_t str_rfind_char(struct str s, char c);
[[nodiscard]] size_t str_skip_spaces(struct str s);

[[nodiscard]] static inline hash_val str_hash_seed(hash_val seed, struct str s)
{
    return s.len ? hash_bytes(seed, s.str, s.len) : seed;
}

[[nodiscard]] static inline hash_val str_hash(struct str s)
{
    return str_hash_seed(hash_init(), s);
}

[[nodiscard]] hash_val str_hash_ci(struct str s);

[[nodiscard]] static inline uint64_t str_hash_key(struct str s)
{
    hash_val h = str_hash(s);
    return h ? (uint64_t) h : 1ULL;
}

[[nodiscard]] static inline uint64_t str_hash_key_ci(struct str s)
{
    hash_val h = str_hash_ci(s);
    return h ? (uint64_t) h : 1ULL;
}

#define str_hash_lit(lit) str_hash(str_lit(lit))

// non-allocating splitting & iteration
struct str_split
{
    bool ok;
    struct str head;
    struct str tail;
};

[[nodiscard]] struct str_split str_cut_char(struct str s, char delim);
[[nodiscard]] struct str_split str_rcut_char(struct str s, char delim);
[[nodiscard]] struct str_split str_cut_str(struct str s, struct str delim);
bool str_next_line(struct str *it, struct str *line);
bool str_next_token(struct str *it, char delim, struct str *tok);

typedef arr(struct str) str_arr;
[[nodiscard]] size_t str_arr_find(const str_arr *, struct str needle, bool ci);
bool str_arr_push_unique(str_arr *, struct str s, bool ci);


// -----------------------------------------------------------------------------
// strbuf (owned growable NUL-terminated buffer; {0} is valid empty)
// -----------------------------------------------------------------------------

struct strbuf
{
    size_t len, cap;
    char *str;
};
static_assert(sizeof(struct strbuf) == 24);

void strbuf_init(struct strbuf *, size_t cap);
void strbuf_reserve(struct strbuf *, size_t cap);
void strbuf_free(struct strbuf *);
[[nodiscard]] struct strbuf strbuf_clone(const struct strbuf *);
[[nodiscard]] struct strbuf strbuf_from(struct str);
struct strbuf *strbuf_clear(struct strbuf *);

[[nodiscard]] inline size_t strbuf_len(const struct strbuf *buf) { return buf->len; }
[[nodiscard]] inline size_t strbuf_cap(const struct strbuf *buf) { return buf->cap; }
[[nodiscard]] inline bool strbuf_empty(const struct strbuf *buf) { return !buf->len; }

[[nodiscard]] inline const char *strbuf_cstr(const struct strbuf *buf)
{
    return buf->str ? buf->str : "";
}

[[nodiscard]] inline struct str strbuf_str(const struct strbuf *buf)
{
    return make_str(strbuf_cstr(buf), buf->len);
}

[[nodiscard]] bool strbuf_aliases(const struct strbuf *buf, const char *ptr);
[[nodiscard]] struct str strbuf_unalias(
        const struct strbuf *buf, struct str s, struct strbuf *copy);

[[nodiscard]] char *strbuf_grow_tail(struct strbuf *, size_t extra);
void strbuf_commit(struct strbuf *, size_t written);
void strbuf_trunc(struct strbuf *, size_t len);

// assignment, appending, formatting, & editing
void strbuf_set(struct strbuf *, struct str);
void strbuf_set_cstr(struct strbuf *, const char *);
void strbuf_push(struct strbuf *, char c);
void strbuf_append(struct strbuf *, struct str);
void strbuf_append_cstr(struct strbuf *, const char *);
void strbuf_append_n(struct strbuf *, char c, size_t count);

[[gnu::format(printf, 2, 3)]]
const char *strbuf_fmt(struct strbuf *, const char *fmt, ...);
[[gnu::format(printf, 2, 0)]]
const char *strbuf_vfmt(struct strbuf *, const char *fmt, va_list);

[[gnu::format(printf, 2, 3)]]
const char *strbuf_setf(struct strbuf *, const char *fmt, ...);
[[gnu::format(printf, 2, 0)]]
const char *strbuf_vsetf(struct strbuf *, const char *fmt, va_list);

void strbuf_insert(struct strbuf *, size_t pos, struct str);
void strbuf_insert_char(struct strbuf *, size_t pos, char c);
void strbuf_erase(struct strbuf *, size_t pos, size_t len);
void strbuf_replace(struct strbuf *, size_t pos, size_t len, struct str repl);

void strbuf_to_upper(struct strbuf *);
void strbuf_to_lower(struct strbuf *);

typedef arr(struct strbuf) strbuf_arr;
void strbuf_arr_clear(strbuf_arr *);
void strbuf_arr_erase(strbuf_arr *, size_t ix);
void strbuf_arr_free(strbuf_arr *);
void strbuf_arr_copy(strbuf_arr *dst, const strbuf_arr *src);
[[nodiscard]] size_t strbuf_arr_find(const strbuf_arr *, struct str needle, bool ci);
bool strbuf_arr_push_unique(strbuf_arr *, struct str s, bool ci);


// -----------------------------------------------------------------------------
// conversions & char helpers
// -----------------------------------------------------------------------------

size_t str_utoa(uint64_t val, char *dst, size_t len);
size_t str_utox(uint64_t val, char *dst, size_t len);
void strbuf_utoa(struct strbuf *, uint64_t val, size_t width);
void strbuf_utox(struct strbuf *, uint64_t val, size_t width);

// Shortest exact IEEE-754 binary64 decimal formatter (Ryū d2s; locale-independent).
// Finite values match shortest round-trip under C-locale strtod; non-finite
// values format as "nan", "inf", or "-inf"; -0.0 preserves "-0".
constexpr size_t str_f64_cap = 32;
size_t str_fmt_f64(double val, char *dst, size_t len);
const char *strbuf_f64(struct strbuf *, double val);

constexpr size_t str_scaled_len = 4;
size_t str_scaled(uint64_t val, char *dst, size_t len);
size_t str_scaled_f(double val, char *dst, size_t len);
const char *strbuf_scaled(struct strbuf *, uint64_t val);
const char *strbuf_scaled_f(struct strbuf *, double val);

// prefix parsers (return bytes consumed for token/lexer)
size_t str_atod(struct str src, int64_t *dst);
size_t str_atou(struct str src, uint64_t *dst);
size_t str_atox(struct str src, uint64_t *dst);

// strict full-string parsers (reject trailing chars and overflow)
[[nodiscard]] bool str_parse_i64(struct str src, int64_t *dst);
[[nodiscard]] bool str_parse_u64(struct str src, uint64_t *dst);
[[nodiscard]] bool str_parse_hex(struct str src, uint64_t *dst);
[[nodiscard]] bool str_parse_f64(struct str src, double *dst);

inline char str_hexchar(uint8_t val)
{
    val &= 0xF;
    return val < 0xA ? '0' + val : 'A' + (val - 0xA);
}

inline uint8_t str_charhex(char val)
{
    if (val >= '0' && val <= '9') return val - '0';
    if (val >= 'A' && val <= 'F') return 10 + (val - 'A');
    if (val >= 'a' && val <= 'f') return 10 + (val - 'a');
    return 0xFF;
}

inline bool str_is_number(char c)
{
    switch (c)
    {
    case '-': case 'x':
    case '0'...'9':
    case 'a'...'f':
    case 'A'...'F':
        return true;

    default: return false;
    }
}

inline bool str_is_vowel(char c)
{
    switch (c)
    {
    case 'a': case 'e': case 'i': case 'o': case 'u': case 'y':
    case 'A': case 'E': case 'I': case 'O': case 'U': case 'Y':
        return true;
    default: return false;
    }
}

inline bool str_is_upper_case(char c) { return c >= 'A' && c <= 'Z'; }
inline bool str_is_lower_case(char c) { return c >= 'a' && c <= 'z'; }
inline bool str_is_digit(char c) { return c >= '0' && c <= '9'; }
inline bool str_is_alpha(char c) { return str_is_upper_case(c) || str_is_lower_case(c); }
inline bool str_is_alnum(char c) { return str_is_alpha(c) || str_is_digit(c); }

inline char str_upper_case(char c) { return str_is_lower_case(c) ? c - 'a' + 'A' : c; }
inline char str_lower_case(char c) { return str_is_upper_case(c) ? c - 'A' + 'a' : c; }

inline void str_to_upper_case(char *str, size_t len)
{
    for (size_t i = 0; i < len; ++i)
        str[i] = str_upper_case(str[i]);
}

inline void str_to_lower_case(char *str, size_t len)
{
    for (size_t i = 0; i < len; ++i)
        str[i] = str_lower_case(str[i]);
}

inline bool str_is_space(char c) { return (unsigned char) c <= 0x20; }
inline bool str_is_ctrl(uint32_t cp) { return cp < 0x20 || cp == 0x7F; }

char str_keycode_shift(unsigned char c);


// -----------------------------------------------------------------------------
// utf8
// -----------------------------------------------------------------------------

constexpr uint32_t str_utf8_replacement = 0xFFFD;

[[nodiscard]] inline size_t str_utf8_len(uint32_t cp)
{
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0;
    if (cp <= 0x7F) return 1;
    if (cp <= 0x7FF) return 2;
    if (cp <= 0xFFFF) return 3;
    return 4;
}

uint32_t str_utf8_decode(const char **it, const char *end);
size_t str_utf8_encode(uint32_t cp, char out[4]);
size_t str_utf8_prev(struct str s, size_t pos);
size_t str_utf8_next(struct str s, size_t pos);
[[nodiscard]] struct str str_utf8_trunc(struct str s, size_t max_bytes);
size_t strbuf_push_utf8(struct strbuf *, uint32_t cp);
size_t strbuf_insert_utf8(struct strbuf *, size_t pos, uint32_t cp);


// -----------------------------------------------------------------------------
// rowcol
// -----------------------------------------------------------------------------

struct rowcol { uint16_t row, col; };

[[nodiscard]] struct rowcol rowcol_from_str(struct str);
[[nodiscard]] struct rowcol rowcol_add(struct rowcol, struct rowcol);

[[nodiscard]] inline int rowcol_cmp(struct rowcol lhs, struct rowcol rhs)
{
    if (lhs.row != rhs.row) return lhs.row < rhs.row ? -1 : 1;
    if (lhs.col != rhs.col) return lhs.col < rhs.col ? -1 : 1;
    return 0;
}

[[nodiscard]] inline struct rowcol make_rowcol(uint16_t row, uint16_t col)
{
    return (struct rowcol) { .row = row, .col = col };
}
