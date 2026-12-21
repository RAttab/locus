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

static void panels_map_set_save_preset_open(struct panels_map *mp, bool open)
{
    mp->save_preset_open = open;
    ui_node_visible(&mp->ui.panel->layout, mp->node.save_preset, open);
    if (open) {
        ui_input_set_end(&mp->ui.preset.name, "");
        ui_input_focus(&mp->ui.preset.name);
    }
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

static void panels_map_sync_state(struct panels_map *mp, bool force_inputs)
{
    const struct map *m = session_map();
    if (!m) return;
    const struct map_grid *g = &m->grid;

    if (force_inputs) ui_input_set_str(&mp->ui.name, strbuf_str(&m->name));
    else (void) ui_input_sync(&mp->ui.name, strbuf_str(&m->name));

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
}


// -----------------------------------------------------------------------------
// event handlers
// -----------------------------------------------------------------------------

static void panels_map_save_current_as_preset(struct panels_map *mp, const struct map *m)
{
    struct str name = ui_input_str(&mp->ui.preset.name);
    if (!map_valid_name(name)) {
        chrome_log(st_warn, "Preset name required (1..128)");
        return;
    }
    if (map_preset_is_builtin_name(name)) {
        chrome_log(st_warn, "Cannot overwrite built-in preset");
        return;
    }

    enum map_size_mode mode = (fabs(m->grid.cell.in - 1.0) > 1e-6 || m->grid.ppi >= 150U)
        ? map_size_print : map_size_grid;
    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_def_from_grid(name, &m->grid, mode);
    def.paper.unit = mp->grid_form.paper.unit;
    if (!session_upsert_preset(&def)) {
        chrome_log(st_warn, "Unable to save preset");
        return;
    }

    panels_map_set_save_preset_open(mp, false);
    chrome_log(st_info, "Saved preset '%.*s'", str_fmt_n(name, 48));
}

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

    if (ui_button_event(&mp->ui.preset.open))
        panels_map_set_save_preset_open(mp, !mp->save_preset_open);

    if (mp->save_preset_open) {
        enum ui_input_ev pev = ui_input_poll(&mp->ui.preset.name);
        struct str pnm = ui_input_str(&mp->ui.preset.name);
        bool pnm_ok = map_valid_name(pnm) && !map_preset_is_builtin_name(pnm);
        ui_widget_disabled(&mp->ui.preset.save, !pnm_ok);

        if (ui_button_event(&mp->ui.preset.cancel) || (pev & ui_input_ev_cancelled))
            panels_map_set_save_preset_open(mp, false);
        else if ((ui_button_event(&mp->ui.preset.save) || (pev & ui_input_ev_submitted)) && pnm_ok)
            panels_map_save_current_as_preset(mp, m);
    }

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
            panels_map_default_w, panels_map_min_w, panels_map_max_w);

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
    panels_map_set_save_preset_open(mp, false);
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
    panels_map_set_save_preset_open(mp, false);
    ui_scroll_to(&mp->ui.scroll, 0, 0);
}

static void panels_map_sync(void *state, uint32_t)
{
    panels_map_sync_state(state, false);
}

static void panels_map_event(void *state)
{
    struct panels_map *mp = state;
    panels_map_event_map_and_resize(mp);
    panels_map_event_grid(mp);
}
