/* hist_layers.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// layers add / delete / move / rename
// -----------------------------------------------------------------------------

struct ux_hist_layer_op
{
    bool is_del;
    map_id level_id, layer_id, prev_active, displaced_id;
    uint8_t displaced_slot;
    size_t at_ix;
    struct map_layer_def def;
    struct map_layer saved;
    bool has_saved;
};

static bool ux_hist_layer_apply(void *raw, void *doc)
{
    struct ux_hist_layer_op *c = raw;
    struct map *m = doc;

    if (c->is_del) {
        struct map_level *lvl = nullptr;
        const struct map_layer *l = map_layer_c(m, c->layer_id, (const struct map_level **) &lvl);
        if (!l) return false;
        c->level_id = lvl->id;
        c->at_ix = map_layer_index(lvl, c->layer_id);
        c->prev_active = lvl->active_layer;
        map_layer_free(&c->saved);
        c->saved = ux_editor_clone_layer(l);
        c->has_saved = true;
        return map_del_layer(m, c->layer_id);
    }

    struct map_level *lvl = map_level(m, c->level_id);
    if (!lvl) return false;
    c->prev_active = lvl->active_layer;
    uint8_t want_slot = c->has_saved ? c->saved.slot : c->def.slot;
    c->displaced_id = ux_editor_find_slot_owner(lvl, want_slot, c->layer_id);
    c->displaced_slot = c->displaced_id ? want_slot : 0;

    if (c->has_saved) {
        if (!map_restore_layer(m, c->level_id, &c->saved, c->at_ix)) return false;
        map_layer_free(&c->saved);
        c->has_saved = false;
    }
    else {
        c->layer_id = map_add_layer(m, c->level_id, &c->def, c->at_ix);
        if (!c->layer_id) return false;
    }
    (void) map_set_active_layer(m, c->layer_id);
    return true;
}

static bool ux_hist_layer_revert(void *raw, void *doc)
{
    struct ux_hist_layer_op *c = raw;
    struct map *m = doc;

    if (c->is_del) {
        if (!map_restore_layer(m, c->level_id, &c->saved, c->at_ix)) return false;
        map_layer_free(&c->saved);
        c->has_saved = false;
        if (c->prev_active && map_layer(m, c->prev_active, nullptr))
            (void) map_set_active_layer(m, c->prev_active);
        return true;
    }

    struct map_level *lvl = nullptr;
    const struct map_layer *l = map_layer_c(m, c->layer_id, (const struct map_level **) &lvl);
    if (!l) return false;
    c->at_ix = map_layer_index(lvl, c->layer_id);
    map_layer_free(&c->saved);
    c->saved = ux_editor_clone_layer(l);
    c->has_saved = true;
    if (!map_del_layer(m, c->layer_id)) return false;
    if (c->displaced_id) (void) map_layer_set_slot(m, c->displaced_id, c->displaced_slot);
    if (c->prev_active && map_layer(m, c->prev_active, nullptr))
        (void) map_set_active_layer(m, c->prev_active);
    return true;
}

static void ux_hist_layer_free(void *raw)
{
    struct ux_hist_layer_op *c = raw;
    map_layer_def_free(&c->def);
    if (c->has_saved) map_layer_free(&c->saved);
    mem_free(c);
}

static const struct hist_ops ux_hist_layer_ops = {
    .apply = ux_hist_layer_apply,
    .revert = ux_hist_layer_revert,
    .free = ux_hist_layer_free,
};

map_id ux_editor_add_layer(map_id level_id, const struct map_layer_def *def, size_t at_ix)
{
    struct ux_editor *ed = ux_editor();
    const struct map_level *lvl = ed ? map_level_c(ed->map, level_id) : nullptr;
    if (!lvl || !def || lvl->layers.len >= map_max_layers) return map_id_nil;
    if (!ux_editor_valid_name(strbuf_str(&def->name))) return map_id_nil;
    if (isnan(def->shadow_h) || def->shadow_h < 0.0 || def->slot > map_layer_slots)
        return map_id_nil;

    struct ux_hist_layer_op *c = mem_alloc_t(c);
    *c = (struct ux_hist_layer_op) {
        .level_id = level_id,
        .at_ix = locus_min(at_ix, lvl->layers.len),
        .def = {
            .name = strbuf_clone(&def->name),
            .shadow_h = def->shadow_h == 0.0 ? 0.0 : def->shadow_h,
            .slot = def->slot,
            .visible = def->visible, .locked = def->locked, .printable = def->printable,
        },
    };
    if (!ux_editor_push_hist(ed, &ux_hist_layer_ops, c, str_lit("Add Layer"), 0, sizeof(*c)))
        return map_id_nil;
    return map_level_c(ed->map, level_id)->active_layer;
}

bool ux_editor_del_layer(map_id layer_id)
{
    struct ux_editor *ed = ux_editor();
    const struct map_level *lvl = nullptr;
    if (!ed || !map_layer_c(ed->map, layer_id, &lvl) || lvl->layers.len <= 1) return false;

    struct ux_hist_layer_op *c = mem_alloc_t(c);
    *c = (struct ux_hist_layer_op) { .is_del = true, .layer_id = layer_id };
    return ux_editor_push_hist(ed, &ux_hist_layer_ops, c, str_lit("Delete Layer"), 0, sizeof(*c));
}

bool ux_editor_move_layer(map_id layer_id, size_t to_ix)
{
    struct ux_editor *ed = ux_editor();
    const struct map_level *lvl = nullptr;
    if (!ed || !map_layer_c(ed->map, layer_id, &lvl)) return false;

    size_t from_ix = map_layer_index(lvl, layer_id);
    to_ix = locus_min(to_ix, lvl->layers.len - 1);
    if (from_ix == to_ix) return true;

    struct ux_hist_move *c = mem_alloc_t(c);
    *c = (struct ux_hist_move) { .id = layer_id, .from_ix = from_ix, .to_ix = to_ix };
    return ux_editor_push_hist(ed, &ux_hist_move_ops, c, str_lit("Move Layer"), 0, sizeof(*c));
}

bool ux_editor_rename_layer(map_id layer_id, struct str name)
{
    struct ux_editor *ed = ux_editor();
    if (!ed || !ux_editor_valid_name(name)) return false;
    const struct map_layer *l = map_layer_c(ed->map, layer_id, nullptr);
    if (!l) return false;
    if (str_eq(strbuf_str(&l->name), name)) return true;

    struct ux_hist_rename *c = mem_alloc_t(c);
    c->target_id = layer_id;
    c->prev = strbuf_clone(&l->name);
    c->next = strbuf_from(name);
    return ux_editor_push_hist(ed, &ux_hist_rename_ops, c, str_lit("Rename Layer"), 0, sizeof(*c));
}


// -----------------------------------------------------------------------------
// layer properties (slot, height, flags)
// -----------------------------------------------------------------------------

enum ux_hist_layer_prop : uint8_t
{
    ux_hist_prop_slot = 0,
    ux_hist_prop_height,
    ux_hist_prop_visible,
    ux_hist_prop_locked,
    ux_hist_prop_printable,
};

struct ux_hist_layer_val
{
    enum ux_hist_layer_prop prop;
    map_id layer_id, displaced_id;
    union { double f64; uint8_t u8; bool b; } prev, next;
};

static bool ux_hist_layer_val_set(struct map *m, struct ux_hist_layer_val *c, bool apply)
{
    switch (c->prop)
    {
    case ux_hist_prop_slot: {
        uint8_t val = apply ? c->next.u8 : c->prev.u8;
        if (!map_layer_set_slot(m, c->layer_id, val)) return false;
        if (!apply && c->displaced_id)
            (void) map_layer_set_slot(m, c->displaced_id, c->next.u8);
        return true;
    }
    case ux_hist_prop_height: {
        return map_layer_set_height(m, c->layer_id, apply ? c->next.f64 : c->prev.f64);
    }
    case ux_hist_prop_visible: {
        return map_layer_set_visible(m, c->layer_id, apply ? c->next.b : c->prev.b);
    }
    case ux_hist_prop_locked: {
        return map_layer_set_locked(m, c->layer_id, apply ? c->next.b : c->prev.b);
    }
    case ux_hist_prop_printable: {
        return map_layer_set_printable(m, c->layer_id, apply ? c->next.b : c->prev.b);
    }
    default: { assert(false); return false; }
    }
}

static bool ux_hist_layer_val_apply(void *raw, void *doc)
{
    return ux_hist_layer_val_set(doc, raw, true);
}

static bool ux_hist_layer_val_revert(void *raw, void *doc)
{
    return ux_hist_layer_val_set(doc, raw, false);
}

static bool ux_hist_layer_val_coalesce(void *prev_raw, void *next_raw)
{
    struct ux_hist_layer_val *p = prev_raw;
    struct ux_hist_layer_val *n = next_raw;
    if (p->prop != n->prop || p->layer_id != n->layer_id) return false;
    p->next = n->next;
    return true;
}

static const struct hist_ops ux_hist_layer_val_ops = {
    .apply = ux_hist_layer_val_apply,
    .revert = ux_hist_layer_val_revert,
    .coalesce = ux_hist_layer_val_coalesce,
    .free = mem_free,
};

bool ux_editor_set_layer_slot(map_id layer_id, uint8_t slot)
{
    struct ux_editor *ed = ux_editor();
    const struct map_level *lvl = nullptr;
    const struct map_layer *l = ed ? map_layer_c(ed->map, layer_id, &lvl) : nullptr;
    if (!l || slot > map_layer_slots) return false;
    if (l->slot == slot) return true;

    struct ux_hist_layer_val *c = mem_alloc_t(c);
    *c = (struct ux_hist_layer_val) {
        .prop = ux_hist_prop_slot, .layer_id = layer_id,
        .displaced_id = ux_editor_find_slot_owner(lvl, slot, layer_id),
        .prev = { .u8 = l->slot }, .next = { .u8 = slot },
    };
    return ux_editor_push_hist(ed, &ux_hist_layer_val_ops, c, str_lit("Layer Slot"), 0, sizeof(*c));
}

bool ux_editor_set_layer_height(map_id layer_id, double shadow_h, uint64_t coalesce_key)
{
    struct ux_editor *ed = ux_editor();
    const struct map_layer *l = ed ? map_layer_c(ed->map, layer_id, nullptr) : nullptr;
    if (!l || isnan(shadow_h) || shadow_h < 0.0) return false;

    double norm_h = shadow_h == 0.0 ? 0.0 : shadow_h;
    if (l->shadow_h == norm_h) return true;

    struct ux_hist_layer_val *c = mem_alloc_t(c);
    *c = (struct ux_hist_layer_val) {
        .prop = ux_hist_prop_height, .layer_id = layer_id,
        .prev = { .f64 = l->shadow_h }, .next = { .f64 = norm_h },
    };
    return ux_editor_push_hist(
            ed, &ux_hist_layer_val_ops, c, str_lit("Layer Height"), coalesce_key, sizeof(*c));
}

static bool ux_editor_set_layer_flag(
        map_id layer_id, enum ux_hist_layer_prop prop, bool next_val, struct str label)
{
    struct ux_editor *ed = ux_editor();
    const struct map_layer *l = ed ? map_layer_c(ed->map, layer_id, nullptr) : nullptr;
    if (!l) return false;

    bool cur = (prop == ux_hist_prop_visible) ? l->visible
        : (prop == ux_hist_prop_locked ? l->locked : l->printable);
    if (cur == next_val) return true;

    struct ux_hist_layer_val *c = mem_alloc_t(c);
    *c = (struct ux_hist_layer_val) {
        .prop = prop, .layer_id = layer_id,
        .prev = { .b = cur }, .next = { .b = next_val },
    };
    return ux_editor_push_hist(ed, &ux_hist_layer_val_ops, c, label, 0, sizeof(*c));
}

bool ux_editor_set_layer_visible(map_id layer_id, bool visible)
{
    return ux_editor_set_layer_flag(layer_id, ux_hist_prop_visible, visible, str_lit("Layer Visibility"));
}

bool ux_editor_set_layer_locked(map_id layer_id, bool locked)
{
    return ux_editor_set_layer_flag(layer_id, ux_hist_prop_locked, locked, str_lit("Layer Lock"));
}

bool ux_editor_set_layer_printable(map_id layer_id, bool printable)
{
    return ux_editor_set_layer_flag(layer_id, ux_hist_prop_printable, printable, str_lit("Layer Printable"));
}
