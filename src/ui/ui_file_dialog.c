/* ui_file_dialog.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct str ui_file_input_str(const struct ui_input *in)
{
    return str_trim(strbuf_str(&in->buf));
}

static const struct dir_entry *ui_file_dialog_entry(
        const struct ui_file_dialog *fd, uint64_t sel)
{
    return (sel >= 1 && sel <= fd->entries.len) ? &fd->entries.v[sel - 1] : nullptr;
}

static struct str ui_file_dialog_cwd_join(struct ui_file_dialog *fd, struct str rel)
{
    path_join(&fd->pending_path, strbuf_str(&fd->cwd), rel);
    return strbuf_str(&fd->pending_path);
}

static void ui_file_dialog_close_suboverlays(struct ui_file_dialog *fd)
{
    if (fd->overwrite) ui_dialog_close(fd->overwrite);
    fd->awaiting_overwrite = false;
    if (ui_menu_is_open(&fd->filter))
        ui_menu_close_popup();
}

static void ui_file_dialog_init_filters(
        struct ui_file_dialog *fd, const struct ui_file_dialog_opts *opts)
{
    if (!opts->filters || !opts->filters_len) return;
    for (size_t i = 0; i < opts->filters_len; ++i) {
        const struct ui_file_filter *f = &opts->filters[i];
        struct strbuf *ext = arr_add(&fd->filter_exts);
        strbuf_set_cstr(ext, f->ext ? f->ext : "");
        ui_dropdown_add(&fd->filter, (struct ui_dropdown_item) {
            .id = (uint64_t) (i + 1),
            .text = f->label ? f->label : (f->ext ? f->ext : "All Files (*)"),
        });
    }
    (void) ui_dropdown_select(&fd->filter, 1);
}

static const struct { const char *title; const char *ok; } ui_file_mode_meta[] = {
    [ui_file_open]   = { "Open File",     "Open" },
    [ui_file_save]   = { "Save File",     "Save" },
    [ui_file_folder] = { "Select Folder", "Select" },
};

static void ui_file_dialog_build_layout(struct ui_file_dialog *fd)
{
    const struct ui_file_dialog_style *s = fd->s;

    ui_layout_build(ui_modal_panel(&fd->modal)) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = s->gap) {
            ui_row(.w = ui_grow(1), .gap = s->bar_gap, .align = ui_align_center) {
                ui_item(&fd->up);
                ui_item(&fd->path, .w = ui_grow(1));
                ui_item(&fd->new_dir);
                ui_item(&fd->hidden);
            }

            ui_row(.w = ui_grow(1), .gap = s->bar_gap, .align = ui_align_center,
                   .hidden = true, .handle = &fd->mkdir_node) {
                ui_item(&fd->mkdir_in, .w = ui_grow(1));
                ui_item(&fd->mkdir_ok);
                ui_item(&fd->mkdir_cancel);
            }

            ui_row(.w = ui_grow(1), .h = ui_grow(1), .gap = 0, .align = ui_align_stretch) {
                ui_item(&fd->places, .w = ui_px(fd->places_w), .h = ui_grow(1));
                ui_item(&fd->split, .h = ui_grow(1));
                ui_item(&fd->files, .w = ui_grow(1), .h = ui_grow(1));
            }

            ui_row(.w = ui_grow(1), .gap = s->bar_gap, .align = ui_align_center) {
                if (fd->mode != ui_file_folder) {
                    ui_item(&fd->filename, .w = ui_grow(1));
                    if (fd->filter_exts.len > 0)
                        ui_item(&fd->filter);
                }
                else ui_spacer();
                ui_item(&fd->cancel);
                ui_item(&fd->ok);
            }
        }
    }
}

static bool ui_file_dialog_mkdir_open(const struct ui_file_dialog *fd)
{
    return fd->modal.panel &&
        ui_node_is_visible(&fd->modal.panel->layout, fd->mkdir_node);
}

static void ui_file_dialog_set_mkdir(struct ui_file_dialog *fd, bool open)
{
    ui_node_visible(ui_modal_layout(&fd->modal), fd->mkdir_node, open);
    if (ui_modal_is_open(&fd->modal)) {
        struct ui_panel *panel = ui_modal_panel(&fd->modal);
        ui_panel_solve(panel, panel->w.r);
    }
    if (open) {
        ui_input_clear(&fd->mkdir_in);
        ui_input_focus(&fd->mkdir_in);
    }
}

static void ui_file_dialog_add_place(
        struct ui_file_dialog *fd, const char *label, struct str path, enum icon_id icon)
{
    if (fd->places_len >= ui_file_places_cap) return;
    if (!path_is_dir(path)) return;

    size_t ix = fd->places_len++;
    path_normalize(&fd->places_paths[ix], path);
    struct strbuf *sb = ui_list_add_opts(
            &fd->places, (uint64_t) (ix + 1),
            (struct ui_list_add_opts) { .icon = icon });
    strbuf_set_cstr(sb, label);
}

static void ui_file_dialog_sync_places(struct ui_file_dialog *fd)
{
    ui_list_clear(&fd->places);
    fd->places_len = 0;

    struct str home = path_home();
    ui_file_dialog_add_place(fd, "Home", home, icon_roof);

    if (!str_empty(home)) {
        path_join(&fd->pending_path, home, str_lit(".locus"));
        ui_file_dialog_add_place(
                fd, "Locus", strbuf_str(&fd->pending_path), icon_locus_emblem);
    }

    ui_file_dialog_add_place(fd, "Current", strbuf_str(&fd->init_dir), icon_folder_open);
    ui_file_dialog_add_place(fd, "Root", str_lit("/"), icon_folder);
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

static struct str ui_file_dialog_active_ext(const struct ui_file_dialog *fd)
{
    if (fd->mode == ui_file_folder || !fd->filter_exts.len) return str_nil();
    uint64_t sel = ui_dropdown_selected(&fd->filter);
    if (sel < 1 || sel > fd->filter_exts.len) return str_nil();
    return strbuf_str(&fd->filter_exts.v[sel - 1]);
}

static const struct ui_table_col ui_file_cols[] = {
    {
        .title = "Name",
        .w = { .kind = ui_len_grow, .val = 1.0f, .min = 120 },
        .align = ui_table_left,
        .sortable = true,
    },
    {
        .title = "Size",
        .w = { .kind = ui_len_px, .px = 76 },
        .align = ui_table_right,
        .sortable = true,
        .mono = true,
    },
    {
        .title = "Modified",
        .w = { .kind = ui_len_px, .px = 124 },
        .align = ui_table_right,
        .sortable = true,
        .mono = true,
    },
};

static const struct ui_table_col ui_file_folder_cols[] = {
    {
        .title = "Name",
        .w = { .kind = ui_len_grow, .val = 1.0f, .min = 120 },
        .align = ui_table_left,
        .sortable = true,
    },
    {
        .title = "Modified",
        .w = { .kind = ui_len_px, .px = 124 },
        .align = ui_table_right,
        .sortable = true,
        .mono = true,
    },
};

enum ui_file_sort_key : uint8_t
{
    ui_file_sort_name = 0,
    ui_file_sort_size,
    ui_file_sort_mtime,
};

struct ui_file_sort_ctx
{
    enum ui_file_sort_key key;
    enum ui_table_sort_dir dir;
};

static int ui_file_entry_cmp(const void *lhs, const void *rhs, void *arg)
{
    const struct dir_entry *a = lhs;
    const struct dir_entry *b = rhs;
    const struct ui_file_sort_ctx *ctx = arg;

    if (a->info.is_dir != b->info.is_dir)
        return a->info.is_dir ? -1 : 1;

    int cmp = 0;
    if (ctx->key == ui_file_sort_size && !a->info.is_dir) {
        if (a->info.size < b->info.size) cmp = -1;
        else if (a->info.size > b->info.size) cmp = 1;
    }
    else if (ctx->key == ui_file_sort_mtime) {
        if (a->info.mtime < b->info.mtime) cmp = -1;
        else if (a->info.mtime > b->info.mtime) cmp = 1;
    }
    else {
        cmp = strcasecmp(strbuf_cstr(&a->name), strbuf_cstr(&b->name));
    }

    if (cmp != 0)
        return (ctx->dir == ui_table_sort_desc) ? -cmp : cmp;

    return strcasecmp(strbuf_cstr(&a->name), strbuf_cstr(&b->name));
}

static void ui_file_fmt_mtime(struct strbuf *dst, int64_t mtime)
{
    if (mtime <= 0) return;
    time_t t = (time_t) mtime;
    struct tm tm = {0};
    if (!localtime_r(&t, &tm)) return;
    char buf[32] = {0};
    size_t n = strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm);
    if (n) strbuf_append(dst, make_str(buf, n));
}

static void ui_file_dialog_sort_entries(struct ui_file_dialog *fd)
{
    if (fd->entries.len < 2) return;

    size_t col = ui_table_sort_col(&fd->files);
    enum ui_table_sort_dir dir = ui_table_sort_dir(&fd->files);
    enum ui_file_sort_key key = ui_file_sort_name;

    if (dir != ui_table_sort_none) {
        if (fd->mode == ui_file_folder) {
            if (col == 1) key = ui_file_sort_mtime;
        }
        else {
            if (col == 1) key = ui_file_sort_size;
            else if (col == 2) key = ui_file_sort_mtime;
        }
    }
    else {
        dir = ui_table_sort_asc;
    }

    struct ui_file_sort_ctx ctx = { .key = key, .dir = dir };
    qsort_r(fd->entries.v, fd->entries.len, sizeof(*fd->entries.v), ui_file_entry_cmp, &ctx);
}

static void ui_file_dialog_populate(struct ui_file_dialog *fd, struct str select_name)
{
    ui_file_dialog_sort_entries(fd);

    ui_table_clear(&fd->files);
    ui_table_deselect(&fd->files);
    ui_scroll_to(&fd->files.scroll, 0, 0);

    bool folder_mode = (fd->mode == ui_file_folder);
    uint64_t match_user = 0;
    for (size_t i = 0; i < fd->entries.len; ++i) {
        const struct dir_entry *e = &fd->entries.v[i];
        uint64_t user = (uint64_t) (i + 1);
        enum icon_id icon = e->info.is_dir ? icon_folder : icon_file_new;
        size_t r = ui_table_add_opts(
                &fd->files, user, (struct ui_table_row_opts) { .icon = icon });

        strbuf_set(ui_table_cell(&fd->files, r, 0), strbuf_str(&e->name));
        if (folder_mode) {
            ui_file_fmt_mtime(ui_table_cell(&fd->files, r, 1), e->info.mtime);
        }
        else {
            if (!e->info.is_dir)
                file_fmt_size(ui_table_cell(&fd->files, r, 1), e->info.size);
            ui_file_fmt_mtime(ui_table_cell(&fd->files, r, 2), e->info.mtime);
        }

        if (!str_empty(select_name) && str_eq(strbuf_str(&e->name), select_name))
            match_user = user;
    }

    if (match_user) (void) ui_table_select(&fd->files, match_user);
}

static void ui_file_dialog_refresh(struct ui_file_dialog *fd, struct str select_name)
{
    (void) dir_list(strbuf_str(&fd->cwd), (struct dir_list_opts) {
        .show_hidden = fd->show_hidden,
        .dirs_only = fd->mode == ui_file_folder,
        .ext = ui_file_dialog_active_ext(fd),
    }, &fd->entries);

    ui_file_dialog_populate(fd, select_name);

    ui_input_set_end(&fd->path, strbuf_cstr(&fd->cwd));
    ui_widget_disabled(&fd->up, str_eq(strbuf_str(&fd->cwd), str_lit("/")));
    ui_file_dialog_highlight_place(fd);
}

static void ui_file_dialog_enter_dir(struct ui_file_dialog *fd, struct str dir)
{
    if (!path_is_dir(dir)) return;
    (void) path_resolve_dir(&fd->cwd, dir, strbuf_str(&fd->cwd));
    ui_file_dialog_refresh(fd, str_nil());
}

static void ui_file_dialog_complete(struct ui_file_dialog *fd, struct str path)
{
    path_normalize(&fd->result_path, path);
    fd->result = ui_dialog_ok;
    ui_modal_close(&fd->modal);
}


// -----------------------------------------------------------------------------
// confirmation & actions
// -----------------------------------------------------------------------------

static void ui_file_dialog_prompt_overwrite(struct ui_file_dialog *fd, struct str target)
{
    path_normalize(&fd->pending_path, target);
    struct str base = path_base(strbuf_str(&fd->pending_path));
    strbuf_setf(&fd->overwrite_msg, "Overwrite existing file \"%.*s\"?", str_fmt(base));

    ui_dialog_free(fd->overwrite);
    fd->overwrite = ui_dialog_alloc_confirm(
            "Overwrite File", strbuf_cstr(&fd->overwrite_msg), "Overwrite");
    ui_dialog_open(fd->overwrite);
    fd->awaiting_overwrite = ui_dialog_is_open(fd->overwrite);
}

static void ui_file_dialog_confirm_folder(struct ui_file_dialog *fd)
{
    const struct dir_entry *e = ui_file_dialog_entry(fd, ui_table_selected(&fd->files));
    if (e && e->info.is_dir) {
        struct str target = ui_file_dialog_cwd_join(fd, strbuf_str(&e->name));
        if (path_is_dir(target)) {
            ui_file_dialog_complete(fd, target);
            return;
        }
    }

    if (path_is_dir(strbuf_str(&fd->cwd)))
        ui_file_dialog_complete(fd, strbuf_str(&fd->cwd));
}

static void ui_file_dialog_try_confirm(struct ui_file_dialog *fd)
{
    if (fd->mode == ui_file_folder) {
        ui_file_dialog_confirm_folder(fd);
        return;
    }

    struct str trimmed = ui_file_input_str(&fd->filename);
    if (!trimmed.len) {
        const struct dir_entry *e = ui_file_dialog_entry(fd, ui_table_selected(&fd->files));
        if (e && e->info.is_dir)
            ui_file_dialog_enter_dir(fd, ui_file_dialog_cwd_join(fd, strbuf_str(&e->name)));
        return;
    }

    struct str target = ui_file_dialog_cwd_join(fd, trimmed);
    struct file_info info = {0};
    bool exists = file_stat(target, &info);
    if (exists && info.is_dir) {
        ui_input_clear(&fd->filename);
        ui_file_dialog_enter_dir(fd, target);
        return;
    }

    if (str_ends_with(trimmed, str_lit("/"))) return;

    if (fd->mode == ui_file_open) {
        if (exists && info.is_file)
            ui_file_dialog_complete(fd, target);
        return;
    }

    if (exists && !info.is_dir) {
        ui_file_dialog_prompt_overwrite(fd, target);
        return;
    }

    if (!path_is_dir(path_parent(target))) return;
    ui_file_dialog_complete(fd, target);
}

static void ui_file_dialog_try_mkdir(struct ui_file_dialog *fd)
{
    struct str trimmed = ui_file_input_str(&fd->mkdir_in);
    if (!path_is_valid_name(trimmed)) return;

    if (!dir_create(ui_file_dialog_cwd_join(fd, trimmed))) return;

    ui_file_dialog_set_mkdir(fd, false);
    ui_file_dialog_refresh(fd, trimmed);
}

static void ui_file_dialog_poll_dropdown(struct ui_file_dialog *fd)
{
    if (fd->mode == ui_file_folder || !fd->filter_exts.len) return;
    if (!ui_dropdown_event(&fd->filter)) return;
    ui_file_dialog_refresh(fd, str_nil());
}

static bool ui_file_dialog_poll_suboverlays(struct ui_file_dialog *fd)
{
    if (fd->awaiting_overwrite && fd->overwrite) {
        enum ui_dialog_res ow = ui_dialog_event(fd->overwrite);
        if (ow == ui_dialog_ok) {
            fd->awaiting_overwrite = false;
            ui_file_dialog_complete(fd, strbuf_str(&fd->pending_path));
            return true;
        }
        if (ow == ui_dialog_cancel)
            fd->awaiting_overwrite = false;
    }
    else if (ui_modal_is_open(&fd->modal) && !ui_menu_is_open(&fd->filter)) {
        ui_file_dialog_poll_dropdown(fd);
    }
    return false;
}

static void ui_file_dialog_event_mkdir(struct ui_file_dialog *fd)
{
    if (!ui_file_dialog_mkdir_open(fd)) return;

    const struct ui_widget *foc = ui_focus_element();
    bool foc_mkdir = foc == &fd->mkdir_in.w ||
                     foc == &fd->mkdir_ok.w ||
                     foc == &fd->mkdir_cancel.w;
    if (ui_button_event(&fd->mkdir_cancel) ||
        (foc_mkdir && ev_key_press(ev_key_escape, ev_mods_nil))) {
        ui_file_dialog_set_mkdir(fd, false);
        return;
    }

    bool enter = ui_input_event(&fd->mkdir_in);
    bool click = ui_button_event(&fd->mkdir_ok);
    if (enter || click) ui_file_dialog_try_mkdir(fd);
}

static void ui_file_dialog_event_nav(struct ui_file_dialog *fd)
{
    if (ev_key_press('l', ev_mods_ctrl)) {
        ui_input_focus(&fd->path);
        ui_input_select_all(&fd->path);
    }

    if (ui_button_event(&fd->up))
        ui_file_dialog_enter_dir(fd, path_parent(strbuf_str(&fd->cwd)));

    if (ui_input_event(&fd->path)) {
        struct str trimmed = ui_file_input_str(&fd->path);
        struct str target = !str_empty(trimmed)
            ? ui_file_dialog_cwd_join(fd, trimmed)
            : str_nil();
        if (path_is_dir(target))
            ui_file_dialog_enter_dir(fd, target);
        else
            ui_input_set_end(&fd->path, strbuf_cstr(&fd->cwd));
    }

    if (ui_button_event(&fd->new_dir))
        ui_file_dialog_set_mkdir(fd, !ui_file_dialog_mkdir_open(fd));

    if (ui_checkbox_event(&fd->hidden)) {
        fd->show_hidden = ui_checkbox_checked(&fd->hidden);
        ui_file_dialog_refresh(fd, str_nil());
    }
}

static void ui_file_dialog_event_body(struct ui_file_dialog *fd)
{
    uint64_t place = ui_list_event(&fd->places);
    if (place >= 1 && place <= fd->places_len)
        ui_file_dialog_enter_dir(fd, strbuf_str(&fd->places_paths[place - 1]));

    if (ui_splitter_event(&fd->split))
        ui_node_set_w(ui_modal_layout(&fd->modal), fd->places.w.node, ui_px(fd->places_w));

    uint64_t ev = ui_table_event(&fd->files);
    if (ui_table_sort_changed(&fd->files)) {
        locus_cleanup(strbuf_free) struct strbuf sel = {0};
        const struct dir_entry *cur = ui_file_dialog_entry(fd, ui_table_selected(&fd->files));
        if (cur) strbuf_set(&sel, strbuf_str(&cur->name));
        ui_file_dialog_populate(fd, strbuf_str(&sel));
        return;
    }

    const struct dir_entry *e = ui_file_dialog_entry(fd, ev);
    if (!e) return;

    if (!e->info.is_dir && fd->mode != ui_file_folder)
        ui_input_set_end(&fd->filename, strbuf_cstr(&e->name));

    if (!ui_table_activated(&fd->files)) return;

    if (e->info.is_dir)
        ui_file_dialog_enter_dir(fd, ui_file_dialog_cwd_join(fd, strbuf_str(&e->name)));
    else
        ui_file_dialog_try_confirm(fd);
}


// -----------------------------------------------------------------------------
// modal ops
// -----------------------------------------------------------------------------

static void ui_file_dialog_cancel(struct ui_file_dialog *fd, bool close_modal)
{
    ui_file_dialog_close_suboverlays(fd);
    strbuf_clear(&fd->result_path);
    fd->result = ui_dialog_cancel;
    if (close_modal) ui_modal_close(&fd->modal);
}

static void ui_file_dialog_modal_event(struct ui_modal *m)
{
    struct ui_file_dialog *fd = (struct ui_file_dialog *) m;

    if (ui_file_dialog_poll_suboverlays(fd)) return;

    ui_file_dialog_event_mkdir(fd);
    ui_file_dialog_event_nav(fd);
    if (!m->open) return;

    ui_file_dialog_event_body(fd);
    if (!m->open) return;

    if (fd->mode != ui_file_folder && ui_input_event(&fd->filename)) {
        ui_file_dialog_try_confirm(fd);
        return;
    }

    ui_file_dialog_poll_dropdown(fd);

    if (ui_button_event(&fd->cancel)) {
        ui_file_dialog_cancel(fd, true);
        return;
    }

    if (ui_button_event(&fd->ok))
        ui_file_dialog_try_confirm(fd);
}

static void ui_file_dialog_modal_dismiss(struct ui_modal *m)
{
    ui_file_dialog_cancel((struct ui_file_dialog *) m, false);
}

static const struct ui_modal_ops ui_file_dialog_modal_ops = {
    .event = ui_file_dialog_modal_event,
    .dismiss = ui_file_dialog_modal_dismiss,
};


// -----------------------------------------------------------------------------
// file_dialog
// -----------------------------------------------------------------------------

struct ui_file_dialog *ui_file_dialog_alloc_opts(struct ui_file_dialog_opts opts)
{
    assert(opts.mode < array_len(ui_file_mode_meta));
    const struct ui_file_dialog_style *s = opts.style ? opts.style : &ui_st.file_dialog;
    struct dim sz = make_dim(
            opts.size.w > 0 ? opts.size.w : s->default_size.w,
            opts.size.h > 0 ? opts.size.h : s->default_size.h);
    const char *title = opts.title ? opts.title : ui_file_mode_meta[opts.mode].title;

    struct ui_file_dialog *fd = mem_alloc_t(fd);
    *fd = (struct ui_file_dialog) {
        .modal = ui_modal(
                .title = title,
                .id = "file_dialog",
                .size = sz,
                .min_size = s->min_size,
                .closable = true,
                .resizable = true,
                .ops = &ui_file_dialog_modal_ops),
        .s = s,
        .mode = opts.mode,
        .show_hidden = opts.show_hidden,
        .mkdir_node = ui_node_nil,
        .places_w = s->places_w,
        .up = ui_button(.icon = icon_chevron_left, .tooltip = "Parent Directory", .id = "up"),
        .path = ui_input(.placeholder = "Path", .mono = true, .id = "path"),
        .new_dir = ui_button(.icon = icon_plus, .tooltip = "New Folder", .id = "new_dir"),
        .hidden = ui_checkbox(.text = "Hidden", .checked = opts.show_hidden, .id = "hidden"),
        .mkdir_in = ui_input(.placeholder = "Folder name", .id = "mkdir_name"),
        .mkdir_ok = ui_button(.text = "Create", .variant = ui_btn_primary, .id = "mkdir_create"),
        .mkdir_cancel = ui_button(.text = "Cancel", .id = "mkdir_cancel"),
        .places = ui_list(.row_h = s->row_h, .id = "places"),
        .split = ui_splitter(
                .dir = ui_dir_row, .target = &fd->places_w,
                .min = s->places_min, .max = s->places_max,
                .reset_val = s->places_w, .id = "split"),
        .files = ui_table(
                .cols = opts.mode == ui_file_folder ? ui_file_folder_cols : ui_file_cols,
                .cols_len = opts.mode == ui_file_folder
                    ? array_len(ui_file_folder_cols)
                    : array_len(ui_file_cols),
                .sort_col = 0,
                .sort_dir = ui_table_sort_asc,
                .row_h = s->row_h,
                .id = "files"),
        .filename = ui_input(
                .placeholder = "Filename",
                .value = opts.filename,
                .id = "filename"),
        .filter = ui_dropdown(.id = "filter"),
        .cancel = ui_button(.text = "Cancel", .id = "cancel"),
        .ok = ui_button(
                .text = ui_file_mode_meta[opts.mode].ok,
                .variant = ui_btn_primary,
                .id = "ok"),
    };

    (void) path_resolve_dir(&fd->init_dir, make_str_cstr(opts.dir), str_nil());
    strbuf_set(&fd->cwd, strbuf_str(&fd->init_dir));
    ui_file_dialog_init_filters(fd, &opts);
    ui_file_dialog_build_layout(fd);
    return fd;
}

void ui_file_dialog_free(struct ui_file_dialog *fd)
{
    if (!fd) return;
    ui_file_dialog_close(fd);
    ui_dialog_free(fd->overwrite);

    if (fd->modal.panel)
        ui_layout_tree_clear(&fd->modal.panel->layout);
    ui_modal_free(&fd->modal);

    ui_button_free(&fd->up);
    ui_button_free(&fd->new_dir);
    ui_button_free(&fd->ok);
    ui_button_free(&fd->cancel);
    ui_button_free(&fd->mkdir_ok);
    ui_button_free(&fd->mkdir_cancel);
    ui_input_free(&fd->path);
    ui_input_free(&fd->filename);
    ui_input_free(&fd->mkdir_in);
    ui_checkbox_free(&fd->hidden);
    ui_splitter_free(&fd->split);
    ui_list_free(&fd->places);
    ui_table_free(&fd->files);
    ui_dropdown_free(&fd->filter);

    strbuf_free(&fd->init_dir);
    strbuf_free(&fd->cwd);
    strbuf_free(&fd->result_path);
    strbuf_free(&fd->pending_path);
    strbuf_free(&fd->overwrite_msg);

    dir_entry_arr_free(&fd->entries);

    for (size_t i = 0; i < fd->filter_exts.cap; ++i)
        strbuf_free(&fd->filter_exts.v[i]);
    arr_free(&fd->filter_exts);

    for (size_t i = 0; i < ui_file_places_cap; ++i)
        strbuf_free(&fd->places_paths[i]);

    mem_free(fd);
}

void ui_file_dialog_open(
        struct ui_file_dialog *fd, const char *dir, const char *filename)
{
    assert(fd);

    ui_file_dialog_close_suboverlays(fd);

    fd->result = ui_dialog_none;
    strbuf_clear(&fd->result_path);
    ui_file_dialog_set_mkdir(fd, false);

    struct str dir_s = make_str_cstr(dir);
    (void) path_resolve_dir(&fd->cwd, dir_s, strbuf_str(&fd->init_dir));
    if (path_is_dir(dir_s))
        strbuf_set(&fd->init_dir, strbuf_str(&fd->cwd));

    if (fd->mode != ui_file_folder)
        ui_input_set_end(&fd->filename, filename);

    ui_checkbox_set_checked(&fd->hidden, fd->show_hidden);
    ui_file_dialog_sync_places(fd);
    ui_file_dialog_refresh(fd, make_str_cstr(filename));

    if (ui_modal_open(&fd->modal) && !ui_overlay_blocks_panel(ui_modal_panel(&fd->modal))) {
        ui_focus_acquire(
                ui_modal_panel(&fd->modal),
                fd->mode == ui_file_folder ? &fd->files.w : &fd->filename.w);
    }
}

void ui_file_dialog_close(struct ui_file_dialog *fd)
{
    assert(fd);
    ui_file_dialog_close_suboverlays(fd);
    ui_modal_close(&fd->modal);
}

bool ui_file_dialog_is_open(const struct ui_file_dialog *fd)
{
    assert(fd);
    return ui_modal_is_open(&fd->modal);
}

enum ui_dialog_res ui_file_dialog_event(struct ui_file_dialog *fd)
{
    assert(fd);

    (void) ui_file_dialog_poll_suboverlays(fd);

    enum ui_dialog_res res = fd->result;
    fd->result = ui_dialog_none;
    return res;
}

struct str ui_file_dialog_path(const struct ui_file_dialog *fd)
{
    assert(fd);
    return strbuf_str(&fd->result_path);
}

struct rect ui_file_dialog_rect(const struct ui_file_dialog *fd)
{
    assert(fd);
    return ui_modal_rect(&fd->modal);
}

struct rect ui_file_dialog_elem(const struct ui_file_dialog *fd, struct str id)
{
    assert(fd);
    if (str_starts_with(id, str_lit("files.col."))) {
        struct str tail = str_strip_prefix(id, str_lit("files.col."));
        if (tail.len == 1 && tail.str[0] >= '0' && tail.str[0] <= '7')
            return ui_table_header_rect(&fd->files, (size_t) (tail.str[0] - '0'));
        return rect_nil();
    }
    return ui_modal_elem(&fd->modal, id);
}
