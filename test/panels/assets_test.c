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
        size_t slen = strnlen(items[i].path, 256U);
        size_t rem = slen % 4U;
        size_t plen = slen + (rem ? (4U - rem) : 0U);
        table_len += 4U + plen + 32U;
    }

    uint64_t cursor = 88U + (uint64_t) table_len;
    for (size_t i = 0; i < n; ++i) {
        size_t slen = strnlen(items[i].path, 256U);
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
    f->dir = test_tmp_dir_open("/tmp/locus_chrome_assets_XXXXXX");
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
    session_set_assets_db(db);
    chrome_sync_view(chrome_view_assets);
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
    sys_sleep_until(sys_now() + (uint64_t) ms * sys_msec);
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
    panels_test_begin();
    engine_step();

    // Isolated empty DB in mock/headless mode.
    struct assets_db *init_db = session_assets_db();
    require_not_null(init_db);
    expect_eq(assets_db_pack_count(init_db), 0U);
    expect_eq(assets_db_cfg(init_db)->roots.len, 0U);

    // Starts closed in chrome_slot_right.
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("panel"))));

    // Rail button toggles Assets on in chrome_slot_right without stealing panel focus.
    panels_test_click_elem(test_loc_here(), chrome_view_rail, "drawer_assets");
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_null(ui_focus_panel());
    struct rect panel = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    expect_gt(panel.w, 0);
    expect_gt(panel.h, 0);
    expect_eq(panel.x + panel.w, 1280);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "panel");
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    expect_eq(grid->cols, 4U);

    static const char *const elems[] = {
        "assets_search", "assets_search_clear", "assets_rescan", "assets_libs",
        "assets_kind_all", "assets_kind_obj", "assets_kind_floor",
        "assets_kind_path", "assets_kind_wall", "assets_kind_portal", "assets_kind_light",
        "assets_fav", "assets_color", "assets_fuzzy", "assets_tile_size", "assets_wide",
        "assets_packs_sec", "assets_tags_sec",
        "assets_grid", "assets_summary",
    };
    for (size_t i = 0; i < array_len(elems); ++i) {
        struct rect r = chrome_elem_rect(chrome_view_assets, make_str_cstr(elems[i]));
        expect_gt_f(r.w, 0, "elem=%s", elems[i]);
        expect_gt_f(r.h, 0, "elem=%s", elems[i]);
        expect_ge(r.x, panel.x);
        expect_le(r.x + r.w, panel.x + panel.w);
    }
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_pack"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_pack_search"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_packs_clear"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_packs_list"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_packs_split"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_tag_search"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_clear"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_list"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_split"))));

    // X toggles Assets off and back on.
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    panels_test_press_key('x', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("panel"))));

    panels_test_press_key('x', ev_mods_nil);
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets);
    expect_null(ui_focus_panel());

    // Close X button hides panel and clears chrome_slot_right.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "panel");
    ap = ui_focus_panel();
    require_not_null(ap);
    expect(rect_eq(ap->w.r, chrome_elem_rect(chrome_view_assets, str_lit("panel"))));
    struct rect close_r = ui_panel_close_rect(ap);
    ev_inject_mouse(make_pos(close_r.x + close_r.w / 2, close_r.y + close_r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(chrome_slot(chrome_slot_right), chrome_view_nil);

    panels_test_end();
}

static void t_assets_search_filters_and_tile_size(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    struct ui_label *summary = (struct ui_label *)
        ui_layout_find_id(&ap->layout, str_lit("assets_summary"));
    require_not_null(grid);
    require_not_null(summary);

    // Fixture has 3 visible assets (stone_wall, tavern_table, cobble_floor; stone_wall_end hidden).
    expect_eq(grid->count, 3U);
    expect_str_eq(ui_str_str(&summary->str).str, "3 / 3 assets");

    // Ctrl+F focuses search input; #tag, @pack, and -exclude filter live.
    panels_test_press_key('f', ev_mods_ctrl);
    struct ui_widget *fw = ui_focus_element();
    require_not_null(fw);
    expect(rect_eq(fw->r, chrome_elem_rect(chrome_view_assets, str_lit("assets_search"))));

    assets_test_type_str("#masonry -end");
    expect_eq(grid->count, 1U);
    expect_str_eq(ui_str_str(&summary->str).str, "1 / 3 assets");
    expect(ui_tile_grid_select(grid, f.id_wall));

    panels_test_press_key('a', ev_mods_ctrl);
    assets_test_type_str("@core_pack");
    expect_eq(grid->count, 2U);

    // Clear search via the clear button and test kind buttons.
    struct ui_button *clr = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_search_clear"));
    require_not_null(clr);
    expect(!clr->w.disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_search_clear");
    expect_eq(grid->count, 3U);
    expect(clr->w.disabled);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_floor");
    expect_eq(grid->count, 1U);
    expect(ui_tile_grid_select(grid, f.id_floor));

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_wall");
    expect_eq(grid->count, 1U);
    expect(ui_tile_grid_select(grid, f.id_wall));

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_all");
    expect_eq(grid->count, 3U);

    // Colorable filter isolates tavern_table (under colorable/).
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_color");
    expect_eq(grid->count, 1U);
    expect(ui_tile_grid_select(grid, f.id_table));
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_color");
    expect_eq(grid->count, 3U);

    // Packs section filters to Core Pack (2), multi-pack union with default (3), and clears.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_sec");
    struct ui_list *pack_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_packs_list"));
    require_not_null(pack_list);
    require(expect_eq(pack_list->entries.len, 2U));
    struct rect pack_vp = ui_scroll_viewport(&pack_list->scroll);
    ev_inject_mouse(make_pos(pack_vp.x + pack_vp.w / 2, pack_vp.y + pack_list->row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(grid->count, 2U);

    // Clear pack selection and collapse Packs section.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_clear");
    expect_eq(grid->count, 3U);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_sec");

    // Tile size slider updates grid tile size and persists to assets_db_cfg()->tile_size.
    struct rect sl_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_tile_size"));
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
    expect_eq(assets_db_cfg(session_assets_db())->tile_size, grid->tile_size);

    // Double-wide toggle updates grid->wide, halves columns, and persists in the active profile.
    expect(!grid->wide);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_wide");
    expect(grid->wide);
    expect(assets_db_cfg(session_assets_db())->ui.wide_tiles);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_wide");
    expect(!grid->wide);
    expect(!assets_db_cfg(session_assets_db())->ui.wide_tiles);

    // Favorites filter after toggling favorite with 'Shift+F' command.
    expect(ui_tile_grid_select(grid, f.id_table));
    ev_inject_mouse(make_pos(grid->w.x + 10, grid->w.y + 10), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    panels_test_press_key('f', ev_mods_shift);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_fav");
    expect_eq(grid->count, 1U);

    // Path & Wall tool contexts default to double-wide tiles; Object defaults to square.
    session_set_tool(session_tool_path);
    engine_step();
    expect(grid->wide);
    expect_eq(grid->cols, 1U); // tile_size was dragged > 88 above; wide tile fits 1 col
    session_set_tool(session_tool_wall);
    engine_step();
    expect(grid->wide);
    session_set_tool(session_tool_object);
    engine_step();
    expect(!grid->wide);

    panels_test_end();
}


// -----------------------------------------------------------------------------
// tests: hover preview, context menu, tags modal, & libraries modal
// -----------------------------------------------------------------------------

static void t_assets_hover_preview_debounce_and_clamp(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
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
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"))));
    sys_ts wake = engine_test_take_wake();
    expect_ge(wake, before + 180 * sys_msec);

    // After 210ms continuous hover, popover appears clamped to the left of the panel.
    assets_test_sleep_ms(210U);
    engine_step();
    struct rect pop = chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"));
    struct rect panel = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    expect_gt(pop.w, 0);
    expect_gt(pop.h, 0);
    expect_ge(pop.x, 0);
    expect_ge(pop.y, 0);
    expect_le(pop.x + pop.w, panel.x);
    expect_le(pop.y + pop.h, 800);

    // Opening shortcuts modal/overlay must immediately clear preview_popover rect.
    panels_test_press_key('?', ev_mods_nil);
    expect(ui_overlay_active());
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"))));
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(!ui_overlay_active());

    // Re-hover for 210ms so popover returns, then right-click opens context menu and suppresses it.
    assets_test_sleep_ms(210U);
    engine_step();
    expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("preview_popover")).w, 0);

    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("menu")).w, 0);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"))));

    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("menu"))));

    panels_test_end();
}

static void t_assets_context_menu_tags_and_jump(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    // Add a visible cave pair (moss_wall <-> moss_floor) for companion jump tests
    // since stone_wall_end is hidden from browser queries by default.
    static const char mjson[] =
        "{ \"id\": \"moss_pack\", \"name\": \"Moss Pack\", \"author\": \"Mapper\", \"version\": \"1.0\" }";
    locus_cleanup(image_buf_free) struct image_buf mpng =
            assets_test_encode_png(24, 24, make_rgba(80, 140, 90, 255));
    const struct assets_test_pck_item mitems[] = {
        { "res://pack.json", mjson, sizeof(mjson) - 1U },
        { "res://textures/caves/moss_wall.png", mpng.data, mpng.len },
        { "res://textures/caves/moss_floor.png", mpng.data, mpng.len },
    };
    locus_cleanup(strbuf_free) struct strbuf mpath = {0};
    path_join(&mpath, strbuf_str(&f.root_main), str_lit("moss.dungeondraft_pack"));
    assets_test_write_pck(test_loc_here(), strbuf_cstr(&mpath), mitems, array_len(mitems));
    asset_id moss_wall_id = assets_uri_id(str_lit("dd:moss_pack/textures/caves/moss_wall.png"));
    asset_id moss_floor_id = assets_uri_id(str_lit("dd:moss_pack/textures/caves/moss_floor.png"));

    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);

    // Hidden wall_end does not expose a dead "Jump to" item on stone_wall.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_wall");
    require(expect_eq(grid->count, 2U)); // moss_wall + stone_wall (stone_wall_end hidden)
    expect_eq(grid->ops->index_of(grid->ctx, f.id_wall_end), SIZE_MAX);

    size_t sw_ix = grid->ops->index_of(grid->ctx, f.id_wall);
    require(sw_ix != SIZE_MAX);
    struct rect sw_r = ui_tile_grid_tile_rect(grid, sw_ix);
    ev_inject_mouse(make_pos(sw_r.x + sw_r.w / 2, sw_r.y + sw_r.h / 2), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect sw_menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    expect_eq(sw_menu_r.h, ui_st.menu.pad.h * 2 + ui_st.menu.row.h * 2);
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("menu"))));

    size_t wall_ix = ui_tile_grid_select(grid, moss_wall_id)
        ? grid->ops->index_of(grid->ctx, moss_wall_id) : 0;
    struct rect wall_r = ui_tile_grid_tile_rect(grid, wall_ix);
    struct pos wall_pt = make_pos(wall_r.x + wall_r.w / 2, wall_r.y + wall_r.h / 2);

    // 1. Edit Custom Tags... modal (second item in menu) -> adds searchable #boss_room tag.
    ev_inject_mouse(wall_pt, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));

    unit row1_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, row1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("tags_modal")).w, 0);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"))));
    assets_test_type_str("boss_room, fortified");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "tags_ok");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("tags_modal"))));

    // Search #boss_room finds moss_wall and clears non-matching moss_floor.
    panels_test_press_key('f', ev_mods_ctrl);
    assets_test_type_str("#boss_room");
    expect_eq(grid->count, 1U);
    expect(ui_tile_grid_select(grid, moss_wall_id));

    // 2. Jump to linked companion (moss_floor) clears conflicting #boss_room and Wall filter!
    wall_r = ui_tile_grid_tile_rect(grid, 0);
    wall_pt = make_pos(wall_r.x + wall_r.w / 2, wall_r.y + wall_r.h / 2);
    ev_inject_mouse(wall_pt, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));

    // Jump item is the last item (after separator).
    unit jump_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h * 2 + ui_st.menu.sep.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, jump_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect_eq(ui_tile_grid_selected(grid), moss_floor_id);
    expect_eq(grid->count, 5U);

    panels_test_end();
}

static void t_assets_libraries_modal(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    struct assets_db *db = nullptr;
    assets_test_inject_fixture(&f, &db);
    chrome_show(chrome_view_assets);
    engine_step();

    // Open Libraries & Packs modal from toolbar/panel button.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_libs");
    expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("libs_modal")).w, 0);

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
    expect(ui_table_checked(packs, 0));
    expect(ui_table_checked(packs, 1));

    // Disable Core Pack (row 0) via its checkbox cell -> grid drops from 3 to 1 asset.
    struct rect cb0 = ui_table_cell_rect(packs, 0, 0);
    require(expect_gt(cb0.w, 0));
    ev_inject_mouse(make_pos(cb0.x + cb0.w / 2, cb0.y + cb0.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(assets_db_cfg(db)->disabled_packs.len, 1U);
    expect(!ui_table_checked(packs, 0));

    // Add extra folder via ui_file_dialog folder picker -> triggers rescan & finds brazier_light.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "libs_add");
    expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("file_dialog")).w, 0);

    struct ui_panel *fdp = ui_focus_panel();
    require_not_null(fdp);
    struct ui_input *path_in = (struct ui_input *)
        ui_layout_find_id(&fdp->layout, str_lit("path"));
    require_not_null(path_in);
    ui_input_focus(path_in);
    panels_test_press_key('a', ev_mods_ctrl);
    assets_test_type_str(strbuf_cstr(&f.root_extra));
    panels_test_press_key(ev_key_return, ev_mods_nil);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "file_dialog.ok");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("file_dialog"))));

    expect(assets_test_wait_scan_idle(db));
    expect_eq(roots->rows.len, 2U);
    expect(!rm_btn->w.disabled);

    // Rescan button runs cleanly; Remove button deletes added extra root.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "libs_rescan");
    expect(assets_test_wait_scan_idle(db));

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "libs_remove");
    expect(assets_test_wait_scan_idle(db));
    expect_eq(roots->rows.len, 1U);
    expect(rm_btn->w.disabled);

    // Re-enable Core Pack via its checkbox cell and close modal.
    cb0 = ui_table_cell_rect(packs, 0, 0);
    require(expect_gt(cb0.w, 0));
    ev_inject_mouse(make_pos(cb0.x + cb0.w / 2, cb0.y + cb0.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(ui_table_checked(packs, 0));
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "libs_close");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("libs_modal"))));

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    expect_eq(grid->count, 3U);

    panels_test_end();
}

