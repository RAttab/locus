/* group.h
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// group
// -----------------------------------------------------------------------------

constexpr uint32_t map_group_max_depth = 16;

struct map_group
{
    map_id id, group_id;
    bvh_node spatial_node;
    locus_pad(4);

    struct strbuf name;
    map_id_arr members;
};
typedef arr(struct map_group) map_group_arr;

[[nodiscard]] static inline bool map_kind_groupable(enum map_kind kind)
{
    switch (kind)
    {
    case map_kind_path:
    case map_kind_wall:
    case map_kind_portal:
    case map_kind_object:
    case map_kind_group:
    case map_kind_text:
    case map_kind_light: { return true; }
    default:            { return false; }
    }
}

[[nodiscard]] struct map_group map_group_default(void);
void map_group_free(struct map_group *);
[[nodiscard]] struct map_group map_group_clone(const struct map_group *);
// Compares value fields (group_id, name, members), ignoring id/spatial_node.
[[nodiscard]] bool map_group_eq(const struct map_group *, const struct map_group *);
[[nodiscard]] bool map_group_valid(const struct map_group *);
