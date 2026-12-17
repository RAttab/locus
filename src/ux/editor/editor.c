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
static void ux_editor_event(void *);
static void ux_editor_render(void *, struct rect area);
static struct rect ux_editor_elem(void *, struct str elem);
static void ux_editor_elem_list(void *, ui_id_arr *out);

static void ux_editor_canvas_event(struct ux_editor *);
static void ux_editor_canvas_render(struct ux_editor *, struct rect area);
static void ux_editor_blur_free(struct ux_editor *);
static struct rect ux_editor_canvas_rect(const struct ux_editor *);

struct ux_new_map;
struct ux_prefs;

static void ux_new_map_free(struct ux_editor *);
static void ux_new_map_open(struct ux_editor *);
static void ux_new_map_close(struct ux_editor *);
static struct rect ux_new_map_elem(const struct ux_editor *, struct str elem);
static void ux_new_map_elem_list(const struct ux_editor *, ui_id_arr *out);

static void ux_prefs_free(struct ux_editor *);
static void ux_prefs_open(struct ux_editor *, uint64_t tab_id);
static void ux_prefs_close(struct ux_editor *);
static struct rect ux_prefs_elem(const struct ux_editor *, struct str elem);
static void ux_prefs_elem_list(const struct ux_editor *, ui_id_arr *out);

static const ui_scope_t ux_editor_tool_scopes[ux_tool_len] = {
    [ux_tool_select] = ux_scope_editor_select,
    [ux_tool_area]   = ux_scope_editor_area,
    [ux_tool_brush]  = ux_scope_editor_brush,
    [ux_tool_path]   = ux_scope_editor_path,
    [ux_tool_wall]   = ux_scope_editor_wall,
    [ux_tool_portal] = ux_scope_editor_portal,
    [ux_tool_object] = ux_scope_editor_object,
    [ux_tool_text]   = ux_scope_editor_text,
    [ux_tool_light]  = ux_scope_editor_light,
};

struct ux_editor
{
    uint32_t map_gen, hist_gen, view_gen;

    enum ux_assets_pin assets_pin;
    enum ux_view last_left, last_right;
    bool restore_tool_drawer;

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

    struct strbuf title_cache;
    bool title_init;

    struct ux_new_map *new_map;
    struct ux_prefs *prefs;
};


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static void ux_editor_sync_scopes(const struct ux_editor *)
{
    if (!ui_scope_is_active(ux_scope_editor)) return;
    ui_scope_set_mode(ux_editor_tool_scopes[session_tool()]);
    if (session_ruler()) ui_scope_push(ux_scope_editor_ruler);
    if (session_picking_level_bg()) ui_scope_push(ux_scope_editor_pick);
}

static void ux_editor_sync_title(struct ux_editor *ed)
{
    const struct map *m = session_map();
    if (!ed || !m) return;

    const struct map_level *lvl = map_active_level_c(m);
    struct str map_name = strbuf_str(&m->name);
    struct str lvl_name = lvl ? strbuf_str(&lvl->name) : str_lit("Level 1");
    const char *dirty_mark = session_dirty() ? " *" : "";

    locus_cleanup(strbuf_free) struct strbuf next = {0};
    strbuf_setf(&next, "%.*s%s \xe2\x80\x94 %.*s \xe2\x80\x94 Locus",
            str_fmt(map_name), dirty_mark, str_fmt(lvl_name));

    if (!ed->title_init || !str_eq(strbuf_str(&next), strbuf_str(&ed->title_cache))) {
        strbuf_set(&ed->title_cache, strbuf_str(&next));
        ed->title_init = true;
        engine_set_title(strbuf_cstr(&ed->title_cache));
    }
}

static inline uint32_t ux_editor_next_gen(uint32_t g)
{
    return (g + 1U) ? (g + 1U) : 1U;
}

static inline void ux_editor_bump_view(struct ux_editor *ed)
{
    ed->view_gen = ux_editor_next_gen(ed->view_gen);
    engine_redraw();
}