static void t_assets_headless_render_and_preview(void)
{
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    panels_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(1280, 800),
        .no_msaa = true,
    });

    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    require(expect_eq(grid->count, 3U));

    // Pump background thumb decodes so tile textures upload to GL.
    struct assets_db *db = session_assets_db();
    for (int i = 0; i < 200; ++i) {
        (void) assets_db_poll(db);
        engine_step();
        if (assets_db_progress(db).thumbs.total == 0) break;
        assets_test_sleep_ms(2U);
    }

    struct rect panel = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    struct rect tile0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect_gt(tile0.w, 0));

    locus_cleanup(image_free) struct image before = engine_capture();
    require(!image_is_nil(before));

    // Hover tile 0 for >200ms and capture popover to the left of the panel.
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    engine_step();
    assets_test_sleep_ms(210U);
    engine_step();

    struct rect pop = chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"));
    expect_gt(pop.w, 0);
    expect_gt(pop.h, 0);
    expect_le(pop.x + pop.w, panel.x);

    locus_cleanup(image_free) struct image after = engine_capture();
    require(!image_is_nil(after));
    expect(panels_test_rects_differ(&before, &after, pop));

    // Hover a wall asset with a linked wall_end companion -> preview composites end caps
    // on both ends of the wall body in natural proportions.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_wall");
    require(expect_eq(grid->count, 1U));
    struct rect wtile = ui_tile_grid_tile_rect(grid, 0);
    require(expect_gt(wtile.w, 0));
    ev_inject_mouse(make_pos(wtile.x + wtile.w / 2, wtile.y + wtile.h / 2), true);
    engine_step();
    assets_test_sleep_ms(210U);
    engine_step();
    for (int i = 0; i < 200; ++i) {
        (void) assets_db_poll(db);
        engine_step();
        if (!assets_db_pending(db)) break;
        assets_test_sleep_ms(2U);
    }

    struct rect wpop = chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"));
    require(expect_gt(wpop.w, 0));
    require(expect_gt(wpop.h, 0));
    locus_cleanup(image_free) struct image wall_img = engine_capture();
    require(!image_is_nil(wall_img));

    // Scan both the tiled grid cell AND the hover popover art box: expect red wall body in
    // the center and brown end caps on BOTH left and right halves in both views.
    struct rect scan_boxes[2] = {
        make_rect(wtile.x + ui_gap_xs, wtile.y + ui_gap_xs,
                wtile.w - ui_gap_xs * 2, wtile.h - ui_st.tile_grid.base.label.h - ui_gap_xs * 2),
        make_rect(wpop.x + ui_pad_panel.w + 1, wpop.y + ui_pad_panel.h + 1,
                wpop.w - ui_pad_panel.w * 2 - 2, 96),
    };
    const size_t min_body[2] = { 20U, 100U };
    const size_t min_cap[2]  = { 10U,  40U };
    for (size_t bi = 0; bi < array_len(scan_boxes); ++bi) {
        struct rect sb = scan_boxes[bi];
        require(expect_gt(sb.w, 20));
        require(expect_gt(sb.h, 10));
        size_t body_mid = 0, cap_left = 0, cap_right = 0;
        for (unit y = sb.y; y < sb.y + sb.h && y < (unit) wall_img.h; ++y) {
            for (unit x = sb.x; x < sb.x + sb.w && x < (unit) wall_img.w; ++x) {
                struct rgba px = *image_at(&wall_img, (uint32_t) x, (uint32_t) y);
                bool is_body = (px.r > 195 && px.g < 55 && px.b < 55);
                bool is_cap = (px.r > 155 && px.r < 205 && px.g > 70 && px.g < 115 && px.b > 40 && px.b < 85);
                unit rel = x - sb.x;
                if (is_body && rel >= sb.w / 3 && rel < (sb.w * 2) / 3) body_mid++;
                if (is_cap && rel < sb.w / 2) cap_left++;
                if (is_cap && rel >= sb.w / 2) cap_right++;
            }
        }
        expect_gt(body_mid, min_body[bi]);
        expect_gt(cap_left, min_cap[bi]);
        expect_gt(cap_right, min_cap[bi]);
    }

    panels_test_headless_end();
}

static void t_assets_preview_oversized_cap(void)
{
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_preview_cap_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("assets.cfg"));
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf huge =
            assets_test_encode_png(2048, 1024, make_rgba(120, 140, 160, 255));
    require(huge.data);
    assets_test_write_img(test_loc_here(), strbuf_str(&root_dir), "huge_map.png", &huge);

    // 1. Large 1920x1080 viewport reaches full doubled 640-DIP art cap without overflowing.
    panels_test_begin_rect(make_rect(0, 0, 1920, 1080));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .default_root = strbuf_str(&root_dir),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);
    chrome_sync_view(chrome_view_assets);
    chrome_show(chrome_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    require(expect_eq(grid->count, 1U));

    struct rect tile0 = ui_tile_grid_tile_rect(grid, 0);
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    engine_step();
    assets_test_sleep_ms(210U);
    engine_step();

    struct rect pop = chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"));
    struct rect panel = chrome_elem_rect(chrome_view_assets, str_lit("panel"));
    expect_eq(pop.w, 640 + ui_pad_panel.w * 2);
    expect_ge(pop.x, 0);
    expect_ge(pop.y, 0);
    expect_le(pop.x + pop.w, panel.x);
    expect_le(pop.y + pop.h, 1080);

    panels_test_end();

    // 2. Compact 640x360 viewport clamps preview cleanly inside viewport bounds.
    panels_test_begin_rect(make_rect(0, 0, 640, 360));

    struct assets_db *db2 = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .default_root = strbuf_str(&root_dir),
    });
    require_not_null(db2);
    require(assets_db_scan_sync(db2));
    session_set_assets_db(db2);
    chrome_sync_view(chrome_view_assets);
    chrome_show(chrome_view_assets);
    engine_step();

    ap = ui_focus_panel();
    require_not_null(ap);
    grid = (struct ui_tile_grid *) ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    tile0 = ui_tile_grid_tile_rect(grid, 0);
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    engine_step();
    assets_test_sleep_ms(210U);
    engine_step();

    pop = chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"));
    expect_gt(pop.w, 0);
    expect_gt(pop.h, 0);
    expect_ge(pop.x, 0);
    expect_ge(pop.y, 0);
    expect_le(pop.x + pop.w, 640);
    expect_le(pop.y + pop.h, 360);

    panels_test_end();
}

static void assets_test_click_list_row(struct ui_list *list, size_t visible_row)
{
    struct rect vp = ui_scroll_viewport(&list->scroll);
    unit y = vp.y + (unit) visible_row * list->row_h - list->scroll.y.off + list->row_h / 2;
    ev_inject_mouse(make_pos(vp.x + vp.w / 2, y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
}

static void t_assets_tags_section_and_pack_search(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    // Add Zeta Pack with 14 catalog tags so assets_tags_list overflows and scrolls.
    static const char zjson[] =
        "{ \"id\": \"zeta_pack\", \"name\": \"Zeta Pack\", \"author\": \"Mapper\", \"version\": \"1.0\" }";
    locus_cleanup(strbuf_free) struct strbuf ztags = {0};
    strbuf_append_cstr(&ztags, "{ \"tags\": { \"Ambient\": [ \"textures/lights/lamp.png\" ],"
                               " \"Masonry\": [ \"textures/caves/cave_wall.png\" ]");
    for (size_t i = 0; i < 14; ++i)
        strbuf_fmt(&ztags, ", \"grp_%02zu\": [ \"textures/lights/lamp.png\" ]", i);
    strbuf_append_cstr(&ztags, " } }");

    locus_cleanup(image_buf_free) struct image_buf png =
            assets_test_encode_png(24, 24, make_rgba(255, 220, 120, 255));
    const struct assets_test_pck_item zitems[] = {
        { "res://pack.json", zjson, sizeof(zjson) - 1U },
        { "res://data/default.dungeondraft_tags", ztags.str, ztags.len },
        { "res://textures/lights/lamp.png", png.data, png.len },
        { "res://textures/caves/cave_wall.png", png.data, png.len },
        { "res://textures/caves/cave_floor.png", png.data, png.len },
    };
    asset_id cave_floor_id = assets_uri_id(str_lit("dd:zeta_pack/textures/caves/cave_floor.png"));
    locus_cleanup(strbuf_free) struct strbuf zpath = {0};
    path_join(&zpath, strbuf_str(&f.root_main), str_lit("zeta.dungeondraft_pack"));
    assets_test_write_pck(test_loc_here(), strbuf_cstr(&zpath), zitems, array_len(zitems));

    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_section *packs_sec = (struct ui_section *)
        ui_layout_find_id(&ap->layout, str_lit("assets_packs_sec"));
    struct ui_section *tags_sec = (struct ui_section *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_sec"));
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(packs_sec);
    require_not_null(tags_sec);
    require_not_null(grid);
    expect_eq(grid->count, 6U);

    // 1. Packs section sorted alphabetically, searchable, and supports multi-pack union.
    expect(!ui_section_open(packs_sec));
    expect_str_eq(ui_str_str(&packs_sec->str).str, "Packs");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_sec");
    expect(ui_section_open(packs_sec));

    struct ui_list *pack_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_packs_list"));
    require_not_null(pack_list);
    require(expect_eq(pack_list->entries.len, 3U));
    expect_str_eq(strbuf_cstr(&pack_list->entries.v[0].str), "Core Pack");
    expect_str_eq(strbuf_cstr(&pack_list->entries.v[1].str), "default");
    expect_str_eq(strbuf_cstr(&pack_list->entries.v[2].str), "Zeta Pack");

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_pack_search");
    assets_test_type_str("zeta");
    require(expect_eq(pack_list->entries.len, 1U));
    assets_test_click_list_row(pack_list, 0);
    expect_str_eq(ui_str_str(&packs_sec->str).str, "Packs (1)");
    expect_eq(grid->count, 3U);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_pack_search");
    panels_test_press_key('a', ev_mods_ctrl);
    panels_test_press_key(ev_key_backspace, ev_mods_nil);
    engine_step();
    require(expect_eq(pack_list->entries.len, 3U));

    // Toggle Core Pack alongside Zeta Pack -> union (2 + 3 = 5 visible assets).
    assets_test_click_list_row(pack_list, 0);
    expect_str_eq(ui_str_str(&packs_sec->str).str, "Packs (2)");
    expect_eq(grid->count, 5U);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_clear");
    expect_str_eq(ui_str_str(&packs_sec->str).str, "Packs");
    expect_eq(grid->count, 6U);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_sec");
    expect(!ui_section_open(packs_sec));

    // 2. Tags section starts collapsed; clicking header opens it and reveals splitter.
    expect(!ui_section_open(tags_sec));
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags");
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_list"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_split"))));

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_sec");
    expect(ui_section_open(tags_sec));
    expect(!rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_split"))));

    struct ui_input *tag_search = (struct ui_input *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tag_search"));
    struct ui_button *tags_clear = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_clear"));
    struct ui_list *tag_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_list"));
    require_not_null(tag_search);
    require_not_null(tags_clear);
    require_not_null(tag_list);
    expect(tags_clear->w.disabled);
    // 17 sorted tags: ambient, grp_00..grp_13, masonry, wood.
    require(expect_eq(tag_list->entries.len, 17U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "ambient");
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[15].str), "masonry");
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[16].str), "wood");

    // 3. Scroll down in tags list and toggle 2 overlapping tags -> union (dedup), icons, header, ZERO scroll jump.
    struct rect list_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_list"));
    ev_inject_mouse(make_pos(list_r.x + list_r.w / 2, list_r.y + list_r.h / 2), true);
    ev_inject_scroll(0.0, -4.0);
    engine_step();
    unit scrolled_y = tag_list->scroll.y.off;
    require(expect_gt(scrolled_y, 0));

    // Toggle "grp_06" (index 7) and "grp_07" (index 8) -> both on lamp.png -> 1 asset.
    assets_test_click_list_row(tag_list, 7);
    expect_eq(tag_list->scroll.y.off, scrolled_y);
    expect_eq(tag_list->entries.v[7].icon.left, icon_check);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (1)");
    expect(!tags_clear->w.disabled);
    expect_eq(grid->count, 1U);

    assets_test_click_list_row(tag_list, 8);
    expect_eq(tag_list->scroll.y.off, scrolled_y);
    expect_eq(tag_list->entries.v[8].icon.left, icon_check);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (2)");
    expect_eq(grid->count, 1U);

    // 4. Resize tags list via splitter, collapse & re-open -> height & scroll persist; dblclick resets.
    struct rect sp_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_split"));
    require(expect_gt(sp_r.w, 0));
    unit init_h = tag_list->w.h;
    struct pos sp_mid = make_pos(sp_r.x + sp_r.w / 2, sp_r.y + sp_r.h / 2);
    ev_inject_mouse(sp_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(sp_mid.x, sp_mid.y - 60), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(tag_list->w.h, init_h + 60);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_sec");
    expect(!ui_section_open(tags_sec));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_list"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_split"))));

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_sec");
    expect(ui_section_open(tags_sec));
    expect_eq(tag_list->w.h, init_h + 60);
    expect_eq(tag_list->scroll.y.off, scrolled_y);

    // Double-click splitter resets tags list height back to default.
    sp_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_split"));
    sp_mid = make_pos(sp_r.x + sp_r.w / 2, sp_r.y + sp_r.h / 2);
    ev_inject_mouse(sp_mid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(tag_list->w.h, init_h);
    expect_eq(tag_list->scroll.y.off, scrolled_y);

    // 5. Search in assets_tag_search filters visible tags while preserving active filters;
    //    clearing search restores full list AND saved scroll offset.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tag_search");
    assets_test_type_str("mas");
    expect_eq(tag_list->entries.len, 1U);
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "masonry");
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (2)");
    expect_eq(grid->count, 1U);

    // Toggle "masonry" while grp_06 + grp_07 are active -> union adds walls -> 3 hits (lamp + cave_wall + stone_wall).
    assets_test_click_list_row(tag_list, 0);
    expect_eq(tag_list->entries.v[0].icon.left, icon_check);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (3)");
    expect_eq(grid->count, 3U);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tag_search");
    panels_test_press_key('a', ev_mods_ctrl);
    panels_test_press_key(ev_key_backspace, ev_mods_nil);
    engine_step();
    expect_eq(tag_list->entries.len, 17U);
    expect_eq(tag_list->scroll.y.off, scrolled_y);

    // 5b. Favorite tags via star click + right-click, filter with assets_tags_fav, persist in cfg.
    struct ui_button *tags_fav = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_fav"));
    require_not_null(tags_fav);
    struct rect tag_vp = ui_scroll_viewport(&tag_list->scroll);

    // Click right-side star on row 7 ("grp_06") without toggling its selection state.
    unit row7_y = tag_vp.y + (unit) 7 * tag_list->row_h - tag_list->scroll.y.off + tag_list->row_h / 2;
    ev_inject_mouse(make_pos(tag_vp.x + tag_vp.w - ui_gap_md - 4, row7_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(assets_db_is_favorite_tag(session_assets_db(), str_lit("grp_06")));
    expect_eq(tag_list->entries.v[7].icon.right.id, icon_star);
    expect(tag_list->entries.v[7].icon.right.accent);
    expect_eq(tag_list->entries.v[7].icon.left, icon_check); // still selected!
    expect_eq(tag_list->scroll.y.off, scrolled_y);

    // Right-click row 8 ("grp_07") to favorite it as well.
    unit row8_y = tag_vp.y + (unit) 8 * tag_list->row_h - tag_list->scroll.y.off + tag_list->row_h / 2;
    ev_inject_mouse(make_pos(tag_vp.x + 24, row8_y), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    expect(assets_db_is_favorite_tag(session_assets_db(), str_lit("grp_07")));
    expect_eq(tag_list->entries.v[8].icon.right.id, icon_star);

    // Verify favorite_tags persisted to assets.cfg on disk.
    locus_cleanup(assets_cfg_free) struct assets_cfg reloaded = {0};
    assets_cfg_init(&reloaded, strbuf_str(&f.root_main));
    require(assets_cfg_load(&reloaded, strbuf_str(&f.cfg_path)));
    expect(assets_cfg_is_favorite_tag(&reloaded, str_lit("grp_06")));
    expect(assets_cfg_is_favorite_tag(&reloaded, str_lit("grp_07")));

    // Filter tag list to favorite tags only, unfavorite one via star click, then restore scroll.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_fav");
    expect(ui_button_checked(tags_fav));
    require(expect_eq(tag_list->entries.len, 2U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "grp_06");
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[1].str), "grp_07");

    tag_vp = ui_scroll_viewport(&tag_list->scroll);
    ev_inject_mouse(make_pos(tag_vp.x + tag_vp.w - ui_gap_md - 4, tag_vp.y + tag_list->row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(!assets_db_is_favorite_tag(session_assets_db(), str_lit("grp_06")));
    require(expect_eq(tag_list->entries.len, 1U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "grp_07");

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_fav");
    expect(!ui_button_checked(tags_fav));
    expect_eq(tag_list->entries.len, 17U);
    expect_eq(tag_list->scroll.y.off, scrolled_y);

    // 5c. Selected-only toggle shows only active tags for quick unselecting, and restores scroll.
    struct ui_button *tags_sel = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_selected"));
    require_not_null(tags_sel);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_selected");
    expect(ui_button_checked(tags_sel));
    require(expect_eq(tag_list->entries.len, 3U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "grp_06");
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[1].str), "grp_07");
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[2].str), "masonry");

    assets_test_click_list_row(tag_list, 0);
    require(expect_eq(tag_list->entries.len, 2U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "grp_07");
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[1].str), "masonry");
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (2)");
    expect_eq(grid->count, 3U);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_selected");
    expect(!ui_button_checked(tags_sel));
    expect_eq(tag_list->entries.len, 17U);
    expect_eq(tag_list->scroll.y.off, scrolled_y);

    // 6. Clear button resets all active tags (and turns off selected-only) while preserving scroll.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_selected");
    expect_eq(tag_list->entries.len, 2U);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_clear");
    expect(!ui_button_checked(tags_sel));
    expect_eq(tag_list->entries.len, 17U);
    expect_eq(tag_list->scroll.y.off, scrolled_y);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags");
    expect(tags_clear->w.disabled);
    expect_eq(tag_list->entries.v[7].icon.left, icon_nil);
    expect_eq(tag_list->entries.v[8].icon.left, icon_nil);
    expect_eq(tag_list->entries.v[15].icon.left, icon_nil);
    expect_eq(grid->count, 6U);

    // Keyboard nav: Down moves selection without toggling; Space toggles selected tag.
    ui_focus_acquire(ap, &tag_list->w);
    panels_test_press_key(ev_key_down, ev_mods_nil);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags");
    panels_test_press_key(ev_key_space, ev_mods_nil);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (1)");
    panels_test_press_key(ev_key_space, ev_mods_nil);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags");

    // 7. Companion jump drops blocking active tag filters and updates header/icons.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tag_search");
    assets_test_type_str("masonry");
    assets_test_click_list_row(tag_list, 0);
    expect_eq(grid->count, 2U);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (1)");

    struct rect tile_r = ui_tile_grid_tile_rect(grid, 0); // cave_wall sorts before stone_wall
    ev_inject_mouse(make_pos(tile_r.x + tile_r.w / 2, tile_r.y + tile_r.h / 2), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    unit jump_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h * 2 + ui_st.menu.sep.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, jump_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags");
    expect_eq(tag_list->entries.v[0].icon.left, icon_nil);
    expect_eq(ui_tile_grid_selected(grid), cave_floor_id);
    expect_eq(grid->count, 6U);

    // Clear tag search and verify saving custom user tags refreshes tag_list immediately.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tag_search");
    panels_test_press_key('a', ev_mods_ctrl);
    panels_test_press_key(ev_key_backspace, ev_mods_nil);
    engine_step();

    size_t cave_floor_ix = grid->ops->index_of(grid->ctx, cave_floor_id);
    tile_r = ui_tile_grid_tile_rect(grid, cave_floor_ix);
    ev_inject_mouse(make_pos(tile_r.x + tile_r.w / 2, tile_r.y + tile_r.h / 2), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));
    unit ctx_row1_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, ctx_row1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    assets_test_type_str("crypt, masonry, Archway");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "tags_ok");

    require(expect_eq(tag_list->entries.len, 19U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "ambient");
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[1].str), "Archway");
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[2].str), "crypt");

    panels_test_end();
}

