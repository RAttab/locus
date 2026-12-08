/* ui_file_dialog.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static const char *ui_file_dialog_default_title(enum ui_file_mode mode)
{
    switch (mode)
    {
    case ui_file_open:   { return "Open File"; }
    case ui_file_save:   { return "Save File"; }
    case ui_file_folder: { return "Select Folder"; }
    default:             { assert(false); }
    }
}

static const char *ui_file_dialog_ok_text(enum ui_file_mode mode)
{
    switch (mode)
    {
    case ui_file_open:   { return "Open"; }
    case ui_file_save:   { return "Save"; }
    case ui_file_folder: { return "Select"; }
    default:             { assert(false); }
    }
}

static void ui_file_dialog_build_layout(struct ui_file_dialog *fd)
{
    struct ui_panel *panel = ui_modal_panel(&fd->modal);
    const struct ui_file_dialog_style *s = fd->s;

    ui_layout_build(panel) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = s->gap) {
            ui_row(.w = ui_grow(1), .gap = s->bar_gap, .align = ui_align_center) {
                ui_item(&fd->up);
                ui_item(&fd->path, .w = ui_grow(1));
                ui_item(&fd->new_dir);
                ui_item(&fd->hidden);
            }

            ui_row(.w = ui_grow(1), .gap = s->bar_gap, .align = ui_align_center,
                   .hidden = true, .handle = &fd->mkdir_blk) {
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
                if (fd->mode != ui_file_folder) ui_item(&fd->filename, .w = ui_grow(1));
                else ui_spacer();
                if (fd->mode != ui_file_folder && fd->filter_exts.len > 0)
                    ui_item(&fd->filter);
                ui_item(&fd->cancel);
                ui_item(&fd->ok);
            }
        }
    }
    fd->built_self = fd;
}

static void ui_file_dialog_set_mkdir(struct ui_file_dialog *fd, bool open)
{
    fd->mkdir_open = open;
    ui_block_visible(ui_modal_layout(&fd->modal), fd->mkdir_blk, open);
    if (ui_modal_is_open(&fd->modal))
        ui_panel_solve(fd->modal.panel, fd->modal.panel->w.r);
    if (open) {
        ui_input_clear(&fd->mkdir_in);
        ui_input_focus(&fd->mkdir_in);
    }
}

static void ui_file_dialog_enter_dir(struct ui_file_dialog *fd, const char *dir)
{
    if (!ui_file_is_dir(dir)) return;
    ui_file_normalize_dir(&fd->cwd, dir);
    ui_file_dialog_refresh(fd, nullptr);
}

static void ui_file_dialog_complete(struct ui_file_dialog *fd, struct str path)
{
    strbuf_set(&fd->result_path, path);
    fd->result = ui_modal_ok;
    ui_modal_close(&fd->modal);
}


// -----------------------------------------------------------------------------
// confirmation & actions
// -----------------------------------------------------------------------------

static void ui_file_dialog_prompt_overwrite(
        struct ui_file_dialog *fd, struct str target, const char *name)
{
    strbuf_set(&fd->pending_path, target);
    strbuf_setf(&fd->overwrite_msg, "Overwrite existing file \"%s\"?", name);

    ui_modal_free(&fd->overwrite);
    fd->overwrite = ui_modal_confirm(
            "Overwrite File", strbuf_cstr(&fd->overwrite_msg), "Overwrite");
    fd->awaiting_overwrite = true;
    ui_modal_open(&fd->overwrite);
}

static void ui_file_dialog_confirm_folder(struct ui_file_dialog *fd)
{
    uint64_t sel = ui_list_selected(&fd->files);
    if (sel >= 1 && sel <= fd->entries.len) {
        const struct ui_file_entry *e = &fd->entries.v[sel - 1];
        if (e->is_dir) {
            ui_file_join_path(
                    &fd->pending_path, strbuf_cstr(&fd->cwd), strbuf_cstr(&e->name));
            if (ui_file_is_dir(strbuf_cstr(&fd->pending_path))) {
                ui_file_dialog_complete(fd, strbuf_str(&fd->pending_path));
                return;
            }
        }
    }

    if (ui_file_is_dir(strbuf_cstr(&fd->cwd)))
        ui_file_dialog_complete(fd, strbuf_str(&fd->cwd));
}

static void ui_file_dialog_try_confirm(struct ui_file_dialog *fd)
{
    if (fd->mode == ui_file_folder) {
        ui_file_dialog_confirm_folder(fd);
        return;
    }

    const char *raw = nullptr;
    size_t len = ui_input_get_str(&fd->filename, &raw);
    struct str trimmed = str_trim_right(make_str(raw, len));
    if (!trimmed.len) {
        uint64_t sel = ui_list_selected(&fd->files);
        if (sel >= 1 && sel <= fd->entries.len && fd->entries.v[sel - 1].is_dir) {
            ui_file_join_path(
                    &fd->pending_path, strbuf_cstr(&fd->cwd),
                    strbuf_cstr(&fd->entries.v[sel - 1].name));
            ui_file_dialog_enter_dir(fd, strbuf_cstr(&fd->pending_path));
        }
        return;
    }

    locus_cleanup(strbuf_free) struct strbuf name = strbuf_from(trimmed);
    ui_file_join_path(&fd->pending_path, strbuf_cstr(&fd->cwd), strbuf_cstr(&name));
    const char *target = strbuf_cstr(&fd->pending_path);

    struct file_info info = {0};
    bool stat_ok = file_stat(target, &info);
    if (stat_ok && info.exists && info.is_dir) {
        ui_input_clear(&fd->filename);
        ui_file_dialog_enter_dir(fd, target);
        return;
    }

    if (fd->mode == ui_file_open) {
        if (stat_ok && info.exists && !info.is_dir)
            ui_file_dialog_complete(fd, strbuf_str(&fd->pending_path));
        return;
    }

    if (stat_ok && info.exists && !info.is_dir) {
        ui_file_dialog_prompt_overwrite(fd, strbuf_str(&fd->pending_path), strbuf_cstr(&name));
        return;
    }

    ui_file_dialog_complete(fd, strbuf_str(&fd->pending_path));
}

static void ui_file_dialog_try_mkdir(struct ui_file_dialog *fd)
{
    const char *raw = nullptr;
    size_t len = ui_input_get_str(&fd->mkdir_in, &raw);
    struct str trimmed = str_trim_right(make_str(raw, len));
    if (!trimmed.len || str_eq(trimmed, str_lit(".")) || str_eq(trimmed, str_lit("..")))
        return;
    if (str_find_char(trimmed, '/') < trimmed.len) return;

    locus_cleanup(strbuf_free) struct strbuf name = strbuf_from(trimmed);
    ui_file_join_path(&fd->pending_path, strbuf_cstr(&fd->cwd), strbuf_cstr(&name));
    if (!dir_create(strbuf_cstr(&fd->pending_path))) return;

    ui_file_dialog_set_mkdir(fd, false);
    ui_file_dialog_refresh(fd, strbuf_cstr(&name));
}

static void ui_file_dialog_poll_dropdown(struct ui_file_dialog *fd)
{
    if (fd->mode == ui_file_folder || !fd->filter_exts.len) return;
    if (!ui_dropdown_event(&fd->filter)) return;

    uint64_t sel = ui_dropdown_selected(&fd->filter);
    if (sel >= 1 && sel <= fd->filter_exts.len) {
        fd->active_filter = (size_t) (sel - 1);
        ui_file_dialog_refresh(fd, nullptr);
    }
}

static void ui_file_dialog_event_nav(struct ui_file_dialog *fd)
{
    if (ev_key_press('l', ev_mods_ctrl)) {
        ui_input_focus(&fd->path);
        fd->path.carret = fd->path.buf.len;
    }

    if (ui_button_event(&fd->up)) {
        char parent[PATH_MAX] = {0};
        if (path_parent(parent, sizeof(parent), strbuf_cstr(&fd->cwd)) > 0)
            ui_file_dialog_enter_dir(fd, parent);
    }

    if (ui_input_event(&fd->path)) {
        const char *raw = nullptr;
        size_t len = ui_input_get_str(&fd->path, &raw);
        struct str trimmed = str_trim_right(make_str(raw, len));
        locus_cleanup(strbuf_free) struct strbuf p = strbuf_from(trimmed);
        if (p.len && ui_file_is_dir(strbuf_cstr(&p)))
            ui_file_dialog_enter_dir(fd, strbuf_cstr(&p));
        else
            ui_input_set(&fd->path, strbuf_cstr(&fd->cwd));
    }

    if (ui_button_event(&fd->new_dir))
        ui_file_dialog_set_mkdir(fd, !fd->mkdir_open);

    if (ui_checkbox_event(&fd->hidden)) {
        fd->show_hidden = ui_checkbox_checked(&fd->hidden);
        ui_file_dialog_refresh(fd, nullptr);
    }
}

static void ui_file_dialog_event_body(struct ui_file_dialog *fd)
{
    uint64_t place = ui_list_event(&fd->places);
    if (place >= 1 && place <= fd->places_len)
        ui_file_dialog_enter_dir(fd, strbuf_cstr(&fd->places_paths[place - 1]));

    if (ui_splitter_event(&fd->split)) {
        struct ui_layout_tree *tree = ui_modal_layout(&fd->modal);
        if (fd->places.w.node_ix < tree->nodes.len)
            tree->nodes.v[fd->places.w.node_ix].w = ui_px(fd->places_w);
    }

    uint64_t hit = ui_list_event(&fd->files);
    if (hit >= 1 && hit <= fd->entries.len) {
        const struct ui_file_entry *e = &fd->entries.v[hit - 1];
        if (!e->is_dir && fd->mode != ui_file_folder) {
            ui_input_set(&fd->filename, strbuf_cstr(&e->name));
            fd->filename.carret = fd->filename.buf.len;
        }

        if (ui_list_activated(&fd->files)) {
            if (e->is_dir) {
                ui_file_join_path(
                        &fd->pending_path, strbuf_cstr(&fd->cwd), strbuf_cstr(&e->name));
                ui_file_dialog_enter_dir(fd, strbuf_cstr(&fd->pending_path));
            }
            else {
                ui_file_dialog_try_confirm(fd);
            }
        }
    }
}

static void ui_file_dialog_modal_event(void *user)
{
    struct ui_file_dialog *fd = user;
    if (!fd || !ui_modal_is_open(&fd->modal)) return;

    if (fd->mkdir_open) {
        if (ui_button_event(&fd->mkdir_cancel) ||
            (ui_focus_element() == &fd->mkdir_in.w &&
             ev_key_press(ev_key_escape, ev_mods_nil))) {
            ui_file_dialog_set_mkdir(fd, false);
        }
        else {
            bool enter = ui_input_event(&fd->mkdir_in);
            bool click = ui_button_event(&fd->mkdir_ok);
            if (enter || click) ui_file_dialog_try_mkdir(fd);
        }
    }

    ui_file_dialog_event_nav(fd);
    ui_file_dialog_event_body(fd);

    if (fd->mode != ui_file_folder && ui_input_event(&fd->filename)) {
        ui_file_dialog_try_confirm(fd);
        return;
    }

    ui_file_dialog_poll_dropdown(fd);

    if (ui_button_event(&fd->cancel)) {
        strbuf_clear(&fd->result_path);
        fd->result = ui_modal_cancel;
        ui_modal_close(&fd->modal);
        return;
    }

    if (ui_button_event(&fd->ok))
        ui_file_dialog_try_confirm(fd);
}


// -----------------------------------------------------------------------------
// file_dialog
// -----------------------------------------------------------------------------

struct ui_file_dialog ui_file_dialog_new(struct ui_file_dialog_opts opts)
{
    const struct ui_file_dialog_style *s = &ui_st.file_dialog;
    struct dim sz = make_dim(
            opts.size.w > 0 ? opts.size.w : s->default_size.w,
            opts.size.h > 0 ? opts.size.h : s->default_size.h);

    struct ui_file_dialog fd = {
        .s = s,
        .mode = opts.mode,
        .show_hidden = opts.show_hidden,
        .places_w = s->places_w,
        .modal = ui_modal(
                .title = opts.title ? opts.title : ui_file_dialog_default_title(opts.mode),
                .size = sz,
                .closable = true,
                .custom_body = true,
                .id = "file_dialog"),
        .up = ui_button(.icon = icon_chevron_left, .tooltip = "Parent Directory", .id = "up"),
        .path = ui_input(.placeholder = "Path", .mono = true, .id = "path"),
        .new_dir = ui_button(.icon = icon_plus, .tooltip = "New Folder", .id = "new_dir"),
        .hidden = ui_checkbox(.text = "Hidden", .checked = opts.show_hidden, .id = "hidden"),
        .mkdir_in = ui_input(.placeholder = "Folder name", .id = "mkdir_name"),
        .mkdir_ok = ui_button(.text = "Create", .variant = ui_btn_primary, .id = "mkdir_create"),
        .mkdir_cancel = ui_button(.text = "Cancel", .id = "mkdir_cancel"),
        .places = ui_list(.row_h = s->row_h, .id = "places"),
        .split = ui_splitter(
                .dir = ui_dir_row, .target = &fd.places_w,
                .min = s->places_min, .max = s->places_max,
                .reset_val = s->places_w, .id = "split"),
        .files = ui_list(.row_h = s->row_h, .id = "files"),
        .filename = ui_input(
                .placeholder = "Filename",
                .value = opts.filename,
                .id = "filename"),
        .filter = ui_dropdown(.id = "filter"),
        .cancel = ui_button(.text = "Cancel", .id = "cancel"),
        .ok = ui_button(
                .text = ui_file_dialog_ok_text(opts.mode),
                .variant = ui_btn_primary,
                .id = "ok"),
    };

    ui_file_resolve_dir(&fd.init_dir, opts.dir, nullptr);
    strbuf_set(&fd.cwd, strbuf_str(&fd.init_dir));

    if (opts.filters && opts.filters_len > 0) {
        for (size_t i = 0; i < opts.filters_len; ++i) {
            const struct ui_file_filter *f = &opts.filters[i];
            struct strbuf *ext = arr_add(&fd.filter_exts);
            strbuf_set_cstr(ext, f->ext ? f->ext : "");
            ui_dropdown_add(&fd.filter, (struct ui_dropdown_item) {
                .id = (uint64_t) (i + 1),
                .text = f->label ? f->label : (f->ext ? f->ext : "All Files (*)"),
            });
        }
        (void) ui_dropdown_select(&fd.filter, 1);
    }

    return fd;
}

void ui_file_dialog_free(struct ui_file_dialog *fd)
{
    if (!fd) return;
    ui_file_dialog_close(fd);
    ui_modal_free(&fd->overwrite);

    if (fd->modal.panel && fd->built_self != fd)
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
    ui_list_free(&fd->files);
    ui_dropdown_free(&fd->filter);

    strbuf_free(&fd->init_dir);
    strbuf_free(&fd->cwd);
    strbuf_free(&fd->result_path);
    strbuf_free(&fd->pending_path);
    strbuf_free(&fd->overwrite_msg);

    for (size_t i = 0; i < fd->entries.cap; ++i)
        strbuf_free(&fd->entries.v[i].name);
    arr_free(&fd->entries);

    for (size_t i = 0; i < fd->filter_exts.cap; ++i)
        strbuf_free(&fd->filter_exts.v[i]);
    arr_free(&fd->filter_exts);

    for (size_t i = 0; i < array_len(fd->places_paths); ++i)
        strbuf_free(&fd->places_paths[i]);

    *fd = (struct ui_file_dialog) {0};
}

void ui_file_dialog_open(
        struct ui_file_dialog *fd, const char *dir, const char *filename)
{
    assert(fd);

    if (fd->awaiting_overwrite || ui_modal_is_open(&fd->overwrite)) {
        ui_modal_close(&fd->overwrite);
        fd->awaiting_overwrite = false;
    }
    if (ui_menu_is_open(&fd->filter))
        ui_menu_close_popup();

    fd->split.target = &fd->places_w;
    ui_modal_set_event(&fd->modal, ui_file_dialog_modal_event, fd);

    if (fd->built_self != fd)
        ui_file_dialog_build_layout(fd);

    fd->result = ui_modal_none;
    fd->awaiting_overwrite = false;
    strbuf_clear(&fd->result_path);
    ui_file_dialog_set_mkdir(fd, false);

    ui_file_resolve_dir(&fd->cwd, dir, strbuf_cstr(&fd->init_dir));
    if (dir && dir[0] && ui_file_is_dir(dir))
        strbuf_set(&fd->init_dir, strbuf_str(&fd->cwd));

    if (fd->mode != ui_file_folder) {
        if (filename) ui_input_set(&fd->filename, filename);
        else ui_input_clear(&fd->filename);
        fd->filename.carret = fd->filename.buf.len;
    }

    ui_checkbox_set_checked(&fd->hidden, fd->show_hidden);
    ui_file_dialog_sync_places(fd);
    ui_file_dialog_refresh(fd, filename);

    ui_modal_open(&fd->modal);
    ui_focus_acquire(
            ui_modal_panel(&fd->modal),
            fd->mode == ui_file_folder ? (void *) &fd->files.w : (void *) &fd->filename.w);
}

void ui_file_dialog_close(struct ui_file_dialog *fd)
{
    if (!fd) return;
    if (fd->awaiting_overwrite) {
        ui_modal_close(&fd->overwrite);
        fd->awaiting_overwrite = false;
    }
    if (ui_menu_is_open(&fd->filter))
        ui_menu_close_popup();
    ui_modal_close(&fd->modal);
}

bool ui_file_dialog_is_open(const struct ui_file_dialog *fd)
{
    return fd && ui_modal_is_open(&fd->modal);
}

enum ui_modal_res ui_file_dialog_event(struct ui_file_dialog *fd)
{
    assert(fd);

    if (fd->awaiting_overwrite) {
        enum ui_modal_res ow = ui_modal_event(&fd->overwrite);
        if (ow == ui_modal_ok) {
            fd->awaiting_overwrite = false;
            ui_file_dialog_complete(fd, strbuf_str(&fd->pending_path));
        }
        else if (ow == ui_modal_cancel) {
            fd->awaiting_overwrite = false;
        }
    }
    else if (ui_modal_is_open(&fd->modal) && !ui_menu_is_open(&fd->filter)) {
        ui_file_dialog_poll_dropdown(fd);
    }

    enum ui_modal_res mr = ui_modal_event(&fd->modal);
    if (mr == ui_modal_cancel && fd->result == ui_modal_none) {
        strbuf_clear(&fd->result_path);
        fd->result = ui_modal_cancel;
    }

    enum ui_modal_res res = fd->result;
    fd->result = ui_modal_none;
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
    if (!ui_file_dialog_is_open(fd) || !fd->modal.panel) return rect_nil();
    if (str_empty(id) || str_eq(id, str_lit("panel")))
        return fd->modal.panel->w.r;
    if (str_eq(id, str_lit("close")))
        return ui_panel_close_rect(fd->modal.panel);

    struct ui_widget *w = ui_layout_find_id(&fd->modal.panel->layout, id);
    if (!w) return rect_nil();
    bool vis = w->visible && (w->node_ix == ui_widget_no_node ||
            ui_block_is_visible(&fd->modal.panel->layout, w->node_ix));
    return (vis && w->w > 0 && w->h > 0) ? w->r : rect_nil();
}