static void ux_editor_on_session_change(uint32_t topics)
{
    struct ux_editor *ed = ux_editor();
    constexpr uint32_t map_mask = session_topic_map_meta
        | session_topic_levels
        | session_topic_layers
        | session_topic_entities;

    if (topics & map_mask)
        ed->map_gen = ux_editor_next_gen(ed->map_gen);
    if (topics & session_topic_history)
        ed->hist_gen = ux_editor_next_gen(ed->hist_gen);
    if (topics & ~(map_mask | session_topic_history | session_topic_cursor))
        ed->view_gen = ux_editor_next_gen(ed->view_gen);

    if (topics & (map_mask | session_topic_history))
        ux_editor_sync_title(ed);
    if (topics & (session_topic_tool | session_topic_pick | session_topic_viewport)) {
        if (!session_ruler()) ed->ruler_drag.active = false;
        ux_editor_sync_scopes(ed);
    }
}

static void ux_editor_sync_assets(struct ux_editor *ed)
{
    enum session_tool tool = session_tool();
    const struct session_tool_info *meta = session_tool_info(tool);
    bool backed = session_tool_is_asset_backed(tool);
    bool want_open = backed
        ? (ed->assets_pin != ux_assets_pin_closed)
        : (ed->assets_pin == ux_assets_pin_open);

    if (backed) ux_assets_set_context(meta->assets_ctx, meta->assets_kind);
    else if (want_open) ux_assets_set_context(str_nil(), asset_kind_nil);

    bool is_open = (ux_slot(ux_slot_right) == ux_view_assets);
    if (want_open && !is_open)
        ux_show_slot(ux_view_assets, ux_slot_right);
    else if (!want_open && is_open)
        ux_hide(ux_view_assets);
    ed->last_right = ux_slot(ux_slot_right);
}

static void ux_editor_reconcile_drawers(struct ux_editor *ed)
{
    bool changed = false;

    enum ux_view cur_right = ux_slot(ux_slot_right);
    if (ed->last_right == ux_view_assets && cur_right != ux_view_assets) {
        ed->assets_pin = session_tool_is_asset_backed(session_tool())
            ? ux_assets_pin_closed
            : ux_assets_pin_auto;
        changed = true;
    }
    ed->last_right = cur_right;

    if (session_picking_level_bg() && (cur_right != ux_view_assets || !ux_assets_is_picking())) {
        session_pick_cancel();
        ux_assets_end_pick();
        ux_editor_sync_scopes(ed);
        changed = true;
    }

    enum ux_view cur_left = ux_slot(ux_slot_left);
    if (cur_left != ed->last_left) {
        if (ed->last_left == ux_view_map
                || ed->last_left == ux_view_scene
                || ed->last_left == ux_view_history)
            ed->restore_tool_drawer = false;
        ed->last_left = cur_left;
        changed = true;
    }

    if (changed) ux_editor_bump_view(ed);
}

