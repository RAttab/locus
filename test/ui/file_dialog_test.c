/* file_dialog_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct pos file_dialog_rect_mid(struct rect r)
{
    return make_pos(r.x + r.w / 2, r.y + r.h / 2);
}

static void file_dialog_click(struct rect r)
{
    ev_inject_mouse(file_dialog_rect_mid(r), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    ev_inject_reset();
}

static void file_dialog_type_str(const char *s)
{
    for (const char *p = s; *p; ++p)
        ev_inject_text((uint32_t) (unsigned char) *p);
    ui_overlay_event();
}

static struct rect file_dialog_row_rect(const struct ui_list *list, size_t idx)
{
    struct rect vp = ui_scroll_viewport(&list->scroll);
    unit y = vp.y + (unit) idx * list->row_h - list->scroll.y.off;
    return make_rect(vp.x, y, vp.w, list->row_h);
}

static void file_dialog_setup_tree(struct test_loc loc, const char *root)
{
    char p[PATH_MAX] = {0};

    snprintf(p, sizeof(p), "%s/AlphaDir", root);
    expect(dir_create(p));
    snprintf(p, sizeof(p), "%s/AlphaDir/nested.locus", root);
    test_write_file(loc, p, "nested", 6);

    snprintf(p, sizeof(p), "%s/zeta_dir", root);
    expect(dir_create(p));
    snprintf(p, sizeof(p), "%s/.hidden_dir", root);
    expect(dir_create(p));

    snprintf(p, sizeof(p), "%s/alpha.locus", root);
    test_write_file(loc, p, "a", 1);

    // 1500 bytes -> formatted as "1.5 KB".
    uint8_t big[1500] = {0};
    snprintf(p, sizeof(p), "%s/Beta.LOCUS", root);
    test_write_file(loc, p, big, sizeof(big));

    snprintf(p, sizeof(p), "%s/notes.txt", root);
    test_write_file(loc, p, "txt", 3);

    snprintf(p, sizeof(p), "%s/.secret.locus", root);
    test_write_file(loc, p, "hidden", 6);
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

    static const struct ui_file_filter filters[] = {
        { "Locus Maps (*.locus)", ".locus" },
        { "All Files (*)", "" },
    };

    struct ui_file_dialog fd = ui_file_dialog(
            .mode = ui_file_open,
            .dir = tmp.path,
            .filters = filters,
            .filters_len = array_len(filters));

    ui_file_dialog_open(&fd, nullptr, nullptr);
    expect(ui_file_dialog_is_open(&fd));
    ui_overlay_render();
    render_clear();

    // Directories sorted first (case-insensitive), then matching .locus files; dotfiles hidden.
    require(expect_eq(fd.files.entries.len, 4U));
    expect_str_eq(strbuf_cstr(&fd.files.entries.v[0].str), "AlphaDir");
    expect_eq(fd.files.entries.v[0].icon, icon_folder);
    expect_str_eq(strbuf_cstr(&fd.files.entries.v[1].str), "zeta_dir");
    expect_str_eq(strbuf_cstr(&fd.files.entries.v[2].str), "alpha.locus  (1 B)");
    expect_eq(fd.files.entries.v[2].icon, icon_file_new);
    expect_str_eq(strbuf_cstr(&fd.files.entries.v[3].str), "Beta.LOCUS  (1.5 KB)");

    // Switch extension filter dropdown to "All Files (*)" -> notes.txt appears.
    struct rect filter_r = ui_file_dialog_elem(&fd, str_lit("filter"));
    require(!rect_is_nil(filter_r));
    file_dialog_click(filter_r);
    expect(ui_menu_is_open(&fd.filter));
    struct rect mr = ui_menu_rect(0);
    unit row1_y = mr.y + ui_st.menu.pad.h + ui_st.menu.row_h + ui_st.menu.row_h / 2;
    file_dialog_click(make_rect(mr.x, row1_y - 4, mr.w, 8));
    expect(!ui_menu_is_open(nullptr));
    expect_eq(ui_file_dialog_event(&fd), ui_modal_none);
    require(expect_eq(fd.files.entries.len, 5U));
    expect_str_eq(strbuf_cstr(&fd.files.entries.v[4].str), "notes.txt  (3 B)");

    // Single-click file populates filename input.
    file_dialog_click(file_dialog_row_rect(&fd.files, 2));
    expect_str_eq(strbuf_cstr(&fd.filename.buf), "alpha.locus");

    // Double-click confirms open mode immediately.
    ev_inject_mouse(file_dialog_rect_mid(file_dialog_row_rect(&fd.files, 2)), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    ui_overlay_event();
    ev_inject_reset();

    expect_eq(ui_file_dialog_event(&fd), ui_modal_ok);
    expect(!ui_file_dialog_is_open(&fd));

    char exp_path[PATH_MAX] = {0};
    snprintf(exp_path, sizeof(exp_path), "%s/alpha.locus", tmp.path);
    expect(str_eq(ui_file_dialog_path(&fd), make_str_cstr(exp_path)));

    // Reopening and pressing Escape cancels cleanly.
    ui_file_dialog_open(&fd, tmp.path, nullptr);
    ev_inject_key(ev_key_escape, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_eq(ui_file_dialog_event(&fd), ui_modal_cancel);
    expect(!ui_file_dialog_is_open(&fd));
    expect_eq(ui_file_dialog_path(&fd).len, 0U);

    ui_file_dialog_free(&fd);
    ui_test_end();
}

static void t_file_dialog_save_overwrite_confirm(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_save_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);

    struct ui_file_dialog fd = ui_file_dialog(
            .mode = ui_file_save,
            .dir = tmp.path,
            .filename = "alpha.locus");

    ui_file_dialog_open(&fd, tmp.path, "alpha.locus");
    ui_overlay_render();
    render_clear();

    // Clicking Save on an existing file pushes nested overwrite confirmation modal.
    struct rect ok_r = ui_file_dialog_elem(&fd, str_lit("ok"));
    file_dialog_click(ok_r);
    expect_eq(ui_file_dialog_event(&fd), ui_modal_none);
    expect(ui_file_dialog_is_open(&fd));
    expect(fd.awaiting_overwrite);
    expect(ui_modal_is_open(&fd.overwrite));

    // Cancelling overwrite keeps file dialog open.
    file_dialog_click(fd.overwrite.cancel.w.r);
    expect_eq(ui_file_dialog_event(&fd), ui_modal_none);
    expect(!fd.awaiting_overwrite);
    expect(ui_file_dialog_is_open(&fd));

    // Clicking Save again -> confirming Overwrite completes with ui_modal_ok.
    file_dialog_click(ok_r);
    expect(fd.awaiting_overwrite);
    file_dialog_click(fd.overwrite.ok.w.r);
    expect_eq(ui_file_dialog_event(&fd), ui_modal_ok);
    expect(!ui_file_dialog_is_open(&fd));

    char exp_path[PATH_MAX] = {0};
    snprintf(exp_path, sizeof(exp_path), "%s/alpha.locus", tmp.path);
    expect(str_eq(ui_file_dialog_path(&fd), make_str_cstr(exp_path)));

    // Saving a new (non-existent) filename confirms immediately without overwrite modal.
    ui_file_dialog_open(&fd, tmp.path, "fresh.locus");
    ui_overlay_render();
    render_clear();
    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("ok")));
    expect(!fd.awaiting_overwrite);
    expect_eq(ui_file_dialog_event(&fd), ui_modal_ok);
    snprintf(exp_path, sizeof(exp_path), "%s/fresh.locus", tmp.path);
    expect(str_eq(ui_file_dialog_path(&fd), make_str_cstr(exp_path)));

    ui_file_dialog_free(&fd);
    ui_test_end();
}

static void t_file_dialog_folder_hidden_and_nav(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_nav_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);

    struct ui_file_dialog fd = ui_file_dialog(
            .mode = ui_file_folder,
            .dir = tmp.path);

    ui_file_dialog_open(&fd, tmp.path, nullptr);
    ui_overlay_render();
    render_clear();

    // Folder mode hides filename and filter widgets, and lists only directories.
    expect(rect_is_nil(ui_file_dialog_elem(&fd, str_lit("filename"))));
    expect(rect_is_nil(ui_file_dialog_elem(&fd, str_lit("filter"))));
    require(expect_eq(fd.files.entries.len, 2U));

    // Show Hidden toggle reveals .hidden_dir.
    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("hidden")));
    expect(fd.show_hidden);
    require(expect_eq(fd.files.entries.len, 3U));
    expect_str_eq(strbuf_cstr(&fd.files.entries.v[0].str), ".hidden_dir");

    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("hidden")));
    expect(!fd.show_hidden);
    expect_eq(fd.files.entries.len, 2U);

    // Double-click AlphaDir enters it; Up button returns to tmp.path.
    ev_inject_mouse(file_dialog_rect_mid(file_dialog_row_rect(&fd.files, 0)), true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    ui_overlay_event();
    ev_inject_reset();

    char sub_path[PATH_MAX] = {0};
    snprintf(sub_path, sizeof(sub_path), "%s/AlphaDir", tmp.path);
    expect_str_eq(strbuf_cstr(&fd.cwd), sub_path);

    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("up")));
    expect_str_eq(strbuf_cstr(&fd.cwd), tmp.path);

    // Ctrl+L focuses path input; typing sub_path + Return navigates there.
    ev_inject_key('l', ev_state_down, ev_mods_ctrl);
    ui_overlay_event();
    expect_eq(ui_focus_element(), &fd.path.w);

    ui_input_clear(&fd.path);
    file_dialog_type_str(sub_path);
    ev_inject_key(ev_key_return, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    expect_str_eq(strbuf_cstr(&fd.cwd), sub_path);

    // Quick Places click on "Current" returns to init_dir (tmp.path).
    for (size_t i = 0; i < fd.places_len; ++i) {
        if (str_eq(strbuf_str(&fd.places_paths[i]), make_str_cstr(tmp.path))) {
            file_dialog_click(file_dialog_row_rect(&fd.places, i));
            break;
        }
    }
    expect_str_eq(strbuf_cstr(&fd.cwd), tmp.path);

    // New Folder inline bar creates directory on disk and refreshes listing.
    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("new_dir")));
    expect(fd.mkdir_open);
    expect(!rect_is_nil(ui_file_dialog_elem(&fd, str_lit("mkdir_name"))));
    file_dialog_type_str("CreatedSub");
    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("mkdir_create")));
    expect(!fd.mkdir_open);

    char created_path[PATH_MAX] = {0};
    snprintf(created_path, sizeof(created_path), "%s/CreatedSub", tmp.path);
    expect(path_is_dir(created_path));

    // Selected CreatedSub -> clicking Select confirms with created_path.
    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("ok")));
    expect_eq(ui_file_dialog_event(&fd), ui_modal_ok);
    expect(str_eq(ui_file_dialog_path(&fd), make_str_cstr(created_path)));

    ui_file_dialog_free(&fd);
    ui_test_end();
}

static void t_file_dialog_splitter_and_hidden_files(void)
{
    ui_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("/tmp/locus_fd_sp_XXXXXX");
    require(tmp.ok);
    file_dialog_setup_tree(test_loc_here(), tmp.path);

    struct ui_file_dialog fd = ui_file_dialog(
            .mode = ui_file_open,
            .dir = tmp.path);
    ui_file_dialog_open(&fd, tmp.path, nullptr);
    ui_overlay_render();
    render_clear();

    // Toggling Show Hidden reveals .secret.locus in open mode.
    expect_eq(fd.files.entries.len, 5U);
    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("hidden")));
    expect_eq(fd.files.entries.len, 7U);

    // Dragging splitter resizes Quick Places sidebar width.
    unit orig_w = fd.places_w;
    struct rect sr = ui_file_dialog_elem(&fd, str_lit("split"));
    struct pos start = file_dialog_rect_mid(sr);
    ev_inject_mouse(start, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    ui_overlay_event();
    ev_inject_mouse(make_pos(start.x + 30, start.y), true);
    ui_overlay_event();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    ui_overlay_event();
    expect_eq(fd.places_w, orig_w + 30);

    ui_overlay_render();
    render_clear();
    expect_eq(fd.places.w.w, orig_w + 30);

    ui_file_dialog_free(&fd);
    ui_test_end();
}

static void t_file_dialog_reopen_closes_suboverlays(void)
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
    struct ui_file_dialog fd = ui_file_dialog(
            .mode = ui_file_save,
            .dir = tmp.path,
            .filename = "alpha.locus",
            .filters = filters,
            .filters_len = array_len(filters));
    ui_file_dialog_open(&fd, tmp.path, "alpha.locus");
    ui_overlay_render();
    render_clear();

    // Open filter dropdown menu, then reopen file dialog -> filter menu is closed.
    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("filter")));
    expect(ui_menu_is_open(&fd.filter));
    ui_file_dialog_open(&fd, tmp.path, "alpha.locus");
    expect(!ui_menu_is_open(&fd.filter));

    // Trigger overwrite modal, then reopen file dialog -> overwrite modal is closed.
    file_dialog_click(ui_file_dialog_elem(&fd, str_lit("ok")));
    expect(ui_modal_is_open(&fd.overwrite));
    ui_file_dialog_open(&fd, tmp.path, "beta.locus");
    expect(!ui_modal_is_open(&fd.overwrite));
    expect(!fd.awaiting_overwrite);

    ui_file_dialog_free(&fd);
    ui_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case file_dialog_tests[] = {
    test_case(file_dialog_open_sort_filter_and_select),
    test_case(file_dialog_save_overwrite_confirm),
    test_case(file_dialog_folder_hidden_and_nav),
    test_case(file_dialog_splitter_and_hidden_files),
    test_case(file_dialog_reopen_closes_suboverlays),
};