static void t_assets_libs_kind_menu_and_hide(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    // Open Libraries & Packs modal and open libs_kind dropdown menu.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_libs");
    require(expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("libs_modal")).w, 0));

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "libs_kind");
    struct rect menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    expect(!rect_is_nil(menu_r));
    expect_gt(menu_r.w, 0);
    expect_gt(menu_r.h, 0);

    // Hiding chrome_assets must close libs_kind's menu popup as well as the modal.
    chrome_hide(chrome_view_assets);
    engine_step();
    expect(!ui_menu_is_open(nullptr));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("menu"))));
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("libs_modal"))));

    panels_test_end();
}

static void t_assets_many_catalog_tags_and_custom_tags(void)
{
    panels_test_begin();
    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
            test_tmp_dir_open("/tmp/locus_chrome_many_tags_XXXXXX");
    require(dir.ok);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
    path_join(&cfg_path, make_str_cstr(dir.path), str_lit("assets.cfg"));
    path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
    path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
    require(dir_create_all(strbuf_str(&root_dir)));

    locus_cleanup(image_buf_free) struct image_buf png =
            assets_test_encode_png(24, 24, make_rgba(140, 120, 100, 255));
    require(png.data);

    // Build pack with 40 catalog tags (> 32) on both stone_wall and stone_floor.
    static const char pjson[] =
        "{ \"id\": \"many_pack\", \"name\": \"Many Pack\", \"author\": \"Mapper\", \"version\": \"1.0\" }";
    locus_cleanup(strbuf_free) struct strbuf ptags = {0};
    strbuf_append_cstr(&ptags, "{ \"tags\": {");
    for (size_t i = 0; i < 40; ++i) {
        if (i) strbuf_push(&ptags, ',');
        strbuf_fmt(&ptags,
                "\"cat_%02zu\":[\"textures/caves/stone_wall.png\",\"textures/caves/stone_floor.png\"]",
                i);
    }
    strbuf_append_cstr(&ptags, "} }");

    const struct assets_test_pck_item pitems[] = {
        { "res://pack.json", pjson, sizeof(pjson) - 1U },
        { "res://data/default.dungeondraft_tags", ptags.str, ptags.len },
        { "res://textures/caves/stone_wall.png", png.data, png.len },
        { "res://textures/caves/stone_floor.png", png.data, png.len },
    };
    locus_cleanup(strbuf_free) struct strbuf pck_path = {0};
    path_join(&pck_path, strbuf_str(&root_dir), str_lit("many.dungeondraft_pack"));
    assets_test_write_pck(test_loc_here(), strbuf_cstr(&pck_path), pitems, array_len(pitems));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&cfg_path),
        .cache_dir = strbuf_str(&cache_dir),
        .default_root = strbuf_str(&root_dir),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));

    asset_id wall_id = assets_uri_id(str_lit("dd:many_pack/textures/caves/stone_wall.png"));
    asset_id floor_id = assets_uri_id(str_lit("dd:many_pack/textures/caves/stone_floor.png"));
    const struct str utags[] = { str_lit("zzz_custom") };
    require(assets_db_set_user_tags(db, wall_id, utags, 1U));
    require(assets_db_set_user_tags(db, floor_id, utags, 1U));

    session_set_assets_db(db);
    chrome_sync_view(chrome_view_assets);
    chrome_show(chrome_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    struct ui_section *tags_sec = (struct ui_section *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_sec"));
    require_not_null(grid);
    require_not_null(tags_sec);
    require(expect_eq(grid->count, 2U));

    // Open Edit Custom Tags modal on stone_wall -> custom tag past index 39 must be preserved.
    size_t wall_ix = grid->ops->index_of(grid->ctx, wall_id);
    struct rect wall_r = ui_tile_grid_tile_rect(grid, wall_ix);
    struct pos wall_pt = make_pos(wall_r.x + wall_r.w / 2, wall_r.y + wall_r.h / 2);
    ev_inject_mouse(wall_pt, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    struct rect menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));

    unit row1_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, row1_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    require(expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("tags_modal")).w, 0));

    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);
    struct ui_input *tags_in = (struct ui_input *)
        ui_layout_find_id(&mp->layout, str_lit("tags_input"));
    require_not_null(tags_in);
    expect_str_eq(strbuf_cstr(&tags_in->buf), "zzz_custom");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "tags_ok");

    // Filter by "zzz_custom" via Tags section search + toggle + search "-floor".
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_sec");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tag_search");
    assets_test_type_str("zzz_custom");
    struct ui_list *tag_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_list"));
    require_not_null(tag_list);
    require(expect_eq(tag_list->entries.len, 1U));
    assets_test_click_list_row(tag_list, 0);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (1)");

    panels_test_press_key('f', ev_mods_ctrl);
    assets_test_type_str("-floor");
    require(expect_eq(grid->count, 1U));

    // Jump to stone_floor: chrome_assets_has_tag must find "zzz_custom" at index 40 and keep filter.
    wall_r = ui_tile_grid_tile_rect(grid, 0);
    wall_pt = make_pos(wall_r.x + wall_r.w / 2, wall_r.y + wall_r.h / 2);
    ev_inject_mouse(wall_pt, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    menu_r = chrome_elem_rect(chrome_view_assets, str_lit("menu"));
    require(expect_gt(menu_r.w, 0));

    unit jump_y = menu_r.y + ui_st.menu.pad.h + ui_st.menu.row.h * 2 + ui_st.menu.sep.h + ui_st.menu.row.h / 2;
    ev_inject_mouse(make_pos(menu_r.x + menu_r.w / 2, jump_y), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect_eq(ui_tile_grid_selected(grid), floor_id);
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (1)");
    expect_eq(tag_list->entries.v[0].icon.left, icon_check);

    panels_test_end();
}

static void t_assets_packs_relevant_and_dual_open(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    // Add Zeta Pack with distinct tag "ambient" to verify cross-facet relevance.
    static const char zjson[] =
        "{ \"id\": \"zeta_pack\", \"name\": \"Zeta Pack\", \"author\": \"Mapper\", \"version\": \"1.0\" }";
    static const char ztags[] =
        "{ \"tags\": { \"Ambient\": [ \"textures/lights/lamp.png\" ] } }";
    locus_cleanup(image_buf_free) struct image_buf png =
            assets_test_encode_png(24, 24, make_rgba(255, 220, 120, 255));
    const struct assets_test_pck_item zitems[] = {
        { "res://pack.json", zjson, sizeof(zjson) - 1U },
        { "res://data/default.dungeondraft_tags", ztags, sizeof(ztags) - 1U },
        { "res://textures/lights/lamp.png", png.data, png.len },
    };
    locus_cleanup(strbuf_free) struct strbuf zpath = {0};
    path_join(&zpath, strbuf_str(&f.root_main), str_lit("zeta.dungeondraft_pack"));
    assets_test_write_pck(test_loc_here(), strbuf_cstr(&zpath), zitems, array_len(zitems));

    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);

    // 1. Open BOTH Packs and Tags simultaneously; verify zero overlap & grid keeps >= 120px.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_sec");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_sec");
    struct ui_list *pack_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_packs_list"));
    struct ui_list *tag_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_list"));
    require_not_null(pack_list);
    require_not_null(tag_list);

    struct rect grid_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_grid"));
    struct rect tsplit_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_split"));
    struct rect tsec_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_sec"));
    struct rect tlist_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_list"));
    struct rect psplit_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_packs_split"));
    struct rect psec_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_packs_sec"));
    struct rect plist_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_packs_list"));
    expect_ge(grid_r.h, 120);
    expect_eq(tag_list->w.h, pack_list->w.h);
    expect_le(grid_r.y + grid_r.h, tsplit_r.y);
    expect_lt(tsec_r.y, psec_r.y);
    expect_le(tlist_r.y + tlist_r.h, psplit_r.y);
    expect_gt(plist_r.h, 0);

    // Drag packs splitter upward aggressively -> clamped so grid still keeps >= 120px.
    struct pos pmid = make_pos(psplit_r.x + psplit_r.w / 2, psplit_r.y + psplit_r.h / 2);
    ev_inject_mouse(pmid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(pmid.x, pmid.y - 300), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    grid_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_grid"));
    expect_ge(grid_r.h, 120);

    // Double-click packs splitter resets packs list height back to default.
    psplit_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_packs_split"));
    pmid = make_pos(psplit_r.x + psplit_r.w / 2, psplit_r.y + psplit_r.h / 2);
    ev_inject_mouse(pmid, true);
    ev_inject_button_clicks(ev_button_left, ev_state_down, ev_mods_nil, 2);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(pack_list->w.h, 160);

    // 2. Favorite packs via star click & right-click, persist to assets.cfg, filter via fav & selected.
    struct rect pack_vp = ui_scroll_viewport(&pack_list->scroll);
    ev_inject_mouse(make_pos(pack_vp.x + pack_vp.w - ui_gap_md - 4, pack_vp.y + pack_list->row_h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(assets_db_is_favorite_pack(session_assets_db(), str_lit("core_pack")));
    expect_eq(pack_list->entries.v[0].icon.right.id, icon_star);

    ev_inject_mouse(make_pos(pack_vp.x + 24, pack_vp.y + pack_list->row_h * 2 + pack_list->row_h / 2), true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    expect(assets_db_is_favorite_pack(session_assets_db(), str_lit("zeta_pack")));

    locus_cleanup(assets_cfg_free) struct assets_cfg reloaded = {0};
    assets_cfg_init(&reloaded, strbuf_str(&f.root_main));
    require(assets_cfg_load(&reloaded, strbuf_str(&f.cfg_path)));
    expect(assets_cfg_is_favorite_pack(&reloaded, str_lit("core_pack")));
    expect(assets_cfg_is_favorite_pack(&reloaded, str_lit("zeta_pack")));

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_fav");
    require(expect_eq(pack_list->entries.len, 2U));
    expect_str_eq(strbuf_cstr(&pack_list->entries.v[0].str), "Core Pack");
    expect_str_eq(strbuf_cstr(&pack_list->entries.v[1].str), "Zeta Pack");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_fav");
    require(expect_eq(pack_list->entries.len, 3U));

    // 3. Relevant-only tags: select Core Pack -> toggle assets_tags_relevant -> ONLY masonry & wood!
    assets_test_click_list_row(pack_list, 0); // Core Pack
    expect_eq(grid->count, 2U);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_selected");
    require(expect_eq(pack_list->entries.len, 1U));
    expect_str_eq(strbuf_cstr(&pack_list->entries.v[0].str), "Core Pack");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_selected");

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_relevant");
    require(expect_eq(tag_list->entries.len, 2U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "masonry");
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[1].str), "wood");

    // Toggling "masonry" must NOT hide "wood" (relevant tags ignore active tags),
    // and marks the Tags section active + enables the danger clear button.
    struct ui_section *tags_sec = (struct ui_section *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_sec"));
    struct ui_button *tags_clear = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_clear"));
    require_not_null(tags_sec);
    require_not_null(tags_clear);
    expect(!tags_sec->active);
    expect(tags_clear->w.disabled);
    expect_eq(tags_clear->s, &ui_st.button.danger);

    assets_test_click_list_row(tag_list, 0);
    expect_eq(grid->count, 1U);
    expect(tags_sec->active);
    expect(!tags_clear->w.disabled);
    require(expect_eq(tag_list->entries.len, 2U));
    expect_eq(tag_list->entries.v[0].icon.left, icon_check);
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[1].str), "wood");

    // Switching to Kind "Obj" leaves "masonry" with 0 matches while "wood" matches:
    // active "masonry" MUST remain pinned at row 0 (not hidden by relevant_only)
    // so the active filter stays visible and uncheckable in one click.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_obj");
    expect_eq(grid->count, 0U);
    require(expect_eq(tag_list->entries.len, 2U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "masonry");
    expect_eq(tag_list->entries.v[0].icon.left, icon_check);
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[1].str), "wood");
    expect_eq(tag_list->entries.v[1].icon.left, icon_nil);

    // Unchecking pinned "masonry" restores matching Obj assets, drops non-relevant
    // "masonry" from the relevant list, and clears the active section highlight.
    assets_test_click_list_row(tag_list, 0);
    expect_gt(grid->count, 0U);
    expect(!tags_sec->active);
    expect(tags_clear->w.disabled);
    require(expect_eq(tag_list->entries.len, 1U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "wood");

    // Re-select "masonry" via Wall kind and verify Wall narrows relevant tags to "masonry".
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_wall");
    require(expect_eq(tag_list->entries.len, 1U));
    expect_str_eq(strbuf_cstr(&tag_list->entries.v[0].str), "masonry");

    // Reset Kind/Pack/Tag filters, select tag "ambient", toggle assets_packs_relevant -> ONLY Zeta Pack!
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_all");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_clear");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_clear");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_relevant"); // off
    require(expect_eq(tag_list->entries.len, 3U));

    assets_test_click_list_row(tag_list, 0); // ambient
    expect_eq(grid->count, 1U);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_relevant");
    require(expect_eq(pack_list->entries.len, 1U));
    expect_str_eq(strbuf_cstr(&pack_list->entries.v[0].str), "Zeta Pack");

    // Toggling Zeta Pack does NOT hide it from relevant packs.
    assets_test_click_list_row(pack_list, 0);
    require(expect_eq(pack_list->entries.len, 1U));
    expect_eq(pack_list->entries.v[0].icon.left, icon_check);

    panels_test_end();
}