static void ux_editor_poll_bg_pick(struct ux_editor *ed)
{
    if (!session_picking_level_bg()) return;

    asset_id aid = asset_id_nil;
    enum ux_assets_pick_ev ev = ux_assets_poll_pick(&aid);
    switch (ev)
    {
    case ux_assets_pick_ev_preview: {
        if (session_pick_preview_asset(aid)) {
            ux_assets_set_pick_can_apply(session_pick_can_apply());
            ux_editor_bump_view(ed);
        }
        break;
    }
    case ux_assets_pick_ev_apply: {
        if (aid) (void) session_pick_preview_asset(aid);
        ux_editor_apply_level_bg_pick();
        break;
    }
    case ux_assets_pick_ev_cancel: {
        ux_editor_cancel_level_bg_pick();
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
    *ed = (struct ux_editor) {
        .map_gen = session_map_gen(),
        .hist_gen = session_hist_gen(),
        .view_gen = session_view_gen(),
        .assets_pin = ux_assets_pin_auto,
    };

    *state = (struct ux_view_state) {
        .state = ed,
        .view = ux_view_editor,
        .slots = ux_slot_back,
        .fn = {
            .free = ux_editor_free,
            .show = ux_editor_show,
            .hide = ux_editor_hide,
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
    ux_new_map_free(ed);
    ux_prefs_free(ed);
    ux_editor_blur_free(ed);
    strbuf_free(&ed->title_cache);
    mem_free(ed);
}

static void ux_editor_show(void *state)
{
    struct ux_editor *ed = state;
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
    if (session_picking_level_bg()) {
        session_pick_cancel();
        ux_assets_end_pick();
    }
    if (ux_slot(ux_slot_left) == ux_view_nil)
        ed->restore_tool_drawer = false;
    ed->last_left = ux_slot(ux_slot_left);
    ed->last_right = ux_slot(ux_slot_right);
    ux_editor_sync_scopes(ed);
    ux_editor_sync_title(ed);
    ux_editor_bump_view(ed);
}

static void ux_editor_hide(void *state)
{
    struct ux_editor *ed = state;
    ux_new_map_close(ed);
    ux_prefs_close(ed);
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
    if (session_picking_level_bg()) {
        session_pick_cancel();
        ux_assets_end_pick();
    }
}

static void ux_editor_event(void *state)
{
    struct ux_editor *ed = state;
    ux_editor_reconcile_drawers(ed);
    ux_editor_poll_bg_pick(ed);
    ux_editor_canvas_event(ed);
}

static void ux_editor_render(void *state, struct rect area)
{
    struct ux_editor *ed = state;
    ux_editor_reconcile_drawers(ed);
    session_set_canvas_rect(area);
    ux_editor_canvas_render(ed, area);
}

static struct rect ux_editor_elem(void *state, struct str elem)
{
    const struct ux_editor *ed = state;
    struct rect r = ux_new_map_elem(ed, elem);
    if (!rect_is_nil(r)) return r;
    r = ux_prefs_elem(ed, elem);
    if (!rect_is_nil(r)) return r;

    if (str_eq(elem, str_lit("canvas")) || str_eq(elem, str_lit("panel")))
        return ux_editor_canvas_rect(ed);
    return rect_nil();
}

static void ux_editor_elem_list(void *state, ui_id_arr *out)
{
    const struct ux_editor *ed = state;
    struct rect r = ux_editor_canvas_rect(ed);
    if (r.w > 0 && r.h > 0) arr_push(out, "canvas");
    ux_new_map_elem_list(ed, out);
    ux_prefs_elem_list(ed, out);
}


// -----------------------------------------------------------------------------
// public state, tool & drawer orchestration
// -----------------------------------------------------------------------------

struct ux_editor *ux_editor(void)        { return ux_state(ux_view_editor); }
struct map *ux_editor_map(void)          { return session_map(); }
struct hist_tree *ux_editor_hist(void)   { return session_hist(); }
bool ux_editor_dirty(void)               { return session_dirty(); }
uint32_t ux_editor_map_gen(void)         { return ux_editor()->map_gen; }
uint32_t ux_editor_hist_gen(void)        { return ux_editor()->hist_gen; }
uint32_t ux_editor_view_gen(void)        { return ux_editor()->view_gen; }
enum ux_tool ux_editor_tool(void)        { return (enum ux_tool) session_tool(); }
enum ux_assets_pin ux_editor_assets_pin(void) { return ux_editor()->assets_pin; }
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
    ux_editor_reconcile_drawers(ed);

    ed->ruler_drag.active = false;
    if (session_picking_level_bg()) ux_assets_end_pick();

    enum session_tool prev = session_tool();
    session_set_tool((enum session_tool) tool);

    if (from_rail_click) {
        if ((enum ux_tool) prev == tool) {
            if (ux_slot(ux_slot_left) == ux_view_tool) ux_hide(ux_view_tool);
            else ux_show_slot(ux_view_tool, ux_slot_left);
            ed->last_left = ux_slot(ux_slot_left);
            ed->restore_tool_drawer = false;
            ui_focus_reset();
            ux_editor_sync_scopes(ed);
            ux_editor_bump_view(ed);
            return;
        }

        ux_show_slot(ux_view_tool, ux_slot_left);
        ed->last_left = ux_slot(ux_slot_left);
        ed->restore_tool_drawer = false;
    }

    ux_editor_sync_scopes(ed);
    ux_editor_sync_assets(ed);
    ui_focus_reset();
    ux_editor_bump_view(ed);
}

void ux_editor_toggle_left_drawer(enum ux_view drawer_view)
{
    struct ux_editor *ed = ux_editor();
    if (!ux_view_exists(drawer_view)) return;
    ux_editor_reconcile_drawers(ed);

    enum ux_view cur = ux_slot(ux_slot_left);

    if (cur == drawer_view) {
        if (ed->restore_tool_drawer && ux_view_exists(ux_view_tool))
            ux_show_slot(ux_view_tool, ux_slot_left);
        else
            ux_hide(drawer_view);
        ed->restore_tool_drawer = false;
    }
    else {
        if (cur != ux_view_map && cur != ux_view_scene && cur != ux_view_history)
            ed->restore_tool_drawer = (cur == ux_view_tool);
        ux_show_slot(drawer_view, ux_slot_left);
    }

    ed->last_left = ux_slot(ux_slot_left);
    ui_focus_reset();
    ux_editor_bump_view(ed);
}

void ux_editor_toggle_assets_drawer(void)
{
    struct ux_editor *ed = ux_editor();
    ux_editor_reconcile_drawers(ed);

    bool is_open = (ux_slot(ux_slot_right) == ux_view_assets);
    bool backed = session_tool_is_asset_backed(session_tool());
    if (session_picking_level_bg()) {
        session_pick_cancel();
        ux_assets_end_pick();
        ux_editor_sync_scopes(ed);
    }

    if (is_open) {
        ed->assets_pin = backed ? ux_assets_pin_closed : ux_assets_pin_auto;
        ux_hide(ux_view_assets);
        ed->last_right = ux_slot(ux_slot_right);
    }
    else {
        ed->assets_pin = backed ? ux_assets_pin_auto : ux_assets_pin_open;
        ux_editor_sync_assets(ed);
    }
    ui_focus_reset();
    ux_editor_bump_view(ed);
}

void ux_editor_begin_level_bg_pick(map_id level_id)
{
    struct ux_editor *ed = ux_editor();
    if (session_ruler()) ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
    if (!session_pick_begin_level_bg(level_id)) return;

    struct session_pick_preview prev = {0};
    (void) session_pick_level_bg_preview(level_id, &prev);

    if (ux_slot(ux_slot_right) != ux_view_assets)
        ux_show_slot(ux_view_assets, ux_slot_right);
    ed->last_right = ux_slot(ux_slot_right);
    ux_assets_begin_pick((struct ux_assets_pick_opts) {
        .context = str_lit("level_bg"),
        .default_kind = asset_kind_floor,
        .target_label = session_pick_target_label(),
        .initial_asset = prev.asset_id,
    });
    ux_assets_set_pick_can_apply(session_pick_can_apply());
    ux_editor_sync_scopes(ed);
    ux_editor_bump_view(ed);
}

void ux_editor_apply_level_bg_pick(void)
{
    struct ux_editor *ed = ux_editor();
    if (!session_pick_apply()) return;

    ux_assets_end_pick();
    ux_editor_sync_scopes(ed);
    ux_editor_sync_assets(ed);
    ux_editor_bump_view(ed);
}

void ux_editor_cancel_level_bg_pick(void)
{
    struct ux_editor *ed = ux_editor();
    if (!session_picking_level_bg()) return;

    session_pick_cancel();
    ux_assets_end_pick();
    ux_editor_sync_scopes(ed);
    ux_editor_sync_assets(ed);
    ux_editor_bump_view(ed);
}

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
    bool was_picking = session_picking_level_bg();
    session_reset_map(owned_map);
    ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
    if (was_picking) {
        ux_assets_end_pick();
        ux_editor_sync_scopes(ed);
        ux_editor_sync_assets(ed);
    }
    ui_focus_reset();
    ux_editor_bump_view(ed);
}

static struct ux_editor *ux_editor_ensure_active(void)
{
    struct ux_editor *ed = ux_editor();
    if (ux_slot(ux_slot_back) != ux_view_editor)
        ux_show(ux_view_editor);
    return ed;
}

void ux_editor_open_new_map(void)       { ux_new_map_open(ux_editor_ensure_active()); }
void ux_editor_open_prefs(void)         { ux_prefs_open(ux_editor_ensure_active(), 1U); }
void ux_editor_open_prefs_presets(void) { ux_prefs_open(ux_editor_ensure_active(), 2U); }
void ux_editor_open_prefs_layers(void)  { ux_prefs_open(ux_editor_ensure_active(), 3U); }

void ux_editor_set_cfg_path(struct str path) { session_set_cfg_path(path); }
enum map_unit_system ux_editor_unit_system(void) { return session_unit_system(); }
const struct map_preset_cfg *ux_editor_presets(void) { return session_presets(); }
bool ux_editor_upsert_preset(const struct map_preset_def *def) { return session_upsert_preset(def); }
const map_layer_def_arr *ux_editor_default_layers(void) { return session_default_layers(); }
