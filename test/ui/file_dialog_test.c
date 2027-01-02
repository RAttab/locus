/* file_dialog_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct rect file_dialog_list_row_rect(const struct ui_list *list, size_t idx)
{
    struct rect vp = ui_scroll_viewport(&list->scroll);
    unit y = vp.y + (unit) idx * list->row_h - list->scroll.y.off;
    return make_rect(vp.x, y, vp.w, list->row_h);
}

static struct rect file_dialog_table_row_rect(const struct ui_table *table, size_t idx)
{
    return ui_table_row_rect(table, idx);
}

static const char *file_dialog_join(struct strbuf *sb, const char *root, const char *sub)
{
    path_join(sb, make_str_cstr(root), make_str_cstr(sub));
    return strbuf_cstr(sb);
}

static void file_dialog_setup_tree(struct test_loc loc, const char *root)
{
    locus_cleanup(strbuf_free) struct strbuf p = {0};

    expect(dir_create(make_str_cstr(file_dialog_join(&p, root, "AlphaDir"))));
    test_write_file(loc, file_dialog_join(&p, root, "AlphaDir/nested.locus"), "nested", 6);

    expect(dir_create(make_str_cstr(file_dialog_join(&p, root, "zeta_dir"))));
    expect(dir_create(make_str_cstr(file_dialog_join(&p, root, ".hidden_dir"))));

    test_write_file(loc, file_dialog_join(&p, root, "alpha.locus"), "a", 1);

    // 1500 bytes -> formatted as "1.5 KB".
    uint8_t big[1500] = {0};
    test_write_file(loc, file_dialog_join(&p, root, "Beta.LOCUS"), big, sizeof(big));
    test_write_file(loc, file_dialog_join(&p, root, "notes.txt"), "txt", 3);
    test_write_file(loc, file_dialog_join(&p, root, ".secret.locus"), "hidden", 6);
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_file_dialog_open_sort_filter_and_select(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_test_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);
    locus_cleanup(strbuf_free) struct strbuf exp = {0};

    static const struct ui_file_filter filters[] = {
        { "Locus Maps (*.locus)", ".locus" },
        { "All Files (*)", "" },
    };

    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_open,
            .dir = tmp.path,
            .filters = filters,
            .filters_len = array_len(filters));
    require_not_null(fd);

    ui_file_dialog_open(fd, nullptr, nullptr);
    expect(ui_file_dialog_is_open(fd));
    ui_overlay_render();
    render_clear();

    // Directories sorted first (case-insensitive), then matching .locus files; dotfiles hidden.
    require(expect_eq(fd->files.rows.len, 4U));
    expect_eq(fd->files.cols.len, 3U);
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[0].cells[0]), "AlphaDir");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[0].cells[1]), "");
    expect_eq(fd->files.rows.v[0].icon, icon_folder);
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[1].cells[0]), "zeta_dir");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[2].cells[0]), "alpha.locus");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[2].cells[1]), "1 B");
    expect_eq(fd->files.rows.v[2].icon, icon_file_new);
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[3].cells[0]), "Beta.LOCUS");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[3].cells[1]), "1.5 KB");

    // Switch extension filter dropdown to "All Files (*)" -> notes.txt appears immediately.
    struct rect filter_r = ui_file_dialog_elem(fd, str_lit("filter"));
    require(!rect_is_nil(filter_r));
    ui_test_overlay_click(filter_r);
    expect(ui_menu_is_open(&fd->filter.dd));
    struct rect mr = ui_menu_rect(0);
    unit row1_y = mr.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ui_test_overlay_click(make_rect(mr.x, row1_y - 4, mr.w, 8));
    expect(!ui_menu_is_open(nullptr));
    require(expect_eq(fd->files.rows.len, 5U));
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[4].cells[0]), "notes.txt");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[4].cells[1]), "3 B");
    expect_eq(ui_file_dialog_event(fd), ui_dialog_none);

    // Single-click file populates filename input.
    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 2));
    expect_str_eq(strbuf_cstr(&fd->filename.buf), "alpha.locus");

    // Double-click confirms open mode immediately.
    ui_test_overlay_dblclick(file_dialog_table_row_rect(&fd->files, 2));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_ok);
    expect(!ui_file_dialog_is_open(fd));
    expect(str_eq(
            ui_file_dialog_path(fd),
            make_str_cstr(file_dialog_join(&exp, tmp.path, "alpha.locus"))));

    // Reopening and pressing Return in filename confirms cleanly.
    ui_file_dialog_open(fd, tmp.path, "alpha.locus");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
    expect_eq(ui_file_dialog_event(fd), ui_dialog_ok);
    expect(!ui_file_dialog_is_open(fd));

    // Reopening and pressing Escape cancels cleanly.
    ui_file_dialog_open(fd, tmp.path, nullptr);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
    expect_eq(ui_file_dialog_event(fd), ui_dialog_cancel);
    expect(!ui_file_dialog_is_open(fd));
    expect_eq(ui_file_dialog_path(fd).len, 0U);

    ui_file_dialog_free(fd);
    ui_test_end();
}

static void t_file_dialog_save_overwrite_confirm(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_save_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);
    locus_cleanup(strbuf_free) struct strbuf exp = {0};

    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_save,
            .dir = tmp.path,
            .filename = "alpha.locus");
    require_not_null(fd);

    ui_file_dialog_open(fd, tmp.path, "alpha.locus");
    ui_overlay_render();
    render_clear();

    // Clicking Save on an existing file pushes nested overwrite confirmation modal.
    struct rect ok_r = ui_file_dialog_elem(fd, str_lit("ok"));
    ui_test_overlay_click(ok_r);
    expect_eq(ui_file_dialog_event(fd), ui_dialog_none);
    expect(ui_file_dialog_is_open(fd));
    expect(fd->overwrite.awaiting);
    require_not_null(fd->overwrite.dlg);
    expect(ui_dialog_is_open(fd->overwrite.dlg));

    // Cancelling overwrite keeps file dialog open.
    ui_test_overlay_click(ui_dialog_btn_rect(fd->overwrite.dlg, ui_dialog_cancel));
    expect(!fd->overwrite.awaiting);
    expect(ui_file_dialog_is_open(fd));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_none);

    // Clicking Save again -> confirming Overwrite completes immediately with ui_dialog_ok.
    ui_test_overlay_click(ok_r);
    expect(fd->overwrite.awaiting);
    ui_test_overlay_click(ui_dialog_btn_rect(fd->overwrite.dlg, ui_dialog_ok));
    expect(!ui_file_dialog_is_open(fd));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_ok);
    expect(str_eq(
            ui_file_dialog_path(fd),
            make_str_cstr(file_dialog_join(&exp, tmp.path, "alpha.locus"))));

    // Normalized path with "//" formats overwrite basename without aliasing corruption.
    ui_file_dialog_open(fd, tmp.path, "AlphaDir//nested.locus");
    ui_overlay_render();
    render_clear();
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    expect(fd->overwrite.awaiting);
    expect_str_eq(strbuf_cstr(&fd->overwrite.msg), "Overwrite existing file \"nested.locus\"?");
    ui_test_overlay_click(ui_dialog_btn_rect(fd->overwrite.dlg, ui_dialog_ok));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_ok);
    expect(str_eq(
            ui_file_dialog_path(fd),
            make_str_cstr(file_dialog_join(&exp, tmp.path, "AlphaDir/nested.locus"))));

    // Saving a new (non-existent) filename confirms immediately without overwrite modal.
    ui_file_dialog_open(fd, tmp.path, "fresh.locus");
    ui_overlay_render();
    render_clear();
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    expect(!fd->overwrite.awaiting);
    expect_eq(ui_file_dialog_event(fd), ui_dialog_ok);
    expect(str_eq(
            ui_file_dialog_path(fd),
            make_str_cstr(file_dialog_join(&exp, tmp.path, "fresh.locus"))));

    ui_file_dialog_free(fd);
    ui_test_end();
}

static void t_file_dialog_save_default_ext(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_defext_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);
    locus_cleanup(strbuf_free) struct strbuf exp = {0};

    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_save,
            .dir = tmp.path,
            .default_ext = ".locus");
    require_not_null(fd);

    // Existing alpha.locus + user enters "alpha" without extension -> prompts overwrite!
    ui_file_dialog_open(fd, tmp.path, "alpha");
    ui_overlay_render();
    render_clear();
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_none);
    expect(ui_file_dialog_is_open(fd));
    expect(fd->overwrite.awaiting);
    expect_str_eq(strbuf_cstr(&fd->overwrite.msg), "Overwrite existing file \"alpha.locus\"?");

    ui_test_overlay_click(ui_dialog_btn_rect(fd->overwrite.dlg, ui_dialog_ok));
    expect(!ui_file_dialog_is_open(fd));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_ok);
    expect(str_eq(
            ui_file_dialog_path(fd),
            make_str_cstr(file_dialog_join(&exp, tmp.path, "alpha.locus"))));

    // Non-existent "fresh_no_ext" -> completes with ".locus" appended without overwrite prompt.
    ui_file_dialog_open(fd, tmp.path, "fresh_no_ext");
    ui_overlay_render();
    render_clear();
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    expect(!fd->overwrite.awaiting);
    expect(!ui_file_dialog_is_open(fd));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_ok);
    expect(str_eq(
            ui_file_dialog_path(fd),
            make_str_cstr(file_dialog_join(&exp, tmp.path, "fresh_no_ext.locus"))));

    ui_file_dialog_free(fd);
    ui_test_end();
}

static void t_file_dialog_folder_and_nav(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_nav_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);
    locus_cleanup(strbuf_free) struct strbuf sub = {0};
    file_dialog_join(&sub, tmp.path, "AlphaDir");

    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_folder,
            .dir = tmp.path);
    require_not_null(fd);

    ui_file_dialog_open(fd, tmp.path, nullptr);
    ui_overlay_render();
    render_clear();

    // Folder mode hides filename and filter widgets, uses 2 columns, and lists only directories.
    expect(rect_is_nil(ui_file_dialog_elem(fd, str_lit("filename"))));
    expect(rect_is_nil(ui_file_dialog_elem(fd, str_lit("filter"))));
    expect_eq(fd->files.cols.len, 2U);
    require(expect_eq(fd->files.rows.len, 2U));

    // Show Hidden toggle reveals .hidden_dir.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("hidden")));
    expect(fd->show_hidden);
    require(expect_eq(fd->files.rows.len, 3U));
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[0].cells[0]), ".hidden_dir");

    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("hidden")));
    expect(!fd->show_hidden);
    expect_eq(fd->files.rows.len, 2U);

    // Double-click AlphaDir enters it; Up returns to tmp.path and resets scroll offset.
    ui_test_overlay_dblclick(file_dialog_table_row_rect(&fd->files, 0));
    expect_str_eq(strbuf_cstr(&fd->cwd), strbuf_cstr(&sub));

    fd->files.scroll.y.off = 48;
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("up")));
    expect_str_eq(strbuf_cstr(&fd->cwd), tmp.path);
    expect_eq(fd->files.scroll.y.off, 0);

    // Ctrl+L focuses path input; relative entry resolves against fd->cwd.
    ev_inject_key('l', ev_state_down, ev_mods_ctrl);
    ui_overlay_event();
    expect_eq(ui_focus_element(), &fd->path.w);

    ui_input_clear(&fd->path);
    ui_test_overlay_type_str("AlphaDir");
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
    expect_str_eq(strbuf_cstr(&fd->cwd), strbuf_cstr(&sub));

    // Quick Places click on "Current" returns to init_dir (tmp.path).
    for (size_t i = 0; i < fd->places.len; ++i) {
        if (str_eq(strbuf_str(&fd->places.paths[i]), make_str_cstr(tmp.path))) {
            ui_test_overlay_click(file_dialog_list_row_rect(&fd->places.list, i));
            break;
        }
    }
    expect_str_eq(strbuf_cstr(&fd->cwd), tmp.path);

    ui_file_dialog_free(fd);
    ui_test_end();
}

static void t_file_dialog_mkdir_and_cancel(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_mkdir_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);
    locus_cleanup(strbuf_free) struct strbuf created = {0};

    struct ui_file_dialog *fd = ui_file_dialog_alloc(.mode = ui_file_folder, .dir = tmp.path);
    require_not_null(fd);
    ui_file_dialog_open(fd, tmp.path, nullptr);
    ui_overlay_render();
    render_clear();

    // New Folder inline bar creates directory on disk and selects it.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("new_dir")));
    expect(ui_node_is_visible(ui_modal_layout(&fd->modal), fd->mkdir.node));
    expect(!rect_is_nil(ui_file_dialog_elem(fd, str_lit("mkdir_name"))));
    ui_test_overlay_type_str("CreatedSub");
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("mkdir_create")));
    expect(!ui_node_is_visible(ui_modal_layout(&fd->modal), fd->mkdir.node));

    file_dialog_join(&created, tmp.path, "CreatedSub");
    expect(path_is_dir(strbuf_str(&created)));

    // Selected CreatedSub -> clicking Select confirms with created path.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_ok);
    expect(str_eq(ui_file_dialog_path(fd), strbuf_str(&created)));

    // Cancel button and titlebar close button both cancel cleanly.
    ui_file_dialog_open(fd, tmp.path, nullptr);
    ui_overlay_render();
    render_clear();
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("cancel")));
    expect(!ui_file_dialog_is_open(fd));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_cancel);

    ui_file_dialog_open(fd, tmp.path, nullptr);
    ui_overlay_render();
    render_clear();
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("close")));
    expect(!ui_file_dialog_is_open(fd));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_cancel);

    ui_file_dialog_free(fd);
    ui_test_end();
}

static void t_file_dialog_splitter_and_hidden_files(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_sp_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);

    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_open,
            .dir = tmp.path);
    require_not_null(fd);
    ui_file_dialog_open(fd, tmp.path, nullptr);
    ui_overlay_render();
    render_clear();

    // Toggling Show Hidden reveals .secret.locus in open mode.
    expect_eq(fd->files.rows.len, 5U);
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("hidden")));
    expect_eq(fd->files.rows.len, 7U);

    // Dragging splitter resizes Quick Places sidebar width.
    unit orig_w = fd->places.w;
    struct rect sr = ui_file_dialog_elem(fd, str_lit("split"));
    struct pos start = ui_test_rect_mid(sr);
    ev_inject_mouse(start, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_mouse(make_pos(start.x + 30, start.y), true);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect_eq(fd->places.w, orig_w + 30);

    ui_overlay_render();
    render_clear();
    expect_eq(fd->places.list.w.w, orig_w + 30);

    // Dragging file dialog bottom-right edge resizes it and persists across render.
    struct rect fdr = ui_file_dialog_rect(fd);
    struct pos br = make_pos(fdr.x + fdr.w, fdr.y + fdr.h);
    ev_inject_mouse(br, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_mouse(make_pos(br.x + 60, br.y + 40), true);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();

    ui_overlay_render();
    render_clear();
    struct rect fdr2 = ui_file_dialog_rect(fd);
    expect_eq(fdr2.x, fdr.x);
    expect_eq(fdr2.y, fdr.y);
    expect_eq(fdr2.w, fdr.w + 60);
    expect_eq(fdr2.h, fdr.h + 40);

    ui_file_dialog_free(fd);
    ui_test_end();
}

static void t_file_dialog_reopen_and_free_with_suboverlays(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_reopen_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);

    static const struct ui_file_filter filters[] = {
        { "Locus Maps", ".locus" },
        { "All Files", "" },
    };
    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_save,
            .dir = tmp.path,
            .filename = "alpha.locus",
            .filters = filters,
            .filters_len = array_len(filters));
    require_not_null(fd);
    ui_file_dialog_open(fd, tmp.path, "alpha.locus");
    ui_overlay_render();
    render_clear();

    // Open filter dropdown menu, then reopen file dialog -> filter menu is closed.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("filter")));
    expect(ui_menu_is_open(&fd->filter.dd));
    ui_file_dialog_open(fd, tmp.path, "alpha.locus");
    expect(!ui_menu_is_open(&fd->filter.dd));

    // Trigger overwrite modal, then reopen file dialog -> overwrite modal is closed.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    require_not_null(fd->overwrite.dlg);
    expect(ui_dialog_is_open(fd->overwrite.dlg));
    ui_file_dialog_open(fd, tmp.path, "alpha.locus");
    expect(!ui_dialog_is_open(fd->overwrite.dlg));
    expect(!fd->overwrite.awaiting);

    // Freeing while both file dialog and nested overwrite modal are open cleans up.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    expect(ui_dialog_is_open(fd->overwrite.dlg));
    ui_file_dialog_free(fd);
    expect(!ui_overlay_active());
    ui_test_end();
}

static void t_file_dialog_validation_and_mkdir_escape(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_valid_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);

    struct ui_file_dialog *fd = ui_file_dialog_alloc(.mode = ui_file_save, .dir = tmp.path);
    require_not_null(fd);
    ui_file_dialog_open(fd, tmp.path, "alpha.locus/");
    ui_overlay_render();
    render_clear();

    // Trailing slash on an existing regular file must NOT bypass overwrite or complete.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_none);
    expect(ui_file_dialog_is_open(fd));
    expect(!fd->overwrite.awaiting);

    // Nonexistent parent directory in save mode must not complete.
    ui_input_set(&fd->filename, "no_such_dir/out.locus");
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    expect_eq(ui_file_dialog_event(fd), ui_dialog_none);
    expect(ui_file_dialog_is_open(fd));

    // Invalid path bar entry reverts to cwd.
    ui_input_set(&fd->path, "/nonexistent_locus_path_xyz");
    ui_focus_acquire(ui_modal_panel(&fd->modal), &fd->path.w);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
    expect_str_eq(strbuf_cstr(&fd->path.buf), tmp.path);

    // Open inline mkdir bar, reject "..", Shift+Escape does not close dialog, Escape closes bar.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("new_dir")));
    expect(ui_node_is_visible(ui_modal_layout(&fd->modal), fd->mkdir.node));
    ui_test_overlay_type_str("..");
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("mkdir_create")));
    expect(ui_node_is_visible(ui_modal_layout(&fd->modal), fd->mkdir.node));

    ui_focus_acquire(ui_modal_panel(&fd->modal), &fd->mkdir.ok.w);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_shift);
    ui_overlay_event();
    ev_inject_reset();
    expect(ui_file_dialog_is_open(fd));

    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
    expect(!ui_node_is_visible(ui_modal_layout(&fd->modal), fd->mkdir.node));
    expect(ui_file_dialog_is_open(fd));

    // mkdir_cancel button closes the inline bar cleanly.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("new_dir")));
    expect(ui_node_is_visible(ui_modal_layout(&fd->modal), fd->mkdir.node));
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("mkdir_cancel")));
    expect(!ui_node_is_visible(ui_modal_layout(&fd->modal), fd->mkdir.node));

    ui_file_dialog_close(fd);
    expect(!ui_file_dialog_is_open(fd));

    // ui_file_dialog_close() must clear stale unpolled result and result_path.
    ui_file_dialog_open(fd, tmp.path, "fresh_stale.locus");
    ui_overlay_render();
    render_clear();
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("ok")));
    expect(!ui_file_dialog_is_open(fd));
    expect_gt(ui_file_dialog_path(fd).len, 0U);
    ui_file_dialog_close(fd);
    expect_eq(ui_file_dialog_event(fd), ui_dialog_none);
    expect_eq(ui_file_dialog_path(fd).len, 0U);

    ui_file_dialog_free(fd);
    ui_file_dialog_free(nullptr);
    ui_test_end();
}


static void t_file_dialog_column_sorting(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_sort_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);

    struct ui_file_dialog *fd = ui_file_dialog_alloc(.mode = ui_file_open, .dir = tmp.path);
    require_not_null(fd);
    ui_file_dialog_open(fd, tmp.path, nullptr);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    // Default: Name asc (AlphaDir, zeta_dir, alpha.locus [1 B], Beta.LOCUS [1500 B], notes.txt [3 B]).
    require(expect_eq(fd->files.rows.len, 5U));
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[0].cells[0]), "AlphaDir");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[1].cells[0]), "zeta_dir");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[2].cells[0]), "alpha.locus");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[3].cells[0]), "Beta.LOCUS");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[4].cells[0]), "notes.txt");

    // Select Beta.LOCUS, then click Name header -> toggles to Name desc, dirs stay first, selection preserved.
    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 3));
    expect_eq(ui_table_selected(&fd->files), 4U);

    struct rect col0 = ui_file_dialog_elem(fd, str_lit("files.col.0"));
    require(!rect_is_nil(col0));
    ui_test_overlay_click(col0);
    expect_eq(ui_table_sort_col(&fd->files), 0U);
    expect_eq(ui_table_sort_dir(&fd->files), ui_table_sort_desc);
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[0].cells[0]), "zeta_dir");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[1].cells[0]), "AlphaDir");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[2].cells[0]), "notes.txt");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[3].cells[0]), "Beta.LOCUS");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[4].cells[0]), "alpha.locus");
    expect_eq(ui_table_selected(&fd->files), 4U); // Beta.LOCUS stayed selected

    // Click Size header -> Size asc (1 B, 3 B, 1500 B; dirs still grouped first).
    struct rect col1 = ui_file_dialog_elem(fd, str_lit("files.col.1"));
    require(!rect_is_nil(col1));
    ui_test_overlay_click(col1);
    expect_eq(ui_table_sort_col(&fd->files), 1U);
    expect_eq(ui_table_sort_dir(&fd->files), ui_table_sort_asc);
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[2].cells[0]), "alpha.locus");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[3].cells[0]), "notes.txt");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[4].cells[0]), "Beta.LOCUS");
    expect_eq(ui_table_selected(&fd->files), 5U); // Beta.LOCUS moved to row 4 (user 5)

    // Click Size header again -> Size desc (1500 B, 3 B, 1 B).
    ui_test_overlay_click(col1);
    expect_eq(ui_table_sort_dir(&fd->files), ui_table_sort_desc);
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[2].cells[0]), "Beta.LOCUS");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[3].cells[0]), "notes.txt");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[4].cells[0]), "alpha.locus");
    expect_eq(ui_table_selected(&fd->files), 3U); // Beta.LOCUS moved to row 2 (user 3)

    // Click Modified header -> sorts by mtime asc/desc cleanly and renders without errors.
    struct rect col2 = ui_file_dialog_elem(fd, str_lit("files.col.2"));
    require(!rect_is_nil(col2));
    ui_test_overlay_click(col2);
    expect_eq(ui_table_sort_col(&fd->files), 2U);
    expect_eq(ui_table_sort_dir(&fd->files), ui_table_sort_asc);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    ui_file_dialog_free(fd);
    ui_test_end();
}

// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

struct file_dialog_fuzz_state
{
    struct ui_file_dialog *fd;
    const char *root;
    struct ui_panel *bg_panel;
    struct ui_button bg_btn;
};

static bool file_dialog_fuzz_is_fixture(struct str name)
{
    static const char *const keep[] = {
        "AlphaDir", "zeta_dir", ".hidden_dir",
        "alpha.locus", "Beta.LOCUS", "notes.txt", ".secret.locus", "nested.locus",
    };
    for (size_t i = 0; i < array_len(keep); ++i) {
        if (str_eq(name, make_str_cstr(keep[i]))) return true;
    }
    return false;
}

static void file_dialog_fuzz_rm_rf(const char *path)
{
    struct file_info info = {0};
    if (!file_stat(make_str_cstr(path), &info)) return;
    if (!info.is_dir) {
        (void) unlink(path);
        return;
    }

    struct dir_it *it = dir_it_open_opt(make_str_cstr(path), true);
    if (it) {
        locus_cleanup(strbuf_free) struct strbuf sub = {0};
        while (dir_it_next(it)) {
            strbuf_set(&sub, dir_it_path(it));
            file_dialog_fuzz_rm_rf(strbuf_cstr(&sub));
        }
        dir_it_close(it);
    }
    (void) rmdir(path);
}

static void file_dialog_fuzz_clean_extra(const char *dir)
{
    struct dir_it *it = dir_it_open_opt(make_str_cstr(dir), true);
    if (!it) return;

    locus_cleanup(strbuf_free) struct strbuf sub = {0};
    while (dir_it_next(it)) {
        struct str name = dir_it_name(it);
        strbuf_set(&sub, dir_it_path(it));
        if (!file_dialog_fuzz_is_fixture(name)) {
            file_dialog_fuzz_rm_rf(strbuf_cstr(&sub));
        }
        else if (path_is_dir(strbuf_str(&sub))) {
            file_dialog_fuzz_clean_extra(strbuf_cstr(&sub));
        }
    }
    dir_it_close(it);
}

static void file_dialog_fuzz_check_elems(const struct ui_file_dialog *fd)
{
    static const char *const elem_names[] = {
        "up", "new_dir", "hidden", "places", "files", "cancel", "ok",
        "filename", "filter", "files.col.0", "files.col.1", "files.col.2",
    };
    static const char *const non_overlap[] = {
        "up", "new_dir", "hidden", "places", "files", "cancel", "ok",
    };

    struct rect dlg_r = ui_file_dialog_rect(fd);
    for (size_t i = 0; i < array_len(elem_names); ++i) {
        struct rect er = ui_file_dialog_elem(fd, make_str_cstr(elem_names[i]));
        if (rect_is_nil(er)) continue;
        expect_ge(er.x, dlg_r.x);
        expect_ge(er.y, dlg_r.y);
        expect_le(er.x + er.w, dlg_r.x + dlg_r.w);
        expect_le(er.y + er.h, dlg_r.y + dlg_r.h);
    }

    struct rect rects[array_len(non_overlap)] = {0};
    for (size_t i = 0; i < array_len(non_overlap); ++i)
        rects[i] = ui_file_dialog_elem(fd, make_str_cstr(non_overlap[i]));

    for (size_t i = 0; i < array_len(non_overlap); ++i) {
        for (size_t j = i + 1; j < array_len(non_overlap); ++j)
            expect(!rect_intersects(rects[i], rects[j]));
    }
}

static int file_dialog_fuzz_cmp_entries(
        const struct ui_file_dialog *fd, const struct dir_entry *a, const struct dir_entry *b)
{
    if (a->info.is_dir != b->info.is_dir)
        return a->info.is_dir ? -1 : 1;

    size_t col = ui_table_sort_col(&fd->files);
    enum ui_table_sort_dir dir = ui_table_sort_dir(&fd->files);
    int cmp = 0;
    if (dir != ui_table_sort_none && fd->mode != ui_file_folder && col == 1 && !a->info.is_dir) {
        if (a->info.size < b->info.size) cmp = -1;
        else if (a->info.size > b->info.size) cmp = 1;
    }
    else if (dir != ui_table_sort_none
            && ((fd->mode == ui_file_folder && col == 1)
                || (fd->mode != ui_file_folder && col == 2)))
    {
        if (a->info.mtime < b->info.mtime) cmp = -1;
        else if (a->info.mtime > b->info.mtime) cmp = 1;
    }
    else {
        cmp = strcasecmp(strbuf_cstr(&a->name), strbuf_cstr(&b->name));
    }

    if (cmp != 0)
        return (dir == ui_table_sort_desc) ? -cmp : cmp;
    return strcasecmp(strbuf_cstr(&a->name), strbuf_cstr(&b->name));
}

static void file_dialog_fuzz_check_invariants(
        struct test_loc loc, const struct file_dialog_fuzz_state *s)
{
    const struct ui_file_dialog *fd = s->fd;
    bool open = ui_file_dialog_is_open(fd);
    test_scope_push(loc, "mode=%u open=%d ovw=%d entries=%zu cwd=%s",
                    fd->mode, open, fd->overwrite.awaiting,
                    fd->entries.len, strbuf_cstr(&fd->cwd));

    ui_test_check_globals(loc);

    expect_eq(fd->files.rows.len, fd->entries.len);
    expect_gt(fd->cwd.len, 0U);

    // cwd must remain normalized (no "//", no "/..", no trailing '/' except "/").
    const char *cwd = strbuf_cstr(&fd->cwd);
    expect_null(strstr(cwd, "//"));
    expect_null(strstr(cwd, "/.."));
    if (fd->cwd.len > 1)
        expect_ne(cwd[fd->cwd.len - 1], '/');

    // entries must stay sorted by active column (dirs first) and obey filter/hidden flags.
    for (size_t i = 0; i < fd->entries.len; ++i) {
        const struct dir_entry *e = &fd->entries.v[i];
        const char *name = strbuf_cstr(&e->name);
        if (!fd->show_hidden) expect_ne(name[0], '.');
        if (fd->mode == ui_file_folder) expect(e->info.is_dir);
        if (i > 0) {
            const struct dir_entry *prev = &fd->entries.v[i - 1];
            expect_le(file_dialog_fuzz_cmp_entries(fd, prev, e), 0);
        }
    }

    if (fd->overwrite.awaiting) {
        expect(open);
        expect_not_null(fd->overwrite.dlg);
        if (fd->overwrite.dlg) expect(ui_dialog_is_open(fd->overwrite.dlg));
    }

    if (!open) {
        expect(!fd->overwrite.awaiting);
        expect(!ui_menu_is_open(&fd->filter.dd));
        if (fd->overwrite.dlg) expect(!ui_dialog_is_open(fd->overwrite.dlg));
        if (s->bg_panel) {
            expect_eq(ui_focus_panel(), s->bg_panel);
            expect_eq(ui_focus_element(), &s->bg_btn.w);
        }
    }
    else {
        expect(ui_overlay_active());
        struct rect r = ui_file_dialog_rect(fd);
        expect_gt(r.w, 0);
        expect_gt(r.h, 0);
        if (fd->modal.panel && !fd->modal.panel->layout.dirty)
            file_dialog_fuzz_check_elems(fd);
    }

    test_scope_pop();
}

static bool file_dialog_fuzz_in_root(const struct file_dialog_fuzz_state *s)
{
    return str_starts_with(strbuf_str(&s->fd->cwd), make_str_cstr(s->root));
}

static void file_dialog_fuzz_poll(struct file_dialog_fuzz_state *s)
{
    enum ui_dialog_res res = ui_file_dialog_event(s->fd);
    if (res == ui_dialog_ok) {
        expect(!ui_file_dialog_is_open(s->fd));
        expect_gt(ui_file_dialog_path(s->fd).len, 0U);
    }
    else if (res == ui_dialog_cancel) {
        expect(!ui_file_dialog_is_open(s->fd));
    }
}

static void file_dialog_fuzz_op_click(
        struct test_fuzz *fz, struct file_dialog_fuzz_state *s)
{
    struct ui_file_dialog *fd = s->fd;
    if (!ui_file_dialog_is_open(fd)) return;

    struct rect target = rect_nil();
    bool dbl = false;

    if (fd->overwrite.awaiting && fd->overwrite.dlg && test_fuzz_chance(fz, 3, 4)) {
        enum ui_dialog_res btn = test_fuzz_bool(fz) ? ui_dialog_ok : ui_dialog_cancel;
        target = ui_dialog_btn_rect(fd->overwrite.dlg, btn);
    }
    else if (ui_menu_is_open(&fd->filter.dd) && test_fuzz_chance(fz, 3, 4)) {
        struct rect mr = ui_menu_rect(0);
        if (!rect_is_nil(mr)) {
            unit y = mr.y + (unit) test_fuzz_irange(fz, 0, mr.h);
            target = make_rect(mr.x + mr.w / 2, y, 2, 2);
        }
    }
    else {
        switch (test_fuzz_range(fz, 0, 13))
        {
        case 0: { target = ui_file_dialog_elem(fd, str_lit("ok")); break; }
        case 1: { target = ui_file_dialog_elem(fd, str_lit("cancel")); break; }
        case 2: { target = ui_file_dialog_elem(fd, str_lit("close")); break; }
        case 3: {
            // Only click Up when deeper than root so fuzzing stays inside tmp root.
            if (file_dialog_fuzz_in_root(s)
                    && !str_eq(strbuf_str(&fd->cwd), make_str_cstr(s->root)))
                target = ui_file_dialog_elem(fd, str_lit("up"));
            break;
        }
        case 4: { target = ui_file_dialog_elem(fd, str_lit("hidden")); break; }
        case 5: { target = ui_file_dialog_elem(fd, str_lit("filter")); break; }
        case 6: { target = ui_file_dialog_elem(fd, str_lit("new_dir")); break; }
        case 7: {
            if (file_dialog_fuzz_in_root(s))
                target = ui_file_dialog_elem(fd, str_lit("mkdir_create"));
            break;
        }
        case 8: { target = ui_file_dialog_elem(fd, str_lit("mkdir_cancel")); break; }
        case 9: {
            if (fd->files.rows.len) {
                size_t idx = test_fuzz_index(fz, fd->files.rows.len);
                target = file_dialog_table_row_rect(&fd->files, idx);
                dbl = test_fuzz_chance(fz, 1, 3);
            }
            break;
        }
        case 10: {
            // Click "Current" place entry pointing to tmp root.
            for (size_t i = 0; i < fd->places.len; ++i) {
                if (str_eq(strbuf_str(&fd->places.paths[i]), make_str_cstr(s->root))) {
                    target = file_dialog_list_row_rect(&fd->places.list, i);
                    break;
                }
            }
            break;
        }
        case 11: { target = ui_file_dialog_elem(fd, str_lit("filename")); break; }
        case 12: {
            size_t col = test_fuzz_index(fz, fd->files.cols.len);
            target = ui_table_header_rect(&fd->files, col);
            break;
        }
        default: {
            struct rect r = ui_file_dialog_rect(fd);
            target = make_rect(
                    r.x + (unit) test_fuzz_irange(fz, -10, r.w + 10),
                    r.y + (unit) test_fuzz_irange(fz, -10, r.h + 10),
                    2, 2);
            break;
        }
        }
    }

    if (rect_is_nil(target)) return;

    if (dbl) ui_test_overlay_dblclick(target);
    else ui_test_overlay_click(target);
    file_dialog_fuzz_poll(s);
}

static void file_dialog_fuzz_op_drag(
        struct test_fuzz *fz, struct file_dialog_fuzz_state *s)
{
    struct ui_file_dialog *fd = s->fd;
    if (!ui_file_dialog_is_open(fd) || fd->overwrite.awaiting) return;

    struct pos start = {0};
    if (test_fuzz_bool(fz)) {
        struct rect sr = ui_file_dialog_elem(fd, str_lit("split"));
        if (rect_is_nil(sr)) return;
        start = ui_test_rect_mid(sr);
    }
    else {
        struct rect r = ui_file_dialog_rect(fd);
        start = make_pos(r.x + r.w, r.y + r.h);
    }

    struct pos end = make_pos(
            start.x + (unit) test_fuzz_irange(fz, -80, 80),
            start.y + (unit) test_fuzz_irange(fz, -60, 60));

    ev_inject_mouse(start, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_mouse(end, true);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();

    file_dialog_fuzz_poll(s);
}

static void file_dialog_fuzz_op_key_text(
        struct test_fuzz *fz, struct file_dialog_fuzz_state *s)
{
    struct ui_file_dialog *fd = s->fd;
    if (!ui_file_dialog_is_open(fd)) return;

    if (test_fuzz_bool(fz)) {
        // Bounded pool of valid/invalid names to keep temp dir size O(1).
        static const char *const names[] = {
            "alpha.locus", "fresh.locus", "AlphaDir//nested.locus",
            "alpha.locus/", "no_such_dir/out.locus", "mk_a", "mk_b",
            "..", ".", "", "AlphaDir", "notes.txt",
        };
        const char *txt = names[test_fuzz_index(fz, array_len(names))];
        if (ui_focus_element() == &fd->mkdir.in.w) {
            ui_input_set(&fd->mkdir.in, txt);
        }
        else if (ui_focus_element() == &fd->path.w) {
            // Keep path edits within root or nonexistent so we never browse outside tmp.
            ui_input_set(&fd->path, test_fuzz_bool(fz) ? s->root : "/nonexistent_locus_fuzz");
        }
        else {
            ui_test_overlay_type_str(txt);
            ev_inject_reset();
        }
    }
    else {
        static constexpr uint16_t keys[] = {
            ev_key_return, ev_key_escape, ev_key_tab,
            ev_key_up, ev_key_down, ev_key_home, ev_key_end, 'l',
        };
        uint16_t key = keys[test_fuzz_index(fz, array_len(keys))];
        enum ev_mods mods = (key == 'l')
            ? ev_mods_ctrl
            : (test_fuzz_chance(fz, 1, 5) ? ev_mods_shift : ev_mods_nil);
        // Avoid pressing Return on mkdir_in if cwd somehow left root.
        if (key == ev_key_return && ui_focus_element() == &fd->mkdir.in.w
                && !file_dialog_fuzz_in_root(s))
            return;

        ev_inject_key(key, ev_state_down, mods);
        ui_overlay_event();
        ev_inject_reset();
    }

    file_dialog_fuzz_poll(s);
}

static void file_dialog_fuzz_op_reopen(
        struct test_fuzz *fz, struct file_dialog_fuzz_state *s)
{
    static const char *const init_names[] = {
        nullptr, "alpha.locus", "fresh.locus", "AlphaDir//nested.locus", "",
    };

    if (test_fuzz_chance(fz, 1, 4)) {
        ui_file_dialog_close(s->fd);
        expect(!ui_file_dialog_is_open(s->fd));
    }
    else {
        const char *fn = init_names[test_fuzz_index(fz, array_len(init_names))];
        ui_file_dialog_open(s->fd, s->root, fn);
        expect(ui_file_dialog_is_open(s->fd));
    }
}

static void file_dialog_fuzz_op_render(
        struct test_fuzz *fz, struct file_dialog_fuzz_state *s)
{
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    if (!ui_file_dialog_is_open(s->fd) || !test_fuzz_chance(fz, 1, 3)) return;

    struct rect r0 = ui_file_dialog_rect(s->fd);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());
    expect(rect_eq(ui_file_dialog_rect(s->fd), r0));
    ui_test_check_measure(test_loc_here(), &s->fd->files.w);
    ui_test_check_measure(test_loc_here(), &s->fd->places.list.w);
    ui_test_check_measure(test_loc_here(), &s->fd->up.w);
    ui_test_check_measure(test_loc_here(), &s->fd->ok.w);
    ui_test_check_measure(test_loc_here(), &s->fd->path.w);
}

static void t_file_dialog_fuzz(void)
{
    static const test_fuzz_op_t(struct file_dialog_fuzz_state) ops[] = {
        { 6, "click",    file_dialog_fuzz_op_click },
        { 3, "drag",     file_dialog_fuzz_op_drag },
        { 5, "key_text", file_dialog_fuzz_op_key_text },
        { 3, "reopen",   file_dialog_fuzz_op_reopen },
        { 4, "render",   file_dialog_fuzz_op_render },
    };

    static const struct ui_file_filter filters[] = {
        { "Locus Maps (*.locus)", ".locus" },
        { "Text (*.txt)", ".txt" },
        { "All Files (*)", "" },
    };

    ui_test_begin();

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp = {0};

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        ev_inject_reset();
        ui_clipboard_clear();
        ui_focus_reset();
        ui_tooltip_unset();

        if (!tmp.ok) {
            tmp = test_tmp_dir_open("/tmp/locus_fd_fuzz_XXXXXX");
            require(tmp.ok);
            file_dialog_setup_tree(test_loc_here(), tmp.path);
        }
        else {
            file_dialog_fuzz_clean_extra(tmp.path);
        }

        struct file_dialog_fuzz_state s = {
            .root = tmp.path,
            .bg_panel = ui_panel_alloc_title(make_dim(200, 120), "bg"),
            .bg_btn = ui_button(.text = "Bg"),
        };
        require_not_null(s.bg_panel);
        ui_layout_build(s.bg_panel) { ui_item(&s.bg_btn); }
        ui_focus_acquire(s.bg_panel, &s.bg_btn.w);

        enum ui_file_mode mode = (enum ui_file_mode) test_fuzz_range(&fz, 0, 2);
        bool use_filters = test_fuzz_bool(&fz);
        s.fd = ui_file_dialog_alloc(
                .mode = mode,
                .dir = tmp.path,
                .filename = test_fuzz_bool(&fz) ? "alpha.locus" : nullptr,
                .filters = use_filters ? filters : nullptr,
                .filters_len = use_filters ? array_len(filters) : 0,
                .show_hidden = test_fuzz_bool(&fz));
        require_not_null(s.fd);

        ui_file_dialog_open(s.fd, tmp.path, test_fuzz_bool(&fz) ? "alpha.locus" : nullptr);

        file_dialog_fuzz_op_render(&fz, &s);
        file_dialog_fuzz_check_invariants(test_loc_here(), &s);

        test_fuzz_steps(&fz, &s, ops, 8, 36, file_dialog_fuzz_check_invariants);

        ui_file_dialog_free(s.fd);
        ui_panel_free(s.bg_panel);
        ui_tooltip_unset();
        ui_clipboard_clear();
        ev_inject_reset();
        ui_test_check_teardown(test_loc_here());
    }

    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static bool fd_test_custom_preview(
        void *ctx, struct str path, struct ui_file_preview *out)
{
    int *calls = ctx;
    if (calls) (*calls)++;
    if (!path_has_ext(path, str_lit(".txt"))) return false;

    out->img = image_new(16, 16);
    for (size_t i = 0; i < 16U * 16U; ++i)
        out->img.px[i] = make_rgba(40, 180, 220, 255);
    strbuf_set(&out->title, path_base(path));
    strbuf_set_cstr(&out->subtitle, "Custom Text Metadata");
    strbuf_set_cstr(&out->badge, "Custom");
    return true;
}

static void fd_test_write_img(
        const char *path, uint32_t w, uint32_t h, enum image_format fmt, struct rgba col)
{
    locus_cleanup(image_free) struct image img = image_new(w, h);
    for (size_t i = 0; i < (size_t) w * (size_t) h; ++i)
        img.px[i] = col;
    expect(image_save_opts(&img, make_str_cstr(path),
            (struct image_opts) { .format = fmt, .quality = 85 }));
}

static void t_file_dialog_multi_ext_filter(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_multi_XXXXXX");
    require(tmp.ok);
    locus_cleanup(strbuf_free) struct strbuf p = {0};

    expect(dir_create(make_str_cstr(file_dialog_join(&p, tmp.path, "SubFolder"))));
    test_write_file(test_loc_here(), file_dialog_join(&p, tmp.path, "dungeon.locus"), "l", 1);
    test_write_file(test_loc_here(), file_dialog_join(&p, tmp.path, "tavern.dungeondraft_map"), "d", 1);
    test_write_file(test_loc_here(), file_dialog_join(&p, tmp.path, "CASTLE.LOCUS"), "c", 1);
    test_write_file(test_loc_here(), file_dialog_join(&p, tmp.path, "notes.txt"), "t", 1);
    fd_test_write_img(file_dialog_join(&p, tmp.path, "art.png"), 8, 8, image_format_png, rgba_white());

    static const struct ui_file_filter filters[] = {
        { "All Maps", ".locus;.dungeondraft_map" },
        { "Images", ".png;.webp;.jpg;.jpeg" },
    };

    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_open,
            .dir = tmp.path,
            .filters = filters,
            .filters_len = array_len(filters));
    require_not_null(fd);

    ui_file_dialog_open(fd, tmp.path, nullptr);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    // Folder + .locus + .LOCUS + .dungeondraft_map (sorted dirs first, then alpha ci).
    require(expect_eq(fd->files.rows.len, 4U));
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[0].cells[0]), "SubFolder");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[1].cells[0]), "CASTLE.LOCUS");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[2].cells[0]), "dungeon.locus");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[3].cells[0]), "tavern.dungeondraft_map");

    // Switch filter dropdown to Images -> only folder + art.png remain.
    ui_test_overlay_click(ui_file_dialog_elem(fd, str_lit("filter")));
    struct rect mr = ui_menu_rect(0);
    unit row1_y = mr.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ui_test_overlay_click(make_rect(mr.x, row1_y - 4, mr.w, 8));
    require(expect_eq(fd->files.rows.len, 2U));
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[0].cells[0]), "SubFolder");
    expect_str_eq(strbuf_cstr(&fd->files.rows.v[1].cells[0]), "art.png");

    ui_file_dialog_free(fd);
    ui_test_end();
}

static void t_file_dialog_preview_builtin_and_custom(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_prev_XXXXXX");
    require(tmp.ok);
    locus_cleanup(strbuf_free) struct strbuf p = {0};

    expect(dir_create(make_str_cstr(file_dialog_join(&p, tmp.path, "SubDir"))));
    fd_test_write_img(file_dialog_join(&p, tmp.path, "a_pic.png"),
            64, 32, image_format_png, make_rgba(200, 60, 40, 255));
    fd_test_write_img(file_dialog_join(&p, tmp.path, "b_thumb.webp"),
            48, 48, image_format_webp, make_rgba(40, 200, 80, 255));
    fd_test_write_img(file_dialog_join(&p, tmp.path, "c_photo.jpg"),
            80, 40, image_format_jpeg, make_rgba(40, 90, 220, 255));
    fd_test_write_img(file_dialog_join(&p, tmp.path, "d_large.png"),
            512, 256, image_format_png, make_rgba(180, 180, 40, 255));
    test_write_file(test_loc_here(), file_dialog_join(&p, tmp.path, "e_note.txt"), "hi", 2);

    int custom_calls = 0;
    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_open,
            .dir = tmp.path,
            .show_preview = true,
            .preview = { .load = fd_test_custom_preview, .ctx = &custom_calls });
    require_not_null(fd);

    ui_file_dialog_open(fd, tmp.path, nullptr);
    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    struct rect dlg_r = ui_file_dialog_rect(fd);
    expect_eq(dlg_r.w, ui_st.file_dialog.wide_size.w);
    expect_eq(dlg_r.h, ui_st.file_dialog.wide_size.h);

    struct rect prev_r = ui_file_dialog_elem(fd, str_lit("preview"));
    expect(!rect_is_nil(prev_r));
    expect_eq(prev_r.w, ui_st.file_dialog.preview_w);

    locus_cleanup(arr_cleanup) ui_id_arr ids = {0};
    ui_file_dialog_list_ids(fd, &ids);
    bool has_prev_id = false;
    for (size_t i = 0; i < ids.len; ++i) {
        if (str_eq(make_str_cstr(ids.v[i]), str_lit("file_dialog.preview")))
            has_prev_id = true;
    }
    expect(has_prev_id);

    // Row 0: SubDir -> empty preview.
    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 0));
    expect(strbuf_empty(&fd->preview.data.title));

    // Row 1: a_pic.png -> custom hook declines, built-in PNG preview loads.
    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 1));
    expect_gt(custom_calls, 0);
    expect_eq(fd->preview.src.w, 64U);
    expect_eq(fd->preview.src.h, 32U);
    expect_eq(fd->preview.tex, 0U);
    expect_str_eq(strbuf_cstr(&fd->preview.data.title), "a_pic.png");
    expect(str_starts_with(strbuf_str(&fd->preview.data.subtitle), str_lit("64x32")));
    expect_str_eq(strbuf_cstr(&fd->preview.data.badge), "PNG");

    // Row 2: b_thumb.webp -> WebP metadata.
    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 2));
    expect_eq(fd->preview.src.w, 48U);
    expect_eq(fd->preview.src.h, 48U);
    expect_str_eq(strbuf_cstr(&fd->preview.data.badge), "WebP");

    // Row 3: c_photo.jpg -> JPEG metadata.
    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 3));
    expect_eq(fd->preview.src.w, 80U);
    expect_eq(fd->preview.src.h, 40U);
    expect_str_eq(strbuf_cstr(&fd->preview.data.badge), "JPEG");

    // Row 4: d_large.png -> downscaled to <= 384 px, subtitle reports 512x256.
    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 4));
    expect_eq(fd->preview.src.w, 384U);
    expect_eq(fd->preview.src.h, 192U);
    expect(str_starts_with(strbuf_str(&fd->preview.data.subtitle), str_lit("512x256")));

    // Row 5: e_note.txt -> custom preview hook succeeds.
    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 5));
    expect_eq(fd->preview.src.w, 16U);
    expect_eq(fd->preview.src.h, 16U);
    expect_str_eq(strbuf_cstr(&fd->preview.data.title), "e_note.txt");
    expect_str_eq(strbuf_cstr(&fd->preview.data.subtitle), "Custom Text Metadata");
    expect_str_eq(strbuf_cstr(&fd->preview.data.badge), "Custom");

    ui_overlay_render();
    ui_test_check_render_flush(test_loc_here());

    ui_file_dialog_close(fd);
    expect(strbuf_empty(&fd->preview.data.title));
    expect_eq(fd->preview.src.w, 0U);

    ui_file_dialog_free(fd);
    ui_test_end();
}

static void fd_gl_host_event(void *) { ui_overlay_event(); }
static void fd_gl_host_render(void *) { ui_overlay_render(); }

static inline void file_dialog_gl_check_stderr(struct test_loc loc)
{
    test_stderr_check_gl(loc, true, false);
    test_stderr_clear();
}

static void t_file_dialog_preview_headless_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(1024, 680),
        .no_msaa = true,
    })));
    ev_inject_reset();
    ui_init();
    engine_set_host((struct engine_host) {
        .event = fd_gl_host_event,
        .render = fd_gl_host_render,
    });
    test_stderr_clear();

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_gl_XXXXXX");
    require(tmp.ok);
    locus_cleanup(strbuf_free) struct strbuf p = {0};

    fd_test_write_img(file_dialog_join(&p, tmp.path, "alpha.png"),
            64, 48, image_format_png, make_rgba(220, 80, 60, 255));
    fd_test_write_img(file_dialog_join(&p, tmp.path, "beta.webp"),
            48, 64, image_format_webp, make_rgba(60, 180, 220, 255));

    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_open,
            .dir = tmp.path,
            .show_preview = true);
    require_not_null(fd);

    ui_file_dialog_open(fd, tmp.path, nullptr);
    engine_step();
    file_dialog_gl_check_stderr(test_loc_here());

    // Select alpha.png -> allocates GL texture and renders reddish preview thumbnail.
    struct rect prev_r = ui_file_dialog_elem(fd, str_lit("preview"));
    require(!rect_is_nil(prev_r));
    struct rect prev_card = make_rect(
            prev_r.x + ui_st.file_dialog.gap, prev_r.y,
            prev_r.w - ui_st.file_dialog.gap, prev_r.h);
    struct rect prev_inner = ui_rect_inset(prev_card, ui_pad_panel);
    unit art_sz = locus_min(ui_st.file_dialog.art_max_sz,
            locus_min(prev_inner.w, prev_inner.h));
    uint32_t sample_x = (uint32_t) (prev_inner.x + prev_inner.w / 2);
    uint32_t sample_y = (uint32_t) (prev_inner.y + art_sz / 2);

    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 0));
    uint32_t tex1 = fd->preview.tex;
    expect_ne(tex1, 0U);
    engine_step();
    file_dialog_gl_check_stderr(test_loc_here());
    locus_cleanup(image_free) struct image cap1 = engine_capture();
    require(!image_is_nil(cap1));
    require(sample_x < cap1.w && sample_y < cap1.h);
    struct rgba c1 = *image_at(&cap1, sample_x, sample_y);
    expect_gt(c1.r, c1.g + 80);
    expect_gt(c1.r, c1.b + 80);

    // Select beta.webp -> replaces GL texture and renders cyan preview thumbnail.
    ui_test_overlay_click(file_dialog_table_row_rect(&fd->files, 1));
    uint32_t tex2 = fd->preview.tex;
    expect_ne(tex2, 0U);
    engine_step();
    file_dialog_gl_check_stderr(test_loc_here());
    locus_cleanup(image_free) struct image cap2 = engine_capture();
    require(!image_is_nil(cap2));
    require(sample_x < cap2.w && sample_y < cap2.h);
    struct rgba c2 = *image_at(&cap2, sample_x, sample_y);
    expect_gt(c2.b, c2.r + 80);
    expect_gt(c2.g, c2.r + 80);

    // Close -> releases GL texture.
    ui_file_dialog_close(fd);
    expect_eq(fd->preview.tex, 0U);

    ui_file_dialog_free(fd);
    engine_set_host((struct engine_host) {0});
    ui_close();
    ev_inject_reset();
    engine_close();
}

static void t_file_dialog_closed_elem_returns_nil(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_closed_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);

    struct ui_file_dialog *fd = ui_file_dialog_alloc(
            .mode = ui_file_open,
            .dir = tmp.path);
    require_not_null(fd);

    expect(rect_is_nil(ui_file_dialog_elem(fd, str_lit("files.col.0"))));
    expect(rect_is_nil(ui_file_dialog_elem(fd, str_lit("ok"))));

    ui_file_dialog_open(fd, nullptr, nullptr);
    require(expect(ui_file_dialog_is_open(fd)));
    ui_overlay_render();
    render_clear();
    expect(!rect_is_nil(ui_file_dialog_elem(fd, str_lit("files.col.0"))));
    expect(!rect_is_nil(ui_file_dialog_elem(fd, str_lit("ok"))));

    ui_file_dialog_close(fd);
    expect(!ui_file_dialog_is_open(fd));
    expect(rect_is_nil(ui_file_dialog_elem(fd, str_lit("files.col.0"))));
    expect(rect_is_nil(ui_file_dialog_elem(fd, str_lit("files.col.1"))));
    expect(rect_is_nil(ui_file_dialog_elem(fd, str_lit("ok"))));

    ui_file_dialog_free(fd);
    ui_test_end();
}

static const struct test_case file_dialog_tests[] = {
    test_case(file_dialog_open_sort_filter_and_select),
    test_case(file_dialog_save_overwrite_confirm),
    test_case(file_dialog_save_default_ext),
    test_case(file_dialog_folder_and_nav),
    test_case(file_dialog_mkdir_and_cancel),
    test_case(file_dialog_splitter_and_hidden_files),
    test_case(file_dialog_reopen_and_free_with_suboverlays),
    test_case(file_dialog_validation_and_mkdir_escape),
    test_case(file_dialog_column_sorting),
    test_case(file_dialog_multi_ext_filter),
    test_case(file_dialog_preview_builtin_and_custom),
    test_case(file_dialog_preview_headless_gl),
    test_case(file_dialog_closed_elem_returns_nil),
    test_fuzz_case(file_dialog_fuzz),
};
