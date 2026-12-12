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

extern inline size_t strbuf_len(const struct strbuf *buf);
extern inline size_t strbuf_cap(const struct strbuf *buf);
extern inline bool strbuf_empty(const struct strbuf *buf);
extern inline const char *strbuf_cstr(const struct strbuf *buf);
extern inline struct str strbuf_str(const struct strbuf *buf);

extern inline char str_hexchar(uint8_t val);
extern inline uint8_t str_charhex(char val);
extern inline bool str_is_number(char c);
extern inline bool str_is_vowel(char c);
extern inline bool str_is_upper_case(char c);
extern inline bool str_is_lower_case(char c);
extern inline bool str_is_digit(char c);
extern inline bool str_is_alpha(char c);
extern inline bool str_is_alnum(char c);
extern inline char str_upper_case(char c);
extern inline char str_lower_case(char c);
extern inline void str_to_upper_case(char *str, size_t len);
extern inline void str_to_lower_case(char *str, size_t len);
extern inline bool str_is_space(char c);
extern inline bool str_is_ctrl(uint32_t cp);

extern inline int rowcol_cmp(struct rowcol lhs, struct rowcol rhs);
extern inline struct rowcol make_rowcol(uint16_t row, uint16_t col);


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
    hash_val h = hash_fnv64_offset;
    for (size_t i = 0; i < s.len; ++i)
        h = (h ^ (uint8_t) str_lower_case(s.str[i])) * hash_fnv64_prime;
    return h;
}

bool str_contains(struct str s, struct str needle)
{
    return !needle.len || str_find(s, needle) < s.len;
}

