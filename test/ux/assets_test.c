/* assets_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// fixture helpers
// -----------------------------------------------------------------------------

struct assets_test_pck_item
{
    const char *path;
    const void *data;
    size_t size;
};

struct assets_test_fixture
{
    struct test_tmp_dir dir;
    struct strbuf cfg_path;
    struct strbuf cache_dir;
    struct strbuf root_main;
    struct strbuf root_extra;
    asset_id id_wall;
    asset_id id_wall_end;
    asset_id id_table;
    asset_id id_floor;
    asset_id id_torch;
};

static void assets_test_push_u32(struct strbuf *b, uint32_t v)
{
    uint8_t raw[4] = {
        (uint8_t) (v & 0xFFU),
        (uint8_t) ((v >> 8) & 0xFFU),
        (uint8_t) ((v >> 16) & 0xFFU),
        (uint8_t) ((v >> 24) & 0xFFU),
    };
    strbuf_append(b, make_str((const char *) raw, sizeof(raw)));
}

static void assets_test_push_u64(struct strbuf *b, uint64_t v)
{
    assets_test_push_u32(b, (uint32_t) (v & 0xFFFFFFFFU));
    assets_test_push_u32(b, (uint32_t) (v >> 32));
}

static void assets_test_write_pck(
        struct test_loc loc, const char *path,
        const struct assets_test_pck_item *items, size_t n)
{
    locus_cleanup(strbuf_free) struct strbuf raw = {0};
    assets_test_push_u32(&raw, 0x43504447U);
    assets_test_push_u32(&raw, 1U);
    assets_test_push_u32(&raw, 3U);
    assets_test_push_u32(&raw, 5U);
    assets_test_push_u32(&raw, 0U);
    for (size_t i = 0; i < 16; ++i) assets_test_push_u32(&raw, 0U);
    assets_test_push_u32(&raw, (uint32_t) n);

    size_t table_len = 0U;
    for (size_t i = 0; i < n; ++i) {
        size_t slen = strlen(items[i].path);
        size_t rem = slen % 4U;
        size_t plen = slen + (rem ? (4U - rem) : 0U);
        table_len += 4U + plen + 32U;
    }

    uint64_t cursor = 88U + (uint64_t) table_len;
    for (size_t i = 0; i < n; ++i) {
        size_t slen = strlen(items[i].path);
        size_t rem = slen % 4U;
        size_t plen = slen + (rem ? (4U - rem) : 0U);
        assets_test_push_u32(&raw, (uint32_t) plen);
        strbuf_append(&raw, make_str(items[i].path, slen));
        if (plen > slen) strbuf_append_n(&raw, '\0', plen - slen);
        assets_test_push_u64(&raw, cursor);
        assets_test_push_u64(&raw, (uint64_t) items[i].size);
        strbuf_append_n(&raw, '\0', 16U);
        cursor += (uint64_t) items[i].size;
    }

    for (size_t i = 0; i < n; ++i) {
        if (items[i].size && items[i].data)
            strbuf_append(&raw, make_str(items[i].data, items[i].size));
    }
    test_write_file(loc, path, raw.str, raw.len);
}

static struct image_buf assets_test_encode_png(uint32_t w, uint32_t h, struct rgba c)
{
    locus_cleanup(image_free) struct image img = image_new(w, h);
    for (size_t i = 0; i < (size_t) w * h; ++i) img.px[i] = c;
    return image_encode(&img, (struct image_opts) { .format = image_format_png, .lossless = true });
}

static void assets_test_write_img(
        struct test_loc loc, struct str base, const char *rel, const struct image_buf *img)
{
    locus_cleanup(strbuf_free) struct strbuf p = {0};
    path_join(&p, base, make_str_cstr(rel));
    require(dir_create_all(path_parent(strbuf_str(&p))));
    test_write_file(loc, strbuf_cstr(&p), img->data, img->len);
}

static void assets_test_fixture_close(struct assets_test_fixture *f)
{
    strbuf_free(&f->cfg_path);
    strbuf_free(&f->cache_dir);
    strbuf_free(&f->root_main);
    strbuf_free(&f->root_extra);
    test_tmp_dir_close(&f->dir);
}

static void assets_test_fixture_build(struct assets_test_fixture *f)
{
    *f = (struct assets_test_fixture) {0};
    f->dir = test_tmp_dir_open("/tmp/locus_ux_assets_XXXXXX");
    require(f->dir.ok);

    struct str base = make_str_cstr(f->dir.path);
    path_join(&f->cfg_path, base, str_lit("assets.cfg"));
    path_join(&f->cache_dir, base, str_lit("cache"));
    path_join(&f->root_main, base, str_lit("main_assets"));
    path_join(&f->root_extra, base, str_lit("extra_folder"));
    require(dir_create_all(strbuf_str(&f->root_main)));
    require(dir_create_all(strbuf_str(&f->root_extra)));

    locus_cleanup(image_buf_free) struct image_buf png_small =
            assets_test_encode_png(24, 24, make_rgba(180, 90, 60, 255));
    locus_cleanup(image_buf_free) struct image_buf png_red =
            assets_test_encode_png(64, 64, make_rgba(220, 30, 30, 255));
    locus_cleanup(image_buf_free) struct image_buf png_floor =
            assets_test_encode_png(128, 128, make_rgba(90, 110, 130, 255));
    require(png_small.data && png_red.data && png_floor.data);

    static const char pjson[] =
        "{ \"id\": \"core_pack\", \"name\": \"Core Pack\", \"author\": \"Mapper\", \"version\": \"1.0\","
        "  \"custom_color_overrides\": { \"enabled\": true, \"min_redness\": 0.2 } }";
    static const char ptags[] =
        "{ \"tags\": { \"Masonry\": [ \"textures/walls/stone_wall.png\" ],"
        "              \"Wood\": [ \"textures/objects/colorable/tavern_table.png\" ] } }";
    const struct assets_test_pck_item pitems[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://data/default.dungeondraft_tags", ptags, sizeof(ptags) - 1U },
        { "res://textures/walls/stone_wall.png", png_red.data, png_red.len },
        { "res://textures/walls/stone_wall_end.png", png_small.data, png_small.len },
        { "res://textures/objects/colorable/tavern_table.png", png_small.data, png_small.len },
    };

    locus_cleanup(strbuf_free) struct strbuf pck_path = {0};
    path_join(&pck_path, strbuf_str(&f->root_main), str_lit("core.dungeondraft_pack"));
    assets_test_write_pck(test_loc_here(), strbuf_cstr(&pck_path), pitems, array_len(pitems));

    assets_test_write_img(test_loc_here(), strbuf_str(&f->root_main),
            "textures/terrain/cobble_floor.png", &png_floor);
    assets_test_write_img(test_loc_here(), strbuf_str(&f->root_extra),
            "brazier_light.png", &png_small);

    f->id_wall = assets_uri_id(str_lit("dd:core_pack/textures/walls/stone_wall.png"));
    f->id_wall_end = assets_uri_id(str_lit("dd:core_pack/textures/walls/stone_wall_end.png"));
    f->id_table = assets_uri_id(str_lit("dd:core_pack/textures/objects/colorable/tavern_table.png"));
    f->id_floor = assets_uri_id(str_lit("fs:default/textures/terrain/cobble_floor.png"));
    f->id_torch = assets_uri_id(str_lit("fs:extra_folder/brazier_light.png"));
}

static void assets_test_inject_fixture(
        const struct assets_test_fixture *f, struct assets_db **out)
{
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&f->cfg_path),
        .cache_dir = strbuf_str(&f->cache_dir),
        .default_root = strbuf_str(&f->root_main),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    ux_assets_set_db(db);
    if (out) *out = db;
}

static void assets_test_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    engine_step();
}

static void assets_test_sleep_ms(unsigned ms)
{
    struct timespec ts = {
        .tv_sec = ms / 1000U,
        .tv_nsec = (long) (ms % 1000U) * 1000000L,
    };
    nanosleep(&ts, nullptr);
}

static bool assets_test_wait_scan_idle(struct assets_db *db)
{
    for (int i = 0; i < 500; ++i) {
        (void) assets_db_poll(db);
        engine_step();
        if (assets_db_progress(db).state != assets_scan_running) return true;
        assets_test_sleep_ms(2U);
    }
    return false;
}


// -----------------------------------------------------------------------------
// tests: visibility, search/filters, & tile size
// -----------------------------------------------------------------------------

static void t_assets_toggle_and_isolation(void)
{
    ux_test_begin();
    engine_step();

    // Isolated empty DB in mock/headless mode.
    struct assets_db *init_db = ux_assets_db();
    require_not_null(init_db);
    expect_eq(assets_db_pack_count(init_db), 0U);
    expect_eq(assets_db_cfg(init_db)->roots.len, 0U);

    // Starts closed in ux_slot_right.
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("panel"))));

    // Toolbar button toggles Assets on in ux_slot_right.
    ux_test_click_elem(test_loc_here(), ux_view_toolbar, "assets");
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);
    struct rect panel = ux_elem_rect(ux_view_assets, str_lit("panel"));
    expect_gt(panel.w, 0);
    expect_gt(panel.h, 0);
    expect_eq(panel.x + panel.w, 1280);

    static const char *const elems[] = {
        "assets_search", "assets_rescan", "assets_libs",
        "assets_kind_all", "assets_kind_obj", "assets_kind_floor",
        "assets_kind_path", "assets_kind_wall", "assets_kind_portal", "assets_kind_light",
        "assets_fav", "assets_color", "assets_pack", "assets_tile_size",
        "assets_grid", "assets_summary",
    };
    for (size_t i = 0; i < array_len(elems); ++i) {
        struct rect r = ux_elem_rect(ux_view_assets, make_str_cstr(elems[i]));
        expect_gt_f(r.w, 0, "elem=%s", elems[i]);
        expect_gt_f(r.h, 0, "elem=%s", elems[i]);
        expect_ge(r.x, panel.x);
        expect_le(r.x + r.w, panel.x + panel.w);
    }

    // Alt+2 toggles Assets off and back on (after blurring showcase text input).
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    ux_test_press_key('2', ev_mods_alt);
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("panel"))));

    ux_test_press_key('2', ev_mods_alt);
    expect_eq(ux_slot(ux_slot_right), ux_view_assets);

    // Close X button hides panel and clears ux_slot_right.
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    expect(rect_eq(ap->w.r, ux_elem_rect(ux_view_assets, str_lit("panel"))));
    struct rect close_r = ui_panel_close_rect(ap);
    ev_inject_mouse(make_pos(close_r.x + close_r.w / 2, close_r.y + close_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(ux_slot(ux_slot_right), ux_view_nil);

    ux_test_end();
}

static void t_assets_search_filters_and_tile_size(void)
{
    ux_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    assets_test_inject_fixture(&f, nullptr);
    ux_show(ux_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    struct ui_label *summary = (struct ui_label *)
        ui_layout_find_id(&ap->layout, str_lit("assets_summary"));
    require_not_null(grid);
    require_not_null(summary);

    // Fixture has 4 assets (stone_wall, stone_wall_end, tavern_table, cobble_floor).
    expect_eq(grid->count, 4U);
    expect_str_eq(ui_str_str(&summary->str).str, "4 / 4 assets");

    // Ctrl+F focuses search input; #tag, @pack, and -exclude filter live.
    ux_test_press_key('f', ev_mods_ctrl);
    struct ui_widget *fw = ui_focus_element();
    require_not_null(fw);
    expect(rect_eq(fw->r, ux_elem_rect(ux_view_assets, str_lit("assets_search"))));

    assets_test_type_str("#masonry -end");
    expect_eq(grid->count, 1U);
    expect_str_eq(ui_str_str(&summary->str).str, "1 / 4 assets");
    expect(ui_tile_grid_select(grid, f.id_wall));

    ux_test_press_key('a', ev_mods_ctrl);
    assets_test_type_str("@core_pack");
    expect_eq(grid->count, 3U);

    // Clear search and test kind buttons.
    ux_test_press_key('a', ev_mods_ctrl);
    ux_test_press_key(ev_key_backspace, ev_mods_nil);
    engine_step();
    expect_eq(grid->count, 4U);

    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_kind_floor");
    expect_eq(grid->count, 1U);
    expect(ui_tile_grid_select(grid, f.id_floor));

    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_kind_wall");
    expect_eq(grid->count, 2U);

    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_kind_all");
    expect_eq(grid->count, 4U);

    // Colorable filter isolates tavern_table (under colorable/).
    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_color");
    expect_eq(grid->count, 1U);
    expect(ui_tile_grid_select(grid, f.id_table));
    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_color");
    expect_eq(grid->count, 4U);

    // Pack dropdown filters to Core Pack (3) and back to All Packs (4).
    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_pack");
    struct rect menu_r = ux_elem_rect(ux_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    unit row1_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row_h + ui_st.menu.row_h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, row1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(grid->count, 3U);

    // Reset pack dropdown to All Packs (row 0).
    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_pack");
    menu_r = ux_elem_rect(ux_view_assets, str_lit("menu"));
    unit row0_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row_h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, row0_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(grid->count, 4U);

    // Tile size slider updates grid tile size and persists to assets_db_cfg()->tile_size.
    struct rect sl_r = ux_elem_rect(ux_view_assets, str_lit("assets_tile_size"));
    require(expect_gt(sl_r.w, 0));
    ev_inject_mouse(make_pos(sl_r.x + 12, sl_r.y + sl_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(sl_r.x + sl_r.w - 6, sl_r.y + sl_r.h / 2), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_gt(grid->tile_size, 88);
    expect_le(grid->tile_size, 144);
    expect_eq(assets_db_cfg(ux_assets_db())->tile_size, grid->tile_size);

    // Favorites filter after toggling favorite with 'F' command.
    expect(ui_tile_grid_select(grid, f.id_table));
    ev_inject_mouse(make_pos(grid->w.x + 10, grid->w.y + 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    ux_test_press_key('f', ev_mods_nil);
    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_fav");
    expect_eq(grid->count, 1U);

    ux_test_end();
}


// -----------------------------------------------------------------------------
// tests: hover preview, context menu, tags modal, & libraries modal
// -----------------------------------------------------------------------------

static void t_assets_hover_preview_debounce_and_clamp(void)
{
    ux_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    assets_test_inject_fixture(&f, nullptr);
    ux_show(ux_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    require(expect_gt(grid->count, 0U));

    struct rect tile0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect_gt(tile0.w, 0));
    struct pos tile_pt = make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2);

    // Before 200ms elapses, popover stays hidden and wake deadline is scheduled.
    (void) engine_test_take_wake();
    sys_ts before = sys_now();
    ev_inject_mouse(tile_pt, true);
    engine_step();
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("preview_popover"))));
    sys_ts wake = engine_test_take_wake();
    expect_ge(wake, before + 180 * sys_msec);

    // After 210ms continuous hover, popover appears clamped to the left of the panel.
    assets_test_sleep_ms(210U);
    engine_step();
    struct rect pop = ux_elem_rect(ux_view_assets, str_lit("preview_popover"));
    struct rect panel = ux_elem_rect(ux_view_assets, str_lit("panel"));
    expect_gt(pop.w, 0);
    expect_gt(pop.h, 0);
    expect_ge(pop.x, 0);
    expect_ge(pop.y, 0);
    expect_le(pop.x + pop.w, panel.x);
    expect_le(pop.y + pop.h, 800);

    // Opening shortcuts modal/overlay must immediately clear preview_popover rect.
    ux_test_press_key('?', ev_mods_nil);
    expect(ui_overlay_active());
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("preview_popover"))));
    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_overlay_active());

    // Re-hover for 210ms so popover returns, then right-click opens context menu and suppresses it.
    assets_test_sleep_ms(210U);
    engine_step();
    expect_gt(ux_elem_rect(ux_view_assets, str_lit("preview_popover")).w, 0);

    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    expect_gt(ux_elem_rect(ux_view_assets, str_lit("menu")).w, 0);
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("preview_popover"))));

    ux_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("menu"))));

    ux_test_end();
}

static void t_assets_context_menu_tags_jump_and_copy(void)
{
    ux_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    assets_test_inject_fixture(&f, nullptr);
    ux_show(ux_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);

    // Filter to Wall so stone_wall is easy to target; select it & open context menu.
    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_kind_wall");
    require(expect_eq(grid->count, 2U));

    size_t wall_ix = ui_tile_grid_select(grid, f.id_wall)
        ? grid->ops->index_of(grid->ctx, f.id_wall) : 0;
    struct rect wall_r = ui_tile_grid_tile_rect(grid, wall_ix);
    struct pos wall_pt = make_pos(wall_r.x + wall_r.w / 2, wall_r.y + wall_r.h / 2);

    // 1. Copy URI via context menu (last item).
    ev_inject_mouse(wall_pt, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect menu_r = ux_elem_rect(ux_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));

    unit last_y = menu_r.y + menu_r.h - ui_st.menu.pad.h - ui_st.menu.row_h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, last_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_str_eq(ui_clipboard_get().str, "dd:core_pack/textures/walls/stone_wall.png");

    // 2. Edit Custom Tags... modal (second item in menu) -> adds searchable #boss_room tag.
    ev_inject_mouse(wall_pt, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    menu_r = ux_elem_rect(ux_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));

    unit row1_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row_h + ui_st.menu.row_h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, row1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect_gt(ux_elem_rect(ux_view_assets, str_lit("tags_modal")).w, 0);
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("preview_popover"))));
    assets_test_type_str("boss_room, fortified");
    ux_test_click_elem(test_loc_here(), ux_view_assets, "tags_ok");
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("tags_modal"))));

    // Search #boss_room finds stone_wall and clears non-matching stone_wall_end.
    ux_test_press_key('f', ev_mods_ctrl);
    assets_test_type_str("#boss_room");
    expect_eq(grid->count, 1U);
    expect(ui_tile_grid_select(grid, f.id_wall));

    // 3. Jump to linked companion (stone_wall_end) clears conflicting #boss_room filter!
    wall_r = ui_tile_grid_tile_rect(grid, 0);
    wall_pt = make_pos(wall_r.x + wall_r.w / 2, wall_r.y + wall_r.h / 2);
    ev_inject_mouse(wall_pt, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    menu_r = ux_elem_rect(ux_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));

    // Jump item is after sep (above final sep + Copy URI).
    unit jump_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row_h * 2 + ui_st.menu.sep_h + ui_st.menu.row_h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, jump_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect_eq(ui_tile_grid_selected(grid), f.id_wall_end);
    expect_eq(grid->count, 2U);

    ux_test_end();
}

static void t_assets_libraries_modal(void)
{
    ux_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    struct assets_db *db = nullptr;
    assets_test_inject_fixture(&f, &db);
    ux_show(ux_view_assets);
    engine_step();

    // Open Libraries & Packs modal from toolbar/panel button.
    ux_test_click_elem(test_loc_here(), ux_view_assets, "assets_libs");
    expect_gt(ux_elem_rect(ux_view_assets, str_lit("libs_modal")).w, 0);

    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);
    struct ui_button *rm_btn = (struct ui_button *)
        ui_layout_find_id(&mp->layout, str_lit("libs_remove"));
    struct ui_table *roots = (struct ui_table *)
        ui_layout_find_id(&mp->layout, str_lit("libs_roots"));
    struct ui_table *packs = (struct ui_table *)
        ui_layout_find_id(&mp->layout, str_lit("libs_packs"));
    require_not_null(rm_btn);
    require_not_null(roots);
    require_not_null(packs);

    // Implicit default root has Remove disabled; 2 packs discovered (Core Pack + loose default).
    expect_eq(roots->rows.len, 1U);
    expect(rm_btn->w.disabled);
    expect_eq(packs->rows.len, 2U);

    // Disable Core Pack via checkbox -> grid drops from 4 to 1 asset.
    expect(ui_table_select(packs, 1U));
    ux_test_click_elem(test_loc_here(), ux_view_assets, "libs_pack_enabled");
    expect_eq(assets_db_cfg(db)->disabled_packs.len, 1U);

    // Add extra folder via ui_file_dialog folder picker -> triggers rescan & finds brazier_light.
    ux_test_click_elem(test_loc_here(), ux_view_assets, "libs_add");
    expect_gt(ux_elem_rect(ux_view_assets, str_lit("file_dialog")).w, 0);

    struct ui_panel *fdp = ui_focus_panel();
    require_not_null(fdp);
    struct ui_input *path_in = (struct ui_input *)
        ui_layout_find_id(&fdp->layout, str_lit("path"));
    require_not_null(path_in);
    ui_input_focus(path_in);
    ux_test_press_key('a', ev_mods_ctrl);
    assets_test_type_str(strbuf_cstr(&f.root_extra));
    ux_test_press_key(ev_key_return, ev_mods_nil);
    ux_test_click_elem(test_loc_here(), ux_view_assets, "file_dialog.ok");
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("file_dialog"))));

    expect(assets_test_wait_scan_idle(db));
    expect_eq(roots->rows.len, 2U);
    expect(!rm_btn->w.disabled);

    // Rescan button runs cleanly; Remove button deletes added extra root.
    ux_test_click_elem(test_loc_here(), ux_view_assets, "libs_rescan");
    expect(assets_test_wait_scan_idle(db));

    ux_test_click_elem(test_loc_here(), ux_view_assets, "libs_remove");
    expect(assets_test_wait_scan_idle(db));
    expect_eq(roots->rows.len, 1U);
    expect(rm_btn->w.disabled);

    // Re-enable Core Pack and close modal.
    ux_test_click_elem(test_loc_here(), ux_view_assets, "libs_pack_enabled");
    ux_test_click_elem(test_loc_here(), ux_view_assets, "libs_close");
    expect(rect_is_nil(ux_elem_rect(ux_view_assets, str_lit("libs_modal"))));

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    expect_eq(grid->count, 4U);

    ux_test_end();
}

static void t_assets_headless_render_and_preview(void)
{
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    })));

    assets_test_inject_fixture(&f, nullptr);
    ux_show(ux_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    require(expect_eq(grid->count, 4U));

    // Pump background thumb decodes so tile textures upload to GL.
    struct assets_db *db = ux_assets_db();
    for (int i = 0; i < 200; ++i) {
        (void) assets_db_poll(db);
        engine_step();
        if (assets_db_progress(db).thumbs_total == 0) break;
        assets_test_sleep_ms(2U);
    }

    struct rect panel = ux_elem_rect(ux_view_assets, str_lit("panel"));
    struct rect tile0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect_gt(tile0.w, 0));

    locus_cleanup(image_free) struct image before = engine_capture();
    require(!image_is_nil(before));

    // Hover tile 0 for >200ms and capture popover to the left of the panel.
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    engine_step();
    assets_test_sleep_ms(210U);
    engine_step();

    struct rect pop = ux_elem_rect(ux_view_assets, str_lit("preview_popover"));
    expect_gt(pop.w, 0);
    expect_gt(pop.h, 0);
    expect_le(pop.x + pop.w, panel.x);

    locus_cleanup(image_free) struct image after = engine_capture();
    require(!image_is_nil(after));
    expect(ux_test_rects_differ(&before, &after, pop));

    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case assets_tests[] = {
    test_case(assets_toggle_and_isolation),
    test_case(assets_search_filters_and_tile_size),
    test_case(assets_hover_preview_debounce_and_clamp),
    test_case(assets_context_menu_tags_jump_and_copy),
    test_case(assets_libraries_modal),
    test_case(assets_headless_render_and_preview),
};
