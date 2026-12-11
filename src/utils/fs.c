/* fs.c
   Rémi Attab (remi.attab@gmail.com), 31 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static bool fs_path_valid(struct str path)
{
    return path.len && path.str && !str_has_char(path, '\0');
}

static bool fs_cstr(struct strbuf *dst, struct str path)
{
    if (!fs_path_valid(path)) {
        errno = EINVAL;
        return false;
    }
    strbuf_set(dst, path);
    return true;
}

static bool fs_tmp_cstr(struct strbuf *dst, struct str path)
{
    if (!fs_cstr(dst, path)) return false;
    strbuf_append(dst, str_lit(".tmp"));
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

    strbuf_clear(dst);
    return false;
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
            if (depth > 0) {
                while (dst->len > (size_t) abs && dst->str[dst->len - 1] != '/')
                    dst->len--;
                if (dst->len > (size_t) abs) dst->len--;
                dst->str[dst->len] = '\0';
                depth--;
            }
            else if (!abs) {
                if (dst->len) strbuf_push(dst, '/');
                strbuf_append(dst, seg);
            }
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

bool path_is_valid_name(struct str name)
{
    if (!name.len || !name.str) return false;
    if (str_eq(name, str_lit(".")) || str_eq(name, str_lit(".."))) return false;
    return !str_has_char(name, '/') && !str_has_char(name, '\0');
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

bool dir_create(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;
    return mkdir(strbuf_cstr(&cpath), 0755) == 0;
}


// -----------------------------------------------------------------------------
// file
// -----------------------------------------------------------------------------

bool file_stat(struct str path, struct file_info *out)
{
    assert(out);
    *out = (struct file_info) {0};

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;

    const char *p = strbuf_cstr(&cpath);
    struct stat st = {0};
    if (stat(p, &st) == -1) return false;

    struct stat lst = {0};
    bool is_symlink = (lstat(p, &lst) == 0) && S_ISLNK(lst.st_mode);

    *out = (struct file_info) {
        .exists = true,
        .is_dir = S_ISDIR(st.st_mode),
        .is_file = S_ISREG(st.st_mode),
        .is_symlink = is_symlink,
        .size = st.st_size > 0 ? (uint64_t) st.st_size : 0,
        .mtime = (int64_t) st.st_mtime,
    };
    return true;
}

size_t file_len(int fd)
{
    struct stat val = {0};
    if (fstat(fd, &val) < 0) failf_errno("failed to stat fd '%d'", fd);
    return val.st_size;
}

size_t file_len_p(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) fail("invalid file path");

    struct stat val = {0};
    const char *p = strbuf_cstr(&cpath);
    if (stat(p, &val) < 0) failf_errno("failed to stat file '%s'", p);
    return val.st_size;
}

bool file_exists(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;

    struct stat val = {0};
    const char *p = strbuf_cstr(&cpath);
    if (!stat(p, &val)) return true;
    if (errno == ENOENT || errno == ENOTDIR) return false;

    failf_errno("unable to stat '%s'", p);
}

void file_truncate(struct str path, size_t len)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) fail("invalid file path");

    const char *p = strbuf_cstr(&cpath);
    if (truncate(p, (off_t) len) < 0)
        failf_errno("unable to truncate the file '%s' to '%zu'", p, len);
}

int file_create_tmp(struct str path, size_t len)
{
    locus_cleanup(strbuf_free) struct strbuf tmp = {0};
    if (!fs_tmp_cstr(&tmp, path)) {
        err("invalid file path");
        return -1;
    }

    const char *tmp_cstr = strbuf_cstr(&tmp);
    int fd = open(tmp_cstr, O_CREAT | O_TRUNC | O_RDWR, 0640);
    if (fd == -1) {
        errf_errno("unable to open tmp file '%s'", tmp_cstr);
        return -1;
    }

    if (ftruncate(fd, (off_t) len) == -1) {
        errf_errno("unable to grow file '%lx'", len);
        close(fd);
        (void) unlink(tmp_cstr);
        return -1;
    }

    return fd;
}

void file_tmp_unlink(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf tmp = {0};
    if (!fs_tmp_cstr(&tmp, path)) return;
    (void) unlink(strbuf_cstr(&tmp));
}

bool file_tmp_rename(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf dst = {0};
    locus_cleanup(strbuf_free) struct strbuf tmp = {0};
    if (!fs_cstr(&dst, path) || !fs_tmp_cstr(&tmp, path)) {
        err("invalid file path");
        return false;
    }

    const char *src_cstr = strbuf_cstr(&tmp);
    const char *dst_cstr = strbuf_cstr(&dst);
    if (rename(src_cstr, dst_cstr) < 0) {
        errf_errno("unable to rename '%s' to '%s'", src_cstr, dst_cstr);
        return false;
    }
    return true;
}

bool file_tmp_commit(struct str path)
{
    if (!fs_path_valid(path)) {
        err("invalid file path");
        return false;
    }

    struct str_split parts = str_rcut_char(path, '/');
    struct str dir = parts.ok ? (parts.head.len ? parts.head : str_lit("/")) : str_lit(".");
    struct str base = parts.ok ? parts.tail : path;
    if (!path_is_valid_name(base)) {
        errf("invalid file path '%.*s'", str_fmt(path));
        return false;
    }

    locus_cleanup(strbuf_free) struct strbuf dir_buf = strbuf_from(dir);
    locus_cleanup(strbuf_free) struct strbuf dst = strbuf_from(base);
    locus_cleanup(strbuf_free) struct strbuf src = strbuf_from(base);
    locus_cleanup(strbuf_free) struct strbuf bak = strbuf_from(base);
    strbuf_append(&src, str_lit(".tmp"));
    strbuf_append(&bak, str_lit(".bak"));

    const char *dir_cstr = strbuf_cstr(&dir_buf);
    const char *dst_cstr = strbuf_cstr(&dst);
    const char *src_cstr = strbuf_cstr(&src);
    const char *bak_cstr = strbuf_cstr(&bak);

    int fd = open(dir_cstr, O_PATH);
    if (fd == -1) {
        errf_errno("unable to open dir '%s' for file '%s'", dir_cstr, dst_cstr);
        return false;
    }

    struct stat st = {0};
    if (fstatat(fd, src_cstr, &st, AT_SYMLINK_NOFOLLOW) == -1) {
        errf_errno("unable to stat tmp file '%s/%s'", dir_cstr, src_cstr);
        close(fd);
        return false;
    }

    (void) unlinkat(fd, bak_cstr, 0);
    if (linkat(fd, dst_cstr, fd, bak_cstr, 0) == -1 && errno != ENOENT) {
        errf_errno("unable to backup '%s/%s' to '%s/%s'",
                dir_cstr, dst_cstr, dir_cstr, bak_cstr);
    }

    if (renameat(fd, src_cstr, fd, dst_cstr) == -1) {
        errf_errno("unable to rename '%s/%s' to '%s/%s' (%d)",
                dir_cstr, src_cstr, dir_cstr, dst_cstr, fd);
        close(fd);
        return false;
    }

    close(fd);
    return true;
}

void file_tmp_swap(struct str path)
{
    if (!file_tmp_commit(path))
        failf("unable to swap tmp file '%.*s'", str_fmt(path));
}

bool file_write_atomic(struct str path, const void *data, size_t len, bool backup)
{
    assert(data || !len);

    int fd = file_create_tmp(path, 0);
    if (fd < 0) return false;

    bool ok = true;
    const uint8_t *bytes = data;
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, bytes + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            errf_errno("unable to write tmp file for '%.*s'", str_fmt(path));
            ok = false;
            break;
        }
        off += (size_t) n;
    }

    if (close(fd) == -1 && ok) {
        errf_errno("unable to close tmp file for '%.*s'", str_fmt(path));
        ok = false;
    }

    if (!ok || !(backup ? file_tmp_commit(path) : file_tmp_rename(path))) {
        file_tmp_unlink(path);
        return false;
    }
    return true;
}

const char *file_fmt_size(struct strbuf *dst, uint64_t bytes)
{
    assert(dst);
    if (bytes < 1024ULL)
        return strbuf_fmt(dst, "%llu B", (unsigned long long) bytes);
    if (bytes < 1024ULL * 1024ULL)
        return strbuf_fmt(dst, "%.1f KB", (double) bytes / 1024.0);
    if (bytes < 1024ULL * 1024ULL * 1024ULL)
        return strbuf_fmt(dst, "%.1f MB", (double) bytes / (1024.0 * 1024.0));
    return strbuf_fmt(dst, "%.1f GB", (double) bytes / (1024.0 * 1024.0 * 1024.0));
}


// -----------------------------------------------------------------------------
// dir_it & dir_list
// -----------------------------------------------------------------------------

struct dir_it
{
    DIR *dir;
    struct dirent *entry;
    bool show_hidden;

    struct strbuf path;
    size_t base_len;
};

static struct dir_it *dir_it_open_impl(
        struct str path, bool show_hidden, bool required)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) {
        if (required) fail("can't open empty dir path");
        return nullptr;
    }

    const char *p = strbuf_cstr(&cpath);
    DIR *dir = opendir(p);
    if (!dir) {
        if (required) failf_errno("can't open dir: %s", p);
        return nullptr;
    }

    struct dir_it *it = mem_alloc_t(it);
    it->dir = dir;
    it->show_hidden = show_hidden;
    it->path = cpath;
    cpath = (struct strbuf) {0};
    if (!it->path.len || it->path.str[it->path.len - 1] != '/')
        strbuf_push(&it->path, '/');
    it->base_len = it->path.len;
    return it;
}

struct dir_it *dir_it_open(struct str path)
{
    return dir_it_open_impl(path, false, true);
}

struct dir_it *dir_it_open_opt(struct str path, bool show_hidden)
{
    return dir_it_open_impl(path, show_hidden, false);
}

void dir_it_close(struct dir_it *it)
{
    if (!it) return;
    closedir(it->dir);
    strbuf_free(&it->path);
    mem_free(it);
}

static bool dir_it_skip(const struct dir_it *it, const char *name)
{
    if (name[0] != '.') return false;
    if (!it->show_hidden) return true;
    return name[1] == '\0' || (name[1] == '.' && name[2] == '\0');
}

bool dir_it_next(struct dir_it *it)
{
    assert(it);
    it->entry = nullptr;
    do {
        it->entry = readdir(it->dir);
    } while (it->entry && dir_it_skip(it, it->entry->d_name));
    if (!it->entry) return false;

    strbuf_trunc(&it->path, it->base_len);
    strbuf_append(&it->path, make_str_cstr_n(it->entry->d_name, sizeof(it->entry->d_name)));
    return true;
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

    int ci = str_cmp_ci(strbuf_str(&a->name), strbuf_str(&b->name));
    if (ci != 0) return ci;
    return str_cmp(strbuf_str(&a->name), strbuf_str(&b->name));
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

    while (dir_it_next(it)) {
        struct str name = dir_it_name(it);
        struct file_info info = {0};
        if (!file_stat(dir_it_path(it), &info) || !info.exists) continue;
        if (!info.is_dir && opts.dirs_only) continue;
        if (!info.is_dir && !path_has_ext(name, opts.ext)) continue;

        struct dir_entry *e = arr_add(out);
        strbuf_set(&e->name, name);
        e->info = info;
    }
    dir_it_close(it);

    arr_sort(out, dir_entry_cmp);
    return true;
}


// -----------------------------------------------------------------------------
// mfile
// -----------------------------------------------------------------------------

bool mfile_open_opt(struct str path, bool allow_empty, struct mfile *out)
{
    assert(out);
    *out = (struct mfile) {0};

    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) {
        err("invalid file path");
        return false;
    }

    const char *p = strbuf_cstr(&cpath);
    int fd = open(p, O_RDONLY);
    if (fd < 0) {
        errf_errno("unable to open '%s'", p);
        return false;
    }

    struct stat st = {0};
    if (fstat(fd, &st) == -1) {
        errf_errno("unable to stat '%s'", p);
        close(fd);
        return false;
    }

    if (!S_ISREG(st.st_mode)) {
        errf("path is not a regular file: '%s'", p);
        close(fd);
        return false;
    }

    if (st.st_size <= 0) {
        close(fd);
        if (allow_empty && st.st_size == 0) return true;
        errf("unable to mmap empty file: '%s'", p);
        return false;
    }

    size_t len = (size_t) st.st_size;
    const char *ptr = mmap(nullptr, len, PROT_READ, MAP_PRIVATE, fd, 0);
    if (ptr == MAP_FAILED) {
        errf_errno("unable to mmap '%s'", p);
        close(fd);
        return false;
    }
    close(fd);

    *out = (struct mfile) { .ptr = ptr, .len = len };
    return true;
}

struct mfile mfile_open(struct str path)
{
    struct mfile file = {0};
    if (!mfile_open_opt(path, false, &file)) return (struct mfile) {0};
    return file;
}

void mfile_close(struct mfile *file)
{
    if (!file || !file->ptr) return;
    munmap((void *) file->ptr, file->len);
    file->ptr = nullptr;
    file->len = 0;
}


// -----------------------------------------------------------------------------
// mfilew
// -----------------------------------------------------------------------------

struct mfilew mfilew_create_tmp(struct str path, size_t len)
{
    int fd = file_create_tmp(path, len);
    if (fd < 0) failf_errno("unable to create tmp file: %.*s", str_fmt(path));

    struct mfilew file = { .len = len };
    file.ptr = mmap(nullptr, file.len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (file.ptr == MAP_FAILED) failf_errno("failed to mmap: %.*s", str_fmt(path));

    close(fd);
    return file;
}

void mfilew_close(struct mfilew *file)
{
    if (!file || !file->ptr) return;
    munmap((void *) file->ptr, file->len);
    file->ptr = nullptr;
    file->len = 0;
}


// -----------------------------------------------------------------------------
// mfile_writer
// -----------------------------------------------------------------------------

void mfile_writer_open(struct mfile_writer *file, struct str path, size_t cap)
{
    assert(file);
    strbuf_set(&file->path, path);

    file->mfile = mfilew_create_tmp(strbuf_str(&file->path), cap);
    file->it = file->mfile.ptr;
    file->end = file->it + file->mfile.len;
}

void mfile_writer_close(struct mfile_writer *file)
{
    if (!file || !file->mfile.ptr) return;
    assert(file->it < file->end);

    size_t len = (size_t) (file->it - file->mfile.ptr);
    struct str p = strbuf_str(&file->path);
    mfilew_close(&file->mfile);
    file_tmp_swap(p);
    file_truncate(p, len);
    strbuf_free(&file->path);
    *file = (struct mfile_writer) {0};
}

struct mfile_writer *mfile_writer_reset(struct mfile_writer *file)
{
    file->it = file->mfile.ptr;
    return file;
}
