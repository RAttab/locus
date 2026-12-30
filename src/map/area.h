/* area.h
   Rémi Attab (remi.attab@gmail.com), 21 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants & enums
// -----------------------------------------------------------------------------

constexpr uint32_t map_area_ring_nil = 0;
constexpr size_t map_area_scatter_max_cells = 65536;
constexpr size_t map_area_scatter_max_items = 8192;
constexpr double map_area_scatter_min_density = 0.01;
constexpr double map_area_scatter_max_density = 16.0;

enum map_area_op_kind : uint8_t
{
    map_area_op_floor = 0,
    map_area_op_wall,
    map_area_op_path,
    map_area_op_scatter,
    map_area_op_len,
};
static_assert(sizeof(enum map_area_op_kind) == 1);

enum map_area_target_mode : uint8_t
{
    map_area_target_all = 0,
    map_area_target_pick,
};
static_assert(sizeof(enum map_area_target_mode) == 1);

enum map_area_bool_op : uint8_t
{
    map_area_bool_union = 0,
    map_area_bool_subtract,
    map_area_bool_intersect,
};
static_assert(sizeof(enum map_area_bool_op) == 1);

enum map_area_bool_status : uint8_t
{
    map_area_bool_ok = 0,
    map_area_bool_empty,
    map_area_bool_invalid,
    map_area_bool_overflow,
};
static_assert(sizeof(enum map_area_bool_status) == 1);


// -----------------------------------------------------------------------------
// area & extrusion ops
// -----------------------------------------------------------------------------

struct map_area_ring
{
    uint32_t id;
    locus_pad(4);
    struct map_curve curve; // Always closed; pts.len >= 3 when valid; id >= 1
};
typedef arr(struct map_area_ring) map_area_ring_arr;

struct map_area_floor_op
{
    struct map_asset_ref asset; // asset_kind_floor (repeat X & Y)
    double scale;               // Default 1.0 (> 0)
    double rotation;            // [rad], default 0.0 (CW in Y-down, anchored at area->origin)
    struct rgba tint;           // Default rgba_white()

    struct {
        struct map_asset_ref asset; // Auto-resolved asset_link_material border path
        bool enabled;               // Default true (active when !strbuf_empty(&asset.uri))
        bool flip;                  // Mirrors border V inward/outward across outer & hole rings
        double scale;               // Default 1.0 (> 0; multiplies natural border h/256 & w/256)
    } border;
};

struct map_scatter_entry
{
    struct map_asset_ref asset;
    double weight;
};
typedef arr(struct map_scatter_entry) map_scatter_entry_arr;

struct map_area_scatter_op
{
    map_scatter_entry_arr palette;
    uint64_t seed;                     // Deterministic non-zero seed
    double density;                    // Items / sq cell [0.01..16.0], default 0.5
    double spread;                     // Cell jitter [0..1], default 0.85
    struct { double min, max; } scale; // Default { 0.85, 1.15 } (min > 0, max >= min)
    struct { double min, max; } rot;   // [rad], default { -M_PI, M_PI }
    struct { bool h, v; } flip;        // Random H/V flip toggles
    bool contain;                      // Keep full rotated object bounds inside perimeter (default true)
    locus_pad(3);
    struct rgba tint;                  // Default rgba_white()
    struct rgba custom_color;          // Default {0} (disabled)
    locus_pad(4);
    double margin;                     // Perimeter margin [cells]: >0 inset, <0 overlap/overhang, 0 flush
};

struct map_area_op
{
    map_id id;
    map_id layer_id;
    bvh_node spatial_node;
    enum map_area_op_kind kind;
    locus_pad(3);
    uint64_t gen;
    uint64_t cut_gen;
    struct strbuf name;

    struct {
        enum map_area_target_mode mode;
        locus_pad(7);
        arr(uint32_t) ring_ids; // Island outer ring_ids (Floor/Scatter) or ring_ids (Wall/Path)
    } target;

    union {
        struct map_area_floor_op floor;
        struct map_wall_style wall;
        struct map_path_style path;
        struct map_area_scatter_op scatter;
    };
};
typedef arr(struct map_area_op) map_area_op_arr;

struct map_area
{
    map_id id;
    bvh_node spatial_node;
    uint32_t next_ring_id; // Monotonic >= 1; never decremented
    bool roofed;           // Interior / Roofed flag
    locus_pad(7);
    uint64_t gen;
    struct pt origin;      // Anchor for Floor UVs & Scatter hash
    struct strbuf name;
    map_area_ring_arr rings;
    map_area_op_arr ops;
};
typedef arr(struct map_area) map_area_arr;


// -----------------------------------------------------------------------------
// transient geometry, scatter, boolean, & bake structs
// -----------------------------------------------------------------------------

struct map_area_ring_geom
{
    uint32_t ring_id;
    uint32_t parent_ix; // Enclosing outer ring index in geom->rings, or UINT32_MAX
    uint32_t island_id; // Owning outer ring's ring_id (or own ring_id if outer)
    uint32_t depth;
    bool is_hole;
    bool has_error;     // flat.self_hits.len > 0 || cross_hits.len > 0
    struct map_curve_flat flat;
    arr(uint32_t) cross_hits; // Sorted unique logical seg_ix crossing sibling rings
};
typedef arr(struct map_area_ring_geom) map_area_ring_geom_arr;

struct map_area_geom
{
    struct poly poly;
    poly_ring_meta_arr meta;
    map_area_ring_geom_arr rings;
    struct bbox bounds;
    bool has_error;
};

struct map_area_scatter_item
{
    uint32_t asset_ix;
    struct pt pos;
    double angle;
    double scale;
    struct { bool x, y; } flip;
};
typedef arr(struct map_area_scatter_item) map_area_scatter_item_arr;

struct map_area_portal_remap
{
    map_id portal_id;
    bool detached;
    struct { uint32_t ring; struct map_seg_pos seg; } host;
    struct { struct pt pos; double angle; } detach;
};
typedef arr(struct map_area_portal_remap) map_area_portal_remap_arr;

struct map_area_bool_result
{
    enum map_area_bool_status status;
    struct map_area next;
    map_area_portal_remap_arr portal_maps;
};

struct map_area_bake_portal
{
    map_id portal_id;
    uint32_t wall_ix;
    struct map_seg_pos seg;
};
typedef arr(struct map_area_bake_portal) map_area_bake_portal_arr;

struct map_area_bake_wall_result
{
    map_wall_arr walls;
    map_area_bake_portal_arr portals;
};


// -----------------------------------------------------------------------------
// lifecycle, validation, & lookup
// -----------------------------------------------------------------------------

[[nodiscard]] static inline double map_area_floor_border_width(
        const struct map_area_floor_op *f)
{
    assert(f);
    return map_asset_natural_dim(f->border.asset.h, map_path_fallback_width) *
        f->border.scale;
}

[[nodiscard]] static inline const struct map_area_ring_geom *map_area_geom_find_ring(
        const struct map_area_geom *g, uint32_t ring_id)
{
    if (!g || ring_id == map_area_ring_nil) return nullptr;
    for (size_t i = 0; i < g->rings.len; ++i) {
        if (g->rings.v[i].ring_id == ring_id) return &g->rings.v[i];
    }
    return nullptr;
}

// Non-owning read-only view over an area wall op and optional ring; never free.
[[nodiscard]] static inline struct map_wall map_area_op_wall_view(
        const struct map_area_op *op, const struct map_area_ring *opt_ring)
{
    assert(op && op->kind == map_area_op_wall);
    struct map_wall w = {
        .id = op->id,
        .layer_id = op->layer_id,
        .style = op->wall,
    };
    if (opt_ring) w.curve = opt_ring->curve;
    return w;
}

[[nodiscard]] struct map_area map_area_default(void);
void map_area_free(struct map_area *);
[[nodiscard]] struct map_area map_area_clone(const struct map_area *);
// Compares value fields (name, origin, roofed, rings, ops), ignoring id/spatial_node.
[[nodiscard]] bool map_area_eq(const struct map_area *, const struct map_area *);
[[nodiscard]] bool map_area_valid(const struct map_area *);
[[nodiscard]] struct bbox map_area_bounds(const struct map_area *);
[[nodiscard]] bool map_area_shift(struct map_area *, double dx, double dy);

[[nodiscard]] struct map_area_op map_area_op_default(enum map_area_op_kind);
void map_area_op_free(struct map_area_op *);
[[nodiscard]] struct map_area_op map_area_op_clone(const struct map_area_op *);
// Compares value fields (name, kind, target, union style), ignoring id/layer_id/spatial_node.
[[nodiscard]] bool map_area_op_eq(const struct map_area_op *, const struct map_area_op *);
[[nodiscard]] bool map_area_op_valid(const struct map_area_op *);
[[nodiscard]] struct bbox map_area_op_bounds(
        const struct map_area *, const struct map_area_op *);

[[nodiscard]] struct map_area_ring *map_area_ring_find(
        struct map_area *, uint32_t ring_id);
[[nodiscard]] const struct map_area_ring *map_area_ring_find_c(
        const struct map_area *, uint32_t ring_id);
[[nodiscard]] size_t map_area_ring_index(const struct map_area *, uint32_t ring_id);
[[nodiscard]] uint32_t map_area_add_ring(
        struct map_area *, const struct map_curve *curve);

[[nodiscard]] bool map_area_op_targets_ring(
        const struct map_area_op *, uint32_t ring_id);
void map_area_op_toggle_target(struct map_area_op *, uint32_t ring_id);


// -----------------------------------------------------------------------------
// shapes, evaluation, hit testing, & booleans
// -----------------------------------------------------------------------------

struct map_area_brush_opts
{
    double radius;      // [cells] > 0 (clamped to [map_brush_min_radius..map_brush_max_radius])
    double roughness;   // [0..1] 0 = smooth circular sweep, >0 = rocky cave perturbation
    double rdp_tol;     // [cells] >= 0 closed-loop RDP simplification tolerance
    bool catmull_rom;   // Output Catmull-Rom curve flag
};

[[nodiscard]] bool map_area_shape_rect(
        struct pt a, struct pt b, struct map_curve *out);
[[nodiscard]] bool map_area_shape_ellipse(
        struct pt a, struct pt b, struct map_curve *out);
[[nodiscard]] bool map_area_shape_freehand(
        const struct pt *pts, size_t len, double rdp_tol, struct map_curve *out);
[[nodiscard]] bool map_area_shape_brush(
        const struct pt *pts, size_t len,
        struct map_area_brush_opts opts,
        map_curve_arr *out_rings);

void map_area_geom_free(struct map_area_geom *);
[[nodiscard]] bool map_area_eval_geom(
        const struct map_area *, double tol, struct map_area_geom *out);

[[nodiscard]] bool map_area_hit_outline(
        const struct map_area_geom *, struct pt query, double tol,
        uint32_t *out_ring_id, struct map_curve_sample *opt_out_sample);
[[nodiscard]] bool map_area_hit_island(
        const struct map_area_geom *, struct pt query,
        uint32_t *out_island_ring_id);
[[nodiscard]] bool map_area_op_contains(
        const struct map_area_geom *, const struct map_area_op *,
        struct pt query, double hit_tol);

[[nodiscard]] bool map_area_target_poly(
        const struct map_area_geom *, const struct map_area_op *, struct poly *out);
[[nodiscard]] bool map_area_roof_poly(
        const struct map_area_geom *, struct poly *out);

void map_area_bool_result_free(struct map_area_bool_result *);
[[nodiscard]] bool map_area_apply_bool(
        const struct map_area *src,
        const struct map_curve *operand,
        enum map_area_bool_op,
        const struct map_portal *const *hosted_portals, size_t hosted_len,
        double tol,
        struct map_area_bool_result *out);
[[nodiscard]] bool map_area_apply_bool_curves(
        const struct map_area *src,
        const struct map_curve *operands, size_t operand_len,
        enum map_area_bool_op,
        const struct map_portal *const *hosted_portals, size_t hosted_len,
        double tol,
        struct map_area_bool_result *out);


// -----------------------------------------------------------------------------
// extruders & bake
// -----------------------------------------------------------------------------

[[nodiscard]] bool map_area_build_floor(
        const struct map_area *, const struct map_area_geom *,
        const struct map_area_op *, double tol,
        struct mesh *out_fill, struct mesh *opt_out_border);

[[nodiscard]] bool map_area_build_wall(
        const struct map_area *, const struct map_area_geom *,
        const struct map_area_op *,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        struct mesh *out_mesh, map_wall_cap_arr *out_caps);

[[nodiscard]] bool map_area_build_path(
        const struct map_area *, const struct map_area_geom *,
        const struct map_area_op *, double tol,
        struct mesh *out);

[[nodiscard]] bool map_area_build_scatter(
        const struct map_area *, const struct map_area_geom *,
        const struct map_area_op *,
        map_area_scatter_item_arr *out);

void map_area_wall_extract_lights(
        const struct map_area *,
        const struct map_area_op *, double layer_shadow_h,
        const struct map_portal *const *anchored, size_t anchored_len,
        double tol,
        map_light_wall_arr *out);

void map_area_bake_wall_result_free(struct map_area_bake_wall_result *);
[[nodiscard]] bool map_area_bake_wall(
        const struct map_area *, const struct map_area_op *,
        const struct map_portal *const *anchored, size_t anchored_len,
        struct map_area_bake_wall_result *out);
[[nodiscard]] bool map_area_bake_path(
        const struct map_area *, const struct map_area_op *, map_path_arr *out);
[[nodiscard]] bool map_area_bake_scatter(
        const struct map_area *, const struct map_area_geom *,
        const struct map_area_op *, map_object_arr *out);
