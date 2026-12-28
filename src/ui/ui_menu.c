/* ui_menu.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr uint32_t ui_menu_nil = UINT32_MAX;
constexpr unit ui_menu_max_h = 360;
constexpr unit ui_menu_margin = 8;
constexpr unit ui_menu_search_min_w = 160;

enum ui_menu_item_kind : uint8_t
{
    ui_menu_item_action = 0,
    ui_menu_item_sep,
    ui_menu_item_sub,
};

struct ui_menu_item
{
    enum ui_menu_item_kind kind;
    uint64_t id;
    struct strbuf text;
    struct strbuf tooltip;
    struct ui_shortcut shortcut;
    enum icon_id icon;
    bool disabled, checked, radio, danger;
    uint32_t sub_pane;
    uint32_t next;
};

struct ui_menu_pane
{
    uint32_t head, tail;
    uint32_t count;
    uint32_t hover_ix;
    bool has_leading;
    unit trail_w;
    unit content_h;
    struct rect rect;
    struct ui_scroll scroll;
};

static struct
{
    struct ui_panel panel;
    arr(struct ui_menu_item) items;
    arr(struct ui_menu_pane) panes;

    const struct ui_menu_style *s;
    struct
    {
        const void *ptr;
        struct ui_panel *panel;
    } owner;
    struct rect anchor;
    unit min_w;
    bool below;

    struct
    {
        struct ui_input in;
        struct strbuf prev;
        bool enabled;
    } search;
    struct ui_focus_saved prev_focus;

    struct
    {
        bool active;
        uint32_t stack[ui_menu_depth_cap];
        size_t depth;
    } build;

    struct
    {
        bool active;
        uint32_t panes[ui_menu_depth_cap];
        size_t depth;
    } open;

    struct
    {
        uint64_t id;
        const void *owner;
    } result;
} ui_menu = {0};


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static uint32_t ui_menu_alloc_pane(void)
{
    uint32_t ix = (uint32_t) ui_menu.panes.len;
    struct ui_menu_pane *p = arr_add(&ui_menu.panes);
    *p = (struct ui_menu_pane) {
        .head = ui_menu_nil,
        .tail = ui_menu_nil,
        .hover_ix = ui_menu_nil,
        .scroll = ui_scroll_new(ui_scroll_vert),
    };
    p->scroll.w.panel = &ui_menu.panel;
    return ix;
}

static void ui_menu_free_panes(void)
{
    for (size_t i = 0; i < ui_menu.panes.len; ++i)
        ui_scroll_free(&ui_menu.panes.v[i].scroll);
}

static uint32_t ui_menu_append_item(uint32_t pane_ix, enum ui_menu_item_kind kind)
{
    uint32_t ix = (uint32_t) ui_menu.items.len;
    struct ui_menu_item *it = arr_add(&ui_menu.items);
    it->kind = kind;
    it->id = 0;
    strbuf_clear(&it->text);
    strbuf_clear(&it->tooltip);
    it->shortcut = ui_shortcut_nil();
    it->icon = icon_nil;
    it->disabled = it->checked = it->radio = it->danger = false;
    it->sub_pane = it->next = ui_menu_nil;

    struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    if (p->tail == ui_menu_nil) p->head = ix;
    else ui_menu.items.v[p->tail].next = ix;
    p->tail = ix;
    p->count++;
    return ix;
}

#define ui_menu_foreach_item(p, ix) \
    for (uint32_t ix = (p)->head; ix != ui_menu_nil; ix = ui_menu.items.v[ix].next)

static unit ui_menu_item_h(const struct ui_menu_style *s, const struct ui_menu_item *it)
{
    return it->kind == ui_menu_item_sep ? s->sep.h : s->row.h;
}

static bool ui_menu_item_visible(uint32_t pane_ix, const struct ui_menu_item *it)
{
    if (pane_ix != 0 || !ui_menu.search.enabled || strbuf_empty(&ui_menu.search.in.buf))
        return true;
    return it->kind != ui_menu_item_sep &&
           str_contains_ci(strbuf_str(&it->text), strbuf_str(&ui_menu.search.in.buf));
}

static unit ui_menu_pane_content_h(uint32_t pane_ix)
{
    const struct ui_menu_style *s = ui_menu.s;
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    unit h = 0;

    ui_menu_foreach_item(p, ix) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        if (!ui_menu_item_visible(pane_ix, it)) continue;
        h += ui_menu_item_h(s, it);
    }
    return h;
}

static struct dim ui_menu_measure_pane(uint32_t pane_ix, unit min_w)
{
    const struct ui_menu_style *s = ui_menu.s;
    struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];

    bool has_lead = false;
    unit max_label_w = 0;
    unit max_trail_w = 0;
    unit total_h = s->pad.h * 2;

    ui_menu_foreach_item(p, ix) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        if (!ui_menu_item_visible(pane_ix, it)) continue;
        total_h += ui_menu_item_h(s, it);
        if (it->kind == ui_menu_item_sep) continue;

        if (icon_valid(it->icon) || it->checked || it->radio)
            has_lead = true;
        if (it->text.len)
            max_label_w = locus_max(max_label_w, font_measure(s->font, strbuf_str(&it->text)).w);

        if (it->kind == ui_menu_item_sub) {
            max_trail_w = locus_max(max_trail_w, s->icon_px);
        }
        else if (!ui_shortcut_is_nil(it->shortcut)) {
            struct ui_shortcut_str sc = ui_shortcut_fmt(it->shortcut);
            if (sc.len) {
                max_trail_w = locus_max(max_trail_w,
                        font_measure(s->shortcut_font, ui_shortcut_str(&sc)).w);
            }
        }
    }

    p->has_leading = has_lead;
    p->trail_w = max_trail_w;
    p->content_h = total_h - s->pad.h * 2;

    unit row_w = s->row.pad.w * 2 + max_label_w;
    if (has_lead) row_w += s->icon_px + s->gap;
    if (max_trail_w > 0) row_w += (s->gap * 2) + max_trail_w;

    unit w = locus_max(row_w + (s->pad.w * 2), locus_max(min_w, s->min_w));
    return make_dim(w, total_h);
}

static struct rect ui_menu_pane_list_rect(uint32_t pane_ix, bool update_search)
{
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    struct rect inner = ui_rect_inset(p->rect, ui_menu.s->pad);
    if (pane_ix == 0 && ui_menu.search.enabled) {
        unit sh = locus_min(ui_menu.search.in.w.size.h, inner.h);
        if (update_search)
            ui_menu.search.in.w.r = make_rect(inner.x, inner.y, inner.w, sh);
        unit used = locus_min(sh + ui_gap_xs, inner.h);
        inner = make_rect(inner.x, inner.y + used, inner.w, inner.h - used);
    }
    return inner;
}

static void ui_menu_layout_pane(
        uint32_t pane_ix, struct rect anchor, unit min_w, bool below)
{
    const struct ui_menu_style *s = ui_menu.s;
    struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    struct dim d = ui_menu_measure_pane(pane_ix, min_w);
    struct rect area = engine_area();

    bool has_search = (pane_ix == 0 && ui_menu.search.enabled);
    unit search_h = has_search ? ui_menu.search.in.w.size.h : 0;
    unit header_h = has_search ? (search_h + ui_gap_xs) : 0;
    d.h += header_h;
    if (has_search) d.w = locus_max(d.w, ui_menu_search_min_w);

    unit avail_h = locus_max(area.h - ui_menu_margin, (unit) 1);
    if (below) {
        unit below_top = locus_max(anchor.y + anchor.h, area.y);
        unit above_bot = locus_min(anchor.y, area.y + area.h);
        unit space_below = locus_max((area.y + area.h) - below_top, (unit) 0);
        unit space_above = locus_max(above_bot - area.y, (unit) 0);
        unit span = locus_max(space_below, space_above);
        if (span > 0) avail_h = locus_min(avail_h, span);
    }

    unit max_h = locus_min(ui_menu_max_h, avail_h);
    unit pane_h = locus_min(d.h, max_h);
    unit inner_h = locus_max(pane_h - s->pad.h * 2 - header_h, (unit) 0);

    unit pane_w = d.w;
    if (p->content_h > inner_h)
        pane_w += ui_scroll_track_w(&p->scroll);
    unit max_w = locus_max(area.w - ui_menu_margin, (unit) 1);
    pane_w = locus_min(pane_w, max_w);

    p->rect = ui_rect_clamp_popup(anchor, make_dim(pane_w, pane_h), area, below);
    struct rect inner = ui_menu_pane_list_rect(pane_ix, true);
    p->scroll.step = s->row.h * 2;
    ui_scroll_set_area(&p->scroll, inner, make_dim(inner.w, p->content_h));
}

static void ui_menu_ensure_visible(uint32_t pane_ix, uint32_t target_ix)
{
    if (target_ix == ui_menu_nil) return;
    const struct ui_menu_style *s = ui_menu.s;
    struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    unit y = 0;

    ui_menu_foreach_item(p, ix) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        if (!ui_menu_item_visible(pane_ix, it)) continue;
        unit h = ui_menu_item_h(s, it);
        if (ix == target_ix) {
            ui_scroll_ensure_visible(&p->scroll, y, h, true);
            return;
        }
        y += h;
    }
}

static unit ui_menu_item_y(uint32_t pane_ix, uint32_t target_ix)
{
    const struct ui_menu_style *s = ui_menu.s;
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    struct rect vp = ui_scroll_viewport(&p->scroll);
    unit y = vp.y - p->scroll.y.off;

    ui_menu_foreach_item(p, ix) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        if (!ui_menu_item_visible(pane_ix, it)) continue;
        if (ix == target_ix) return y;
        y += ui_menu_item_h(s, it);
    }
    return vp.y - p->scroll.y.off;
}

static bool ui_menu_item_selectable(const struct ui_menu_item *it)
{
    return it->kind != ui_menu_item_sep && !it->disabled;
}

static uint32_t ui_menu_hit_item(uint32_t pane_ix, struct pos pos)
{
    const struct ui_menu_style *s = ui_menu.s;
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    struct rect vp = ui_scroll_viewport(&p->scroll);
    if (!rect_contains(vp, pos)) return ui_menu_nil;

    unit y = vp.y - p->scroll.y.off;
    ui_menu_foreach_item(p, ix) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        if (!ui_menu_item_visible(pane_ix, it)) continue;
        unit h = ui_menu_item_h(s, it);
        if (pos.y >= y && pos.y < y + h)
            return ui_menu_item_selectable(it) ? ix : ui_menu_nil;
        y += h;
    }
    return ui_menu_nil;
}

static uint32_t ui_menu_step_selectable(uint32_t pane_ix, uint32_t cur, int dir)
{
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    uint32_t first = ui_menu_nil;
    uint32_t last = ui_menu_nil;
    uint32_t prev_before = ui_menu_nil;
    bool seen = false;

    ui_menu_foreach_item(p, ix) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        if (!ui_menu_item_visible(pane_ix, it) || !ui_menu_item_selectable(it)) continue;
        if (first == ui_menu_nil) first = ix;
        last = ix;

        if (ix == cur) {
            seen = true;
            continue;
        }
        if (dir > 0 && seen) return ix;
        if (dir < 0 && !seen) prev_before = ix;
    }

    if (cur == ui_menu_nil) return dir > 0 ? first : last;
    if (dir > 0) return first;
    return prev_before != ui_menu_nil ? prev_before : last;
}

static uint32_t ui_menu_step_page(uint32_t pane_ix, uint32_t cur, int dir, size_t steps)
{
    const struct ui_menu_pane *p = &ui_menu.panes.v[pane_ix];
    size_t count = 0;
    size_t cur_pos = SIZE_MAX;

    ui_menu_foreach_item(p, ix) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        if (!ui_menu_item_visible(pane_ix, it) || !ui_menu_item_selectable(it)) continue;
        if (ix == cur) cur_pos = count;
        count++;
    }
    if (!count) return ui_menu_nil;

    size_t target = 0;
    if (cur_pos == SIZE_MAX) {
        target = (dir > 0) ? locus_min(steps - 1, count - 1) : (count - 1);
    }
    else if (dir > 0) {
        target = (cur_pos + steps < count) ? (cur_pos + steps) : (count - 1);
    }
    else {
        target = (cur_pos > steps) ? (cur_pos - steps) : 0;
    }

    size_t pos = 0;
    ui_menu_foreach_item(p, ix) {
        const struct ui_menu_item *it = &ui_menu.items.v[ix];
        if (!ui_menu_item_visible(pane_ix, it) || !ui_menu_item_selectable(it)) continue;
        if (pos == target) return ix;
        pos++;
    }
    return ui_menu_nil;
}

static void ui_menu_shrink_depth(size_t target_depth)
{
    for (size_t d = target_depth; d < ui_menu.open.depth; ++d)
        ui_widget_deactivate(&ui_menu.panes.v[ui_menu.open.panes[d]].scroll.w);
    if (target_depth < ui_menu.open.depth)
        ui_menu.open.depth = target_depth;
}

static bool ui_menu_open_sub(size_t parent_depth, uint32_t item_ix, bool select_first)
{
    if (parent_depth + 1 >= ui_menu_depth_cap) return false;
    const struct ui_menu_item *it = &ui_menu.items.v[item_ix];
    if (it->kind != ui_menu_item_sub || it->disabled || it->sub_pane == ui_menu_nil)
        return false;

    struct ui_menu_pane *sub = &ui_menu.panes.v[it->sub_pane];
    if (!sub->count) return false;

    ui_menu_shrink_depth(parent_depth + 1);

    const struct ui_menu_pane *parent = &ui_menu.panes.v[ui_menu.open.panes[parent_depth]];
    unit item_y = ui_menu_item_y(ui_menu.open.panes[parent_depth], item_ix);
    struct rect anchor = make_rect(
            parent->rect.x, item_y - ui_menu.s->pad.h, parent->rect.w, ui_menu.s->row.h);

    ui_scroll_to(&sub->scroll, 0, 0);
    ui_menu_layout_pane(it->sub_pane, anchor, ui_menu.s->min_w, false);
    sub->hover_ix = select_first
        ? ui_menu_step_selectable(it->sub_pane, ui_menu_nil, 1)
        : ui_menu_nil;

    ui_menu.open.panes[parent_depth + 1] = it->sub_pane;
    ui_menu.open.depth = parent_depth + 2;
    return true;
}

static void ui_menu_reset_open(void)
{
    ui_menu_free_panes();
    ui_widget_deactivate(&ui_menu.search.in.w);
    ui_focus_clear(&ui_menu.search.in);
    ui_focus_panel_release(&ui_menu.panel);
    if (ui_widget_valid(&ui_menu.search.in.w))
        ui_input_clear(&ui_menu.search.in);
    strbuf_clear(&ui_menu.search.prev);
    ui_menu.search.enabled = false;
    ui_menu.open.active = false;
    ui_menu.open.depth = 0;
    ui_menu.build.active = false;
    ui_menu.owner = (typeof(ui_menu.owner)) {0};
    ui_tooltip_unset();
    ui_focus_restore(&ui_menu.prev_focus);
}


// -----------------------------------------------------------------------------
// menu
// -----------------------------------------------------------------------------

static const struct ui_overlay_ops ui_menu_overlay_ops;

void ui_menu_init(void)
{
    ui_menu_close();
    ui_widget_init(&ui_menu.panel.w, dim_nil());
    ui_menu.panel.visible = true;
    ui_menu.search.in = ui_input(.placeholder = "Search...");
    ui_menu.search.in.w.panel = &ui_menu.panel;
    ui_menu.search.in.w.tabbable = false;
}

void ui_menu_close(void)
{
    ui_menu.prev_focus = (typeof(ui_menu.prev_focus)) {0};
    ui_menu_close_popup();
    ui_input_free(&ui_menu.search.in);
    strbuf_free(&ui_menu.search.prev);
    for (size_t i = 0; i < ui_menu.items.cap; ++i) {
        strbuf_free(&ui_menu.items.v[i].text);
        strbuf_free(&ui_menu.items.v[i].tooltip);
    }
    arr_free(&ui_menu.items);
    arr_free(&ui_menu.panes);
    ui_menu = (typeof(ui_menu)) {0};
}

void ui_menu_begin_anchored(
        struct ui_panel *panel, const void *owner, struct rect anchor, unit min_w, bool below)
{
    assert(owner);
    ui_menu_close_popup();
    for (size_t i = 0; i < ui_menu.items.len; ++i) {
        strbuf_clear(&ui_menu.items.v[i].text);
        strbuf_clear(&ui_menu.items.v[i].tooltip);
    }
    arr_clear(&ui_menu.items);
    arr_clear(&ui_menu.panes);

    ui_menu.s = &ui_st.menu;
    ui_menu.owner = (typeof(ui_menu.owner)) { .ptr = owner, .panel = panel };
    ui_menu.anchor = anchor;
    ui_menu.min_w = min_w;
    ui_menu.below = below;
    ui_menu.search.enabled = false;
    ui_menu.build.active = true;
    ui_menu.open.active = false;
    ui_menu.open.depth = 0;
    ui_menu.result = (typeof(ui_menu.result)) {0};

    ui_menu.build.stack[0] = ui_menu_alloc_pane();
    ui_menu.build.depth = 1;
}

void ui_menu_begin(struct ui_panel *panel, const void *owner, struct pos pos)
{
    ui_menu_begin_anchored(panel, owner, make_rect(pos.x, pos.y, 0, 0), 0, true);
}

void ui_menu_set_searchable(bool searchable)
{
    assert(ui_menu.build.active && ui_menu.build.depth > 0);
    ui_menu.search.enabled = searchable;
}

void ui_menu_add(uint64_t id, struct ui_menu_item_opts opts)
{
    assert(ui_menu.build.active && ui_menu.build.depth > 0);
    assert(id != 0);

    uint32_t pane_ix = ui_menu.build.stack[ui_menu.build.depth - 1];
    uint32_t ix = ui_menu_append_item(pane_ix, ui_menu_item_action);
    struct ui_menu_item *it = &ui_menu.items.v[ix];
    it->id = id;
    if (opts.text) strbuf_set_cstr(&it->text, opts.text);
    else if (opts.str.len) strbuf_set(&it->text, opts.str);
    if (opts.tooltip) strbuf_set_cstr(&it->tooltip, opts.tooltip);
    else if (opts.tooltip_str.len) strbuf_set(&it->tooltip, opts.tooltip_str);
    it->shortcut = opts.shortcut;
    it->icon = opts.icon;
    it->disabled = opts.disabled;
    it->checked = opts.checked;
    it->radio = opts.radio;
    it->danger = opts.danger;
}

void ui_menu_cmd_opts(ui_cmd_t id, struct ui_menu_item_opts opts)
{
    const struct ui_cmd_info *info = ui_cmd_info(id);
    assert(info);

    if (!opts.text && !opts.str.len && info->label.len)
        opts.str = strbuf_str(&info->label);
    if (!opts.icon) opts.icon = info->icon;
    if (ui_shortcut_is_nil(opts.shortcut)) opts.shortcut = info->shortcut;

    ui_menu_add((uint64_t) id, opts);
}

void ui_menu_sep(void)
{
    assert(ui_menu.build.active && ui_menu.build.depth > 0);
    uint32_t pane_ix = ui_menu.build.stack[ui_menu.build.depth - 1];
    (void) ui_menu_append_item(pane_ix, ui_menu_item_sep);
}

bool ui_menu_sub_begin_str(struct str text, enum icon_id icon)
{
    assert(ui_menu.build.active && ui_menu.build.depth > 0);
    if (ui_menu.build.depth >= ui_menu_depth_cap) return false;

    uint32_t parent_ix = ui_menu.build.stack[ui_menu.build.depth - 1];
    uint32_t sub_pane = ui_menu_alloc_pane();
    uint32_t ix = ui_menu_append_item(parent_ix, ui_menu_item_sub);

    struct ui_menu_item *it = &ui_menu.items.v[ix];
    if (text.len) strbuf_set(&it->text, text);
    it->icon = icon;
    it->sub_pane = sub_pane;

    ui_menu.build.stack[ui_menu.build.depth++] = sub_pane;
    return true;
}

bool ui_menu_sub_begin(const char *text, enum icon_id icon)
{
    return ui_menu_sub_begin_str(make_str_cstr(text), icon);
}

void ui_menu_sub_end(void)
{
    assert(ui_menu.build.active && ui_menu.build.depth > 1);
    ui_menu.build.depth--;
}

void ui_menu_open(void)
{
    assert(ui_menu.build.active && ui_menu.build.depth == 1);
    ui_menu.build.active = false;

    if (!ui_menu.panes.len || !ui_menu.panes.v[0].count) {
        ui_menu.search.enabled = false;
        ui_menu.owner = (typeof(ui_menu.owner)) {0};
        return;
    }

    ui_menu_layout_pane(0, ui_menu.anchor, ui_menu.min_w, ui_menu.below);
    ui_menu.panes.v[0].hover_ix = ui_menu_nil;

    ui_menu_foreach_item(&ui_menu.panes.v[0], ix) {
        if (ui_menu.items.v[ix].checked) {
            ui_menu_ensure_visible(0, ix);
            break;
        }
    }

    ui_menu.open.panes[0] = 0;
    ui_menu.open.depth = 1;
    ui_menu.open.active = ui_overlay_push(
            ui_overlay_popup, &ui_menu_overlay_ops, &ui_menu, &ui_menu.panel);

    if (!ui_menu.open.active) {
        ui_menu_reset_open();
        return;
    }

    if (ui_menu.search.enabled) {
        ui_focus_save(&ui_menu.prev_focus, &ui_menu.panel);
        ui_input_focus(&ui_menu.search.in);
    }
}

void ui_menu_close_popup(void)
{
    ui_tooltip_unset();
    if (ui_overlay_has(&ui_menu))
        ui_overlay_pop(&ui_menu);
    ui_menu_reset_open();
}

static void ui_menu_close_for_panel(struct ui_panel *panel)
{
    if (!panel) return;
    if (ui_menu.open.active && ui_menu.owner.panel == panel) {
        if (ui_menu.prev_focus.panel == panel)
            ui_menu.prev_focus = (struct ui_focus_saved) {0};
        ui_menu_close_popup();
    }
    else if (ui_menu.owner.panel == panel) {
        ui_menu.owner.panel = nullptr;
    }
}

bool ui_menu_is_open(const void *owner)
{
    if (!ui_menu.open.active) return false;
    return owner ? (ui_menu.owner.ptr == owner) : true;
}

struct ui_panel *ui_menu_owner_panel(void)
{
    return ui_menu.open.active ? ui_menu.owner.panel : nullptr;
}

uint64_t ui_menu_poll(const void *owner)
{
    assert(owner);
    if (!ui_menu.result.id || ui_menu.result.owner != owner) return 0;

    uint64_t id = ui_menu.result.id;
    ui_menu.result = (typeof(ui_menu.result)) {0};
    return id;
}

struct rect ui_menu_rect(size_t depth)
{
    if (!ui_menu.open.active || depth >= ui_menu.open.depth) return rect_nil();
    return ui_menu.panes.v[ui_menu.open.panes[depth]].rect;
}
