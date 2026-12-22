/* portal.h
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// portal
// -----------------------------------------------------------------------------

enum map_portal_light : uint8_t
{
    map_portal_closed = 0,
    map_portal_open,
    map_portal_window,
};
static_assert(sizeof(enum map_portal_light) == 1);

struct map_portal
{
    map_id id;
    map_id layer_id; // Synced to host->layer_id whenever host.id != map_id_nil
    map_id group_id;
    bvh_node spatial_node;
    locus_pad(4);

    struct strbuf name;
    struct map_asset_ref asset;

    struct {
        map_id id;              // map_id_nil -> freestanding; else wall (or future area) id
        uint32_t ring;          // 0 for standalone walls; ring index for future Areas
        struct map_seg_pos seg; // Host curve logical segment index and normalized [0, 1] t
        double offset;          // Lateral offset along host wall normal [cells], default 0.0
    } host;

    struct pt pos; // Freestanding world center (ignored when hosted)
    double angle;  // Freestanding orientation [rad] (ignored when hosted)
    double scale;  // Default 1.0 multiplier on natural asset size (w/256 x h/256 cells)
    bool flipped;

    struct {
        bool enabled; // Default true; false draws over host wall without punching visual gap
        double scale; // Default 1.0 multiplier on visual wall cutout width (> 0)
    } cut;

    struct {
        enum map_portal_light state;
        struct rgba tint;
        double opacity; // [0..1], default 0.35
    } light;
};
typedef arr(struct map_portal) map_portal_arr;
typedef arr(const struct map_portal *) map_portal_ref_arr;

struct map_portal_pose
{
    struct pt center;        // Visual center (spine + wall_offset along left normal when hosted)
    struct pt base_center;   // Host centerline point (freestanding == center)
    double angle;            // Forward tangent angle [rad]
    double width;            // Effective world cutout/visual span
    double thickness;        // Render depth (natural h/256 * scale, or host/fallback if untextured)
    double arc_s;            // Host centerline arc position when hosted
    bool anchored;
};

[[nodiscard]] static inline double map_portal_width(const struct map_portal *p)
{
    assert(p);
    return map_asset_natural_dim(p->asset.w, map_portal_fallback_width) * p->scale;
}

[[nodiscard]] static inline double map_portal_depth(
        const struct map_portal *p, const struct map_wall *opt_host)
{
    assert(p);
    if (p->asset.w > 0 && p->asset.h > 0)
        return ((double) p->asset.h / map_asset_ppc) * p->scale;
    if (p->host.id != map_id_nil && opt_host)
        return map_wall_thickness(opt_host);
    return map_portal_fallback_depth * p->scale;
}

[[nodiscard]] struct map_portal map_portal_default(void);
void map_portal_free(struct map_portal *);
[[nodiscard]] struct map_portal map_portal_clone(const struct map_portal *);
// Compares value fields (layer_id, group_id, and host anchor), ignoring id/spatial_node.
[[nodiscard]] bool map_portal_eq(const struct map_portal *, const struct map_portal *);
[[nodiscard]] bool map_portal_valid(const struct map_portal *);

[[nodiscard]] bool map_portal_pose_eval(
        const struct map_portal *,
        const struct map_wall *opt_host,
        const struct map_curve_flat *opt_host_flat,
        struct map_portal_pose *out);
[[nodiscard]] struct bbox map_portal_bounds(
        const struct map_portal *, const struct map_wall *opt_host);

void map_portal_remap_insert(
        struct map_portal *, uint32_t ins_seg, double split_t);
void map_portal_remap_delete(
        struct map_portal *, const struct map_curve_flat *new_flat, struct pt old_world_pos);

void map_portal_extract_freestanding_light(
        const struct map_portal *, double layer_shadow_h, map_light_wall_arr *out);