static void assets_test_click_table_hdr(struct test_loc loc, struct ui_table *tbl, size_t col)
{
    test_scope_push(loc, "col=%zu", col);
    struct rect r = ui_table_header_rect(tbl, col);
    require(expect_gt(r.w, 0));
    require(expect_gt(r.h, 0));
    ev_inject_mouse(make_pos(r.x + r.w / 2, r.y + r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    test_scope_pop();
}

static void assets_test_click_table_row(struct test_loc loc, struct ui_table *tbl, size_t row)
{
    test_scope_push(loc, "row=%zu", row);
    struct rect r = ui_table_row_rect(tbl, row);
    require(expect_gt(r.w, 0));
    require(expect_gt(r.h, 0));
    ev_inject_mouse(make_pos(r.x + r.w / 2, r.y + r.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    test_scope_pop();
}

static void t_assets_libs_table_sorting(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    // Add two more roots with distinct paths & kinds:
    // default -> .../main_assets (Object), alpha_root -> .../z_alpha (Wall), zeta_root -> .../a_zeta (Floor).
    locus_cleanup(strbuf_free) struct strbuf r_alpha = {0};
    locus_cleanup(strbuf_free) struct strbuf r_zeta = {0};
    path_join(&r_alpha, make_str_cstr(f.dir.path), str_lit("z_alpha"));
    path_join(&r_zeta, make_str_cstr(f.dir.path), str_lit("a_zeta"));
    require(dir_create_all(strbuf_str(&r_alpha)));
    require(dir_create_all(strbuf_str(&r_zeta)));

    // Add a 10-asset pack ("Beta Pack", author "Zed") and a 2-asset pack ("Omega Pack", author "Amy")
    // alongside Core Pack (3 assets, author "Mapper") and loose default (1 asset, no author) so
    // numeric Assets sort (1, 2, 3, 10) differs from lexicographical ("1", "10", "2", "3").
    locus_cleanup(image_buf_free) struct image_buf png =
            assets_test_encode_png(16, 16, make_rgba(80, 140, 200, 255));
    require(png.data);

    static const char bjson[] =
        "{ \"id\": \"beta_pack\", \"name\": \"Beta Pack\", \"author\": \"Zed\", \"version\": \"1.0\" }";
    char bpaths[10][48];
    struct assets_test_pck_item bitems[11];
    bitems[0] = (struct assets_test_pck_item) { "res://pack.json", bjson, sizeof(bjson) - 1U };
    for (size_t i = 0; i < 10; ++i) {
        snprintf(bpaths[i], sizeof(bpaths[i]), "res://textures/objects/item_%02zu.png", i);
        bitems[i + 1] = (struct assets_test_pck_item) { bpaths[i], png.data, png.len };
    }
    locus_cleanup(strbuf_free) struct strbuf bpath = {0};
    path_join(&bpath, strbuf_str(&f.root_main), str_lit("beta.dungeondraft_pack"));
    assets_test_write_pck(test_loc_here(), strbuf_cstr(&bpath), bitems, array_len(bitems));

    static const char ojson[] =
        "{ \"id\": \"omega_pack\", \"name\": \"Omega Pack\", \"author\": \"Amy\", \"version\": \"1.0\" }";
    const struct assets_test_pck_item oitems[] = {
        { "res://pack.json", ojson, sizeof(ojson) - 1U },
        { "res://textures/objects/o1.png", png.data, png.len },
        { "res://textures/objects/o2.png", png.data, png.len },
    };
    locus_cleanup(strbuf_free) struct strbuf opath = {0};
    path_join(&opath, strbuf_str(&f.root_main), str_lit("omega.dungeondraft_pack"));
    assets_test_write_pck(test_loc_here(), strbuf_cstr(&opath), oitems, array_len(oitems));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&f.cfg_path),
        .cache_dir = strbuf_str(&f.cache_dir),
        .default_root = strbuf_str(&f.root_main),
    });
    require_not_null(db);
    require(assets_db_add_root(db, strbuf_str(&r_alpha), asset_kind_wall));
    require(assets_db_add_root(db, strbuf_str(&r_zeta), asset_kind_floor));
    require(assets_db_scan_sync(db));
    require(assets_db_set_pack_disabled(db, str_lit("omega_pack"), true));
    session_set_assets_db(db);
    chrome_sync_view(chrome_view_assets);
    chrome_show(chrome_view_assets);
    engine_step();

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_libs");
    require(expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("libs_modal")).w, 0));

    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);
    struct ui_table *roots = (struct ui_table *)
        ui_layout_find_id(&mp->layout, str_lit("libs_roots"));
    struct ui_table *packs = (struct ui_table *)
        ui_layout_find_id(&mp->layout, str_lit("libs_packs"));
    struct ui_dropdown *kind_dd = (struct ui_dropdown *)
        ui_layout_find_id(&mp->layout, str_lit("libs_kind"));
    struct ui_input *pack_filter = (struct ui_input *)
        ui_layout_find_id(&mp->layout, str_lit("libs_pack_filter"));
    require_not_null(roots);
    require_not_null(packs);
    require_not_null(kind_dd);
    require_not_null(pack_filter);

    // 1. Roots open sorted by ID asc: a_zeta, default, z_alpha.
    require(expect_eq(roots->rows.len, 3U));
    expect_eq(ui_table_sort_col(roots), 0U);
    expect_eq(ui_table_sort_dir(roots), ui_table_sort_asc);
    expect_str_eq(strbuf_cstr(&roots->rows.v[0].cells[0]), "a_zeta");
    expect_str_eq(strbuf_cstr(&roots->rows.v[1].cells[0]), "default");
    expect_str_eq(strbuf_cstr(&roots->rows.v[2].cells[0]), "z_alpha");

    // Select z_alpha (row 2, Wall) and verify selection survives every sort column!
    assets_test_click_table_row(test_loc_here(), roots, 2U);
    uint64_t sel_root_user = ui_table_selected(roots);
    expect_eq(ui_dropdown_selected(kind_dd), (uint64_t) asset_kind_wall + 1U);

    // ID desc: z_alpha, default, a_zeta.
    assets_test_click_table_hdr(test_loc_here(), roots, 0U);
    expect_eq(ui_table_sort_dir(roots), ui_table_sort_desc);
    expect_str_eq(strbuf_cstr(&roots->rows.v[0].cells[0]), "z_alpha");
    expect_str_eq(strbuf_cstr(&roots->rows.v[1].cells[0]), "default");
    expect_str_eq(strbuf_cstr(&roots->rows.v[2].cells[0]), "a_zeta");
    expect_eq(ui_table_selected(roots), sel_root_user);
    expect_eq(ui_dropdown_selected(kind_dd), (uint64_t) asset_kind_wall + 1U);

    // Path asc: .../a_zeta, .../main_assets (default), .../z_alpha; then desc.
    assets_test_click_table_hdr(test_loc_here(), roots, 1U);
    expect_eq(ui_table_sort_col(roots), 1U);
    expect_eq(ui_table_sort_dir(roots), ui_table_sort_asc);
    expect_str_eq(strbuf_cstr(&roots->rows.v[0].cells[0]), "a_zeta");
    expect_str_eq(strbuf_cstr(&roots->rows.v[1].cells[0]), "default");
    expect_str_eq(strbuf_cstr(&roots->rows.v[2].cells[0]), "z_alpha");
    expect_eq(ui_table_selected(roots), sel_root_user);

    assets_test_click_table_hdr(test_loc_here(), roots, 1U);
    expect_eq(ui_table_sort_dir(roots), ui_table_sort_desc);
    expect_str_eq(strbuf_cstr(&roots->rows.v[0].cells[0]), "z_alpha");
    expect_str_eq(strbuf_cstr(&roots->rows.v[1].cells[0]), "default");
    expect_str_eq(strbuf_cstr(&roots->rows.v[2].cells[0]), "a_zeta");
    expect_eq(ui_table_selected(roots), sel_root_user);

    // Kind asc: Floor (a_zeta), Pack (default), Wall (z_alpha); then desc.
    assets_test_click_table_hdr(test_loc_here(), roots, 2U);
    expect_eq(ui_table_sort_col(roots), 2U);
    expect_eq(ui_table_sort_dir(roots), ui_table_sort_asc);
    expect_str_eq(strbuf_cstr(&roots->rows.v[0].cells[2]), "Floor");
    expect_str_eq(strbuf_cstr(&roots->rows.v[1].cells[2]), "Pack");
    expect_str_eq(strbuf_cstr(&roots->rows.v[2].cells[2]), "Wall");
    expect_eq(ui_table_selected(roots), sel_root_user);

    assets_test_click_table_hdr(test_loc_here(), roots, 2U);
    expect_eq(ui_table_sort_dir(roots), ui_table_sort_desc);
    expect_str_eq(strbuf_cstr(&roots->rows.v[0].cells[2]), "Wall");
    expect_str_eq(strbuf_cstr(&roots->rows.v[1].cells[2]), "Pack");
    expect_str_eq(strbuf_cstr(&roots->rows.v[2].cells[2]), "Floor");
    expect_eq(ui_table_selected(roots), sel_root_user);

    // Selecting default (row 1) selects Pack (asset_kind_nil + 1) in kind_dd.
    assets_test_click_table_row(test_loc_here(), roots, 1U);
    expect_eq(ui_dropdown_selected(kind_dd), (uint64_t) asset_kind_nil + 1U);

    // 2. Packs open sorted by Pack name (col 1) asc with untitled checkbox col 0.
    require(expect_eq(packs->rows.len, 4U));
    expect_str_eq(packs->cols.v[0].title, "");
    expect(packs->cols.v[0].checkbox);
    for (size_t i = 0; i < packs->rows.len; ++i)
        expect_eq(packs->rows.v[i].icon, icon_nil);
    expect_eq(ui_table_sort_col(packs), 1U);
    expect_eq(ui_table_sort_dir(packs), ui_table_sort_asc);
    expect_str_eq(strbuf_cstr(&packs->rows.v[0].cells[1]), "Beta Pack");
    expect_str_eq(strbuf_cstr(&packs->rows.v[1].cells[1]), "Core Pack");
    expect_str_eq(strbuf_cstr(&packs->rows.v[2].cells[1]), "default");
    expect_str_eq(strbuf_cstr(&packs->rows.v[3].cells[1]), "Omega Pack");
    expect(ui_table_checked(packs, 0));
    expect(!ui_table_checked(packs, 3));

    // Select Omega Pack (row 3, Disabled) and verify selection + checked state survive sorts.
    assets_test_click_table_row(test_loc_here(), packs, 3U);
    uint64_t sel_pack_user = ui_table_selected(packs);
    expect(!ui_table_checked(packs, 3));

    // Pack desc (col 1): Omega Pack, default, Core Pack, Beta Pack.
    assets_test_click_table_hdr(test_loc_here(), packs, 1U);
    expect_eq(ui_table_sort_dir(packs), ui_table_sort_desc);
    expect_str_eq(strbuf_cstr(&packs->rows.v[0].cells[1]), "Omega Pack");
    expect_str_eq(strbuf_cstr(&packs->rows.v[1].cells[1]), "default");
    expect_str_eq(strbuf_cstr(&packs->rows.v[2].cells[1]), "Core Pack");
    expect_str_eq(strbuf_cstr(&packs->rows.v[3].cells[1]), "Beta Pack");
    expect_eq(ui_table_selected(packs), sel_pack_user);
    expect(!ui_table_checked(packs, 0));

    // Author asc (col 2): Amy (Omega Pack), Local (default), Mapper (Core Pack), Zed (Beta Pack); then desc.
    assets_test_click_table_hdr(test_loc_here(), packs, 2U);
    expect_eq(ui_table_sort_col(packs), 2U);
    expect_eq(ui_table_sort_dir(packs), ui_table_sort_asc);
    expect_str_eq(strbuf_cstr(&packs->rows.v[0].cells[1]), "Omega Pack");
    expect_str_eq(strbuf_cstr(&packs->rows.v[1].cells[1]), "default");
    expect_str_eq(strbuf_cstr(&packs->rows.v[2].cells[1]), "Core Pack");
    expect_str_eq(strbuf_cstr(&packs->rows.v[3].cells[1]), "Beta Pack");
    expect_eq(ui_table_selected(packs), sel_pack_user);

    assets_test_click_table_hdr(test_loc_here(), packs, 2U);
    expect_eq(ui_table_sort_dir(packs), ui_table_sort_desc);
    expect_str_eq(strbuf_cstr(&packs->rows.v[0].cells[1]), "Beta Pack");
    expect_str_eq(strbuf_cstr(&packs->rows.v[1].cells[1]), "Core Pack");
    expect_str_eq(strbuf_cstr(&packs->rows.v[2].cells[1]), "default");
    expect_str_eq(strbuf_cstr(&packs->rows.v[3].cells[1]), "Omega Pack");
    expect_eq(ui_table_selected(packs), sel_pack_user);

    // Assets numeric asc (col 3): 1 (default), 2 (Omega Pack), 3 (Core Pack), 10 (Beta Pack); then desc!
    assets_test_click_table_hdr(test_loc_here(), packs, 3U);
    expect_eq(ui_table_sort_col(packs), 3U);
    expect_eq(ui_table_sort_dir(packs), ui_table_sort_asc);
    expect_str_eq(strbuf_cstr(&packs->rows.v[0].cells[3]), "1");
    expect_str_eq(strbuf_cstr(&packs->rows.v[1].cells[3]), "2");
    expect_str_eq(strbuf_cstr(&packs->rows.v[2].cells[3]), "3");
    expect_str_eq(strbuf_cstr(&packs->rows.v[3].cells[3]), "10");
    expect_eq(ui_table_selected(packs), sel_pack_user);

    assets_test_click_table_hdr(test_loc_here(), packs, 3U);
    expect_eq(ui_table_sort_dir(packs), ui_table_sort_desc);
    expect_str_eq(strbuf_cstr(&packs->rows.v[0].cells[3]), "10");
    expect_str_eq(strbuf_cstr(&packs->rows.v[1].cells[3]), "3");
    expect_str_eq(strbuf_cstr(&packs->rows.v[2].cells[3]), "2");
    expect_str_eq(strbuf_cstr(&packs->rows.v[3].cells[3]), "1");
    expect_eq(ui_table_selected(packs), sel_pack_user);

    // Enabled/Disabled asc (col 0): Enabled (Beta, Core, default) before Disabled (Omega); then desc.
    assets_test_click_table_hdr(test_loc_here(), packs, 0U);
    expect_eq(ui_table_sort_col(packs), 0U);
    expect_eq(ui_table_sort_dir(packs), ui_table_sort_asc);
    expect(ui_table_checked(packs, 0));
    expect(!ui_table_checked(packs, 3));
    expect_str_eq(strbuf_cstr(&packs->rows.v[3].cells[1]), "Omega Pack");
    expect_eq(ui_table_selected(packs), sel_pack_user);
    expect(str_eq(ui_tooltip_str(), str_lit("Enable or disable pack")));

    assets_test_click_table_hdr(test_loc_here(), packs, 0U);
    expect_eq(ui_table_sort_dir(packs), ui_table_sort_desc);
    expect(!ui_table_checked(packs, 0));
    expect_str_eq(strbuf_cstr(&packs->rows.v[0].cells[1]), "Omega Pack");
    expect(ui_table_checked(packs, 3));
    expect_eq(ui_table_selected(packs), sel_pack_user);

    // 3. Pack filter input filters by name and author live, and clearing restores all 4 rows.
    ui_input_focus(pack_filter);
    assets_test_type_str("amy");
    expect_eq(packs->rows.len, 1U);
    expect_str_eq(strbuf_cstr(&packs->rows.v[0].cells[1]), "Omega Pack");

    panels_test_press_key('a', ev_mods_ctrl);
    assets_test_type_str("beta");
    expect_eq(packs->rows.len, 1U);
    expect_str_eq(strbuf_cstr(&packs->rows.v[0].cells[1]), "Beta Pack");

    panels_test_press_key('a', ev_mods_ctrl);
    panels_test_press_key(ev_key_backspace, ev_mods_nil);
    expect_eq(packs->rows.len, 4U);

    panels_test_end();
}

