/* session.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & tables
// -----------------------------------------------------------------------------

static const struct session_tool_info session_tools[session_tool_len] = {
    [session_tool_select] = { str_lit("Select"), {0},               asset_kind_nil,    true  },
    [session_tool_area]   = { str_lit("Area"),   str_lit("area"),   asset_kind_floor,  true  },
    [session_tool_brush]  = { str_lit("Brush"),  str_lit("brush"),  asset_kind_floor,  false },
    [session_tool_path]   = { str_lit("Path"),   str_lit("path"),   asset_kind_path,   true  },
    [session_tool_wall]   = { str_lit("Wall"),   str_lit("wall"),   asset_kind_wall,   true  },
    [session_tool_portal] = { str_lit("Portal"), str_lit("portal"), asset_kind_portal, false },
    [session_tool_object] = { str_lit("Object"), str_lit("object"), asset_kind_object, false },
    [session_tool_text]   = { str_lit("Text"),   {0},               asset_kind_nil,    true  },
    [session_tool_light]  = { str_lit("Light"),  str_lit("light"),  asset_kind_light,  false },
};

static struct
{
    bool init;
    bool user_cfg;
    struct strbuf cfg_path;
    void (*on_change)(uint32_t topics, void *ctx);
    void (*on_log)(uint8_t status_type, struct str msg, void *ctx);
    void *ctx;

    struct { uint32_t map, hist, view; } gen;

    struct map *map;
    struct hist_tree *hist;
    struct map_preset_cfg presets;
    map_layer_def_arr default_layers;

    enum session_tool tool;

    struct
    {
        bool snap;
        bool grid;
        bool lighting;
        bool ruler;
        bool coords_on_cursor;
        bool highlight_active;
    } toggles;

    struct rect canvas_rect;
    struct { struct pt center; double zoom; } cam;
    struct { struct pt world; bool in_canvas; } cursor;

    struct
    {
        struct assets_db *db;
        uint32_t last_db_gen;
        struct strbuf assets_ctx;
        enum asset_kind assets_default_kind;
        asset_id selected_asset;

        struct
        {
            map_id level_id;
            asset_id asset_id;
            struct strbuf uri;
            struct strbuf name;
            struct strbuf target_label;
            uint32_t w, h;
            double scale;
            struct rgba tint;
            bool has_asset;
        } bg_pick;
    } assets;
} sess = {0};

static void session_pick_clear(void);
static void session_restore_tool_assets_ctx(void);


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static inline uint32_t session_next_gen(uint32_t g)
{
    return (g + 1U) ? (g + 1U) : 1U;
}

static bool session_resolve_cfg_path(struct strbuf *out)
{
    strbuf_clear(out);
    if (!strbuf_empty(&sess.cfg_path)) {
        strbuf_set(out, strbuf_str(&sess.cfg_path));
        return true;
    }
    if (sess.user_cfg) return map_config_path(out);
    return false;
}

static void session_load_cfg(void)
{
    map_preset_cfg_default(&sess.presets);
    map_layer_cfg_default(&sess.default_layers);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    if (session_resolve_cfg_path(&cfg_path)) {
        (void) map_preset_cfg_load(&sess.presets, strbuf_str(&cfg_path));
        (void) map_layer_cfg_load(&sess.default_layers, strbuf_str(&cfg_path));
    }
}

static bool session_save_cfg_forms(struct str presets_form, struct str layers_form)
{
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    if (!session_resolve_cfg_path(&cfg_path)) return true;

    struct str path = strbuf_str(&cfg_path);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;
    if (!path_is_valid(path)) {
        err("invalid config path");
        return false;
    }

    bool exists = false;
    if (!file_stat_regular(path, &exists)) return false;

    locus_cleanup(strbuf_free) struct strbuf mid_buf = {0};
    locus_cleanup(strbuf_free) struct strbuf final_buf = {0};
    if (!exists) {
        if (!config_splice_form_mem(
                    path, str_nil(), str_lit("map-presets"), presets_form, &mid_buf) ||
            !config_splice_form_mem(
                    path, strbuf_str(&mid_buf), str_lit("default-layers"), layers_form, &final_buf))
        {
            return false;
        }
        if (!final_buf.len) return true;

        struct str parent = path_parent(path);
        if (!dir_create_all(parent)) {
            errf_errno("unable to create config directory '%.*s'", str_fmt(parent));
            return false;
        }
    }
    else {
        struct mfile mf = {0};
        if (!mfile_open_opt(path, true, &mf)) {
            errf_errno("unable to open config '%.*s'", str_fmt(path));
            return false;
        }

        struct str cur = mfile_str(mf);
        bool ok = config_splice_form_mem(path, cur, str_lit("map-presets"), presets_form, &mid_buf) &&
            config_splice_form_mem(
                    path, strbuf_str(&mid_buf), str_lit("default-layers"), layers_form, &final_buf);
        bool unchanged = ok && str_eq(cur, strbuf_str(&final_buf));
        mfile_close(&mf);
        if (!ok) return false;
        if (unchanged) return true;
    }

    if (!file_write_atomic(path, final_buf.str, final_buf.len, true)) {
        errf_errno("unable to write config '%.*s'", str_fmt(path));
        return false;
    }
    return true;
}

static bool session_save_cfg(void)
{
    locus_cleanup(strbuf_free) struct strbuf presets_form = {0};
    locus_cleanup(strbuf_free) struct strbuf layers_form = {0};
    if (!map_preset_cfg_save_mem(&sess.presets, &presets_form)) return false;
    if (!map_layer_cfg_save_mem(&sess.default_layers, &layers_form)) return false;
    return session_save_cfg_forms(strbuf_str(&presets_form), strbuf_str(&layers_form));
}

static struct map *session_alloc_default_map(void)
{
    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_cfg_resolve_default(&sess.presets);
    return map_alloc((struct map_opts) {
        .name = str_lit("Untitled"),
        .grid = map_grid_from_preset_def(&def),
        .default_layers = sess.default_layers.v,
        .default_layers_len = sess.default_layers.len,
    });
}

static void session_apply_reset_map(struct map *owned, bool emit_change)
{
    if (owned && owned == sess.map) return;

    struct map *next_map = owned ? owned : session_alloc_default_map();
    assert(map_validate(next_map));

    hist_free(sess.hist);
    map_free(sess.map);
    sess.map = next_map;
    sess.hist = hist_alloc((struct hist_opts) { .root_label = str_lit("New Map") });

    uint32_t topics = session_topic_map_meta
        | session_topic_levels
        | session_topic_layers
        | session_topic_entities
        | session_topic_history
        | session_topic_viewport;

    if (sess.assets.bg_pick.level_id) {
        session_pick_clear();
        session_restore_tool_assets_ctx();
        topics |= session_topic_pick | session_topic_assets;
    }

    sess.cam.center = make_pt(0.5 * (double) sess.map->grid.w, 0.5 * (double) sess.map->grid.h);
    sess.cam.zoom = session_default_zoom;

    if (emit_change) session_emit(topics);
}


// -----------------------------------------------------------------------------
// lifecycle & hooks
// -----------------------------------------------------------------------------

void session_init(struct session_opts opts)
{
    assert(!sess.init);
    sess = (typeof(sess)) {
        .init = true,
        .user_cfg = opts.user_cfg,
        .on_change = opts.on_change,
        .on_log = opts.on_log,
        .ctx = opts.ctx,
        .gen = { .map = 1U, .hist = 1U, .view = 1U },
        .tool = session_tool_select,
        .toggles = { .snap = true, .grid = true },
        .cam = { .zoom = session_default_zoom },
    };
    if (opts.cfg_path.len) strbuf_set(&sess.cfg_path, opts.cfg_path);

    session_load_cfg();
    session_apply_reset_map(nullptr, false);

    sess.assets.db = assets_db_alloc(opts.assets);
    assert(sess.assets.db);
    sess.assets.last_db_gen = assets_db_gen(sess.assets.db);
    if (opts.scan_async) assets_db_scan_async(sess.assets.db);
}

void session_close(void)
{
    if (!sess.init) return;

    assets_db_free(sess.assets.db);
    strbuf_free(&sess.assets.assets_ctx);
    strbuf_free(&sess.assets.bg_pick.uri);
    strbuf_free(&sess.assets.bg_pick.name);
    strbuf_free(&sess.assets.bg_pick.target_label);
    hist_free(sess.hist);
    map_free(sess.map);
    map_preset_cfg_free(&sess.presets);
    map_layer_def_arr_free(&sess.default_layers);
    strbuf_free(&sess.cfg_path);

    sess = (typeof(sess)) {0};
}

bool session_initialized(void)
{
    return sess.init;
}

void session_set_hooks(
        void (*on_change)(uint32_t topics, void *ctx),
        void (*on_log)(uint8_t status_type, struct str msg, void *ctx),
        void *ctx)
{
    assert(sess.init);
    sess.on_change = on_change;
    sess.on_log = on_log;
    sess.ctx = ctx;
}

void session_emit(uint32_t topics)
{
    if (!sess.init || !topics) return;

    constexpr uint32_t map_mask = session_topic_map_meta
        | session_topic_levels
        | session_topic_layers
        | session_topic_entities;
    if (topics & map_mask) sess.gen.map = session_next_gen(sess.gen.map);
    if (topics & session_topic_history) sess.gen.hist = session_next_gen(sess.gen.hist);
    if (topics & ~(map_mask | session_topic_history | session_topic_cursor))
        sess.gen.view = session_next_gen(sess.gen.view);

    if (sess.on_change) sess.on_change(topics, sess.ctx);
}

uint32_t session_map_gen(void)  { return sess.gen.map; }
uint32_t session_hist_gen(void) { return sess.gen.hist; }
uint32_t session_view_gen(void) { return sess.gen.view; }


// -----------------------------------------------------------------------------
// tools
// -----------------------------------------------------------------------------

const struct session_tool_info *session_tool_info(enum session_tool tool)
{
    assert(tool < session_tool_len);
    return &session_tools[tool];
}

enum session_tool session_tool(void)
{
    assert(sess.init);
    return sess.tool;
}

void session_set_tool(enum session_tool tool)
{
    assert(sess.init && tool < session_tool_len);
    uint32_t topics = 0;

    if (sess.toggles.ruler) {
        sess.toggles.ruler = false;
        topics |= session_topic_viewport;
    }
    if (sess.assets.bg_pick.level_id) {
        session_pick_clear();
        topics |= session_topic_pick;
    }
    if (sess.tool != tool) {
        sess.tool = tool;
        topics |= session_topic_tool;
    }
    if (topics & session_topic_pick) {
        session_restore_tool_assets_ctx();
        topics |= session_topic_assets;
    }

    session_emit(topics);
}

bool session_tool_is_asset_backed(enum session_tool tool)
{
    return session_tool_info(tool)->assets_kind != asset_kind_nil;
}

bool session_bare_wheel_zoom(enum session_tool tool)
{
    return session_tool_info(tool)->bare_wheel_zoom;
}


// -----------------------------------------------------------------------------
// document & config
// -----------------------------------------------------------------------------

struct map *session_map(void)             { return sess.map; }
struct hist_tree *session_hist(void)      { return sess.hist; }
bool session_dirty(void)                  { return sess.hist && hist_is_dirty(sess.hist); }
enum map_unit_system session_unit_system(void) { return sess.presets.units; }
const struct map_preset_cfg *session_presets(void) { return &sess.presets; }
const map_layer_def_arr *session_default_layers(void) { return &sess.default_layers; }

void session_reset_map(struct map *owned)
{
    assert(sess.init);
    session_apply_reset_map(owned, true);
}

void session_set_cfg_path(struct str path)
{
    assert(sess.init);
    strbuf_set(&sess.cfg_path, path);
    session_load_cfg();
    if (sess.map)
        map_layer_def_arr_copy(&sess.map->default_layers, &sess.default_layers);
    session_emit(session_topic_presets);
}

bool session_upsert_preset(const struct map_preset_def *def)
{
    assert(sess.init);
    if (!def) return false;
    if (!map_preset_cfg_upsert(&sess.presets, def)) return false;
    (void) session_save_cfg();
    session_emit(session_topic_presets);
    return true;
}

bool session_apply_prefs(
        const struct map_preset_cfg *presets, const map_layer_def_arr *default_layers)
{
    assert(sess.init);
    if (!presets || !default_layers) return false;

    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr norm_layers = {0};
    map_layer_def_arr_copy(&norm_layers, default_layers);

    locus_cleanup(strbuf_free) struct strbuf presets_form = {0};
    locus_cleanup(strbuf_free) struct strbuf layers_form = {0};
    if (!map_preset_cfg_save_mem(presets, &presets_form)) return false;
    if (!map_layer_cfg_save_mem(&norm_layers, &layers_form)) return false;
    if (!session_save_cfg_forms(strbuf_str(&presets_form), strbuf_str(&layers_form)))
        return false;

    map_preset_cfg_copy(&sess.presets, presets);
    map_layer_def_arr_free(&sess.default_layers);
    sess.default_layers = norm_layers;
    norm_layers = (map_layer_def_arr) {0};
    if (sess.map)
        map_layer_def_arr_copy(&sess.map->default_layers, &sess.default_layers);

    session_emit(session_topic_presets);
    return true;
}


// -----------------------------------------------------------------------------
// viewport toggles, camera & cursor
// -----------------------------------------------------------------------------

bool session_snap(void)             { return sess.toggles.snap; }
bool session_grid(void)             { return sess.toggles.grid; }
bool session_lighting(void)         { return sess.toggles.lighting; }
bool session_ruler(void)            { return sess.toggles.ruler; }
bool session_coords_on_cursor(void) { return sess.toggles.coords_on_cursor; }
bool session_highlight_active(void) { return sess.toggles.highlight_active; }

static void session_set_toggle(bool *field, bool on)
{
    assert(sess.init);
    if (*field == on) return;
    *field = on;
    session_emit(session_topic_viewport);
}

void session_set_snap(bool on)             { session_set_toggle(&sess.toggles.snap, on); }
void session_set_grid(bool on)             { session_set_toggle(&sess.toggles.grid, on); }
void session_set_lighting(bool on)         { session_set_toggle(&sess.toggles.lighting, on); }
void session_set_ruler(bool on)            { session_set_toggle(&sess.toggles.ruler, on); }
void session_set_coords_on_cursor(bool on) { session_set_toggle(&sess.toggles.coords_on_cursor, on); }
void session_set_highlight_active(bool on) { session_set_toggle(&sess.toggles.highlight_active, on); }

struct pt session_cam_center(void) { return sess.cam.center; }
double session_zoom(void)          { return sess.cam.zoom; }
struct rect session_canvas_rect(void) { return sess.canvas_rect; }

void session_set_cam_center(struct pt center)
{
    assert(sess.init);
    if (!pt_finite(center) || pt_eq(sess.cam.center, center)) return;
    sess.cam.center = center;
    session_emit(session_topic_viewport);
}

void session_set_zoom(double zoom)
{
    assert(sess.init);
    if (!isfinite(zoom)) return;
    sess.cam.zoom = locus_bound(zoom, session_min_zoom, session_max_zoom);
    session_emit(session_topic_viewport);
}

void session_zoom_step(double factor, struct pos pivot_px)
{
    assert(sess.init);
    if (!f64_is_pos(factor)) return;

    struct pt world_before = session_screen_to_world(pivot_px);
    sess.cam.zoom = locus_bound(sess.cam.zoom * factor, session_min_zoom, session_max_zoom);

    struct rect area = sess.canvas_rect;
    double s = sess.cam.zoom * session_base_px_per_cell;
    double cx = (double) area.x + 0.5 * (double) area.w;
    double cy = (double) area.y + 0.5 * (double) area.h;
    sess.cam.center = make_pt(
            world_before.x - ((double) pivot_px.x - cx) / s,
            world_before.y - ((double) pivot_px.y - cy) / s);
    session_emit(session_topic_viewport);
}

void session_zoom_fit(void)
{
    assert(sess.init);
    if (!sess.map) return;

    struct rect area = sess.canvas_rect;
    double w = (double) sess.map->grid.w;
    double h = (double) sess.map->grid.h;
    double pad = locus_min(24.0, 0.1 * locus_min((double) area.w, (double) area.h));
    double avail_w = locus_max((double) area.w - 2.0 * pad, 1.0);
    double avail_h = locus_max((double) area.h - 2.0 * pad, 1.0);
    double ppc = locus_min(avail_w / w, avail_h / h);

    sess.cam.zoom = locus_bound(
            ppc / session_base_px_per_cell, session_min_zoom, session_max_zoom);
    sess.cam.center = make_pt(0.5 * w, 0.5 * h);
    session_emit(session_topic_viewport);
}

void session_center_on(struct pt world)
{
    assert(sess.init);
    if (!pt_finite(world)) return;
    sess.cam.center = world;
    session_emit(session_topic_viewport);
}

void session_set_canvas_rect(struct rect area)
{
    assert(sess.init);
    if (rect_eq(sess.canvas_rect, area)) return;
    sess.canvas_rect = area;
    session_emit(session_topic_viewport);
}

struct pt session_screen_to_world(struct pos p)
{
    struct rect area = sess.canvas_rect;
    double zoom = f64_pos_or(sess.cam.zoom, session_default_zoom);
    double s = zoom * session_base_px_per_cell;
    double cx = (double) area.x + 0.5 * (double) area.w;
    double cy = (double) area.y + 0.5 * (double) area.h;
    return make_pt(
            sess.cam.center.x + ((double) p.x - cx) / s,
            sess.cam.center.y + ((double) p.y - cy) / s);
}

struct pt session_world_to_screen_pt(struct pt world)
{
    struct rect area = sess.canvas_rect;
    double zoom = f64_pos_or(sess.cam.zoom, session_default_zoom);
    double s = zoom * session_base_px_per_cell;
    double cx = (double) area.x + 0.5 * (double) area.w;
    double cy = (double) area.y + 0.5 * (double) area.h;
    return make_pt(
            cx + (world.x - sess.cam.center.x) * s,
            cy + (world.y - sess.cam.center.y) * s);
}

static double session_clamp_screen_coord(double v)
{
    if (isnan(v)) return 0.0;
    if (isinf(v)) return signbit(v) ? -1e9 : 1e9;
    return locus_bound(v, -1e9, 1e9);
}

struct pos session_world_to_screen(struct pt world)
{
    struct pt sp = session_world_to_screen_pt(world);
    double x = session_clamp_screen_coord(sp.x);
    double y = session_clamp_screen_coord(sp.y);
    return make_pos((unit) llround(x), (unit) llround(y));
}

void session_set_cursor(struct pt world, bool in_canvas)
{
    assert(sess.init);
    if (!pt_finite(world)) return;
    if (sess.cursor.in_canvas == in_canvas && pt_eq(sess.cursor.world, world))
        return;
    sess.cursor.world = world;
    sess.cursor.in_canvas = in_canvas;
    session_emit(session_topic_cursor);
}

struct pt session_cursor_world(bool *in_canvas_out)
{
    if (in_canvas_out) *in_canvas_out = sess.cursor.in_canvas;
    return sess.cursor.world;
}

struct map_cell session_cursor_cell(bool *in_canvas_out)
{
    if (!sess.map) {
        if (in_canvas_out) *in_canvas_out = false;
        return make_map_cell(0, 0);
    }
    if (in_canvas_out) *in_canvas_out = sess.cursor.in_canvas;
    return map_grid_pt_to_cell(&sess.map->grid, sess.cursor.world);
}
