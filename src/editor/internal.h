/* internal.h
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants
// -----------------------------------------------------------------------------

constexpr render_layer editor_level_layers = 6;
constexpr render_layer editor_tool_layers  = 4;
constexpr size_t editor_mesh_cache_cap     = 2048;


// -----------------------------------------------------------------------------
// host & cache types
// -----------------------------------------------------------------------------

struct editor_tool_slot
{
    const struct editor_tool_ops *ops;
    void *state;
};

struct editor_mesh_entry
{
    map_id id;
    uint64_t gen;
    uint64_t pick_gen;
    uint64_t frame_used;
    double tol;
    struct mesh mesh;
    struct mesh border_mesh;
    struct map_curve_flat flat;
    map_wall_cap_arr caps;
    map_area_scatter_item_arr scatter;
    bool valid;
};

struct editor_area_geom_entry
{
    map_id id;
    uint64_t gen;
    uint64_t frame_used;
    double tol;
    struct map_area_geom geom;
    bool valid;
};

struct editor_mesh_cache
{
    arr(struct editor_mesh_entry) entries;
    struct htable index; // map_id -> entry_ix + 1
    struct
    {
        arr(struct editor_area_geom_entry) entries;
        struct htable index; // area map_id -> entry_ix + 1
    } area;
    uint64_t gen;
    uint64_t frame;
};

struct editor_text_edit
{
    bool active;
    map_id entity_id;
    bool is_new;
    hist_id add_hist;
    struct strbuf buf;
    struct strbuf orig;
    size_t caret;
    size_t anchor;
    bool dragging;
    sys_ts blink_t0;
};

struct editor
{
    uint8_t refs;
    enum session_tool active_tool;
    bool short_right_click;
    struct { map_id entity; uint32_t ring; } curve_edit;
    map_id preview_wall_id;
    struct editor_text_edit text_edit;
    struct editor_tool_slot tools[session_tool_len];
    struct
    {
        bool entered;
        struct ui_panel *panel;
        ui_node nodes[session_tool_len];
    } tool;

    struct
    {
        bool pending;
        bool active;
        enum ev_button_code btn;
        struct { struct pos px; struct pt center; } start;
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

    struct editor_mesh_cache cache;
};


// -----------------------------------------------------------------------------
// snap & curve edit types
// -----------------------------------------------------------------------------

struct editor_snap_pt
{
    struct pt world;
    bool snapped_vert;
    bool snapped_grid;
};

enum editor_curve_mode : uint8_t
{
    editor_curve_idle = 0,
    editor_curve_draw,
    editor_curve_edit,
};

enum editor_curve_hit_kind : uint8_t
{
    editor_curve_hit_none = 0,
    editor_curve_hit_handle,
    editor_curve_hit_vert,
    editor_curve_hit_fillet,
    editor_curve_hit_mid,
    editor_curve_hit_edge,
};

struct editor_curve_hit
{
    enum editor_curve_hit_kind kind;
    size_t vert_ix;
    struct map_seg_pos seg;
    uint8_t handle_ix; // 1 or 2
    struct pt world;
};

struct editor_curve_edit
{
    enum editor_curve_mode mode;
    map_id entity_id;
    uint32_t ring_id;
    struct map_curve draft;
    struct map_curve_flat flat;
    hist_id last_hist;

    struct
    {
        bool pulling;
        bool pull_moved;
        bool has_c1;
        struct pt c1;
        struct pt cursor_world;
        bool close_hover;
    } draw;

    struct editor_snap_pt snap;
    struct editor_curve_hit hover;
    struct editor_curve_hit active;

    struct
    {
        bool pending;
        bool active;
        struct pos start_px;
        uint64_t coalesce_key;
    } drag;
};


// -----------------------------------------------------------------------------
// canvas & snapping
// -----------------------------------------------------------------------------

struct rect editor_canvas_rect(void);
double editor_px_per_cell(void);
unit editor_clamp_screen_px(double v);
struct pt editor_screen_to_world(struct pos);
struct pos editor_world_to_screen(struct pt world);

bool editor_right_clicked(void);
bool editor_left_released(void);
bool editor_text_editing(void);
map_id editor_text_edit_entity(void);
struct str editor_text_edit_draft(void);
void editor_text_edit_begin(
        map_id entity_id, bool is_new, bool has_click_world, struct pt click_world);
void editor_text_edit_commit(void);
void editor_text_edit_cancel_if_missing(void);
void editor_text_edit_event(struct rect area);
void editor_text_edit_render(render_layer base, struct rect area);
void editor_text_edit_sync_from_panel(map_id entity_id, struct str text);
bool editor_effective_snap(void);
struct editor_snap_pt editor_snap_curve_pt(
        const struct map *m,
        struct pt world,
        map_id skip_entity_id,
        size_t skip_vert_ix,
        double px_per_cell);


// -----------------------------------------------------------------------------
// curve_edit & curve_render
// -----------------------------------------------------------------------------

void editor_curve_edit_free(struct editor_curve_edit *);
void editor_curve_start_draw(
        struct editor_curve_edit *, struct pt start_world, bool pull);
void editor_curve_set_draft_flags(
        struct editor_curve_edit *, bool closed, bool catmull_rom);
bool editor_curve_bind_entity(struct editor_curve_edit *, map_id id);
bool editor_curve_bind_area_ring(
        struct editor_curve_edit *, map_id area_id, uint32_t ring_id);
const struct map_curve *editor_curve_target_get(const struct editor_curve_edit *);
bool editor_curve_target_unlocked(const struct map *, const struct editor_curve_edit *);
size_t editor_curve_target_min_pts(const struct editor_curve_edit *);
bool editor_curve_target_commit(
        struct editor_curve_edit *, const struct map_curve *,
        struct str label, uint64_t coalesce_key);
bool editor_curve_target_insert(
        struct editor_curve_edit *, uint32_t seg_ix, double seg_t, size_t *out_vert_ix);
bool editor_curve_target_del(struct editor_curve_edit *, size_t vert_ix);
void editor_curve_clear(struct editor_curve_edit *);
void editor_curve_cancel_drag(struct editor_curve_edit *);
bool editor_curve_del_selected_vert(struct editor_curve_edit *);
void editor_curve_event(
        struct editor_curve_edit *, struct rect area,
        bool *out_finished, bool *out_canceled);
void editor_curve_render(
        const struct editor_curve_edit *, render_layer base, struct rect area);
void editor_curve_draw_dashed(
        render_layer layer, struct pt a_w, struct pt b_w,
        struct rgba color, float width, double ppc);


// -----------------------------------------------------------------------------
// shared tool & asset helpers
// -----------------------------------------------------------------------------

extern const struct editor_tool_ops editor_select_tool_ops;
extern const struct editor_tool_ops editor_area_tool_ops;
extern const struct editor_tool_ops editor_path_tool_ops;
extern const struct editor_tool_ops editor_wall_tool_ops;
extern const struct editor_tool_ops editor_portal_tool_ops;
extern const struct editor_tool_ops editor_object_tool_ops;
extern const struct editor_tool_ops editor_text_tool_ops;

static inline double editor_rad_to_deg(double rad, bool wrap_360)
{
    if (!wrap_360) return locus_bound(rad * (180.0 / M_PI), 0.0, 360.0);
    double deg = fmod(rad * (180.0 / M_PI), 360.0);
    if (deg < 0.0) deg += 360.0;
    if (deg >= 360.0) deg = 0.0;
    return deg;
}

static inline double editor_deg_to_rad(double deg)
{
    return locus_bound(deg, 0.0, 360.0) * (M_PI / 180.0);
}

void editor_area_focus_op(map_id op_id);
void editor_area_pick_canvas_event(struct rect area);
void editor_area_pick_canvas_render(render_layer base, struct rect area);
void editor_area_bool_canvas_event(struct rect area);
void editor_area_bool_canvas_render(render_layer base, struct rect area);
void editor_area_bool_cancel_drag(void);
bool editor_area_inspect_poll_cmds(struct editor_curve_edit *ce, bool *out_cancel);
void editor_populate_layer_dropdown(
        struct ui_dropdown *dd, const struct map_level *lvl,
        bool include_scopes, bool disable_locked);

struct str editor_uri_basename(struct str uri);
struct str editor_utf8_prefix_cp(struct str s, size_t max_cps, bool *out_trunc);
struct str editor_resolve_asset_label(
        struct assets_db *db, const struct map_asset_ref *ref, asset_id *out_aid);
bool editor_layer_unlocked_visible(const struct map *m, map_id layer_id, bool require_visible);
bool editor_entity_unlocked(const struct map *m, map_id id);
bool editor_any_unlocked(const struct map *m, const map_id *ids, size_t len);
void editor_asset_slot_sync(
        struct chrome_asset_slot *slot,
        const char *kind_label,
        bool inspecting,
        const map_id *inspect_ids,
        size_t inspect_len,
        const struct map_asset_ref *default_ref);
void editor_asset_slot_event(
        struct chrome_asset_slot *slot,
        enum asset_kind kind,
        bool inspecting,
        const map_id *ids,
        size_t len);
void editor_op_asset_slot_sync(
        struct chrome_asset_slot *slot,
        const char *kind_label,
        map_id op_id,
        const struct map_asset_ref *cur_ref);
void editor_op_asset_slot_event(
        struct chrome_asset_slot *slot,
        enum asset_kind kind,
        map_id op_id);
bool editor_poll_tool_asset(
        enum session_tool tool,
        enum asset_kind kind,
        asset_id *last_sel,
        struct map_asset_ref *dst_ref,
        struct map_asset_ref *opt_wall_end);
struct editor_wall_snap
{
    map_id wall_id;
    uint32_t ring_id;
    struct map_curve_sample smp;
};

bool editor_find_wall_snap(
        const struct map *m,
        struct pt world,
        double rad_world,
        struct editor_wall_snap *out);
bool editor_curve_tool_canvas_event(
        struct editor_curve_edit *ce,
        struct rect area,
        bool def_closed,
        bool def_catmull,
        struct map_curve *out_curve);
void editor_curve_tool_render_snap(
        const struct editor_curve_edit *ce, render_layer base, struct rect area);


// -----------------------------------------------------------------------------
// render & entity previews
// -----------------------------------------------------------------------------

struct editor_curve_limit
{
    enum path_limit_level lvl;
    enum path_limit_flags flags;
};

void editor_render_invalidate(void);
const struct map_curve_flat *editor_entity_flat(map_id id);
enum path_limit_level editor_entity_limit(map_id id, enum path_limit_flags *opt_flags);
void editor_format_limit_reason(
        enum path_limit_level lvl, enum path_limit_flags flags, struct strbuf *out);
void editor_curve_limit_sync(
        const struct editor_curve_edit *ce,
        bool inspecting,
        struct ui_layout_tree *tree,
        ui_node node,
        struct ui_label *lbl,
        struct editor_curve_limit *cache);
struct editor_render_ctx;

bool editor_ref_is_colorable(
        struct assets_db *, const struct map_asset_ref *, struct assets_info *opt_out);
struct render_tex_recolor editor_build_recolor(
        struct assets_db *, const struct map_asset_ref *, struct rgba custom_color);
struct font_spec editor_text_font_spec(const struct map_text *, double ppc);
void editor_text_measure_world(
        const struct map_text *, struct str, double *out_w, double *out_h);
void editor_render_object_one(
        const struct editor_render_ctx *, const struct map_object *, bool draw_hi);
void editor_render_text_one(
        const struct editor_render_ctx *, const struct map_text *,
        bool draw_hi, map_id skip_id);
void editor_draw_path_preview(
        render_layer base, const struct map_path *, bool self_intersect_hi,
        struct map_curve_flat *opt_flat);
void editor_draw_wall_preview(
        render_layer base, const struct map_wall *,
        const struct map_portal *const *anchored, size_t n,
        struct map_curve_flat *opt_flat);
void editor_draw_portal_preview(
        render_layer base, const struct map_portal *, const struct map_wall *opt_host);
void editor_draw_object_preview(render_layer base, const struct map_object *);
void editor_draw_bundle_preview(
        render_layer base, const struct map_bundle *, struct map_bundle_stamp_opts);
[[nodiscard]] struct image editor_render_bundle_thumb(
        const struct map_bundle *, uint32_t size_px);


// -----------------------------------------------------------------------------
// internal editor coordination
// -----------------------------------------------------------------------------

void editor_set_curve_edit_entity(map_id id);
void editor_set_curve_edit_target(map_id id, uint32_t ring_id);
map_id editor_curve_edit_entity(void);
uint32_t editor_curve_edit_ring(void);
void editor_set_portal_preview_wall(map_id id);

struct editor_render_ctx
{
    struct editor *ed;
    const struct map *m;
    const struct map_level *lvl;

    struct rect area;
    struct { struct rect frame; struct bbox world; } vis;
    struct render_proj world_proj;
    double ppc;
    double tol;

    struct
    {
        render_layer base;
        render_layer hi;
        render_layer ov;
    } layers;

    struct
    {
        bool active;
        bool has_sel;
        struct rgba tint;
    } hi;

    bool draw_overlays;
    bool use_proj_px;
};

static inline uint8_t editor_scale_alpha(uint8_t a, uint8_t mul)
{
    return (mul == 255) ? a : (uint8_t) (((uint32_t) a * (uint32_t) mul + 127U) / 255U);
}

struct editor_render_ctx editor_preview_render_ctx(render_layer base);
struct pt editor_ctx_world_to_screen_pt(const struct editor_render_ctx *, struct pt world);
struct rect editor_ctx_quad_rect(
        const struct editor_render_ctx *, struct pt center_w, double w_world, double h_world);
void editor_render_portal_ctx(
        const struct editor_render_ctx *, const struct map_portal *,
        const struct map_wall *opt_host, const struct map_curve_flat *opt_host_flat,
        bool hi_entity, uint8_t alpha_mul);
void editor_draw_path_preview_ctx(
        const struct editor_render_ctx *, const struct map_path *, bool self_intersect_hi,
        struct map_curve_flat *opt_flat);
void editor_draw_wall_preview_ctx(
        const struct editor_render_ctx *, const struct map_wall *,
        const struct map_portal *const *anchored, size_t n,
        struct map_curve_flat *opt_flat);
void editor_render_area_op_direct(
        const struct editor_render_ctx *, const struct map_area *,
        const struct map_area_geom *, const struct map_area_op *, map_id layer_id);

void editor_canvas_event(struct editor *);
void editor_canvas_render(struct editor *, struct rect area);
void editor_blur_free(struct editor *);
void editor_mesh_cache_free(struct editor *);
void editor_mesh_cache_invalidate(struct editor_mesh_cache *);
struct render_proj editor_world_proj(struct rect area);
double editor_curve_tol(double px_per_cell);
void editor_render_entities(const struct editor_render_ctx *ctx);
const struct map_area_geom *editor_cache_area_geom(
        struct editor *, const struct map_area *, double tol);
void editor_render_area_op(
        const struct editor_render_ctx *, const struct map_area *,
        const struct map_area_op *, map_id layer_id);
void editor_render_empty_areas(const struct editor_render_ctx *);