static void t_assets_ui_state_persistence(void)
{
    panels_test_begin();
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    static const char zjson[] =
        "{ \"id\": \"zeta_pack\", \"name\": \"Zeta Pack\", \"author\": \"Mapper\", \"version\": \"1.0\" }";
    static const char ztags[] =
        "{ \"tags\": { \"Ambient\": [ \"textures/lights/lamp.png\" ] } }";
    locus_cleanup(image_buf_free) struct image_buf png =
            assets_test_encode_png(24, 24, make_rgba(255, 220, 120, 255));
    const struct assets_test_pck_item zitems[] = {
        { "res://pack.json", zjson, sizeof(zjson) - 1U },
        { "res://data/default.dungeondraft_tags", ztags, sizeof(ztags) - 1U },
        { "res://textures/lights/lamp.png", png.data, png.len },
    };
    locus_cleanup(strbuf_free) struct strbuf zpath = {0};
    path_join(&zpath, strbuf_str(&f.root_main), str_lit("zeta.dungeondraft_pack"));
    assets_test_write_pck(test_loc_here(), strbuf_cstr(&zpath), zitems, array_len(zitems));

    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);

    // 1. Type main search, toggle kind, fav_only, color_only, and change fuzzy slider to 90%.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_search");
    assets_test_type_str("oak");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_obj");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_fav");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_color");

    struct ui_slider *fuzzy_sl = (struct ui_slider *)
        ui_layout_find_id(&ap->layout, str_lit("assets_fuzzy"));
    require_not_null(fuzzy_sl);
    expect_eq(ui_slider_i32(fuzzy_sl), 75);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_fuzzy");
    assets_test_type_str("90");
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect_eq(ui_slider_i32(fuzzy_sl), 90);

    // 2. Open Tags, resize via splitter drag (down 40px so both Tags + Packs fit without clamping),
    //    select 2 tags ("ambient", "masonry"), and toggle tags_relevant + tags_fav.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_sec");
    struct ui_list *tag_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_list"));
    require_not_null(tag_list);
    require(expect_eq(tag_list->entries.len, 3U));

    unit init_tag_h = tag_list->w.h;
    struct rect tsp_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_split"));
    struct pos tsp_mid = make_pos(tsp_r.x + tsp_r.w / 2, tsp_r.y + tsp_r.h / 2);
    ev_inject_mouse(tsp_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(tsp_mid.x, tsp_mid.y + 40), true);
    engine_step();
    // While dragging (capture active), new height is NOT yet flushed to assets.cfg.
    expect_eq(assets_db_cfg(session_assets_db())->ui.tags.list_h, 0);
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    unit resized_tag_h = tag_list->w.h;
    expect_eq(resized_tag_h, init_tag_h - 40);
    expect_eq(assets_db_cfg(session_assets_db())->ui.tags.list_h, resized_tag_h);

    assets_test_click_list_row(tag_list, 0); // ambient
    assets_test_click_list_row(tag_list, 1); // masonry
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tag_search");
    assets_test_type_str("mas");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_relevant");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_fav");

    // 3. Open Packs, resize Packs via splitter drag (+24px -> 184px; 120 + 184 <= dual budget),
    //    select Core Pack, toggle packs_selected.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_sec");
    struct ui_list *pack_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_packs_list"));
    require_not_null(pack_list);
    require(expect_eq(pack_list->entries.len, 3U));

    unit init_pack_h = pack_list->w.h;
    struct rect psp_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_packs_split"));
    struct pos psp_mid = make_pos(psp_r.x + psp_r.w / 2, psp_r.y + psp_r.h / 2);
    ev_inject_mouse(psp_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(psp_mid.x, psp_mid.y - 24), true);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    unit resized_pack_h = pack_list->w.h;
    expect_eq(resized_pack_h, init_pack_h + 24);

    assets_test_click_list_row(pack_list, 0); // Core Pack
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_pack_search");
    assets_test_type_str("core");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_selected");
    engine_step();

    // 4. Reload from disk into a fresh assets_db WITHOUT scanning yet -> restored active filters
    //    must survive empty catalog, then remain intact once scan completes!
    struct assets_db *db2 = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&f.cfg_path),
        .cache_dir = strbuf_str(&f.cache_dir),
        .default_root = strbuf_str(&f.root_main),
    });
    require_not_null(db2);
    session_set_assets_db(db2);
    chrome_sync_view(chrome_view_assets);
    engine_step();

    struct ui_input *search_in = (struct ui_input *)
        ui_layout_find_id(&ap->layout, str_lit("assets_search"));
    struct ui_input *tags_search = (struct ui_input *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tag_search"));
    struct ui_input *packs_search = (struct ui_input *)
        ui_layout_find_id(&ap->layout, str_lit("assets_pack_search"));
    struct ui_button *kind_obj = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_kind_obj"));
    struct ui_button *kind_all = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_kind_all"));
    struct ui_button *fav_btn = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_fav"));
    struct ui_button *col_btn = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_color"));
    struct ui_section *tags_sec = (struct ui_section *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_sec"));
    struct ui_section *packs_sec = (struct ui_section *)
        ui_layout_find_id(&ap->layout, str_lit("assets_packs_sec"));
    struct ui_button *tags_rel = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_relevant"));
    struct ui_button *tags_fav = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_fav"));
    struct ui_button *packs_sel = (struct ui_button *)
        ui_layout_find_id(&ap->layout, str_lit("assets_packs_selected"));
    require_not_null(search_in);
    require_not_null(tags_search);
    require_not_null(packs_search);
    require_not_null(kind_obj);
    require_not_null(kind_all);
    require_not_null(fav_btn);
    require_not_null(col_btn);
    require_not_null(tags_sec);
    require_not_null(packs_sec);
    require_not_null(tags_rel);
    require_not_null(tags_fav);
    require_not_null(packs_sel);

    expect_str_eq(strbuf_cstr(&search_in->buf), "oak");
    expect_eq(ui_slider_i32(fuzzy_sl), 90);
    expect_str_eq(strbuf_cstr(&tags_search->buf), "mas");
    expect_str_eq(strbuf_cstr(&packs_search->buf), "core");
    expect(ui_button_checked(kind_obj));
    expect(!ui_button_checked(kind_all));
    expect(ui_button_checked(fav_btn));
    expect(ui_button_checked(col_btn));
    expect(ui_section_open(tags_sec));
    expect(ui_section_open(packs_sec));
    expect_eq(tag_list->w.h, resized_tag_h);
    expect_eq(pack_list->w.h, resized_pack_h);
    expect(ui_button_checked(tags_rel));
    expect(ui_button_checked(tags_fav));
    expect(ui_button_checked(packs_sel));
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (2)");
    expect_str_eq(ui_str_str(&packs_sec->str).str, "Packs (1)");
    require(expect_eq(pack_list->entries.len, 1U));
    expect_str_eq(strbuf_cstr(&pack_list->entries.v[0].str), "Core Pack");
    expect_eq(pack_list->entries.v[0].icon.left, icon_check);

    // 5. Verify startup safety with a truly empty cache dir (no assets.idx yet) -> active tags/packs
    //    must NOT be pruned before scan finishes!
    locus_cleanup(strbuf_free) struct strbuf empty_cache = {0};
    path_join(&empty_cache, make_str_cstr(f.dir.path), str_lit("empty_cache"));
    struct assets_db *db3 = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&f.cfg_path),
        .cache_dir = strbuf_str(&empty_cache),
        .default_root = strbuf_str(&f.root_main),
    });
    require_not_null(db3);
    expect_eq(assets_db_pack_count(db3), 0U);
    session_set_assets_db(db3);
    chrome_sync_view(chrome_view_assets);
    engine_step();
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (2)");
    expect_str_eq(ui_str_str(&packs_sec->str).str, "Packs (1)");

    require(assets_db_scan_sync(db3));
    engine_step();
    expect_str_eq(ui_str_str(&tags_sec->str).str, "Tags (2)");
    expect_str_eq(ui_str_str(&packs_sec->str).str, "Packs (1)");
    require(expect_eq(pack_list->entries.len, 1U));
    expect_str_eq(strbuf_cstr(&pack_list->entries.v[0].str), "Core Pack");

    panels_test_end();
}

