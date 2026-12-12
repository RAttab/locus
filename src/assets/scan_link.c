/* scan_link.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

struct scan_link_item
{
    uint32_t ix;
    struct str name;
    struct str base;
    struct str dir;
};

typedef arr(struct assets_link) scan_link_arr;
typedef arr(struct scan_link_item) scan_link_item_arr;

struct scan_link_ctx
{
    struct assets_catalog_builder *b;
    uint32_t start;
    uint32_t count;
    scan_link_arr *adj;
};

static bool scan_in_dd_subdir(struct str rel, struct str tex_pfx, struct str sub_pfx)
{
    return str_starts_with_ci(rel, tex_pfx) || str_starts_with_ci(rel, sub_pfx);
}

static struct str scan_strip_base_ci(
        struct str stem, const struct str *sufs, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        struct str b = str_strip_suffix_ci(stem, sufs[i]);
        if (b.len && b.len < stem.len) return b;
    }
    return stem;
}

static void scan_link_add_one(
        scan_link_arr *adj, uint32_t slot, asset_id target, enum asset_link_kind kind)
{
    for (size_t i = 0; i < adj[slot].len; ++i) {
        if (adj[slot].v[i].target == target && adj[slot].v[i].kind == kind)
            return;
    }
    arr_push(&adj[slot], (struct assets_link) { .target = target, .kind = kind });
}

static void scan_link_pair(
        struct scan_link_ctx *lc, uint32_t a, uint32_t b, enum asset_link_kind kind)
{
    if (a == b) return;
    asset_id id_a = lc->b->entries.v[lc->start + a].id;
    asset_id id_b = lc->b->entries.v[lc->start + b].id;
    scan_link_add_one(lc->adj, a, id_b, kind);
    scan_link_add_one(lc->adj, b, id_a, kind);
}

static void scan_link_match_prefer_dir(
        struct scan_link_ctx *lc,
        const struct scan_link_item *lhs, size_t lhs_len,
        const struct scan_link_item *rhs, size_t rhs_len,
        enum asset_link_kind kind)
{
    for (size_t i = 0; i < lhs_len; ++i) {
        bool matched_dir = false;
        for (size_t j = 0; j < rhs_len; ++j) {
            if (!str_eq_ci(lhs[i].base, rhs[j].base)) continue;
            if (!str_eq_ci(lhs[i].dir, rhs[j].dir)) continue;
            scan_link_pair(lc, lhs[i].ix, rhs[j].ix, kind);
            matched_dir = true;
        }
        if (matched_dir) continue;

        for (size_t j = 0; j < rhs_len; ++j) {
            if (str_eq_ci(lhs[i].base, rhs[j].base))
                scan_link_pair(lc, lhs[i].ix, rhs[j].ix, kind);
        }
    }
}


// -----------------------------------------------------------------------------
// wall_end linking
// -----------------------------------------------------------------------------

static struct str scan_wall_base(struct str stem, bool is_end)
{
    static const struct str end_sufs[] = { str_lit("_wall_end"), str_lit("_end") };
    static const struct str wall_sufs[] = { str_lit("_wall") };
    return is_end
        ? scan_strip_base_ci(stem, end_sufs, array_len(end_sufs))
        : scan_strip_base_ci(stem, wall_sufs, array_len(wall_sufs));
}

static void scan_link_walls(struct scan_link_ctx *lc)
{
    locus_cleanup(arr_cleanup) arr(struct scan_link_item) walls = {0};
    locus_cleanup(arr_cleanup) arr(struct scan_link_item) ends = {0};

    for (uint32_t i = 0; i < lc->count; ++i) {
        const struct assets_entry_rec *e = &lc->b->entries.v[lc->start + i];
        if (e->kind != asset_kind_wall) continue;

        struct str rel = assets_builder_str(lc->b, e->rel_path);
        if (!scan_in_dd_subdir(rel, str_lit("textures/walls/"), str_lit("walls/")))
            continue;

        bool is_end = (e->flags & asset_flag_wall_end) != 0;
        struct str name = assets_builder_str(lc->b, e->name);
        struct scan_link_item item = {
            .ix = i,
            .name = name,
            .base = scan_wall_base(name, is_end),
            .dir = path_parent(rel),
        };
        if (is_end) arr_push(&ends, item);
        else arr_push(&walls, item);
    }

    if (ends.len && walls.len) {
        scan_link_match_prefer_dir(
                lc, ends.v, ends.len, walls.v, walls.len, asset_link_wall_end);
    }
}


// -----------------------------------------------------------------------------
// cave linking
// -----------------------------------------------------------------------------

static struct str scan_cave_base(struct str stem)
{
    static const struct str sufs[] = {
        str_lit("_floor"), str_lit("_ground"), str_lit("_wall"),
    };
    return scan_strip_base_ci(stem, sufs, array_len(sufs));
}

static bool scan_cave_is_generic_floor(struct str name)
{
    return str_eq_ci(name, str_lit("floor")) || str_eq_ci(name, str_lit("ground"));
}

static void scan_link_caves(struct scan_link_ctx *lc)
{
    locus_cleanup(arr_cleanup) arr(struct scan_link_item) floors = {0};
    locus_cleanup(arr_cleanup) arr(struct scan_link_item) walls = {0};

    for (uint32_t i = 0; i < lc->count; ++i) {
        const struct assets_entry_rec *e = &lc->b->entries.v[lc->start + i];
        if (e->kind != asset_kind_floor && e->kind != asset_kind_wall) continue;

        struct str rel = assets_builder_str(lc->b, e->rel_path);
        if (!scan_in_dd_subdir(rel, str_lit("textures/caves/"), str_lit("caves/")))
            continue;

        struct str name = assets_builder_str(lc->b, e->name);
        struct scan_link_item item = {
            .ix = i,
            .name = name,
            .base = scan_cave_base(name),
            .dir = path_parent(rel),
        };
        if (e->kind == asset_kind_floor) arr_push(&floors, item);
        else arr_push(&walls, item);
    }

    if (!floors.len || !walls.len) return;

    // Pair sibling <dir>/floor.* <-> <dir>/wall.* strictly within the same parent dir.
    locus_cleanup(arr_cleanup) arr(struct scan_link_item) named_floors = {0};
    locus_cleanup(arr_cleanup) arr(struct scan_link_item) named_walls = {0};

    for (size_t i = 0; i < floors.len; ++i) {
        if (!scan_cave_is_generic_floor(floors.v[i].name)) {
            arr_push(&named_floors, floors.v[i]);
            continue;
        }
        for (size_t j = 0; j < walls.len; ++j) {
            if (str_eq_ci(walls.v[j].name, str_lit("wall"))
             && str_eq_ci(floors.v[i].dir, walls.v[j].dir))
                scan_link_pair(lc, floors.v[i].ix, walls.v[j].ix, asset_link_cave);
        }
    }

    for (size_t j = 0; j < walls.len; ++j) {
        if (!str_eq_ci(walls.v[j].name, str_lit("wall")))
            arr_push(&named_walls, walls.v[j]);
    }

    if (named_floors.len && named_walls.len) {
        scan_link_match_prefer_dir(
                lc, named_floors.v, named_floors.len,
                named_walls.v, named_walls.len, asset_link_cave);
    }
}


// -----------------------------------------------------------------------------
// material linking
// -----------------------------------------------------------------------------

static struct str scan_material_floor_base(struct str stem)
{
    static const struct str sufs[] = { str_lit("_tile"), str_lit("_floor") };
    return scan_strip_base_ci(stem, sufs, array_len(sufs));
}

static void scan_link_materials_collect(
        struct scan_link_ctx *lc,
        scan_link_item_arr *mat_floors,
        scan_link_item_arr *mat_paths,
        scan_link_item_arr *tile_floors,
        scan_link_item_arr *border_paths)
{
    static const struct str border_sufs[] = { str_lit("_border") };

    for (uint32_t i = 0; i < lc->count; ++i) {
        const struct assets_entry_rec *e = &lc->b->entries.v[lc->start + i];
        if (e->kind != asset_kind_floor && e->kind != asset_kind_path) continue;

        struct str rel = assets_builder_str(lc->b, e->rel_path);
        struct str name = assets_builder_str(lc->b, e->name);
        struct str dir = path_parent(rel);
        bool in_mat = scan_in_dd_subdir(
                rel, str_lit("textures/materials/"), str_lit("materials/"));

        if (e->kind == asset_kind_floor && in_mat) {
            arr_push(mat_floors, (struct scan_link_item) {
                .ix = i, .name = name,
                .base = scan_material_floor_base(name), .dir = dir,
            });
        }
        if (e->kind == asset_kind_floor) {
            struct str b = str_strip_suffix_ci(name, str_lit("_tile"));
            if (b.len && b.len < name.len) {
                arr_push(tile_floors, (struct scan_link_item) {
                    .ix = i, .name = name, .base = b, .dir = dir,
                });
            }
        }
        if (e->kind == asset_kind_path && in_mat) {
            arr_push(mat_paths, (struct scan_link_item) {
                .ix = i, .name = name,
                .base = scan_strip_base_ci(name, border_sufs, array_len(border_sufs)),
                .dir = dir,
            });
        }
        if (e->kind == asset_kind_path) {
            struct str b = str_strip_suffix_ci(name, str_lit("_border"));
            if (b.len && b.len < name.len) {
                arr_push(border_paths, (struct scan_link_item) {
                    .ix = i, .name = name, .base = b, .dir = dir,
                });
            }
        }
    }
}

static void scan_link_materials(struct scan_link_ctx *lc)
{
    locus_cleanup(arr_cleanup) scan_link_item_arr mat_floors = {0};
    locus_cleanup(arr_cleanup) scan_link_item_arr mat_paths = {0};
    locus_cleanup(arr_cleanup) scan_link_item_arr tile_floors = {0};
    locus_cleanup(arr_cleanup) scan_link_item_arr border_paths = {0};

    scan_link_materials_collect(
            lc, &mat_floors, &mat_paths, &tile_floors, &border_paths);

    if (mat_floors.len && mat_paths.len) {
        scan_link_match_prefer_dir(
                lc, mat_floors.v, mat_floors.len,
                mat_paths.v, mat_paths.len, asset_link_material);
    }
    if (tile_floors.len && border_paths.len) {
        scan_link_match_prefer_dir(
                lc, tile_floors.v, tile_floors.len,
                border_paths.v, border_paths.len, asset_link_material);
    }
}


// -----------------------------------------------------------------------------
// pack/root companion linking entrypoint
// -----------------------------------------------------------------------------

static void assets_scan_link_range(
        struct assets_catalog_builder *b, uint32_t entry_start, uint32_t entry_count)
{
    if (entry_count < 2) return;

    scan_link_arr *adj = mem_array_alloc_t(scan_link_arr, entry_count);
    struct scan_link_ctx lc = {
        .b = b, .start = entry_start, .count = entry_count, .adj = adj,
    };

    scan_link_walls(&lc);
    scan_link_caves(&lc);
    scan_link_materials(&lc);

    for (uint32_t i = 0; i < entry_count; ++i) {
        if (adj[i].len) {
            struct assets_entry_rec *e = &b->entries.v[entry_start + i];
            e->link_off = (uint32_t) b->links.len;
            e->link_len = (uint32_t) adj[i].len;
            arr_append(&b->links, adj[i].v, adj[i].len);
        }
        arr_free(&adj[i]);
    }
    mem_free(adj);
}
