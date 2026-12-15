/* map.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_map_free(void *);
static void ux_map_show(void *);
static void ux_map_hide(void *);
static void ux_map_event(void *);
static void ux_map_layout(void *, struct rect area);
static struct rect ux_map_elem(void *, struct str elem);
static void ux_map_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// helpers & sync
// -----------------------------------------------------------------------------

static bool ux_map_owns_menu(const struct ux_map *mp)
{
    return ui_menu_is_open(&mp->ui.grid_kind)
        || ui_menu_is_open(&mp->ui.unit)
        || ui_menu_is_open(&mp->ui.line_style)
        || ui_menu_is_open(&mp->ui.snap_div);
}

static bool ux_map_parse_i32(struct ui_input *in, int32_t *out)
{
    struct str s = ui_input_str(in);
    if (s.len > 1 && s.str[0] == '+') {
        if (s.str[1] < '0' || s.str[1] > '9') return false;
        s = str_drop_head(s, 1);
    }

    int64_t val = 0;
    if (!str_parse_i64(s, &val) || val < INT32_MIN || val > INT32_MAX) return false;
    *out = (int32_t) val;
    return true;
}

static bool ux_map_grid_dim_ok(const struct map_grid *g)
{
    uint32_t pw = 0, ph = 0;
    return map_grid_valid(g) && map_grid_pixel_dim(g, &pw, &ph);
}

static bool ux_map_read_resize(
        struct ux_map *mp, const struct map_grid *g,
        int32_t *dl_out, int32_t *dt_out, int32_t *dr_out, int32_t *db_out)
{
    int32_t dl = 0, dt = 0, dr = 0, db = 0;
    if (!ux_map_parse_i32(&mp->ui.d_left, &dl) ||
        !ux_map_parse_i32(&mp->ui.d_top, &dt) ||
        !ux_map_parse_i32(&mp->ui.d_right, &dr) ||
        !ux_map_parse_i32(&mp->ui.d_bottom, &db))
    {
        mp->ui.resize_preview.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&mp->ui.resize_preview), "Invalid delta");
        ui_widget_disable(&mp->ui.resize_apply);
        return false;
    }

    int64_t nw = (int64_t) g->w + (int64_t) dl + (int64_t) dr;
    int64_t nh = (int64_t) g->h + (int64_t) dt + (int64_t) db;
    if (nw < 1 || nw > map_grid_max_dim || nh < 1 || nh > map_grid_max_dim) {
        mp->ui.resize_preview.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&mp->ui.resize_preview), "Size must be 1..4096");
        ui_widget_disable(&mp->ui.resize_apply);
        return false;
    }

    struct map_grid test = *g;
    test.w = (uint32_t) nw;
    test.h = (uint32_t) nh;
    uint32_t px_w = 0, px_h = 0;
    if (!map_grid_valid(&test) || !map_grid_pixel_dim(&test, &px_w, &px_h)) {
        double dw = round(((double) test.w * (double) test.ppi) * test.cell_in);
        double dh = round(((double) test.h * (double) test.ppi) * test.cell_in);
        const char *msg = (isfinite(dw) && isfinite(dh) && (dw < 1.0 || dh < 1.0))
            ? "Pixel size < 1"
            : "Pixel size exceeds 32768";
        mp->ui.resize_preview.s = &ui_st.label.error;
        strbuf_set_cstr(ui_set(&mp->ui.resize_preview), msg);
        ui_widget_disable(&mp->ui.resize_apply);
        return false;
    }

    mp->ui.resize_preview.s = &ui_st.label.mono_sm;
    strbuf_setf(ui_set(&mp->ui.resize_preview),
            "New: %u \xc3\x97 %u (%u \xc3\x97 %u px)", test.w, test.h, px_w, px_h);
    ui_widget_disabled(&mp->ui.resize_apply, !dl && !dt && !dr && !db);

    if (dl_out) *dl_out = dl;
    if (dt_out) *dt_out = dt;
    if (dr_out) *dr_out = dr;
    if (db_out) *db_out = db;
    return true;
}

static void ux_map_reset_deltas(struct ux_map *mp, const struct map_grid *g)
{
    ui_input_set_end(&mp->ui.d_left, "0");
    ui_input_set_end(&mp->ui.d_top, "0");
    ui_input_set_end(&mp->ui.d_right, "0");
    ui_input_set_end(&mp->ui.d_bottom, "0");
    (void) ux_map_read_resize(mp, g, nullptr, nullptr, nullptr, nullptr);
}

static void ux_map_sync_cell_in_btns(struct ux_map *mp, double cell_in)
{
    ui_button_set_checked(&mp->ui.cell_in_1, fabs(cell_in - 1.0) < 1e-6);
    ui_button_set_checked(&mp->ui.cell_in_half, fabs(cell_in - 0.5) < 1e-6);
}

static void ux_map_sync(struct ux_map *mp, bool force_inputs)
{
    const struct map *m = ux_editor_map();
    if (!m) return;
    const struct map_grid *g = &m->grid;

    if (force_inputs || ui_focus_element() != &mp->ui.name.w)
        ui_input_set_end_str(&mp->ui.name, strbuf_str(&m->name));

    uint32_t px_w = 0, px_h = 0;
    if (map_grid_pixel_dim(g, &px_w, &px_h)) {
        strbuf_setf(ui_set(&mp->ui.summary),
                "%u \xc3\x97 %u \xc2\xb7 %u \xc3\x97 %u px", g->w, g->h, px_w, px_h);
    }
    else {
        strbuf_setf(ui_set(&mp->ui.summary), "%u \xc3\x97 %u", g->w, g->h);
    }

    (void) ux_map_read_resize(mp, g, nullptr, nullptr, nullptr, nullptr);

    (void) ui_dropdown_select(&mp->ui.grid_kind, (uint64_t) g->kind + 1U);
    if (force_inputs || ui_focus_element() != &mp->ui.ppi.w) {
        ui_input_setf(&mp->ui.ppi, "%u", g->ppi);
        strbuf_set(&mp->last_ppi, ui_input_str(&mp->ui.ppi));
    }
    if (force_inputs || ui_focus_element() != &mp->ui.cell_scale.w) {
        ui_input_setf(&mp->ui.cell_scale, "%.9g", g->cell_scale);
        strbuf_set(&mp->last_scale, ui_input_str(&mp->ui.cell_scale));
    }
    (void) ui_dropdown_select(&mp->ui.unit, (uint64_t) g->unit + 1U);

    if (force_inputs || ui_focus_element() != &mp->ui.cell_in.w) {
        ui_input_setf(&mp->ui.cell_in, "%.9g", g->cell_in);
        strbuf_set(&mp->last_cell_in, ui_input_str(&mp->ui.cell_in));
    }
    ux_map_sync_cell_in_btns(mp, g->cell_in);

    (void) ui_dropdown_select(&mp->ui.line_style, (uint64_t) g->line + 1U);
    ui_checkbox_set_checked(&mp->ui.grid_visible, g->visible);
    if (!ui_color_is_open(&mp->ui.grid_color))
        ui_color_set(&mp->ui.grid_color, g->color);

    (void) ui_dropdown_select(&mp->ui.snap_div, (uint64_t) g->snap_div);
    ui_checkbox_set_checked(&mp->ui.hex_center, (g->hex_snap & map_hex_snap_center) != 0);
    ui_checkbox_set_checked(&mp->ui.hex_vertex, (g->hex_snap & map_hex_snap_vertex) != 0);
    ui_checkbox_set_checked(&mp->ui.hex_edge,   (g->hex_snap & map_hex_snap_edge) != 0);

    bool is_sq = (g->kind == map_grid_square);
    ui_node_visible(&mp->ui.panel->layout, mp->node_snap_sq, is_sq);
    ui_node_visible(&mp->ui.panel->layout, mp->node_snap_hex, !is_sq);

    mp->last_map_gen = ux_editor_map_gen();
}


// -----------------------------------------------------------------------------
// event handlers
// -----------------------------------------------------------------------------

static void ux_map_commit_name(struct ux_map *mp)
{
    const struct map *m = ux_editor_map();
    if (!m) return;

    struct str trimmed = ui_input_str(&mp->ui.name);
    if (ux_editor_set_map_name(trimmed)) mp->self_commit = true;
    ui_input_set_end_str(&mp->ui.name, strbuf_str(&m->name));
}

static void ux_map_event_map_and_resize(struct ux_map *mp)
{
    const struct map *m = ux_editor_map();
    if (!m) return;

    bool sub_name = ui_input_event(&mp->ui.name);
    bool foc_name = (ui_focus_element() == &mp->ui.name.w);
    if (sub_name || (mp->prev_foc_name && !foc_name))
        ux_map_commit_name(mp);
    mp->prev_foc_name = foc_name;

    bool sub_delta = false;
    sub_delta |= ui_input_event(&mp->ui.d_left);
    sub_delta |= ui_input_event(&mp->ui.d_top);
    sub_delta |= ui_input_event(&mp->ui.d_right);
    sub_delta |= ui_input_event(&mp->ui.d_bottom);

    if (ui_button_event(&mp->ui.resize_reset)) {
        ux_map_reset_deltas(mp, &m->grid);
        return;
    }

    int32_t dl = 0, dt = 0, dr = 0, db = 0;
    bool ok = ux_map_read_resize(mp, &m->grid, &dl, &dt, &dr, &db);
    if ((ui_button_event(&mp->ui.resize_apply) || sub_delta) && ok && (dl || dt || dr || db)) {
        if (ux_editor_resize_map(dl, dt, dr, db)) {
            mp->self_commit = true;
            ux_map_reset_deltas(mp, &m->grid);
        }
    }
}

static void ux_map_commit_grid(
        struct ux_map *mp, const struct map_grid *g, uint64_t coalesce_key)
{
    if (!ux_editor_set_grid_props(g, coalesce_key)) return;
    mp->self_commit = true;
    if (coalesce_key && (ui_capture_any() || ui_color_is_open(&mp->ui.grid_color)))
        mp->was_capturing = true;
}

static bool ux_map_apply_cell_in_preset(
        struct ux_map *mp, const struct map *m, struct map_grid *g, double val)
{
    struct map_grid test = *g;
    test.cell_in = val;
    if (!ux_map_grid_dim_ok(&test)) {
        ux_map_sync_cell_in_btns(mp, m->grid.cell_in);
        return false;
    }

    ux_editor_coalesce_break();
    *g = test;
    ux_map_commit_grid(mp, g, 0);
    if (ui_focus_element() == &mp->ui.cell_in.w)
        ui_focus_clear(&mp->ui.cell_in);
    mp->prev_foc_cell_in = false;
    ui_input_setf(&mp->ui.cell_in, "%.9g", m->grid.cell_in);
    strbuf_set(&mp->last_cell_in, ui_input_str(&mp->ui.cell_in));
    ux_map_sync_cell_in_btns(mp, m->grid.cell_in);
    return true;
}

static void ux_map_event_grid_inputs(
        struct ux_map *mp, const struct map *m, struct map_grid *g, bool skip_cell_in)
{
    bool sub_ppi = ui_input_event(&mp->ui.ppi);
    bool foc_ppi = (ui_focus_element() == &mp->ui.ppi.w);
    struct str cur_ppi = ui_input_str(&mp->ui.ppi);
    if (!str_eq(cur_ppi, strbuf_str(&mp->last_ppi)) && (foc_ppi || sub_ppi || mp->prev_foc_ppi)) {
        uint64_t ppi = 0;
        if (ui_input_get_u64(&mp->ui.ppi, &ppi) &&
            ppi >= map_grid_min_ppi && ppi <= map_grid_max_ppi)
        {
            struct map_grid test = *g;
            test.ppi = (uint32_t) ppi;
            if (ux_map_grid_dim_ok(&test)) {
                *g = test;
                ux_map_commit_grid(mp, g, ux_map_ckey_ppi);
                strbuf_set(&mp->last_ppi, cur_ppi);
            }
        }
    }
    if (sub_ppi || (mp->prev_foc_ppi && !foc_ppi)) {
        ux_editor_coalesce_break();
        ui_input_setf(&mp->ui.ppi, "%u", m->grid.ppi);
        strbuf_set(&mp->last_ppi, ui_input_str(&mp->ui.ppi));
    }
    mp->prev_foc_ppi = foc_ppi;

    bool sub_scale = ui_input_event(&mp->ui.cell_scale);
    bool foc_scale = (ui_focus_element() == &mp->ui.cell_scale.w);
    struct str cur_scale = ui_input_str(&mp->ui.cell_scale);
    if (!str_eq(cur_scale, strbuf_str(&mp->last_scale)) && (foc_scale || sub_scale || mp->prev_foc_scale)) {
        double scale = 0.0;
        if (ui_input_get_f64(&mp->ui.cell_scale, &scale) && f64_is_pos(scale)) {
            g->cell_scale = scale;
            ux_map_commit_grid(mp, g, ux_map_ckey_scale);
            strbuf_set(&mp->last_scale, cur_scale);
        }
    }
    if (sub_scale || (mp->prev_foc_scale && !foc_scale)) {
        ux_editor_coalesce_break();
        ui_input_setf(&mp->ui.cell_scale, "%.9g", m->grid.cell_scale);
        strbuf_set(&mp->last_scale, ui_input_str(&mp->ui.cell_scale));
    }
    mp->prev_foc_scale = foc_scale;

    if (skip_cell_in) return;

    bool sub_in = ui_input_event(&mp->ui.cell_in);
    bool foc_in = (ui_focus_element() == &mp->ui.cell_in.w);
    struct str cur_in = ui_input_str(&mp->ui.cell_in);
    if (!str_eq(cur_in, strbuf_str(&mp->last_cell_in)) && (foc_in || sub_in || mp->prev_foc_cell_in)) {
        double cin = 0.0;
        if (ui_input_get_f64(&mp->ui.cell_in, &cin) && f64_is_pos(cin)) {
            struct map_grid test = *g;
            test.cell_in = cin;
            if (ux_map_grid_dim_ok(&test)) {
                *g = test;
                ux_map_commit_grid(mp, g, ux_map_ckey_cell_in);
                strbuf_set(&mp->last_cell_in, cur_in);
            }
        }
    }
    if (sub_in || (mp->prev_foc_cell_in && !foc_in)) {
        ux_editor_coalesce_break();
        ui_input_setf(&mp->ui.cell_in, "%.9g", m->grid.cell_in);
        strbuf_set(&mp->last_cell_in, ui_input_str(&mp->ui.cell_in));
    }
    mp->prev_foc_cell_in = foc_in;
}

static void ux_map_event_grid(struct ux_map *mp)
{
    const struct map *m = ux_editor_map();
    if (!m) return;
    struct map_grid g = m->grid;
    bool preset_clicked = false;

    if (ui_dropdown_event(&mp->ui.grid_kind)) {
        uint64_t id = ui_dropdown_selected(&mp->ui.grid_kind);
        if (id > 0 && id <= map_grid_kind_len) {
            g.kind = (enum map_grid_kind) (id - 1U);
            ux_map_commit_grid(mp, &g, 0);
        }
    }
    if (ui_dropdown_event(&mp->ui.unit)) {
        uint64_t id = ui_dropdown_selected(&mp->ui.unit);
        if (id > 0 && id <= map_unit_len) {
            g.unit = (enum map_unit) (id - 1U);
            ux_map_commit_grid(mp, &g, 0);
        }
    }
    if (ui_button_event(&mp->ui.cell_in_1))
        preset_clicked |= ux_map_apply_cell_in_preset(mp, m, &g, 1.0);
    if (ui_button_event(&mp->ui.cell_in_half))
        preset_clicked |= ux_map_apply_cell_in_preset(mp, m, &g, 0.5);
    if (ui_dropdown_event(&mp->ui.line_style)) {
        uint64_t id = ui_dropdown_selected(&mp->ui.line_style);
        if (id > 0 && id <= map_grid_line_len) {
            g.line = (enum map_grid_line) (id - 1U);
            ux_map_commit_grid(mp, &g, 0);
        }
    }
    if (ui_checkbox_event(&mp->ui.grid_visible)) {
        g.visible = ui_checkbox_checked(&mp->ui.grid_visible);
        ux_map_commit_grid(mp, &g, 0);
    }
    if (ui_color_event(&mp->ui.grid_color)) {
        g.color = ui_color_value(&mp->ui.grid_color);
        ux_map_commit_grid(mp, &g, ux_map_ckey_color);
    }
    if (ui_dropdown_event(&mp->ui.snap_div)) {
        uint64_t id = ui_dropdown_selected(&mp->ui.snap_div);
        if (id == map_snap_full || id == map_snap_half || id == map_snap_quarter) {
            g.snap_div = (enum map_snap_div) id;
            ux_map_commit_grid(mp, &g, 0);
        }
    }

    bool hex_changed = ui_checkbox_event(&mp->ui.hex_center)
        || ui_checkbox_event(&mp->ui.hex_vertex)
        || ui_checkbox_event(&mp->ui.hex_edge);
    if (hex_changed) {
        enum map_hex_snap snap = map_hex_snap_nil;
        if (ui_checkbox_checked(&mp->ui.hex_center)) snap |= map_hex_snap_center;
        if (ui_checkbox_checked(&mp->ui.hex_vertex)) snap |= map_hex_snap_vertex;
        if (ui_checkbox_checked(&mp->ui.hex_edge))   snap |= map_hex_snap_edge;
        g.hex_snap = snap;
        ux_map_commit_grid(mp, &g, 0);
    }

    g = m->grid;
    ux_map_event_grid_inputs(mp, m, &g, preset_clicked);

    if (mp->was_capturing && !ui_capture_any() && !ui_color_is_open(&mp->ui.grid_color)) {
        ux_editor_coalesce_break();
        mp->was_capturing = false;
    }
}


// -----------------------------------------------------------------------------
// lifecycle & elem
// -----------------------------------------------------------------------------

void ux_map_init(struct ux_view_state *state)
{
    struct ui_panel *panel = ui_panel_alloc_title(
            make_dim(ux_map_default_w, 0), "Map & Grid");
    ui_panel_set_resizable(panel, (struct ui_panel_resize_opts) {
        .edges = ui_panel_edge_right,
        .min = make_dim(ux_map_min_w, 0),
        .max = make_dim(ux_map_max_w, 0),
    });

    struct ux_map *mp = mem_alloc_t(mp);
    ux_map_init_widgets(mp, panel);
    ux_map_build_layout(mp);
    ux_map_sync(mp, true);

    *state = (struct ux_view_state) {
        .state = mp,
        .view = ux_view_map,
        .slots = ux_slot_left,
        .panel = panel,
        .fn = {
            .free = ux_map_free,
            .show = ux_map_show,
            .hide = ux_map_hide,
            .event = ux_map_event,
            .layout = ux_map_layout,
            .elem = ux_map_elem,
            .elem_list = ux_map_elem_list,
        },
    };
}

static void ux_map_free(void *state)
{
    struct ux_map *mp = state;
    if (ux_map_owns_menu(mp)) ui_menu_close_popup();
    if (ui_color_is_open(&mp->ui.grid_color)) ui_color_close_popup();
    strbuf_free(&mp->last_ppi);
    strbuf_free(&mp->last_scale);
    strbuf_free(&mp->last_cell_in);
    ui_panel_free(mp->ui.panel);
    mem_free(mp);
}

static void ux_map_show(void *state)
{
    struct ux_map *mp = state;
    ux_map_sync(mp, true);
}

static void ux_map_hide(void *state)
{
    struct ux_map *mp = state;
    if (ux_map_owns_menu(mp)) ui_menu_close_popup();
    if (ui_color_is_open(&mp->ui.grid_color)) ui_color_close_popup();
    if (mp->was_capturing || mp->prev_foc_ppi || mp->prev_foc_scale || mp->prev_foc_cell_in) {
        ux_editor_coalesce_break();
        mp->was_capturing = false;
    }
    mp->prev_foc_name = mp->prev_foc_ppi = mp->prev_foc_scale = mp->prev_foc_cell_in = false;
    ui_scroll_to(&mp->ui.scroll, 0, 0);
}

static void ux_map_event(void *state)
{
    struct ux_map *mp = state;
    mp->self_commit = false;
    if (mp->last_map_gen != ux_editor_map_gen())
        ux_map_sync(mp, true);

    ux_map_event_map_and_resize(mp);
    ux_map_event_grid(mp);

    if (mp->last_map_gen != ux_editor_map_gen())
        ux_map_sync(mp, !mp->self_commit);
}

static void ux_map_layout(void *state, struct rect)
{
    struct ux_map *mp = state;
    if (mp->last_map_gen != ux_editor_map_gen())
        ux_map_sync(mp, !mp->self_commit);
}

static struct rect ux_map_elem(void *state, struct str elem)
{
    const struct ux_map *mp = state;
    if (str_eq(elem, str_lit("color_swatch"))) {
        const struct ui_color *c = &mp->ui.grid_color;
        return rect_intersect(ui_color_swatch_rect(c), ui_widget_visible_rect(&c->w));
    }
    if (str_eq(elem, str_lit("color_popover")))
        return ui_color_is_open(&mp->ui.grid_color) ? ui_color_popover_rect() : rect_nil();
    if (str_eq(elem, str_lit("menu")))
        return ux_map_owns_menu(mp) ? ui_menu_rect(0) : rect_nil();
    return rect_nil();
}

static void ux_map_elem_list(void *state, ui_id_arr *out)
{
    static const char *const extras[] = { "color_swatch", "color_popover", "menu" };
    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = ux_map_elem(state, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
}
