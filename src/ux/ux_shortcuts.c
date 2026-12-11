/* ux_shortcuts.c
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_shortcuts_modal_event(struct ui_modal *);
static void ux_shortcuts_modal_free(void);
static void ux_shortcuts_view_free(void *);
static void ux_shortcuts_view_show(void *);
static void ux_shortcuts_view_hide(void *);
static struct rect ux_shortcuts_elem(void *, struct str elem);
static void ux_shortcuts_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr unit ux_shortcuts_modal_w = 720;
constexpr unit ux_shortcuts_modal_h = 520;
constexpr unit ux_shortcuts_min_w   = 480;
constexpr unit ux_shortcuts_min_h   = 320;

enum ux_shortcuts_tab : uint64_t
{
    ux_shortcuts_tab_nil = 0,
    ux_shortcuts_tab_all = 1,
    ux_shortcuts_tab_active = 2,
    ux_shortcuts_tab_conflicts = 3,
};

static const struct ui_table_col ux_shortcuts_cols[] = {
    { .title = "Command",  .w = { .kind = ui_len_grow, .val = 1.3f }, .align = ui_table_left },
    { .title = "Scope",    .w = { .kind = ui_len_px,   .px = 130 },   .align = ui_table_left },
    { .title = "Category", .w = { .kind = ui_len_px,   .px = 96 },    .align = ui_table_left },
    { .title = "Shortcut", .w = { .kind = ui_len_px,   .px = 140 },   .align = ui_table_right, .mono = true },
};

static const struct ui_modal_ops ux_shortcuts_modal_ops = {
    .event = ux_shortcuts_modal_event,
};

struct ux_shortcuts
{
    struct ui_modal modal;
    struct
    {
        struct ui_input filter;
        struct ui_tabs tabs;
        struct ui_table table;
        struct ui_label summary;
        struct ui_button close;
    } ui;

    ui_scope_t active_scopes[ui_scope_stack_cap];
    size_t active_len;

    ui_cmd_conflict_arr conflicts;
    struct strbuf last_filter;
    uint32_t last_gen;
};

static struct ux_shortcuts *ux_shortcuts = nullptr;


// -----------------------------------------------------------------------------
// formatting & filtering
// -----------------------------------------------------------------------------

static void ux_shortcuts_scope_label(ui_scope_t scope, struct strbuf *out)
{
    strbuf_clear(out);
    const struct ui_scope_info *chain[ui_scope_stack_cap] = {0};
    size_t len = 0;

    for (ui_scope_t cur = scope; cur && len < array_len(chain); ) {
        const struct ui_scope_info *sp = ui_scope_info(cur);
        if (!sp) break;
        if (cur != scope &&
            (sp->kind == ui_scope_kind_global || sp->kind == ui_scope_kind_canvas)) {
            break;
        }
        chain[len++] = sp;
        cur = sp->parent;
    }

    for (size_t i = len; i > 0; --i) {
        if (i < len) strbuf_append(out, str_lit(" / "));
        strbuf_append(out, strbuf_str(&chain[i - 1]->label));
    }
}

static void ux_shortcuts_fmt_key(const struct ui_cmd_info *info, struct strbuf *out)
{
    strbuf_clear(out);
    if (info->kind == ui_cmd_hint) {
        if (info->hint.len) strbuf_set(out, strbuf_str(&info->hint));
        return;
    }
    if (ui_shortcut_is_nil(info->shortcut)) {
        strbuf_set_cstr(out, "\xe2\x80\x94");
        return;
    }

    struct ui_shortcut_str sc = ui_shortcut_fmt(info->shortcut);
    strbuf_append(out, ui_shortcut_str(&sc));
    if (info->custom) strbuf_append(out, str_lit(" *"));
}

static bool ux_shortcuts_scope_is_active(const struct ux_shortcuts *s, ui_scope_t scope)
{
    for (size_t i = 0; i < s->active_len; ++i)
        if (s->active_scopes[i] == scope) return true;
    return false;
}

static void ux_shortcuts_conflict_flags(
        const struct ux_shortcuts *s, ui_cmd_t id, bool *any_out, bool *same_out)
{
    *any_out = false;
    *same_out = false;

    for (size_t i = 0; i < s->conflicts.len; ++i) {
        const struct ui_cmd_conflict *c = &s->conflicts.v[i];
        if (c->a != id && c->b != id) continue;
        *any_out = true;
        if (c->kind == ui_cmd_conflict_same) {
            *same_out = true;
            return;
        }
    }
}

static bool ux_shortcuts_matches_filter(
        const struct ui_cmd_info *info,
        struct str scope_lbl,
        struct str key_lbl,
        struct str query)
{
    if (!query.len) return true;
    if (str_contains_ci(strbuf_str(&info->label), query)) return true;
    if (str_contains_ci(strbuf_str(&info->name), query)) return true;
    if (str_contains_ci(strbuf_str(&info->category), query)) return true;
    if (str_contains_ci(scope_lbl, query)) return true;
    return str_contains_ci(key_lbl, query);
}


// -----------------------------------------------------------------------------
// table rebuild
// -----------------------------------------------------------------------------

static size_t ux_shortcuts_count_conflicts(struct ux_shortcuts *s)
{
    (void) ui_cmd_list_conflicts(&s->conflicts, true);
    size_t same = 0;
    for (size_t i = 0; i < s->conflicts.len; ++i)
        if (s->conflicts.v[i].kind == ui_cmd_conflict_same) same++;
    return same;
}

static void ux_shortcuts_try_add_row(
        struct ux_shortcuts *s,
        const struct ui_cmd_info *info,
        enum ux_shortcuts_tab tab,
        struct str query,
        struct strbuf *scope_buf,
        struct strbuf *key_buf)
{
    if (tab == ux_shortcuts_tab_active && !ux_shortcuts_scope_is_active(s, info->scope))
        return;

    bool has_conflict = false;
    bool same_conflict = false;
    ux_shortcuts_conflict_flags(s, info->id, &has_conflict, &same_conflict);
    if (tab == ux_shortcuts_tab_conflicts && !has_conflict)
        return;

    ux_shortcuts_scope_label(info->scope, scope_buf);
    ux_shortcuts_fmt_key(info, key_buf);
    if (!ux_shortcuts_matches_filter(info, strbuf_str(scope_buf), strbuf_str(key_buf), query))
        return;

    size_t row = ui_table_add_opts(&s->ui.table, (uint64_t) info->id, (struct ui_table_row_opts) {
        .icon = same_conflict ? icon_warn : icon_nil,
    });
    strbuf_set(ui_table_cell(&s->ui.table, row, 0), strbuf_str(&info->label));
    strbuf_set(ui_table_cell(&s->ui.table, row, 1), strbuf_str(scope_buf));
    strbuf_set(ui_table_cell(&s->ui.table, row, 2), strbuf_str(&info->category));
    strbuf_set(ui_table_cell(&s->ui.table, row, 3), strbuf_str(key_buf));
}

static void ux_shortcuts_update_summary(struct ux_shortcuts *s, size_t same_conflicts)
{
    size_t shown = s->ui.table.rows.len;
    s->ui.summary.s = (same_conflicts > 0) ? &ui_st.label.warn : &ui_st.label.muted;

    struct strbuf *dst = ui_set(&s->ui.summary);
    if (same_conflicts > 0) {
        strbuf_setf(dst, "%zu shortcut%s \xc2\xb7 %zu conflict%s",
                shown, shown == 1 ? "" : "s",
                same_conflicts, same_conflicts == 1 ? "" : "s");
    }
    else {
        strbuf_setf(dst, "%zu shortcut%s", shown, shown == 1 ? "" : "s");
    }
}

static void ux_shortcuts_rebuild(struct ux_shortcuts *s)
{
    size_t same_conflicts = ux_shortcuts_count_conflicts(s);
    enum ux_shortcuts_tab tab = (enum ux_shortcuts_tab) ui_tabs_selected(&s->ui.tabs);
    struct str query = strbuf_str(&s->ui.filter.buf);

    ui_table_clear(&s->ui.table);
    locus_cleanup(strbuf_free) struct strbuf scope_buf = {0};
    locus_cleanup(strbuf_free) struct strbuf key_buf = {0};

    size_t n = ui_cmd_count();
    for (size_t i = 0; i < n; ++i) {
        const struct ui_cmd_info *info = ui_cmd_info(ui_cmd_at(i));
        if (info) ux_shortcuts_try_add_row(s, info, tab, query, &scope_buf, &key_buf);
    }

    ux_shortcuts_update_summary(s, same_conflicts);
    strbuf_set(&s->last_filter, query);
    s->last_gen = ui_cmd_gen();
}


// -----------------------------------------------------------------------------
// modal ops
// -----------------------------------------------------------------------------

static void ux_shortcuts_modal_event(struct ui_modal *m)
{
    struct ux_shortcuts *s = ux_shortcuts;
    assert(s && &s->modal == m);

    if (ui_button_event(&s->ui.close)) {
        ui_modal_close(&s->modal);
        return;
    }

    (void) ui_input_event(&s->ui.filter);
    bool dirty = (ui_tabs_event(&s->ui.tabs) == ui_tabs_ev_select);
    (void) ui_table_event(&s->ui.table);

    if (!str_eq(strbuf_str(&s->ui.filter.buf), strbuf_str(&s->last_filter)))
        dirty = true;
    if (s->last_gen != ui_cmd_gen())
        dirty = true;

    if (dirty) {
        ui_scroll_to(&s->ui.table.scroll, 0, 0);
        ux_shortcuts_rebuild(s);
    }
}


// -----------------------------------------------------------------------------
// init / close / open
// -----------------------------------------------------------------------------

static void ux_shortcuts_build_layout(struct ux_shortcuts *s)
{
    ui_layout_build(ui_modal_panel(&s->modal)) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_md) {
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&s->ui.filter, .w = ui_grow(1));
                ui_item(&s->ui.tabs);
            }
            ui_item(&s->ui.table, .w = ui_grow(1), .h = ui_grow(1));
            ui_row(.w = ui_grow(1), .gap = ui_gap_md, .align = ui_align_center) {
                ui_item(&s->ui.summary);
                ui_spacer();
                ui_item(&s->ui.close);
            }
        }
    }
}

static void ux_shortcuts_modal_init(void)
{
    ux_shortcuts_modal_free();

    struct ux_shortcuts *s = mem_alloc_t(s);
    *s = (struct ux_shortcuts) {
        .modal = ui_modal(
                .title = "Shortcuts & Controls",
                .id = "shortcuts",
                .size = make_dim(ux_shortcuts_modal_w, ux_shortcuts_modal_h),
                .min_size = make_dim(ux_shortcuts_min_w, ux_shortcuts_min_h),
                .closable = true,
                .resizable = true,
                .ops = &ux_shortcuts_modal_ops),
        .ui = {
            .filter = ui_input(.placeholder = "Filter shortcuts & controls...", .id = "filter"),
            .tabs = ui_tabs(.id = "tabs"),
            .table = ui_table(
                    .cols = ux_shortcuts_cols,
                    .cols_len = array_len(ux_shortcuts_cols),
                    .id = "table"),
            .summary = ui_label(
                    .str = ui_str_buf_new(64),
                    .variant = ui_label_muted,
                    .id = "summary"),
            .close = ui_button(.text = "Close", .id = "close"),
        },
    };

    strbuf_set_cstr(ui_tabs_add(&s->ui.tabs, ux_shortcuts_tab_all), "All");
    strbuf_set_cstr(ui_tabs_add(&s->ui.tabs, ux_shortcuts_tab_active), "Active");
    strbuf_set_cstr(ui_tabs_add(&s->ui.tabs, ux_shortcuts_tab_conflicts), "Conflicts");
    ui_tabs_select(&s->ui.tabs, ux_shortcuts_tab_all);

    ux_shortcuts_build_layout(s);
    ux_shortcuts = s;
}

static void ux_shortcuts_modal_free(void)
{
    struct ux_shortcuts *s = ux_shortcuts;
    if (!s) return;
    ux_shortcuts = nullptr;

    ui_modal_free(&s->modal);
    arr_free(&s->conflicts);
    strbuf_free(&s->last_filter);
    mem_free(s);
}

static void ux_shortcuts_open(void)
{
    struct ux_shortcuts *s = ux_shortcuts;
    if (!s || ui_modal_is_open(&s->modal)) return;

    ui_menu_close_popup();
    ui_color_close_popup();

    // Capture active scopes before ui_modal_open() steals ui_focus_panel().
    s->active_len = ui_scope_active_stack(s->active_scopes, array_len(s->active_scopes));
    ui_input_clear(&s->ui.filter);
    ui_tabs_select(&s->ui.tabs, ux_shortcuts_tab_all);
    ui_table_deselect(&s->ui.table);
    ui_scroll_to(&s->ui.table.scroll, 0, 0);

    if (!ui_modal_open(&s->modal)) return;

    ux_shortcuts_rebuild(s);
    ui_input_focus(&s->ui.filter);
}

static void ux_shortcuts_close_modal(void)
{
    struct ux_shortcuts *s = ux_shortcuts;
    if (!s) return;
    ui_modal_close(&s->modal);
}

bool ux_shortcuts_is_open(void)
{
    return ux_shortcuts && ui_modal_is_open(&ux_shortcuts->modal);
}


// -----------------------------------------------------------------------------
// view
// -----------------------------------------------------------------------------

void ux_shortcuts_init(struct ux_view_state *state)
{
    ux_shortcuts_modal_init();
    *state = (struct ux_view_state) {
        .state = ux_shortcuts,
        .view = ux_view_shortcuts,
        .no_auto_show = true,
        // Leave .panel nullptr so ux_show(ux_view_shortcuts) does not call
        // ui_panel_show() and steal focus before ux_shortcuts_open() snapshots it.
        .fn = {
            .free = ux_shortcuts_view_free,
            .show = ux_shortcuts_view_show,
            .hide = ux_shortcuts_view_hide,
            .elem = ux_shortcuts_elem,
            .elem_list = ux_shortcuts_elem_list,
        },
    };
}

static void ux_shortcuts_view_free(void *)
{
    ux_shortcuts_modal_free();
}

static void ux_shortcuts_view_show(void *)
{
    ux_shortcuts_open();
}

static void ux_shortcuts_view_hide(void *)
{
    ux_shortcuts_close_modal();
}

static struct rect ux_shortcuts_elem(void *state, struct str elem)
{
    struct ux_shortcuts *s = state;
    if (!s || !ux_shortcuts_is_open()) return rect_nil();

    if (str_empty(elem) || str_eq(elem, str_lit("panel")) || str_eq(elem, str_lit("modal")))
        return ui_modal_rect(&s->modal);

    struct ui_panel *panel = ui_modal_panel(&s->modal);
    struct rect r = ui_layout_elem_rect(&panel->layout, elem);
    if (!rect_is_nil(r)) return r;

    static const struct { struct str id; enum ux_shortcuts_tab tab; } tabs[] = {
        { str_lit("tab_all"),       ux_shortcuts_tab_all },
        { str_lit("tab_active"),    ux_shortcuts_tab_active },
        { str_lit("tab_conflicts"), ux_shortcuts_tab_conflicts },
    };
    for (size_t i = 0; i < array_len(tabs); ++i) {
        if (str_eq(elem, tabs[i].id))
            return ui_tabs_tab_rect(&s->ui.tabs, tabs[i].tab);
    }

    return rect_nil();
}

static void ux_shortcuts_elem_list(void *state, ui_id_arr *out)
{
    struct ux_shortcuts *s = state;
    if (!s || !ux_shortcuts_is_open()) return;

    ui_layout_list_ids(&ui_modal_panel(&s->modal)->layout, out);

    static const char *const extras[] = {
        "modal", "tab_all", "tab_active", "tab_conflicts",
    };

    for (size_t i = 0; i < array_len(extras); ++i) {
        struct rect r = ux_shortcuts_elem(state, make_str_cstr(extras[i]));
        if (r.w > 0 && r.h > 0) arr_push(out, extras[i]);
    }
}
