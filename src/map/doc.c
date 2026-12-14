/* doc.c
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static uint64_t map_pack_level_ix(size_t lvl_ix)
{
    return (uint64_t) lvl_ix << 32;
}

static uint64_t map_pack_layer_ix(size_t lvl_ix, size_t layer_ix)
{
    return ((uint64_t) lvl_ix << 32) | ((uint64_t) layer_ix + 1ULL);
}

static bool map_valid_name(struct str name)
{
    return name.len > 0 && name.len <= map_name_max && !str_has_char(name, '\0');
}

static bool map_valid_height(double shadow_h)
{
    return !isnan(shadow_h) && shadow_h >= 0.0;
}

static void map_layer_free(struct map_layer *layer)
{
    if (!layer) return;
    strbuf_free(&layer->name);
    *layer = (struct map_layer) {0};
}

static void map_level_free(struct map_level *lvl)
{
    if (!lvl) return;
    strbuf_free(&lvl->name);
    map_asset_ref_free(&lvl->bg);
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
    }
}

static bool map_lookup_level_ix(const struct map *m, map_id id, size_t *out_ix)
{
    if (!id || map_id_kind(id) != map_kind_level) return false;
    struct htable_ret r = htable_get(&m->id_index, id);
    if (!r.ok || (r.value & 0xFFFFFFFFULL) != 0) return false;

    size_t ix = (size_t) (r.value >> 32);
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

    uint32_t tag = (uint32_t) (r.value & 0xFFFFFFFFULL);
    if (tag == 0) return false;

    size_t lvl_ix = (size_t) (r.value >> 32);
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
        .shadow_h = def->shadow_h,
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
        struct str name = strbuf_str(&defs[i].name);
        assert(map_valid_name(name));
        assert(map_valid_height(defs[i].shadow_h));
        assert(defs[i].slot <= map_layer_slots);

        uint8_t slot = defs[i].slot;
        if (slot > 0) {
            if (used_slots & (1U << slot)) slot = 0;
            else used_slots |= (1U << slot);
        }

        arr_push(&m->default_layers, ((struct map_layer_def) {
            .name = strbuf_from(name),
            .shadow_h = defs[i].shadow_h,
            .slot = slot,
            .visible = defs[i].visible,
            .locked = defs[i].locked,
            .printable = defs[i].printable,
        }));
    }
}


// -----------------------------------------------------------------------------
// lifecycle & IDs
// -----------------------------------------------------------------------------

void map_free(struct map *m)
{
    if (!m) return;
    for (size_t i = 0; i < m->levels.len; ++i)
        map_level_free(&m->levels.v[i]);
    arr_free(&m->levels);
    map_layer_def_arr_free(&m->default_layers);
    htable_free(&m->id_index);
    arr_free(&m->shift_hooks);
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
    m->next_id_seq = 1;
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
    assert(m);
    size_t ix = 0;
    if (!map_lookup_level_ix(m, id, &ix)) return nullptr;
    return &m->levels.v[ix];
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
        .bg_tint = rgba_white(),
        .bg_scale = 1.0,
    };
    bvh_init(&lvl.spatial);

    assert(m->default_layers.len >= 1);
    arr_reserve(&lvl.layers, m->default_layers.len);
    for (size_t i = 0; i < m->default_layers.len; ++i)
        arr_push(&lvl.layers, map_layer_from_def(m, &m->default_layers.v[i]));
    lvl.active_layer = lvl.layers.v[0].id;

    (void) arr_grow(&m->levels, 1);
    if (at_ix < m->levels.len) {
        memmove(&m->levels.v[at_ix + 1], &m->levels.v[at_ix],
                (m->levels.len - at_ix) * sizeof(m->levels.v[0]));
    }
    m->levels.v[at_ix] = lvl;
    m->levels.len++;

    map_reindex_levels(m, at_ix, m->levels.len);
    return lvl.id;
}

bool map_del_level(struct map *m, map_id id)
{
    assert(m);
    if (m->levels.len <= 1) return false;

    size_t ix = 0;
    if (!map_lookup_level_ix(m, id, &ix)) return false;

    struct map_level *lvl = &m->levels.v[ix];
    (void) htable_del(&m->id_index, lvl->id);
    for (size_t j = 0; j < lvl->layers.len; ++j)
        (void) htable_del(&m->id_index, lvl->layers.v[j].id);

    map_level_free(lvl);
    arr_erase(&m->levels, ix);
    map_reindex_levels(m, ix, m->levels.len);

    if (m->active_level == id) {
        size_t next_ix = ix < m->levels.len ? ix : m->levels.len - 1;
        m->active_level = m->levels.v[next_ix].id;
    }
    return true;
}

bool map_move_level(struct map *m, map_id id, size_t to_ix)
{
    assert(m);
    size_t from_ix = 0;
    if (!map_lookup_level_ix(m, id, &from_ix)) return false;

    if (to_ix >= m->levels.len) to_ix = m->levels.len - 1;
    if (from_ix == to_ix) return true;

    struct map_level tmp = m->levels.v[from_ix];
    if (from_ix < to_ix) {
        memmove(&m->levels.v[from_ix], &m->levels.v[from_ix + 1],
                (to_ix - from_ix) * sizeof(tmp));
    }
    else {
        memmove(&m->levels.v[to_ix + 1], &m->levels.v[to_ix],
                (from_ix - to_ix) * sizeof(tmp));
    }
    m->levels.v[to_ix] = tmp;

    size_t lo = locus_min(from_ix, to_ix);
    size_t hi = locus_max(from_ix, to_ix) + 1;
    map_reindex_levels(m, lo, hi);
    return true;
}

void map_level_set_bg(
        struct map_level *lvl, struct str uri, uint32_t w, uint32_t h,
        double scale, struct rgba tint, bool blur_below)
{
    assert(lvl);
    map_asset_ref_set(&lvl->bg, uri, w, h);
    lvl->bg_scale = f64_is_pos(scale) ? scale : 1.0;
    lvl->bg_tint = tint;
    lvl->bg_blur_below = blur_below;
}


// -----------------------------------------------------------------------------
// height-class layers
// -----------------------------------------------------------------------------

struct map_layer *map_layer(
        struct map *m, map_id layer_id, struct map_level **out_lvl)
{
    assert(m);
    if (out_lvl) *out_lvl = nullptr;

    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &layer_ix)) return nullptr;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    if (out_lvl) *out_lvl = lvl;
    return &lvl->layers.v[layer_ix];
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
    assert(m);
    struct map_level *lvl = map_active_level(m);
    if (!lvl) return nullptr;
    return map_layer(m, lvl->active_layer, nullptr);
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

    (void) arr_grow(&lvl->layers, 1);
    if (at_ix < lvl->layers.len) {
        memmove(&lvl->layers.v[at_ix + 1], &lvl->layers.v[at_ix],
                (lvl->layers.len - at_ix) * sizeof(lvl->layers.v[0]));
    }
    lvl->layers.v[at_ix] = layer;
    lvl->layers.len++;

    map_reindex_layers(m, lvl_ix, at_ix);
    return layer.id;
}

bool map_del_layer(struct map *m, map_id layer_id)
{
    assert(m);
    size_t lvl_ix = 0, layer_ix = 0;
    if (!map_lookup_layer_ix(m, layer_id, &lvl_ix, &layer_ix)) return false;

    struct map_level *lvl = &m->levels.v[lvl_ix];
    if (lvl->layers.len <= 1) return false;

    (void) htable_del(&m->id_index, layer_id);
    map_layer_free(&lvl->layers.v[layer_ix]);
    arr_erase(&lvl->layers, layer_ix);
    map_reindex_layers(m, lvl_ix, layer_ix);

    if (lvl->active_layer == layer_id) {
        size_t next_ix = layer_ix < lvl->layers.len ? layer_ix : lvl->layers.len - 1;
        lvl->active_layer = lvl->layers.v[next_ix].id;
    }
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

    struct map_layer tmp = lvl->layers.v[from_ix];
    if (from_ix < to_ix) {
        memmove(&lvl->layers.v[from_ix], &lvl->layers.v[from_ix + 1],
                (to_ix - from_ix) * sizeof(tmp));
    }
    else {
        memmove(&lvl->layers.v[to_ix + 1], &lvl->layers.v[to_ix],
                (from_ix - to_ix) * sizeof(tmp));
    }
    lvl->layers.v[to_ix] = tmp;

    map_reindex_layers(m, lvl_ix, locus_min(from_ix, to_ix));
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
    return true;
}

bool map_layer_set_height(struct map *m, map_id layer_id, double shadow_h)
{
    assert(m);
    if (!map_valid_height(shadow_h)) return false;

    struct map_layer *layer = map_layer(m, layer_id, nullptr);
    if (!layer) return false;

    layer->shadow_h = shadow_h;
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
    return true;
}


// -----------------------------------------------------------------------------
// non-destructive 4-edge resize & validation
// -----------------------------------------------------------------------------

void map_add_shift_hook(struct map *m, map_shift_fn fn, void *ctx)
{
    assert(m && fn);
    for (size_t i = 0; i < m->shift_hooks.len; ++i) {
        if (m->shift_hooks.v[i].fn == fn && m->shift_hooks.v[i].ctx == ctx)
            return;
    }
    arr_push(&m->shift_hooks, ((struct map_shift_hook) { .fn = fn, .ctx = ctx }));
}

void map_del_shift_hook(struct map *m, map_shift_fn fn, void *ctx)
{
    assert(m && fn);
    for (size_t i = 0; i < m->shift_hooks.len; ++i) {
        if (m->shift_hooks.v[i].fn == fn && m->shift_hooks.v[i].ctx == ctx) {
            arr_erase(&m->shift_hooks, i);
            return;
        }
    }
}

bool map_resize(
        struct map *m,
        int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom)
{
    assert(m);
    int64_t new_w = (int64_t) m->grid.w + (int64_t) d_left + (int64_t) d_right;
    int64_t new_h = (int64_t) m->grid.h + (int64_t) d_top + (int64_t) d_bottom;
    if (new_w < 1 || new_w > (int64_t) map_grid_max_dim) return false;
    if (new_h < 1 || new_h > (int64_t) map_grid_max_dim) return false;

    double dx = (double) d_left;
    double dy = (double) d_top;

    if (d_left != 0 || d_top != 0) {
        for (size_t i = 0; i < m->levels.len; ++i) {
            if (!bvh_shift(&m->levels.v[i].spatial, dx, dy)) {
                for (size_t j = 0; j < i; ++j)
                    (void) bvh_shift(&m->levels.v[j].spatial, -dx, -dy);
                return false;
            }
        }
    }

    m->grid.w = (uint32_t) new_w;
    m->grid.h = (uint32_t) new_h;

    if (d_left != 0 || d_top != 0) {
        for (size_t i = 0; i < m->shift_hooks.len; ++i)
            m->shift_hooks.v[i].fn(m, dx, dy, m->shift_hooks.v[i].ctx);
    }
    return true;
}

struct map_resize_box
{
    bvh_node node;
    struct bbox tight;
};
typedef arr(struct map_resize_box) map_resize_box_arr;

struct map_resize_lvl
{
    map_id level_id;
    map_resize_box_arr boxes;
};

struct map_resize_cmd
{
    int32_t d_left, d_top, d_right, d_bottom;
    uint32_t old_w, old_h;
    arr(struct map_resize_lvl) levels;
};

static bool map_resize_cmd_apply(void *raw, void *doc)
{
    struct map_resize_cmd *c = raw;
    return map_resize(
            (struct map *) doc, c->d_left, c->d_top, c->d_right, c->d_bottom);
}

static bool map_resize_cmd_revert(void *raw, void *doc)
{
    struct map_resize_cmd *c = raw;
    struct map *m = doc;
    assert(m);

    m->grid.w = c->old_w;
    m->grid.h = c->old_h;

    if (c->d_left != 0 || c->d_top != 0) {
        double dx = (double) c->d_left;
        double dy = (double) c->d_top;

        for (size_t i = 0; i < c->levels.len; ++i) {
            struct map_level *lvl = map_level(m, c->levels.v[i].level_id);
            if (!lvl) continue;

            (void) bvh_shift(&lvl->spatial, -dx, -dy);
            const map_resize_box_arr *boxes = &c->levels.v[i].boxes;
            for (size_t j = 0; j < boxes->len; ++j) {
                bvh_node node = boxes->v[j].node;
                if (bvh_valid(&lvl->spatial, node))
                    (void) bvh_update(&lvl->spatial, node, boxes->v[j].tight);
            }
        }

        for (size_t i = 0; i < m->shift_hooks.len; ++i)
            m->shift_hooks.v[i].fn(m, -dx, -dy, m->shift_hooks.v[i].ctx);
    }
    return true;
}

static void map_resize_cmd_free(void *raw)
{
    struct map_resize_cmd *c = raw;
    if (!c) return;
    for (size_t i = 0; i < c->levels.len; ++i)
        arr_free(&c->levels.v[i].boxes);
    arr_free(&c->levels);
    mem_free(c);
}

static size_t map_resize_cmd_bytes(const void *raw)
{
    const struct map_resize_cmd *c = raw;
    size_t total = sizeof(*c) + c->levels.cap * sizeof(c->levels.v[0]);
    for (size_t i = 0; i < c->levels.len; ++i)
        total += c->levels.v[i].boxes.cap * sizeof(c->levels.v[i].boxes.v[0]);
    return total;
}

static const struct hist_ops map_resize_hist_ops = {
    .apply = map_resize_cmd_apply,
    .revert = map_resize_cmd_revert,
    .free = map_resize_cmd_free,
    .size_bytes = map_resize_cmd_bytes,
};

hist_id map_hist_resize(
        struct map *m, struct hist_tree *hist,
        int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom)
{
    assert(m && hist);

    int64_t new_w = (int64_t) m->grid.w + (int64_t) d_left + (int64_t) d_right;
    int64_t new_h = (int64_t) m->grid.h + (int64_t) d_top + (int64_t) d_bottom;
    if (new_w < 1 || new_w > (int64_t) map_grid_max_dim) return hist_id_nil;
    if (new_h < 1 || new_h > (int64_t) map_grid_max_dim) return hist_id_nil;

    struct map_resize_cmd *cmd = mem_alloc_t(cmd);
    cmd->d_left = d_left;
    cmd->d_top = d_top;
    cmd->d_right = d_right;
    cmd->d_bottom = d_bottom;
    cmd->old_w = m->grid.w;
    cmd->old_h = m->grid.h;

    if (d_left != 0 || d_top != 0) {
        arr_reserve(&cmd->levels, m->levels.len);
        for (size_t i = 0; i < m->levels.len; ++i) {
            const struct map_level *lvl = &m->levels.v[i];
            struct map_resize_lvl snap = { .level_id = lvl->id };
            arr_reserve(&snap.boxes, lvl->spatial.len);
            for (size_t s = 1; s < lvl->spatial.pool.len; ++s) {
                const struct bvh_node_data *nd = &lvl->spatial.pool.v[s];
                if (nd->height != 0) continue;
                arr_push(&snap.boxes, ((struct map_resize_box) {
                    .node = (bvh_node) s,
                    .tight = nd->tight,
                }));
            }
            arr_push(&cmd->levels, snap);
        }
    }

    if (!map_resize(m, d_left, d_top, d_right, d_bottom)) {
        map_resize_cmd_free(cmd);
        return hist_id_nil;
    }

    return hist_push(hist, m, &map_resize_hist_ops, cmd, (struct hist_push_opts) {
        .label = str_lit("Resize Map"),
        .already_applied = true,
    });
}

static bool map_validate_layer(
        const struct map *m, const struct map_layer *layer,
        size_t lvl_ix, size_t layer_ix, uint32_t *slot_mask)
{
    if (layer->id == map_id_nil || map_id_kind(layer->id) != map_kind_layer)
        return false;
    if (map_id_seq(layer->id) == 0 || map_id_seq(layer->id) >= m->next_id_seq)
        return false;
    if (!map_valid_name(strbuf_str(&layer->name))) return false;
    if (!map_valid_height(layer->shadow_h)) return false;
    if (layer->slot > map_layer_slots) return false;

    if (layer->slot > 0) {
        uint32_t bit = 1U << layer->slot;
        if (*slot_mask & bit) return false;
        *slot_mask |= bit;
    }

    struct htable_ret r = htable_get(&m->id_index, layer->id);
    if (!r.ok || r.value != map_pack_layer_ix(lvl_ix, layer_ix)) return false;
    return true;
}

static bool map_validate_level(
        const struct map *m, const struct map_level *lvl,
        size_t lvl_ix, size_t *out_ids)
{
    if (lvl->id == map_id_nil || map_id_kind(lvl->id) != map_kind_level)
        return false;
    if (map_id_seq(lvl->id) == 0 || map_id_seq(lvl->id) >= m->next_id_seq)
        return false;
    if (!map_valid_name(strbuf_str(&lvl->name))) return false;
    if (!f64_is_pos(lvl->bg_scale)) return false;
    if (lvl->layers.len < 1 || lvl->layers.len > map_max_layers) return false;
    if (!bvh_validate(&lvl->spatial)) return false;

    struct htable_ret r = htable_get(&m->id_index, lvl->id);
    if (!r.ok || r.value != map_pack_level_ix(lvl_ix)) return false;
    (*out_ids)++;

    uint32_t slot_mask = 0;
    bool found_active = false;
    for (size_t j = 0; j < lvl->layers.len; ++j) {
        if (!map_validate_layer(m, &lvl->layers.v[j], lvl_ix, j, &slot_mask))
            return false;
        if (lvl->layers.v[j].id == lvl->active_layer)
            found_active = true;
        (*out_ids)++;
    }
    return found_active;
}

bool map_validate(const struct map *m)
{
    if (!m) return false;
    if (!map_grid_valid(&m->grid)) return false;
    if (m->levels.len < 1 || m->levels.len > map_max_levels) return false;
    if (m->next_id_seq == 0 || m->next_id_seq > map_id_seq_mask) return false;

    size_t expected_ids = 0;
    bool found_active_lvl = false;
    for (size_t i = 0; i < m->levels.len; ++i) {
        if (!map_validate_level(m, &m->levels.v[i], i, &expected_ids))
            return false;
        if (m->levels.v[i].id == m->active_level)
            found_active_lvl = true;
    }
    if (!found_active_lvl) return false;
    if (m->id_index.len != expected_ids) return false;
    return true;
}
