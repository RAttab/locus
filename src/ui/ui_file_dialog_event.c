/* ui_file_dialog_event.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// confirmation & actions
// -----------------------------------------------------------------------------

static void ui_file_dialog_prompt_overwrite(struct ui_file_dialog *fd, struct str target)
{
    path_normalize(&fd->pending_path, target);
    struct str base = path_base(strbuf_str(&fd->pending_path));
    strbuf_setf(&fd->overwrite.msg, "Overwrite existing file \"%.*s\"?", str_fmt(base));

    ui_dialog_free(fd->overwrite.dlg);
    fd->overwrite.dlg = ui_dialog_alloc_confirm(
            "Overwrite File", strbuf_cstr(&fd->overwrite.msg), "Overwrite");
    ui_dialog_open(fd->overwrite.dlg);
    fd->overwrite.awaiting = ui_dialog_is_open(fd->overwrite.dlg);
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

    if (!strbuf_empty(&fd->default_ext)) {
        struct str def_ext = strbuf_str(&fd->default_ext);
        bool matches_filter = false;
        if (fd->filter.exts.len > 0) {
            uint64_t fid = ui_dropdown_selected(&fd->filter.dd);
            size_t fix = (fid > 0 && fid <= fd->filter.exts.len) ? (size_t) (fid - 1U) : 0U;
            struct str fext = strbuf_str(&fd->filter.exts.v[fix]);
            if (!str_empty(fext) && !str_eq(fext, str_lit("*")) &&
                ui_file_ext_matches_multi(trimmed, fext))
            {
                matches_filter = true;
            }
        }
        if (!matches_filter && !path_has_ext(trimmed, def_ext)) {
            if (def_ext.str[0] != '.') strbuf_push(&fd->pending_path, '.');
            strbuf_append(&fd->pending_path, def_ext);
            target = strbuf_str(&fd->pending_path);
            exists = file_stat(target, &info);
            if (exists && info.is_dir) return;
        }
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
    struct str trimmed = ui_file_input_str(&fd->mkdir.in);
    if (!path_is_valid_name(trimmed)) return;

    if (!dir_create(ui_file_dialog_cwd_join(fd, trimmed))) return;

    ui_file_dialog_set_mkdir(fd, false);
    ui_file_dialog_refresh(fd, trimmed);
}

static void ui_file_dialog_poll_dropdown(struct ui_file_dialog *fd)
{
    if (fd->mode == ui_file_folder || !fd->filter.exts.len) return;
    if (!ui_dropdown_event(&fd->filter.dd)) return;
    ui_file_dialog_refresh(fd, str_nil());
}

static bool ui_file_dialog_poll_suboverlays(struct ui_file_dialog *fd)
{
    if (fd->overwrite.awaiting && fd->overwrite.dlg) {
        enum ui_dialog_res ow = ui_dialog_event(fd->overwrite.dlg);
        if (ow == ui_dialog_ok) {
            fd->overwrite.awaiting = false;
            ui_file_dialog_complete(fd, strbuf_str(&fd->pending_path));
            return true;
        }
        if (ow == ui_dialog_cancel)
            fd->overwrite.awaiting = false;
    }
    else if (ui_modal_is_open(&fd->modal) && !ui_menu_is_open(&fd->filter.dd)) {
        ui_file_dialog_poll_dropdown(fd);
    }
    return false;
}

static void ui_file_dialog_event_mkdir(struct ui_file_dialog *fd)
{
    if (!ui_file_dialog_mkdir_open(fd)) return;

    const struct ui_widget *foc = ui_focus_element();
    bool foc_mkdir = foc == &fd->mkdir.in.w ||
                     foc == &fd->mkdir.ok.w ||
                     foc == &fd->mkdir.cancel.w;
    if (ui_button_event(&fd->mkdir.cancel) ||
        (foc_mkdir && ev_key_press(ev_key_escape, ev_mods_nil))) {
        ui_file_dialog_set_mkdir(fd, false);
        return;
    }

    bool enter = ui_input_event(&fd->mkdir.in);
    bool click = ui_button_event(&fd->mkdir.ok);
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
            ui_input_set_end_str(&fd->path, strbuf_str(&fd->cwd));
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
    uint64_t place = ui_list_event(&fd->places.list);
    if (place >= 1 && place <= fd->places.len)
        ui_file_dialog_enter_dir(fd, strbuf_str(&fd->places.paths[place - 1]));

    if (ui_splitter_event(&fd->split)) {
        ui_node_set_w(
                ui_modal_layout(&fd->modal), fd->places.list.w.node, ui_px(fd->places.w));
    }

    uint64_t ev = ui_table_event(&fd->files);
    if (ui_table_sort_changed(&fd->files)) {
        locus_cleanup(strbuf_free) struct strbuf sel = {0};
        const struct dir_entry *cur = ui_file_dialog_entry(fd, ui_table_selected(&fd->files));
        if (cur) strbuf_set(&sel, strbuf_str(&cur->name));
        ui_file_dialog_populate(fd, strbuf_str(&sel));
        ui_file_preview_sync(fd);
        return;
    }

    ui_file_preview_sync(fd);
    const struct dir_entry *e = ui_file_dialog_entry(fd, ev);
    if (!e) return;

    if (!e->info.is_dir && fd->mode != ui_file_folder)
        ui_input_set_end_str(&fd->filename, strbuf_str(&e->name));

    if (!ui_table_activated(&fd->files)) return;

    if (e->info.is_dir)
        ui_file_dialog_enter_dir(fd, ui_file_dialog_cwd_join(fd, strbuf_str(&e->name)));
    else
        ui_file_dialog_try_confirm(fd);
}


// -----------------------------------------------------------------------------
// modal ops & poll
// -----------------------------------------------------------------------------

static void ui_file_dialog_cancel(struct ui_file_dialog *fd, bool close_modal)
{
    ui_file_dialog_close_suboverlays(fd);
    ui_file_preview_clear(fd);
    strbuf_clear(&fd->result.path);
    fd->result.code = ui_dialog_cancel;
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

enum ui_dialog_res ui_file_dialog_event(struct ui_file_dialog *fd)
{
    assert(fd);

    (void) ui_file_dialog_poll_suboverlays(fd);

    enum ui_dialog_res res = fd->result.code;
    fd->result.code = ui_dialog_none;
    return res;
}
