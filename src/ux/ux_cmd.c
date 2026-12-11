/* ux_cmd.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr size_t ux_cmd_str_max = 1024;

struct ux_scope_entry
{
    struct ux_scope_spec spec;
    char *name;
    char *label;
};

struct ux_cmd_entry
{
    struct ux_cmd_info info;
    char *name;
    char *label;
    char *category;
    char *hint;
};

static struct
{
    bool init;
    uint32_t gen;

    arr(struct ux_scope_entry) scopes;
    struct htable scope_by_name;
    bool scope_hash_collision;
    ux_scope_t view_scopes[ux_view_len];

    arr(struct ux_cmd_entry) cmds;
    struct htable cmd_by_name;
    bool cmd_hash_collision;

    ux_scope_t canvas;
    ux_scope_t modes[ux_scope_stack_cap];
    size_t modes_len;

    ux_cmd_t triggered;
} ux_cmd = {0};

static void ux_cmd_cfg_clear_pending(void);
static void ux_cmd_cfg_apply_pending(struct ux_cmd_entry *e);


// -----------------------------------------------------------------------------
// builtins
// -----------------------------------------------------------------------------

#define ux_sc(_k, _m) { .key = (_k), .mods = (_m) }
#define ux_nil_sc     { 0 }

static const struct ux_scope_spec ux_builtin_scopes[ux_scope_builtin_len] = {
    [ux_scope_global]   = { "global",   "Global",   ux_scope_kind_global, ux_scope_nil,    ux_view_nil },
    [ux_scope_light]    = { "light",    "Lighting", ux_scope_kind_canvas, ux_scope_global, ux_view_light },
    [ux_scope_showcase] = { "showcase", "Showcase", ux_scope_kind_panel,  ux_scope_global, ux_view_showcase },
};

static const struct ux_cmd_spec ux_builtin_cmds[ux_cmd_builtin_len] = {
    [ux_cmd_file_new]        = { "file.new",        "New",                     "File",     nullptr,     icon_file_new,    ux_scope_global,   ux_cmd_action, ux_cmd_flag_fixed, ux_sc('n', ev_mods_ctrl) },
    [ux_cmd_file_open]       = { "file.open",       "Open",                    "File",     nullptr,     icon_file_open,   ux_scope_global,   ux_cmd_action, ux_cmd_flag_fixed, ux_sc('o', ev_mods_ctrl) },
    [ux_cmd_file_save]       = { "file.save",       "Save",                    "File",     nullptr,     icon_file_save,   ux_scope_global,   ux_cmd_action, ux_cmd_flag_fixed, ux_sc('s', ev_mods_ctrl) },
    [ux_cmd_view_showcase]   = { "view.showcase",   "Toggle Showcase",         "View",     nullptr,     icon_showcase,    ux_scope_global,   ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('1', ev_mods_alt) },
    [ux_cmd_view_light]      = { "view.light",      "Toggle Lighting",         "View",     nullptr,     icon_light,       ux_scope_global,   ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('l', ev_mods_nil) },
    [ux_cmd_help_shortcuts]  = { "help.shortcuts",  "Keyboard Shortcuts",      "Help",     nullptr,     icon_info,        ux_scope_global,   ux_cmd_action, ux_cmd_flag_fixed, ux_sc('?', ev_mods_nil) },

    [ux_cmd_light_sun]       = { "light.sun",       "Toggle Sunlight",         "Lighting", nullptr,     icon_sun,         ux_scope_light,    ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('1', ev_mods_nil) },
    [ux_cmd_light_ao]        = { "light.ao",        "Toggle Ambient Occlusion","Lighting", nullptr,     icon_shadow,      ux_scope_light,    ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('2', ev_mods_nil) },
    [ux_cmd_light_objs]      = { "light.objs",      "Toggle Object Shadows",   "Lighting", nullptr,     icon_layers,      ux_scope_light,    ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('3', ev_mods_nil) },
    [ux_cmd_light_hard]      = { "light.hard",      "Toggle Hard Shadows",     "Lighting", nullptr,     icon_shadow,      ux_scope_light,    ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('4', ev_mods_nil) },
    [ux_cmd_light_roof]      = { "light.roof",      "Toggle Roof Mask",        "Lighting", nullptr,     icon_roof,        ux_scope_light,    ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('5', ev_mods_nil) },
    [ux_cmd_light_scale]     = { "light.scale",     "Toggle Lightmap Scale",   "Lighting", nullptr,     icon_settings,    ux_scope_light,    ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('6', ev_mods_nil) },
    [ux_cmd_light_vis]       = { "light.vis",       "Toggle Visibility Polygon","Lighting",nullptr,     icon_visibility,  ux_scope_light,    ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('7', ev_mods_nil) },
    [ux_cmd_light_move_torch]= { "light.move_torch","Move Torch",              "Lighting", "Left Drag", icon_torch,       ux_scope_light,    ux_cmd_hint,   ux_cmd_flag_nil,   ux_nil_sc },

    [ux_cmd_showcase_dup]    = { "showcase.dup",    "Duplicate",               "Showcase", nullptr,     icon_copy,        ux_scope_showcase, ux_cmd_action, ux_cmd_flag_nil,   ux_sc('d', ev_mods_ctrl) },
    [ux_cmd_showcase_snap]   = { "showcase.snap",   "Snap to Grid",            "Showcase", nullptr,     icon_snap,        ux_scope_showcase, ux_cmd_toggle, ux_cmd_flag_nil,   ux_sc('g', ev_mods_nil) },
    [ux_cmd_showcase_fwd]    = { "showcase.fwd",    "Bring Forward",           "Showcase", nullptr,     icon_chevron_up,  ux_scope_showcase, ux_cmd_action, ux_cmd_flag_nil,   ux_nil_sc },
    [ux_cmd_showcase_back]   = { "showcase.back",   "Send Backward",           "Showcase", nullptr,     icon_chevron_down,ux_scope_showcase, ux_cmd_action, ux_cmd_flag_nil,   ux_nil_sc },
    [ux_cmd_showcase_group]  = { "showcase.group",  "Group",                   "Showcase", nullptr,     icon_folder,      ux_scope_showcase, ux_cmd_action, ux_cmd_flag_nil,   ux_nil_sc },
    [ux_cmd_showcase_delete] = { "showcase.delete", "Delete",                  "Showcase", nullptr,     icon_trash,       ux_scope_showcase, ux_cmd_action, ux_cmd_flag_nil,   ux_sc(ev_key_delete, ev_mods_nil) },
};

#undef ux_sc
#undef ux_nil_sc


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

static const struct ux_scope_entry *ux_scope_entry_at(ux_scope_t id)
{
    if (!ux_cmd.init || !id || id >= ux_cmd.scopes.len) return nullptr;
    return &ux_cmd.scopes.v[id];
}

static struct ux_cmd_entry *ux_cmd_entry_mut(ux_cmd_t id)
{
    if (!ux_cmd.init || !id || id >= ux_cmd.cmds.len) return nullptr;
    return &ux_cmd.cmds.v[id];
}

static ux_scope_t ux_cmd_active_panel_scope(void)
{
    const struct ui_panel *panel = ui_focus_panel();
    if (!panel || !panel->visible) return ux_scope_nil;

    enum ux_view view = ux_view_for_panel(panel);
    ux_scope_t scope = ux_scope_for_view(view);
    const struct ux_scope_spec *sp = ux_scope_info(scope);
    return (sp && sp->kind == ux_scope_kind_panel) ? scope : ux_scope_nil;
}

static bool ux_scope_is_ancestor(ux_scope_t anc, ux_scope_t desc)
{
    for (ux_scope_t cur = desc; cur; cur = ux_cmd.scopes.v[cur].spec.parent) {
        if (cur == anc) return true;
    }
    return false;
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
// scope
// -----------------------------------------------------------------------------

ux_scope_t ux_scope_add(struct ux_scope_spec spec)
{
    assert(ux_cmd.init);
    assert(spec.name && spec.name[0]);

    struct str name = make_str_cstr_n(spec.name, ux_cmd_str_max);
    assert(ux_scope_find(name) == ux_scope_nil);

    if (spec.kind == ux_scope_kind_global) {
        assert(ux_cmd.scopes.len == ux_scope_global);
        assert(spec.parent == ux_scope_nil);
        assert(spec.view == ux_view_nil);
    }
    else {
        if (spec.parent == ux_scope_nil) spec.parent = ux_scope_global;
        assert(spec.parent < ux_cmd.scopes.len);
    }

    if (spec.view != ux_view_nil) {
        assert(spec.view < ux_view_len);
        assert(ux_cmd.view_scopes[spec.view] == ux_scope_nil);
    }

    assert(ux_cmd.scopes.len < UINT16_MAX);
    ux_scope_t id = (ux_scope_t) ux_cmd.scopes.len;

    struct ux_scope_entry *e = arr_add(&ux_cmd.scopes);
    e->name = ux_cmd_dup_str(spec.name);
    e->label = ux_cmd_dup_str(spec.label ? spec.label : spec.name);
    e->spec = spec;
    e->spec.name = e->name;
    e->spec.label = e->label;

    struct htable_ret put = htable_put(&ux_cmd.scope_by_name, ux_cmd_name_key(name), id);
    if (!put.ok) ux_cmd.scope_hash_collision = true;
    if (spec.view != ux_view_nil) ux_cmd.view_scopes[spec.view] = id;
    return id;
}

ux_scope_t ux_scope_find(struct str name)
{
    if (!ux_cmd.init || !name.len) return ux_scope_nil;

    struct htable_ret ret = htable_get(&ux_cmd.scope_by_name, ux_cmd_name_key(name));
    if (ret.ok) {
        ux_scope_t id = (ux_scope_t) ret.value;
        if (id < ux_cmd.scopes.len &&
            str_eq(name, make_str_cstr_n(ux_cmd.scopes.v[id].spec.name, ux_cmd_str_max))) {
            return id;
        }
    }

    if (!ux_cmd.scope_hash_collision) return ux_scope_nil;
    for (size_t i = 1; i < ux_cmd.scopes.len; ++i) {
        if (str_eq(name, make_str_cstr_n(ux_cmd.scopes.v[i].spec.name, ux_cmd_str_max)))
            return (ux_scope_t) i;
    }
    return ux_scope_nil;
}

const struct ux_scope_spec *ux_scope_info(ux_scope_t id)
{
    const struct ux_scope_entry *e = ux_scope_entry_at(id);
    return e ? &e->spec : nullptr;
}

ux_scope_t ux_scope_for_view(enum ux_view view)
{
    if (!ux_cmd.init || !view || view >= ux_view_len) return ux_scope_nil;
    return ux_cmd.view_scopes[view];
}

void ux_scope_set_canvas(ux_scope_t id)
{
    assert(ux_cmd.init);
    if (id == ux_scope_nil) {
        ux_cmd.canvas = ux_scope_nil;
        return;
    }

    const struct ux_scope_entry *e = ux_scope_entry_at(id);
    assert(e && e->spec.kind == ux_scope_kind_canvas);
    ux_cmd.canvas = id;
}

void ux_scope_set_mode(ux_scope_t id)
{
    assert(ux_cmd.init);
    if (id == ux_scope_nil) {
        ux_scope_clear_modes();
        return;
    }

    const struct ux_scope_entry *e = ux_scope_entry_at(id);
    assert(e && e->spec.kind == ux_scope_kind_mode);

    ux_scope_t chain[ux_scope_stack_cap] = {0};
    size_t chain_len = 0;
    for (ux_scope_t cur = id; cur; cur = ux_cmd.scopes.v[cur].spec.parent) {
        const struct ux_scope_entry *ce = ux_scope_entry_at(cur);
        if (!ce || ce->spec.kind != ux_scope_kind_mode) break;
        assert(chain_len < ux_scope_stack_cap);
        chain[chain_len++] = cur;
    }

    size_t common = 0;
    for (size_t i = 0; i < ux_cmd.modes_len && i < chain_len; ++i) {
        ux_scope_t expected = chain[chain_len - 1 - i];
        if (ux_cmd.modes[i] != expected) break;
        common++;
    }

    ux_cmd.modes_len = common;
    for (size_t i = common; i < chain_len; ++i) {
        assert(ux_cmd.modes_len + 3 <= ux_scope_stack_cap);
        ux_cmd.modes[ux_cmd.modes_len++] = chain[chain_len - 1 - i];
    }
}

void ux_scope_push(ux_scope_t id)
{
    assert(ux_cmd.init);
    const struct ux_scope_entry *e = ux_scope_entry_at(id);
    assert(e && e->spec.kind == ux_scope_kind_mode);

    for (size_t i = 0; i < ux_cmd.modes_len; ++i)
        if (ux_cmd.modes[i] == id) return;

    assert(ux_cmd.modes_len + 3 <= ux_scope_stack_cap);
    ux_cmd.modes[ux_cmd.modes_len++] = id;
}

void ux_scope_pop(ux_scope_t id)
{
    assert(ux_cmd.init);
    if (!id) return;

    for (size_t i = 0; i < ux_cmd.modes_len; ++i) {
        if (ux_cmd.modes[i] == id) {
            ux_cmd.modes_len = i;
            return;
        }
    }
}

void ux_scope_clear_modes(void)
{
    assert(ux_cmd.init);
    ux_cmd.modes_len = 0;
}

bool ux_scope_is_active(ux_scope_t id)
{
    if (!ux_cmd.init || !id) return false;
    if (id == ux_scope_global || id == ux_cmd.canvas) return true;

    for (size_t i = 0; i < ux_cmd.modes_len; ++i)
        if (ux_cmd.modes[i] == id) return true;

    return id == ux_cmd_active_panel_scope();
}

size_t ux_scope_active_stack(ux_scope_t *out, size_t cap)
{
    assert(out || !cap);
    if (!ux_cmd.init) return 0;

    ux_scope_t buf[ux_scope_stack_cap] = {0};
    size_t len = 0;

    buf[len++] = ux_scope_global;
    if (ux_cmd.canvas && len < ux_scope_stack_cap)
        buf[len++] = ux_cmd.canvas;

    for (size_t i = 0; i < ux_cmd.modes_len && len < ux_scope_stack_cap; ++i)
        buf[len++] = ux_cmd.modes[i];

    ux_scope_t panel = ux_cmd_active_panel_scope();
    if (panel && len < ux_scope_stack_cap)
        buf[len++] = panel;

    size_t n = locus_min(len, cap);
    if (out && n) memcpy(out, buf, n * sizeof(*out));
    return n;
}

enum ux_cmd_conflict_kind ux_scope_relation(ux_scope_t a, ux_scope_t b)
{
    const struct ux_scope_entry *ea = ux_scope_entry_at(a);
    const struct ux_scope_entry *eb = ux_scope_entry_at(b);
    if (!ea || !eb) return ux_cmd_conflict_none;

    if (a == b) return ux_cmd_conflict_same;
    if (a == ux_scope_global || b == ux_scope_global) return ux_cmd_conflict_shadow;
    if (ux_scope_is_ancestor(a, b) || ux_scope_is_ancestor(b, a))
        return ux_cmd_conflict_shadow;

    bool a_panel = ea->spec.kind == ux_scope_kind_panel;
    bool b_panel = eb->spec.kind == ux_scope_kind_panel;
    bool a_cm = ea->spec.kind == ux_scope_kind_canvas || ea->spec.kind == ux_scope_kind_mode;
    bool b_cm = eb->spec.kind == ux_scope_kind_canvas || eb->spec.kind == ux_scope_kind_mode;
    if ((a_panel && b_cm) || (b_panel && a_cm))
        return ux_cmd_conflict_shadow;

    return ux_cmd_conflict_none;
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

    ux_cmd_t id = (ux_cmd_t) ux_cmd.cmds.len;
    struct ux_cmd_entry *e = arr_add(&ux_cmd.cmds);
    e->name = ux_cmd_dup_str(spec.name);
    e->label = ux_cmd_dup_str(spec.label ? spec.label : spec.name);
    e->category = ux_cmd_dup_str(spec.category ? spec.category : "");
    e->hint = ux_cmd_dup_str(spec.hint);
    e->info = (struct ux_cmd_info) {
        .id = id,
        .name = e->name,
        .label = e->label,
        .category = e->category,
        .hint = e->hint,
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
    ux_cmd_cfg_apply_pending(e);
    ux_cmd.gen++;
    return id;
}

ux_cmd_t ux_cmd_find(struct str name)
{
    if (!ux_cmd.init || !name.len) return ux_cmd_nil;

    struct htable_ret ret = htable_get(&ux_cmd.cmd_by_name, ux_cmd_name_key(name));
    if (ret.ok) {
        ux_cmd_t id = (ux_cmd_t) ret.value;
        if (id < ux_cmd.cmds.len &&
            str_eq(name, make_str_cstr_n(ux_cmd.cmds.v[id].info.name, ux_cmd_str_max))) {
            return id;
        }
    }

    if (!ux_cmd.cmd_hash_collision) return ux_cmd_nil;
    for (size_t i = 1; i < ux_cmd.cmds.len; ++i) {
        if (str_eq(name, make_str_cstr_n(ux_cmd.cmds.v[i].info.name, ux_cmd_str_max)))
            return (ux_cmd_t) i;
    }
    return ux_cmd_nil;
}

const struct ux_cmd_info *ux_cmd_info(ux_cmd_t id)
{
    const struct ux_cmd_entry *e = ux_cmd_entry_mut(id);
    return e ? &e->info : nullptr;
}

size_t ux_cmd_count(void)
{
    if (!ux_cmd.init || ux_cmd.cmds.len <= 1) return 0;
    return ux_cmd.cmds.len - 1;
}

ux_cmd_t ux_cmd_at(size_t ix)
{
    if (!ux_cmd.init || ix + 1 >= ux_cmd.cmds.len) return ux_cmd_nil;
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
        mem_free(ux_cmd.scopes.v[i].name);
        mem_free(ux_cmd.scopes.v[i].label);
    }
    arr_free(&ux_cmd.scopes);
    htable_free(&ux_cmd.scope_by_name);

    for (size_t i = 0; i < ux_cmd.cmds.len; ++i) {
        mem_free(ux_cmd.cmds.v[i].name);
        mem_free(ux_cmd.cmds.v[i].label);
        mem_free(ux_cmd.cmds.v[i].category);
        mem_free(ux_cmd.cmds.v[i].hint);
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

static bool ux_cmd_has_key(const struct ux_cmd_info *info)
{
    return info->kind != ux_cmd_hint && !ui_shortcut_is_nil(info->shortcut);
}

static bool ux_cmd_is_mutable(const struct ux_cmd_entry *e)
{
    return e && !(e->info.flags & ux_cmd_flag_fixed) && e->info.kind != ux_cmd_hint;
}

static ux_cmd_t ux_cmd_match_stack(
        const ux_scope_t *stack, size_t stack_len, const struct ev_key *ev)
{
    for (size_t si = stack_len; si > 0; --si) {
        ux_scope_t scope = stack[si - 1];
        for (size_t ci = 1; ci < ux_cmd.cmds.len; ++ci) {
            const struct ux_cmd_info *info = &ux_cmd.cmds.v[ci].info;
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

static bool ux_cmd_set_shortcut(struct ux_cmd_entry *e, struct ui_shortcut sc)
{
    if (ui_shortcut_eq(e->info.shortcut, sc)) return false;
    e->info.shortcut = sc;
    e->info.custom = !ui_shortcut_eq(sc, e->info.default_sc);
    ux_cmd.gen++;
    return true;
}

bool ux_cmd_bind(ux_cmd_t id, struct ui_shortcut sc)
{
    struct ux_cmd_entry *e = ux_cmd_entry_mut(id);
    if (!ux_cmd_is_mutable(e)) return false;

    sc = ui_shortcut_norm(sc);
    if (ui_shortcut_is_nil(sc)) return ux_cmd_unbind(id);

    (void) ux_cmd_set_shortcut(e, sc);
    return true;
}

bool ux_cmd_unbind(ux_cmd_t id)
{
    struct ux_cmd_entry *e = ux_cmd_entry_mut(id);
    if (!ux_cmd_is_mutable(e)) return false;

    (void) ux_cmd_set_shortcut(e, ui_shortcut_nil());
    return true;
}

void ux_cmd_reset_binding(ux_cmd_t id)
{
    struct ux_cmd_entry *e = ux_cmd_entry_mut(id);
    if (!e) return;
    (void) ux_cmd_set_shortcut(e, e->info.default_sc);
}

void ux_cmd_reset_all_bindings(void)
{
    if (!ux_cmd.init) return;
    bool changed = false;
    for (size_t i = 1; i < ux_cmd.cmds.len; ++i) {
        struct ux_cmd_entry *e = &ux_cmd.cmds.v[i];
        if (!ui_shortcut_eq(e->info.shortcut, e->info.default_sc)) {
            e->info.shortcut = e->info.default_sc;
            e->info.custom = false;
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
        const struct ux_cmd_info *other = &ux_cmd.cmds.v[i].info;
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
        const struct ux_cmd_info *a = &ux_cmd.cmds.v[i].info;
        if (!ux_cmd_has_key(a)) continue;

        for (size_t j = i + 1; j < ux_cmd.cmds.len; ++j) {
            const struct ux_cmd_info *b = &ux_cmd.cmds.v[j].info;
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
