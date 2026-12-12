/* fs_dir.c
   Rémi Attab (remi.attab@gmail.com), 31 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// dir
// -----------------------------------------------------------------------------

bool dir_create(struct str path)
{
    locus_cleanup(strbuf_free) struct strbuf cpath = {0};
    if (!fs_cstr(&cpath, path)) return false;
    return mkdir(strbuf_cstr(&cpath), 0755) == 0;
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
    return dir_it_open_opt(path, false);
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
