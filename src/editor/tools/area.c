/* area.c
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & tool state
// -----------------------------------------------------------------------------

constexpr double area_brush_radius_min = 0.15;
constexpr double area_brush_radius_max = 8.0;

enum area_shape_mode : uint8_t
{
    area_shape_rect = 0,
    area_shape_ellipse,
    area_shape_curve,
    area_shape_freehand,
    area_shape_brush,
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
    ui_node row;
    bool hovered;
    struct { char sel[24], up[24], down[24], del[24]; } id;
    struct ui_button select;
    struct ui_label target;
    struct ui_button up, down, del;
};
typedef arr(struct area_op_row *) area_op_row_arr;

struct area_tool
{
    struct ui_layout_tree layout;
    enum area_shape_mode shape;
    enum area_bool_mode bool_mode;
    bool catmull;
    struct editor_curve_edit curve;

    struct
    {
        bool active;
        enum area_shape_mode shape;
        struct { struct pt start, cur; } w;
        struct { struct pos start, last; } px;
        pt_arr freehand;
    } drag;

    struct
    {
        double radius;         // default 1.0 [cells], range [0.15..8.0]
        double roughness;      // default 0.25 [0..1]
        bool smooth;           // default true; toggled by Auto-Smooth (S)
        struct
        {
            map_curve_arr curves; // cached live multi-ring preview curves
            size_t pts_len;
            double ppc;
        } preview;
    } brush;

    struct
    {
        bool active;
        bool bool_active;
        map_id_arr ids;
    } inspect;

    struct { map_id area, op, pending_op; } active;
    struct { map_id name_area, seed_op; } foc;
    uint32_t pick_hover_id;

    struct { area_op_row_arr rows; struct strbuf sig; } ops;
    struct editor_palette_ui pal;

    struct
    {
        ui_node create_strip, bool_new, brush_ctrls, empty_hint;
        struct { ui_node props, error; } area;
        struct { ui_node list, header, bake; } op;
        struct
        {
            ui_node root;
            struct { ui_node sec, ctrls; } border;
        } floor;
        struct { ui_node root, light_trans; } wall;
        ui_node path;
        struct { ui_node root, palette; } scatter;
    } nodes;

    struct
    {
        struct ui_button shape[area_shape_len];
        struct ui_button bool_btn[area_bool_len];
        struct { struct ui_slider radius, roughness; } brush;
        struct ui_label empty_hint;
        struct ui_input name;
        struct ui_button roofed;
        struct ui_label summary, error;
        struct ui_button add[map_area_op_len];
        struct { struct ui_label count, empty; struct ui_scroll scroll; } ops;

        struct
        {
            struct ui_label title;
            struct ui_dropdown layer;
            struct { struct ui_button all, pick; } target;
            struct ui_button bake;
        } op_hdr;

        struct
        {
            struct chrome_asset_slot asset;
            struct ui_slider scale, rot;
            struct ui_color tint;
            struct
            {
                struct ui_checkbox enabled;
                struct ui_button flip;
                struct ui_label name;
                struct ui_slider scale;
            } border;
        } floor;

        struct
        {
            struct chrome_asset_slot asset;
            struct ui_slider scale;
            struct ui_button flip;
            struct ui_checkbox end_caps;
            struct ui_dropdown join, height;
            struct
            {
                struct ui_dropdown mode;
                struct ui_color tint;
                struct ui_slider opacity;
            } light;
            struct ui_color tint;
        } wall;

        struct
        {
            struct chrome_asset_slot asset;
            struct ui_slider scale;
            struct ui_dropdown join;
            struct ui_color tint;
            struct ui_button flip;
        } path;

        struct
        {
            struct { struct ui_button edit; } pal;
            struct ui_input seed;
            struct ui_button reroll;
            struct ui_slider density, spread;
            struct editor_scatter_ui params;
            struct ui_slider margin;
            struct ui_checkbox contain;
        } scatter;
    } ui;
};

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

static struct area_tool *area_tool_state(void)
{
    if (!editor_active) return nullptr;
    struct editor_tool_slot *slot = &editor_active->tools[session_tool_area];
    if (slot->ops != &editor_area_tool_ops || !slot->state) return nullptr;
    return slot->state;
}

static const struct map_area *area_tool_active_area(
        const struct area_tool *at, const struct map *m)
{
    if (!m) return nullptr;
    if (at->inspect.active) {
        if (at->inspect.ids.len != 1) return nullptr;
        return map_area_get_c(m, at->inspect.ids.v[0]);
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


// -----------------------------------------------------------------------------
// sync & area creation / properties events
// -----------------------------------------------------------------------------

static void area_flush_pending_name(struct area_tool *at, const struct map *m)
{
    map_id prev_id = at->foc.name_area;
    if (!prev_id) return;
    bool had_focus = (ui_focus_element() == &at->ui.name.w || at->ui.name.was_focused);
    at->foc.name_area = map_id_nil;
    if (!had_focus) return;

    locus_cleanup(strbuf_free) struct strbuf name = {0};
    strbuf_set(&name, ui_input_str(&at->ui.name));
    ui_widget_deactivate(&at->ui.name.w);

    const struct map_area *prev = m ? map_area_get_c(m, prev_id) : nullptr;
    if (prev && editor_entity_unlocked(m, prev->id))
        (void) session_set_area_props(prev->id, strbuf_str(&name), prev->roofed);
}

static void area_tool_sync_target(
        struct area_tool *at, const struct map *m, const struct map_area *area)
{
    if (at->active.pending_op != map_id_nil) {
        if (area && map_area_op_get_c(m, at->active.pending_op, nullptr))
            at->active.op = at->active.pending_op;
        at->active.pending_op = map_id_nil;
    }

    if (at->foc.name_area && (!area || area->id != at->foc.name_area))
        area_flush_pending_name(at, m);

    if (at->curve.mode == editor_curve_edit) {
        if (!area || at->curve.entity_id != area->id ||
            !editor_curve_target_unlocked(m, &at->curve))
        {
            editor_curve_clear(&at->curve);
        }
    }

    if (!area) {
        if (at->active.area != map_id_nil)
            ui_scroll_to(&at->ui.ops.scroll, 0, 0);
        at->active.area = map_id_nil;
        at->active.op = map_id_nil;
        if (chrome_workspace_area_pick()) chrome_workspace_set_area_pick(false);
    }
    else {
        if (at->active.area != area->id)
            ui_scroll_to(&at->ui.ops.scroll, 0, 0);
        at->active.area = area->id;
        const struct map_area *op_owner = nullptr;
        const struct map_area_op *cur_op = at->active.op
            ? map_area_op_get_c(m, at->active.op, &op_owner) : nullptr;
        if (!cur_op || op_owner != area) {
            at->active.op = area->ops.len ? area->ops.v[0].id : map_id_nil;
            if (chrome_workspace_area_pick()) chrome_workspace_set_area_pick(false);
        }
    }

    if (at->inspect.active) {
        bool valid_bool = area && at->inspect.ids.len == 1 && editor_entity_unlocked(m, area->id);
        chrome_workspace_set_area_inspect(valid_bool);
        if (!valid_bool || !chrome_workspace_area_bool()) {
            if (at->inspect.bool_active) {
                area_canvas_cancel_drag(at);
                if (at->curve.mode == editor_curve_draw) editor_curve_clear(&at->curve);
            }
            at->inspect.bool_active = false;
            if (!valid_bool && chrome_workspace_area_bool())
                chrome_workspace_set_area_bool(false);
        }
    }
}

static void area_tool_sync(void *ctx, uint32_t)
{
    struct area_tool *at = ctx;
    const struct map *m = session_map();
    const struct map_area *area = area_tool_active_area(at, m);

    area_tool_sync_target(at, m, area);

    bool unlocked = area && editor_entity_unlocked(m, area->id);
    for (size_t i = 0; i < area_shape_len; ++i) {
        ui_button_set_checked(&at->ui.shape[i], (size_t) at->shape == i);
        ui_widget_disabled(&at->ui.shape[i], at->inspect.active && !unlocked);
    }
    for (size_t i = 0; i < area_bool_len; ++i) {
        bool checked = at->inspect.active
            ? (at->inspect.bool_active && (size_t) at->bool_mode == i)
            : ((size_t) at->bool_mode == i);
        ui_button_set_checked(&at->ui.bool_btn[i], checked);
        ui_widget_disabled(&at->ui.bool_btn[i], at->inspect.active && !unlocked);
    }

    ui_node_visible(&at->layout, at->nodes.brush_ctrls, at->shape == area_shape_brush);
    ui_slider_set(&at->ui.brush.radius, at->brush.radius);
    ui_slider_set(&at->ui.brush.roughness, at->brush.roughness * 100.0);
    ui_widget_disabled(&at->ui.brush.radius, at->inspect.active && !unlocked);
    ui_widget_disabled(&at->ui.brush.roughness, at->inspect.active && !unlocked);
    bool brush_active = (at->shape == area_shape_brush) &&
        (at->inspect.active ? at->inspect.bool_active : (session_tool() == session_tool_area));
    chrome_workspace_set_area_brush(brush_active);

    bool multi_inspect = at->inspect.active && at->inspect.ids.len != 1;
    bool show_create = !at->inspect.active || (area != nullptr);
    bool show_hint = (!at->inspect.active && !area) || multi_inspect;
    ui_node_visible(&at->layout, at->nodes.create_strip, show_create);
    ui_node_visible(&at->layout, at->nodes.bool_new, !at->inspect.active);
    ui_node_visible(&at->layout, at->nodes.empty_hint, show_hint);
    if (multi_inspect) {
        strbuf_set_cstr(ui_set(&at->ui.empty_hint), "Select a single Area to edit.");
    }
    else if (!at->inspect.active && !area) {
        strbuf_set_cstr(ui_set(&at->ui.empty_hint),
                at->bool_mode == area_bool_new
                    ? "Draw a shape to create an Area, or click one to edit."
                    : "Click an Area to edit with booleans.");
    }
    ui_node_visible(&at->layout, at->nodes.area.props, area != nullptr);

    if (!area) {
        area_clear_op_rows(at);
        area_ops_sync(at, m, nullptr, nullptr);
        ui_layout_tree_dirty(&at->layout);
        return;
    }

    if (ui_focus_element() == &at->ui.name.w && !at->foc.name_area)
        at->foc.name_area = area->id;
    else if (ui_focus_element() != &at->ui.name.w)
        (void) ui_input_sync(&at->ui.name, strbuf_str(&area->name));
    ui_widget_disabled(&at->ui.name, !unlocked);

    ui_button_set_checked(&at->ui.roofed, area->roofed);
    ui_widget_disabled(&at->ui.roofed, !unlocked);

    const struct map_area_geom *geom = editor_active
        ? editor_cache_area_geom(editor_active, area, editor_curve_canvas_tol) : nullptr;
    size_t isl_n = geom ? area_geom_island_count(geom) : area->rings.len;
    size_t ring_n = area->rings.len;
    strbuf_setf(ui_set(&at->ui.summary), "%zu island%s \xc2\xb7 %zu ring%s",
            isl_n, isl_n == 1 ? "" : "s", ring_n, ring_n == 1 ? "" : "s");

    bool has_err = geom && geom->has_error;
    ui_node_visible(&at->layout, at->nodes.area.error, has_err);

    if (area->ops.len)
        strbuf_setf(ui_set(&at->ui.ops.count), "%zu active", area->ops.len);
    else
        strbuf_set_cstr(ui_set(&at->ui.ops.count), "Empty");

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
        [map_area_op_scatter] = str_lit("Low Objects"),
    };

    const struct map *m = session_map();
    const struct map_area *area = area_tool_active_area(at, m);
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!area || !lvl) return;

    map_id target_lyr = map_level_find_layer_by_name(
            lvl, default_layers[kind], map_id_nil);
    if (target_lyr == map_id_nil && kind == map_area_op_scatter) {
        target_lyr = map_level_find_layer_by_name(
                lvl, str_lit("Low Props"), map_id_nil);
    }
    if (target_lyr == map_id_nil) {
        target_lyr = lvl->active_layer;
    }
    const struct map_layer *lyr = map_layer_c(m, target_lyr, nullptr);
    if (!lyr || lyr->locked) {
        chrome_log(st_warn, "Target layer is locked");
        return;
    }

    locus_cleanup(map_area_op_free) struct map_area_op op = map_area_op_default(kind);
    map_id op_id = session_add_area_op(area->id, target_lyr, &op);
    if (op_id != map_id_nil) {
        at->active.op = op_id;
        at->ui.ops.scroll.y.off = INT32_MAX;
        chrome_workspace_set_area_pick(false);
        chrome_workspace_set_area_bool(false);
        area_tool_sync(at, 0);

        if (kind == map_area_op_floor)
            (void) chrome_workspace_begin_area_op_pick(op_id, asset_kind_floor);
        else if (kind == map_area_op_wall)
            (void) chrome_workspace_begin_area_op_pick(op_id, asset_kind_wall);
        else if (kind == map_area_op_path)
            (void) chrome_workspace_begin_area_op_pick(op_id, asset_kind_path);
        else if (kind == map_area_op_scatter)
            (void) chrome_workspace_begin_scatter_palette_pick(op_id);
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

static void area_tool_set_inspect_bool(
        struct area_tool *at, bool active, enum area_bool_mode mode)
{
    area_canvas_cancel_drag(at);
    if (at->curve.mode == editor_curve_draw) editor_curve_clear(&at->curve);
    if (active && mode >= area_bool_union && mode < area_bool_len) {
        at->inspect.bool_active = true;
        at->bool_mode = mode;
        chrome_workspace_set_area_bool(true);
    }
    else {
        at->inspect.bool_active = false;
        at->bool_mode = area_bool_new;
        chrome_workspace_set_area_bool(false);
    }
}

static bool area_op_rows_event(struct area_tool *at)
{
    map_id pick_op = map_id_nil, move_op = map_id_nil, del_op = map_id_nil;
    size_t move_to = 0;
    struct pos mp = ev_mouse_pos();
    struct rect list_vp = ui_scroll_viewport(&at->ui.ops.scroll);
    for (size_t i = 0; i < at->ops.rows.len; ++i) {
        struct area_op_row *r = at->ops.rows.v[i];
        bool active = (r->op_id == at->active.op);
        struct rect row_r = (r->row != ui_node_nil)
            ? rect_intersect(ui_node_rect(&at->layout, r->row), list_vp) : rect_nil();
        bool hov = !ui_capture_any() && !ui_overlay_active() &&
            row_r.w > 0 && row_r.h > 0 && rect_contains(row_r, mp);
        if (hov != r->hovered) {
            r->hovered = hov;
            if (r->row != ui_node_nil) {
                at->layout.nodes.v[r->row].box.bg = active
                    ? (hov ? ui_st.select.hover : ui_st.select.bg)
                    : (hov ? ui_st.bg.ctrl.hover : rgba_nil());
            }
            engine_redraw();
        }

        if (ui_button_event(&r->select)) pick_op = r->op_id;
        if (ui_button_event(&r->up) && i > 0) { move_op = r->op_id; move_to = i - 1; }
        if (ui_button_event(&r->down)) { move_op = r->op_id; move_to = i + 1; }
        if (ui_button_event(&r->del)) del_op = r->op_id;
        if (!pick_op && !move_op && !del_op && hov && r->up.w.r.x > row_r.x) {
            struct rect click_r = make_rect(
                    row_r.x, row_r.y, r->up.w.r.x - row_r.x, row_r.h);
            if (rect_contains(click_r, mp)) {
                ev_foreach_button(ev) {
                    if (ev->button == ev_button_left && ev->state == ev_state_down) {
                        ev_consume_button(ev);
                        pick_op = r->op_id;
                        break;
                    }
                }
            }
        }
    }

    if (pick_op != map_id_nil) {
        if (at->active.op != pick_op) {
            if (session_picking_area_op(at->active.op)) session_pick_cancel();
            at->active.op = pick_op;
            chrome_workspace_set_area_pick(false);
        }
        area_tool_sync(at, 0);
        return true;
    }
    if (move_op != map_id_nil) {
        (void) session_move_area_op(move_op, move_to);
        return true;
    }
    if (del_op != map_id_nil) {
        if (del_op == at->active.op) chrome_workspace_set_area_pick(false);
        if (session_picking_area_op(del_op)) session_pick_cancel();
        (void) session_del_area_op(del_op);
        return true;
    }
    return false;
}

static void area_tool_panel_event(void *ctx)
{
    struct area_tool *at = ctx;
    const struct map *m = session_map();

    for (size_t i = 0; i < area_shape_len; ++i) {
        if (!ui_button_event(&at->ui.shape[i])) continue;
        area_tool_set_shape(at, (enum area_shape_mode) i);
        area_tool_sync(at, 0);
    }
    for (size_t i = 0; i < area_bool_len; ++i) {
        if (!ui_button_event(&at->ui.bool_btn[i])) continue;
        if (at->inspect.active) {
            if (i < area_bool_union) continue;
            bool same = at->inspect.bool_active && (size_t) at->bool_mode == i;
            area_tool_set_inspect_bool(at, !same, (enum area_bool_mode) i);
        }
        else {
            area_tool_set_bool(at, (enum area_bool_mode) i);
        }
        area_tool_sync(at, 0);
    }

    if (ui_slider_poll(&at->ui.brush.radius) & ui_slider_ev_changed) {
        at->brush.radius = locus_bound(
                ui_slider_value(&at->ui.brush.radius),
                area_brush_radius_min, area_brush_radius_max);
    }
    if (ui_slider_poll(&at->ui.brush.roughness) & ui_slider_ev_changed)
        at->brush.roughness = locus_bound(ui_slider_value(&at->ui.brush.roughness) / 100.0, 0.0, 1.0);

    const struct map_area *area = area_tool_active_area(at, m);
    if (!area) return;

    if (ui_focus_element() == &at->ui.name.w && !at->foc.name_area)
        at->foc.name_area = area->id;
    enum ui_input_ev nev = ui_input_poll(&at->ui.name);
    if (nev & (ui_input_ev_submitted | ui_input_ev_blurred)) {
        if (editor_entity_unlocked(m, area->id))
            (void) session_set_area_props(area->id, ui_input_str(&at->ui.name), area->roofed);
        at->foc.name_area = map_id_nil;
    }
    else if (nev & ui_input_ev_cancelled) {
        (void) ui_input_sync(&at->ui.name, strbuf_str(&area->name));
        at->foc.name_area = map_id_nil;
    }

    if (ui_button_event(&at->ui.roofed)) {
        if (editor_entity_unlocked(m, area->id))
            (void) session_set_area_props(area->id, strbuf_str(&area->name), !area->roofed);
    }

    for (size_t k = 0; k < map_area_op_len; ++k) {
        if (ui_button_event(&at->ui.add[k])) {
            area_add_extrusion(at, (enum map_area_op_kind) k);
            return;
        }
    }

    if (area_op_rows_event(at)) return;
    area_ops_panel_event(at, m);
}


// -----------------------------------------------------------------------------
// lifecycle, panel_elem, set_inspect & vtable
// -----------------------------------------------------------------------------

static void *area_tool_init(enum session_tool)
{
    struct area_tool *at = mem_alloc_t(at);
    at->brush.radius = 1.0;
    at->brush.roughness = 0.25;
    at->brush.smooth = true;
    at->nodes.brush_ctrls = ui_node_nil;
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
    editor_palette_ui_free(&at->pal, &at->layout, at->nodes.scatter.palette);
    strbuf_free(&at->ops.sig);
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
    chrome_workspace_set_area_brush(false);
    area_tool_sync(at, 0);
}

static void area_tool_set_inspect(void *ctx, const map_id *ids, size_t len)
{
    struct area_tool *at = ctx;
    if (!ids || !len) {
        at->inspect.active = false;
        at->inspect.bool_active = false;
        chrome_workspace_set_area_bool(false);
        chrome_workspace_set_area_inspect(false);
        chrome_workspace_set_area_brush(false);
        ui_widget_set_cmd(&at->ui.bool_btn[area_bool_new], chrome_cmd_area_bool_new);
        arr_clear(&at->inspect.ids);
        return;
    }

    bool same_single = at->inspect.active && at->inspect.ids.len == 1 && len == 1 &&
        at->inspect.ids.v[0] == ids[0];
    at->inspect.active = true;
    ui_widget_set_cmd(&at->ui.bool_btn[area_bool_new], ui_cmd_nil);
    if (!same_single) {
        at->inspect.bool_active = false;
        chrome_workspace_set_area_bool(false);
        chrome_workspace_set_area_brush(false);
        area_canvas_cancel_drag(at);
        editor_curve_clear(&at->curve);
    }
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
    struct area_tool *at = area_tool_state();
    if (!at) return;
    at->active.pending_op = op_id;
}

static bool area_tool_is_dragging(const void *ctx)
{
    const struct area_tool *at = ctx;
    return at->drag.active || at->curve.drag.active || at->curve.draw.pulling;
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
    .panel = {
        .event     = area_tool_panel_event,
        .elem      = area_tool_panel_elem,
        .elem_list = area_tool_panel_elem_list,
    },
    .canvas = {
        .event     = area_canvas_event,
        .render    = area_canvas_render,
    },
    .cancel_drag     = area_canvas_cancel_drag,
    .is_dragging     = area_tool_is_dragging,
    .set_inspect     = area_tool_set_inspect,
    .debug_dump      = area_canvas_debug_dump,
};
