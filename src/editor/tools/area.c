/* area.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tool state
// -----------------------------------------------------------------------------

constexpr unit area_tool_lbl_w = 60;

enum area_shape_mode : uint8_t
{
    area_shape_rect = 0,
    area_shape_ellipse,
    area_shape_curve,
    area_shape_freehand,
    area_shape_len,
};

enum area_bool_mode : uint8_t
{
    area_bool_new = 0,
    area_bool_union,
    area_bool_subtract,
    area_bool_intersect,
    area_bool_len,
};

struct area_op_row
{
    map_id op_id;
    char id_sel[24];
    char id_up[24];
    char id_down[24];
    char id_del[24];
    struct ui_button select;
    struct ui_label layer;
    struct ui_label target;
    struct ui_button up, down, del;
};
typedef arr(struct area_op_row *) area_op_row_arr;

struct area_pal_row
{
    size_t ix;
    char id_weight[24];
    char id_del[24];
    struct ui_label name;
    struct ui_slider weight;
    struct ui_button del;
};
typedef arr(struct area_pal_row *) area_pal_row_arr;

struct area_tool
{
    struct ui_layout_tree layout;
    enum area_shape_mode shape;
    enum area_bool_mode bool_mode;
    bool curve_catmull;
    struct editor_curve_edit curve;

    struct
    {
        bool active;
        enum area_shape_mode shape;
        struct pt start_w, cur_w;
        struct pos start_px, last_px;
        pt_arr freehand;
    } drag;

    struct
    {
        bool active;
        map_id_arr ids;
    } inspect;

    map_id active_area_id;
    map_id active_op_id;
    map_id pending_focus_op;
    map_id foc_name_area;
    map_id foc_seed_op;
    uint32_t pick_hover_id;

    area_op_row_arr op_rows;
    area_pal_row_arr pal_rows;
    struct strbuf ops_sig;
    struct strbuf pal_sig;

    struct
    {
        ui_node create_strip, empty_hint, area_props, area_error;
        ui_node ops_list, op_header, op_bake;
        ui_node floor, floor_border_ctrls;
        ui_node wall, wall_light_trans;
        ui_node path;
        ui_node scatter, scatter_palette;
    } nodes;

    struct
    {
        struct ui_button shape[area_shape_len];
        struct ui_button bool_btn[area_bool_len];
        struct ui_label empty_hint;
        struct ui_input name;
        struct ui_button roofed;
        struct ui_label summary, error;
        struct ui_button add[map_area_op_len];
        struct ui_label ops_empty;

        struct
        {
            struct ui_dropdown layer;
            struct ui_button target_all, target_pick, bake;
        } op_hdr;

        struct
        {
            struct chrome_asset_slot asset;
            struct ui_slider scale, rot;
            struct ui_color tint;
            struct ui_checkbox border;
            struct ui_label border_name;
            struct ui_slider border_scale;
            struct ui_checkbox border_flip;
        } floor;

        struct
        {
            struct chrome_asset_slot asset;
            struct ui_slider scale;
            struct ui_checkbox flip, end_caps;
            struct ui_dropdown join, height, light;
            struct ui_color light_tint, tint;
            struct ui_slider light_opacity;
        } wall;

        struct
        {
            struct chrome_asset_slot asset;
            struct ui_slider scale;
            struct ui_dropdown join;
            struct ui_color tint;
            struct ui_checkbox flip;
        } path;

        struct
        {
            struct ui_label pal_empty;
            struct ui_button edit_palette;
            struct ui_input seed;
            struct ui_button reroll;
            struct ui_slider density, spread;
            struct { struct ui_slider min, max; } scale, rot;
            struct { struct ui_checkbox h, v; } flip;
            struct ui_color tint;
            struct ui_slider margin;
        } scatter;
    } ui;
};

static void area_ops_clear_palette(struct area_tool *);
static void area_ops_sync(struct area_tool *, const struct map *, const struct map_area *, const struct map_area_geom *);
static void area_ops_panel_event(struct area_tool *, const struct map *);
static void area_clear_op_rows(struct area_tool *);
static void area_sync_ops_list(struct area_tool *, const struct map *, const struct map_area *, const struct map_area_geom *, bool);
static void area_tool_build_layout(struct area_tool *);
static void area_canvas_event(void *ctx, struct rect area);
static void area_canvas_render(void *ctx, render_layer base, struct rect area);
static void area_canvas_cancel_drag(void *ctx);
static void area_canvas_debug_dump(const void *raw, struct strbuf *out);


// -----------------------------------------------------------------------------
// helpers & dynamic op stack rows
// -----------------------------------------------------------------------------

static enum icon_id area_op_kind_icon(enum map_area_op_kind kind)
{
    switch (kind)
    {
    case map_area_op_floor:   { return icon_rect; }
    case map_area_op_wall:    { return icon_wall; }
    case map_area_op_path:    { return icon_curve; }
    case map_area_op_scatter: { return icon_stamp; }
    default:                  { return icon_polygon; }
    }
}

static const char *area_op_kind_label(enum map_area_op_kind kind)
{
    switch (kind)
    {
    case map_area_op_floor:   { return "Floor"; }
    case map_area_op_wall:    { return "Wall"; }
    case map_area_op_path:    { return "Path"; }
    case map_area_op_scatter: { return "Scatter"; }
    default:                  { return "Extrusion"; }
    }
}

static const struct map_area *area_tool_active_area(
        const struct area_tool *at, const struct map *m)
{
    if (!m) return nullptr;
    if (at->inspect.active) {
        for (size_t i = 0; i < at->inspect.ids.len; ++i) {
            const struct map_area *a = map_area_get_c(m, at->inspect.ids.v[i]);
            if (a) return a;
        }
        return nullptr;
    }
    if (session_select_count() == 1 && map_id_kind(session_select_ids()[0]) == map_kind_area)
        return map_area_get_c(m, session_select_ids()[0]);
    return nullptr;
}

static size_t area_geom_island_count(const struct map_area_geom *geom)
{
    if (!geom) return 0;
    size_t n = 0;
    for (size_t i = 0; i < geom->rings.len; ++i) {
        if (!geom->rings.v[i].is_hole) n++;
    }
    return n;
}

static size_t area_op_target_counts(
        const struct map_area_geom *geom, const struct map_area_op *op, size_t *out_total)
{
    size_t total = 0, inc = 0;
    bool by_isl = (op->kind == map_area_op_floor || op->kind == map_area_op_scatter);
    if (geom) {
        for (size_t i = 0; i < geom->rings.len; ++i) {
            const struct map_area_ring_geom *rg = &geom->rings.v[i];
            if (by_isl && rg->is_hole) continue;
            total++;
            uint32_t key = by_isl ? rg->island_id : rg->ring_id;
            if (map_area_op_targets_ring(op, key)) inc++;
        }
    }
    if (out_total) *out_total = total;
    return inc;
}

static struct ui_str area_ui_str_copy(struct str s)
{
    struct ui_str out = ui_str_buf_new(s.len + 1U);
    strbuf_set(&out.buf, s);
    return out;
}


// -----------------------------------------------------------------------------
// sync & area creation / properties events
// -----------------------------------------------------------------------------

static void area_flush_pending_name(struct area_tool *at, const struct map *m)
{
    map_id prev_id = at->foc_name_area;
    if (!prev_id) return;
    bool had_focus = (ui_focus_element() == &at->ui.name.w || at->ui.name.was_focused);
    at->foc_name_area = map_id_nil;
    if (!had_focus) return;

    locus_cleanup(strbuf_free) struct strbuf name = {0};
    strbuf_set(&name, ui_input_str(&at->ui.name));
    ui_widget_deactivate(&at->ui.name.w);

    const struct map_area *prev = m ? map_area_get_c(m, prev_id) : nullptr;
    if (prev && editor_entity_unlocked(m, prev->id))
        (void) session_set_area_props(prev->id, strbuf_str(&name), prev->roofed);
}

static void area_tool_sync(void *ctx, uint32_t)
{
    struct area_tool *at = ctx;
    const struct map *m = session_map();
    const struct map_area *area = area_tool_active_area(at, m);

    if (at->pending_focus_op != map_id_nil) {
        if (area && map_area_op_get_c(m, at->pending_focus_op, nullptr))
            at->active_op_id = at->pending_focus_op;
        at->pending_focus_op = map_id_nil;
    }

    if (at->foc_name_area && (!area || area->id != at->foc_name_area))
        area_flush_pending_name(at, m);

    if (at->curve.mode == editor_curve_edit) {
        if (!area || at->curve.entity_id != area->id ||
            at->bool_mode != area_bool_new ||
            !editor_curve_target_unlocked(m, &at->curve))
        {
            editor_curve_clear(&at->curve);
        }
    }

    if (!area) {
        at->active_area_id = map_id_nil;
        at->active_op_id = map_id_nil;
        if (chrome_workspace_area_pick()) chrome_workspace_set_area_pick(false);
    }
    else {
        at->active_area_id = area->id;
        const struct map_area *op_owner = nullptr;
        const struct map_area_op *cur_op = at->active_op_id
            ? map_area_op_get_c(m, at->active_op_id, &op_owner) : nullptr;
        if (!cur_op || op_owner != area) {
            at->active_op_id = area->ops.len ? area->ops.v[0].id : map_id_nil;
            if (chrome_workspace_area_pick()) chrome_workspace_set_area_pick(false);
        }
    }

    for (size_t i = 0; i < area_shape_len; ++i)
        ui_button_set_checked(&at->ui.shape[i], (size_t) at->shape == i);
    for (size_t i = 0; i < area_bool_len; ++i)
        ui_button_set_checked(&at->ui.bool_btn[i], (size_t) at->bool_mode == i);

    ui_node_visible(&at->layout, at->nodes.create_strip, !at->inspect.active);
    ui_node_visible(&at->layout, at->nodes.empty_hint, !at->inspect.active && !area);
    ui_node_visible(&at->layout, at->nodes.area_props, area != nullptr);

    if (!area) {
        area_clear_op_rows(at);
        area_ops_sync(at, m, nullptr, nullptr);
        ui_layout_tree_dirty(&at->layout);
        return;
    }

    bool unlocked = editor_entity_unlocked(m, area->id);
    if (ui_focus_element() == &at->ui.name.w && !at->foc_name_area)
        at->foc_name_area = area->id;
    else if (ui_focus_element() != &at->ui.name.w)
        (void) ui_input_sync(&at->ui.name, strbuf_str(&area->name));
    ui_widget_disabled(&at->ui.name, !unlocked);

    ui_button_set_checked(&at->ui.roofed, area->roofed);
    ui_widget_disabled(&at->ui.roofed, !unlocked);

    double tol = editor_curve_tol(editor_px_per_cell());
    const struct map_area_geom *geom = editor_active
        ? editor_cache_area_geom(editor_active, area, tol) : nullptr;
    size_t isl_n = geom ? area_geom_island_count(geom) : area->rings.len;
    size_t ring_n = area->rings.len;
    strbuf_setf(ui_set(&at->ui.summary), "%zu island%s \xc2\xb7 %zu ring%s",
            isl_n, isl_n == 1 ? "" : "s", ring_n, ring_n == 1 ? "" : "s");

    bool has_err = geom && geom->has_error;
    ui_node_visible(&at->layout, at->nodes.area_error, has_err);

    area_sync_ops_list(at, m, area, geom, unlocked);
    area_ops_sync(at, m, area, geom);
    ui_layout_tree_dirty(&at->layout);
}

static void area_add_extrusion(struct area_tool *at, enum map_area_op_kind kind)
{
    static const struct str default_layers[map_area_op_len] = {
        [map_area_op_floor]   = str_lit("Floor"),
        [map_area_op_wall]    = str_lit("Walls"),
        [map_area_op_path]    = str_lit("Ground"),
        [map_area_op_scatter] = str_lit("Low Props"),
    };

    const struct map *m = session_map();
    const struct map_area *area = area_tool_active_area(at, m);
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!area || !lvl) return;

    map_id target_lyr = map_level_find_layer_by_name(
            lvl, default_layers[kind], lvl->active_layer);
    const struct map_layer *lyr = map_layer_c(m, target_lyr, nullptr);
    if (!lyr || lyr->locked) {
        chrome_log(st_warn, "Target layer is locked");
        return;
    }

    locus_cleanup(map_area_op_free) struct map_area_op op = map_area_op_default(kind);
    asset_id sel = session_selected_asset();
    struct assets_db *db = session_assets_db();
    struct assets_info info = {0};
    if (sel && db && assets_db_info(db, sel, &info)) {
        if (kind == map_area_op_floor && info.kind == asset_kind_floor) {
            map_asset_ref_set(&op.floor.asset, info.uri, info.w, info.h);
            (void) session_resolve_floor_border(sel, &op.floor.border.asset);
        }
        else if (kind == map_area_op_wall && info.kind == asset_kind_wall &&
                 !(info.flags & asset_flag_wall_end))
        {
            map_asset_ref_set(&op.wall.asset, info.uri, info.w, info.h);
            (void) session_resolve_wall_end(sel, &op.wall.end_cap.asset);
        }
        else if (kind == map_area_op_path && info.kind == asset_kind_path) {
            map_asset_ref_set(&op.path.asset, info.uri, info.w, info.h);
        }
        else if (kind == map_area_op_scatter && info.kind == asset_kind_object) {
            struct map_scatter_entry se = { .weight = 1.0 };
            map_asset_ref_set(&se.asset, info.uri, info.w, info.h);
            arr_push(&op.scatter.palette, se);
        }
    }

    map_id op_id = session_add_area_op(area->id, target_lyr, &op);
    if (op_id != map_id_nil) {
        at->active_op_id = op_id;
        chrome_workspace_set_area_pick(false);
        area_tool_sync(at, 0);
    }
}

static void area_tool_set_shape(struct area_tool *at, enum area_shape_mode shape)
{
    if (at->shape == shape) return;
    area_canvas_cancel_drag(at);
    if (at->curve.mode == editor_curve_draw) editor_curve_clear(&at->curve);
    at->shape = shape;
}

static void area_tool_set_bool(struct area_tool *at, enum area_bool_mode mode)
{
    at->bool_mode = mode;
    if (mode != area_bool_new && at->curve.mode == editor_curve_edit)
        editor_curve_clear(&at->curve);
}

static void area_tool_panel_event(void *ctx)
{
    struct area_tool *at = ctx;
    const struct map *m = session_map();

    if (!at->inspect.active) {
        for (size_t i = 0; i < area_shape_len; ++i) {
            if (!ui_button_event(&at->ui.shape[i])) continue;
            area_tool_set_shape(at, (enum area_shape_mode) i);
            area_tool_sync(at, 0);
        }
        for (size_t i = 0; i < area_bool_len; ++i) {
            if (!ui_button_event(&at->ui.bool_btn[i])) continue;
            area_tool_set_bool(at, (enum area_bool_mode) i);
            area_tool_sync(at, 0);
        }
    }

    const struct map_area *area = area_tool_active_area(at, m);
    if (!area) return;

    if (ui_focus_element() == &at->ui.name.w && !at->foc_name_area)
        at->foc_name_area = area->id;
    enum ui_input_ev nev = ui_input_poll(&at->ui.name);
    if (nev & (ui_input_ev_submitted | ui_input_ev_blurred)) {
        if (editor_entity_unlocked(m, area->id))
            (void) session_set_area_props(area->id, ui_input_str(&at->ui.name), area->roofed);
        at->foc_name_area = map_id_nil;
    }
    else if (nev & ui_input_ev_cancelled) {
        (void) ui_input_sync(&at->ui.name, strbuf_str(&area->name));
        at->foc_name_area = map_id_nil;
    }

    if (ui_button_event(&at->ui.roofed)) {
        if (editor_entity_unlocked(m, area->id))
            (void) session_set_area_props(area->id, strbuf_str(&area->name), !area->roofed);
    }

    for (size_t k = 0; k < map_area_op_len; ++k) {
        if (ui_button_event(&at->ui.add[k]))
            area_add_extrusion(at, (enum map_area_op_kind) k);
    }

    map_id pick_op = map_id_nil, move_op = map_id_nil, del_op = map_id_nil;
    size_t move_to = 0;
    for (size_t i = 0; i < at->op_rows.len; ++i) {
        struct area_op_row *r = at->op_rows.v[i];
        if (ui_button_event(&r->select)) pick_op = r->op_id;
        if (ui_button_event(&r->up) && i > 0) { move_op = r->op_id; move_to = i - 1; }
        if (ui_button_event(&r->down)) { move_op = r->op_id; move_to = i + 1; }
        if (ui_button_event(&r->del)) del_op = r->op_id;
    }

    if (pick_op != map_id_nil) {
        if (at->active_op_id != pick_op) {
            at->active_op_id = pick_op;
            chrome_workspace_set_area_pick(false);
        }
        area_tool_sync(at, 0);
        return;
    }
    if (move_op != map_id_nil) {
        (void) session_move_area_op(move_op, move_to);
        return;
    }
    if (del_op != map_id_nil) {
        if (del_op == at->active_op_id) chrome_workspace_set_area_pick(false);
        (void) session_del_area_op(del_op);
        return;
    }

    area_ops_panel_event(at, m);
}


// -----------------------------------------------------------------------------
// lifecycle, panel_elem, set_inspect & vtable
// -----------------------------------------------------------------------------

static void *area_tool_init(enum session_tool)
{
    struct area_tool *at = mem_alloc_t(at);
    area_tool_build_layout(at);
    return at;
}

static void area_tool_free(void *ctx)
{
    struct area_tool *at = ctx;
    if (!at) return;
    area_canvas_cancel_drag(at);
    arr_free(&at->drag.freehand);
    editor_curve_edit_free(&at->curve);
    area_clear_op_rows(at);
    area_ops_clear_palette(at);
    strbuf_free(&at->ops_sig);
    strbuf_free(&at->pal_sig);
    arr_free(&at->inspect.ids);
    ui_layout_free_widgets(&at->layout);
    ui_layout_tree_free(&at->layout);
    mem_free(at);
}

static struct ui_layout_tree *area_tool_layout(void *ctx)
{
    return &((struct area_tool *) ctx)->layout;
}

static void area_tool_exit(void *ctx)
{
    struct area_tool *at = ctx;
    area_canvas_cancel_drag(at);
    editor_curve_clear(&at->curve);
    chrome_workspace_set_area_pick(false);
    area_tool_sync(at, 0);
}

static void area_tool_set_cmds(struct area_tool *at, bool enabled)
{
    static const ui_cmd_t shape_cmds[area_shape_len] = {
        chrome_cmd_area_shape_rect, chrome_cmd_area_shape_ellipse,
        chrome_cmd_area_shape_curve, chrome_cmd_area_shape_freehand,
    };
    static const ui_cmd_t bool_cmds[area_bool_len] = {
        chrome_cmd_area_bool_new, chrome_cmd_area_bool_union,
        chrome_cmd_area_bool_subtract, chrome_cmd_area_bool_intersect,
    };
    for (size_t i = 0; i < area_shape_len; ++i)
        ui_widget_set_cmd(&at->ui.shape[i], enabled ? shape_cmds[i] : ui_cmd_nil);
    for (size_t i = 0; i < area_bool_len; ++i)
        ui_widget_set_cmd(&at->ui.bool_btn[i], enabled ? bool_cmds[i] : ui_cmd_nil);
}

static void area_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct area_tool *at = ctx;
    if (!ids || !len) {
        at->inspect.active = false;
        area_tool_set_cmds(at, true);
        arr_clear(&at->inspect.ids);
        return;
    }

    at->inspect.active = true;
    area_tool_set_cmds(at, false);
    area_canvas_cancel_drag(at);
    editor_curve_clear(&at->curve);
    arr_clear(&at->inspect.ids);
    arr_append(&at->inspect.ids, ids, len);
}

static struct rect area_tool_panel_elem(void *ctx, struct str elem)
{
    struct area_tool *at = ctx;
    struct str sub = str_strip_prefix(elem, str_lit("area."));
    return ui_layout_elem_rect(&at->layout, sub.len ? sub : elem);
}

static void area_tool_panel_elem_list(void *ctx, ui_id_arr *out)
{
    struct area_tool *at = ctx;
    ui_layout_list_ids(&at->layout, out);
}

void editor_area_focus_op(map_id op_id)
{
    if (!editor_active) return;
    struct editor_tool_slot *slot = &editor_active->tools[session_tool_area];
    if (slot->ops != &editor_area_tool_ops || !slot->state) return;
    struct area_tool *at = slot->state;
    at->pending_focus_op = op_id;
}

const struct editor_tool_ops editor_area_tool_ops = {
    .topics = session_topic_assets
        | session_topic_selection
        | session_topic_entities
        | session_topic_pick
        | session_topic_layers
        | session_topic_levels,
    .init            = area_tool_init,
    .free            = area_tool_free,
    .exit            = area_tool_exit,
    .layout          = area_tool_layout,
    .sync            = area_tool_sync,
    .panel_event     = area_tool_panel_event,
    .panel_elem      = area_tool_panel_elem,
    .panel_elem_list = area_tool_panel_elem_list,
    .canvas_event    = area_canvas_event,
    .canvas_render   = area_canvas_render,
    .cancel_drag     = area_canvas_cancel_drag,
    .set_inspect     = area_tool_set_inspect,
    .debug_dump      = area_canvas_debug_dump,
};
