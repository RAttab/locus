/* render.h
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// render constants & cache types
// -----------------------------------------------------------------------------

constexpr render_layer editor_level_layers      = 7;
constexpr render_layer editor_tool_layers       = 4;
constexpr size_t editor_mesh_cache_cap          = 2048;
constexpr uint32_t editor_brush_atlas_px        = 1024;
constexpr uint32_t editor_brush_slot_px         = map_brush_chunk_px + 2U;
// Zoom-invariant world-space curve tolerance for live editing, picking, lighting,
// and ribbon limit warnings (sub-pixel through ~400% zoom).
constexpr double editor_curve_canvas_tol        = 0.003;

struct editor;

struct editor_mesh_entry
{
    map_id id;
    struct
    {
        uint64_t cache;
        uint64_t ent;
        uint64_t host;
        uint64_t area;
        uint64_t pick;
        uint64_t dims;
    } gen;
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
    struct
    {
        uint64_t cache;
        uint64_t area;
    } gen;
    uint64_t frame_used;
    double tol;
    struct map_area_geom geom;
    bool valid;
};

struct editor_mesh_cache
{
    const struct map *last_map;
    struct { const struct assets_db *ptr; uint32_t gen; } last_db;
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

struct editor_brush_chunk_entry
{
    uint64_t key;
    render_atlas_slot slot;
    uint64_t gen;
    uint32_t border_sig[8];
    uint32_t nb_sig[8];
};

struct editor_brush_cache
{
    map_id id;
    uint64_t gen;
    arr(struct editor_brush_chunk_entry) entries;
    struct htable chunks; // map_brush_chunk_key(cx, cy) -> entries_ix + 1
};

struct editor_brush_doc
{
    const struct map *m;
    struct map *hook_map; // Non-null iff map_add_free_hook() is registered on m
    map_id last_level_id;
    arr(struct editor_brush_cache) brushes;
    struct htable index; // map_id (brush_id) -> brushes_ix + 1
};

struct editor_brush_gpu
{
    struct render_atlas *atlas;
    arr(struct editor_brush_doc) docs;
};

enum editor_ent_pass : uint8_t
{
    editor_ent_all = 0,       // Unlit canvas (base + hi + ov)
    editor_ent_lit_albedo,    // Printable layers base only (no overlays)
    editor_ent_unlit_screen,  // Non-print base + all visible layers' hi/ov
    editor_ent_heights_only,  // Non-wall, non-portal, non-text items on only_layer_id
};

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

    enum editor_ent_pass pass;
    map_id only_layer_id;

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
    bool skip_base;
};

static inline uint8_t editor_scale_alpha(uint8_t a, uint8_t mul)
{
    return (mul == 255) ? a : (uint8_t) (((uint32_t) a * (uint32_t) mul + 127U) / 255U);
}


// -----------------------------------------------------------------------------
// canvas rendering, caches & entity previews
// -----------------------------------------------------------------------------

void editor_canvas_render(struct editor *, struct rect area);
void editor_blur_free(struct editor *);
void editor_light_free(struct editor *);
void editor_set_dyn_light(map_id id);
map_id editor_dyn_light(void);
void editor_set_live_budget(bool enable);
void editor_mesh_cache_free(struct editor *);
void editor_mesh_cache_invalidate(struct editor_mesh_cache *);
void editor_brush_gpu_free(struct editor *);
void editor_brush_gpu_track(struct editor *, struct map *);
void editor_brush_gpu_drop_map(struct editor *, const struct map *);
void editor_brush_gpu_sweep(struct editor *, const struct map *);
bool editor_brush_has_chunk_in_bbox(const struct map_brush *, struct bbox);
void editor_render_invalidate(void);

struct render_proj editor_world_proj(struct rect area);
double editor_curve_tol(double px_per_cell);
const struct map_curve_flat *editor_entity_flat(map_id id);
enum path_limit_level editor_entity_limit(map_id id, enum path_limit_flags *opt_flags);
void editor_format_limit_reason(
        enum path_limit_level lvl, enum path_limit_flags flags, struct strbuf *out);

struct editor_render_ctx editor_preview_render_ctx(render_layer base);
struct pt editor_ctx_world_to_screen_pt(const struct editor_render_ctx *, struct pt world);
struct pos editor_ctx_world_to_screen(const struct editor_render_ctx *, struct pt world);
struct rect editor_ctx_quad_rect(
        const struct editor_render_ctx *, struct pt center_w, double w_world, double h_world);

void editor_render_entities(const struct editor_render_ctx *ctx);
void editor_vis_collect_host_portals(
        const struct editor_render_ctx *rc, map_id host_id, map_portal_ref_arr *out);
const struct map_area_geom *editor_cache_area_geom(
        struct editor *, const struct map *, const struct map_area *, double tol);
void editor_render_area_op(
        const struct editor_render_ctx *, const struct map_area *,
        const struct map_area_op *, map_id layer_id);
void editor_render_area_op_direct(
        const struct editor_render_ctx *, const struct map_area *,
        const struct map_area_geom *, const struct map_area_op *, map_id layer_id);
void editor_render_empty_areas(const struct editor_render_ctx *);
void editor_render_portal_ctx(
        const struct editor_render_ctx *, const struct map_portal *,
        const struct map_wall *opt_host, const struct map_curve_flat *opt_host_flat,
        bool hi_entity, uint8_t alpha_mul);

void editor_ref_fill_dims(struct map_asset_ref *dst);
void editor_render_missing_rect(
        render_layer layer, struct rect dst,
        float angle, float radius, uint8_t alpha_mul);
bool editor_asset_is_missing(const struct map_asset_ref *);
bool editor_asset_is_colorable(
        struct assets_db *, asset_id, struct assets_info *opt_out);
bool editor_ref_is_colorable(
        struct assets_db *, const struct map_asset_ref *, struct assets_info *opt_out);
struct render_tex_recolor editor_build_recolor(
        struct assets_db *, const struct map_asset_ref *, struct rgba custom_color);
struct font_spec editor_text_font_spec(const struct map_text *, double ppc);
void editor_text_measure_world(
        const struct map_text *, struct str, double *out_w, double *out_h);
void editor_render_object_one(
        const struct editor_render_ctx *, const struct map_object *, bool draw_hi);
void editor_render_brush_one(
        const struct editor_render_ctx *, const struct map_brush *, bool draw_hi);
void editor_render_text_one(
        const struct editor_render_ctx *, const struct map_text *,
        bool draw_hi, map_id skip_id);

void editor_draw_path_preview_ctx(
        const struct editor_render_ctx *, const struct map_path *, bool self_intersect_hi,
        struct map_curve_flat *opt_flat);
void editor_draw_wall_preview_ctx(
        const struct editor_render_ctx *, const struct map_wall *,
        const struct map_portal *const *anchored, size_t n,
        struct map_curve_flat *opt_flat);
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
