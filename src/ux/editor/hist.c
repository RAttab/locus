/* hist.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void ux_editor_post_hist(struct ux_editor *ed)
{
    assert(map_validate(ed->map));
    if (ed->picking_level_bg && !map_level_c(ed->map, ed->picking_level_bg))
        ed->picking_level_bg = map_id_nil;
    ux_editor_bump_map(ed, true);
}

static bool ux_editor_push_hist(
        struct ux_editor *ed,
        const struct hist_ops *ops,
        void *cmd,
        struct str label,
        uint64_t coalesce_key,
        size_t mem_bytes)
{
    hist_id id = hist_push(ed->hist, ed->map, ops, cmd, (struct hist_push_opts) {
        .label = label,
        .coalesce_key = coalesce_key,
        .mem_bytes = mem_bytes,
    });
    if (!id) return false;
    ux_editor_post_hist(ed);
    return true;
}

static bool ux_editor_valid_name(struct str name)
{
    return name.len > 0 && name.len <= map_name_max && !str_has_char(name, '\0');
}

static bool ux_editor_grid_eq(const struct map_grid *a, const struct map_grid *b)
{
    return a->kind == b->kind
        && a->line == b->line
        && a->unit == b->unit
        && a->snap_div == b->snap_div
        && a->hex_snap == b->hex_snap
        && a->visible == b->visible
        && a->w == b->w && a->h == b->h
        && a->ppi == b->ppi
        && a->cell_in == b->cell_in
        && a->cell_scale == b->cell_scale
        && rgba_eq(a->color, b->color);
}

static struct map_layer ux_editor_clone_layer(const struct map_layer *src)
{
    return (struct map_layer) {
        .id = src->id,
        .name = strbuf_clone(&src->name),
        .shadow_h = src->shadow_h,
        .slot = src->slot,
        .visible = src->visible,
        .locked = src->locked,
        .printable = src->printable,
    };
}

static map_id ux_editor_find_slot_owner(const struct map_level *lvl, uint8_t slot, map_id skip_id)
{
    if (!slot) return map_id_nil;
    for (size_t i = 0; i < lvl->layers.len; ++i) {
        const struct map_layer *l = &lvl->layers.v[i];
        if (l->id != skip_id && l->slot == slot) return l->id;
    }
    return map_id_nil;
}


// -----------------------------------------------------------------------------
// history navigation & bookmarks
// -----------------------------------------------------------------------------

void ux_editor_undo(void)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ed->hist || !ed->map) return;
    if (!hist_undo(ed->hist, ed->map)) return;
    ux_editor_post_hist(ed);
}

void ux_editor_redo(void)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ed->hist || !ed->map) return;
    if (!hist_redo(ed->hist, ed->map)) return;
    ux_editor_post_hist(ed);
}

void ux_editor_jump_hist(hist_id target)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ed->hist || !ed->map) return;
    if (!hist_jump(ed->hist, ed->map, target)) return;
    ux_editor_post_hist(ed);
}

void ux_editor_add_bookmark_at(hist_id target, struct str name)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ed->hist || !target) return;
    if (!hist_bookmark_set(ed->hist, target, name)) return;
    ed->hist_gen = ux_editor_next_gen(ed->hist_gen);
    engine_redraw();
}

void ux_editor_add_bookmark(struct str name)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ed->hist) return;
    ux_editor_add_bookmark_at(hist_current(ed->hist), name);
}

void ux_editor_del_bookmark(struct str name)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ed->hist) return;
    if (!hist_bookmark_del(ed->hist, name)) return;
    ed->hist_gen = ux_editor_next_gen(ed->hist_gen);
    engine_redraw();
}

void ux_editor_coalesce_break(void)
{
    struct ux_editor *ed = ux_editor();
    if (ed && ed->hist) hist_coalesce_break(ed->hist);
}


// -----------------------------------------------------------------------------
// map name, grid & resize
// -----------------------------------------------------------------------------

struct ux_hist_rename
{
    map_id target_id; // map_id_nil for map name
    struct strbuf prev, next;
};

static bool ux_hist_rename_apply(void *raw, void *doc)
{
    struct ux_hist_rename *c = raw;
    struct map *m = doc;
    if (!c->target_id) { strbuf_set(&m->name, strbuf_str(&c->next)); return true; }
    if (map_id_kind(c->target_id) == map_kind_level)
        return map_level_set_name(m, c->target_id, strbuf_str(&c->next));
    return map_layer_set_name(m, c->target_id, strbuf_str(&c->next));
}

static bool ux_hist_rename_revert(void *raw, void *doc)
{
    struct ux_hist_rename *c = raw;
    struct map *m = doc;
    if (!c->target_id) { strbuf_set(&m->name, strbuf_str(&c->prev)); return true; }
    if (map_id_kind(c->target_id) == map_kind_level)
        return map_level_set_name(m, c->target_id, strbuf_str(&c->prev));
    return map_layer_set_name(m, c->target_id, strbuf_str(&c->prev));
}

static void ux_hist_rename_free(void *raw)
{
    struct ux_hist_rename *c = raw;
    strbuf_free(&c->prev);
    strbuf_free(&c->next);
    mem_free(c);
}

static size_t ux_hist_rename_size(const void *raw)
{
    const struct ux_hist_rename *c = raw;
    return sizeof(*c) + c->prev.cap + c->next.cap;
}

static const struct hist_ops ux_hist_rename_ops = {
    .apply = ux_hist_rename_apply,
    .revert = ux_hist_rename_revert,
    .free = ux_hist_rename_free,
    .size_bytes = ux_hist_rename_size,
};

bool ux_editor_set_map_name(struct str name)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ux_editor_valid_name(name)) return false;
    if (str_eq(strbuf_str(&ed->map->name), name)) return true;

    struct ux_hist_rename *c = mem_alloc_t(c);
    c->prev = strbuf_clone(&ed->map->name);
    c->next = strbuf_from(name);
    return ux_editor_push_hist(ed, &ux_hist_rename_ops, c, str_lit("Rename Map"), 0, sizeof(*c));
}

struct ux_hist_grid { struct map_grid prev, next; };

static bool ux_hist_grid_apply(void *raw, void *doc)
{
    ((struct map *) doc)->grid = ((struct ux_hist_grid *) raw)->next;
    return true;
}

static bool ux_hist_grid_revert(void *raw, void *doc)
{
    ((struct map *) doc)->grid = ((struct ux_hist_grid *) raw)->prev;
    return true;
}

static bool ux_hist_grid_coalesce(void *prev_raw, void *next_raw)
{
    ((struct ux_hist_grid *) prev_raw)->next = ((struct ux_hist_grid *) next_raw)->next;
    return true;
}

static const struct hist_ops ux_hist_grid_ops = {
    .apply = ux_hist_grid_apply,
    .revert = ux_hist_grid_revert,
    .coalesce = ux_hist_grid_coalesce,
    .free = mem_free,
};

bool ux_editor_set_grid_props(const struct map_grid *grid, uint64_t coalesce_key)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !grid || !map_grid_valid(grid)) return false;
    if (grid->w != ed->map->grid.w || grid->h != ed->map->grid.h) return false;
    if (ux_editor_grid_eq(&ed->map->grid, grid)) return true;

    struct ux_hist_grid *c = mem_alloc_t(c);
    *c = (struct ux_hist_grid) { .prev = ed->map->grid, .next = *grid };
    return ux_editor_push_hist(ed, &ux_hist_grid_ops, c, str_lit("Grid Settings"), coalesce_key, sizeof(*c));
}

bool ux_editor_resize_map(int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom)
{
    struct ux_editor *ed = ux_editor();
    if (!ed) return false;
    if (!d_left && !d_top && !d_right && !d_bottom) return true;

    hist_id id = map_hist_resize(ed->map, ed->hist, d_left, d_top, d_right, d_bottom);
    if (!id) return false;
    ux_editor_post_hist(ed);
    return true;
}


// -----------------------------------------------------------------------------
// levels
// -----------------------------------------------------------------------------

struct ux_hist_level_op
{
    bool is_del;
    map_id level_id, prev_active;
    size_t at_ix;
    struct strbuf name;
    struct map_level saved;
    bool has_saved;
};

static bool ux_hist_level_apply(void *raw, void *doc)
{
    struct ux_hist_level_op *c = raw;
    struct map *m = doc;

    if (c->is_del) {
        c->prev_active = m->active_level;
        if (!map_detach_level(m, c->level_id, &c->saved, &c->at_ix)) return false;
        c->has_saved = true;
        return true;
    }

    c->prev_active = m->active_level;
    if (c->has_saved) {
        if (!map_restore_level(m, &c->saved, c->at_ix)) return false;
        c->has_saved = false;
    }
    else {
        c->level_id = map_add_level(m, strbuf_str(&c->name), c->at_ix);
        if (!c->level_id) return false;
    }
    m->active_level = c->level_id;
    return true;
}

static bool ux_hist_level_revert(void *raw, void *doc)
{
    struct ux_hist_level_op *c = raw;
    struct map *m = doc;

    if (c->is_del) {
        if (!map_restore_level(m, &c->saved, c->at_ix)) return false;
        c->has_saved = false;
        if (c->prev_active && map_level(m, c->prev_active)) m->active_level = c->prev_active;
        return true;
    }

    if (!map_detach_level(m, c->level_id, &c->saved, &c->at_ix)) return false;
    c->has_saved = true;
    if (c->prev_active && map_level(m, c->prev_active)) m->active_level = c->prev_active;
    return true;
}

static void ux_hist_level_free(void *raw)
{
    struct ux_hist_level_op *c = raw;
    if (c->has_saved) map_level_free(&c->saved);
    strbuf_free(&c->name);
    mem_free(c);
}

static size_t ux_hist_level_size(const void *raw)
{
    const struct ux_hist_level_op *c = raw;
    return sizeof(*c) + c->name.cap
        + (c->has_saved ? c->saved.layers.len * sizeof(struct map_layer) : 0);
}

static const struct hist_ops ux_hist_level_ops = {
    .apply = ux_hist_level_apply,
    .revert = ux_hist_level_revert,
    .free = ux_hist_level_free,
    .size_bytes = ux_hist_level_size,
};

map_id ux_editor_add_level(struct str name, size_t at_ix)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ux_editor_valid_name(name) || ed->map->levels.len >= map_max_levels)
        return map_id_nil;

    struct ux_hist_level_op *c = mem_alloc_t(c);
    *c = (struct ux_hist_level_op) {
        .at_ix = locus_min(at_ix, ed->map->levels.len),
        .name = strbuf_from(name),
    };
    if (!ux_editor_push_hist(ed, &ux_hist_level_ops, c, str_lit("Add Level"), 0, sizeof(*c)))
        return map_id_nil;
    return ed->map->active_level;
}

bool ux_editor_del_level(map_id level_id)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || ed->map->levels.len <= 1 || !map_level_c(ed->map, level_id))
        return false;

    struct ux_hist_level_op *c = mem_alloc_t(c);
    *c = (struct ux_hist_level_op) { .is_del = true, .level_id = level_id };
    if (!ux_editor_push_hist(ed, &ux_hist_level_ops, c, str_lit("Delete Level"), 0, sizeof(*c)))
        return false;
    if (ed->picking_level_bg == level_id) ed->picking_level_bg = map_id_nil;
    return true;
}

struct ux_hist_move { map_id id; size_t from_ix, to_ix; };

static bool ux_hist_move_apply(void *raw, void *doc)
{
    struct ux_hist_move *c = raw;
    return (map_id_kind(c->id) == map_kind_level)
        ? map_move_level(doc, c->id, c->to_ix)
        : map_move_layer(doc, c->id, c->to_ix);
}

static bool ux_hist_move_revert(void *raw, void *doc)
{
    struct ux_hist_move *c = raw;
    return (map_id_kind(c->id) == map_kind_level)
        ? map_move_level(doc, c->id, c->from_ix)
        : map_move_layer(doc, c->id, c->from_ix);
}

static const struct hist_ops ux_hist_move_ops = {
    .apply = ux_hist_move_apply,
    .revert = ux_hist_move_revert,
    .free = mem_free,
};

bool ux_editor_move_level(map_id level_id, size_t to_ix)
{
    struct ux_editor *ed = ux_editor();
    if (!ed) return false;
    size_t from_ix = map_level_index(ed->map, level_id);
    if (from_ix == SIZE_MAX) return false;
    to_ix = locus_min(to_ix, ed->map->levels.len - 1);
    if (from_ix == to_ix) return true;

    struct ux_hist_move *c = mem_alloc_t(c);
    *c = (struct ux_hist_move) { .id = level_id, .from_ix = from_ix, .to_ix = to_ix };
    return ux_editor_push_hist(ed, &ux_hist_move_ops, c, str_lit("Move Level"), 0, sizeof(*c));
}

bool ux_editor_rename_level(map_id level_id, struct str name)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ux_editor_valid_name(name)) return false;
    const struct map_level *lvl = map_level_c(ed->map, level_id);
    if (!lvl) return false;
    if (str_eq(strbuf_str(&lvl->name), name)) return true;

    struct ux_hist_rename *c = mem_alloc_t(c);
    c->target_id = level_id;
    c->prev = strbuf_clone(&lvl->name);
    c->next = strbuf_from(name);
    return ux_editor_push_hist(ed, &ux_hist_rename_ops, c, str_lit("Rename Level"), 0, sizeof(*c));
}

struct ux_bg_snap
{
    struct strbuf uri;
    uint32_t w, h;
    double scale;
    struct rgba tint;
    bool blur_below;
};

struct ux_hist_bg { map_id level_id; struct ux_bg_snap prev, next; };

static bool ux_hist_bg_apply_snap(struct map *m, map_id level_id, const struct ux_bg_snap *s)
{
    struct map_level *lvl = map_level(m, level_id);
    if (!lvl) return false;
    map_level_set_bg(lvl, strbuf_str(&s->uri), s->w, s->h, s->scale, s->tint, s->blur_below);
    return true;
}

static bool ux_hist_bg_apply(void *raw, void *doc)
{
    struct ux_hist_bg *c = raw;
    return ux_hist_bg_apply_snap(doc, c->level_id, &c->next);
}

static bool ux_hist_bg_revert(void *raw, void *doc)
{
    struct ux_hist_bg *c = raw;
    return ux_hist_bg_apply_snap(doc, c->level_id, &c->prev);
}

static bool ux_hist_bg_coalesce(void *prev_raw, void *next_raw)
{
    struct ux_hist_bg *prev = prev_raw;
    struct ux_hist_bg *next = next_raw;
    if (prev->level_id != next->level_id) return false;
    strbuf_set(&prev->next.uri, strbuf_str(&next->next.uri));
    prev->next.w = next->next.w;
    prev->next.h = next->next.h;
    prev->next.scale = next->next.scale;
    prev->next.tint = next->next.tint;
    prev->next.blur_below = next->next.blur_below;
    return true;
}

static void ux_hist_bg_free(void *raw)
{
    struct ux_hist_bg *c = raw;
    strbuf_free(&c->prev.uri);
    strbuf_free(&c->next.uri);
    mem_free(c);
}

static const struct hist_ops ux_hist_bg_ops = {
    .apply = ux_hist_bg_apply,
    .revert = ux_hist_bg_revert,
    .coalesce = ux_hist_bg_coalesce,
    .free = ux_hist_bg_free,
};

bool ux_editor_set_level_bg(
        map_id level_id, struct str uri, uint32_t w, uint32_t h,
        double scale, struct rgba tint, bool blur_below, uint64_t coalesce_key)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || str_has_char(uri, '\0')) return false;
    const struct map_level *lvl = map_level_c(ed->map, level_id);
    if (!lvl) return false;

    double norm_scale = f64_is_pos(scale) ? scale : 1.0;
    if (str_eq(strbuf_str(&lvl->bg.asset.uri), uri) &&
        lvl->bg.asset.w == w && lvl->bg.asset.h == h &&
        lvl->bg.scale == norm_scale && rgba_eq(lvl->bg.tint, tint) &&
        lvl->bg.blur_below == blur_below)
    {
        return true;
    }

    struct ux_hist_bg *c = mem_alloc_t(c);
    *c = (struct ux_hist_bg) {
        .level_id = level_id,
        .prev = {
            .uri = strbuf_clone(&lvl->bg.asset.uri),
            .w = lvl->bg.asset.w, .h = lvl->bg.asset.h,
            .scale = lvl->bg.scale, .tint = lvl->bg.tint, .blur_below = lvl->bg.blur_below,
        },
        .next = {
            .uri = strbuf_from(uri),
            .w = w, .h = h,
            .scale = norm_scale, .tint = tint, .blur_below = blur_below,
        },
    };
    return ux_editor_push_hist(ed, &ux_hist_bg_ops, c, str_lit("Level Background"), coalesce_key, sizeof(*c));
}
