/* map.h
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants & layer templates
// -----------------------------------------------------------------------------

constexpr size_t map_max_layers = 64;
constexpr size_t map_max_levels = 32;
constexpr uint8_t map_layer_slots = 10; // 1..9 = Alt+1..9, 10 = Alt+0
constexpr unsigned map_area_op_lvl_shift = 52;
constexpr unsigned map_area_op_area_shift = 20;
constexpr uint64_t map_area_op_ix_mask = (1ULL << map_area_op_area_shift) - 1ULL;
constexpr uint64_t map_area_op_area_mask = UINT32_MAX;

struct map_layer_def
{
    struct strbuf name;
    double shadow_h; // >= 0.0 or +INFINITY (never NaN / negative)
    uint8_t slot;    // 0 = none, 1..9 = Alt+1..9, 10 = Alt+0
    bool visible;
    bool locked;
    bool printable;
};
typedef arr(struct map_layer_def) map_layer_def_arr;

void map_layer_def_free(struct map_layer_def *);
void map_layer_def_arr_free(map_layer_def_arr *);
void map_layer_def_arr_copy(map_layer_def_arr *dst, const map_layer_def_arr *src);

// ~/.locus/locus.cfg path and (default-layers ...) persistence via config_splice_form().
// In S-expr config, +INFINITY serializes as symbol `inf`.
[[nodiscard]] bool map_config_path(struct strbuf *out);
void map_layer_cfg_default(map_layer_def_arr *out);
[[nodiscard]] bool map_layer_cfg_load(map_layer_def_arr *out, struct str path);
[[nodiscard]] bool map_layer_cfg_load_mem(
        map_layer_def_arr *out, struct str name, struct str src);
[[nodiscard]] bool map_layer_cfg_save(const map_layer_def_arr *, struct str path);
[[nodiscard]] bool map_layer_cfg_save_mem(const map_layer_def_arr *, struct strbuf *out);


// -----------------------------------------------------------------------------
// document structs
// -----------------------------------------------------------------------------

struct map_layer
{
    map_id id;
    struct strbuf name;
    double shadow_h;
    uint8_t slot;
    bool visible;
    bool locked;
    bool printable;
    map_id_arr items; // Bottom-to-top Z-order (brushes, paths, walls, freestanding portals, objects, texts, area_ops)
};
typedef arr(struct map_layer) map_layer_arr;

enum map_zorder_op : uint8_t
{
    map_zorder_forward = 0,
    map_zorder_backward,
    map_zorder_front,
    map_zorder_back,
};
static_assert(sizeof(enum map_zorder_op) == 1);

struct map_level
{
    map_id id;
    struct strbuf name;

    struct {
        struct map_asset_ref asset; // Empty URI -> transparent background
        struct rgba tint;
        double scale;
        bool blur_below;
    } bg;

    map_layer_arr layers;    // Bottom-to-top Z-order (>= 1 layer)
    map_id active_layer;
    struct bvh spatial;      // World-space struct bbox -> entity map_id
    struct map_light_env lighting;

    map_path_arr paths;
    map_wall_arr walls;
    map_portal_arr portals;
    map_object_arr objects;
    map_text_arr texts;
    map_light_arr lights;
    map_group_arr groups;
    map_area_arr areas;
    map_brush_arr brushes;
};
typedef arr(struct map_level) map_level_arr;

struct map;
typedef void (*map_shift_fn)(struct map *m, double dx, double dy, void *ctx);
typedef void (*map_free_fn)(const struct map *m, void *ctx);

struct map_shift_hook
{
    map_shift_fn fn;
    void *ctx;
};

struct map_free_hook
{
    map_free_fn fn;
    void *ctx;
};

struct map_opts
{
    struct str name;
    struct map_grid grid; // {0} -> map_grid_default()
    const struct map_layer_def *default_layers;
    size_t default_layers_len;
    const struct map_palette *palette; // nullptr -> map_palette_default()
};

struct map
{
    struct strbuf name;
    struct map_grid grid;
    struct map_palette palette;
    map_level_arr levels;          // Bottom-to-top (>= 1 level)
    map_id active_level;
    map_layer_def_arr default_layers;

    uint64_t next_id_seq;          // Monotonic >= 1; never decremented
    uint64_t tree_gen;             // Runtime structure/name/layer/order gen (for select_tree)
    uint64_t edit_gen;             // Runtime monotonic entity gen counter
    struct htable id_index;        // map_id -> packed lookup
    arr(struct map_shift_hook) shift_hooks;
    arr(struct map_free_hook) free_hooks;
};


// -----------------------------------------------------------------------------
// lifecycle & IDs
// -----------------------------------------------------------------------------

void map_free(struct map *);
locus_alloc(map_free) struct map *map_alloc(struct map_opts);
locus_alloc(map_free) struct map *map_alloc_preset(
        enum map_preset_id, struct str name,
        const struct map_layer_def *default_layers, size_t default_layers_len);

[[nodiscard]] map_id map_new_id(struct map *, enum map_kind);
size_t map_collect_used_colors(
        const struct map *, size_t max_len, map_rgba_arr *out);


// -----------------------------------------------------------------------------
// levels & height-class layers
// -----------------------------------------------------------------------------

[[nodiscard]] struct map_level *map_active_level(struct map *);
[[nodiscard]] const struct map_level *map_active_level_c(const struct map *);
[[nodiscard]] bool map_set_active_level(struct map *, map_id level_id);
[[nodiscard]] struct map_level *map_level(struct map *, map_id);
[[nodiscard]] const struct map_level *map_level_c(const struct map *, map_id);
[[nodiscard]] size_t map_level_index(const struct map *, map_id);

[[nodiscard]] map_id map_add_level(struct map *, struct str name, size_t at_ix);
[[nodiscard]] bool map_del_level(struct map *, map_id);
void map_level_free(struct map_level *);
[[nodiscard]] bool map_detach_level(
        struct map *, map_id level_id, struct map_level *out, size_t *out_ix);
[[nodiscard]] bool map_restore_level(
        struct map *, struct map_level *owned_lvl, size_t at_ix);
[[nodiscard]] bool map_move_level(struct map *, map_id, size_t to_ix);
[[nodiscard]] bool map_level_set_name(struct map *, map_id level_id, struct str name);
void map_level_set_bg(
        struct map_level *, struct str uri, uint32_t w, uint32_t h,
        double scale, struct rgba tint, bool blur_below);

[[nodiscard]] struct map_layer *map_layer(
        struct map *, map_id layer_id, struct map_level **out_lvl);
[[nodiscard]] const struct map_layer *map_layer_c(
        const struct map *, map_id layer_id, const struct map_level **out_lvl);
[[nodiscard]] struct map_layer *map_active_layer(struct map *);
[[nodiscard]] const struct map_layer *map_active_layer_c(const struct map *);
[[nodiscard]] bool map_set_active_layer(struct map *, map_id layer_id);
[[nodiscard]] size_t map_layer_index(const struct map_level *, map_id);

[[nodiscard]] map_id map_add_layer(
        struct map *, map_id level_id,
        const struct map_layer_def *def, size_t at_ix);
[[nodiscard]] bool map_del_layer(struct map *, map_id layer_id);
void map_layer_free(struct map_layer *);
[[nodiscard]] struct map_layer map_layer_clone(const struct map_layer *);
[[nodiscard]] bool map_restore_layer(
        struct map *, map_id level_id, const struct map_layer *src, size_t at_ix);
[[nodiscard]] bool map_move_layer(
        struct map *, map_id layer_id, size_t to_ix);
// Assigning slot 1..10 clears that slot from any sibling layer on the same level.
[[nodiscard]] bool map_layer_set_slot(
        struct map *, map_id layer_id, uint8_t slot);
[[nodiscard]] bool map_layer_set_height(
        struct map *, map_id layer_id, double shadow_h);
[[nodiscard]] bool map_layer_set_name(
        struct map *, map_id layer_id, struct str name);
[[nodiscard]] bool map_layer_set_visible(
        struct map *, map_id layer_id, bool visible);
[[nodiscard]] bool map_layer_set_locked(
        struct map *, map_id layer_id, bool locked);
[[nodiscard]] bool map_layer_set_printable(
        struct map *, map_id layer_id, bool printable);


// -----------------------------------------------------------------------------
// entities & lighting
// -----------------------------------------------------------------------------

[[nodiscard]] enum map_kind map_entity_kind(const struct map *, map_id id);
[[nodiscard]] map_id map_entity_level_id(const struct map *, map_id id);
[[nodiscard]] map_id map_entity_layer_id(const struct map *, map_id id);
[[nodiscard]] bool map_entity_valid(const struct map *, map_id id);

[[nodiscard]] struct map_path *map_path_get(struct map *, map_id id);
[[nodiscard]] const struct map_path *map_path_get_c(const struct map *, map_id id);
[[nodiscard]] struct map_wall *map_wall_get(struct map *, map_id id);
[[nodiscard]] const struct map_wall *map_wall_get_c(const struct map *, map_id id);
[[nodiscard]] struct map_portal *map_portal_get(struct map *, map_id id);
[[nodiscard]] const struct map_portal *map_portal_get_c(const struct map *, map_id id);
[[nodiscard]] struct map_object *map_object_get(struct map *, map_id id);
[[nodiscard]] const struct map_object *map_object_get_c(const struct map *, map_id id);
[[nodiscard]] struct map_text *map_text_get(struct map *, map_id id);
[[nodiscard]] const struct map_text *map_text_get_c(const struct map *, map_id id);
[[nodiscard]] struct map_light *map_light_get(struct map *, map_id id);
[[nodiscard]] const struct map_light *map_light_get_c(const struct map *, map_id id);
[[nodiscard]] struct map_group *map_group_get(struct map *, map_id id);
[[nodiscard]] const struct map_group *map_group_get_c(const struct map *, map_id id);
[[nodiscard]] struct map_brush *map_brush_get(struct map *, map_id id);
[[nodiscard]] const struct map_brush *map_brush_get_c(const struct map *, map_id id);
[[nodiscard]] struct map_curve *map_entity_curve(struct map *, map_id id);
[[nodiscard]] const struct map_curve *map_entity_curve_c(const struct map *, map_id id);
[[nodiscard]] bool map_entity_curve_bounds_ok(
        const struct map *, map_id id, const struct map_curve *);
[[nodiscard]] const struct map_asset_ref *map_entity_asset_c(const struct map *, map_id id);
[[nodiscard]] struct bbox map_entity_bounds(const struct map *, map_id id);

[[nodiscard]] map_id map_add_path(
        struct map *, map_id layer_id, const struct map_path *src);
[[nodiscard]] map_id map_add_wall(
        struct map *, map_id layer_id, const struct map_wall *src);
[[nodiscard]] map_id map_add_portal(
        struct map *, map_id layer_id, const struct map_portal *src);
[[nodiscard]] map_id map_add_object(
        struct map *, map_id layer_id, const struct map_object *src);
[[nodiscard]] map_id map_add_text(
        struct map *, map_id layer_id, const struct map_text *src);
[[nodiscard]] map_id map_add_light(
        struct map *, map_id level_id, const struct map_light *src);
[[nodiscard]] map_id map_add_brush(
        struct map *, map_id layer_id, const struct map_brush *src);

[[nodiscard]] bool map_restore_path(struct map *, const struct map_path *src);
[[nodiscard]] bool map_restore_wall(struct map *, const struct map_wall *src);
[[nodiscard]] bool map_restore_portal(struct map *, const struct map_portal *src);
[[nodiscard]] bool map_restore_object(struct map *, const struct map_object *src);
[[nodiscard]] bool map_restore_text(struct map *, const struct map_text *src);
[[nodiscard]] bool map_restore_light(
        struct map *, map_id level_id, const struct map_light *src);
[[nodiscard]] bool map_restore_brush(struct map *, const struct map_brush *src);
[[nodiscard]] bool map_level_set_lighting(
        struct map *, map_id level_id, const struct map_light_env *env);

// Returns false if deleting a wall that still has anchored portals or a non-empty group.
[[nodiscard]] bool map_del_entity(struct map *, map_id id);

void map_wall_portals_collect(
        const struct map *, map_id host_id, map_portal_ref_arr *out);
[[nodiscard]] bool map_resolve_portal_host(
        const struct map *, const struct map_portal *,
        struct map_wall *out_tmp, const struct map_wall **out_host);
[[nodiscard]] bool map_entity_sync_spatial(struct map *, map_id id);
[[nodiscard]] bool map_entity_set_layer(
        struct map *, map_id id, map_id new_layer_id);
// Scales hosted portals' scale and host.offset proportionally when called on a
// group (matching map_bundle_stamp); direct calls on a single hosted portal fail.
[[nodiscard]] bool map_entity_transform(
        struct map *, map_id id, struct pt pivot, double d_angle, double scale_factor);

// Intra-layer Z-order manipulation & exact undo permutation restore.
[[nodiscard]] bool map_layer_reorder_items(
        struct map *, map_id layer_id, const map_id *ids, size_t len, enum map_zorder_op);
[[nodiscard]] bool map_layer_set_items_order(
        struct map *, map_id layer_id, const map_id *items, size_t len);

// Cross-layer nested groups (<= map_group_max_depth).
[[nodiscard]] map_id map_entity_group_id(const struct map *, map_id id);
[[nodiscard]] map_id map_entity_top_group(const struct map *, map_id id);
[[nodiscard]] bool map_entity_in_group(const struct map *, map_id id, map_id group_id);
[[nodiscard]] uint32_t map_group_ancestor_depth(const struct map *, map_id group_id);
void map_group_collect_leaves(const struct map *, map_id group_id, map_id_arr *out);
[[nodiscard]] bool map_cfg_read_shadow_h(struct reader *in, double *out_h);
[[nodiscard]] struct bbox map_group_bounds(const struct map *, map_id group_id);
[[nodiscard]] map_id map_add_group(
        struct map *, map_id level_id, struct str name,
        map_id parent_group_id, const map_id *member_ids, size_t member_len);
[[nodiscard]] bool map_restore_group(
        struct map *, map_id level_id, const struct map_group *src);
[[nodiscard]] bool map_ungroup(struct map *, map_id group_id);

void map_level_extract_lights(
        const struct map_level *, bool printable_only, double tol,
        map_light_wall_arr *out);


// -----------------------------------------------------------------------------
// areas & live extrusions
// -----------------------------------------------------------------------------

[[nodiscard]] map_id map_level_find_layer_by_name(
        const struct map_level *, struct str name, map_id fallback_id);

[[nodiscard]] struct map_area *map_area_get(struct map *, map_id id);
[[nodiscard]] const struct map_area *map_area_get_c(const struct map *, map_id id);
[[nodiscard]] struct map_area_op *map_area_op_get(
        struct map *, map_id id, struct map_area **out_area);
[[nodiscard]] const struct map_area_op *map_area_op_get_c(
        const struct map *, map_id id, const struct map_area **out_area);

[[nodiscard]] map_id map_add_area(
        struct map *, map_id level_id, const struct map_area *src);
[[nodiscard]] bool map_restore_area(
        struct map *, map_id level_id, const struct map_area *src);
[[nodiscard]] map_id map_add_area_op(
        struct map *, map_id area_id, map_id layer_id, const struct map_area_op *src);
[[nodiscard]] bool map_restore_area_op(
        struct map *, map_id area_id, const struct map_area_op *src);
[[nodiscard]] bool map_del_area_op(struct map *, map_id op_id);
[[nodiscard]] bool map_area_op_move(struct map *, map_id op_id, size_t to_ix);

void map_host_portals_collect(
        const struct map *, map_id host_id, uint32_t ring_id,
        map_portal_ref_arr *out);
void map_area_portals_collect(
        const struct map *, map_id area_id, map_portal_ref_arr *out);


// -----------------------------------------------------------------------------
// non-destructive 4-edge resize & validation
// -----------------------------------------------------------------------------

void map_add_free_hook(struct map *, map_free_fn, void *ctx);
void map_del_free_hook(struct map *, map_free_fn, void *ctx);
void map_add_shift_hook(struct map *, map_shift_fn, void *ctx);
void map_del_shift_hook(struct map *, map_shift_fn, void *ctx);

// Adjusts [0..W]x[0..H] across all 4 edges; Left/Top deltas shift every level's
// BVH and registered shift hooks by (+d_left, +d_top) non-destructively.
[[nodiscard]] bool map_resize(
        struct map *,
        int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom);

// History-backed resize: snapshots per-level BVH tight boxes before apply so
// revert restores bit-identical doubles without (x + d) - d ULP drift.
[[nodiscard]] hist_id map_hist_resize(
        struct map *, struct hist_tree *,
        int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom);

[[nodiscard]] bool map_index_rebuild_level(
        struct map *, size_t lvl_ix, uint64_t *out_max_seq);

void map_bump_tree_gen(struct map *);
void map_entity_bump_gen(struct map *, map_id id);
void map_bump_cut_gen(struct map *, map_id host_id);

[[nodiscard]] bool map_validate(const struct map *);
[[nodiscard]] bool map_validate_entity(const struct map *, map_id id);
