/* bundle.h
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// bundle & stamp options
// -----------------------------------------------------------------------------

struct map_bundle_item
{
    uint32_t local_id;       // 1-based topological ID within bundle
    enum map_kind kind;      // object, path, wall, portal, text, light, group, area
    locus_pad(3);

    uint32_t group_local_id; // 0 if top-level in bundle, else parent group's local_id
    uint32_t host_local_id;  // For hosted portal: host wall/area local_id; 0 if freestanding
    uint32_t area_op_ix;     // When host is an area: wall op index in area.ops[]
    locus_pad(4);

    map_id src_layer_id;     // Source layer ID (0 for group/area or loaded prefab)
    struct strbuf layer_name;// Source layer name for cross-level / prefab layer matching
    strbuf_arr op_layer_names; // For kind == map_kind_area: layer names per area.ops[]

    union {
        struct map_object object;
        struct map_path path;
        struct map_wall wall;
        struct map_portal portal;
        struct map_text text;
        struct map_light light;
        struct map_group group;
        struct map_area area;
    };
};
typedef arr(struct map_bundle_item) map_bundle_item_arr;

struct map_bundle
{
    struct strbuf name;
    strbuf_arr tags;
    struct pt origin;           // Union bounds center in capture coords; (0, 0) in prefabs
    struct { double w, h; } dim;// Union bounds width & height [cells]
    map_bundle_item_arr items;
};

struct map_bundle_stamp_opts
{
    struct pt pos;              // Target world center (maps to bundle->origin)
    double angle;               // Optional rotation [rad] around pos
    double scale;               // Uniform scale (0.0 treated as 1.0)
    struct { bool x, y; } flip; // Mirror around pos before rotate
    bool prefer_src_layer_id;   // Preserve exact src_layer_id if present on active_level
    bool wrap_as_group;         // Wrap multiple/leaf top-level items into group named bundle->name
    locus_pad(4);
    map_id fallback_layer_id;   // Fallback layer (0 -> active_level->active_layer)
    map_id parent_group_id;     // Optional target parent group on active_level
};

void map_bundle_item_free(struct map_bundle_item *);
void map_bundle_free(struct map_bundle *);
[[nodiscard]] struct map_bundle map_bundle_clone(const struct map_bundle *);
[[nodiscard]] bool map_bundle_eq(
        const struct map_bundle *, const struct map_bundle *);
[[nodiscard]] bool map_bundle_valid(const struct map_bundle *);
[[nodiscard]] bool map_bundle_shift(struct map_bundle *, double dx, double dy);

[[nodiscard]] bool map_bundle_xform_pt(
        struct pt p, struct pt origin, struct map_bundle_stamp_opts opts,
        double scale, double ca, double sa, struct pt *out);
[[nodiscard]] bool map_bundle_xform_curve(
        struct map_curve *c, struct pt origin, struct map_bundle_stamp_opts opts,
        double scale);

[[nodiscard]] bool map_bundle_capture(
        const struct map *, const map_id *ids, size_t len,
        bool include_areas, struct map_bundle *out);
// Scales hosted portals' scale and host.offset proportionally (matching group map_entity_transform).
[[nodiscard]] bool map_bundle_stamp(
        struct map *, const struct map_bundle *,
        struct map_bundle_stamp_opts,
        map_id_arr *out_top_ids, map_id_arr *out_all_ids);
