/* ui_cmd.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

static struct
{
    bool init;
    uint32_t gen;
    uint32_t epoch;

    struct
    {
        arr(struct ui_cmd_info) list;
        struct htable by_name;
        bool hash_collision;
    } cmds;

    ui_cmd_t triggered;
} ui_cmd = {0};


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct ui_cmd_info *ui_cmd_info_mut(ui_cmd_t id)
{
    if (!ui_cmd.init || !id || id >= ui_cmd.cmds.list.len) return nullptr;
    return &ui_cmd.cmds.list.v[id];
}

static struct str ui_cmd_slot_name(size_t ix)
{
    return strbuf_str(&ui_cmd.cmds.list.v[ix].name);
}

static bool ui_cmd_has_key(const struct ui_cmd_info *info)
{
    return info->kind != ui_cmd_hint && !ui_shortcut_is_nil(info->shortcut);
}

static uint32_t ui_cmd_next_epoch(uint32_t prev)
{
    uint32_t next = prev + 1;
    return next ? next : 1;
}


// -----------------------------------------------------------------------------
// command registry
// -----------------------------------------------------------------------------

ui_cmd_t ui_cmd_add(struct ui_cmd_spec spec)
{
    assert(ui_cmd.init);
    assert(spec.name.len > 0 && ui_str_valid(spec.name, ui_cmd_str_max));
    assert(ui_str_valid(spec.label, ui_cmd_str_max));
    assert(ui_str_valid(spec.category, ui_cmd_str_max));
    assert(ui_str_valid(spec.hint, ui_cmd_str_max));
    assert(ui_cmd_find(spec.name) == ui_cmd_nil);

    if (spec.scope == ui_scope_nil) spec.scope = ui_scope_global;
    assert(ui_scope_info(spec.scope) != nullptr);
    assert(ui_cmd.cmds.list.len < UINT32_MAX);

    struct ui_shortcut sc = (spec.kind == ui_cmd_hint)
        ? ui_shortcut_nil()
        : ui_shortcut_norm(spec.shortcut);
    assert(ui_shortcut_is_nil(sc) || ui_shortcut_key_valid(sc.key));

    ui_cmd_t id = (ui_cmd_t) ui_cmd.cmds.list.len;
    struct ui_cmd_info *info = arr_add(&ui_cmd.cmds.list);
    *info = (struct ui_cmd_info) {
        .id = id,
        .name = strbuf_from(spec.name),
        .label = strbuf_from(spec.label.len ? spec.label : spec.name),
        .category = strbuf_from(spec.category),
        .hint = strbuf_from(spec.hint),
        .icon = spec.icon,
        .scope = spec.scope,
        .kind = spec.kind,
        .flags = spec.flags,
        .default_sc = sc,
        .shortcut = sc,
        .custom = false,
    };

    struct htable_ret put = htable_put(
            &ui_cmd.cmds.by_name, ui_name_key(strbuf_str(&info->name)), id);
    if (!put.ok) ui_cmd.cmds.hash_collision = true;
    ui_cmd.gen++;
    return id;
}

ui_cmd_t ui_cmd_find(struct str name)
{
    if (!ui_cmd.init) return ui_cmd_nil;
    return (ui_cmd_t) ui_lookup_name(
            &ui_cmd.cmds.by_name, ui_cmd.cmds.hash_collision,
            ui_cmd.cmds.list.len, ui_cmd_slot_name, name, ui_cmd_str_max);
}

const struct ui_cmd_info *ui_cmd_info(ui_cmd_t id)
{
    return ui_cmd_info_mut(id);
}

size_t ui_cmd_count(void)
{
    if (!ui_cmd.init || ui_cmd.cmds.list.len <= 1) return 0;
    return ui_cmd.cmds.list.len - 1;
}

ui_cmd_t ui_cmd_at(size_t ix)
{
    if (!ui_cmd.init || ix >= ui_cmd_count()) return ui_cmd_nil;
    return (ui_cmd_t) (ix + 1);
}

struct ui_shortcut ui_cmd_shortcut(ui_cmd_t id)
{
    const struct ui_cmd_info *info = ui_cmd_info(id);
    return info ? info->shortcut : ui_shortcut_nil();
}

bool ui_cmd_is_mutable(const struct ui_cmd_info *info)
{
    return info && !(info->flags & ui_cmd_flag_fixed) && info->kind != ui_cmd_hint;
}


// -----------------------------------------------------------------------------
// lifecycle, dispatch & polling
// -----------------------------------------------------------------------------

void ui_cmd_init(void)
{
    ui_cmd_close();

    ui_cmd.init = true;
    ui_cmd.epoch = ui_cmd_next_epoch(ui_cmd.epoch);
    (void) arr_add(&ui_cmd.cmds.list); // ui_cmd_nil sentinel at index 0
    ui_cmd.gen = 1;
}

void ui_cmd_close(void)
{
    for (size_t i = 0; i < ui_cmd.cmds.list.len; ++i) {
        strbuf_free(&ui_cmd.cmds.list.v[i].name);
        strbuf_free(&ui_cmd.cmds.list.v[i].label);
        strbuf_free(&ui_cmd.cmds.list.v[i].category);
        strbuf_free(&ui_cmd.cmds.list.v[i].hint);
    }
    arr_free(&ui_cmd.cmds.list);
    htable_free(&ui_cmd.cmds.by_name);

    uint32_t epoch = ui_cmd_next_epoch(ui_cmd.epoch);
    ui_cmd = (typeof(ui_cmd)) { .epoch = epoch };
}

void ui_cmd_reset_scopes(void)
{
    assert(ui_cmd.init);
    ui_scope_reset();
    ui_cmd.triggered = ui_cmd_nil;
}

uint32_t ui_cmd_gen(void)
{
    return ui_cmd.gen;
}

uint32_t ui_cmd_epoch(void)
{
    return ui_cmd.epoch;
}

static ui_cmd_t ui_cmd_match_stack(
        const ui_scope_t *stack, size_t stack_len, const struct ev_key *ev)
{
    for (size_t si = stack_len; si > 0; --si) {
        ui_scope_t scope = stack[si - 1];
        for (size_t ci = 1; ci < ui_cmd.cmds.list.len; ++ci) {
            const struct ui_cmd_info *info = &ui_cmd.cmds.list.v[ci];
            if (info->scope != scope || !ui_cmd_has_key(info)) continue;

            bool allow_repeat = (info->flags & ui_cmd_flag_repeat) != 0;
            if (ui_shortcut_matches_ev(info->shortcut, ev, allow_repeat))
                return info->id;
        }
    }
    return ui_cmd_nil;
}

bool ui_cmd_dispatch(void)
{
    assert(ui_cmd.init);
    ui_cmd.triggered = ui_cmd_nil;
    if (ui_overlay_active()) return false;

    ui_scope_t stack[ui_scope_stack_cap] = {0};
    size_t stack_len = ui_scope_active_stack(stack, array_len(stack));
    if (!stack_len) return false;

    ev_foreach_key(ev) {
        if (ev->state != ev_state_down && ev->state != ev_state_repeat)
            continue;
        if (ui_focus_wants_key(ev)) continue;

        ui_cmd_t hit = ui_cmd_match_stack(stack, stack_len, ev);
        if (!hit) continue;

        ev_consume_key(ev);
        ui_cmd.triggered = hit;
        return true;
    }

    return false;
}

ui_cmd_t ui_cmd_triggered(void)
{
    return ui_cmd.triggered;
}

bool ui_cmd_poll(ui_cmd_t id)
{
    if (!id || ui_cmd.triggered != id) return false;
    ui_cmd.triggered = ui_cmd_nil;
    return true;
}

ui_cmd_t ui_cmd_poll_scope(ui_scope_t scope)
{
    if (!scope || !ui_cmd.triggered) return ui_cmd_nil;

    const struct ui_cmd_info *info = ui_cmd_info(ui_cmd.triggered);
    if (!info || info->scope != scope) return ui_cmd_nil;

    ui_cmd_t id = ui_cmd.triggered;
    ui_cmd.triggered = ui_cmd_nil;
    return id;
}

static bool ui_cmd_list_contains(const ui_cmd_t *ids, size_t len, ui_cmd_t id)
{
    for (size_t i = 0; i < len; ++i) {
        if (ids[i] == id) return true;
    }
    return false;
}

size_t ui_cmd_active_hints(ui_cmd_t *out, size_t cap)
{
    assert(out || !cap);
    if (!ui_cmd.init || !cap) return 0;

    ui_scope_t stack[ui_scope_stack_cap] = {0};
    size_t stack_len = ui_scope_active_stack(stack, array_len(stack));
    size_t written = 0;

    for (size_t si = stack_len; si > 0 && written < cap; --si) {
        ui_scope_t scope = stack[si - 1];
        const struct ui_scope_info *sp = ui_scope_info(scope);
        if (!sp || sp->kind == ui_scope_kind_panel) continue;

        for (size_t ci = 1; ci < ui_cmd.cmds.list.len && written < cap; ++ci) {
            const struct ui_cmd_info *info = &ui_cmd.cmds.list.v[ci];
            if (info->scope != scope || info->kind != ui_cmd_hint) continue;
            if (ui_cmd_list_contains(out, written, info->id)) continue;
            out[written++] = info->id;
        }
    }

    return written;
}


// -----------------------------------------------------------------------------
// remapping & conflicts
// -----------------------------------------------------------------------------

static bool ui_cmd_set_shortcut(struct ui_cmd_info *info, struct ui_shortcut sc)
{
    if (ui_shortcut_eq(info->shortcut, sc)) return false;
    info->shortcut = sc;
    info->custom = !ui_shortcut_eq(sc, info->default_sc);
    ui_cmd.gen++;
    return true;
}

bool ui_cmd_bind(ui_cmd_t id, struct ui_shortcut sc)
{
    struct ui_cmd_info *info = ui_cmd_info_mut(id);
    if (!ui_cmd_is_mutable(info)) return false;

    sc = ui_shortcut_norm(sc);
    if (!ui_shortcut_is_nil(sc) && !ui_shortcut_key_valid(sc.key))
        return false;

    (void) ui_cmd_set_shortcut(info, sc);
    return true;
}

bool ui_cmd_unbind(ui_cmd_t id)
{
    return ui_cmd_bind(id, ui_shortcut_nil());
}

void ui_cmd_reset_binding(ui_cmd_t id)
{
    struct ui_cmd_info *info = ui_cmd_info_mut(id);
    if (!info) return;
    (void) ui_cmd_set_shortcut(info, info->default_sc);
}

void ui_cmd_reset_all_bindings(void)
{
    if (!ui_cmd.init) return;
    for (size_t i = 1; i < ui_cmd.cmds.list.len; ++i) {
        struct ui_cmd_info *info = &ui_cmd.cmds.list.v[i];
        (void) ui_cmd_set_shortcut(info, info->default_sc);
    }
}

enum ui_cmd_conflict_kind ui_cmd_check_conflict(
        ui_cmd_t id, struct ui_shortcut sc, ui_cmd_t *other_out)
{
    if (other_out) *other_out = ui_cmd_nil;

    const struct ui_cmd_info *target = ui_cmd_info(id);
    sc = ui_shortcut_norm(sc);
    if (!target || target->kind == ui_cmd_hint || ui_shortcut_is_nil(sc))
        return ui_cmd_conflict_none;

    enum ui_cmd_conflict_kind best = ui_cmd_conflict_none;
    ui_cmd_t best_other = ui_cmd_nil;

    for (size_t i = 1; i < ui_cmd.cmds.list.len; ++i) {
        const struct ui_cmd_info *other = &ui_cmd.cmds.list.v[i];
        if (other->id == id || !ui_cmd_has_key(other)) continue;
        if (!ui_shortcut_eq(sc, other->shortcut)) continue;

        enum ui_cmd_conflict_kind rel = ui_scope_relation(target->scope, other->scope);
        if (rel == ui_cmd_conflict_same) {
            if (other_out) *other_out = other->id;
            return ui_cmd_conflict_same;
        }
        if (rel == ui_cmd_conflict_shadow && best == ui_cmd_conflict_none) {
            best = ui_cmd_conflict_shadow;
            best_other = other->id;
        }
    }

    if (other_out) *other_out = best_other;
    return best;
}

size_t ui_cmd_list_conflicts(ui_cmd_conflict_arr *out, bool include_shadows)
{
    assert(out);
    arr_clear(out);
    if (!ui_cmd.init) return 0;

    for (size_t i = 1; i < ui_cmd.cmds.list.len; ++i) {
        const struct ui_cmd_info *a = &ui_cmd.cmds.list.v[i];
        if (!ui_cmd_has_key(a)) continue;

        for (size_t j = i + 1; j < ui_cmd.cmds.list.len; ++j) {
            const struct ui_cmd_info *b = &ui_cmd.cmds.list.v[j];
            if (!ui_cmd_has_key(b) || !ui_shortcut_eq(a->shortcut, b->shortcut)) continue;

            enum ui_cmd_conflict_kind rel = ui_scope_relation(a->scope, b->scope);
            if (rel == ui_cmd_conflict_none) continue;
            if (rel == ui_cmd_conflict_shadow && !include_shadows) continue;

            arr_push(out, (struct ui_cmd_conflict) {
                .a = a->id,
                .b = b->id,
                .kind = rel,
            });
        }
    }

    return out->len;
}
