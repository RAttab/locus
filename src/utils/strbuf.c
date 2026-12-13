/* strbuf.c
   Rémi Attab (remi.attab@gmail.com), 09 Dec 2020
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// inline externs
// -----------------------------------------------------------------------------

extern inline size_t strbuf_len(const struct strbuf *buf);
extern inline size_t strbuf_cap(const struct strbuf *buf);
extern inline bool strbuf_empty(const struct strbuf *buf);
extern inline const char *strbuf_cstr(const struct strbuf *buf);
extern inline struct str strbuf_str(const struct strbuf *buf);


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

static void strbuf_ensure_cap(struct strbuf *buf, size_t need)
{
    if (need <= buf->cap) return;
    size_t cap = buf->cap ? buf->cap : 32;
    while (cap < need) {
        if (unlikely(ckd_mul(&cap, cap, 2))) {
            cap = need;
            break;
        }
    }
    strbuf_reserve(buf, cap);
}

char *strbuf_grow_tail(struct strbuf *buf, size_t extra)
{
    size_t need = 0;
    if (unlikely(ckd_add(&need, buf->len, extra) || ckd_add(&need, need, 1)))
        abort();

    strbuf_ensure_cap(buf, need);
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
    strbuf_ensure_cap(buf, need);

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
// strbuf_arr & str_arr
// -----------------------------------------------------------------------------

void strbuf_arr_clear(strbuf_arr *a)
{
    if (!a) return;
    for (size_t i = 0; i < a->len; ++i)
        strbuf_free(&a->v[i]);
    arr_clear(a);
}

void strbuf_arr_erase(strbuf_arr *a, size_t ix)
{
    assert(a && ix < a->len);
    strbuf_free(&a->v[ix]);
    arr_erase(a, ix);
    a->v[a->len] = (struct strbuf) {0};
}

void strbuf_arr_free(strbuf_arr *a)
{
    if (!a) return;
    strbuf_arr_clear(a);
    arr_free(a);
}

void strbuf_arr_copy(strbuf_arr *dst, const strbuf_arr *src)
{
    assert(dst && src);
    if (dst == src) return;
    strbuf_arr_clear(dst);
    if (!src->len) return;
    arr_reserve(dst, src->len);
    for (size_t i = 0; i < src->len; ++i)
        arr_push(dst, strbuf_clone(&src->v[i]));
}

size_t strbuf_arr_find(const strbuf_arr *a, struct str needle, bool ci)
{
    if (!a) return SIZE_MAX;
    for (size_t i = 0; i < a->len; ++i) {
        struct str cur = strbuf_str(&a->v[i]);
        if (ci ? str_eq_ci(cur, needle) : str_eq(cur, needle))
            return i;
    }
    return SIZE_MAX;
}

bool strbuf_arr_push_unique(strbuf_arr *a, struct str s, bool ci)
{
    assert(a);
    if (strbuf_arr_find(a, s, ci) != SIZE_MAX) return false;
    arr_push(a, strbuf_from(s));
    return true;
}

size_t str_arr_find(const str_arr *a, struct str needle, bool ci)
{
    if (!a) return SIZE_MAX;
    for (size_t i = 0; i < a->len; ++i) {
        if (ci ? str_eq_ci(a->v[i], needle) : str_eq(a->v[i], needle))
            return i;
    }
    return SIZE_MAX;
}

bool str_arr_push_unique(str_arr *a, struct str s, bool ci)
{
    assert(a);
    if (str_arr_find(a, s, ci) != SIZE_MAX) return false;
    arr_push(a, s);
    return true;
}
