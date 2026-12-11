/* ux_scope.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

// Slots reserved on ux_scope_stack_cap for global + canvas + focused panel.
static constexpr size_t ux_scope_base_cap = 3;

static const struct ux_scope_spec *ux_scope_spec_at(ux_scope_t id)
{
    if (!ux_cmd.init || !id || id >= ux_cmd.scopes.len) return nullptr;
    return &ux_cmd.scopes.v[id];
}

static const char *ux_scope_slot_name(size_t ix)
{
    return ux_cmd.scopes.v[ix].name;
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
    for (ux_scope_t cur = desc; cur; cur = ux_cmd.scopes.v[cur].parent) {
        if (cur == anc) return true;
    }
    return false;
}

static ux_scope_t ux_scope_canvas_ancestor(ux_scope_t id)
{
    for (ux_scope_t cur = id; cur; ) {
        const struct ux_scope_spec *sp = ux_scope_spec_at(cur);
        if (!sp) break;
        if (sp->kind == ux_scope_kind_canvas) return cur;
        cur = sp->parent;
    }
    return ux_scope_nil;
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

    struct ux_scope_spec *e = arr_add(&ux_cmd.scopes);
    *e = spec;
    e->name = ux_cmd_dup_str(spec.name);
    e->label = ux_cmd_dup_str(spec.label ? spec.label : spec.name);

    struct htable_ret put = htable_put(&ux_cmd.scope_by_name, ux_cmd_name_key(name), id);
    if (!put.ok) ux_cmd.scope_hash_collision = true;
    if (spec.view != ux_view_nil) ux_cmd.view_scopes[spec.view] = id;
    return id;
}

ux_scope_t ux_scope_find(struct str name)
{
    return (ux_scope_t) ux_cmd_lookup_name(
            &ux_cmd.scope_by_name, ux_cmd.scope_hash_collision,
            ux_cmd.scopes.len, ux_scope_slot_name, name);
}

const struct ux_scope_spec *ux_scope_info(ux_scope_t id)
{
    return ux_scope_spec_at(id);
}

ux_scope_t ux_scope_for_view(enum ux_view view)
{
    if (!ux_cmd.init || !view || view >= ux_view_len) return ux_scope_nil;
    return ux_cmd.view_scopes[view];
}

void ux_scope_set_canvas(ux_scope_t id)
{
    assert(ux_cmd.init);
    if (id != ux_scope_nil) {
        const struct ux_scope_spec *sp = ux_scope_spec_at(id);
        assert(sp && sp->kind == ux_scope_kind_canvas);
    }
    if (id == ux_cmd.canvas) return;

    ux_cmd.canvas = id;

    // Prune active modes whose ancestor chain belongs to a different canvas scope.
    size_t keep = 0;
    for (size_t i = 0; i < ux_cmd.modes_len; ++i) {
        ux_scope_t m = ux_cmd.modes[i];
        ux_scope_t anc = ux_scope_canvas_ancestor(m);
        if (!anc || anc == id) ux_cmd.modes[keep++] = m;
    }
    ux_cmd.modes_len = keep;
}

void ux_scope_set_mode(ux_scope_t id)
{
    assert(ux_cmd.init);
    if (id == ux_scope_nil) {
        ux_scope_clear_modes();
        return;
    }

    const struct ux_scope_spec *sp = ux_scope_spec_at(id);
    assert(sp && sp->kind == ux_scope_kind_mode);
    ux_scope_t canvas = ux_scope_canvas_ancestor(id);
    assert(!canvas || canvas == ux_cmd.canvas);

    ux_scope_t chain[ux_scope_stack_cap] = {0};
    size_t chain_len = 0;
    for (ux_scope_t cur = id; cur; cur = ux_cmd.scopes.v[cur].parent) {
        const struct ux_scope_spec *ce = ux_scope_spec_at(cur);
        if (!ce || ce->kind != ux_scope_kind_mode) break;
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
        assert(ux_cmd.modes_len + ux_scope_base_cap <= ux_scope_stack_cap);
        ux_cmd.modes[ux_cmd.modes_len++] = chain[chain_len - 1 - i];
    }
}

void ux_scope_push(ux_scope_t id)
{
    assert(ux_cmd.init);
    const struct ux_scope_spec *sp = ux_scope_spec_at(id);
    assert(sp && sp->kind == ux_scope_kind_mode);
    ux_scope_t canvas = ux_scope_canvas_ancestor(id);
    assert(!canvas || canvas == ux_cmd.canvas);

    for (size_t i = 0; i < ux_cmd.modes_len; ++i)
        if (ux_cmd.modes[i] == id) return;

    assert(ux_cmd.modes_len + ux_scope_base_cap <= ux_scope_stack_cap);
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
    const struct ux_scope_spec *sa = ux_scope_spec_at(a);
    const struct ux_scope_spec *sb = ux_scope_spec_at(b);
    if (!sa || !sb) return ux_cmd_conflict_none;

    if (a == b) return ux_cmd_conflict_same;
    if (a == ux_scope_global || b == ux_scope_global) return ux_cmd_conflict_shadow;
    if (ux_scope_is_ancestor(a, b) || ux_scope_is_ancestor(b, a))
        return ux_cmd_conflict_shadow;

    bool a_panel = sa->kind == ux_scope_kind_panel;
    bool b_panel = sb->kind == ux_scope_kind_panel;
    bool a_cm = sa->kind == ux_scope_kind_canvas || sa->kind == ux_scope_kind_mode;
    bool b_cm = sb->kind == ux_scope_kind_canvas || sb->kind == ux_scope_kind_mode;
    if ((a_panel && b_cm) || (b_panel && a_cm))
        return ux_cmd_conflict_shadow;

    return ux_cmd_conflict_none;
}
