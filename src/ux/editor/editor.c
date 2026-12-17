/* editor.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// forward declarations & tables
// -----------------------------------------------------------------------------

static void ux_editor_free(void *);
static void ux_editor_show(void *);
static void ux_editor_hide(void *);
static void ux_editor_sync(void *, uint32_t dirty);
static void ux_editor_event(void *);
static void ux_editor_render(void *, struct rect area);
static struct rect ux_editor_elem(void *, struct str elem);
static void ux_editor_elem_list(void *, ui_id_arr *out);

static void ux_editor_canvas_event(struct ux_editor *);
static void ux_editor_canvas_render(struct ux_editor *, struct rect area);
static void ux_editor_blur_free(struct ux_editor *);
static struct rect ux_editor_canvas_rect(const struct ux_editor *);

struct ux_editor
{
    struct
    {
        bool pending;
        bool active;
        enum ev_button_code btn;
        struct pos start_px;
        struct pt start_center;
    } pan;

    struct
    {
        bool active;
        bool has_measure;
        struct pt start, end;
    } ruler_drag;

    struct
    {
        struct render_target *dst;
        struct render_target *scratch;
        struct dim vp;
    } blur;
};


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static void ux_editor_poll_bg_pick(void)
{
    if (!session_picking_level_bg()) return;

    asset_id aid = asset_id_nil;
    enum ux_assets_pick_ev ev = ux_assets_poll_pick(&aid);
    switch (ev)
    {
    case ux_assets_pick_ev_preview: {
        if (session_pick_preview_asset(aid)) {
            ux_assets_set_pick_can_apply(session_pick_can_apply());
            engine_redraw();
        }
        break;
    }
    case ux_assets_pick_ev_apply: {
        if (aid) (void) session_pick_preview_asset(aid);
        ux_workspace_apply_level_bg_pick();
        break;
    }
    case ux_assets_pick_ev_cancel: {
        ux_workspace_cancel_level_bg_pick();
        break;
    }
    default: { break; }
    }
}


// -----------------------------------------------------------------------------
// lifecycle & view callbacks
// -----------------------------------------------------------------------------

void ux_editor_init(struct ux_view_state *state)
{
    struct ux_editor *ed = mem_alloc_t(ed);

    *state = (struct ux_view_state) {
        .state = ed,
        .view = ux_view_editor,
        .slots = ux_slot_back,
        .topics = session_topic_viewport,
        .default_back = true,
        .fn = {
            .free = ux_editor_free,
            .show = ux_editor_show,
            .hide = ux_editor_hide,
            .sync = ux_editor_sync,
            .event = ux_editor_event,
            .render = ux_editor_render,
            .elem = ux_editor_elem,
            .elem_list = ux_editor_elem_list,
        },
    };
}

static void ux_editor_free(void *state)
{
    struct ux_editor *ed = state;
    ux_editor_blur_free(ed);
    mem_free(ed);
}

static void ux_editor_show(void *state)
{
    struct ux_editor *ed = state;
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
    engine_redraw();
}

static void ux_editor_hide(void *state)
{
    struct ux_editor *ed = state;
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
}

static void ux_editor_sync(void *state, uint32_t dirty)
{
    struct ux_editor *ed = state;
    if ((dirty & session_topic_viewport) && !session_ruler())
        ed->ruler_drag.active = false;
}

static void ux_editor_event(void *state)
{
    struct ux_editor *ed = state;
    ux_editor_poll_bg_pick();
    ux_editor_canvas_event(ed);
}

static void ux_editor_render(void *state, struct rect area)
{
    struct ux_editor *ed = state;
    session_set_canvas_rect(area);
    ux_editor_canvas_render(ed, area);
}

static struct rect ux_editor_elem(void *state, struct str elem)
{
    const struct ux_editor *ed = state;
    if (str_eq(elem, str_lit("canvas")) || str_eq(elem, str_lit("panel")))
        return ux_editor_canvas_rect(ed);
    return rect_nil();
}

static void ux_editor_elem_list(void *state, ui_id_arr *out)
{
    const struct ux_editor *ed = state;
    struct rect r = ux_editor_canvas_rect(ed);
    if (r.w > 0 && r.h > 0) arr_push(out, "canvas");
}


// -----------------------------------------------------------------------------
// public state, tool & drawer orchestration
// -----------------------------------------------------------------------------

struct ux_editor *ux_editor(void)        { return ux_state(ux_view_editor); }
struct map *ux_editor_map(void)          { return session_map(); }
struct hist_tree *ux_editor_hist(void)   { return session_hist(); }
bool ux_editor_dirty(void)               { return session_dirty(); }
uint32_t ux_editor_map_gen(void)         { return session_map_gen(); }
uint32_t ux_editor_hist_gen(void)        { return session_hist_gen(); }
uint32_t ux_editor_view_gen(void)        { return session_view_gen(); }
enum ux_tool ux_editor_tool(void)        { return (enum ux_tool) session_tool(); }
enum ux_assets_pin ux_editor_assets_pin(void) { return ux_workspace_assets_pin(); }
map_id ux_editor_picking_level_bg(void)  { return session_picking_level_bg(); }

bool ux_editor_tool_is_asset_backed(enum ux_tool tool)
{
    assert(tool < ux_tool_len);
    return session_tool_is_asset_backed((enum session_tool) tool);
}

void ux_editor_set_tool(enum ux_tool tool, bool from_rail_click)
{
    struct ux_editor *ed = ux_editor();
    assert(tool < ux_tool_len);
    ed->ruler_drag.active = false;
    ux_workspace_set_tool((enum session_tool) tool, from_rail_click);
}

void ux_editor_toggle_left_drawer(enum ux_view drawer_view)
{
    ux_workspace_toggle_left(drawer_view);
}

void ux_editor_toggle_assets_drawer(void)
{
    ux_workspace_toggle_assets();
}

void ux_editor_begin_level_bg_pick(map_id level_id)
{
    struct ux_editor *ed = ux_editor();
    if (session_ruler()) ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
    ux_workspace_begin_level_bg_pick(level_id);
}

void ux_editor_apply_level_bg_pick(void)  { ux_workspace_apply_level_bg_pick(); }
void ux_editor_cancel_level_bg_pick(void) { ux_workspace_cancel_level_bg_pick(); }

bool ux_editor_level_bg_preview(map_id level_id, struct ux_level_bg_preview *out)
{
    struct session_pick_preview prev = {0};
    bool ok = session_pick_level_bg_preview(level_id, &prev);
    if (out) {
        *out = (struct ux_level_bg_preview) {
            .active = prev.active,
            .has_asset = prev.has_asset,
            .asset_id = prev.asset_id,
            .name = prev.name,
            .uri = prev.uri,
            .w = prev.w,
            .h = prev.h,
            .scale = prev.scale,
            .tint = prev.tint,
        };
    }
    return ok;
}

void ux_editor_set_level_bg_preview_props(double scale, struct rgba tint)
{
    session_pick_set_level_bg_props(scale, tint);
}


// -----------------------------------------------------------------------------
// history, map/scene mutators & config wrappers
// -----------------------------------------------------------------------------

void ux_editor_undo(void)                 { session_undo(); }
void ux_editor_redo(void)                 { session_redo(); }
void ux_editor_jump_hist(hist_id target)  { session_jump_hist(target); }
void ux_editor_add_bookmark(struct str n) { session_add_bookmark(n); }
void ux_editor_add_bookmark_at(hist_id t, struct str n) { session_add_bookmark_at(t, n); }
void ux_editor_del_bookmark(struct str n) { session_del_bookmark(n); }
void ux_editor_coalesce_break(void)       { session_coalesce_break(); }

bool ux_editor_set_map_name(struct str name) { return session_set_map_name(name); }
bool ux_editor_set_grid_props(const struct map_grid *g, uint64_t ckey) { return session_set_grid_props(g, ckey); }
bool ux_editor_resize_map(int32_t dl, int32_t dt, int32_t dr, int32_t db) { return session_resize_map(dl, dt, dr, db); }

map_id ux_editor_add_level(struct str name, size_t at_ix) { return session_add_level(name, at_ix); }
bool ux_editor_del_level(map_id id) { return session_del_level(id); }
bool ux_editor_move_level(map_id id, size_t to_ix) { return session_move_level(id, to_ix); }
bool ux_editor_rename_level(map_id id, struct str name) { return session_rename_level(id, name); }
bool ux_editor_set_level_bg(
        map_id id, struct str uri, uint32_t w, uint32_t h,
        double scale, struct rgba tint, bool blur_below, uint64_t coalesce_key)
{
    return session_set_level_bg(id, uri, w, h, scale, tint, blur_below, coalesce_key);
}

map_id ux_editor_add_layer(map_id lid, const struct map_layer_def *def, size_t at_ix) { return session_add_layer(lid, def, at_ix); }
bool ux_editor_del_layer(map_id lid) { return session_del_layer(lid); }
bool ux_editor_move_layer(map_id lid, size_t to_ix) { return session_move_layer(lid, to_ix); }
bool ux_editor_rename_layer(map_id lid, struct str name) { return session_rename_layer(lid, name); }
bool ux_editor_set_layer_slot(map_id lid, uint8_t slot) { return session_set_layer_slot(lid, slot); }
bool ux_editor_set_layer_height(map_id lid, double h, uint64_t ckey) { return session_set_layer_height(lid, h, ckey); }
bool ux_editor_set_active_level(map_id id) { return session_set_active_level(id); }
bool ux_editor_set_active_layer(map_id id) { return session_set_active_layer(id); }
bool ux_editor_set_layer_visible(map_id lid, bool v) { return session_set_layer_visible(lid, v); }
bool ux_editor_set_layer_locked(map_id lid, bool l) { return session_set_layer_locked(lid, l); }
bool ux_editor_set_layer_printable(map_id lid, bool p) { return session_set_layer_printable(lid, p); }

void ux_editor_reset_map(struct map *owned_map)
{
    struct ux_editor *ed = ux_editor();
    session_reset_map(owned_map);
    ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
    ui_focus_reset();
    engine_redraw();
}

void ux_editor_open_new_map(void)       { ux_show(ux_view_new_map); }
void ux_editor_open_prefs(void)         { ux_show_arg(ux_view_prefs, ux_prefs_tab_general); }
void ux_editor_open_prefs_presets(void) { ux_show_arg(ux_view_prefs, ux_prefs_tab_presets); }
void ux_editor_open_prefs_layers(void)  { ux_show_arg(ux_view_prefs, ux_prefs_tab_layers); }

void ux_editor_set_cfg_path(struct str path) { session_set_cfg_path(path); }
enum map_unit_system ux_editor_unit_system(void) { return session_unit_system(); }
const struct map_preset_cfg *ux_editor_presets(void) { return session_presets(); }
bool ux_editor_upsert_preset(const struct map_preset_def *def) { return session_upsert_preset(def); }
const map_layer_def_arr *ux_editor_default_layers(void) { return session_default_layers(); }
