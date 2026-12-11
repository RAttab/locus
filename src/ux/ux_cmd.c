/* ux_cmd.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr size_t ux_cmd_str_max = 1024;

static struct
{
    bool init;
    uint32_t gen;

    arr(struct ux_scope_spec) scopes;
    struct htable scope_by_name;
    bool scope_hash_collision;
    ux_scope_t view_scopes[ux_view_len];

    arr(struct ux_cmd_info) cmds;
    struct htable cmd_by_name;
    bool cmd_hash_collision;

    ux_scope_t canvas;
    ux_scope_t modes[ux_scope_stack_cap];
    size_t modes_len;

    ux_cmd_t triggered;
} ux_cmd = {0};

static void ux_cmd_cfg_clear_pending(void);
static void ux_cmd_cfg_apply_pending(struct ux_cmd_info *info);


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static char *ux_cmd_dup_str(const char *s)
{
    if (!s) return nullptr;
    struct str str = make_str_cstr_n(s, ux_cmd_str_max);
    assert(str.len < ux_cmd_str_max);

    char *out = mem_array_alloc_t(char, str.len + 1);
    if (str.len) memcpy(out, str.str, str.len);
    out[str.len] = '\0';
    return out;
}

static uint64_t ux_cmd_name_key(struct str name)
{
    hash_val h = str_hash(name);
    return h ? h : 1;
}

typedef const char *(*ux_cmd_slot_name_fn)(size_t ix);

static size_t ux_cmd_lookup_name(
        const struct htable *ht,
        bool collision,
        size_t len,
        ux_cmd_slot_name_fn name_at,
        struct str name)
{
    if (!ux_cmd.init || !name.len || name.len >= ux_cmd_str_max) return 0;

    struct htable_ret ret = htable_get(ht, ux_cmd_name_key(name));
    if (ret.ok) {
        size_t id = (size_t) ret.value;
        if (id && id < len &&
            str_eq(name, make_str_cstr_n(name_at(id), ux_cmd_str_max))) {
            return id;
        }
    }

    if (!collision) return 0;
    for (size_t i = 1; i < len; ++i) {
        if (str_eq(name, make_str_cstr_n(name_at(i), ux_cmd_str_max)))
            return i;
    }
    return 0;
}

static struct ux_cmd_info *ux_cmd_info_mut(ux_cmd_t id)
{
    if (!ux_cmd.init || !id || id >= ux_cmd.cmds.len) return nullptr;
    return &ux_cmd.cmds.v[id];
}

static const char *ux_cmd_slot_name(size_t ix)
{
    return ux_cmd.cmds.v[ix].name;
}

static bool ux_cmd_has_key(const struct ux_cmd_info *info)
{
    return info->kind != ux_cmd_hint && !ui_shortcut_is_nil(info->shortcut);
}

static bool ux_cmd_is_mutable(const struct ux_cmd_info *info)
{
    return info && !(info->flags & ux_cmd_flag_fixed) && info->kind != ux_cmd_hint;
}

static bool ux_cmd_widget_poll(uint64_t cmd)
{
    if (!cmd || cmd > UINT32_MAX) return false;
    return ux_cmd_poll((ux_cmd_t) cmd);
}

static struct ui_shortcut ux_cmd_tooltip_shortcut(uint64_t cmd)
{
    if (!cmd || cmd > UINT32_MAX) return ui_shortcut_nil();
    return ux_cmd_shortcut((ux_cmd_t) cmd);
}


// -----------------------------------------------------------------------------
// command registry
// -----------------------------------------------------------------------------

ux_cmd_t ux_cmd_add(struct ux_cmd_spec spec)
{
    assert(ux_cmd.init);
    assert(spec.name && spec.name[0]);

    struct str name = make_str_cstr_n(spec.name, ux_cmd_str_max);
    assert(ux_cmd_find(name) == ux_cmd_nil);

    if (spec.scope == ux_scope_nil) spec.scope = ux_scope_global;
    assert(spec.scope < ux_cmd.scopes.len);
    assert(ux_cmd.cmds.len < UINT32_MAX);

    struct ui_shortcut sc = (spec.kind == ux_cmd_hint)
        ? ui_shortcut_nil()
        : ui_shortcut_norm(spec.shortcut);
    assert(ui_shortcut_is_nil(sc) || ui_shortcut_key_valid(sc.key));

    ux_cmd_t id = (ux_cmd_t) ux_cmd.cmds.len;
    struct ux_cmd_info *info = arr_add(&ux_cmd.cmds);
    *info = (struct ux_cmd_info) {
        .id = id,
        .name = ux_cmd_dup_str(spec.name),
        .label = ux_cmd_dup_str(spec.label ? spec.label : spec.name),
        .category = ux_cmd_dup_str(spec.category ? spec.category : ""),
        .hint = ux_cmd_dup_str(spec.hint),
        .icon = spec.icon,
        .scope = spec.scope,
        .kind = spec.kind,
        .flags = spec.flags,
        .default_sc = sc,
        .shortcut = sc,
        .custom = false,
    };

    struct htable_ret put = htable_put(&ux_cmd.cmd_by_name, ux_cmd_name_key(name), id);
    if (!put.ok) ux_cmd.cmd_hash_collision = true;
    ux_cmd_cfg_apply_pending(info);
    ux_cmd.gen++;
    return id;
}

ux_cmd_t ux_cmd_find(struct str name)
{
    return (ux_cmd_t) ux_cmd_lookup_name(
            &ux_cmd.cmd_by_name, ux_cmd.cmd_hash_collision,
            ux_cmd.cmds.len, ux_cmd_slot_name, name);
}

const struct ux_cmd_info *ux_cmd_info(ux_cmd_t id)
{
    return ux_cmd_info_mut(id);
}

size_t ux_cmd_count(void)
{
    if (!ux_cmd.init || ux_cmd.cmds.len <= 1) return 0;
    return ux_cmd.cmds.len - 1;
}

ux_cmd_t ux_cmd_at(size_t ix)
{
    if (!ux_cmd.init || ix >= ux_cmd_count()) return ux_cmd_nil;
    return (ux_cmd_t) (ix + 1);
}

struct ui_shortcut ux_cmd_shortcut(ux_cmd_t id)
{
    const struct ux_cmd_info *info = ux_cmd_info(id);
    return info ? info->shortcut : ui_shortcut_nil();
}


// -----------------------------------------------------------------------------
// lifecycle, dispatch & polling
// -----------------------------------------------------------------------------

void ux_cmd_init(void)
{
    ux_cmd_close();

    ux_cmd.init = true;
    (void) arr_add(&ux_cmd.scopes); // ux_scope_nil sentinel at index 0
    (void) arr_add(&ux_cmd.cmds);   // ux_cmd_nil sentinel at index 0

    for (size_t i = 1; i < ux_scope_builtin_len; ++i) {
        ux_scope_t id = ux_scope_add(ux_builtin_scopes[i]);
        assert(id == (ux_scope_t) i);
    }

    for (size_t i = 1; i < ux_cmd_builtin_len; ++i) {
        ux_cmd_t id = ux_cmd_add(ux_builtin_cmds[i]);
        assert(id == (ux_cmd_t) i);
    }

    ux_cmd.gen = 1;
    ui_widget_set_cmd_fn(ux_cmd_widget_poll);
    ui_tooltip_set_shortcut_fn(ux_cmd_tooltip_shortcut);
}

void ux_cmd_close(void)
{
    ui_widget_set_cmd_fn(nullptr);
    ui_tooltip_set_shortcut_fn(nullptr);

    for (size_t i = 0; i < ux_cmd.scopes.len; ++i) {
        mem_free((void *) ux_cmd.scopes.v[i].name);
        mem_free((void *) ux_cmd.scopes.v[i].label);
    }
    arr_free(&ux_cmd.scopes);
    htable_free(&ux_cmd.scope_by_name);

    for (size_t i = 0; i < ux_cmd.cmds.len; ++i) {
        mem_free((void *) ux_cmd.cmds.v[i].name);
        mem_free((void *) ux_cmd.cmds.v[i].label);
        mem_free((void *) ux_cmd.cmds.v[i].category);
        mem_free((void *) ux_cmd.cmds.v[i].hint);
    }
    arr_free(&ux_cmd.cmds);
    htable_free(&ux_cmd.cmd_by_name);
    ux_cmd_cfg_clear_pending();

    ux_cmd = (typeof(ux_cmd)) {0};
}

void ux_cmd_reset_scopes(void)
{
    assert(ux_cmd.init);
    ux_cmd.canvas = ux_scope_nil;
    ux_cmd.modes_len = 0;
    ux_cmd.triggered = ux_cmd_nil;
}

uint32_t ux_cmd_gen(void)
{
    return ux_cmd.gen;
}

static ux_cmd_t ux_cmd_match_stack(
        const ux_scope_t *stack, size_t stack_len, const struct ev_key *ev)
{
    for (size_t si = stack_len; si > 0; --si) {
        ux_scope_t scope = stack[si - 1];
        for (size_t ci = 1; ci < ux_cmd.cmds.len; ++ci) {
            const struct ux_cmd_info *info = &ux_cmd.cmds.v[ci];
            if (info->scope != scope || !ux_cmd_has_key(info)) continue;

            bool allow_repeat = (info->flags & ux_cmd_flag_repeat) != 0;
            if (ui_shortcut_matches_ev(info->shortcut, ev, allow_repeat))
                return info->id;
        }
    }
    return ux_cmd_nil;
}

bool ux_cmd_dispatch(void)
{
    assert(ux_cmd.init);
    ux_cmd.triggered = ux_cmd_nil;
    if (ui_overlay_active()) return false;

    ux_scope_t stack[ux_scope_stack_cap] = {0};
    size_t stack_len = ux_scope_active_stack(stack, array_len(stack));
    if (!stack_len) return false;

    ev_foreach_key(ev) {
        if (ev->state != ev_state_down && ev->state != ev_state_repeat)
            continue;
        if (ui_focus_wants_key(ev)) continue;

        ux_cmd_t hit = ux_cmd_match_stack(stack, stack_len, ev);
        if (!hit) continue;

        ev_consume_key(ev);
        ux_cmd.triggered = hit;
        return true;
    }

    return false;
}

ux_cmd_t ux_cmd_triggered(void)
{
    return ux_cmd.triggered;
}

bool ux_cmd_poll(ux_cmd_t id)
{
    if (!id || ux_cmd.triggered != id) return false;
    ux_cmd.triggered = ux_cmd_nil;
    return true;
}

ux_cmd_t ux_cmd_poll_scope(ux_scope_t scope)
{
    if (!scope || !ux_cmd.triggered) return ux_cmd_nil;

    const struct ux_cmd_info *info = ux_cmd_info(ux_cmd.triggered);
    if (!info || info->scope != scope) return ux_cmd_nil;

    ux_cmd_t id = ux_cmd.triggered;
    ux_cmd.triggered = ux_cmd_nil;
    return id;
}


// -----------------------------------------------------------------------------
// remapping & conflicts
// -----------------------------------------------------------------------------

static bool ux_cmd_set_shortcut(struct ux_cmd_info *info, struct ui_shortcut sc)
{
    if (ui_shortcut_eq(info->shortcut, sc)) return false;
    info->shortcut = sc;
    info->custom = !ui_shortcut_eq(sc, info->default_sc);
    ux_cmd.gen++;
    return true;
}

bool ux_cmd_bind(ux_cmd_t id, struct ui_shortcut sc)
{
    struct ux_cmd_info *info = ux_cmd_info_mut(id);
    if (!ux_cmd_is_mutable(info)) return false;

    sc = ui_shortcut_norm(sc);
    if (!ui_shortcut_is_nil(sc) && !ui_shortcut_key_valid(sc.key))
        return false;

    (void) ux_cmd_set_shortcut(info, sc);
    return true;
}

bool ux_cmd_unbind(ux_cmd_t id)
{
    return ux_cmd_bind(id, ui_shortcut_nil());
}

void ux_cmd_reset_binding(ux_cmd_t id)
{
    struct ux_cmd_info *info = ux_cmd_info_mut(id);
    if (!info) return;
    (void) ux_cmd_set_shortcut(info, info->default_sc);
}

void ux_cmd_reset_all_bindings(void)
{
    if (!ux_cmd.init) return;
    bool changed = false;
    for (size_t i = 1; i < ux_cmd.cmds.len; ++i) {
        struct ux_cmd_info *info = &ux_cmd.cmds.v[i];
        if (!ui_shortcut_eq(info->shortcut, info->default_sc)) {
            info->shortcut = info->default_sc;
            info->custom = false;
            changed = true;
        }
    }
    if (changed) ux_cmd.gen++;
}

enum ux_cmd_conflict_kind ux_cmd_check_conflict(
        ux_cmd_t id, struct ui_shortcut sc, ux_cmd_t *other_out)
{
    if (other_out) *other_out = ux_cmd_nil;

    const struct ux_cmd_info *target = ux_cmd_info(id);
    sc = ui_shortcut_norm(sc);
    if (!target || target->kind == ux_cmd_hint || ui_shortcut_is_nil(sc))
        return ux_cmd_conflict_none;

    enum ux_cmd_conflict_kind best = ux_cmd_conflict_none;
    ux_cmd_t best_other = ux_cmd_nil;

    for (size_t i = 1; i < ux_cmd.cmds.len; ++i) {
        const struct ux_cmd_info *other = &ux_cmd.cmds.v[i];
        if (other->id == id || !ux_cmd_has_key(other)) continue;
        if (!ui_shortcut_eq(sc, other->shortcut)) continue;

        enum ux_cmd_conflict_kind rel = ux_scope_relation(target->scope, other->scope);
        if (rel == ux_cmd_conflict_same) {
            if (other_out) *other_out = other->id;
            return ux_cmd_conflict_same;
        }
        if (rel == ux_cmd_conflict_shadow && best == ux_cmd_conflict_none) {
            best = ux_cmd_conflict_shadow;
            best_other = other->id;
        }
    }

    if (other_out) *other_out = best_other;
    return best;
}

size_t ux_cmd_list_conflicts(ux_cmd_conflict_arr *out, bool include_shadows)
{
    assert(out);
    arr_clear(out);
    if (!ux_cmd.init) return 0;

    for (size_t i = 1; i < ux_cmd.cmds.len; ++i) {
        const struct ux_cmd_info *a = &ux_cmd.cmds.v[i];
        if (!ux_cmd_has_key(a)) continue;

        for (size_t j = i + 1; j < ux_cmd.cmds.len; ++j) {
            const struct ux_cmd_info *b = &ux_cmd.cmds.v[j];
            if (!ux_cmd_has_key(b) || !ui_shortcut_eq(a->shortcut, b->shortcut)) continue;

            enum ux_cmd_conflict_kind rel = ux_scope_relation(a->scope, b->scope);
            if (rel == ux_cmd_conflict_none) continue;
            if (rel == ux_cmd_conflict_shadow && !include_shadows) continue;

            arr_push(out, (struct ux_cmd_conflict) {
                .a = a->id,
                .b = b->id,
                .kind = rel,
            });
        }
    }

    return out->len;
}


// -----------------------------------------------------------------------------
// widget & menu sync
// -----------------------------------------------------------------------------

void ux_menu_cmd(ux_cmd_t id)
{
    ux_menu_cmd_opts(id, (struct ui_menu_item_opts) {0});
}

void ux_menu_cmd_opts(ux_cmd_t id, struct ui_menu_item_opts opts)
{
    const struct ux_cmd_info *info = ux_cmd_info(id);
    assert(info);

    if (!opts.text) opts.text = info->label;
    if (!opts.icon) opts.icon = info->icon;
    if (ui_shortcut_is_nil(opts.shortcut)) opts.shortcut = info->shortcut;

    ui_menu_add((uint64_t) id, opts);
}

ux_cmd_t ux_menu_poll(const void *owner, ux_scope_t scope)
{
    uint64_t picked = ui_menu_poll(owner);
    if (picked) return (ux_cmd_t) picked;
    return ux_cmd_poll_scope(scope);
}
