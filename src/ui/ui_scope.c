/* ui_scope.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

static struct
{
    bool init;

    struct
    {
        arr(struct ui_scope_info) list;
        struct htable by_name;
        bool hash_collision;
    } scopes;

    ui_scope_t canvas;
    struct
    {
        ui_scope_t v[ui_scope_stack_cap];
        size_t len;
    } modes;
} ui_scope = {0};


// -----------------------------------------------------------------------------
// shared registry helpers
// -----------------------------------------------------------------------------

// Slots reserved on ui_scope_stack_cap for global + canvas + focused panel.
static constexpr size_t ui_scope_base_cap = 3;

static bool ui_str_valid(struct str s, size_t max)
{
    if (!s.len) return true;
    return s.str && s.len < max && !str_has_char(s, '\0');
}

static uint64_t ui_name_key(struct str name)
{
    hash_val h = str_hash(name);
    return h ? h : 1;
}

typedef struct str (*ui_slot_name_fn)(size_t ix);

static size_t ui_lookup_name(
        const struct htable *ht,
        bool collision,
        size_t len,
        ui_slot_name_fn name_at,
        struct str name,
        size_t max)
{
    if (!name.len || name.len >= max) return 0;

    struct htable_ret ret = htable_get(ht, ui_name_key(name));
    if (ret.ok) {
        size_t id = (size_t) ret.value;
        if (id && id < len && str_eq(name, name_at(id)))
            return id;
    }

    if (!collision) return 0;
    for (size_t i = 1; i < len; ++i) {
        if (str_eq(name, name_at(i)))
            return i;
    }
    return 0;
}


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static const struct ui_scope_info *ui_scope_info_at(ui_scope_t id)
{
    if (!ui_scope.init || !id || id >= ui_scope.scopes.list.len) return nullptr;
    return &ui_scope.scopes.list.v[id];
}

static struct str ui_scope_slot_name(size_t ix)
{
    return strbuf_str(&ui_scope.scopes.list.v[ix].name);
}

static ui_scope_t ui_scope_active_panel(void)
{
    const struct ui_panel *p = ui_focus_panel();
    if (!p || !p->visible || p->scope == ui_scope_nil) return ui_scope_nil;
    const struct ui_scope_info *sp = ui_scope_info_at(p->scope);
    return (sp && sp->kind == ui_scope_kind_panel) ? p->scope : ui_scope_nil;
}

static bool ui_scope_is_ancestor(ui_scope_t anc, ui_scope_t desc)
{
    for (ui_scope_t cur = desc; cur; cur = ui_scope.scopes.list.v[cur].parent) {
        if (cur == anc) return true;
    }
    return false;
}

static ui_scope_t ui_scope_canvas_ancestor(ui_scope_t id)
{
    for (ui_scope_t cur = id; cur; ) {
        const struct ui_scope_info *sp = ui_scope_info_at(cur);
        if (!sp) break;
        if (sp->kind == ui_scope_kind_canvas) return cur;
        cur = sp->parent;
    }
    return ui_scope_nil;
}


// -----------------------------------------------------------------------------
// scope
// -----------------------------------------------------------------------------

void ui_scope_init(void)
{
    ui_scope_close();

    ui_scope.init = true;
    (void) arr_add(&ui_scope.scopes.list); // ui_scope_nil sentinel at index 0

    ui_scope_t id = ui_scope(
            .name = str_lit("global"),
            .label = str_lit("Global"),
            .kind = ui_scope_kind_global,
            .parent = ui_scope_nil);
    assert(id == ui_scope_global);
}

void ui_scope_close(void)
{
    for (size_t i = 0; i < ui_scope.scopes.list.len; ++i) {
        strbuf_free(&ui_scope.scopes.list.v[i].name);
        strbuf_free(&ui_scope.scopes.list.v[i].label);
    }
    arr_free(&ui_scope.scopes.list);
    htable_free(&ui_scope.scopes.by_name);
    ui_scope = (typeof(ui_scope)) {0};
}

void ui_scope_reset(void)
{
    assert(ui_scope.init);
    ui_scope.canvas = ui_scope_nil;
    ui_scope.modes.len = 0;
}

ui_scope_t ui_scope_add(struct ui_scope_spec spec)
{
    assert(ui_scope.init);
    assert(spec.name.len > 0 && ui_str_valid(spec.name, ui_scope_str_max));
    assert(ui_str_valid(spec.label, ui_scope_str_max));
    assert(ui_scope_find(spec.name) == ui_scope_nil);

    if (spec.kind == ui_scope_kind_global) {
        assert(ui_scope.scopes.list.len == ui_scope_global);
        assert(spec.parent == ui_scope_nil);
    }
    else {
        if (spec.parent == ui_scope_nil) spec.parent = ui_scope_global;
        assert(spec.parent < ui_scope.scopes.list.len);
    }

    assert(ui_scope.scopes.list.len < UINT16_MAX);
    ui_scope_t id = (ui_scope_t) ui_scope.scopes.list.len;

    struct ui_scope_info *e = arr_add(&ui_scope.scopes.list);
    *e = (struct ui_scope_info) {
        .id = id,
        .name = strbuf_from(spec.name),
        .label = strbuf_from(spec.label.len ? spec.label : spec.name),
        .kind = spec.kind,
        .parent = spec.parent,
    };

    struct htable_ret put = htable_put(
            &ui_scope.scopes.by_name, ui_name_key(strbuf_str(&e->name)), id);
    if (!put.ok) ui_scope.scopes.hash_collision = true;
    return id;
}

ui_scope_t ui_scope_find(struct str name)
{
    if (!ui_scope.init) return ui_scope_nil;
    return (ui_scope_t) ui_lookup_name(
            &ui_scope.scopes.by_name, ui_scope.scopes.hash_collision,
            ui_scope.scopes.list.len, ui_scope_slot_name, name, ui_scope_str_max);
}

const struct ui_scope_info *ui_scope_info(ui_scope_t id)
{
    return ui_scope_info_at(id);
}

size_t ui_scope_count(void)
{
    if (!ui_scope.init || ui_scope.scopes.list.len <= 1) return 0;
    return ui_scope.scopes.list.len - 1;
}

void ui_scope_set_canvas(ui_scope_t id)
{
    assert(ui_scope.init);
    if (id != ui_scope_nil) {
        const struct ui_scope_info *sp = ui_scope_info_at(id);
        assert(sp && sp->kind == ui_scope_kind_canvas);
    }
    if (id == ui_scope.canvas) return;

    ui_scope.canvas = id;

    // Prune active modes whose ancestor chain belongs to a different canvas scope.
    size_t keep = 0;
    for (size_t i = 0; i < ui_scope.modes.len; ++i) {
        ui_scope_t m = ui_scope.modes.v[i];
        ui_scope_t anc = ui_scope_canvas_ancestor(m);
        if (!anc || anc == id) ui_scope.modes.v[keep++] = m;
    }
    ui_scope.modes.len = keep;
}

void ui_scope_set_mode(ui_scope_t id)
{
    assert(ui_scope.init);
    if (id == ui_scope_nil) {
        ui_scope_clear_modes();
        return;
    }

    const struct ui_scope_info *sp = ui_scope_info_at(id);
    assert(sp && sp->kind == ui_scope_kind_mode);
    ui_scope_t canvas = ui_scope_canvas_ancestor(id);
    assert(!canvas || canvas == ui_scope.canvas);

    ui_scope_t chain[ui_scope_stack_cap] = {0};
    size_t chain_len = 0;
    for (ui_scope_t cur = id; cur; ) {
        const struct ui_scope_info *ce = ui_scope_info_at(cur);
        if (!ce || ce->kind != ui_scope_kind_mode) break;
        assert(chain_len + ui_scope_base_cap < ui_scope_stack_cap);
        chain[chain_len++] = cur;
        cur = ce->parent;
    }

    ui_scope.modes.len = chain_len;
    for (size_t i = 0; i < chain_len; ++i)
        ui_scope.modes.v[i] = chain[chain_len - 1 - i];
}

void ui_scope_push(ui_scope_t id)
{
    assert(ui_scope.init);
    const struct ui_scope_info *sp = ui_scope_info_at(id);
    assert(sp && sp->kind == ui_scope_kind_mode);
    ui_scope_t canvas = ui_scope_canvas_ancestor(id);
    assert(!canvas || canvas == ui_scope.canvas);

    for (size_t i = 0; i < ui_scope.modes.len; ++i)
        if (ui_scope.modes.v[i] == id) return;

    assert(ui_scope.modes.len + ui_scope_base_cap < ui_scope_stack_cap);
    ui_scope.modes.v[ui_scope.modes.len++] = id;
}

void ui_scope_pop(ui_scope_t id)
{
    assert(ui_scope.init);
    if (!id) return;

    for (size_t i = 0; i < ui_scope.modes.len; ++i) {
        if (ui_scope.modes.v[i] == id) {
            ui_scope.modes.len = i;
            return;
        }
    }
}

void ui_scope_clear_modes(void)
{
    assert(ui_scope.init);
    ui_scope.modes.len = 0;
}

bool ui_scope_is_active(ui_scope_t id)
{
    if (!ui_scope.init || !id) return false;
    if (id == ui_scope_global || id == ui_scope.canvas) return true;

    for (size_t i = 0; i < ui_scope.modes.len; ++i)
        if (ui_scope.modes.v[i] == id) return true;

    return id == ui_scope_active_panel();
}

size_t ui_scope_active_stack(ui_scope_t *out, size_t cap)
{
    assert(out || !cap);
    if (!ui_scope.init) return 0;

    ui_scope_t buf[ui_scope_stack_cap] = {0};
    size_t len = 0;

    buf[len++] = ui_scope_global;
    if (ui_scope.canvas && len < ui_scope_stack_cap)
        buf[len++] = ui_scope.canvas;

    for (size_t i = 0; i < ui_scope.modes.len && len < ui_scope_stack_cap; ++i)
        buf[len++] = ui_scope.modes.v[i];

    ui_scope_t panel = ui_scope_active_panel();
    if (panel && len < ui_scope_stack_cap)
        buf[len++] = panel;

    size_t n = locus_min(len, cap);
    if (out && n) memcpy(out, buf, n * sizeof(*out));
    return n;
}

enum ui_cmd_conflict_kind ui_scope_relation(ui_scope_t a, ui_scope_t b)
{
    const struct ui_scope_info *sa = ui_scope_info_at(a);
    const struct ui_scope_info *sb = ui_scope_info_at(b);
    if (!sa || !sb) return ui_cmd_conflict_none;

    if (a == b) return ui_cmd_conflict_same;
    if (a == ui_scope_global || b == ui_scope_global) return ui_cmd_conflict_shadow;
    if (ui_scope_is_ancestor(a, b) || ui_scope_is_ancestor(b, a))
        return ui_cmd_conflict_shadow;

    bool a_panel = sa->kind == ui_scope_kind_panel;
    bool b_panel = sb->kind == ui_scope_kind_panel;
    bool a_cm = sa->kind == ui_scope_kind_canvas || sa->kind == ui_scope_kind_mode;
    bool b_cm = sb->kind == ui_scope_kind_canvas || sb->kind == ui_scope_kind_mode;
    if ((a_panel && b_cm) || (b_panel && a_cm))
        return ui_cmd_conflict_shadow;

    return ui_cmd_conflict_none;
}