static void t_assets_dual_split_small_vp_and_edge_cases(void)
{
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    // 1. 720p viewport: dual-open Tags+Packs rebalances symmetrically without starving Tags.
    panels_test_begin_rect(make_rect(0, 0, 1280, 720));
    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_list *tag_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_tags_list"));
    struct ui_list *pack_list = (struct ui_list *)
        ui_layout_find_id(&ap->layout, str_lit("assets_packs_list"));
    require_not_null(tag_list);
    require_not_null(pack_list);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_sec");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_sec");
    expect_eq(tag_list->w.h, pack_list->w.h);
    expect_gt(tag_list->w.h, 90);
    struct rect grid_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_grid"));
    expect_ge(grid_r.h, 120);

    // Mid-drag hide flushes ui_cfg_dirty even while splitter capture is active.
    struct rect tsp_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_tags_split"));
    struct pos tsp_mid = make_pos(tsp_r.x + tsp_r.w / 2, tsp_r.y + tsp_r.h / 2);
    ev_inject_mouse(tsp_mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_mouse(make_pos(tsp_mid.x, tsp_mid.y - 20), true);
    engine_step();
    expect(ui_capture_any());
    unit dragged_h = tag_list->w.h;
    chrome_hide(chrome_view_assets);
    expect_eq(assets_db_cfg(session_assets_db())->ui.tags.list_h, dragged_h);
    ev_inject_reset();

    // Disabling ALL packs prunes stale active pack filter instead of preserving it.
    chrome_show(chrome_view_assets);
    engine_step();
    struct ui_section *packs_sec = (struct ui_section *)
        ui_layout_find_id(&ap->layout, str_lit("assets_packs_sec"));
    require_not_null(packs_sec);
    require(expect_gt(pack_list->entries.len, 0U));
    assets_test_click_list_row(pack_list, 0);
    expect_str_eq(ui_str_str(&packs_sec->str).str, "Packs (1)");

    size_t n_packs = assets_db_pack_count(session_assets_db());
    for (size_t i = 0; i < n_packs; ++i) {
        struct assets_pack_info pi = {0};
        if (assets_db_pack_at(session_assets_db(), i, &pi))
            (void) assets_db_set_pack_disabled(session_assets_db(), pi.pack_id, true);
    }
    engine_step();
    expect_eq(pack_list->entries.len, 0U);
    expect_str_eq(ui_str_str(&packs_sec->str).str, "Packs");

    for (size_t i = 0; i < n_packs; ++i) {
        struct assets_pack_info pi = {0};
        if (assets_db_pack_at(session_assets_db(), i, &pi))
            (void) assets_db_set_pack_disabled(session_assets_db(), pi.pack_id, false);
    }

    panels_test_end();

    // 2. Small 640x480 viewport (budget < 2*72): dual-open shrinks min_h so grid is NOT crushed!
    panels_test_begin_rect(make_rect(0, 0, 640, 480));
    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_tags_sec");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_sec");
    grid_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_grid"));
    expect_ge(grid_r.h, 120);

    panels_test_end();

    // 3. Tiny <180px width viewport (110x280): hover preview card never overflows viewport.
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f_tiny = {0};
    assets_test_fixture_build(&f_tiny);
    panels_test_begin_rect(make_rect(0, 0, 110, 280));
    chrome_hide(chrome_view_showcase);
    assets_test_inject_fixture(&f_tiny, nullptr);
    assets_db_set_tile_size(session_assets_db(), 48);
    chrome_show(chrome_view_assets);
    engine_step();

    ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);
    ui_tile_grid_set_tile_size(grid, 48);
    engine_step();
    struct rect tile0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect_gt(tile0.w, 0));
    require(expect_gt(tile0.h, 0));
    ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
    engine_step();
    assets_test_sleep_ms(210U);
    engine_step();

    struct rect pop = chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"));
    expect_gt(pop.w, 0);
    expect_gt(pop.h, 0);
    expect_ge(pop.x, 0);
    expect_ge(pop.y, 0);
    expect_le(pop.x + pop.w, 110);
    expect_le(pop.y + pop.h, 280);

    panels_test_end();
}

static void t_assets_libs_cache_section(void)
{
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    panels_test_begin_rect(make_rect(0, 0, 1100, 760));

    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&f.cfg_path),
        .cache_dir = strbuf_str(&f.cache_dir),
        .default_root = strbuf_str(&f.root_main),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);
    chrome_sync_view(chrome_view_assets);
    chrome_show(chrome_view_assets);
    engine_step();

    // Filter out all grid tiles so background tile decoding doesn't race deterministic disk checks.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_search");
    assets_test_type_str("no_such_asset_xyz");
    require(assets_db_thumb_cache_clear(db));

    // Open Libraries modal before any thumbnails exist on disk -> 0 B · 0 files & button disabled.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_libs");
    require(expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("libs_modal")).w, 0));

    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);
    struct ui_label *cache_info = (struct ui_label *)
        ui_layout_find_id(&mp->layout, str_lit("libs_cache_info"));
    struct ui_button *cache_clear = (struct ui_button *)
        ui_layout_find_id(&mp->layout, str_lit("libs_cache_clear"));
    require_not_null(cache_info);
    require_not_null(cache_clear);
    expect_str_eq(strbuf_cstr(ui_str_buf(&cache_info->str)), "0 B \xc2\xb7 0 files");
    expect(cache_clear->w.disabled);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "libs_close");

    // Populate a disk thumbnail via synchronous decode and reopen modal.
    struct assets_query_res qres = {0};
    assets_query(db, (struct assets_query_opts) {0}, &qres);
    require(expect_gt(assets_db_result_count(&qres), 0U));
    asset_id first_id = assets_db_result_id(&qres, 0U);
    assets_query_res_free(&qres);

    locus_cleanup(image_free) struct image thumb = {0};
    require(assets_db_decode_thumb_sync(db, first_id, &thumb));

    struct assets_cache_stats st = assets_db_thumb_cache_stats(db);
    require(expect_eq(st.files, 1U));
    require(expect_gt(st.bytes, 0ULL));

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_libs");
    require(expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("libs_modal")).w, 0));
    expect(!cache_clear->w.disabled);
    expect(str_find(strbuf_str(ui_str_buf(&cache_info->str)), str_lit("1 file")) != SIZE_MAX);

    // Clicking Clear Cache deletes disk thumbnails, resets label, and disables button.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "libs_cache_clear");
    st = assets_db_thumb_cache_stats(db);
    expect_eq(st.files, 0U);
    expect_eq(st.bytes, 0ULL);
    expect_str_eq(strbuf_cstr(ui_str_buf(&cache_info->str)), "0 B \xc2\xb7 0 files");
    expect(cache_clear->w.disabled);

    panels_test_end();
}


static void t_assets_layout_rebalance_and_readd(void)
{
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    // Extra second folder so re-adding an earlier root is NOT the last root in cfg->roots.
    locus_cleanup(strbuf_free) struct strbuf root_third = {0};
    path_join(&root_third, make_str_cstr(f.dir.path), str_lit("third"));
    require(dir_create_all(strbuf_str(&root_third)));

    // Pre-write assets.cfg with oversized dual-open Tags (360px) + Packs (360px).
    {
        struct assets_db *seed = assets_db_alloc((struct assets_db_opts) {
            .cfg_path = strbuf_str(&f.cfg_path),
            .cache_dir = strbuf_str(&f.cache_dir),
            .default_root = strbuf_str(&f.root_main),
        });
        require_not_null(seed);
        require(assets_db_scan_sync(seed));
        locus_cleanup(assets_ui_cfg_free) struct assets_ui_cfg uic = {
            .tags = { .open = true, .list_h = 360 },
            .packs = { .open = true, .list_h = 360 },
        };
        assets_db_set_ui_cfg(seed, &uic);
        assets_db_free(seed);
    }

    // (a) Restoring oversized open Tags+Packs directly onto a small 640x480 viewport's
    //     very first engine_step() rebalances BEFORE ui_panel_render so grid is NOT crushed!
    panels_test_begin_rect(make_rect(0, 0, 640, 480));
    assets_test_inject_fixture(&f, nullptr);
    chrome_show(chrome_view_assets);
    engine_step();

    struct rect grid_r = chrome_elem_rect(chrome_view_assets, str_lit("assets_grid"));
    expect_ge(grid_r.h, 120);

    panels_test_end();

    // (b) Vertically shrinking an open viewport with dual-open sections rebalances on the
    //     EXACT resize frame so assets_grid stays >= 120px without a crushed frame.
    panels_test_begin_rect(make_rect(0, 0, 1280, 900));
    struct assets_db *db = nullptr;
    assets_test_inject_fixture(&f, &db);
    chrome_show(chrome_view_assets);
    engine_step();

    struct rect tall_grid = chrome_elem_rect(chrome_view_assets, str_lit("assets_grid"));
    expect_ge(tall_grid.h, 120);

    engine_test_resize(make_rect(0, 0, 1280, 480));
    engine_step();

    struct rect shrunk_grid = chrome_elem_rect(chrome_view_assets, str_lit("assets_grid"));
    expect_ge(shrunk_grid.h, 120);

    // (c) Re-adding an already-existing root path selects that updated root (not the last root!).
    require(assets_db_add_root(db, strbuf_str(&f.root_extra), asset_kind_object));
    require(assets_db_add_root(db, strbuf_str(&root_third), asset_kind_floor));
    struct str extra_id = assets_db_find_root_by_path(db, strbuf_str(&f.root_extra));
    struct str third_id = assets_db_find_root_by_path(db, strbuf_str(&root_third));
    require(expect_gt(extra_id.len, 0U));
    require(expect_gt(third_id.len, 0U));
    expect(!str_eq(extra_id, third_id));

    // Open Libraries modal, pick kind=Light, and re-add f.root_extra via folder dialog.
    engine_test_resize(make_rect(0, 0, 1280, 800));
    engine_step();
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_libs");
    require(expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("libs_modal")).w, 0));

    struct ui_panel *mp = ui_focus_panel();
    require_not_null(mp);
    struct ui_table *roots = (struct ui_table *)
        ui_layout_find_id(&mp->layout, str_lit("libs_roots"));
    struct ui_dropdown *kind_dd = (struct ui_dropdown *)
        ui_layout_find_id(&mp->layout, str_lit("libs_kind"));
    require_not_null(roots);
    require_not_null(kind_dd);

    // Select root_third first so current selection is NOT extra, and set kind dropdown to Light.
    expect(ui_dropdown_select(kind_dd, (uint64_t) asset_kind_light + 1U));
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "libs_add");
    require(expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("file_dialog")).w, 0));

    struct ui_panel *fdp = ui_focus_panel();
    require_not_null(fdp);
    struct ui_input *path_in = (struct ui_input *)
        ui_layout_find_id(&fdp->layout, str_lit("path"));
    require_not_null(path_in);
    ui_input_focus(path_in);
    panels_test_press_key('a', ev_mods_ctrl);
    assets_test_type_str(strbuf_cstr(&f.root_extra));
    panels_test_press_key(ev_key_return, ev_mods_nil);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "file_dialog.ok");
    expect(assets_test_wait_scan_idle(db));

    // Selected root row must be f.root_extra (NOT root_third, which is the last root!).
    uint64_t sel = ui_table_selected(roots);
    require(expect_gt(sel, 0U));
    const struct assets_cfg *cfg = assets_db_cfg(db);
    require(expect_le(sel, cfg->roots.len));
    expect(str_eq(strbuf_str(&cfg->roots.v[sel - 1U].id), extra_id));
    expect_eq(cfg->roots.v[sel - 1U].default_kind, asset_kind_light);

    panels_test_end();

    // (d) Tiny preview box (<32px) clamps placeholder icon so no pixels overflow outside box.
    panels_test_headless_begin((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    });
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
    });
    require_not_null(rt);

    struct rect tiny_box = make_rect(27, 27, 10, 10);
    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(2);
    ui_widget_render_preview(l, l + 1, (struct ui_preview_render_opts) {
        .box = tiny_box,
        .checker = { .on = false },
        .placeholder = { .icon = icon_assets, .px = 32, .fg = rgba_white() },
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    render_target_free(rt);
    require(!image_is_nil(img));

    size_t inside_lit = 0, outside_lit = 0;
    for (unit y = 0; y < 64; ++y) {
        for (unit x = 0; x < 64; ++x) {
            struct rgba p = img.px[(size_t) y * img.w + (size_t) x];
            bool lit = (p.r > 2 || p.g > 2 || p.b > 2);
            if (!lit) continue;
            if (rect_contains(tiny_box, make_pos(x, y))) inside_lit++;
            else outside_lit++;
        }
    }
    expect_gt(inside_lit, 0U);
    expect_eq(outside_lit, 0U);

    panels_test_headless_end();
}


static void t_assets_round5_regressions(void)
{
    // (a) libs_modal refreshes libs_cache_info & enables libs_cache_clear when a <= 8-thumb
    //     batch completes and resets thumbs_done to 0 within a single assets_db_poll().
    {
        locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
        assets_test_fixture_build(&f);

        panels_test_begin_rect(make_rect(0, 0, 1100, 760));

        struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
            .cfg_path = strbuf_str(&f.cfg_path),
            .cache_dir = strbuf_str(&f.cache_dir),
            .default_root = strbuf_str(&f.root_main),
        });
        require_not_null(db);
        require(assets_db_scan_sync(db));
        session_set_assets_db(db);
    chrome_sync_view(chrome_view_assets);
        chrome_show(chrome_view_assets);
        engine_step();

        // Filter grid to 0 tiles and clear disk cache before opening libs_modal.
        panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_search");
        assets_test_type_str("no_such_asset_xyz");
        require(assets_db_thumb_cache_clear(db));

        panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_libs");
        require(expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("libs_modal")).w, 0));

        struct ui_panel *mp = ui_focus_panel();
        require_not_null(mp);
        struct ui_label *cache_info = (struct ui_label *)
            ui_layout_find_id(&mp->layout, str_lit("libs_cache_info"));
        struct ui_button *cache_clear = (struct ui_button *)
            ui_layout_find_id(&mp->layout, str_lit("libs_cache_clear"));
        require_not_null(cache_info);
        require_not_null(cache_clear);
        expect_str_eq(strbuf_cstr(ui_str_buf(&cache_info->str)), "0 B \xc2\xb7 0 files");
        expect(cache_clear->w.disabled);
        expect_eq(assets_db_progress(db).thumbs.done, 0U);
        uint32_t gen_before = assets_db_progress(db).thumbs.gen;

        // Enqueue a 2-thumb (<= 8) async batch while libs_modal stays open.
        (void) assets_db_thumb_get(db, f.id_wall, 9U);
        (void) assets_db_thumb_get(db, f.id_table, 9U);
        for (int i = 0; i < 500; ++i) {
            if (assets_db_progress(db).thumbs.done >= 2U) break;
            assets_test_sleep_ms(2U);
        }
        require(expect_eq(assets_db_progress(db).thumbs.done, 2U));

        // Drain the <= 8 batch in one poll so thumbs.done resets back to 0 while thumbs.gen bumps.
        (void) assets_db_poll(db);
        struct assets_progress p = assets_db_progress(db);
        expect_eq(p.thumbs.done, 0U);
        expect_eq(p.thumbs.total, 0U);
        expect_gt(p.thumbs.gen, gen_before);

        // Next engine_step() must refresh libs_cache_info and enable libs_cache_clear!
        engine_step();
        expect(!cache_clear->w.disabled);
        expect(str_find(strbuf_str(ui_str_buf(&cache_info->str)), str_lit("2 files")) != SIZE_MAX);

        panels_test_end();
    }

    // (b) Filtering out the hovered tile while shown > 0 immediately dismisses preview_popover.
    {
        panels_test_begin();
        locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
        assets_test_fixture_build(&f);

        struct assets_db *db = nullptr;
        assets_test_inject_fixture(&f, &db);
        chrome_show(chrome_view_assets);
        engine_step();

        struct ui_panel *ap = ui_focus_panel();
        require_not_null(ap);
        struct ui_tile_grid *grid = (struct ui_tile_grid *)
            ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
        require_not_null(grid);
        require(expect_eq(grid->count, 3U));

        // Hover tile 0 (cobble_floor in pack "default") until preview_popover is active.
        struct rect tile0 = ui_tile_grid_tile_rect(grid, 0);
        require(expect_gt(tile0.w, 0));
        ev_inject_mouse(make_pos(tile0.x + tile0.w / 2, tile0.y + tile0.h / 2), true);
        engine_step();
        assets_test_sleep_ms(210U);
        engine_step();
        require(expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("preview_popover")).w, 0));

        // Disable pack "default" while cursor stays parked on tile 0 -> 2 visible assets remain (> 0),
        // hovered tile is filtered out, and preview_popover must dismiss on the exact same frame!
        require(assets_db_set_pack_disabled(db, str_lit("default"), true));
        engine_step();
        expect_eq(grid->count, 2U);
        expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("preview_popover"))));

        panels_test_end();
    }

    // (c) Duplicate pack_id packs produce only one row in assets_packs_list and match both packs.
    {
        panels_test_begin();
        locus_cleanup(test_tmp_dir_close) struct test_tmp_dir dir =
                test_tmp_dir_open("/tmp/locus_chrome_dup_pack_XXXXXX");
        require(dir.ok);

        locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
        locus_cleanup(strbuf_free) struct strbuf cache_dir = {0};
        locus_cleanup(strbuf_free) struct strbuf root_dir = {0};
        path_join(&cfg_path, make_str_cstr(dir.path), str_lit("assets.cfg"));
        path_join(&cache_dir, make_str_cstr(dir.path), str_lit("cache"));
        path_join(&root_dir, make_str_cstr(dir.path), str_lit("assets"));
        require(dir_create_all(strbuf_str(&root_dir)));

        locus_cleanup(image_buf_free) struct image_buf png =
                assets_test_encode_png(24, 24, make_rgba(120, 180, 90, 255));
        require(png.data);

        static const char j1[] =
            "{ \"id\": \"shared_id\", \"name\": \"Shared A\", \"author\": \"Mapper\", \"version\": \"1.0\" }";
        static const char j2[] =
            "{ \"id\": \"shared_id\", \"name\": \"Shared B\", \"author\": \"Mapper\", \"version\": \"1.0\" }";
        const struct assets_test_pck_item i1[] = {
            { "res://pack.json", j1, sizeof(j1) - 1U },
            { "res://textures/objects/obj_a.png", png.data, png.len },
        };
        const struct assets_test_pck_item i2[] = {
            { "res://pack.json", j2, sizeof(j2) - 1U },
            { "res://textures/objects/obj_b.png", png.data, png.len },
        };
        locus_cleanup(strbuf_free) struct strbuf p1 = {0}, p2 = {0};
        path_join(&p1, strbuf_str(&root_dir), str_lit("dup_a.dungeondraft_pack"));
        path_join(&p2, strbuf_str(&root_dir), str_lit("dup_b.dungeondraft_pack"));
        assets_test_write_pck(test_loc_here(), strbuf_cstr(&p1), i1, array_len(i1));
        assets_test_write_pck(test_loc_here(), strbuf_cstr(&p2), i2, array_len(i2));

        struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
            .cfg_path = strbuf_str(&cfg_path),
            .cache_dir = strbuf_str(&cache_dir),
            .default_root = strbuf_str(&root_dir),
        });
        require_not_null(db);
        require(assets_db_scan_sync(db));
        expect_eq(assets_db_pack_count(db), 2U);

        session_set_assets_db(db);
    chrome_sync_view(chrome_view_assets);
        chrome_show(chrome_view_assets);
        engine_step();

        struct ui_panel *ap = ui_focus_panel();
        require_not_null(ap);
        struct ui_tile_grid *grid = (struct ui_tile_grid *)
            ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
        require_not_null(grid);
        expect_eq(grid->count, 2U);

        panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_packs_sec");
        struct ui_list *pack_list = (struct ui_list *)
            ui_layout_find_id(&ap->layout, str_lit("assets_packs_list"));
        require_not_null(pack_list);
        require(expect_eq(pack_list->entries.len, 1U));

        assets_test_click_list_row(pack_list, 0);
        expect_eq(grid->count, 2U);

        panels_test_end();
    }
}

