/* editor.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// forward declarations & constants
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

// 1.0 zoom (100%) == 64 DIP/cell; default 0.75 == 48 DIP/cell; clamped [4..512] DIP/cell.
constexpr double ux_editor_base_px_per_cell    = 64.0;
constexpr double ux_editor_default_px_per_cell = 48.0;
constexpr double ux_editor_min_px_per_cell     = 4.0;
constexpr double ux_editor_max_px_per_cell     = 512.0;
constexpr double ux_editor_default_zoom = ux_editor_default_px_per_cell / ux_editor_base_px_per_cell;
constexpr double ux_editor_min_zoom     = ux_editor_min_px_per_cell / ux_editor_base_px_per_cell;
constexpr double ux_editor_max_zoom     = ux_editor_max_px_per_cell / ux_editor_base_px_per_cell;

struct ux_editor_tool_meta
{
    struct str assets_ctx;
    enum asset_kind assets_kind;
    ui_scope_t scope;
};

static const struct ux_editor_tool_meta ux_editor_tools[ux_tool_len] = {
    [ux_tool_select] = { {0},               asset_kind_nil,    ux_scope_editor_select },
    [ux_tool_area]   = { str_lit("area"),   asset_kind_floor,  ux_scope_editor_area   },
    [ux_tool_brush]  = { str_lit("brush"),  asset_kind_floor,  ux_scope_editor_brush  },
    [ux_tool_path]   = { str_lit("path"),   asset_kind_path,   ux_scope_editor_path   },
    [ux_tool_wall]   = { str_lit("wall"),   asset_kind_wall,   ux_scope_editor_wall   },
    [ux_tool_portal] = { str_lit("portal"), asset_kind_portal, ux_scope_editor_portal },
    [ux_tool_object] = { str_lit("object"), asset_kind_object, ux_scope_editor_object },
    [ux_tool_text]   = { {0},               asset_kind_nil,    ux_scope_editor_text   },
    [ux_tool_light]  = { str_lit("light"),  asset_kind_light,  ux_scope_editor_light  },
};

struct ux_editor
{
    struct map *map;
    struct hist_tree *hist;
    uint32_t map_gen, hist_gen, view_gen;

    enum ux_tool tool;
    enum ux_assets_pin assets_pin;
    enum ux_view last_left, last_right;
    bool restore_tool_drawer;

    struct
    {
        map_id level_id;
        asset_id asset_id;
        struct strbuf uri;
        struct strbuf name;
        uint32_t w, h;
        double scale;
        struct rgba tint;
        bool has_asset;
    } bg_pick;

    bool snap;
    bool grid;
    bool lighting;
    bool ruler;
    bool coords_on_cursor;
    bool highlight_active;

    struct rect canvas_rect;
    struct { struct pt center; double zoom; } cam;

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

    struct map_preset_cfg presets;
    map_layer_def_arr default_layers;
    struct strbuf cfg_path;
    struct ux_new_map *new_map;
    struct ux_prefs *prefs;
};


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static void ux_editor_sync_scopes(const struct ux_editor *ed)
{
    if (!ui_scope_is_active(ux_scope_editor)) return;
    ui_scope_set_mode(ux_editor_tools[ed->tool].scope);
    if (ed->ruler) ui_scope_push(ux_scope_editor_ruler);
    if (ed->bg_pick.level_id) ui_scope_push(ux_scope_editor_pick);
}

static void ux_editor_sync_title(struct ux_editor *ed)
{
    if (!ed || !ed->map) return;

    const struct map_level *lvl = map_active_level_c(ed->map);
    struct str map_name = strbuf_str(&ed->map->name);
    struct str lvl_name = lvl ? strbuf_str(&lvl->name) : str_lit("Level 1");
    const char *dirty_mark = ux_editor_dirty() ? " *" : "";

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

static inline void ux_editor_bump_map(struct ux_editor *ed, bool hist_changed)
{
    ed->map_gen = ux_editor_next_gen(ed->map_gen);
    if (hist_changed) ed->hist_gen = ux_editor_next_gen(ed->hist_gen);
    ux_editor_sync_title(ed);
    engine_redraw();
}

static bool ux_editor_resolve_cfg_path(const struct ux_editor *ed, struct strbuf *out)
{
    strbuf_clear(out);
    if (ed && !strbuf_empty(&ed->cfg_path)) {
        strbuf_set(out, strbuf_str(&ed->cfg_path));
        return true;
    }
    if (!engine_is_headless() && engine_has_gl())
        return map_config_path(out);
    return false;
}

static void ux_editor_load_cfg(struct ux_editor *ed)
{
    map_preset_cfg_default(&ed->presets);
    map_layer_cfg_default(&ed->default_layers);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    if (ux_editor_resolve_cfg_path(ed, &cfg_path)) {
        (void) map_preset_cfg_load(&ed->presets, strbuf_str(&cfg_path));
        (void) map_layer_cfg_load(&ed->default_layers, strbuf_str(&cfg_path));
    }
}

static bool ux_editor_save_cfg(const struct ux_editor *ed)
{
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    if (!ux_editor_resolve_cfg_path(ed, &cfg_path)) return true;

    struct str path = strbuf_str(&cfg_path);
    return map_preset_cfg_save(&ed->presets, path)
        && map_layer_cfg_save(&ed->default_layers, path);
}

static struct map *ux_editor_alloc_default_map(const struct ux_editor *ed)
{
    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_cfg_resolve_default(&ed->presets);
    return map_alloc((struct map_opts) {
        .name = str_lit("Untitled"),
        .grid = map_grid_from_preset_def(&def),
        .default_layers = ed->default_layers.v,
        .default_layers_len = ed->default_layers.len,
    });
}

static void ux_editor_sync_assets(struct ux_editor *ed)
{
    const struct ux_editor_tool_meta *meta = &ux_editor_tools[ed->tool];
    bool backed = ux_editor_tool_is_asset_backed(ed->tool);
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

static void ux_editor_bg_pick_clear(struct ux_editor *ed);

static void ux_editor_reconcile_drawers(struct ux_editor *ed)
{
    bool changed = false;

    enum ux_view cur_right = ux_slot(ux_slot_right);
    if (ed->last_right == ux_view_assets && cur_right != ux_view_assets) {
        ed->assets_pin = ux_editor_tool_is_asset_backed(ed->tool)
            ? ux_assets_pin_closed
            : ux_assets_pin_auto;
        changed = true;
    }
    ed->last_right = cur_right;

    if (ed->bg_pick.level_id && (cur_right != ux_view_assets || !ux_assets_is_picking())) {
        ux_editor_bg_pick_clear(ed);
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

static void ux_editor_bg_pick_clear(struct ux_editor *ed)
{
    ed->bg_pick.level_id = map_id_nil;
    ed->bg_pick.asset_id = asset_id_nil;
    strbuf_clear(&ed->bg_pick.uri);
    strbuf_clear(&ed->bg_pick.name);
    ed->bg_pick.w = 0;
    ed->bg_pick.h = 0;
    ed->bg_pick.scale = 1.0;
    ed->bg_pick.tint = rgba_white();
    ed->bg_pick.has_asset = false;
}

static void ux_editor_bg_pick_set_asset(struct ux_editor *ed, asset_id aid)
{
    struct assets_db *db = ux_assets_db();
    struct assets_info info = {0};
    if (!db || !aid || !assets_db_info(db, aid, &info)) return;

    ed->bg_pick.asset_id = aid;
    strbuf_set(&ed->bg_pick.uri, info.uri);
    strbuf_set(&ed->bg_pick.name, info.name);
    ed->bg_pick.w = info.w;
    ed->bg_pick.h = info.h;
    ed->bg_pick.has_asset = true;
    ux_assets_set_pick_can_apply(true);
    ux_editor_bump_view(ed);
}

static void ux_editor_poll_bg_pick(struct ux_editor *ed)
{
    if (!ed->bg_pick.level_id) return;

    asset_id aid = asset_id_nil;
    enum ux_assets_pick_ev ev = ux_assets_poll_pick(&aid);
    switch (ev)
    {
    case ux_assets_pick_ev_preview: {
        ux_editor_bg_pick_set_asset(ed, aid);
        break;
    }
    case ux_assets_pick_ev_apply: {
        if (aid) ux_editor_bg_pick_set_asset(ed, aid);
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
        .map_gen = 1U,
        .hist_gen = 1U,
        .view_gen = 1U,
        .tool = ux_tool_select,
        .assets_pin = ux_assets_pin_auto,
        .snap = true,
        .grid = true,
        .cam = { .zoom = ux_editor_default_zoom },
    };
    ux_editor_load_cfg(ed);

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
    ux_editor_reset_map(nullptr);
}

static void ux_editor_free(void *state)
{
    struct ux_editor *ed = state;
    ux_new_map_free(ed);
    ux_prefs_free(ed);
    ux_editor_blur_free(ed);
    hist_free(ed->hist);
    map_free(ed->map);
    map_preset_cfg_free(&ed->presets);
    map_layer_def_arr_free(&ed->default_layers);
    strbuf_free(&ed->cfg_path);
    strbuf_free(&ed->title_cache);
    strbuf_free(&ed->bg_pick.uri);
    strbuf_free(&ed->bg_pick.name);
    mem_free(ed);
}

static void ux_editor_show(void *state)
{
    struct ux_editor *ed = state;
    ed->pan = (typeof(ed->pan)) {0};
    ed->ruler_drag.active = false;
    ux_editor_bg_pick_clear(ed);
    ux_assets_end_pick();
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
    ux_editor_bg_pick_clear(ed);
    ux_assets_end_pick();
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
    ed->canvas_rect = area;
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
struct map *ux_editor_map(void)          { return ux_editor()->map; }
struct hist_tree *ux_editor_hist(void)   { return ux_editor()->hist; }
bool ux_editor_dirty(void)               { struct ux_editor *ed = ux_editor(); return ed->hist && hist_is_dirty(ed->hist); }
uint32_t ux_editor_map_gen(void)         { return ux_editor()->map_gen; }
uint32_t ux_editor_hist_gen(void)        { return ux_editor()->hist_gen; }
uint32_t ux_editor_view_gen(void)        { return ux_editor()->view_gen; }
enum ux_tool ux_editor_tool(void)        { return ux_editor()->tool; }
enum ux_assets_pin ux_editor_assets_pin(void) { return ux_editor()->assets_pin; }
map_id ux_editor_picking_level_bg(void)  { return ux_editor()->bg_pick.level_id; }

bool ux_editor_tool_is_asset_backed(enum ux_tool tool)
{
    assert(tool < ux_tool_len);
    return ux_editor_tools[tool].assets_kind != asset_kind_nil;
}

void ux_editor_set_tool(enum ux_tool tool, bool from_rail_click)
{
    struct ux_editor *ed = ux_editor();
    assert(tool < ux_tool_len);
    ux_editor_reconcile_drawers(ed);

    if (ed->ruler) ed->ruler = false;
    ed->ruler_drag.active = false;
    if (ed->bg_pick.level_id) {
        ux_editor_bg_pick_clear(ed);
        ux_assets_end_pick();
    }

    if (from_rail_click) {
        if (tool == ed->tool) {
            if (ux_slot(ux_slot_left) == ux_view_tool) ux_hide(ux_view_tool);
            else ux_show_slot(ux_view_tool, ux_slot_left);
            ed->last_left = ux_slot(ux_slot_left);
            ed->restore_tool_drawer = false;
            ui_focus_reset();
            ux_editor_sync_scopes(ed);
            ux_editor_bump_view(ed);
            return;
        }

        ed->tool = tool;
        ux_show_slot(ux_view_tool, ux_slot_left);
        ed->last_left = ux_slot(ux_slot_left);
        ed->restore_tool_drawer = false;
    }
    else {
        ed->tool = tool;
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
    bool backed = ux_editor_tool_is_asset_backed(ed->tool);
    if (ed->bg_pick.level_id) {
        ux_editor_bg_pick_clear(ed);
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
    const struct map_level *lvl = map_level_c(ed->map, level_id);
    if (!lvl) return;

    if (ed->ruler) {
        ed->ruler = false;
        ed->ruler_drag = (typeof(ed->ruler_drag)) {0};
    }

    ux_editor_bg_pick_clear(ed);
    ed->bg_pick.level_id = lvl->id;
    ed->bg_pick.scale = lvl->bg.scale;
    ed->bg_pick.tint = lvl->bg.tint;
    ed->bg_pick.has_asset = !strbuf_empty(&lvl->bg.asset.uri);
    if (ed->bg_pick.has_asset) {
        struct str uri = strbuf_str(&lvl->bg.asset.uri);
        asset_id aid = lvl->bg.asset.asset_id ? lvl->bg.asset.asset_id : assets_uri_id(uri);
        ed->bg_pick.asset_id = aid;
        strbuf_set(&ed->bg_pick.uri, uri);
        ed->bg_pick.w = lvl->bg.asset.w;
        ed->bg_pick.h = lvl->bg.asset.h;

        struct assets_db *db = ux_assets_db();
        struct assets_info info = {0};
        if (db && aid && assets_db_info(db, aid, &info))
            strbuf_set(&ed->bg_pick.name, info.name);
        else
            strbuf_set(&ed->bg_pick.name, uri);
    }

    size_t ix = map_level_index(ed->map, lvl->id);
    locus_cleanup(strbuf_free) struct strbuf target = {0};
    strbuf_setf(&target, "L%zu: %.*s \xc2\xb7 Floor",
            (ix == SIZE_MAX ? 0U : ix) + 1U, str_fmt(strbuf_str(&lvl->name)));

    if (ux_slot(ux_slot_right) != ux_view_assets)
        ux_show_slot(ux_view_assets, ux_slot_right);
    ed->last_right = ux_slot(ux_slot_right);
    ux_assets_begin_pick((struct ux_assets_pick_opts) {
        .context = str_lit("level_bg"),
        .default_kind = asset_kind_floor,
        .target_label = strbuf_str(&target),
        .initial_asset = ed->bg_pick.asset_id,
    });
    ux_assets_set_pick_can_apply(ed->bg_pick.has_asset);
    ux_editor_sync_scopes(ed);
    ux_editor_bump_view(ed);
}

void ux_editor_apply_level_bg_pick(void)
{
    struct ux_editor *ed = ux_editor();
    if (!ed->bg_pick.level_id || !ed->bg_pick.has_asset) return;

    map_id level_id = ed->bg_pick.level_id;
    locus_cleanup(strbuf_free) struct strbuf uri = strbuf_clone(&ed->bg_pick.uri);
    uint32_t w = ed->bg_pick.w;
    uint32_t h = ed->bg_pick.h;
    double scale = ed->bg_pick.scale;
    struct rgba tint = ed->bg_pick.tint;

    ux_editor_bg_pick_clear(ed);
    ux_assets_end_pick();

    const struct map_level *lvl = map_level_c(ed->map, level_id);
    if (lvl) {
        (void) ux_editor_set_level_bg(
                level_id, strbuf_str(&uri), w, h, scale, tint, lvl->bg.blur_below, 0);
    }

    ux_editor_sync_scopes(ed);
    ux_editor_sync_assets(ed);
    ux_editor_bump_view(ed);
}

void ux_editor_cancel_level_bg_pick(void)
{
    struct ux_editor *ed = ux_editor();
    if (!ed->bg_pick.level_id) return;

    ux_editor_bg_pick_clear(ed);
    ux_assets_end_pick();
    ux_editor_sync_scopes(ed);
    ux_editor_sync_assets(ed);
    ux_editor_bump_view(ed);
}

bool ux_editor_level_bg_preview(map_id level_id, struct ux_level_bg_preview *out)
{
    if (out) *out = (struct ux_level_bg_preview) {0};
    const struct ux_editor *ed = ux_editor();
    if (!level_id || ed->bg_pick.level_id != level_id) return false;

    if (out) {
        *out = (struct ux_level_bg_preview) {
            .active = true,
            .has_asset = ed->bg_pick.has_asset,
            .asset_id = ed->bg_pick.asset_id,
            .name = strbuf_str(&ed->bg_pick.name),
            .uri = strbuf_str(&ed->bg_pick.uri),
            .w = ed->bg_pick.w,
            .h = ed->bg_pick.h,
            .scale = ed->bg_pick.scale,
            .tint = ed->bg_pick.tint,
        };
    }
    return true;
}

void ux_editor_set_level_bg_preview_props(double scale, struct rgba tint)
{
    struct ux_editor *ed = ux_editor();
    if (!ed->bg_pick.level_id || !f64_is_pos(scale)) return;

    ed->bg_pick.scale = locus_bound(scale, 0.1, 8.0);
    ed->bg_pick.tint = tint;
    ux_editor_bump_view(ed);
}

bool ux_editor_set_active_level(map_id level_id)
{
    struct ux_editor *ed = ux_editor();
    if (!ed->map) return false;
    if (ed->map->active_level == level_id) return true;
    if (!map_set_active_level(ed->map, level_id)) return false;
    if (ed->bg_pick.level_id) ux_editor_cancel_level_bg_pick();
    ux_editor_bump_map(ed, false);
    return true;
}

bool ux_editor_set_active_layer(map_id layer_id)
{
    struct ux_editor *ed = ux_editor();
    if (!ed->map) return false;
    struct map_level *lvl = map_active_level(ed->map);
    if (lvl && lvl->active_layer == layer_id) return true;
    if (!map_set_active_layer(ed->map, layer_id)) return false;
    ux_editor_bump_map(ed, false);
    return true;
}

void ux_editor_reset_map(struct map *owned_map)
{
    struct ux_editor *ed = ux_editor();

    struct map *next_map = owned_map ? owned_map : ux_editor_alloc_default_map(ed);
    assert(map_validate(next_map));

    hist_free(ed->hist);
    map_free(ed->map);
    ed->map = next_map;
    ed->hist = hist_alloc((struct hist_opts) { .root_label = str_lit("New Map") });
    if (ed->bg_pick.level_id) {
        ux_editor_bg_pick_clear(ed);
        ux_assets_end_pick();
        ux_editor_sync_scopes(ed);
        ux_editor_sync_assets(ed);
    }
    ed->ruler_drag = (typeof(ed->ruler_drag)) {0};

    ed->cam.center = make_pt(0.5 * (double) ed->map->grid.w, 0.5 * (double) ed->map->grid.h);
    ed->cam.zoom = ux_editor_default_zoom;

    ui_focus_reset();
    ux_editor_bump_map(ed, true);
    ux_editor_bump_view(ed);
}

static struct ux_editor *ux_editor_ensure_active(void)
{
    struct ux_editor *ed = ux_editor();
    if (ux_slot(ux_slot_back) != ux_view_editor)
        ux_show(ux_view_editor);
    return ed;
}

void ux_editor_open_new_map(void)
{
    ux_new_map_open(ux_editor_ensure_active());
}

void ux_editor_open_prefs(void)
{
    ux_prefs_open(ux_editor_ensure_active(), 1U);
}

void ux_editor_open_prefs_presets(void)
{
    ux_prefs_open(ux_editor_ensure_active(), 2U);
}

void ux_editor_open_prefs_layers(void)
{
    ux_prefs_open(ux_editor_ensure_active(), 3U);
}

void ux_editor_set_cfg_path(struct str path)
{
    struct ux_editor *ed = ux_editor();
    strbuf_set(&ed->cfg_path, path);
    ux_editor_load_cfg(ed);
    if (ed->map)
        map_layer_def_arr_copy(&ed->map->default_layers, &ed->default_layers);
    ux_editor_bump_view(ed);
}

enum map_unit_system ux_editor_unit_system(void)
{
    return ux_editor()->presets.units;
}

const struct map_preset_cfg *ux_editor_presets(void)
{
    return &ux_editor()->presets;
}

bool ux_editor_upsert_preset(const struct map_preset_def *def)
{
    struct ux_editor *ed = ux_editor();
    if (!def) return false;
    if (!map_preset_cfg_upsert(&ed->presets, def)) return false;
    (void) ux_editor_save_cfg(ed);
    ux_editor_bump_view(ed);
    return true;
}

const map_layer_def_arr *ux_editor_default_layers(void)
{
    return &ux_editor()->default_layers;
}
