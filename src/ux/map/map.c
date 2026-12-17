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
    return ux_grid_form_owns_menu(&mp->grid_form)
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

static void ux_map_set_save_preset_open(struct ux_map *mp, bool open)
{
    mp->save_preset_open = open;
    ui_node_visible(&mp->ui.panel->layout, mp->node_save_preset, open);
    if (open) {
        ui_input_set_end(&mp->ui.preset_name, "");
        ui_input_focus(&mp->ui.preset_name);
    }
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

static void ux_map_sync(struct ux_map *mp, bool force_inputs)
{
    const struct map *m = ux_editor_map();
    if (!m) return;
    const struct map_grid *g = &m->grid;

    if (force_inputs) {
        mp->self_commit = false;
        mp->prev_foc_name = false;
    }
    if (force_inputs || ui_focus_element() != &mp->ui.name.w)
        ui_input_set_str(&mp->ui.name, strbuf_str(&m->name));

    enum map_paper_unit phys_u = map_unit_system_paper_unit(ux_editor_unit_system());
    bool unit_changed = (mp->grid_form.paper_unit != phys_u);
    ux_grid_form_set_phys_unit(&mp->grid_form, phys_u);

    ux_grid_form_fmt_summary(g, map_size_print, phys_u, ui_set(&mp->ui.summary));
    (void) ux_map_read_resize(mp, g, nullptr, nullptr, nullptr, nullptr);
    ux_grid_form_sync_grid(&mp->grid_form, g, force_inputs || unit_changed);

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

static void ux_map_save_current_as_preset(struct ux_map *mp, const struct map *m)
{
    struct str name = ui_input_str(&mp->ui.preset_name);
    if (!map_valid_name(name)) {
        ux_log(st_warn, "Preset name required (1..128)");
        return;
    }
    if (map_preset_is_builtin_name(name)) {
        ux_log(st_warn, "Cannot overwrite built-in preset");
        return;
    }

    enum map_size_mode mode = (fabs(m->grid.cell_in - 1.0) > 1e-6 || m->grid.ppi >= 150U)
        ? map_size_print : map_size_grid;
    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_def_from_grid(name, &m->grid, mode);
    def.paper_unit = mp->grid_form.paper_unit;
    if (!ux_editor_upsert_preset(&def)) {
        ux_log(st_warn, "Unable to save preset");
        return;
    }

    ux_map_set_save_preset_open(mp, false);
    ux_log(st_info, "Saved preset '%.*s'", str_fmt_n(name, 48));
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

    if (ui_button_event(&mp->ui.save_preset))
        ux_map_set_save_preset_open(mp, !mp->save_preset_open);

    if (mp->save_preset_open) {
        bool sub_pnm = ui_input_event(&mp->ui.preset_name);
        struct str pnm = ui_input_str(&mp->ui.preset_name);
        bool pnm_ok = map_valid_name(pnm) && !map_preset_is_builtin_name(pnm);
        ui_widget_disabled(&mp->ui.preset_save, !pnm_ok);

        bool cancel_pnm = ui_button_event(&mp->ui.preset_cancel);
        bool save_pnm = ui_button_event(&mp->ui.preset_save);
        if (cancel_pnm)
            ux_map_set_save_preset_open(mp, false);
        else if ((save_pnm || sub_pnm) && pnm_ok)
            ux_map_save_current_as_preset(mp, m);
    }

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

static void ux_map_event_grid_form(struct ux_map *mp, const struct map *m)
{
    struct ux_grid_form *gf = &mp->grid_form;
    uint32_t fev = ux_grid_form_event(gf);
    uint32_t revert_mask = 0;

    if (fev & ux_grid_ev_kind) {
        uint64_t id = ui_dropdown_selected(&gf->ui.kind);
        if (id > 0 && id <= map_grid_kind_len) {
            struct map_grid g = m->grid;
            g.kind = (enum map_grid_kind) (id - 1U);
            ux_map_commit_grid(mp, &g, 0);
        }
    }
    if (fev & ux_grid_ev_unit) {
        uint64_t id = ui_dropdown_selected(&gf->ui.unit);
        if (id > 0 && id <= map_unit_len) {
            struct map_grid g = m->grid;
            g.unit = (enum map_unit) (id - 1U);
            ux_map_commit_grid(mp, &g, 0);
        }
    }
    if (fev & ux_grid_ev_scale) {
        double scale = 0.0;
        if (ui_input_get_f64(&gf->ui.cell_scale, &scale) && f64_is_pos(scale)) {
            struct map_grid g = m->grid;
            g.cell_scale = scale;
            ux_map_commit_grid(mp, &g, ux_map_ckey_scale);
            ux_grid_form_commit_field(gf, ux_grid_ev_scale);
        }
    }
    if (fev & ux_grid_ev_cell_in) {
        double cin = 0.0;
        bool committed = false;
        if (ux_grid_form_get_cell_in(gf, &cin)) {
            struct map_grid test = m->grid;
            test.cell_in = cin;
            if (ux_map_grid_dim_ok(&test)) {
                if (fev & ux_grid_ev_discrete) ux_editor_coalesce_break();
                ux_map_commit_grid(mp, &test, (fev & ux_grid_ev_discrete) ? 0 : ux_map_ckey_cell_in);
                ux_grid_form_commit_field(gf, ux_grid_ev_cell_in);
                committed = true;
            }
        }
        if (!committed && (fev & ux_grid_ev_discrete))
            revert_mask |= ux_grid_ev_cell_in;
    }
    if (fev & ux_grid_ev_ppi) {
        uint64_t ppi = 0;
        bool committed = false;
        if (ui_input_get_u64(&gf->ui.ppi, &ppi) &&
            ppi >= map_grid_min_ppi && ppi <= map_grid_max_ppi)
        {
            struct map_grid test = m->grid;
            test.ppi = (uint32_t) ppi;
            if (ux_map_grid_dim_ok(&test)) {
                if (fev & ux_grid_ev_discrete) ux_editor_coalesce_break();
                ux_map_commit_grid(mp, &test, (fev & ux_grid_ev_discrete) ? 0 : ux_map_ckey_ppi);
                ux_grid_form_commit_field(gf, ux_grid_ev_ppi);
                committed = true;
            }
        }
        if (!committed && (fev & ux_grid_ev_discrete))
            revert_mask |= ux_grid_ev_ppi;
    }

    if (fev & ux_grid_ev_break_coal) ux_editor_coalesce_break();
    if (fev & ux_grid_ev_blur_scale) revert_mask |= ux_grid_ev_scale;
    if (fev & ux_grid_ev_blur_in)    revert_mask |= ux_grid_ev_cell_in;
    if (fev & ux_grid_ev_blur_ppi)   revert_mask |= ux_grid_ev_ppi;
    if (revert_mask) ux_grid_form_revert(gf, &m->grid, revert_mask);
}

static void ux_map_event_display(struct ux_map *mp, const struct map *m)
{
    struct map_grid g = m->grid;
    if (ui_dropdown_event(&mp->ui.line_style)) {
        uint64_t id = ui_dropdown_selected(&mp->ui.line_style);
        if (id > 0 && id <= map_grid_line_len) {
            g.line = (enum map_grid_line) (id - 1U);
            ux_map_commit_grid(mp, &g, 0);
        }
    }
    if (ui_checkbox_event(&mp->ui.grid_visible)) {
        g = m->grid;
        g.visible = ui_checkbox_checked(&mp->ui.grid_visible);
        ux_map_commit_grid(mp, &g, 0);
    }
    if (ui_color_event(&mp->ui.grid_color)) {
        g = m->grid;
        g.color = ui_color_value(&mp->ui.grid_color);
        ux_map_commit_grid(mp, &g, ux_map_ckey_color);
        if (!ui_capture_any() && !ui_color_is_open(&mp->ui.grid_color))
            ux_editor_coalesce_break();
    }
    if (ui_dropdown_event(&mp->ui.snap_div)) {
        uint64_t id = ui_dropdown_selected(&mp->ui.snap_div);
        if (id == map_snap_full || id == map_snap_half || id == map_snap_quarter) {
            g = m->grid;
            g.snap_div = (enum map_snap_div) id;
            ux_map_commit_grid(mp, &g, 0);
        }
    }

    bool hex_changed = false;
    hex_changed |= ui_checkbox_event(&mp->ui.hex_center);
    hex_changed |= ui_checkbox_event(&mp->ui.hex_vertex);
    hex_changed |= ui_checkbox_event(&mp->ui.hex_edge);
    if (hex_changed) {
        enum map_hex_snap snap = map_hex_snap_nil;
        if (ui_checkbox_checked(&mp->ui.hex_center)) snap |= map_hex_snap_center;
        if (ui_checkbox_checked(&mp->ui.hex_vertex)) snap |= map_hex_snap_vertex;
        if (ui_checkbox_checked(&mp->ui.hex_edge))   snap |= map_hex_snap_edge;
        g = m->grid;
        g.hex_snap = snap;
        ux_map_commit_grid(mp, &g, 0);
    }

    if (mp->was_capturing && !ui_capture_any() && !ui_color_is_open(&mp->ui.grid_color)) {
        ux_editor_coalesce_break();
        mp->was_capturing = false;
    }
}

static void ux_map_event_grid(struct ux_map *mp)
{
    const struct map *m = ux_editor_map();
    if (!m) return;
    ux_map_event_grid_form(mp, m);
    ux_map_event_display(mp, m);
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
    ux_grid_form_free(&mp->grid_form);
    ui_panel_free(mp->ui.panel);
    mem_free(mp);
}

static void ux_map_show(void *state)
{
    struct ux_map *mp = state;
    ux_map_set_save_preset_open(mp, false);
    ux_map_sync(mp, true);
}

static void ux_map_hide(void *state)
{
    struct ux_map *mp = state;
    if (ux_map_owns_menu(mp)) ui_menu_close_popup();
    if (ui_color_is_open(&mp->ui.grid_color)) ui_color_close_popup();
    struct ux_grid_form *gf = &mp->grid_form;
    if (mp->was_capturing || gf->prev_foc_ppi || gf->prev_foc_scale || gf->prev_foc_cell_in) {
        ux_editor_coalesce_break();
        mp->was_capturing = false;
    }
    mp->prev_foc_name = false;
    gf->prev_foc_ppi = gf->prev_foc_scale = gf->prev_foc_cell_in = false;
    ux_map_set_save_preset_open(mp, false);
    ui_scroll_to(&mp->ui.scroll, 0, 0);
}

static void ux_map_event(void *state)
{
    struct ux_map *mp = state;
    mp->self_commit = false;
    enum map_paper_unit phys_u = map_unit_system_paper_unit(ux_editor_unit_system());
    if (mp->last_map_gen != ux_editor_map_gen() || mp->grid_form.paper_unit != phys_u)
        ux_map_sync(mp, true);

    ux_map_event_map_and_resize(mp);
    ux_map_event_grid(mp);

    if (mp->last_map_gen != ux_editor_map_gen())
        ux_map_sync(mp, !mp->self_commit);
}

static void ux_map_layout(void *state, struct rect)
{
    struct ux_map *mp = state;
    enum map_paper_unit phys_u = map_unit_system_paper_unit(ux_editor_unit_system());
    if (mp->last_map_gen != ux_editor_map_gen() || mp->grid_form.paper_unit != phys_u)
        ux_map_sync(mp, true);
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
