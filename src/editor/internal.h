/* internal.h
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// host state
// -----------------------------------------------------------------------------

constexpr double editor_rot_snap_rad = M_PI / 12.0;

struct editor_tool_slot
{
    const struct editor_tool_ops *ops;
    void *state;
};

struct editor_vis_portal
{
    const struct map_portal *ptl;
    uint32_t next; // 1-based next index in editor.vis.portals (0 = tail)
};

struct editor_light_tier_params
{
    enum engine_gpu_tier base_tier;
    float scale;
    uint16_t max_march_steps;
    uint8_t roof_sun_taps;
    uint8_t max_transit_steps;
    bool allow_denoise;
    bool force_hard_walls;
    bool allow_soft_objs;
    bool fast_ao;
    bool draft;
};

struct editor_draft_step_in
{
    enum map_draft_mode mode;
    enum engine_gpu_tier base_tier;
    bool hold;
    bool cam_impulse;
    sys_ts now;
    uint64_t cur_seq;
    struct { bool has; uint64_t seq, frame_ns; } ready;
};

struct editor_draft_state
{
    bool active;
    bool in_gesture;
    uint8_t slow_streak;
    uint64_t gesture_seq;
    uint64_t last_eval_seq;
    bool has_eval;
    sys_ts last_activity_ts;
    void *ui_drag_widget;
};

enum engine_gpu_tier editor_light_resolve_tier(enum map_light_quality);
struct editor_light_tier_params editor_light_tier_defaults(enum engine_gpu_tier);
struct editor_light_tier_params editor_light_oracle_quality(void);
struct editor_light_tier_params editor_light_apply_draft(struct editor_light_tier_params);
bool editor_draft_step(struct editor_draft_state *, struct editor_draft_step_in);

struct editor_light_rt
{
    struct render_target *albedo;
    struct render_target *h_scratch;
    struct render_target *h_blur;
    struct render_light *rl;
    struct render_light_cache *cache;

    struct
    {
        struct render_target *mask;
        struct render_proj area;
        uint64_t gen;
        bool active;
    } roof;

    map_id dyn_light_id;
    bool heights_pending_bake;
    bool force_live_budget;
    struct
    {
        struct bbox box;
        bool all;
    } pending_light;
    struct
    {
        bool albedo;
        bool walls;
        bool heights;
        bool roof;
        bool env;
        bool quality;
        bool statics;
        bool dyn;
    } dirty;

    struct
    {
        map_id lvl_id;
        struct rect area;
        struct render_proj cam_world;
        struct dim vp;
        struct engine_scale eng_scale;
        struct editor_light_tier_params q;
        double wall_ppc;
        float roof_height;
        uint64_t baked_count;
        uint32_t idle_frames;
        bool obj_shadows;
        bool smooth_obj_edges;
        bool has_env;
        struct map_light_env env;
        struct
        {
            uint64_t tex_gen;
            uint64_t pick_gen;
            uint64_t tex_hash;
            bool pending;
        } heights;
        struct
        {
            uint64_t tex_gen;
            uint64_t pick_gen;
            uint64_t statics_hash;
            struct
            {
                uint64_t hash;
                struct bbox poll;
                struct bbox dirty;
                bool has;
            } cookie;
            bool pending;
        } src;
    } last;

    struct
    {
        uint64_t render_count;
        struct
        {
            const struct map *m;
            map_id lvl_id;
            map_id text_edit_id;
            struct rect area;
            struct render_proj cam_world;
            struct engine_scale eng_scale;
            uint64_t tex_gen;
            uint64_t pick_gen;
            uint64_t preview_hash;
            bool draw_well;
            bool has_bg_preview;
            bool had_pending;
            bool valid;
        } cache;
    } alb;
};

struct editor
{
    uint8_t refs;
    enum session_tool active_tool;
    bool short_right_click;
    struct { map_id entity; uint32_t ring; } curve_edit;
    const struct map_portal *preview_portal;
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
        struct editor_light_rt light;
        struct dim vp;
        struct engine_scale eng_scale;
        uint64_t render_count;
        sys_ts zoom_ts;
        double last_zoom_ppc;
        struct
        {
            const struct map *m;
            map_id lvl_id;
            struct rect area;
            struct render_proj cam_world;
            struct { struct render_proj world; double ppc; } blur;
            struct engine_scale eng_scale;
            uint64_t tex_gen;
            double ppc;
            struct editor_light_tier_params q;
            bool lighting;
            bool had_pending;
            bool valid;
        } cache;
    } blur;

    struct editor_draft_state quality;
    struct editor_light_rt light;
    struct editor_mesh_cache cache;
    struct editor_brush_gpu brush_gpu;
    struct
    {
        struct hset *ids;
        struct htable portal_heads; // host_id -> ((head_1based << 32) | tail_1based)
        arr(struct editor_vis_portal) portals;
        bool active;
    } vis;
};

void editor_vis_cull_free(struct editor *);
void editor_render_canvas_overlays(
        const struct editor *ed, const struct map *m,
        render_layer layer_bg, render_layer layer_fg, struct rect area);


// -----------------------------------------------------------------------------
// canvas, input & coordination
// -----------------------------------------------------------------------------

void editor_canvas_event(struct editor *);
struct rect editor_canvas_rect(void);
double editor_px_per_cell(void);
unit editor_clamp_screen_px(double v);
struct pt editor_screen_to_world(struct pos);
struct pos editor_world_to_screen(struct pt world);

bool editor_right_clicked(void);
bool editor_left_released(void);
bool editor_effective_snap(void);

void editor_set_curve_edit_entity(map_id id);
void editor_set_curve_edit_target(map_id id, uint32_t ring_id);
map_id editor_curve_edit_entity(void);
uint32_t editor_curve_edit_ring(void);
void editor_set_portal_preview(const struct map_portal *ptl);


// -----------------------------------------------------------------------------
// shared tool, asset & area helpers
// -----------------------------------------------------------------------------

extern const struct editor_tool_ops editor_select_tool_ops;
extern const struct editor_tool_ops editor_area_tool_ops;
extern const struct editor_tool_ops editor_brush_tool_ops;
extern const struct editor_tool_ops editor_path_tool_ops;
extern const struct editor_tool_ops editor_wall_tool_ops;
extern const struct editor_tool_ops editor_portal_tool_ops;
extern const struct editor_tool_ops editor_object_tool_ops;
extern const struct editor_tool_ops editor_text_tool_ops;
extern const struct editor_tool_ops editor_light_tool_ops;

void editor_light_render_markers(render_layer base, struct rect area);
void editor_light_gizmo_render(render_layer base, struct rect area);
bool editor_light_gizmo_event(struct rect area);
bool editor_light_gizmo_dragging(void);
void editor_light_gizmo_cancel(void);
void editor_light_handle_wheel(struct rect area);
bool editor_light_wall_reach_height(
        const struct map *, const struct map_level *, struct bbox box, float *out_h);
bool editor_light_layer_has_casters(
        const struct map *, const struct map_level *, const struct map_layer *, struct bbox pad_bbox);
bool editor_light_check_heights_tex(
        struct editor_light_rt *, const struct map *, const struct map_level *,
        struct bbox pad_bbox, bool allow_pick);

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

static inline asset_id editor_ref_aid(const struct map_asset_ref *ref)
{
    if (!ref) return asset_id_nil;
    if (ref->asset_id) return ref->asset_id;
    return strbuf_empty(&ref->uri) ? asset_id_nil : assets_uri_id(strbuf_str(&ref->uri));
}

static inline struct ui_str editor_ui_str_copy(struct str s)
{
    struct ui_str out = ui_str_buf_new(s.len + 1U);
    strbuf_set(&out.buf, s);
    return out;
}

void editor_area_focus_op(map_id op_id);
void editor_area_pick_canvas_event(struct rect area);
void editor_area_pick_canvas_render(render_layer base, struct rect area);
void editor_area_bool_canvas_event(struct rect area);
void editor_area_bool_canvas_render(render_layer base, struct rect area);
void editor_area_bool_cancel_drag(void);
bool editor_area_bool_is_dragging(void);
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
