/* str_conv.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2020
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// inline externs
// -----------------------------------------------------------------------------

extern inline char str_hexchar(uint8_t val);
extern inline uint8_t str_charhex(char val);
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
