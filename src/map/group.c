/* group.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// group API
// -----------------------------------------------------------------------------

struct map_group map_group_default(void)
{
    return (struct map_group) {0};
}

void map_group_free(struct map_group *g)
{
    if (!g) return;
    strbuf_free(&g->name);
    arr_free(&g->members);
    *g = (struct map_group) {0};
}

struct map_group map_group_clone(const struct map_group *src)
{
    assert(src);
    struct map_group dst = {
        .id = src->id,
        .group_id = src->group_id,
        .spatial_node = src->spatial_node,
        .name = strbuf_clone(&src->name),
    };
    arr_copy(&dst.members, &src->members);
    return dst;
}

bool map_group_eq(const struct map_group *a, const struct map_group *b)
{
    assert(a && b);
    if (a->group_id != b->group_id) return false;
    if (!str_eq(strbuf_str(&a->name), strbuf_str(&b->name))) return false;
    if (a->members.len != b->members.len) return false;
    for (size_t i = 0; i < a->members.len; ++i) {
        if (a->members.v[i] != b->members.v[i]) return false;
    }
    return true;
}

bool map_group_valid(const struct map_group *g)
{
    if (!g) return false;
    if (!map_valid_opt_name(strbuf_str(&g->name))) return false;
    if (g->id != map_id_nil && g->id == g->group_id) return false;
    if (g->group_id != map_id_nil && map_id_kind(g->group_id) != map_kind_group)
        return false;

    for (size_t i = 0; i < g->members.len; ++i) {
        map_id mid = g->members.v[i];
        if (!mid || mid == g->id || !map_kind_groupable(map_id_kind(mid)))
            return false;
        for (size_t j = 0; j < i; ++j) {
            if (g->members.v[j] == mid) return false;
        }
    }
    return true;
}
