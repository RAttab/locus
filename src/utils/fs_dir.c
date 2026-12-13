/* fs_dir.c
   Rémi Attab (remi.attab@gmail.com), 31 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// dir
// -----------------------------------------------------------------------------

static bool dir_create_one(const char *prefix, bool is_leaf)
{
    if (mkdir(prefix, 0755) == 0) return true;
    if (errno != EEXIST) return false;

    struct stat st = {0};
    if (stat(prefix, &st) == 0 && S_ISDIR(st.st_mode)) return true;

    errno = is_leaf ? EEXIST : ENOTDIR;
    return false;
}

bool dir_create(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;
    return mkdir(strbuf_cstr(&cpath), 0755) == 0;
}

bool dir_remove(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;
    return rmdir(strbuf_cstr(&cpath)) == 0;
}

bool dir_create_all(struct str path)
{
    if (!path_is_valid(path)) { errno = EINVAL; return false; }

    struct str trimmed = fs_strip_trailing_slashes(path);
    bool is_root_or_dot = str_eq(trimmed, str_lit("/")) || str_eq(trimmed, str_lit("."));
    locus_cleanup(strbuf_free) struct strbuf buf = strbuf_from(trimmed);

    struct stat st = {0};
    if (stat(strbuf_cstr(&buf), &st) == 0) {
        if (S_ISDIR(st.st_mode)) return true;
        errno = is_root_or_dot ? ENOTDIR : EEXIST;
        return false;
    }
    if (errno != ENOENT || is_root_or_dot) return false;

    size_t i = 0;
    while (i < buf.len && buf.str[i] == '/') i++;
    while (i < buf.len) {
        while (i < buf.len && buf.str[i] != '/') i++;
        bool is_leaf = (i == buf.len);
        char saved_ch = buf.str[i];
        buf.str[i] = '\0';

        if (!dir_create_one(buf.str, is_leaf)) return false;

        buf.str[i] = saved_ch;
        while (i < buf.len && buf.str[i] == '/') i++;
    }

    return true;
}


// -----------------------------------------------------------------------------
// dir_it & dir_list
// -----------------------------------------------------------------------------

struct dir_it
{
    DIR *dir;
    struct dirent *entry;
    bool show_hidden;
    int err;

    struct strbuf path;
    size_t base_len;
};

static bool fs_skip_entry(bool show_hidden, const char *name)
{
    if (name[0] != '.') return false;
    if (!show_hidden) return true;
    return name[1] == '\0' || (name[1] == '.' && name[2] == '\0');
}

static void fs_init_dir_prefix(struct strbuf *buf)
{
    struct str norm = fs_strip_trailing_slashes(strbuf_str(buf));
    strbuf_trunc(buf, norm.len);
    if (!buf->len || buf->str[buf->len - 1] != '/')
        strbuf_push(buf, '/');
}

struct dir_it *dir_it_open_opt(struct str path, bool show_hidden)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return nullptr;

    DIR *dir = opendir(strbuf_cstr(&cpath));
    if (!dir) return nullptr;

    struct dir_it *it = mem_alloc_t(it);
    if (!it) {
        int saved = errno;
        closedir(dir);
        errno = saved;
        return nullptr;
    }

    fs_init_dir_prefix(&cpath);
    it->dir = dir;
    it->show_hidden = show_hidden;
    it->path = cpath;
    cpath = (struct strbuf) {0};
    it->base_len = it->path.len;
    return it;
}

struct dir_it *dir_it_open(struct str path)
{
    return dir_it_open_opt(path, false);
}

void dir_it_close(struct dir_it *it)
{
    if (!it) return;
    closedir(it->dir);
    strbuf_free(&it->path);
    mem_free(it);
}

bool dir_it_next(struct dir_it *it)
{
    assert(it);
    it->entry = nullptr;
    if (it->err) {
        errno = it->err;
        return false;
    }

    do {
        errno = 0;
        it->entry = readdir(it->dir);
    } while (it->entry && fs_skip_entry(it->show_hidden, it->entry->d_name));

    if (!it->entry) {
        if (errno != 0) it->err = errno;
        return false;
    }

    strbuf_trunc(&it->path, it->base_len);
    strbuf_append(&it->path, make_str_cstr_n(it->entry->d_name, sizeof(it->entry->d_name)));
    return true;
}

bool dir_it_ok(const struct dir_it *it)
{
    return it && it->err == 0;
}

struct str dir_it_name(const struct dir_it *it)
{
    if (!it || !it->entry) return str_nil();
    return str_drop_head(strbuf_str(&it->path), it->base_len);
}

struct str dir_it_path(const struct dir_it *it)
{
    if (!it || !it->entry) return str_nil();
    return strbuf_str(&it->path);
}

static int dir_entry_cmp(const void *a_raw, const void *b_raw)
{
    const struct dir_entry *a = a_raw;
    const struct dir_entry *b = b_raw;
    if (a->info.is_dir != b->info.is_dir)
        return a->info.is_dir ? -1 : 1;

    return str_cmp_ci_tie(strbuf_str(&a->name), strbuf_str(&b->name));
}

void dir_entry_arr_clear(dir_entry_arr *entries)
{
    if (!entries) return;
    for (size_t i = 0; i < entries->len; ++i)
        strbuf_clear(&entries->v[i].name);
    arr_clear(entries);
}

void dir_entry_arr_free(dir_entry_arr *entries)
{
    if (!entries) return;
    for (size_t i = 0; i < entries->cap; ++i)
        strbuf_free(&entries->v[i].name);
    arr_free(entries);
}

bool dir_list(struct str path, struct dir_list_opts opts, dir_entry_arr *out)
{
    assert(out);
    dir_entry_arr_clear(out);

    struct dir_it *it = dir_it_open_opt(path, opts.show_hidden);
    if (!it) return false;

    int dir_fd = dirfd(it->dir);
    while (dir_it_next(it)) {
        struct str name = dir_it_name(it);
        struct file_info info = {0};
        if (!fs_fstatat_info(dir_fd, it->entry->d_name, &info) || !info.exists) continue;
        if (!info.is_dir && opts.dirs_only) continue;
        if (!info.is_dir && !path_has_ext(name, opts.ext)) continue;

        struct dir_entry *e = arr_add(out);
        strbuf_set(&e->name, name);
        e->info = info;
    }

    if (!dir_it_ok(it)) {
        int saved = it->err;
        dir_entry_arr_clear(out);
        dir_it_close(it);
        errno = saved;
        return false;
    }

    dir_it_close(it);
    arr_sort(out, dir_entry_cmp);
    return true;
}


// -----------------------------------------------------------------------------
// dir_walk
// -----------------------------------------------------------------------------

struct dir_walk_id
{
    dev_t dev;
    ino_t ino;
};

struct dir_walk_state
{
    struct dir_walk_opts opts;
    dir_walk_fn fn;
    void *ctx;
    uint32_t max_depth;
    size_t rel_off;
    struct strbuf path;
    arr(struct dir_walk_id) ancestors;
    bool stop;
    int err;
};

static bool dir_walk_has_ancestor(const struct dir_walk_state *st, dev_t dev, ino_t ino)
{
    for (size_t i = 0; i < st->ancestors.len; ++i) {
        if (st->ancestors.v[i].dev == dev && st->ancestors.v[i].ino == ino)
            return true;
    }
    return false;
}

static DIR *fs_open_dir_at(
        int parent_fd, const char *name, int extra_flags, struct stat *st_out)
{
    int fd = openat(parent_fd, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | extra_flags);
    if (fd < 0) return nullptr;

    struct stat st = {0};
    if (fstat(fd, &st) == -1) {
        int saved = errno;
        close(fd);
        errno = saved;
        return nullptr;
    }

    DIR *dir = fdopendir(fd);
    if (!dir) {
        int saved = errno;
        close(fd);
        errno = saved;
        return nullptr;
    }

    if (st_out) *st_out = st;
    return dir;
}

static bool dir_walk_step(struct dir_walk_state *st, DIR *dir, uint32_t depth);

static bool dir_walk_descend(
        struct dir_walk_state *st, int parent_fd, const char *name, uint32_t depth)
{
    int flags = st->opts.follow_symlinks ? 0 : O_NOFOLLOW;
    struct stat cst = {0};
    DIR *cdir = fs_open_dir_at(parent_fd, name, flags, &cst);
    if (!cdir) return true;

    if (dir_walk_has_ancestor(st, cst.st_dev, cst.st_ino)) {
        closedir(cdir);
        return true;
    }

    arr_push(&st->ancestors, ((struct dir_walk_id) { cst.st_dev, cst.st_ino }));
    strbuf_push(&st->path, '/');
    bool ok = dir_walk_step(st, cdir, depth + 1);
    st->ancestors.len--;
    closedir(cdir);
    return ok;
}

static bool dir_walk_step(struct dir_walk_state *st, DIR *dir, uint32_t depth)
{
    int dir_fd = dirfd(dir);
    size_t base_len = st->path.len;

    while (!st->stop) {
        errno = 0;
        struct dirent *de = readdir(dir);
        if (!de) {
            if (errno != 0) { st->err = errno; return false; }
            break;
        }
        if (fs_skip_entry(st->opts.show_hidden, de->d_name)) continue;

        struct file_info info = {0};
        if (!fs_fstatat_info(dir_fd, de->d_name, &info)) continue;

        strbuf_trunc(&st->path, base_len);
        strbuf_append(&st->path, make_str_cstr_n(de->d_name, sizeof(de->d_name)));
        struct str full = strbuf_str(&st->path);
        struct dir_walk_entry entry = {
            .path = full,
            .rel_path = str_drop_head(full, st->rel_off),
            .name = str_drop_head(full, base_len),
            .depth = depth,
            .info = info,
        };

        enum dir_walk_ctrl ctrl = st->fn(&entry, st->ctx);
        if (ctrl == dir_walk_stop) { st->stop = true; break; }
        if (ctrl != dir_walk_continue || !info.is_dir) continue;
        if (depth + 1 >= st->max_depth) continue;
        if (info.is_symlink && !st->opts.follow_symlinks) continue;

        if (!dir_walk_descend(st, dir_fd, de->d_name, depth)) return false;
    }
    return true;
}

bool dir_walk(struct str root, struct dir_walk_opts opts, dir_walk_fn fn, void *ctx)
{
    assert(fn);

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, root)) return false;

    struct stat root_st = {0};
    DIR *root_dir = fs_open_dir_at(AT_FDCWD, strbuf_cstr(&cpath), 0, &root_st);
    if (!root_dir) return false;

    fs_init_dir_prefix(&cpath);
    struct dir_walk_state st = {
        .opts = opts,
        .fn = fn,
        .ctx = ctx,
        .max_depth = (opts.max_depth == 0 || opts.max_depth > dir_walk_depth_max)
            ? dir_walk_depth_max : opts.max_depth,
        .rel_off = cpath.len,
        .path = cpath,
    };
    cpath = (struct strbuf) {0};
    arr_push(&st.ancestors, ((struct dir_walk_id) { root_st.st_dev, root_st.st_ino }));

    bool ok = dir_walk_step(&st, root_dir, 0);
    int saved = st.err;
    closedir(root_dir);
    arr_free(&st.ancestors);
    strbuf_free(&st.path);
    if (!ok) errno = saved;
    return ok;
}