static void t_assets_tool_click_blurs_focus(void)
{
    panels_test_begin();

    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);
    assets_test_inject_fixture(&f, nullptr);

    // Grab Assets panel & grid handles, then switch to Wall tool mode.
    chrome_show(chrome_view_assets);
    engine_step();
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);

    // In Wall tool mode, Assets drawer opens on right slot. Clicking a tile selects it
    // and blurs focus from Assets panel so canvas shortcuts/snap work immediately.
    chrome_workspace_set_tool(session_tool_wall, false);
    engine_step();
    require(expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets));
    require(expect_ge(grid->count, 1U));

    struct rect r0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect(!rect_is_nil(r0)));
    struct pos mid = make_pos(r0.x + r0.w / 2, r0.y + r0.h / 2);

    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    expect_eq(session_selected_asset(), f.id_wall);
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());

    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());

    // Clicking the search box in tool mode still focuses search; clicking the same
    // asset tile again blurs focus back out.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_search");
    expect_eq(ui_focus_panel(), ap);
    expect(ui_focus_is_text_input());

    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_null(ui_focus_panel());
    expect_null(ui_focus_element());

    // Right-click on a tile in tool mode still opens context menu cleanly.
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_right, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_right, ev_state_up, ev_mods_nil);
    engine_step();
    expect_gt(chrome_elem_rect(chrome_view_assets, str_lit("menu")).w, 0);
    panels_test_press_key(ev_key_escape, ev_mods_nil);
    expect(rect_is_nil(chrome_elem_rect(chrome_view_assets, str_lit("menu"))));

    // In Select tool (browse mode), clicking a tile keeps focus on Assets panel.
    chrome_workspace_set_tool(session_tool_select, false);
    chrome_workspace_toggle_assets();
    engine_step();
    require(expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets));
    require(expect_ge(grid->count, 1U));
    struct rect br0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect(!rect_is_nil(br0)));
    struct pos bmid = make_pos(br0.x + br0.w / 2, br0.y + br0.h / 2);

    ev_inject_mouse(bmid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(ui_focus_panel(), ap);
    expect_eq(ui_focus_element(), &grid->w);

    // In live pick mode, single-clicking a tile previews without blurring Assets panel.
    map_id lvl_id = map_active_level_c(session_map())->id;
    chrome_workspace_begin_level_bg_pick(lvl_id);
    engine_step();
    require(expect(session_pick_active()));
    require(expect_ge(grid->count, 1U));
    struct rect pr0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect(!rect_is_nil(pr0)));
    struct pos pmid = make_pos(pr0.x + pr0.w / 2, pr0.y + pr0.h / 2);

    ev_inject_mouse(pmid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect_eq(ui_focus_panel(), ap);
    expect_eq(ui_focus_element(), &grid->w);

    session_pick_cancel();
    panels_test_end();
}

static void t_assets_scatter_palette_pick(void)
{
    panels_test_begin();

    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);
    assets_test_inject_fixture(&f, nullptr);

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    map_id lyr0 = map_level_c(m, lvl0)->active_layer;

    struct map_area area = map_area_default();
    struct map_curve rect = {0};
    require(map_area_shape_rect(make_pt(1, 1), make_pt(5, 5), &rect));
    require(expect_ne(map_area_add_ring(&area, &rect), map_area_ring_nil));
    map_curve_free(&rect);
    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    arr_push(&area.ops, sop);
    area.ops.v[0].layer_id = lyr0;
    map_id aid = session_add_area(lvl0, &area);
    map_area_free(&area);
    require(expect_ne(aid, map_id_nil));
    map_id sop_id = map_area_get_c(m, aid)->ops.v[0].id;

    chrome_show(chrome_view_assets);
    engine_step();
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);

    require(session_pick_begin_scatter_palette(sop_id));
    engine_step();
    require(expect_eq(chrome_slot(chrome_slot_right), chrome_view_assets));

    struct ui_label *sub = (struct ui_label *) ui_layout_find_id(&ap->layout, str_lit("assets_pick_sub"));
    struct ui_button *apply = (struct ui_button *) ui_layout_find_id(&ap->layout, str_lit("assets_pick_apply"));
    struct ui_tile_grid *grid = (struct ui_tile_grid *) ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(sub);
    require_not_null(apply);
    require_not_null(grid);

    expect_str_eq(ui_str_str(&sub->str).str,
            "Click to toggle in palette \xc2\xb7 Enter applies \xc2\xb7 Esc cancels");
    expect(!apply->w.disabled);
    require(expect_ge(grid->count, 1U));

    struct rect r0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect(!rect_is_nil(r0)));
    struct pos mid = make_pos(r0.x + r0.w / 2, r0.y + r0.h / 2);

    // Single click toggles object into palette and renders "In Set" + check badge + picked.
    ev_inject_mouse(mid, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(session_pick_active());
    expect(session_pick_has_asset(f.id_table));

    struct ui_tile tile = {0};
    require(grid->ops->tile_at(grid->ctx, 0, &tile));
    expect(tile.picked);
    expect_str_eq(tile.tag.str, "In Set");
    expect_eq(tile.badges[0].icon, icon_check);

    // Second fast click (double-click) must NOT auto-apply/exit pick mode.
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(session_pick_active());
    expect(!session_pick_has_asset(f.id_table));

    // Toggle back on and click Apply.
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(session_pick_has_asset(f.id_table));

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_pick_apply");
    expect(!session_pick_active());
    expect_eq(map_area_op_get_c(m, sop_id, nullptr)->scatter.palette.len, 1U);

    panels_test_end();
}

