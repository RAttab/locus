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
    map_id layer_id; // Synced to host->layer_id whenever host_id != map_id_nil
    bvh_node spatial_node;
    locus_pad(4);

    struct strbuf name;
    struct map_asset_ref asset;

    map_id host_id;     // map_id_nil -> freestanding; else wall (or future area) id
    uint32_t host_ring; // 0 for standalone walls; ring index for future Areas
    uint32_t seg_ix;    // Host curve logical segment index
    double seg_t;       // Normalized [0, 1] along host segment

    struct pt pos;      // Freestanding world center (ignored when hosted)
    double angle;       // Freestanding orientation [rad] (ignored when hosted)
    double width;       // World cutout/visual span (default 1.0 cells)
    bool flipped;
    enum map_portal_light light_state;
    struct rgba window_tint;
    double window_opacity; // [0..1], default 0.35
};
typedef arr(struct map_portal) map_portal_arr;
typedef arr(const struct map_portal *) map_portal_ref_arr;

struct map_portal_pose
{
    struct pt center;        // Visual center (offset to match wall Left/Right alignment when hosted)
    struct pt base_center;   // Host centerline point (freestanding == center)
    double angle;            // Forward tangent angle [rad]
    double thickness;        // Render thickness (wall thickness or portal default)
    double arc_s;            // Host centerline arc position when hosted
    bool anchored;
};

[[nodiscard]] struct map_portal map_portal_default(void);
void map_portal_free(struct map_portal *);
[[nodiscard]] struct map_portal map_portal_clone(const struct map_portal *);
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
