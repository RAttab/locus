/* fs_path.c
   Rémi Attab (remi.attab@gmail.com), 31 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static bool fs_cstr(struct strbuf *dst, struct str path)
{
    if (!path_is_valid(path)) {
        errno = EINVAL;
        return false;
    }
    strbuf_set(dst, path);
    return true;
}

static struct str fs_strip_trailing_slashes(struct str s)
{
    struct str trimmed = str_trim_right_char(s, '/');
    return trimmed.len ? trimmed : (s.len ? str_lit("/") : s);
}


// -----------------------------------------------------------------------------
// path
// -----------------------------------------------------------------------------

struct str path_home(void)
{
    return make_str_cstr(getenv("HOME"));
}

bool path_cwd(struct strbuf *dst)
{
    assert(dst);
    constexpr size_t max_cap = 65536;

    if (dst->cap > max_cap) {
        strbuf_clear(dst);
        if (getcwd(dst->str, dst->cap)) {
            dst->len = strnlen(dst->str, dst->cap);
            return true;
        }
        return false;
    }

    for (size_t cap = locus_max(dst->cap, (size_t) 256); cap <= max_cap; cap *= 2) {
        strbuf_clear(dst);
        strbuf_reserve(dst, cap);
        if (getcwd(dst->str, dst->cap)) {
            dst->len = strnlen(dst->str, dst->cap);
            return true;
        }
        if (errno != ERANGE) break;
    }

    int saved = errno;
    strbuf_clear(dst);
    errno = saved;
    return false;
}

bool path_is_valid_name(struct str name)
{
    if (!name.len || !name.str) return false;
    if (str_eq(name, str_lit(".")) || str_eq(name, str_lit(".."))) return false;
    return !str_has_char(name, '/') && !str_has_char(name, '\0');
}

bool path_expand_home(struct strbuf *dst, struct str path)
{
    assert(dst);
    locus_cleanup(strbuf_free) struct strbuf copy = {0};
    path = strbuf_unalias(dst, path, &copy);

    if (!path_is_valid(path)) {
        strbuf_clear(dst);
        errno = EINVAL;
        return false;
    }

    if (str_eq(path, str_lit("~")) || str_starts_with(path, str_lit("~/"))) {
        struct str home = path_home();
        if (str_empty(home)) {
            strbuf_clear(dst);
            errno = ENOENT;
            return false;
        }
        if (path.len == 1) strbuf_set(dst, home);
        else {
            struct str rest = str_trim_left_char(str_drop_head(path, 2), '/');
            path_join(dst, home, rest);
        }
        return true;
    }

    strbuf_set(dst, path);
    return true;
}

static void fs_norm_pop(struct strbuf *dst, bool abs, size_t *depth)
{
    if (*depth > 0) {
        while (dst->len > (size_t) abs && dst->str[dst->len - 1] != '/')
            dst->len--;
        if (dst->len > (size_t) abs) dst->len--;
        dst->str[dst->len] = '\0';
        (*depth)--;
    }
    else if (!abs) {
        if (dst->len) strbuf_push(dst, '/');
        strbuf_append(dst, str_lit(".."));
    }
}

void path_normalize(struct strbuf *dst, struct str path)
{
    assert(dst);
    locus_cleanup(strbuf_free) struct strbuf copy = {0};
    path = strbuf_unalias(dst, path, &copy);

    strbuf_clear(dst);
    if (str_empty(path)) return;

    strbuf_reserve(dst, path.len + 1);
    bool abs = path.str[0] == '/';
    if (abs) strbuf_push(dst, '/');

    size_t i = 0;
    size_t depth = 0;
    while (i < path.len) {
        while (i < path.len && path.str[i] == '/') i++;
        if (i >= path.len) break;

        size_t start = i;
        while (i < path.len && path.str[i] != '/') i++;
        struct str seg = make_str(path.str + start, i - start);

        if (str_eq(seg, str_lit("."))) continue;
        if (str_eq(seg, str_lit(".."))) {
            fs_norm_pop(dst, abs, &depth);
            continue;
        }

        if (dst->len > (size_t) abs) strbuf_push(dst, '/');
        strbuf_append(dst, seg);
        depth++;
    }

    if (!dst->len && !abs) strbuf_push(dst, '.');
}

void path_join(struct strbuf *dst, struct str base, struct str sub)
{
    assert(dst);
    locus_cleanup(strbuf_free) struct strbuf base_copy = {0};
    locus_cleanup(strbuf_free) struct strbuf sub_copy = {0};
    base = strbuf_unalias(dst, base, &base_copy);
    sub = strbuf_unalias(dst, sub, &sub_copy);

    if (sub.len && sub.str[0] == '/') { strbuf_set(dst, sub); return; }
    if (str_empty(base)) { strbuf_set(dst, sub); return; }
    if (str_empty(sub)) { strbuf_set(dst, base); return; }

    base = fs_strip_trailing_slashes(base);
    strbuf_clear(dst);
    strbuf_reserve(dst, base.len + 1 + sub.len + 1);
    strbuf_append(dst, base);
    if (base.len != 1 || base.str[0] != '/')
        strbuf_push(dst, '/');
    strbuf_append(dst, sub);
}

struct str path_parent(struct str path)
{
    struct str s = fs_strip_trailing_slashes(path);
    if (!s.len) return str_lit(".");
    if (s.len == 1 && s.str[0] == '/') return str_lit("/");

    size_t slash = str_rfind_char(s, '/');
    if (slash == s.len) return str_lit(".");

    struct str head = str_trim_right_char(str_head(s, slash), '/');
    return head.len ? head : str_lit("/");
}

struct str path_base(struct str path)
{
    struct str s = fs_strip_trailing_slashes(path);
    if (!s.len) return str_nil();
    if (s.len == 1 && s.str[0] == '/') return str_lit("/");

    struct str_split cut = str_rcut_char(s, '/');
    return cut.ok ? cut.tail : s;
}

struct str path_ext(struct str path)
{
    struct str base = path_base(path);
    if (!base.len || str_eq(base, str_lit("/"))) return str_nil();

    size_t dot = str_rfind_char(base, '.');
    if (dot == base.len || dot == 0 || dot + 1 == base.len)
        return str_nil();
    return str_drop_head(base, dot);
}

struct str path_stem(struct str path)
{
    struct str base = path_base(path);
    struct str ext = path_ext(base);
    return ext.len ? str_head(base, base.len - ext.len) : base;
}

bool path_has_ext(struct str path, struct str ext)
{
    if (str_empty(ext)) return true;
    ext = str_strip_prefix(ext, str_lit("."));
    if (str_empty(ext)) return false;

    struct str base = path_base(path);
    return base.len > ext.len + 1 &&
           base.str[base.len - ext.len - 1] == '.' &&
           str_eq_ci(str_tail(base, ext.len), ext);
}

bool path_rel(struct strbuf *dst, struct str base, struct str path)
{
    assert(dst);
    locus_cleanup(strbuf_free) struct strbuf base_copy = {0};
    locus_cleanup(strbuf_free) struct strbuf path_copy = {0};
    base = strbuf_unalias(dst, base, &base_copy);
    path = strbuf_unalias(dst, path, &path_copy);

    if (!path_is_valid(base) || !path_is_valid(path) ||
        path_is_abs(base) != path_is_abs(path)) {
        strbuf_clear(dst);
        errno = EINVAL;
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf nb = {0};
    locus_cleanup(strbuf_free) struct strbuf np = {0};
    path_normalize(&nb, base);
    path_normalize(&np, path);

    struct str b = strbuf_str(&nb);
    struct str p = strbuf_str(&np);
    if (str_eq(b, str_lit("..")) || str_starts_with(b, str_lit("../"))) {
        strbuf_clear(dst);
        errno = EINVAL;
        return false;
    }

    if (str_eq(b, str_lit("."))) b = str_nil();
    if (str_eq(p, str_lit("."))) p = str_nil();

    struct str b_seg = {0}, p_seg = {0};
    bool has_b = str_next_token(&b, '/', &b_seg);
    bool has_p = str_next_token(&p, '/', &p_seg);
    while (has_b && has_p && str_eq(b_seg, p_seg)) {
        has_b = str_next_token(&b, '/', &b_seg);
        has_p = str_next_token(&p, '/', &p_seg);
    }

    strbuf_clear(dst);
    while (has_b) {
        if (dst->len) strbuf_push(dst, '/');
        strbuf_append(dst, str_lit(".."));
        has_b = str_next_token(&b, '/', &b_seg);
    }
    while (has_p) {
        if (dst->len) strbuf_push(dst, '/');
        strbuf_append(dst, p_seg);
        has_p = str_next_token(&p, '/', &p_seg);
    }
    if (!dst->len) strbuf_push(dst, '.');
    return true;
}

bool path_realpath(struct strbuf *dst, struct str path)
{
    assert(dst);
    locus_cleanup(strbuf_free) struct strbuf copy = {0};
    path = strbuf_unalias(dst, path, &copy);

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) {
        int saved = errno;
        strbuf_clear(dst);
        errno = saved;
        return false;
    }

    char *resolved = realpath(strbuf_cstr(&cpath), nullptr);
    if (!resolved) {
        int saved = errno;
        strbuf_clear(dst);
        errno = saved;
        return false;
    }

    strbuf_set_cstr(dst, resolved);
    free(resolved);
    return true;
}

bool path_is_dir(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;

    struct stat st = {0};
    return stat(strbuf_cstr(&cpath), &st) == 0 && S_ISDIR(st.st_mode);
}

bool path_is_file(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;

    struct stat st = {0};
    return stat(strbuf_cstr(&cpath), &st) == 0 && S_ISREG(st.st_mode);
}

static void fs_resolve_abs(struct strbuf *dst, struct str dir)
{
    if (dir.len && dir.str[0] == '/') { path_normalize(dst, dir); return; }

    locus_cleanup(strbuf_free) struct strbuf cwd = {0};
    if (!path_cwd(&cwd)) { path_normalize(dst, dir); return; }

    if (str_eq(dir, str_lit("."))) path_normalize(dst, strbuf_str(&cwd));
    else {
        path_join(dst, strbuf_str(&cwd), dir);
        path_normalize(dst, strbuf_str(dst));
    }
}

bool path_resolve_dir(struct strbuf *dst, struct str dir, struct str fallback)
{
    assert(dst);
    locus_cleanup(strbuf_free) struct strbuf dir_copy = {0};
    locus_cleanup(strbuf_free) struct strbuf fb_copy = {0};
    dir = strbuf_unalias(dst, dir, &dir_copy);
    fallback = strbuf_unalias(dst, fallback, &fb_copy);

    if (!str_empty(dir) && path_is_dir(dir)) { fs_resolve_abs(dst, dir); return true; }
    if (!str_empty(fallback) && path_is_dir(fallback)) { fs_resolve_abs(dst, fallback); return true; }

    locus_cleanup(strbuf_free) struct strbuf cwd = {0};
    if (path_cwd(&cwd) && path_is_dir(strbuf_str(&cwd))) {
        path_normalize(dst, strbuf_str(&cwd));
        return true;
    }

    path_normalize(dst, str_lit("/"));
    return path_is_dir(strbuf_str(dst));
}
