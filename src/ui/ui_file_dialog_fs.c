/* ui_file_dialog_fs.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// path & formatting
// -----------------------------------------------------------------------------

static bool ui_file_is_dir(const char *path)
{
    struct file_info info = {0};
    return file_stat(path, &info) && info.exists && info.is_dir;
}

static void ui_file_normalize_dir(struct strbuf *dst, const char *raw)
{
    strbuf_set_cstr(dst, raw && raw[0] ? raw : "/");
    while (dst->len > 1 && dst->str[dst->len - 1] == '/')
        strbuf_trunc(dst, dst->len - 1);
}

static void ui_file_join_path(struct strbuf *dst, const char *base, const char *sub)
{
    assert(base && sub);
    if (sub[0] == '/') {
        strbuf_set_cstr(dst, sub);
        return;
    }

    struct str b = make_str_cstr(base);
    while (b.len > 1 && b.str[b.len - 1] == '/')
        b.len--;

    if (b.len == 1 && b.str[0] == '/')
        strbuf_setf(dst, "/%s", sub);
    else
        strbuf_setf(dst, "%.*s/%s", (int) b.len, b.str, sub);
}

static void ui_file_resolve_dir(struct strbuf *dst, const char *dir, const char *fallback)
{
    if (dir && dir[0] && ui_file_is_dir(dir)) {
        ui_file_normalize_dir(dst, dir);
        return;
    }
    if (fallback && fallback[0] && ui_file_is_dir(fallback)) {
        ui_file_normalize_dir(dst, fallback);
        return;
    }

    char buf[PATH_MAX] = {0};
    if (path_cwd(buf, sizeof(buf)) && ui_file_is_dir(buf))
        ui_file_normalize_dir(dst, buf);
    else
        ui_file_normalize_dir(dst, "/");
}

static void ui_file_fmt_size(uint64_t bytes, char *dst, size_t cap)
{
    if (bytes < 1024ULL)
        snprintf(dst, cap, "%llu B", (unsigned long long) bytes);
    else if (bytes < 1024ULL * 1024ULL)
        snprintf(dst, cap, "%.1f KB", (double) bytes / 1024.0);
    else if (bytes < 1024ULL * 1024ULL * 1024ULL)
        snprintf(dst, cap, "%.1f MB", (double) bytes / (1024.0 * 1024.0));
    else
        snprintf(dst, cap, "%.1f GB", (double) bytes / (1024.0 * 1024.0 * 1024.0));
}

static bool ui_file_matches_filter(const char *name, const char *ext)
{
    if (!ext || !ext[0]) return true;
    struct str n = make_str_cstr(name);
    struct str e = make_str_cstr(ext);
    if (e.str[0] == '.')
        return n.len >= e.len && str_eq_ci(str_tail(n, e.len), e);

    return n.len > e.len &&
           n.str[n.len - e.len - 1] == '.' &&
           str_eq_ci(str_tail(n, e.len), e);
}

static int ui_file_entry_cmp(const void *a_raw, const void *b_raw)
{
    const struct ui_file_entry *a = a_raw;
    const struct ui_file_entry *b = b_raw;
    if (a->is_dir != b->is_dir) return a->is_dir ? -1 : 1;

    int ci = str_cmp_ci(strbuf_str(&a->name), strbuf_str(&b->name));
    if (ci != 0) return ci;
    return str_cmp(strbuf_str(&a->name), strbuf_str(&b->name));
}


// -----------------------------------------------------------------------------
// directory & quick places
// -----------------------------------------------------------------------------

static void ui_file_dialog_add_place(
        struct ui_file_dialog *fd, const char *label, const char *path, enum icon_id icon)
{
    if (fd->places_len >= array_len(fd->places_paths)) return;
    if (!path || !path[0] || !ui_file_is_dir(path)) return;

    size_t ix = fd->places_len++;
    ui_file_normalize_dir(&fd->places_paths[ix], path);
    struct strbuf *sb = ui_list_add_opts(
            &fd->places, (uint64_t) (ix + 1),
            (struct ui_list_add_opts) { .icon = icon });
    strbuf_set_cstr(sb, label);
}

static void ui_file_dialog_sync_places(struct ui_file_dialog *fd)
{
    ui_list_clear(&fd->places);
    fd->places_len = 0;

    const char *home = path_home();
    ui_file_dialog_add_place(fd, "Home", home, icon_roof);

    char locus_dir[PATH_MAX] = {0};
    if (home && home[0]) {
        int n = snprintf(locus_dir, sizeof(locus_dir), "%s/.locus", home);
        if (n > 0 && (size_t) n < sizeof(locus_dir))
            ui_file_dialog_add_place(fd, "Locus", locus_dir, icon_locus_emblem);
    }

    ui_file_dialog_add_place(fd, "Current", strbuf_cstr(&fd->init_dir), icon_folder_open);
    ui_file_dialog_add_place(fd, "Root", "/", icon_folder);
}

static void ui_file_dialog_highlight_place(struct ui_file_dialog *fd)
{
    ui_list_deselect(&fd->places);
    for (size_t i = 0; i < fd->places_len; ++i) {
        if (str_eq(strbuf_str(&fd->places_paths[i]), strbuf_str(&fd->cwd))) {
            (void) ui_list_select(&fd->places, (uint64_t) (i + 1));
            break;
        }
    }
}

static const char *ui_file_dialog_active_ext(const struct ui_file_dialog *fd)
{
    if (fd->mode == ui_file_folder || !fd->filter_exts.len) return "";
    if (fd->active_filter >= fd->filter_exts.len) return "";
    return strbuf_cstr(&fd->filter_exts.v[fd->active_filter]);
}

static void ui_file_dialog_scan(struct ui_file_dialog *fd)
{
    for (size_t i = 0; i < fd->entries.len; ++i)
        strbuf_clear(&fd->entries.v[i].name);
    arr_clear(&fd->entries);

    const char *cwd = strbuf_cstr(&fd->cwd);
    const char *ext = ui_file_dialog_active_ext(fd);
    struct dir_it *it = dir_it_open_opt(cwd, fd->show_hidden);
    if (!it) return;

    while (dir_it_next(it)) {
        const char *name = dir_it_name(it);
        if (!fd->show_hidden && name[0] == '.') continue;

        struct file_info info = {0};
        if (!file_stat(dir_it_path(it), &info) || !info.exists) continue;
        if (!info.is_dir && fd->mode == ui_file_folder) continue;
        if (!info.is_dir && !ui_file_matches_filter(name, ext)) continue;

        struct ui_file_entry *e = arr_add(&fd->entries);
        strbuf_set_cstr(&e->name, name);
        e->is_dir = info.is_dir;
        e->size = info.size;
    }
    dir_it_close(it);

    if (fd->entries.len > 1)
        qsort(fd->entries.v, fd->entries.len, sizeof(*fd->entries.v), ui_file_entry_cmp);
}

static void ui_file_dialog_refresh(struct ui_file_dialog *fd, const char *select_name)
{
    ui_file_dialog_scan(fd);
    ui_list_clear(&fd->files);
    ui_list_deselect(&fd->files);

    uint64_t match_user = 0;
    for (size_t i = 0; i < fd->entries.len; ++i) {
        const struct ui_file_entry *e = &fd->entries.v[i];
        uint64_t user = (uint64_t) (i + 1);
        enum icon_id icon = e->is_dir ? icon_folder : icon_file_new;
        struct strbuf *sb = ui_list_add_opts(
                &fd->files, user, (struct ui_list_add_opts) { .icon = icon });

        if (e->is_dir) {
            strbuf_set_cstr(sb, strbuf_cstr(&e->name));
        }
        else {
            char sz[32] = {0};
            ui_file_fmt_size(e->size, sz, sizeof(sz));
            strbuf_setf(sb, "%s  (%s)", strbuf_cstr(&e->name), sz);
        }

        if (select_name && select_name[0] &&
            str_eq(strbuf_str(&e->name), make_str_cstr(select_name))) {
            match_user = user;
        }
    }

    if (match_user) (void) ui_list_select(&fd->files, match_user);

    ui_input_set(&fd->path, strbuf_cstr(&fd->cwd));
    fd->path.carret = fd->path.buf.len;
    ui_widget_disabled(&fd->up, str_eq(strbuf_str(&fd->cwd), str_lit("/")));
    ui_file_dialog_highlight_place(fd);
}
