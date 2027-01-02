/* map.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// map name, grid & resize
// -----------------------------------------------------------------------------

struct session_hist_rename
{
    map_id target_id; // map_id_nil for map name
    struct strbuf prev, next;
};

static bool session_hist_rename_apply(void *raw, void *doc)
{
    struct session_hist_rename *c = raw;
    struct map *m = doc;
    if (!c->target_id) { strbuf_set(&m->name, strbuf_str(&c->next)); return true; }
    if (map_id_kind(c->target_id) == map_kind_level)
        return map_level_set_name(m, c->target_id, strbuf_str(&c->next));
    return map_layer_set_name(m, c->target_id, strbuf_str(&c->next));
}

static bool session_hist_rename_revert(void *raw, void *doc)
{
    struct session_hist_rename *c = raw;
    struct map *m = doc;
    if (!c->target_id) { strbuf_set(&m->name, strbuf_str(&c->prev)); return true; }
    if (map_id_kind(c->target_id) == map_kind_level)
        return map_level_set_name(m, c->target_id, strbuf_str(&c->prev));
    return map_layer_set_name(m, c->target_id, strbuf_str(&c->prev));
}

static void session_hist_rename_free(void *raw)
{
    struct session_hist_rename *c = raw;
    strbuf_free(&c->prev);
    strbuf_free(&c->next);
    mem_free(c);
}

static size_t session_hist_rename_size(const void *raw)
{
    const struct session_hist_rename *c = raw;
    return sizeof(*c) + c->prev.cap + c->next.cap;
}

static const struct hist_ops session_hist_rename_ops = {
    .apply = session_hist_rename_apply,
    .revert = session_hist_rename_revert,
    .free = session_hist_rename_free,
    .size_bytes = session_hist_rename_size,
};

bool session_set_map_name(struct str name)
{
    if (!sess.map || !map_valid_name(name)) return false;
    if (str_eq(strbuf_str(&sess.map->name), name)) return true;

    struct session_hist_rename *c = mem_alloc_t(c);
    c->prev = strbuf_clone(&sess.map->name);
    c->next = strbuf_from(name);
    return session_push_hist(
            &session_hist_rename_ops, c, str_lit("Rename Map"), 0, sizeof(*c),
            session_topic_map_meta | session_topic_history, true);
}

struct session_hist_palette
{
    struct map_palette prev, next;
};

static bool session_hist_palette_apply(void *raw, void *doc)
{
    struct session_hist_palette *c = raw;
    map_palette_copy(&((struct map *) doc)->palette, &c->next);
    return true;
}

static bool session_hist_palette_revert(void *raw, void *doc)
{
    struct session_hist_palette *c = raw;
    map_palette_copy(&((struct map *) doc)->palette, &c->prev);
    return true;
}

static void session_hist_palette_free(void *raw)
{
    struct session_hist_palette *c = raw;
    map_palette_free(&c->prev);
    map_palette_free(&c->next);
    mem_free(c);
}

static size_t session_hist_palette_size(const void *raw)
{
    const struct session_hist_palette *c = raw;
    return sizeof(*c) + c->prev.name.cap + c->next.name.cap
        + (c->prev.colors.cap + c->next.colors.cap) * sizeof(struct rgba);
}

static const struct hist_ops session_hist_palette_ops = {
    .apply = session_hist_palette_apply,
    .revert = session_hist_palette_revert,
    .free = session_hist_palette_free,
    .size_bytes = session_hist_palette_size,
};

bool session_set_map_palette(const struct map_palette *pal, struct str label)
{
    if (!sess.map || !map_palette_valid(pal, false)) return false;
    if (map_palette_eq(&sess.map->palette, pal)) return true;

    struct session_hist_palette *c = mem_alloc_t(c);
    c->prev = map_palette_clone(&sess.map->palette);
    c->next = map_palette_clone(pal);
    return session_push_hist(
            &session_hist_palette_ops, c,
            label.len ? label : str_lit("Set Palette"), 0, sizeof(*c),
            session_topic_map_meta | session_topic_history, true);
}

struct session_hist_grid { struct map_grid prev, next; };

static bool session_hist_grid_apply(void *raw, void *doc)
{
    ((struct map *) doc)->grid = ((struct session_hist_grid *) raw)->next;
    return true;
}

static bool session_hist_grid_revert(void *raw, void *doc)
{
    ((struct map *) doc)->grid = ((struct session_hist_grid *) raw)->prev;
    return true;
}

static bool session_hist_grid_coalesce(void *prev_raw, void *next_raw)
{
    ((struct session_hist_grid *) prev_raw)->next = ((struct session_hist_grid *) next_raw)->next;
    return true;
}

static const struct hist_ops session_hist_grid_ops = {
    .apply = session_hist_grid_apply,
    .revert = session_hist_grid_revert,
    .coalesce = session_hist_grid_coalesce,
    .free = mem_free,
};

bool session_set_grid_props(const struct map_grid *grid, uint64_t coalesce_key)
{
    if (!sess.map || !grid || !map_grid_valid(grid)) return false;
    if (grid->w != sess.map->grid.w || grid->h != sess.map->grid.h) return false;
    if (map_grid_eq(&sess.map->grid, grid)) return true;

    struct session_hist_grid *c = mem_alloc_t(c);
    *c = (struct session_hist_grid) { .prev = sess.map->grid, .next = *grid };
    return session_push_hist(
            &session_hist_grid_ops, c, str_lit("Grid Settings"), coalesce_key, sizeof(*c),
            session_topic_map_meta | session_topic_history, true);
}

bool session_resize_map(int32_t d_left, int32_t d_top, int32_t d_right, int32_t d_bottom)
{
    if (!sess.map || !sess.hist) return false;
    if (!d_left && !d_top && !d_right && !d_bottom) return true;

    session_brush_stroke_cancel_impl(true);

    bool has_lights = false;
    for (size_t i = 0; i < sess.map->levels.len; ++i) {
        if (sess.map->levels.v[i].lights.len > 0) { has_lights = true; break; }
    }

    hist_id id = map_hist_resize(sess.map, sess.hist, d_left, d_top, d_right, d_bottom);
    if (!id) return false;
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_id_nil,
        .domains = session_light_dom_global,
        .inf_height = true,
        .max_h = INFINITY,
        .box = bbox_nil(),
    });
    uint32_t topics = session_topic_map_meta | session_topic_entities | session_topic_history;
    if (has_lights) topics |= session_topic_lights;
    session_post_hist(topics);
    return true;
}


// -----------------------------------------------------------------------------
// levels
// -----------------------------------------------------------------------------

struct session_hist_level_op
{
    bool is_del;
    map_id level_id, prev_active;
    size_t at_ix;
    struct strbuf name;
    struct map_light_env init_lighting;
    struct map_level saved;
    bool has_saved;
};

static bool session_hist_level_apply(void *raw, void *doc)
{
    struct session_hist_level_op *c = raw;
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
        (void) map_level_set_lighting(m, c->level_id, &c->init_lighting);
    }
    m->active_level = c->level_id;
    return true;
}

static bool session_hist_level_revert(void *raw, void *doc)
{
    struct session_hist_level_op *c = raw;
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

static void session_hist_level_free(void *raw)
{
    struct session_hist_level_op *c = raw;
    if (c->has_saved) map_level_free(&c->saved);
    strbuf_free(&c->name);
    mem_free(c);
}

static size_t session_hist_level_size(const void *raw)
{
    const struct session_hist_level_op *c = raw;
    return sizeof(*c) + c->name.cap
        + (c->has_saved ? c->saved.layers.len * sizeof(*c->saved.layers.v) : 0);
}

static const struct hist_ops session_hist_level_ops = {
    .apply = session_hist_level_apply,
    .revert = session_hist_level_revert,
    .free = session_hist_level_free,
    .size_bytes = session_hist_level_size,
};

map_id session_add_level(struct str name, size_t at_ix)
{
    if (!sess.map || !map_valid_name(name) || sess.map->levels.len >= map_max_levels)
        return map_id_nil;
    session_brush_stroke_cancel_impl(true);

    locus_cleanup(map_light_preset_def_free) struct map_light_preset_def ldef =
        map_light_preset_cfg_resolve_default(&sess.light_presets);
    struct session_hist_level_op *c = mem_alloc_t(c);
    *c = (struct session_hist_level_op) {
        .at_ix = locus_min(at_ix, sess.map->levels.len),
        .name = strbuf_from(name),
        .init_lighting = ldef.env,
    };
    session_delta_mark_begin();
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_id_nil,
        .domains = session_light_dom_global,
        .inf_height = true,
        .max_h = INFINITY,
        .box = bbox_nil(),
    });
    if (!session_push_hist(
            &session_hist_level_ops, c, str_lit("Add Level"), 0, sizeof(*c),
            session_topic_levels | session_topic_layers | session_topic_history, true))
    {
        return map_id_nil;
    }
    return sess.map->active_level;
}

bool session_del_level(map_id level_id)
{
    if (!sess.map || sess.map->levels.len <= 1 || !map_level_c(sess.map, level_id))
        return false;
    session_brush_stroke_cancel_impl(true);

    struct session_hist_level_op *c = mem_alloc_t(c);
    *c = (struct session_hist_level_op) { .is_del = true, .level_id = level_id };
    session_delta_mark_begin();
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_id_nil,
        .domains = session_light_dom_global,
        .inf_height = true,
        .max_h = INFINITY,
        .box = bbox_nil(),
    });
    return session_push_hist(
            &session_hist_level_ops, c, str_lit("Delete Level"), 0, sizeof(*c),
            session_topic_levels | session_topic_layers | session_topic_history, true);
}

struct session_hist_move { map_id id; size_t from_ix, to_ix; };

static bool session_hist_move_apply(void *raw, void *doc)
{
    struct session_hist_move *c = raw;
    return (map_id_kind(c->id) == map_kind_level)
        ? map_move_level(doc, c->id, c->to_ix)
        : map_move_layer(doc, c->id, c->to_ix);
}

static bool session_hist_move_revert(void *raw, void *doc)
{
    struct session_hist_move *c = raw;
    return (map_id_kind(c->id) == map_kind_level)
        ? map_move_level(doc, c->id, c->from_ix)
        : map_move_layer(doc, c->id, c->from_ix);
}

static const struct hist_ops session_hist_move_ops = {
    .apply = session_hist_move_apply,
    .revert = session_hist_move_revert,
    .free = mem_free,
};

bool session_move_level(map_id level_id, size_t to_ix)
{
    if (!sess.map) return false;
    size_t from_ix = map_level_index(sess.map, level_id);
    if (from_ix == SIZE_MAX) return false;
    to_ix = locus_min(to_ix, sess.map->levels.len - 1);
    if (from_ix == to_ix) return true;

    struct session_hist_move *c = mem_alloc_t(c);
    *c = (struct session_hist_move) { .id = level_id, .from_ix = from_ix, .to_ix = to_ix };
    session_delta_mark_begin();
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_id_nil,
        .domains = session_light_dom_global,
        .inf_height = true,
        .max_h = INFINITY,
        .box = bbox_nil(),
    });
    return session_push_hist(
            &session_hist_move_ops, c, str_lit("Move Level"), 0, sizeof(*c),
            session_topic_levels | session_topic_history, true);
}

bool session_rename_level(map_id level_id, struct str name)
{
    if (!sess.map || !map_valid_name(name)) return false;
    const struct map_level *lvl = map_level_c(sess.map, level_id);
    if (!lvl) return false;
    if (str_eq(strbuf_str(&lvl->name), name)) return true;

    struct session_hist_rename *c = mem_alloc_t(c);
    c->target_id = level_id;
    c->prev = strbuf_clone(&lvl->name);
    c->next = strbuf_from(name);
    return session_push_hist(
            &session_hist_rename_ops, c, str_lit("Rename Level"), 0, sizeof(*c),
            session_topic_levels | session_topic_history, true);
}

struct session_bg_snap
{
    struct strbuf uri;
    uint32_t w, h;
    double scale;
    struct rgba tint;
    bool blur_below;
};

struct session_hist_bg { map_id level_id; struct session_bg_snap prev, next; };

static bool session_hist_bg_apply_snap(
        struct map *m, map_id level_id, const struct session_bg_snap *s)
{
    struct map_level *lvl = map_level(m, level_id);
    if (!lvl) return false;
    map_level_set_bg(lvl, strbuf_str(&s->uri), s->w, s->h, s->scale, s->tint, s->blur_below);
    return true;
}

static bool session_hist_bg_apply(void *raw, void *doc)
{
    struct session_hist_bg *c = raw;
    return session_hist_bg_apply_snap(doc, c->level_id, &c->next);
}

static bool session_hist_bg_revert(void *raw, void *doc)
{
    struct session_hist_bg *c = raw;
    return session_hist_bg_apply_snap(doc, c->level_id, &c->prev);
}

static bool session_hist_bg_coalesce(void *prev_raw, void *next_raw)
{
    struct session_hist_bg *prev = prev_raw;
    struct session_hist_bg *next = next_raw;
    if (prev->level_id != next->level_id) return false;
    strbuf_set(&prev->next.uri, strbuf_str(&next->next.uri));
    prev->next.w = next->next.w;
    prev->next.h = next->next.h;
    prev->next.scale = next->next.scale;
    prev->next.tint = next->next.tint;
    prev->next.blur_below = next->next.blur_below;
    return true;
}

static void session_hist_bg_free(void *raw)
{
    struct session_hist_bg *c = raw;
    strbuf_free(&c->prev.uri);
    strbuf_free(&c->next.uri);
    mem_free(c);
}

static const struct hist_ops session_hist_bg_ops = {
    .apply = session_hist_bg_apply,
    .revert = session_hist_bg_revert,
    .coalesce = session_hist_bg_coalesce,
    .free = session_hist_bg_free,
};

struct session_level_bg_req
{
    map_id level_id;
    struct str uri;
    uint32_t w;
    uint32_t h;
    double scale;
    struct rgba tint;
    bool blur_below;
    uint64_t coalesce_key;
    bool emit_now;
};

static bool session_push_level_bg(
        const struct session_level_bg_req *req, bool *changed_out)
{
    if (changed_out) *changed_out = false;
    if (!sess.map || !map_asset_uri_valid(req->uri)) return false;
    const struct map_level *lvl = map_level_c(sess.map, req->level_id);
    if (!lvl) return false;

    double norm_scale = f64_is_pos(req->scale) ? req->scale : 1.0;
    if (str_eq(strbuf_str(&lvl->bg.asset.uri), req->uri) &&
        lvl->bg.asset.w == req->w && lvl->bg.asset.h == req->h &&
        lvl->bg.scale == norm_scale && rgba_eq(lvl->bg.tint, req->tint) &&
        lvl->bg.blur_below == req->blur_below)
    {
        return true;
    }

    struct session_hist_bg *c = mem_alloc_t(c);
    *c = (struct session_hist_bg) {
        .level_id = req->level_id,
        .prev = {
            .uri = strbuf_clone(&lvl->bg.asset.uri),
            .w = lvl->bg.asset.w, .h = lvl->bg.asset.h,
            .scale = lvl->bg.scale, .tint = lvl->bg.tint, .blur_below = lvl->bg.blur_below,
        },
        .next = {
            .uri = strbuf_from(req->uri),
            .w = req->w, .h = req->h,
            .scale = norm_scale, .tint = req->tint, .blur_below = req->blur_below,
        },
    };
    session_delta_mark_begin();
    session_record_light_edit((struct session_light_edit) {
        .level_id = req->level_id,
        .domains = session_light_dom_albedo,
        .box = bbox_nil(),
    });
    bool ok = session_push_hist(
            &session_hist_bg_ops, c, str_lit("Level Background"), req->coalesce_key, sizeof(*c),
            session_topic_levels | session_topic_history, req->emit_now);
    if (ok && changed_out) *changed_out = true;
    return ok;
}

bool session_set_level_bg(
        map_id level_id, struct str uri, uint32_t w, uint32_t h,
        double scale, struct rgba tint, bool blur_below, uint64_t coalesce_key)
{
    return session_push_level_bg(&(struct session_level_bg_req) {
        .level_id = level_id, .uri = uri, .w = w, .h = h,
        .scale = scale, .tint = tint, .blur_below = blur_below,
        .coalesce_key = coalesce_key, .emit_now = true,
    }, nullptr);
}

bool session_set_active_level(map_id level_id)
{
    if (!sess.map) return false;
    if (sess.map->active_level == level_id) return true;
    if (!map_level_c(sess.map, level_id)) return false;
    session_brush_stroke_cancel_impl(true);
    if (!map_set_active_level(sess.map, level_id)) return false;

    uint32_t topics = session_topic_levels | session_topic_layers;
    if (session_prune_selection_internal())
        topics |= session_topic_selection;
    if (!session_pick_targets_valid()) {
        session_pick_record_light_edit();
        session_pick_clear();
        session_restore_tool_assets_ctx();
        topics |= session_topic_pick | session_topic_assets;
    }
    session_emit(topics);
    return true;
}
