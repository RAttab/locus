/* map.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void panels_map_free(void *);
static void panels_map_show(void *);
static void panels_map_hide(void *);
static void panels_map_sync(void *, uint32_t dirty);
static void panels_map_event(void *);


// -----------------------------------------------------------------------------
// helpers & sync
// -----------------------------------------------------------------------------

static bool panels_map_grid_dim_ok(const struct map_grid *g)
{
    uint32_t pw = 0, ph = 0;
    return map_grid_valid(g) && map_grid_pixel_dim(g, &pw, &ph);
}

static bool panels_map_read_resize(
        struct panels_map *mp, const struct map_grid *g,
        int32_t *dl_out, int32_t *dt_out, int32_t *dr_out, int32_t *db_out)
{
    int32_t dl = 0, dt = 0, dr = 0, db = 0;
    if (!ui_input_get_i32(&mp->ui.resize.left, &dl) ||
        !ui_input_get_i32(&mp->ui.resize.top, &dt) ||
        !ui_input_get_i32(&mp->ui.resize.right, &dr) ||
        !ui_input_get_i32(&mp->ui.resize.bottom, &db))
    {
        mp->ui.resize.preview.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&mp->ui.resize.preview), "Invalid delta");
        ui_widget_disable(&mp->ui.resize.apply);
        return false;
    }

    int64_t nw = (int64_t) g->w + (int64_t) dl + (int64_t) dr;
    int64_t nh = (int64_t) g->h + (int64_t) dt + (int64_t) db;
    if (nw < 1 || nw > map_grid_max_dim || nh < 1 || nh > map_grid_max_dim) {
        mp->ui.resize.preview.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&mp->ui.resize.preview), "Size must be 1..4096");
        ui_widget_disable(&mp->ui.resize.apply);
        return false;
    }

    struct map_grid test = *g;
    test.w = (uint32_t) nw;
    test.h = (uint32_t) nh;
    uint32_t px_w = 0, px_h = 0;
    if (!map_grid_valid(&test) || !map_grid_pixel_dim(&test, &px_w, &px_h)) {
        double dw = round(((double) test.w * (double) test.ppi) * test.cell.in);
        double dh = round(((double) test.h * (double) test.ppi) * test.cell.in);
        const char *msg = (isfinite(dw) && isfinite(dh) && (dw < 1.0 || dh < 1.0))
            ? "Pixel size < 1"
            : "Pixel size exceeds 32768";
        mp->ui.resize.preview.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&mp->ui.resize.preview), msg);
        ui_widget_disable(&mp->ui.resize.apply);
        return false;
    }

    mp->ui.resize.preview.s = &ui_st.label.mono_sm;
    strbuf_setf(ui_set(&mp->ui.resize.preview),
            "New: %u \xc3\x97 %u (%u \xc3\x97 %u px)", test.w, test.h, px_w, px_h);
    ui_widget_disabled(&mp->ui.resize.apply, !dl && !dt && !dr && !db);

    if (dl_out) *dl_out = dl;
    if (dt_out) *dt_out = dt;
    if (dr_out) *dr_out = dr;
    if (db_out) *db_out = db;
    return true;
}

static void panels_map_reset_deltas(struct panels_map *mp, const struct map_grid *g)
{
    ui_input_set_end(&mp->ui.resize.left, "0");
    ui_input_set_end(&mp->ui.resize.top, "0");
    ui_input_set_end(&mp->ui.resize.right, "0");
    ui_input_set_end(&mp->ui.resize.bottom, "0");
    (void) panels_map_read_resize(mp, g, nullptr, nullptr, nullptr, nullptr);
}

static bool panels_map_colors_eq(
        const struct rgba *a, size_t a_len, const struct rgba *b, size_t b_len)
{
    if (a_len != b_len) return false;
    for (size_t i = 0; i < a_len; ++i) {
        if (!rgba_eq(a[i], b[i])) return false;
    }
    return true;
}

static void panels_map_sync_palette(struct panels_map *mp, const struct map *m)
{
    const struct map_palette *pal = &m->palette;
    const struct map_palette_cfg *cfg = session_palettes();

    ui_dropdown_clear(&mp->ui.palette.preset);
    uint64_t matched_id = 0;

    for (size_t i = 0; i < cfg->user.len; ++i) {
        const struct map_palette *u = &cfg->user.v[i];
        uint64_t id = panels_map_pal_user_base + (uint64_t) i;
        ui_dropdown_add(&mp->ui.palette.preset, (struct ui_dropdown_item) {
            .id = id, .str = strbuf_str(&u->name),
        });
        if (!matched_id && panels_map_colors_eq(
                pal->colors.v, pal->colors.len, u->colors.v, u->colors.len))
        {
            matched_id = id;
        }
    }

    size_t n_builtin = map_palette_preset_count();
    for (size_t i = 0; i < n_builtin; ++i) {
        const struct map_palette_preset *b = map_palette_preset_at(i);
        uint64_t id = panels_map_pal_builtin_base + (uint64_t) b->id;
        ui_dropdown_add(&mp->ui.palette.preset, (struct ui_dropdown_item) {
            .id = id, .str = b->label,
        });
        if (!matched_id && panels_map_colors_eq(
                pal->colors.v, pal->colors.len, b->colors, b->len))
        {
            matched_id = id;
        }
    }

    if (!matched_id) {
        ui_dropdown_add(&mp->ui.palette.preset, (struct ui_dropdown_item) {
            .id = panels_map_pal_custom_id, .text = "Custom",
        });
        matched_id = panels_map_pal_custom_id;
    }
    (void) ui_dropdown_select(&mp->ui.palette.preset, matched_id);

    panels_palette_grid_set(&mp->ui.palette.grid, pal->colors.v, pal->colors.len, mp->palette_ix);
    mp->palette_ix = mp->ui.palette.grid.selected;
    if (pal->colors.len > 0 && !ui_color_is_open(&mp->ui.palette.color))
        ui_color_set(&mp->ui.palette.color, pal->colors.v[mp->palette_ix]);

    ui_widget_disabled(&mp->ui.palette.add, pal->colors.len >= map_palette_max_colors);
    ui_widget_disabled(&mp->ui.palette.del, pal->colors.len == 0);
    ui_widget_disabled(&mp->ui.palette.pull, pal->colors.len >= map_palette_max_colors);
}

static void panels_map_sync_state(struct panels_map *mp, bool force_inputs)
{
    const struct map *m = session_map();
    if (!m) return;
    const struct map_grid *g = &m->grid;

    if (force_inputs) ui_input_set_str(&mp->ui.name, strbuf_str(&m->name));
    else (void) ui_input_sync(&mp->ui.name, strbuf_str(&m->name));
    ui_checkbox_set_checked(&mp->ui.portable, session_is_portable());

    enum map_paper_unit phys_u = map_unit_system_paper_unit(session_unit_system());
    bool unit_changed = (mp->grid_form.paper.unit != phys_u);
    panels_grid_form_set_phys_unit(&mp->grid_form, phys_u);

    panels_grid_form_fmt_summary(g, map_size_print, phys_u, ui_set(&mp->ui.summary));
    (void) panels_map_read_resize(mp, g, nullptr, nullptr, nullptr, nullptr);
    panels_grid_form_sync_grid(&mp->grid_form, g, force_inputs || unit_changed);

    (void) ui_dropdown_select(&mp->ui.grid.line_style, (uint64_t) g->line + 1U);
    ui_checkbox_set_checked(&mp->ui.grid.visible, g->visible);
    if (!ui_color_is_open(&mp->ui.grid.color))
        ui_color_set(&mp->ui.grid.color, g->color);

    (void) ui_dropdown_select(&mp->ui.grid.snap_div, (uint64_t) g->snap.div);
    ui_checkbox_set_checked(&mp->ui.grid.hex.center, (g->snap.hex & map_hex_snap_center) != 0);
    ui_checkbox_set_checked(&mp->ui.grid.hex.vertex, (g->snap.hex & map_hex_snap_vertex) != 0);
    ui_checkbox_set_checked(&mp->ui.grid.hex.edge,   (g->snap.hex & map_hex_snap_edge) != 0);

    bool is_sq = (g->kind == map_grid_square);
    ui_node_visible(&mp->ui.panel->layout, mp->node.snap_sq, is_sq);
    ui_node_visible(&mp->ui.panel->layout, mp->node.snap_hex, !is_sq);

    panels_map_sync_palette(mp, m);
}


// -----------------------------------------------------------------------------
// event handlers
// -----------------------------------------------------------------------------

static void panels_map_event_map_and_resize(struct panels_map *mp)
{
    const struct map *m = session_map();
    if (!m) return;

    enum ui_input_ev nev = ui_input_poll(&mp->ui.name);
    if (nev & (ui_input_ev_submitted | ui_input_ev_blurred)) {
        (void) session_set_map_name(ui_input_str(&mp->ui.name));
        ui_input_set_end_str(&mp->ui.name, strbuf_str(&m->name));
    }
    else if (nev & ui_input_ev_cancelled) {
        ui_input_set_end_str(&mp->ui.name, strbuf_str(&m->name));
    }

    if (ui_checkbox_event(&mp->ui.portable))
        session_set_portable(ui_checkbox_checked(&mp->ui.portable));

    bool sub_delta = false;
    sub_delta |= ui_input_event(&mp->ui.resize.left);
    sub_delta |= ui_input_event(&mp->ui.resize.top);
    sub_delta |= ui_input_event(&mp->ui.resize.right);
    sub_delta |= ui_input_event(&mp->ui.resize.bottom);

    if (ui_button_event(&mp->ui.resize.reset)) {
        panels_map_reset_deltas(mp, &m->grid);
        return;
    }

    int32_t dl = 0, dt = 0, dr = 0, db = 0;
    bool ok = panels_map_read_resize(mp, &m->grid, &dl, &dt, &dr, &db);
    if ((ui_button_event(&mp->ui.resize.apply) || sub_delta) && ok && (dl || dt || dr || db)) {
        if (session_resize_map(dl, dt, dr, db))
            panels_map_reset_deltas(mp, &m->grid);
    }
}

static void panels_map_event_grid_form(struct panels_map *mp, const struct map *m)
{
    struct panels_grid_form *gf = &mp->grid_form;
    uint32_t fev = panels_grid_form_event(gf);
    uint32_t revert_mask = 0;

    if (fev & panels_grid_ev_kind) {
        uint64_t id = ui_dropdown_selected(&gf->ui.kind);
        if (id > 0 && id <= map_grid_kind_len) {
            struct map_grid g = m->grid;
            g.kind = (enum map_grid_kind) (id - 1U);
            (void) session_set_grid_props(&g, 0);
        }
    }
    if (fev & panels_grid_ev_unit) {
        uint64_t id = ui_dropdown_selected(&gf->ui.unit);
        if (id > 0 && id <= map_unit_len) {
            struct map_grid g = m->grid;
            g.unit = (enum map_unit) (id - 1U);
            double scale = 0.0;
            if (ui_input_get_f64(&gf->ui.cell.scale, &scale) && f64_is_pos(scale))
                g.cell.scale = scale;
            (void) session_set_grid_props(&g, 0);
        }
    }
    if (fev & panels_grid_ev_scale) {
        double scale = 0.0;
        if (ui_input_get_f64(&gf->ui.cell.scale, &scale) && f64_is_pos(scale)) {
            struct map_grid g = m->grid;
            g.cell.scale = scale;
            (void) session_set_grid_props(&g, panels_map_ckey_scale);
        }
    }
    if (fev & panels_grid_ev_cell_in) {
        double cin = 0.0;
        bool committed = false;
        if (panels_grid_form_get_cell_in(gf, &cin)) {
            struct map_grid test = m->grid;
            test.cell.in = cin;
            if (panels_map_grid_dim_ok(&test)) {
                if (fev & panels_grid_ev_discrete) session_coalesce_break();
                (void) session_set_grid_props(
                        &test, (fev & panels_grid_ev_discrete) ? 0 : panels_map_ckey_cell_in);
                committed = true;
            }
        }
        if (!committed && (fev & panels_grid_ev_discrete))
            revert_mask |= panels_grid_ev_cell_in;
    }
    if (fev & panels_grid_ev_ppi) {
        uint32_t ppi = 0;
        bool committed = false;
        if (ui_input_get_u32(&gf->ui.ppi.input, &ppi) &&
            ppi >= map_grid_min_ppi && ppi <= map_grid_max_ppi)
        {
            struct map_grid test = m->grid;
            test.ppi = ppi;
            if (panels_map_grid_dim_ok(&test)) {
                if (fev & panels_grid_ev_discrete) session_coalesce_break();
                (void) session_set_grid_props(
                        &test, (fev & panels_grid_ev_discrete) ? 0 : panels_map_ckey_ppi);
                committed = true;
            }
        }
        if (!committed && (fev & panels_grid_ev_discrete))
            revert_mask |= panels_grid_ev_ppi;
    }

    if (fev & panels_grid_ev_break_coal) session_coalesce_break();
    if (fev & panels_grid_ev_blur_scale) revert_mask |= panels_grid_ev_scale;
    if (fev & panels_grid_ev_blur_in)    revert_mask |= panels_grid_ev_cell_in;
    if (fev & panels_grid_ev_blur_ppi)   revert_mask |= panels_grid_ev_ppi;
    if (revert_mask) panels_grid_form_revert(gf, &m->grid, revert_mask);
}

static void panels_map_event_display(struct panels_map *mp, const struct map *m)
{
    struct map_grid g = m->grid;
    if (ui_dropdown_event(&mp->ui.grid.line_style)) {
        uint64_t id = ui_dropdown_selected(&mp->ui.grid.line_style);
        if (id > 0 && id <= map_grid_line_len) {
            g.line = (enum map_grid_line) (id - 1U);
            (void) session_set_grid_props(&g, 0);
        }
    }
    if (ui_checkbox_event(&mp->ui.grid.visible)) {
        g = m->grid;
        g.visible = ui_checkbox_checked(&mp->ui.grid.visible);
        (void) session_set_grid_props(&g, 0);
    }

    enum ui_color_ev cev = ui_color_poll(&mp->ui.grid.color);
    if (cev & ui_color_ev_changed) {
        g = m->grid;
        g.color = ui_color_value(&mp->ui.grid.color);
        (void) session_set_grid_props(&g, panels_map_ckey_color);
    }
    if (cev & ui_color_ev_done) session_coalesce_break();

    if (ui_dropdown_event(&mp->ui.grid.snap_div)) {
        uint64_t id = ui_dropdown_selected(&mp->ui.grid.snap_div);
        if (id == map_snap_full || id == map_snap_half || id == map_snap_quarter) {
            g = m->grid;
            g.snap.div = (enum map_snap_div) id;
            (void) session_set_grid_props(&g, 0);
        }
    }

    bool hex_changed = false;
    hex_changed |= ui_checkbox_event(&mp->ui.grid.hex.center);
    hex_changed |= ui_checkbox_event(&mp->ui.grid.hex.vertex);
    hex_changed |= ui_checkbox_event(&mp->ui.grid.hex.edge);
    if (hex_changed) {
        enum map_hex_snap snap = map_hex_snap_nil;
        if (ui_checkbox_checked(&mp->ui.grid.hex.center)) snap |= map_hex_snap_center;
        if (ui_checkbox_checked(&mp->ui.grid.hex.vertex)) snap |= map_hex_snap_vertex;
        if (ui_checkbox_checked(&mp->ui.grid.hex.edge))   snap |= map_hex_snap_edge;
        g = m->grid;
        g.snap.hex = snap;
        (void) session_set_grid_props(&g, 0);
    }
}

static void panels_map_event_palette(struct panels_map *mp)
{
    const struct map *m = session_map();
    if (!m) return;

    if (ui_button_event(&mp->ui.palette.manage)) {
        chrome_show_arg(chrome_view_prefs, chrome_prefs_tab_palettes);
        return;
    }

    if (ui_dropdown_event(&mp->ui.palette.preset)) {
        uint64_t id = ui_dropdown_selected(&mp->ui.palette.preset);
        locus_cleanup(map_palette_free) struct map_palette next = {0};
        bool ok = false;
        if (id >= panels_map_pal_user_base) {
            size_t ix = (size_t) (id - panels_map_pal_user_base);
            const struct map_palette_cfg *cfg = session_palettes();
            if (ix < cfg->user.len) {
                next = map_palette_clone(&cfg->user.v[ix]);
                ok = true;
            }
        }
        else if (id > panels_map_pal_builtin_base &&
                 id < panels_map_pal_builtin_base + map_palette_preset_len)
        {
            next = map_palette_from_builtin(
                    (enum map_palette_preset_id) (id - panels_map_pal_builtin_base));
            ok = true;
        }
        if (ok) {
            mp->palette_ix = 0;
            (void) session_set_map_palette(&next, str_lit("Switch Palette"));
        }
        return;
    }

    if (panels_palette_grid_event(&mp->ui.palette.grid)) {
        mp->palette_ix = mp->ui.palette.grid.selected;
        if (mp->palette_ix < m->palette.colors.len)
            ui_color_set(&mp->ui.palette.color, m->palette.colors.v[mp->palette_ix]);
    }

    enum ui_color_ev cev = ui_color_poll(&mp->ui.palette.color);
    if ((cev & ui_color_ev_done) && mp->palette_ix < m->palette.colors.len) {
        struct rgba col = ui_color_value(&mp->ui.palette.color);
        if (!rgba_eq(m->palette.colors.v[mp->palette_ix], col)) {
            locus_cleanup(map_palette_free) struct map_palette next =
                map_palette_clone(&m->palette);
            strbuf_clear(&next.name);
            next.colors.v[mp->palette_ix] = col;
            (void) session_set_map_palette(&next, str_lit("Edit Palette Color"));
        }
    }

    if (ui_button_event(&mp->ui.palette.add) &&
        m->palette.colors.len < map_palette_max_colors)
    {
        locus_cleanup(map_palette_free) struct map_palette next =
            map_palette_clone(&m->palette);
        strbuf_clear(&next.name);
        arr_push(&next.colors, ui_color_value(&mp->ui.palette.color));
        mp->palette_ix = next.colors.len - 1;
        (void) session_set_map_palette(&next, str_lit("Add Palette Color"));
        return;
    }

    if (ui_button_event(&mp->ui.palette.del) &&
        m->palette.colors.len > 0 && mp->palette_ix < m->palette.colors.len)
    {
        locus_cleanup(map_palette_free) struct map_palette next =
            map_palette_clone(&m->palette);
        strbuf_clear(&next.name);
        arr_erase(&next.colors, mp->palette_ix);
        if (next.colors.len > 0 && mp->palette_ix >= next.colors.len)
            mp->palette_ix = next.colors.len - 1;
        else if (next.colors.len == 0)
            mp->palette_ix = 0;
        (void) session_set_map_palette(&next, str_lit("Remove Palette Color"));
        return;
    }

    if (ui_button_event(&mp->ui.palette.pull) &&
        m->palette.colors.len < map_palette_max_colors)
    {
        locus_cleanup(map_palette_free) struct map_palette next =
            map_palette_clone(&m->palette);
        size_t added = map_collect_used_colors(m, map_palette_max_colors, &next.colors);
        if (added > 0) {
            strbuf_clear(&next.name);
            (void) session_set_map_palette(&next, str_lit("Pull Map Colors"));
            chrome_log(st_info, "Added %zu color%s from map to palette",
                    added, added == 1 ? "" : "s");
        }
        else {
            chrome_log(st_info, "All map colors are already in the palette");
        }
    }
}

static void panels_map_event_grid(struct panels_map *mp)
{
    const struct map *m = session_map();
    if (!m) return;
    panels_map_event_grid_form(mp, m);
    panels_map_event_display(mp, m);
}


// -----------------------------------------------------------------------------
// lifecycle
// -----------------------------------------------------------------------------

static void panels_map_init(struct chrome_view_state *state)
{
    struct ui_panel *panel = chrome_drawer_alloc(
            "Map & Grid", ui_panel_edge_right,
            panels_st.map.drawer.w, panels_st.map.drawer.min_w, panels_st.map.drawer.max_w);

    struct panels_map *mp = mem_alloc_t(mp);
    panels_map_init_widgets(mp, panel);
    panels_map_build_layout(mp);
    panels_map_sync_state(mp, true);

    *state = (struct chrome_view_state) {
        .state = mp,
        .view = chrome_view_map,
        .slots = chrome_slot_left,
        .topics = session_topic_map_meta | session_topic_presets,
        .panel = panel,
        .fn = {
            .free = panels_map_free,
            .show = panels_map_show,
            .hide = panels_map_hide,
            .sync = panels_map_sync,
            .event = panels_map_event,
        },
    };
}

static void panels_map_free(void *state)
{
    struct panels_map *mp = state;
    ui_panel_free(mp->ui.panel);
    mem_free(mp);
}

static void panels_map_show(void *state)
{
    struct panels_map *mp = state;
    panels_map_sync_state(mp, true);
}

static void panels_map_hide(void *state)
{
    struct panels_map *mp = state;
    if (ui_focus_element() == &mp->ui.name.w || mp->ui.name.was_focused) {
        if (session_map())
            (void) session_set_map_name(ui_input_str(&mp->ui.name));
        ui_widget_deactivate(&mp->ui.name.w);
    }
    session_coalesce_break();
    ui_scroll_to(&mp->ui.scroll, 0, 0);
}

static void panels_map_sync(void *state, uint32_t)
{
    panels_map_sync_state(state, false);
}

static void panels_map_event(void *state)
{
    struct panels_map *mp = state;
    (void) ui_section_event(&mp->ui.sec.grid);
    (void) ui_section_event(&mp->ui.sec.display);
    (void) ui_section_event(&mp->ui.sec.resize);
    (void) ui_section_event(&mp->ui.sec.palette);
    panels_map_event_map_and_resize(mp);
    panels_map_event_grid(mp);
    panels_map_event_palette(mp);
}