bool str_contains_ci(struct str s, struct str needle)
{
    if (!needle.len) return true;
    if (s.len < needle.len) return false;

    for (size_t i = 0; i + needle.len <= s.len; ++i) {
        if (str_eq_ci(make_str(s.str + i, needle.len), needle))
            return true;
    }
    return false;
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
// strbuf
// -----------------------------------------------------------------------------

bool strbuf_aliases(const struct strbuf *buf, const char *ptr)
{
    if (!buf || !buf->str || !ptr) return false;

    uintptr_t base = (uintptr_t) buf->str;
    uintptr_t end = base + buf->cap;
    uintptr_t p = (uintptr_t) ptr;
    return p >= base && p < end;
}

struct str strbuf_unalias(
        const struct strbuf *buf, struct str s, struct strbuf *copy)
{
    assert(copy);
    if (!s.len || !strbuf_aliases(buf, s.str)) return s;
    strbuf_set(copy, s);
    return strbuf_str(copy);
}

void strbuf_init(struct strbuf *buf, size_t cap)
{
    *buf = (struct strbuf) {0};
    if (cap) strbuf_reserve(buf, cap);
}

void strbuf_reserve(struct strbuf *buf, size_t cap)
{
    if (cap <= buf->cap) return;
    buf->str = mem_realloc(buf->str, buf->cap, cap);
    buf->cap = cap;
}

void strbuf_free(struct strbuf *buf)
{
    if (!buf) return;
    mem_free(buf->str);
    *buf = (struct strbuf) {0};
}

struct strbuf strbuf_clone(const struct strbuf *buf)
{
    return strbuf_from(strbuf_str(buf));
}

struct strbuf strbuf_from(struct str s)
{
    struct strbuf buf = {0};
    if (s.len) strbuf_set(&buf, s);
    return buf;
}

struct strbuf *strbuf_clear(struct strbuf *buf)
{
    buf->len = 0;
    if (buf->str) buf->str[0] = '\0';
    return buf;
}

char *strbuf_grow_tail(struct strbuf *buf, size_t extra)
{
    size_t need = 0;
    if (unlikely(ckd_add(&need, buf->len, extra) || ckd_add(&need, need, 1)))
        abort();

    if (need > buf->cap) {
        size_t cap = buf->cap ? buf->cap : 32;
        while (cap < need) {
            if (unlikely(ckd_mul(&cap, cap, 2))) {
                cap = need;
                break;
            }
        }
        strbuf_reserve(buf, cap);
    }

    return buf->str + buf->len;
}

void strbuf_commit(struct strbuf *buf, size_t written)
{
    assert(buf->str);
    assert(written < buf->cap - buf->len);
    buf->len += written;
    buf->str[buf->len] = '\0';
}

void strbuf_trunc(struct strbuf *buf, size_t len)
{
    if (len >= buf->len) return;
    buf->len = len;
    if (buf->str) buf->str[buf->len] = '\0';
}

void strbuf_set(struct strbuf *buf, struct str s)
{
    if (!s.len) {
        strbuf_clear(buf);
        return;
    }

    size_t need = 0;
    if (unlikely(ckd_add(&need, s.len, 1))) abort();
    if (need > buf->cap) {
        size_t cap = buf->cap ? buf->cap : 32;
        while (cap < need) {
            if (unlikely(ckd_mul(&cap, cap, 2))) {
                cap = need;
                break;
            }
        }
        strbuf_reserve(buf, cap);
    }

    memmove(buf->str, s.str, s.len);
    buf->len = s.len;
    buf->str[buf->len] = '\0';
}

void strbuf_set_cstr(struct strbuf *buf, const char *cstr)
{
    strbuf_set(buf, make_str_cstr(cstr));
}

void strbuf_push(struct strbuf *buf, char c)
{
    *strbuf_grow_tail(buf, 1) = c;
    strbuf_commit(buf, 1);
}

void strbuf_append(struct strbuf *buf, struct str s)
{
    if (!s.len) return;
    assert(!strbuf_aliases(buf, s.str));

    char *dst = strbuf_grow_tail(buf, s.len);
    memcpy(dst, s.str, s.len);
    strbuf_commit(buf, s.len);
}

void strbuf_append_cstr(struct strbuf *buf, const char *cstr)
{
    strbuf_append(buf, make_str_cstr(cstr));
}

void strbuf_append_n(struct strbuf *buf, char c, size_t count)
{
    if (!count) return;
    char *dst = strbuf_grow_tail(buf, count);
    memset(dst, (unsigned char) c, count);
    strbuf_commit(buf, count);
}

[[gnu::format(printf, 3, 0)]]
static const char *strbuf_vfmt_mode(
        struct strbuf *buf, bool replace, const char *fmt, va_list args)
{
    va_list copy;
    va_copy(copy, args);

    char stack[256];
    int n = vsnprintf(stack, sizeof(stack), fmt, copy);
    va_end(copy);
    assert(n >= 0);

    size_t len = (size_t) n;
    size_t start = replace ? 0 : buf->len;

    if (len < sizeof(stack)) {
        struct str s = make_str(stack, len);
        if (replace) strbuf_set(buf, s);
        else strbuf_append(buf, s);
    }
    else {
        char *tmp = mem_array_alloc_t(*tmp, len + 1);
        int n2 = vsnprintf(tmp, len + 1, fmt, args);
        assert(n2 == n);

        struct str s = make_str(tmp, len);
        if (replace) strbuf_set(buf, s);
        else strbuf_append(buf, s);
        mem_free(tmp);
    }

    return buf->str ? buf->str + start : "";
}

const char *strbuf_vfmt(struct strbuf *buf, const char *fmt, va_list args)
{
    return strbuf_vfmt_mode(buf, false, fmt, args);
}

const char *strbuf_fmt(struct strbuf *buf, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const char *ret = strbuf_vfmt(buf, fmt, args);
    va_end(args);
    return ret;
}

const char *strbuf_vsetf(struct strbuf *buf, const char *fmt, va_list args)
{
    return strbuf_vfmt_mode(buf, true, fmt, args);
}

const char *strbuf_setf(struct strbuf *buf, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const char *ret = strbuf_vsetf(buf, fmt, args);
    va_end(args);
    return ret;
}

void strbuf_replace(struct strbuf *buf, size_t pos, size_t len, struct str repl)
{
    assert(pos <= buf->len);
    assert(!repl.len || !strbuf_aliases(buf, repl.str));
    len = locus_min(len, buf->len - pos);

    size_t tail_len = buf->len - (pos + len);
    if (repl.len > len) (void) strbuf_grow_tail(buf, repl.len - len);

    if (tail_len && repl.len != len)
        memmove(buf->str + pos + repl.len, buf->str + pos + len, tail_len);

    if (repl.len)
        memcpy(buf->str + pos, repl.str, repl.len);

    buf->len = pos + repl.len + tail_len;
    if (buf->str) buf->str[buf->len] = '\0';
}

void strbuf_insert(struct strbuf *buf, size_t pos, struct str s)
{
    strbuf_replace(buf, pos, 0, s);
}

void strbuf_insert_char(struct strbuf *buf, size_t pos, char c)
{
    strbuf_replace(buf, pos, 0, make_str(&c, 1));
}

void strbuf_erase(struct strbuf *buf, size_t pos, size_t len)
{
    strbuf_replace(buf, pos, len, str_nil());
}

void strbuf_to_upper(struct strbuf *buf)
{
    if (buf->len) str_to_upper_case(buf->str, buf->len);
}

void strbuf_to_lower(struct strbuf *buf)
{
    if (buf->len) str_to_lower_case(buf->str, buf->len);
}


// -----------------------------------------------------------------------------
// conversions & parsers
// -----------------------------------------------------------------------------

size_t str_utoa(uint64_t val, char *dst, size_t len)
{
    if (!len) return 0;
    size_t i = 0;
    for (; i < len; ++i, val /= 10)
        dst[len - i - 1] = '0' + (val % 10);
    return i;
}

size_t str_utox(uint64_t val, char *dst, size_t len)
{
    if (!len) return 0;
    size_t i = 0;
    for (; i < len; ++i, val >>= 4)
        dst[len - i - 1] = str_hexchar(val);
    return i;
}

void strbuf_utoa(struct strbuf *buf, uint64_t val, size_t width)
{
    if (!width) {
        strbuf_fmt(buf, "%lu", val);
        return;
    }
    char *dst = strbuf_grow_tail(buf, width);
    size_t n = str_utoa(val, dst, width);
    strbuf_commit(buf, n);
}

void strbuf_utox(struct strbuf *buf, uint64_t val, size_t width)
{
    if (!width) {
        strbuf_fmt(buf, "%lX", val);
        return;
    }
    char *dst = strbuf_grow_tail(buf, width);
    size_t n = str_utox(val, dst, width);
    strbuf_commit(buf, n);
}

size_t str_scaled(uint64_t val, char *dst, size_t len)
{
    assert(len >= str_scaled_len);
    static constexpr char units[] = " KMG?";
    constexpr size_t units_cap = sizeof(units) - 2;

    size_t unit = 0;
    while (val >= 1000) {
        val /= 1000;
        unit++;
    }
    unit = locus_min(unit, units_cap);

    dst[3] = units[unit];
    dst[2] = '0' + (val % 10);
    dst[1] = '0' + ((val / 10) % 10);
    dst[0] = '0' + ((val / 100) % 10);

    if (dst[0] == '0') {
        dst[0] = ' ';
        if (dst[1] == '0') dst[1] = ' ';
    }

    return str_scaled_len;
}

const char *strbuf_scaled(struct strbuf *buf, uint64_t val)
{
    size_t old_len = buf->len;
    char *dst = strbuf_grow_tail(buf, str_scaled_len);
    size_t n = str_scaled(val, dst, str_scaled_len);
    strbuf_commit(buf, n);
    return buf->str + old_len;
}

size_t str_scaled_f(double val, char *dst, size_t len)
{
    assert(val >= 0);

    static constexpr char units[] = "?num KMG?";
    constexpr ssize_t units_zero = 4;
    constexpr ssize_t units_cap = sizeof(units) - 2;

    ssize_t unit = units_zero;
    if (isfinite(val)) {
        for (; val && val < 1.0; --unit) val *= 1000;
        for (; val && val >= 1000.0; ++unit) val /= 1000;
        unit = locus_bound(unit, (ssize_t) 0, units_cap);
    }
    else {
        unit = units_cap;
    }

    if (!len) return 0;
    int n = snprintf(dst, len, "%6.2lf%c", val, units[unit]);
    assert(n >= 0);
    return (size_t) n >= len ? len - 1 : (size_t) n;
}

const char *strbuf_scaled_f(struct strbuf *buf, double val)
{
    char tmp[32];
    size_t n = str_scaled_f(val, tmp, sizeof(tmp));
    size_t old_len = buf->len;
    strbuf_append(buf, make_str(tmp, n));
    return buf->str ? buf->str + old_len : "";
}

size_t str_atod(struct str src, int64_t *dst)
{
    *dst = 0;
    if (!src.len) return 0;

    size_t i = 0;
    bool neg = false;
    if (src.str[0] == '-') { neg = true; i++; }

    uint64_t acc = 0;
    size_t digits = 0;
    for (; i < src.len && (src.str[i] >= '0' && src.str[i] <= '9'); ++i, ++digits)
        acc = acc * 10 + (uint64_t) (src.str[i] - '0');

    if (!digits) return 0;
    *dst = (int64_t) (neg ? -acc : acc);
    return i;
}

size_t str_atox(struct str src, uint64_t *dst)
{
    *dst = 0;
    if (!src.len) return 0;

    size_t prefix = 0;
    if (src.len >= 2 && src.str[0] == '0' && src.str[1] == 'x')
        prefix = 2;

    size_t i = 0;
    uint8_t hex = 0;
    for (; prefix + i < src.len && (hex = str_charhex(src.str[prefix + i])) != 0xFF; ++i)
        *dst = (*dst << 4) | hex;

    return i ? prefix + i : 0;
}

size_t str_atou(struct str src, uint64_t *dst)
{
    if (src.len >= 2 && src.str[0] == '0' && src.str[1] == 'x')
        return str_atox(src, dst);

    *dst = 0;
    size_t i = 0;
    for (; i < src.len && (src.str[i] >= '0' && src.str[i] <= '9'); ++i)
        *dst = *dst * 10 + (uint64_t) (src.str[i] - '0');
    return i;
}

bool str_parse_i64(struct str src, int64_t *dst)
{
    *dst = 0;
    if (!src.len) return false;

    size_t i = 0;
    bool neg = false;
    if (src.str[0] == '-') { neg = true; i = 1; }
    if (i == src.len) return false;

    int64_t acc = 0;
    for (; i < src.len; ++i) {
        char c = src.str[i];
        if (c < '0' || c > '9') return false;

        int64_t digit = c - '0';
        if (ckd_mul(&acc, acc, 10)) return false;
        if (neg) {
            if (ckd_sub(&acc, acc, digit)) return false;
        }
        else {
            if (ckd_add(&acc, acc, digit)) return false;
        }
    }

    *dst = acc;
    return true;
}

bool str_parse_u64(struct str src, uint64_t *dst)
{
    *dst = 0;
    if (!src.len) return false;

    if (src.len >= 2 && src.str[0] == '0' && src.str[1] == 'x')
        return str_parse_hex(src, dst);

    uint64_t acc = 0;
    for (size_t i = 0; i < src.len; ++i) {
        char c = src.str[i];
        if (c < '0' || c > '9') return false;
        if (ckd_mul(&acc, acc, 10) || ckd_add(&acc, acc, (uint64_t) (c - '0')))
            return false;
    }

    *dst = acc;
    return true;
}

bool str_parse_hex(struct str src, uint64_t *dst)
{
    *dst = 0;
    if (!src.len) return false;

    size_t i = 0;
    if (src.len >= 2 && src.str[0] == '0' && src.str[1] == 'x')
        i = 2;
    if (i == src.len) return false;

    uint64_t acc = 0;
    for (; i < src.len; ++i) {
        uint8_t hex = str_charhex(src.str[i]);
        if (hex == 0xFF) return false;
        if (ckd_mul(&acc, acc, 16) || ckd_add(&acc, acc, hex))
            return false;
    }

    *dst = acc;
    return true;
}

bool str_parse_f64(struct str src, double *dst)
{
    *dst = 0.0;
    if (!src.len) return false;

    char buf[128] = {0};
    if (src.len >= sizeof(buf)) return false;
    if (str_is_space(src.str[0]) || memchr(src.str, '\0', src.len)) return false;

    const char *p = (src.str[0] == '-' || src.str[0] == '+') ? src.str + 1 : src.str;
    size_t plen = src.len - (size_t) (p - src.str);
    if (plen >= 2 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) return false;

    memcpy(buf, src.str, src.len);
    buf[src.len] = '\0';

    char *end = nullptr;
    double val = strtod(buf, &end);
    if (end != buf + src.len || !isfinite(val)) return false;

    *dst = val;
    return true;
}

char str_keycode_shift(unsigned char c)
{
    static constexpr char str_keycode_shift_map[] = {
        ['a'] = 'A', ['b'] = 'B', ['c'] = 'C', ['d'] = 'D', ['e'] = 'E',
        ['f'] = 'F', ['g'] = 'G', ['h'] = 'H', ['i'] = 'I', ['j'] = 'J',
        ['k'] = 'K', ['l'] = 'L', ['m'] = 'M', ['n'] = 'N', ['o'] = 'O',
        ['p'] = 'P', ['q'] = 'Q', ['r'] = 'R', ['s'] = 'S', ['t'] = 'T',
        ['u'] = 'U', ['v'] = 'V', ['w'] = 'W', ['x'] = 'X', ['y'] = 'Y',
        ['z'] = 'Z',

        ['`'] = '~', ['1'] = '!', ['2'] = '@', ['3'] = '#', ['4'] = '$',
        ['5'] = '%', ['6'] = '^', ['7'] = '&', ['8'] = '*', ['9'] = '(',
        ['0'] = ')', ['-'] = '_', ['='] = '+',

        ['['] = '{', [']'] = '}', [';'] = ':', [','] = '<', ['.'] = '>',
        ['/'] = '?', ['\\'] = '|', ['\''] = '\"',
    };

    if (c >= array_len(str_keycode_shift_map)) return c;
    char result = str_keycode_shift_map[c];
    return result ? result : c;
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

size_t strbuf_push_utf8(struct strbuf *buf, uint32_t cp)
{
    char utf8[4];
    size_t len = str_utf8_encode(cp, utf8);
    if (len) strbuf_append(buf, make_str(utf8, len));
    return len;
}

size_t strbuf_insert_utf8(struct strbuf *buf, size_t pos, uint32_t cp)
{
    char utf8[4];
    size_t len = str_utf8_encode(cp, utf8);
    if (len) strbuf_insert(buf, pos, make_str(utf8, len));
    return len;
}


// -----------------------------------------------------------------------------
// rowcol
// -----------------------------------------------------------------------------

struct rowcol rowcol_from_str(struct str s)
{
    struct rowcol rc = {0};
    if (!s.len) return rc;

    size_t ix = s.len - 1;
    for (; ix < s.len; --ix, ++rc.col)
        if (unlikely(s.str[ix] == '\n')) break;

    for (; ix < s.len; --ix)
        if (unlikely(s.str[ix] == '\n')) rc.row++;

    return rc;
}

struct rowcol rowcol_add(struct rowcol lhs, struct rowcol rhs)
{
    return (struct rowcol) {
        .row = (uint16_t) (lhs.row + rhs.row),
        .col = (uint16_t) (rhs.row ? rhs.col : lhs.col + rhs.col),
    };
}
