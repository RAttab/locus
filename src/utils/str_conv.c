/* str_conv.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2020
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// inline externs
// -----------------------------------------------------------------------------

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
    else unit = units_cap;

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
    if (str_is_space(src.str[0]) || memchr(src.str, '\0', src.len)) return false;

    const char *p = (src.str[0] == '-' || src.str[0] == '+') ? src.str + 1 : src.str;
    size_t plen = src.len - (size_t) (p - src.str);
    if (plen >= 2 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) return false;

    char buf[128] = {0};
    locus_cleanup(strbuf_free) struct strbuf heap = {0};
    const char *cstr = nullptr;
    if (src.len < sizeof(buf)) {
        memcpy(buf, src.str, src.len);
        buf[src.len] = '\0';
        cstr = buf;
    }
    else {
        strbuf_set(&heap, src);
        cstr = strbuf_cstr(&heap);
    }

    char *end = nullptr;
    double val = strtod(cstr, &end);
    if (end != cstr + src.len || !isfinite(val)) return false;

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
