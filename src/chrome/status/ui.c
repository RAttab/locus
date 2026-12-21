/* ui.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & state
// -----------------------------------------------------------------------------

constexpr unit chrome_status_btn_h       = 20;
constexpr unit chrome_status_zoom_menu_w = 156;
constexpr unit chrome_status_pop_min_w   = 170;
constexpr unit chrome_status_pop_max_w   = 280;
constexpr unit chrome_status_pop_max_h   = 300;
constexpr size_t chrome_status_label_max = 16;
constexpr size_t chrome_status_hint_cap  = 8;

enum chrome_status_toggle : uint8_t
{
    chrome_status_tog_snap = 0,
    chrome_status_tog_grid,
    chrome_status_tog_light,
    chrome_status_tog_ruler,
    chrome_status_tog_coords,
    chrome_status_tog_highlight,
    chrome_status_tog_len,
};

struct chrome_status_tog_spec
{
    enum icon_id icon;
    ui_cmd_t cmd;
    const char *id;
    const char *tooltip;
    bool (*get)(void);
    void (*set)(bool);
};

static const struct chrome_status_tog_spec chrome_status_tog_specs[chrome_status_tog_len] = {
    [chrome_status_tog_snap]      = { icon_snap,      chrome_cmd_editor_toggle_snap,   "status_snap",       "Grid Snap",              session_snap,             session_set_snap             },
    [chrome_status_tog_grid]      = { icon_grid,      chrome_cmd_editor_toggle_grid,   "status_grid",       "Show Grid",              session_grid,             session_set_grid             },
    [chrome_status_tog_light]     = { icon_sun,       chrome_cmd_editor_toggle_light,  "status_light",      "Lighting",               session_lighting,         session_set_lighting         },
    [chrome_status_tog_ruler]     = { icon_ruler,     chrome_cmd_editor_toggle_ruler,  "status_ruler",      "Ruler",                  session_ruler,            session_set_ruler            },
    [chrome_status_tog_coords]    = { icon_crosshair, chrome_cmd_editor_toggle_coords, "status_coords_tog", "Coords on Cursor",       session_coords_on_cursor, session_set_coords_on_cursor },
    [chrome_status_tog_highlight] = { icon_focus,     chrome_cmd_editor_toggle_hi,     "status_highlight",  "Highlight Selection / Active Layer", session_highlight_active, session_set_highlight_active },
};

enum chrome_status_pop_part : uint8_t
{
    chrome_status_part_body = 0,
    chrome_status_part_eye,
    chrome_status_part_lock,
};

struct chrome_status_pop
{
    bool open;
    bool is_layer;
    struct rect rect;
    struct rect anchor;
    struct ui_scroll scroll;
    size_t hover_row;
    enum chrome_status_pop_part hover_part;
};

struct chrome_status
{
    struct ui_panel_style panel_style;
    struct ui_button_style chip_style;
    struct ui_button_style tog_style;
    struct ui_button_style zoom_style;

    struct
    {
        bool active;
        enum status_type type;
        struct strbuf msg;
        sys_ts deadline;
    } log;

    struct chrome_status_pop level_pop;
    struct chrome_status_pop layer_pop;

    struct
    {
        struct ui_panel *panel;
        struct ui_button level;
        struct ui_button layer;
        struct rect center_rect;
        struct ui_label coords;
        struct ui_button toggles[chrome_status_tog_len];
        struct ui_button zoom;
    } ui;
};


// -----------------------------------------------------------------------------
// style & formatting helpers
// -----------------------------------------------------------------------------

static void chrome_status_init_styles(struct chrome_status *st)
{
    st->panel_style = ui_st.panel.menu;
    st->panel_style.pad = make_dim(ui_gap_md, 1);

    st->chip_style = ui_st.button.toolbar;
    st->chip_style.height = chrome_status_btn_h;
    st->chip_style.pad = make_dim(ui_gap_sm, 0);
    st->chip_style.icon_px = 12;
    st->chip_style.idle.font = ui_st.font.small;
    st->chip_style.hover.font = ui_st.font.small;
    st->chip_style.pressed.font = ui_st.font.small;

    st->tog_style = ui_st.button.toolbar;
    st->tog_style.height = chrome_status_btn_h;
    st->tog_style.pad = dim_nil();
    st->tog_style.icon_px = ui_icon_sm;

    st->zoom_style = st->chip_style;
    st->zoom_style.idle.font = ui_st.font.mono_sm;
    st->zoom_style.hover.font = ui_st.font.mono_sm;
    st->zoom_style.pressed.font = ui_st.font.mono_sm;
}

static void chrome_status_fmt_trunc(struct strbuf *dst, struct str s)
{
    struct str cut = str_utf8_trunc(s, chrome_status_label_max);
    strbuf_append(dst, cut);
    if (cut.len < s.len) strbuf_append(dst, str_lit("..."));
}

static void chrome_status_set_btn_str(
        struct chrome_status *st, struct ui_button *btn, struct str next)
{
    if (str_eq(ui_str_str(&btn->str), next)) return;
    strbuf_set(ui_set(btn), next);
    ui_layout_tree_dirty(&st->ui.panel->layout);
}

static void chrome_status_sync_widgets(struct chrome_status *st, uint32_t dirty)
{
    const struct map *m = session_map();
    locus_cleanup(strbuf_free) struct strbuf tmp = {0};

    if (dirty & session_topic_levels) {
        const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
        if (lvl) {
            size_t ix = map_level_index(m, lvl->id);
            strbuf_setf(&tmp, "L%zu: ", ix + 1U);
            chrome_status_fmt_trunc(&tmp, strbuf_str(&lvl->name));
        }
        else {
            strbuf_set_cstr(&tmp, "L1: --");
        }
        chrome_status_set_btn_str(st, &st->ui.level, strbuf_str(&tmp));
    }

    if (dirty & (session_topic_levels | session_topic_layers)) {
        strbuf_clear(&tmp);
        const struct map_layer *layer = m ? map_active_layer((struct map *) m) : nullptr;
        if (layer) {
            if (layer->slot > 0) {
                uint8_t key_num = (layer->slot == 10) ? 0 : layer->slot;
                strbuf_setf(&tmp, "[%u] ", key_num);
            }
            chrome_status_fmt_trunc(&tmp, strbuf_str(&layer->name));
        }
        else {
            strbuf_set_cstr(&tmp, "Layer");
        }
        chrome_status_set_btn_str(st, &st->ui.layer, strbuf_str(&tmp));
    }

    if (dirty & session_topic_viewport) {
        strbuf_clear(&tmp);
        int pct = (int) llround(session_zoom() * 100.0);
        strbuf_setf(&tmp, "%d%%", pct);
        chrome_status_set_btn_str(st, &st->ui.zoom, strbuf_str(&tmp));

        for (size_t i = 0; i < chrome_status_tog_len; ++i)
            ui_button_set_checked(&st->ui.toggles[i], chrome_status_tog_specs[i].get());
    }

    if (dirty & (session_topic_cursor | chrome_topic_slots)) {
        bool in_canvas = false;
        struct map_cell cell = (chrome_slot(chrome_slot_back) == chrome_view_editor)
            ? session_cursor_cell(&in_canvas)
            : make_map_cell(0, 0);
        if (in_canvas) map_grid_fmt_cell(cell, ui_set(&st->ui.coords));
        else strbuf_set_cstr(ui_set(&st->ui.coords), "--,--");
    }

    if (dirty & chrome_topic_cmds) engine_redraw();
}


// -----------------------------------------------------------------------------
// init & layout
// -----------------------------------------------------------------------------

static void chrome_status_init_widgets(struct chrome_status *st, struct ui_panel *panel)
{
    st->ui.panel = panel;
    st->ui.level = ui_button(
            .str = ui_str_buf_new(40), .icon = icon_chevron_down,
            .style = &st->chip_style, .id = "status_level",
            .tooltip = "Switch active level");
    st->ui.layer = ui_button(
            .str = ui_str_buf_new(40), .icon = icon_chevron_down,
            .style = &st->chip_style, .id = "status_layer",
            .tooltip = "Switch active layer");
    st->ui.coords = ui_label(
            .str = ui_str_v(8), .variant = ui_label_mono_sm,
            .align = ui_align_end, .id = "status_coords",
            .tooltip = "Cursor grid cell");

    for (size_t i = 0; i < chrome_status_tog_len; ++i) {
        const struct chrome_status_tog_spec *sp = &chrome_status_tog_specs[i];
        st->ui.toggles[i] = ui_button(
                .icon = sp->icon, .style = &st->tog_style,
                .toggle = true, .id = sp->id,
                .tooltip = sp->tooltip, .cmd = sp->cmd);
    }

    st->ui.zoom = ui_button(
            .str = ui_str_buf_new(12), .icon = icon_chevron_down,
            .style = &st->zoom_style, .id = "status_zoom",
            .tooltip = "Zoom level");
}

static void chrome_status_build_layout(struct chrome_status *st)
{
    ui_layout_build(st->ui.panel) {
        ui_row(.gap = ui_gap_sm, .w = ui_grow(1), .h = ui_grow(1), .align = ui_align_center) {
            ui_item(&st->ui.level);
            ui_item(&st->ui.layer);
            ui_rect_slot(&st->ui.center_rect, .w = ui_grow(1), .h = ui_grow(1));
            ui_item(&st->ui.coords);
            ui_rule(.orient = ui_sep_vert, .inset = 3);
            for (size_t i = 0; i < chrome_status_tog_len; ++i)
                ui_item(&st->ui.toggles[i], .w = ui_px(22), .h = ui_px(chrome_status_btn_h));
            ui_rule(.orient = ui_sep_vert, .inset = 3);
            ui_item(&st->ui.zoom);
        }
    }
}