static void t_assets_pick_ux_regressions(void)
{
    panels_test_begin();

    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    // Add a second object so scatter keyboard navigation steps across two tiles.
    locus_cleanup(image_buf_free) struct image_buf obj_png =
            assets_test_encode_png(24, 24, make_rgba(80, 160, 200, 255));
    assets_test_write_img(test_loc_here(), strbuf_str(&f.root_main),
            "textures/objects/barrel.png", &obj_png);
    asset_id id_barrel = assets_uri_id(str_lit("fs:default/textures/objects/barrel.png"));

    assets_test_inject_fixture(&f, nullptr);

    struct map *m = session_map();
    map_id lvl0 = m->active_level;
    map_id lyr0 = map_level_c(m, lvl0)->active_layer;

    struct map_area area = map_area_default();
    struct map_curve rect = {0};
    require(map_area_shape_rect(make_pt(1, 1), make_pt(5, 5), &rect));
    require(expect_ne(map_area_add_ring(&area, &rect), map_area_ring_nil));
    map_curve_free(&rect);
    struct map_area_op fop = map_area_op_default(map_area_op_floor);
    fop.layer_id = lyr0;
    map_asset_ref_set(&fop.floor.asset, str_lit("fs:default/textures/terrain/cobble_floor.png"), 128, 128);
    arr_push(&area.ops, fop);
    struct map_area_op sop = map_area_op_default(map_area_op_scatter);
    sop.layer_id = lyr0;
    arr_push(&area.ops, sop);
    map_id aid = session_add_area(lvl0, &area);
    map_area_free(&area);
    require(expect_ne(aid, map_id_nil));
    map_id fop_id = map_area_get_c(m, aid)->ops.v[0].id;
    map_id sop_id = map_area_get_c(m, aid)->ops.v[1].id;

    chrome_show(chrome_view_assets);
    engine_step();
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);

    // 1. Single-kind area_op pick disables incompatible kind buttons (including All),
    //    excludes wrong-kind assets from the grid, and keeps preview/grid selection intact.
    require(session_pick_begin_area_op(fop_id, asset_kind_floor));
    engine_step();
    struct ui_widget *k_all = ui_layout_find_id(&ap->layout, str_lit("assets_kind_all"));
    struct ui_widget *k_floor = ui_layout_find_id(&ap->layout, str_lit("assets_kind_floor"));
    struct ui_widget *k_obj = ui_layout_find_id(&ap->layout, str_lit("assets_kind_obj"));
    struct ui_widget *k_path = ui_layout_find_id(&ap->layout, str_lit("assets_kind_path"));
    require_not_null(k_all);
    require_not_null(k_floor);
    require_not_null(k_obj);
    require_not_null(k_path);
    expect(k_all->disabled);
    expect(!k_floor->disabled);
    expect(k_obj->disabled);
    expect(k_path->disabled);

    // Clicking disabled kind buttons is a no-op; wrong-kind asset stays excluded from grid.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_all");
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_obj");
    expect_eq(grid->ops->index_of(grid->ctx, f.id_table), SIZE_MAX);
    expect_ne(grid->ops->index_of(grid->ctx, f.id_floor), SIZE_MAX);
    expect(!session_pick_preview_asset(f.id_table));
    expect(session_pick_active());
    expect_eq(session_pick_kind(), session_pick_area_op);
    expect_eq(ui_tile_grid_selected(grid), f.id_floor);
    struct session_pick_preview prev = {0};
    expect(session_pick_preview(&prev));
    expect_eq(prev.asset_id, f.id_floor);
    expect_eq(map_area_op_get_c(m, fop_id, nullptr)->floor.asset.asset_id, f.id_floor);
    session_pick_cancel();

    // 1b. When area_op has no initial asset (!prev.has_asset), single-kind path pick
    //     disables All/Object/Floor, excludes wrong-kind tiles, and keeps grid selection at 0.
    struct map_area_op pop_empty = map_area_op_default(map_area_op_path);
    map_id pop_empty_id = session_add_area_op(aid, lyr0, &pop_empty);
    map_area_op_free(&pop_empty);
    require(expect_ne(pop_empty_id, map_id_nil));
    require(session_pick_begin_area_op(pop_empty_id, asset_kind_path));
    engine_step();
    expect(k_all->disabled);
    expect(k_floor->disabled);
    expect(k_obj->disabled);
    expect(!k_path->disabled);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_all");
    expect_eq(grid->ops->index_of(grid->ctx, f.id_table), SIZE_MAX);
    expect(!session_pick_preview_asset(f.id_table));
    expect(session_pick_active());
    expect_eq(ui_tile_grid_selected(grid), 0ULL);
    session_pick_cancel();

    // 2. Scatter palette: click toggles & keeps cursor; arrow keys navigate without toggling;
    //    Space toggles focused tile; overlay blocks Return; Enter applies palette and exits.
    require(session_pick_begin_scatter_palette(sop_id));
    engine_step();
    require(expect_ge(grid->count, 2U));

    struct ui_tile t0 = {0};
    struct ui_tile t1 = {0};
    require(grid->ops->tile_at(grid->ctx, 0, &t0));
    require(grid->ops->tile_at(grid->ctx, 1, &t1));
    asset_id id0 = (asset_id) t0.id;
    asset_id id1 = (asset_id) t1.id;
    expect(id0 != id1 && (id0 == id_barrel || id1 == id_barrel));

    struct rect r0 = ui_tile_grid_tile_rect(grid, 0);
    require(expect(!rect_is_nil(r0)));
    ev_inject_mouse(make_pos(r0.x + r0.w / 2, r0.y + r0.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();

    expect(session_pick_active());
    expect(session_pick_has_asset(id0));
    expect_eq(ui_tile_grid_selected(grid), id0);
    expect_eq(ui_focus_element(), &grid->w);

    panels_test_press_key(ev_key_right, ev_mods_nil);
    expect(session_pick_active());
    expect_eq(ui_tile_grid_selected(grid), id1);
    expect(!session_pick_has_asset(id1));

    panels_test_press_key(ev_key_space, ev_mods_nil);
    expect(session_pick_active());
    expect(session_pick_has_asset(id1));
    expect_eq(ui_tile_grid_selected(grid), id1);

    panels_test_press_key(ev_key_left, ev_mods_nil);
    expect_eq(ui_tile_grid_selected(grid), id0);
    expect(session_pick_has_asset(id0));
    expect(session_pick_has_asset(id1));

    // Opening a blocking popup overlay while grid is focused must block scatter_pick Return!
    static const struct ui_overlay_ops ov_ops = {0};
    struct ui_panel *ov_p = ui_panel_alloc_menu(make_dim(120, 80));
    require_not_null(ov_p);
    require(ui_overlay_push(ui_overlay_popup, &ov_ops, ov_p, ov_p));
    expect(ui_overlay_blocks_panel(ap));
    expect_eq(ui_focus_element(), &grid->w);
    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect(session_pick_active());
    expect_eq(map_area_op_get_c(m, sop_id, nullptr)->scatter.palette.len, 0U);
    ui_overlay_pop(ov_p);
    ui_panel_free(ov_p);

    panels_test_press_key(ev_key_return, ev_mods_nil);
    expect(!session_pick_active());
    expect_eq(map_area_op_get_c(m, sop_id, nullptr)->scatter.palette.len, 2U);

    panels_test_end();
}

static void assets_test_check_kind_btns(
        struct test_loc loc, struct ui_panel *ap, uint32_t enabled_mask, bool all_enabled)
{
    static const struct
    {
        enum asset_kind kind;
        const char *id;
    } btns[] = {
        { asset_kind_nil,    "assets_kind_all"    },
        { asset_kind_object, "assets_kind_obj"    },
        { asset_kind_prefab, "assets_kind_prefab" },
        { asset_kind_floor,  "assets_kind_floor"  },
        { asset_kind_path,   "assets_kind_path"   },
        { asset_kind_wall,   "assets_kind_wall"   },
        { asset_kind_portal, "assets_kind_portal" },
        { asset_kind_light,  "assets_kind_light"  },
    };

    test_scope_push(loc, "mask=0x%x all=%d", enabled_mask, all_enabled);
    for (size_t i = 0; i < array_len(btns); ++i) {
        struct ui_widget *w = ui_layout_find_id(&ap->layout, make_str_cstr(btns[i].id));
        require_not_null(w);
        bool want_enabled = (btns[i].kind == asset_kind_nil)
            ? all_enabled
            : (enabled_mask == 0U || (enabled_mask & asset_kind_bit(btns[i].kind)) != 0U);
        expect_eq_f(w->disabled, (bool) !want_enabled, "btn=%s", btns[i].id);
    }
    test_scope_pop();
}

static void t_assets_kind_mask_and_portal_objects(void)
{
    locus_cleanup(assets_test_fixture_close) struct assets_test_fixture f = {0};
    assets_test_fixture_build(&f);

    locus_cleanup(image_buf_free) struct image_buf png =
            assets_test_encode_png(32, 32, make_rgba(140, 120, 90, 255));
    require(png.data);
    assets_test_write_img(test_loc_here(), strbuf_str(&f.root_main),
            "textures/portals/oak_door.png", &png);
    assets_test_write_img(test_loc_here(), strbuf_str(&f.root_main),
            "textures/paths/dirt_road.png", &png);
    assets_test_write_img(test_loc_here(), strbuf_str(&f.root_main),
            "textures/lights/candle.png", &png);

    locus_cleanup(strbuf_free) struct strbuf prefab_dir = {0};
    path_join(&prefab_dir, make_str_cstr(f.dir.path), str_lit("prefabs"));
    require(dir_create_all(strbuf_str(&prefab_dir)));
    struct map_bundle bundle = {
        .name = strbuf_from(str_lit("Camp Set")),
        .dim = { 2.0, 2.0 },
    };
    struct map_bundle_item bi = {
        .local_id = 1,
        .kind = map_kind_object,
        .object = map_object_default(),
    };
    arr_push(&bundle.items, bi);
    locus_cleanup(image_free) struct image pthumb = image_new(16, 16);
    locus_cleanup(image_buf_free) struct image_buf pwebp = image_encode(
            &pthumb, (struct image_opts) { .format = image_format_webp, .lossless = true });
    require(pwebp.data);
    locus_cleanup(strbuf_free) struct strbuf pfile = {0};
    path_join(&pfile, strbuf_str(&prefab_dir), str_lit("camp_set.prefab"));
    require(map_prefab_save(strbuf_str(&pfile), &bundle, pwebp.data, pwebp.len));
    map_bundle_free(&bundle);

    asset_id id_door = assets_uri_id(str_lit("fs:default/textures/portals/oak_door.png"));
    asset_id id_path = assets_uri_id(str_lit("fs:default/textures/paths/dirt_road.png"));
    asset_id id_light = assets_uri_id(str_lit("fs:default/textures/lights/candle.png"));
    asset_id id_prefab = assets_uri_id(str_lit("prefab:camp_set"));

    panels_test_begin();
    struct assets_db *db = assets_db_alloc((struct assets_db_opts) {
        .cfg_path = strbuf_str(&f.cfg_path),
        .cache_dir = strbuf_str(&f.cache_dir),
        .default_root = strbuf_str(&f.root_main),
        .prefabs_dir = strbuf_str(&prefab_dir),
    });
    require_not_null(db);
    require(assets_db_scan_sync(db));
    session_set_assets_db(db);
    chrome_sync_view(chrome_view_assets);

    chrome_show(chrome_view_assets);
    engine_step();
    struct ui_panel *ap = ui_focus_panel();
    require_not_null(ap);
    struct ui_tile_grid *grid = (struct ui_tile_grid *)
        ui_layout_find_id(&ap->layout, str_lit("assets_grid"));
    require_not_null(grid);

    // 1. Free browse (ctx_nil): all 8 kind buttons enabled; All shows every kind.
    assets_test_check_kind_btns(test_loc_here(), ap, 0U, true);
    expect_ne(grid->ops->index_of(grid->ctx, f.id_table), SIZE_MAX);
    expect_ne(grid->ops->index_of(grid->ctx, id_door), SIZE_MAX);
    expect_ne(grid->ops->index_of(grid->ctx, f.id_wall), SIZE_MAX);
    expect_ne(grid->ops->index_of(grid->ctx, f.id_floor), SIZE_MAX);
    expect_ne(grid->ops->index_of(grid->ctx, id_path), SIZE_MAX);
    expect_ne(grid->ops->index_of(grid->ctx, id_light), SIZE_MAX);
    expect_ne(grid->ops->index_of(grid->ctx, id_prefab), SIZE_MAX);

    // 2. Portal tool: defaults to Portals; All, Object, Portal enabled; other 5 disabled.
    chrome_workspace_set_tool(session_tool_portal, false);
    engine_step();
    uint32_t portal_mask = asset_kind_bit(asset_kind_portal) | asset_kind_bit(asset_kind_object);
    assets_test_check_kind_btns(test_loc_here(), ap, portal_mask, true);
    expect_ne(grid->ops->index_of(grid->ctx, id_door), SIZE_MAX);
    expect_eq(grid->ops->index_of(grid->ctx, f.id_table), SIZE_MAX);

    // Clicking disabled Wall button is a no-op.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_wall");
    expect_ne(grid->ops->index_of(grid->ctx, id_door), SIZE_MAX);
    expect_eq(grid->ops->index_of(grid->ctx, f.id_wall), SIZE_MAX);

    // Clicking Object shows objects; clicking All shows ONLY portals and objects.
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_obj");
    expect_ne(grid->ops->index_of(grid->ctx, f.id_table), SIZE_MAX);
    expect_eq(grid->ops->index_of(grid->ctx, id_door), SIZE_MAX);

    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_all");
    expect_ne(grid->ops->index_of(grid->ctx, id_door), SIZE_MAX);
    expect_ne(grid->ops->index_of(grid->ctx, f.id_table), SIZE_MAX);
    expect_eq(grid->ops->index_of(grid->ctx, f.id_wall), SIZE_MAX);
    expect_eq(grid->ops->index_of(grid->ctx, f.id_floor), SIZE_MAX);
    expect_eq(grid->ops->index_of(grid->ctx, id_prefab), SIZE_MAX);

    // 3. Single-kind Wall tool: only Wall enabled; All and other 6 disabled.
    chrome_workspace_set_tool(session_tool_wall, false);
    engine_step();
    assets_test_check_kind_btns(test_loc_here(), ap, asset_kind_bit(asset_kind_wall), false);
    expect_ne(grid->ops->index_of(grid->ctx, f.id_wall), SIZE_MAX);
    expect_eq(grid->ops->index_of(grid->ctx, id_door), SIZE_MAX);

    // 4. Object tool: All, Object, Prefab enabled; stamp_set pick narrows to Object only;
    //    hiding drawer -> cancelling pick -> re-showing restores Object | Prefab mask cleanly.
    chrome_workspace_set_tool(session_tool_object, false);
    engine_step();
    uint32_t obj_mask = asset_kind_bit(asset_kind_object) | asset_kind_bit(asset_kind_prefab);
    assets_test_check_kind_btns(test_loc_here(), ap, obj_mask, true);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_all");
    expect_ne(grid->ops->index_of(grid->ctx, f.id_table), SIZE_MAX);
    expect_ne(grid->ops->index_of(grid->ctx, id_prefab), SIZE_MAX);
    expect_eq(grid->ops->index_of(grid->ctx, id_door), SIZE_MAX);

    require(session_pick_begin_stamp_set());
    engine_step();
    assets_test_check_kind_btns(test_loc_here(), ap, asset_kind_bit(asset_kind_object), false);
    expect_ne(grid->ops->index_of(grid->ctx, f.id_table), SIZE_MAX);
    expect_eq(grid->ops->index_of(grid->ctx, id_prefab), SIZE_MAX);

    chrome_hide(chrome_view_assets);
    engine_step();
    session_pick_cancel();
    engine_step();
    chrome_show(chrome_view_assets);
    engine_step();
    assets_test_check_kind_btns(test_loc_here(), ap, obj_mask, true);

    // 5. Portal entity pick allows switching to Object and applying an object asset to a portal.
    struct map *m = session_map();
    map_id lyr0 = map_active_level_c(m)->active_layer;
    struct map_portal ptl = map_portal_default();
    ptl.pos = make_pt(4.0, 4.0);
    map_asset_ref_set(&ptl.asset, str_lit("fs:default/textures/portals/oak_door.png"), 32, 32);
    map_id pid = session_add_portal(lyr0, &ptl);
    map_portal_free(&ptl);
    require(expect_ne(pid, map_id_nil));

    require(session_pick_begin_entities(&pid, 1, asset_kind_portal));
    engine_step();
    assets_test_check_kind_btns(test_loc_here(), ap, portal_mask, true);
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_kind_obj");
    size_t tbl_ix = grid->ops->index_of(grid->ctx, f.id_table);
    require(tbl_ix != SIZE_MAX);
    struct rect tr = ui_tile_grid_tile_rect(grid, tbl_ix);
    require(expect(!rect_is_nil(tr)));
    ev_inject_mouse(make_pos(tr.x + tr.w / 2, tr.y + tr.h / 2), true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
    expect(session_pick_can_apply());
    panels_test_click_elem(test_loc_here(), chrome_view_assets, "assets_pick_apply");
    expect(!session_pick_active());
    expect_eq(map_portal_get_c(m, pid)->asset.asset_id, f.id_table);

    panels_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case assets_tests[] = {
    test_case(assets_toggle_and_isolation),
    test_case(assets_search_filters_and_tile_size),
    test_case(assets_hover_preview_debounce_and_clamp),
    test_case(assets_context_menu_tags_and_jump),
    test_case(assets_libraries_modal),
    test_case(assets_headless_render_and_preview),
    test_case(assets_preview_oversized_cap),
    test_case(assets_tags_section_and_pack_search),
    test_case(assets_libs_kind_menu_and_hide),
    test_case(assets_many_catalog_tags_and_custom_tags),
    test_case(assets_packs_relevant_and_dual_open),
    test_case(assets_libs_table_sorting),
    test_case(assets_ui_state_persistence),
    test_case(assets_dual_split_small_vp_and_edge_cases),
    test_case(assets_libs_cache_section),
    test_case(assets_layout_rebalance_and_readd),
    test_case(assets_round5_regressions),
    test_case(assets_tool_click_blurs_focus),
    test_case(assets_scatter_palette_pick),
    test_case(assets_pick_ux_regressions),
    test_case(assets_kind_mask_and_portal_objects),
};
