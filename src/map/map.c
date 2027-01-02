/* map.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static struct map_layer_def map_layer_def_copy(
        const struct map_layer_def *src, uint8_t slot);

static bool map_valid_height(double shadow_h)
{
    return !isnan(shadow_h) && shadow_h >= 0.0;
}

static inline double map_norm_height(double shadow_h)
{
    return shadow_h == 0.0 ? 0.0 : shadow_h;
}

static uint8_t map_claim_slot(uint32_t *used_slots, uint8_t slot)
{
    if (!slot) return 0;
    uint32_t bit = 1U << slot;
    if (*used_slots & bit) return 0;
    *used_slots |= bit;
    return slot;
}

static uint64_t map_pack_level_ix(size_t lvl_ix)
{
    return (uint64_t) lvl_ix << 32;
}

static uint64_t map_pack_layer_ix(size_t lvl_ix, size_t layer_ix)
{
    return ((uint64_t) lvl_ix << 32) | ((uint64_t) layer_ix + 1ULL);
}

static uint64_t map_pack_entity_ix(size_t lvl_ix, size_t ent_ix)
{
    return ((uint64_t) lvl_ix << 32) | (uint64_t) ent_ix;
}

static_assert(map_max_levels <= (1U << (64 - map_area_op_lvl_shift)));
static uint64_t map_pack_area_op_ix(size_t lvl_ix, size_t area_ix, size_t op_ix)
{
    assert(lvl_ix < map_max_levels);
    assert(area_ix <= map_area_op_area_mask);
    assert(op_ix <= map_area_op_ix_mask);
    return ((uint64_t) lvl_ix << map_area_op_lvl_shift) |
           ((uint64_t) area_ix << map_area_op_area_shift) |
           (uint64_t) op_ix;
}

static bool map_valid_id(const struct map *m, map_id id, enum map_kind kind);
static bool map_valid_layer_fields(
        const struct map *m, const struct map_layer *layer, uint32_t *slot_mask);
static void map_reindex_entities(struct map *m, size_t lvl_ix);
static void map_unindex_entities(struct map *m, const struct map_level *lvl);
static void map_del_layer_entities(struct map *m, struct map_level *lvl, map_id layer_id);
static bool map_validate_level_entities(
        const struct map *m, const struct map_level *lvl,
        size_t lvl_ix, bool check_index, size_t *out_ids);

void map_bump_tree_gen(struct map *m)
{
    assert(m);
    m->tree_gen++;
}

void map_entity_bump_gen(struct map *m, map_id id)
{
    assert(m);
    switch (map_id_kind(id))
    {
    case map_kind_path: {
        struct map_path *p = map_path_get(m, id);
        if (p) p->gen = ++m->edit_gen;
        break;
    }
    case map_kind_wall: {
        struct map_wall *w = map_wall_get(m, id);
        if (w) w->gen = ++m->edit_gen;
        break;
    }
    case map_kind_area: {
        struct map_area *a = map_area_get(m, id);
        if (a) {
            a->gen = ++m->edit_gen;
            for (size_t j = 0; j < a->ops.len; ++j)
                a->ops.v[j].gen = ++m->edit_gen;
        }
        break;
    }
    case map_kind_area_op: {
        struct map_area_op *op = map_area_op_get(m, id, nullptr);
        if (op) op->gen = ++m->edit_gen;
        break;
    }
    case map_kind_brush: {
        struct map_brush *br = map_brush_get(m, id);
        if (br) m->edit_gen = br->gen = locus_max(br->gen, m->edit_gen) + 1U;
        break;
    }
    default: { break; }
    }
}

void map_bump_cut_gen(struct map *m, map_id host_id)
{
    assert(m);
    if (host_id == map_id_nil) return;
    enum map_kind hk = map_id_kind(host_id);
    if (hk == map_kind_wall) {
        struct map_wall *w = map_wall_get(m, host_id);
        if (w) w->cut_gen = ++m->edit_gen;
    }
    else if (hk == map_kind_area_op) {
        struct map_area_op *op = map_area_op_get(m, host_id, nullptr);
        if (op) op->cut_gen = ++m->edit_gen;
    }
}

void map_layer_free(struct map_layer *layer)
{
    if (!layer) return;
    strbuf_free(&layer->name);
    arr_free(&layer->items);
    *layer = (struct map_layer) {0};
}

struct map_layer map_layer_clone(const struct map_layer *src)
{
    assert(src);
    return (struct map_layer) {
        .id = src->id,
        .name = strbuf_clone(&src->name),
        .shadow_h = map_norm_height(src->shadow_h),
        .slot = src->slot,
        .visible = src->visible,
        .locked = src->locked,
        .printable = src->printable,
    };
}

void map_level_free(struct map_level *lvl)
{
    if (!lvl) return;
    strbuf_free(&lvl->name);
    map_asset_ref_free(&lvl->bg.asset);
    for (size_t i = 0; i < lvl->paths.len; ++i)
        map_path_free(&lvl->paths.v[i]);
    arr_free(&lvl->paths);
    for (size_t i = 0; i < lvl->walls.len; ++i)
        map_wall_free(&lvl->walls.v[i]);
    arr_free(&lvl->walls);
    for (size_t i = 0; i < lvl->portals.len; ++i)
        map_portal_free(&lvl->portals.v[i]);
    arr_free(&lvl->portals);
    for (size_t i = 0; i < lvl->objects.len; ++i)
        map_object_free(&lvl->objects.v[i]);
    arr_free(&lvl->objects);
    for (size_t i = 0; i < lvl->texts.len; ++i)
        map_text_free(&lvl->texts.v[i]);
    arr_free(&lvl->texts);
    for (size_t i = 0; i < lvl->lights.len; ++i)
        map_light_free(&lvl->lights.v[i]);
    arr_free(&lvl->lights);
    for (size_t i = 0; i < lvl->groups.len; ++i)
        map_group_free(&lvl->groups.v[i]);
    arr_free(&lvl->groups);
    for (size_t i = 0; i < lvl->areas.len; ++i)
        map_area_free(&lvl->areas.v[i]);
    arr_free(&lvl->areas);
    for (size_t i = 0; i < lvl->brushes.len; ++i)
        map_brush_free(&lvl->brushes.v[i]);
    arr_free(&lvl->brushes);
    for (size_t i = 0; i < lvl->layers.len; ++i)
        map_layer_free(&lvl->layers.v[i]);
    arr_free(&lvl->layers);
    bvh_free(&lvl->spatial);
    *lvl = (struct map_level) {0};
}

static void map_index_put(struct map *m, map_id id, uint64_t val)
{
    if (!htable_xchg(&m->id_index, id, val).ok) {
        struct htable_ret r = htable_put(&m->id_index, id, val);
        assert(r.ok);
    }
}

static void map_reindex_layers(struct map *m, size_t lvl_ix, size_t from_layer)
{
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    for (size_t j = from_layer; j < lvl->layers.len; ++j)
        map_index_put(m, lvl->layers.v[j].id, map_pack_layer_ix(lvl_ix, j));
}

static void map_reindex_levels(struct map *m, size_t from_lvl, size_t to_lvl)
{
    for (size_t i = from_lvl; i < to_lvl; ++i) {
        map_index_put(m, m->levels.v[i].id, map_pack_level_ix(i));
        map_reindex_layers(m, i, 0);
        map_reindex_entities(m, i);
    }
}

static bool map_lookup_level_ix(const struct map *m, map_id id, size_t *out_ix)
{
    if (!id || map_id_kind(id) != map_kind_level) return false;
    struct htable_ret r = htable_get(&m->id_index, id);
    if (!r.ok) return false;

    assert(u64_bot(r.value) == 0);
    size_t ix = (size_t) u64_top(r.value);
    assert(ix < m->levels.len && m->levels.v[ix].id == id);
    *out_ix = ix;
    return true;
}

static bool map_lookup_layer_ix(
        const struct map *m, map_id id, size_t *out_lvl_ix, size_t *out_layer_ix)
{
    if (!id || map_id_kind(id) != map_kind_layer) return false;
    struct htable_ret r = htable_get(&m->id_index, id);
    if (!r.ok) return false;

    uint32_t tag = u64_bot(r.value);
    assert(tag != 0);

    size_t lvl_ix = (size_t) u64_top(r.value);
    size_t layer_ix = (size_t) (tag - 1);
    assert(lvl_ix < m->levels.len);
    assert(layer_ix < m->levels.v[lvl_ix].layers.len);
    assert(m->levels.v[lvl_ix].layers.v[layer_ix].id == id);

    *out_lvl_ix = lvl_ix;
    *out_layer_ix = layer_ix;
    return true;
}

static void map_clear_sibling_slot(struct map_level *lvl, uint8_t slot, map_id keep_id)
{
    if (!slot) return;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].id != keep_id && lvl->layers.v[i].slot == slot)
            lvl->layers.v[i].slot = 0;
    }
}

static struct map_layer map_layer_from_def(
        struct map *m, const struct map_layer_def *def)
{
    return (struct map_layer) {
        .id = map_new_id(m, map_kind_layer),
        .name = strbuf_clone(&def->name),
        .shadow_h = map_norm_height(def->shadow_h),
        .slot = def->slot,
        .visible = def->visible,
        .locked = def->locked,
        .printable = def->printable,
    };
}

static void map_init_default_layers(
        struct map *m, const struct map_layer_def *defs, size_t len)
{
    if (!defs || !len) {
        map_layer_cfg_default(&m->default_layers);
        return;
    }

    assert(len <= map_max_layers);
    arr_reserve(&m->default_layers, len);
    uint32_t used_slots = 0;

    for (size_t i = 0; i < len; ++i) {
        assert(map_valid_name(strbuf_str(&defs[i].name)));
        assert(map_valid_height(defs[i].shadow_h));
        assert(defs[i].slot <= map_layer_slots);

        uint8_t slot = map_claim_slot(&used_slots, defs[i].slot);
        arr_push(&m->default_layers, map_layer_def_copy(&defs[i], slot));
    }
}


// -----------------------------------------------------------------------------
// lifecycle & IDs
// -----------------------------------------------------------------------------

void map_add_free_hook(struct map *m, map_free_fn fn, void *ctx)
{
    assert(m && fn);
    for (size_t i = 0; i < m->free_hooks.len; ++i) {
        if (m->free_hooks.v[i].fn == fn && m->free_hooks.v[i].ctx == ctx)
            return;
    }
    arr_push(&m->free_hooks, ((struct map_free_hook) { .fn = fn, .ctx = ctx }));
}

void map_del_free_hook(struct map *m, map_free_fn fn, void *ctx)
{
    assert(m && fn);
    for (size_t i = 0; i < m->free_hooks.len; ++i) {
        if (m->free_hooks.v[i].fn == fn && m->free_hooks.v[i].ctx == ctx) {
            arr_erase(&m->free_hooks, i);
            return;
        }
    }
}

static void map_fire_free_hooks(struct map *m)
{
    if (!m->free_hooks.len) return;

    struct map_free_hook stack_buf[16];
    locus_cleanup(arr_cleanup) arr(struct map_free_hook) heap_buf = {0};
    const struct map_free_hook *hooks = stack_buf;
    size_t n = m->free_hooks.len;
    if (n <= array_len(stack_buf)) {
        memcpy(stack_buf, m->free_hooks.v, n * sizeof(stack_buf[0]));
    }
    else {
        arr_append(&heap_buf, m->free_hooks.v, n);
        hooks = heap_buf.v;
    }

    for (size_t i = 0; i < n; ++i)
        hooks[i].fn(m, hooks[i].ctx);
}

void map_free(struct map *m)
{
    if (!m) return;
    map_fire_free_hooks(m);
    for (size_t i = 0; i < m->levels.len; ++i)
        map_level_free(&m->levels.v[i]);
    arr_free(&m->levels);
    map_layer_def_arr_free(&m->default_layers);
    map_palette_free(&m->palette);
    htable_free(&m->id_index);
    arr_free(&m->shift_hooks);
    arr_free(&m->free_hooks);
    strbuf_free(&m->name);
    mem_free(m);
}

struct map *map_alloc(struct map_opts opts)
{
    struct map_grid grid = opts.grid;
    if (grid.w == 0 && grid.h == 0 && grid.ppi == 0)
        grid = map_grid_default();
    assert(map_grid_valid(&grid));

    struct map *m = mem_alloc_t(m);
    strbuf_set(&m->name, opts.name.len ? opts.name : str_lit("Untitled"));
    m->grid = grid;
    m->palette = opts.palette ? map_palette_clone(opts.palette) : map_palette_default();
    m->next_id_seq = 1;
    m->tree_gen = 1;
    m->edit_gen = 1;
    map_init_default_layers(m, opts.default_layers, opts.default_layers_len);

    map_id lvl_id = map_add_level(m, str_lit("Level 1"), 0);
    assert(lvl_id != map_id_nil);
    m->active_level = lvl_id;
    return m;
}

struct map *map_alloc_preset(
        enum map_preset_id preset, struct str name,
        const struct map_layer_def *default_layers, size_t default_layers_len)
{
    return map_alloc((struct map_opts) {
        .name = name,
        .grid = map_grid_from_preset(preset),
        .default_layers = default_layers,
        .default_layers_len = default_layers_len,
    });
}

map_id map_new_id(struct map *m, enum map_kind kind)
{
    assert(m);
    assert(kind > map_kind_nil && kind < map_kind_len);
    assert(m->next_id_seq > 0 && m->next_id_seq <= map_id_seq_mask);
    return make_map_id(kind, m->next_id_seq++);
}


// -----------------------------------------------------------------------------
// levels
// -----------------------------------------------------------------------------

struct map_level *map_active_level(struct map *m)
{
    assert(m);
    return map_level(m, m->active_level);
}

const struct map_level *map_active_level_c(const struct map *m)
{
    assert(m);
    return map_level_c(m, m->active_level);
}

bool map_set_active_level(struct map *m, map_id level_id)
{
    assert(m);
    if (!map_level(m, level_id)) return false;
    m->active_level = level_id;
    return true;
}

struct map_level *map_level(struct map *m, map_id id)
{
    return (struct map_level *) map_level_c(m, id);
}

const struct map_level *map_level_c(const struct map *m, map_id id)
{
    assert(m);
    size_t ix = 0;
    if (!map_lookup_level_ix(m, id, &ix)) return nullptr;
    return &m->levels.v[ix];
}

size_t map_level_index(const struct map *m, map_id id)
{
    assert(m);
    size_t ix = 0;
    return map_lookup_level_ix(m, id, &ix) ? ix : SIZE_MAX;
}

map_id map_add_level(struct map *m, struct str name, size_t at_ix)
{
    assert(m);
    if (!map_valid_name(name)) return map_id_nil;
    if (m->levels.len >= map_max_levels) return map_id_nil;
    if (at_ix > m->levels.len) at_ix = m->levels.len;

    struct map_level lvl = {
        .id = map_new_id(m, map_kind_level),
        .name = strbuf_from(name),
        .bg = {
            .tint = rgba_white(),
            .scale = 1.0,
        },
        .lighting = map_light_env_default(),
    };
    bvh_init(&lvl.spatial);

    assert(m->default_layers.len >= 1);
    arr_reserve(&lvl.layers, m->default_layers.len);
    for (size_t i = 0; i < m->default_layers.len; ++i)
        arr_push(&lvl.layers, map_layer_from_def(m, &m->default_layers.v[i]));
    lvl.active_layer = lvl.layers.v[0].id;

    arr_insert(&m->levels, at_ix, lvl);

    map_reindex_levels(m, at_ix, m->levels.len);
    m->tree_gen++;
    return lvl.id;
}

bool map_detach_level(
        struct map *m, map_id id, struct map_level *out, size_t *out_ix)
{
    assert(m && out);
    *out = (struct map_level) {0};
    if (out_ix) *out_ix = SIZE_MAX;
    if (m->levels.len <= 1) return false;

    size_t ix = 0;
    if (!map_lookup_level_ix(m, id, &ix)) return false;

    struct map_level *lvl = &m->levels.v[ix];
    (void) htable_del(&m->id_index, lvl->id);
    for (size_t j = 0; j < lvl->layers.len; ++j)
        (void) htable_del(&m->id_index, lvl->layers.v[j].id);
    map_unindex_entities(m, lvl);

    if (out_ix) *out_ix = ix;
    *out = *lvl;
    arr_erase(&m->levels, ix);
    map_reindex_levels(m, ix, m->levels.len);

    if (m->active_level == id) {
        size_t next_ix = ix < m->levels.len ? ix : m->levels.len - 1;
        m->active_level = m->levels.v[next_ix].id;
    }
    m->tree_gen++;
    return true;
}

bool map_del_level(struct map *m, map_id id)
{
    assert(m);
    struct map_level lvl = {0};
    if (!map_detach_level(m, id, &lvl, nullptr)) return false;
    map_level_free(&lvl);
    return true;
}

static bool map_restore_level_valid(
        const struct map *m, const struct map_level *lvl)
{
    if (!map_valid_id(m, lvl->id, map_kind_level)) return false;
    if (htable_get(&m->id_index, lvl->id).ok) return false;
    if (!map_valid_name(strbuf_str(&lvl->name))) return false;
    if (!map_asset_ref_valid(&lvl->bg.asset)) return false;
    if (!f64_is_pos(lvl->bg.scale)) return false;
    if (!map_light_env_valid(&lvl->lighting)) return false;
    if (!bvh_validate(&lvl->spatial)) return false;
    if (lvl->layers.len < 1 || lvl->layers.len > map_max_layers) return false;

    uint32_t slot_mask = 0;
    bool found_active = false;
    for (size_t j = 0; j < lvl->layers.len; ++j) {
        const struct map_layer *l = &lvl->layers.v[j];
        if (!map_valid_layer_fields(m, l, &slot_mask)) return false;
        if (htable_get(&m->id_index, l->id).ok) return false;
        for (size_t k = 0; k < j; ++k) {
            if (lvl->layers.v[k].id == l->id) return false;
        }
        if (l->id == lvl->active_layer) found_active = true;
    }
    if (!found_active) return false;
    return map_validate_level_entities(m, lvl, 0, false, nullptr);
}

bool map_restore_level(
        struct map *m, struct map_level *owned_lvl, size_t at_ix)
{
    assert(m && owned_lvl);
    if (m->levels.len >= map_max_levels) return false;
    if (!map_restore_level_valid(m, owned_lvl)) return false;

    if (at_ix > m->levels.len) at_ix = m->levels.len;
    arr_insert(&m->levels, at_ix, *owned_lvl);
    *owned_lvl = (struct map_level) {0};
    map_reindex_levels(m, at_ix, m->levels.len);
    m->tree_gen++;
    return true;
}

bool map_move_level(struct map *m, map_id id, size_t to_ix)
{
    assert(m);
    size_t from_ix = 0;
    if (!map_lookup_level_ix(m, id, &from_ix)) return false;

    if (to_ix >= m->levels.len) to_ix = m->levels.len - 1;
    if (from_ix == to_ix) return true;

    arr_move(&m->levels, from_ix, to_ix);

    size_t lo = locus_min(from_ix, to_ix);
    size_t hi = locus_max(from_ix, to_ix) + 1;
    map_reindex_levels(m, lo, hi);
    m->tree_gen++;
    return true;
}

bool map_level_set_name(struct map *m, map_id level_id, struct str name)
{
    assert(m);
    if (!map_valid_name(name)) return false;

    struct map_level *lvl = map_level(m, level_id);
    if (!lvl) return false;

    locus_cleanup(strbuf_free) struct strbuf copy = {0};
    name = strbuf_unalias(&lvl->name, name, &copy);
    strbuf_set(&lvl->name, name);
    m->tree_gen++;
    return true;
}

void map_level_set_bg(
        struct map_level *lvl, struct str uri, uint32_t w, uint32_t h,
        double scale, struct rgba tint, bool blur_below)
{
    assert(lvl);
    map_asset_ref_set(&lvl->bg.asset, uri, w, h);
    lvl->bg.scale = f64_is_pos(scale) ? scale : 1.0;
    lvl->bg.tint = tint;
    lvl->bg.blur_below = blur_below;
}


// -----------------------------------------------------------------------------
// height-class layers
// -----------------------------------------------------------------------------

struct map_layer *map_layer(
        struct map *m, map_id layer_id, struct map_level **out_lvl)
{
    const struct map_level *lvl = nullptr;
    const struct map_layer *layer = map_layer_c(m, layer_id, out_lvl ? &lvl : nullptr);
    if (out_lvl) *out_lvl = (struct map_level *) lvl;
    return (struct map_layer *) layer;
}

const struct map_layer *map_layer_c(
        const struct map *m, map_id layer_id, const struct map_level **out_lvl)
{
    assert(m);
    if (out_lvl) *out_lvl = nullptr;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &layer_ix)) return nullptr;

    const struct map_level *lvl = &m->levels.v[lvl_ix];
    if (out_lvl) *out_lvl = lvl;
    return &lvl->layers.v[layer_ix];
}

struct map_layer *map_active_layer(struct map *m)
{
    return (struct map_layer *) map_active_layer_c(m);
}

const struct map_layer *map_active_layer_c(const struct map *m)
{
    assert(m);
    const struct map_level *lvl = map_active_level_c(m);
    if (!lvl) return nullptr;
    return map_layer_c(m, lvl->active_layer, nullptr);
}

bool map_set_active_layer(struct map *m, map_id layer_id)
{
    assert(m);
    struct map_level *lvl = nullptr;
    if (!map_layer(m, layer_id, &lvl)) return false;
    lvl->active_layer = layer_id;
    return true;
}

size_t map_layer_index(const struct map_level *lvl, map_id id)
{
    assert(lvl);
    if (!id || map_id_kind(id) != map_kind_layer) return SIZE_MAX;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        if (lvl->layers.v[i].id == id) return i;
    }
    return SIZE_MAX;
}

map_id map_add_layer(
        struct map *m, map_id level_id,
        const struct map_layer_def *def, size_t at_ix)
{
    assert(m);
    if (!def) return map_id_nil;
    if (!map_valid_name(strbuf_str(&def->name))) return map_id_nil;
    if (!map_valid_height(def->shadow_h)) return map_id_nil;
    if (def->slot > map_layer_slots) return map_id_nil;

    size_t lvl_ix = 0;
    if (!map_lookup_level_ix(m, level_id, &lvl_ix)) return map_id_nil;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    if (lvl->layers.len >= map_max_layers) return map_id_nil;
    if (at_ix > lvl->layers.len) at_ix = lvl->layers.len;

    struct map_layer layer = map_layer_from_def(m, def);
    map_clear_sibling_slot(lvl, layer.slot, layer.id);
    arr_insert(&lvl->layers, at_ix, layer);

    map_reindex_layers(m, lvl_ix, at_ix);
    m->tree_gen++;
    return layer.id;
}

bool map_del_layer(struct map *m, map_id layer_id)
{
    assert(m);
    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &layer_ix)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    if (lvl->layers.len <= 1) return false;

    map_del_layer_entities(m, lvl, layer_id);
    (void) htable_del(&m->id_index, layer_id);
    map_layer_free(&lvl->layers.v[layer_ix]);
    arr_erase(&lvl->layers, layer_ix);
    map_reindex_layers(m, lvl_ix, layer_ix);

    if (lvl->active_layer == layer_id) {
        size_t next_ix = layer_ix < lvl->layers.len ? layer_ix : lvl->layers.len - 1;
        lvl->active_layer = lvl->layers.v[next_ix].id;
    }
    m->tree_gen++;
    return true;
}

bool map_restore_layer(
        struct map *m, map_id level_id, const struct map_layer *src, size_t at_ix)
{
    assert(m && src);
    size_t lvl_ix = 0;
    if (!map_lookup_level_ix(m, level_id, &lvl_ix)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    if (lvl->layers.len >= map_max_layers) return false;
    if (!map_valid_id(m, src->id, map_kind_layer)) return false;
    if (htable_get(&m->id_index, src->id).ok) return false;
    if (!map_valid_name(strbuf_str(&src->name))) return false;
    if (!map_valid_height(src->shadow_h)) return false;
    if (src->slot > map_layer_slots) return false;
    if (src->items.len > 0) return false;

    if (at_ix > lvl->layers.len) at_ix = lvl->layers.len;

    struct map_layer copy = map_layer_clone(src);
    map_clear_sibling_slot(lvl, copy.slot, copy.id);
    arr_insert(&lvl->layers, at_ix, copy);
    map_reindex_layers(m, lvl_ix, at_ix);
    m->tree_gen++;
    return true;
}

bool map_move_layer(struct map *m, map_id layer_id, size_t to_ix)
{
    assert(m);
    size_t lvl_ix = 0, from_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &from_ix)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    if (to_ix >= lvl->layers.len) to_ix = lvl->layers.len - 1;
    if (from_ix == to_ix) return true;

    arr_move(&lvl->layers, from_ix, to_ix);

    map_reindex_layers(m, lvl_ix, locus_min(from_ix, to_ix));
    m->tree_gen++;
    return true;
}

bool map_layer_set_slot(struct map *m, map_id layer_id, uint8_t slot)
{
    assert(m);
    if (slot > map_layer_slots) return false;

    struct map_level *lvl = nullptr;
    struct map_layer *layer = map_layer(m, layer_id, &lvl);
    if (!layer) return false;

    map_clear_sibling_slot(lvl, slot, layer_id);
    layer->slot = slot;
    m->tree_gen++;
    return true;
}

bool map_layer_set_height(struct map *m, map_id layer_id, double shadow_h)
{
    assert(m);
    if (!map_valid_height(shadow_h)) return false;

    struct map_layer *layer = map_layer(m, layer_id, nullptr);
    if (!layer) return false;

    layer->shadow_h = map_norm_height(shadow_h);
    return true;
}

bool map_layer_set_name(struct map *m, map_id layer_id, struct str name)
{
    assert(m);
    if (!map_valid_name(name)) return false;

    struct map_layer *layer = map_layer(m, layer_id, nullptr);
    if (!layer) return false;

    locus_cleanup(strbuf_free) struct strbuf copy = {0};
    name = strbuf_unalias(&layer->name, name, &copy);
    strbuf_set(&layer->name, name);
    m->tree_gen++;
    return true;
}

bool map_layer_set_visible(struct map *m, map_id layer_id, bool visible)
{
    assert(m);
    struct map_layer *layer = map_layer(m, layer_id, nullptr);
    if (!layer) return false;
    layer->visible = visible;
    m->tree_gen++;
    return true;
}

bool map_layer_set_locked(struct map *m, map_id layer_id, bool locked)
{
    assert(m);
    struct map_layer *layer = map_layer(m, layer_id, nullptr);
    if (!layer) return false;
    layer->locked = locked;
    m->tree_gen++;
    return true;
}

bool map_layer_set_printable(struct map *m, map_id layer_id, bool printable)
{
    assert(m);
    struct map_layer *layer = map_layer(m, layer_id, nullptr);
    if (!layer) return false;
    layer->printable = printable;
    m->tree_gen++;
    return true;
}


static bool map_index_put_seq(
        struct map *m, map_id id, uint64_t val, uint64_t *out_max_seq)
{
    if (!id) return false;
    uint64_t seq = map_id_seq(id);
    if (seq == 0 || seq > map_id_seq_mask) return false;
    if (out_max_seq && seq > *out_max_seq) *out_max_seq = seq;
    return htable_put(&m->id_index, id, val).ok;
}

bool map_index_rebuild_level(struct map *m, size_t lvl_ix, uint64_t *out_max_seq)
{
    assert(m && lvl_ix < m->levels.len);
    const struct map_level *lvl = &m->levels.v[lvl_ix];
    if (!map_index_put_seq(m, lvl->id, map_pack_level_ix(lvl_ix), out_max_seq))
        return false;
    for (size_t j = 0; j < lvl->layers.len; ++j) {
        if (!map_index_put_seq(
                m, lvl->layers.v[j].id, map_pack_layer_ix(lvl_ix, j), out_max_seq))
            return false;
    }
    for (size_t i = 0; i < lvl->paths.len; ++i) {
        if (!map_index_put_seq(
                m, lvl->paths.v[i].id, map_pack_entity_ix(lvl_ix, i), out_max_seq))
            return false;
    }
    for (size_t i = 0; i < lvl->walls.len; ++i) {
        if (!map_index_put_seq(
                m, lvl->walls.v[i].id, map_pack_entity_ix(lvl_ix, i), out_max_seq))
            return false;
    }
    for (size_t i = 0; i < lvl->portals.len; ++i) {
        if (!map_index_put_seq(
                m, lvl->portals.v[i].id, map_pack_entity_ix(lvl_ix, i), out_max_seq))
            return false;
    }
    for (size_t i = 0; i < lvl->objects.len; ++i) {
        if (!map_index_put_seq(
                m, lvl->objects.v[i].id, map_pack_entity_ix(lvl_ix, i), out_max_seq))
            return false;
    }
    for (size_t i = 0; i < lvl->texts.len; ++i) {
        if (!map_index_put_seq(
                m, lvl->texts.v[i].id, map_pack_entity_ix(lvl_ix, i), out_max_seq))
            return false;
    }
    for (size_t i = 0; i < lvl->lights.len; ++i) {
        if (!map_index_put_seq(
                m, lvl->lights.v[i].id, map_pack_entity_ix(lvl_ix, i), out_max_seq))
            return false;
    }
    for (size_t i = 0; i < lvl->groups.len; ++i) {
        if (!map_index_put_seq(
                m, lvl->groups.v[i].id, map_pack_entity_ix(lvl_ix, i), out_max_seq))
            return false;
    }
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        if (!map_index_put_seq(m, a->id, map_pack_entity_ix(lvl_ix, i), out_max_seq))
            return false;
        if (i > map_area_op_area_mask || a->ops.len > map_area_op_ix_mask)
            return false;
        for (size_t j = 0; j < a->ops.len; ++j) {
            if (!map_index_put_seq(
                    m, a->ops.v[j].id, map_pack_area_op_ix(lvl_ix, i, j), out_max_seq))
                return false;
        }
    }
    for (size_t i = 0; i < lvl->brushes.len; ++i) {
        if (!map_index_put_seq(
                m, lvl->brushes.v[i].id, map_pack_entity_ix(lvl_ix, i), out_max_seq))
            return false;
    }
    return true;
}


// -----------------------------------------------------------------------------
// validation
// -----------------------------------------------------------------------------

static bool map_valid_id(const struct map *m, map_id id, enum map_kind kind)
{
    return id != map_id_nil && map_id_kind(id) == kind
        && map_id_seq(id) != 0 && map_id_seq(id) < m->next_id_seq;
}

static bool map_valid_layer_fields(
        const struct map *m, const struct map_layer *layer, uint32_t *slot_mask)
{
    if (!map_valid_id(m, layer->id, map_kind_layer)) return false;
    if (!map_valid_name(strbuf_str(&layer->name))) return false;
    if (!map_valid_height(layer->shadow_h)) return false;
    if (layer->shadow_h == 0.0 && signbit(layer->shadow_h)) return false;
    if (layer->slot > map_layer_slots) return false;
    if (layer->slot > 0 && !map_claim_slot(slot_mask, layer->slot)) return false;
    return true;
}
