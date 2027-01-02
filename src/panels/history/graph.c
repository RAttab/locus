/* graph.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// deterministic newest-at-top graph builder
// -----------------------------------------------------------------------------

// Walks `h` iteratively in post-order emitting active child first, then non-active
// branches newest-to-oldest, then `id`. Active spine stays on lane 0; every child
// sits strictly above its parent (`row < parent_row`) with disjoint vertical rails.
struct panels_hist_walk_frame
{
    hist_id id;
    uint32_t my_lane;
    uint32_t next_lane;
    int32_t parent_frame;
    int32_t child_head;
    bool on_spine;
    bool expanded;
};

struct panels_hist_walk
{
    arr(struct panels_hist_walk_frame) stack;
    arr(struct panels_hist_walk_frame) tmp;
    arr(hist_id) children;
};

static void panels_hist_walk_free(struct panels_hist_walk *w)
{
    arr_free(&w->stack);
    arr_free(&w->tmp);
    arr_free(&w->children);
}

static void panels_hist_walk_expand(
        const struct hist_tree *h, struct panels_hist_walk *w, size_t frame_ix)
{
    struct panels_hist_walk_frame f = w->stack.v[frame_ix];
    struct hist_node_info info = {0};
    if (!hist_node_info(h, f.id, &info)) {
        w->stack.len--;
        return;
    }

    w->stack.v[frame_ix].expanded = true;
    if (!info.children.count) return;

    arr_clear(&w->tmp);
    arr_resize(&w->children, info.children.count);
    size_t got = hist_children(h, f.id, w->children.v, w->children.len);
    uint32_t next_lane = f.next_lane;

    if (info.children.active != hist_id_nil) {
        arr_push(&w->tmp, ((struct panels_hist_walk_frame) {
            .id = info.children.active,
            .my_lane = f.my_lane,
            .next_lane = next_lane,
            .parent_frame = (int32_t) frame_ix,
            .child_head = -1,
            .on_spine = f.on_spine,
        }));
    }

    for (size_t i = got; i-- > 0; ) {
        hist_id cid = w->children.v[i];
        if (cid == info.children.active) continue;
        uint32_t br_lane = next_lane++;
        arr_push(&w->tmp, ((struct panels_hist_walk_frame) {
            .id = cid,
            .my_lane = br_lane,
            .next_lane = next_lane,
            .parent_frame = (int32_t) frame_ix,
            .child_head = -1,
            .on_spine = false,
        }));
    }

    for (size_t j = w->tmp.len; j-- > 0; )
        arr_push(&w->stack, w->tmp.v[j]);
}

static void panels_hist_walk_emit(
        const struct hist_tree *h, struct panels_hist_graph *g, struct panels_hist_walk *w)
{
    struct panels_hist_walk_frame f = w->stack.v[--w->stack.len];
    if (g->rows.len >= (size_t) INT32_MAX) return;

    struct hist_node_info info = {0};
    if (!hist_node_info(h, f.id, &info)) return;

    int32_t self_row = (int32_t) g->rows.len;
    struct panels_hist_row *row = arr_add(&g->rows);
    *row = (struct panels_hist_row) {
        .id = info.id,
        .lane = f.my_lane,
        .parent = { .lane = f.my_lane, .row = -1 },
        .on_active_spine = f.on_spine,
        .is_current = info.is.current,
        .is_saved = info.is.saved,
        .has_bookmark = (info.bookmarks > 0),
        .label = strbuf_from(info.label.len ? info.label : str_lit("Edit")),
    };
    snprintf(row->row_id, sizeof(row->row_id), "hist_row.%d", self_row);

    g->max_lane = locus_max(g->max_lane, f.my_lane);
    if (info.is.current) g->current_row = (size_t) self_row;

    for (int32_t crow = f.child_head; crow >= 0; ) {
        int32_t next_crow = g->rows.v[crow].parent.row;
        g->rows.v[crow].parent.row = self_row;
        g->rows.v[crow].parent.lane = f.my_lane;
        crow = next_crow;
    }

    if (f.parent_frame >= 0) {
        row->parent.row = w->stack.v[f.parent_frame].child_head;
        w->stack.v[f.parent_frame].child_head = self_row;
    }
}

static void panels_hist_graph_walk(
        const struct hist_tree *h, struct panels_hist_graph *g, hist_id root)
{
    locus_cleanup(panels_hist_walk_free) struct panels_hist_walk w = {0};
    arr_push(&w.stack, ((struct panels_hist_walk_frame) {
        .id = root,
        .my_lane = 0,
        .next_lane = 1,
        .parent_frame = -1,
        .child_head = -1,
        .on_spine = true,
    }));

    while (w.stack.len > 0) {
        size_t top = w.stack.len - 1U;
        if (!w.stack.v[top].expanded) panels_hist_walk_expand(h, &w, top);
        else panels_hist_walk_emit(h, g, &w);
    }
}

static void panels_hist_graph_clear(struct panels_hist_graph *g)
{
    for (size_t i = 0; i < g->rows.len; ++i)
        strbuf_free(&g->rows.v[i].label);
    arr_clear(&g->rows);
    g->max_lane = 0;
    g->current_row = 0;
    g->hover_row = SIZE_MAX;
}

static void panels_hist_graph_free(struct panels_hist_graph *g)
{
    for (size_t i = 0; i < g->rows.cap; ++i)
        strbuf_free(&g->rows.v[i].label);
    arr_free(&g->rows);
    ui_scroll_free(&g->scroll);
}

static void panels_hist_graph_rebuild(struct panels_history *hi, const struct hist_tree *h)
{
    panels_hist_graph_clear(&hi->graph);
    if (!h) { hi->graph.ensure_current = false; return; }
    hist_id root = hist_root(h);
    if (root == hist_id_nil) { hi->graph.ensure_current = false; return; }

    panels_hist_graph_walk(h, &hi->graph, root);
    hi->graph.ensure_current = (hi->graph.current_row < hi->graph.rows.len);
}


// -----------------------------------------------------------------------------
// geometry & rendering
// -----------------------------------------------------------------------------

static void panels_hist_graph_sync_scroll(struct panels_history *hi)
{
    struct rect inner = ui_rect_inset(hi->ui.graph_rect, ui_pad_well);
    struct dim content = make_dim(inner.w, (unit) hi->graph.rows.len * ui_row_h);
    ui_scroll_set_area(&hi->graph.scroll, inner, content);

    if (hi->graph.ensure_current &&
        hi->graph.scroll.y.view > 0 &&
        hi->graph.current_row < hi->graph.rows.len)
    {
        ui_scroll_ensure_visible(
                &hi->graph.scroll,
                (unit) hi->graph.current_row * ui_row_h, ui_row_h, true);
        hi->graph.ensure_current = false;
    }
}

static struct rect panels_hist_graph_row_rect(
        const struct panels_hist_graph *g, struct rect vp, size_t row_ix)
{
    unit y = vp.y - g->scroll.y.off + (unit) row_ix * ui_row_h;
    return make_rect(vp.x, y, vp.w, ui_row_h);
}

static inline uint32_t panels_hist_graph_vis_lane(uint32_t lane)
{
    return locus_min(lane, (uint32_t) panels_hist_max_vis_lanes);
}

static unit panels_hist_graph_lane_x(struct rect vp, uint32_t lane)
{
    return vp.x + panels_st.history.graph.lane.pad_x
        + (unit) lane * panels_st.history.graph.lane.dx;
}

static void panels_hist_graph_render_edge(
        render_layer layer, struct rect vp, const struct panels_hist_graph *g, size_t ix)
{
    const struct panels_hist_row *row = &g->rows.v[ix];
    if (row->parent.row < 0) return;

    struct rgba col = row->on_active_spine ? ui_st.accent.fg : ui_st.fg.muted;
    float width = row->on_active_spine
        ? panels_st.history.graph.spine_w : panels_st.history.graph.branch_w;

    unit x0 = panels_hist_graph_lane_x(vp, panels_hist_graph_vis_lane(row->lane));
    unit y0 = vp.y - g->scroll.y.off + (unit) ix * ui_row_h + ui_row_h / 2;
    unit x1 = panels_hist_graph_lane_x(vp, panels_hist_graph_vis_lane(row->parent.lane));
    unit y1 = vp.y - g->scroll.y.off + (unit) row->parent.row * ui_row_h + ui_row_h / 2;

    struct render_line_opts lopts = {
        .a_fg = col, .b_fg = col, .width = width, .cap = render_cap_round,
    };
    if (x0 == x1 || (int32_t) ix + 1 == row->parent.row) {
        render_line(layer, (struct line) { make_pos(x0, y0), make_pos(x1, y1) }, lopts);
        return;
    }

    unit y_fork = y1 - ui_row_h;
    render_line(layer, (struct line) { make_pos(x0, y0), make_pos(x0, y_fork) }, lopts);
    render_line(layer, (struct line) { make_pos(x0, y_fork), make_pos(x1, y1) }, lopts);
}

static void panels_hist_graph_render_row(
        render_layer layer_fg, struct rect vp,
        const struct panels_hist_graph *g, size_t ix, struct rect row_r)
{
    const struct panels_hist_row *row = &g->rows.v[ix];
    unit cx = panels_hist_graph_lane_x(vp, panels_hist_graph_vis_lane(row->lane));
    unit cy = row_r.y + row_r.h / 2;

    double rad = row->is_current
        ? panels_st.history.graph.cur_r : panels_st.history.graph.node_r;
    struct rgba dot = row->is_current
        ? ui_st.accent.fg
        : (row->on_active_spine ? ui_st.accent.fg : ui_st.fg.muted);
    struct rgba stroke = row->is_saved ? ui_st.status.ok : rgba_nil();
    float sw = row->is_saved ? panels_st.history.graph.saved_stroke_w : 0.0f;

    render_circle(layer_fg, make_pos(cx, cy), rad, (struct render_circle_opts) {
        .center = dot,
        .edge = dot,
        .stroke = stroke,
        .stroke_width = sw,
    });

    uint32_t col_lanes = panels_hist_graph_vis_lane(g->max_lane) + 1U;
    unit text_x = panels_hist_graph_lane_x(vp, col_lanes) + ui_gap_xs;
    unit right_end = row_r.x + row_r.w - ui_gap_sm;

    if (row->has_bookmark) {
        unit icon_x = 0;
        if (ui_widget_row_right_icon_x(row_r, ui_gap_sm, text_x, ui_icon_sm, &icon_x)) {
            ui_widget_render_icon(
                    layer_fg, icon_bookmark, icon_style_filled,
                    row_r, icon_x, ui_icon_sm, ui_st.primary.bg);
            right_end = icon_x - ui_gap_xs;
        }
    }

    unit avail_w = locus_max(right_end - text_x, (unit) 0);
    if (avail_w > 0) {
        struct rgba fg = row->is_current
            ? ui_st.fg.strong
            : (row->on_active_spine ? ui_st.fg.base : ui_st.fg.muted);
        ui_widget_render_text_clipped(
                layer_fg, ui_st.font.small,
                make_rect(text_x, row_r.y, avail_w, row_r.h),
                strbuf_str(&row->label), fg);
    }
}

static void panels_hist_graph_render_rows(
        struct panels_history *hi,
        render_layer layer_row,
        render_layer layer_edge,
        render_layer layer_fg,
        struct rect vp)
{
    if (vp.w <= 0 || vp.h <= 0 || !hi->graph.rows.len) return;

    size_t first_vis = (size_t) (hi->graph.scroll.y.off / ui_row_h);
    size_t last_vis = locus_min(
            hi->graph.rows.len - 1U,
            (size_t) ((hi->graph.scroll.y.off + vp.h) / ui_row_h));

    render_clip_push(vp);

    for (size_t i = first_vis; i <= last_vis; ++i) {
        const struct panels_hist_row *row = &hi->graph.rows.v[i];
        struct rect row_r = panels_hist_graph_row_rect(&hi->graph, vp, i);
        bool hover = (i == hi->graph.hover_row);
        struct rgba rbg = row->is_current
            ? (hover ? ui_st.select.hover : ui_st.select.bg)
            : (hover ? ui_st.bg.ctrl.hover : rgba_nil());
        if (!rgba_is_nil(rbg)) {
            render_rect(layer_row, row_r, (struct render_rect_opts) {
                .fill = rbg, .radius = ui_radius_row,
            });
        }
    }

    for (int pass = 0; pass < 2; ++pass) {
        bool want_spine = (pass == 1);
        for (size_t i = 0; i < hi->graph.rows.len; ++i) {
            const struct panels_hist_row *row = &hi->graph.rows.v[i];
            if (row->on_active_spine != want_spine || row->parent.row < 0) continue;
            if (i > last_vis || (size_t) row->parent.row < first_vis) continue;
            panels_hist_graph_render_edge(layer_edge, vp, &hi->graph, i);
        }
    }

    for (size_t i = first_vis; i <= last_vis; ++i) {
        struct rect row_r = panels_hist_graph_row_rect(&hi->graph, vp, i);
        panels_hist_graph_render_row(layer_fg, vp, &hi->graph, i, row_r);
    }

    render_clip_pop();
}

static void panels_hist_graph_render(struct panels_history *hi)
{
    if (hi->ui.graph_rect.w <= 0 || hi->ui.graph_rect.h <= 0) return;
    panels_hist_graph_sync_scroll(hi);

    render_layer layer_bg = render_layer_push(4);
    render_layer layer_row = layer_bg + 1;
    render_layer layer_edge = layer_bg + 2;
    render_layer layer_fg = layer_bg + 3;

    render_rect(layer_bg, hi->ui.graph_rect, (struct render_rect_opts) {
        .fill = ui_st.bg.well,
        .stroke = ui_st.border.base,
        .stroke_width = 1.0f,
        .radius = ui_radius_ctrl,
    });

    panels_hist_graph_render_rows(
            hi, layer_row, layer_edge, layer_fg, ui_scroll_viewport(&hi->graph.scroll));

    ui_scroll_render(&hi->graph.scroll);
    render_layer_pop();
}


// -----------------------------------------------------------------------------
// interaction & elem lookup
// -----------------------------------------------------------------------------

static void panels_hist_graph_open_menu(
        struct panels_history *hi, const struct panels_hist_row *row, struct pos mp)
{
    hi->ctx_node = row->id;
    ui_menu_begin(hi->ui.panel, hi, mp);
    ui_menu_item(panels_hist_menu_jump, .text = "Jump to State", .icon = icon_redo, .disabled = row->is_current);
    ui_menu_item(panels_hist_menu_bm_add, .text = "Bookmark\xe2\x80\xa6", .icon = icon_bookmark);
    if (row->has_bookmark)
        ui_menu_item(panels_hist_menu_bm_del, .text = "Remove Bookmarks", .icon = icon_trash, .danger = true);
    ui_menu_open();
}

static hist_id panels_hist_graph_step_spine(
        const struct hist_tree *h, int dir, size_t count)
{
    hist_id id = hist_current(h);
    if (id == hist_id_nil || !count) return id;

    for (size_t i = 0; i < count; ++i) {
        struct hist_node_info info = {0};
        if (!hist_node_info(h, id, &info)) break;
        hist_id next = (dir > 0) ? info.parent : info.children.active;
        if (next == hist_id_nil) break;
        id = next;
    }
    return id;
}

static hist_id panels_hist_graph_step_branch(const struct hist_tree *h, int dir)
{
    hist_id cur = hist_current(h);
    if (cur == hist_id_nil) return hist_id_nil;

    struct hist_node_info info = {0};
    if (!hist_node_info(h, cur, &info) || info.parent == hist_id_nil)
        return hist_id_nil;

    struct hist_node_info pinfo = {0};
    if (!hist_node_info(h, info.parent, &pinfo) || pinfo.children.count <= 1U)
        return hist_id_nil;

    locus_cleanup(arr_cleanup) arr(hist_id) raw = {0};
    arr_resize(&raw, pinfo.children.count);
    size_t got = hist_children(h, info.parent, raw.v, raw.len);
    if (got <= 1U) return hist_id_nil;

    locus_cleanup(arr_cleanup) arr(hist_id) lanes = {0};
    arr_reserve(&lanes, got);
    if (pinfo.children.active != hist_id_nil)
        arr_push(&lanes, pinfo.children.active);
    for (size_t i = got; i-- > 0; ) {
        if (raw.v[i] != pinfo.children.active)
            arr_push(&lanes, raw.v[i]);
    }
    if (lanes.len <= 1U) return hist_id_nil;

    size_t ix = SIZE_MAX;
    for (size_t i = 0; i < lanes.len; ++i) {
        if (lanes.v[i] == cur) { ix = i; break; }
    }
    if (ix == SIZE_MAX) return hist_id_nil;

    size_t next = (dir > 0) ? ((ix + 1U) % lanes.len) : ((ix + lanes.len - 1U) % lanes.len);
    return lanes.v[next];
}

static void panels_hist_graph_handle_keys(struct panels_history *hi)
{
    const struct hist_tree *h = session_hist();
    if (!h || !hi->graph.rows.len || ui_overlay_blocks_panel(hi->ui.panel)) return;

    const struct ui_widget *foc = ui_focus_element();
    if (foc && ui_widget_active(foc) && (foc->text_input || foc->nav_keys))
        return;

    struct rect vp = ui_scroll_viewport(&hi->graph.scroll);
    size_t page_rows = (size_t) locus_max(vp.h / ui_row_h, (unit) 1);
    size_t n = hi->graph.rows.len;
    hist_id cur = hist_current(h);

    ev_foreach_key(ev) {
        if (ev->state == ev_state_up || (ev->mods & ui_shortcut_mod_mask)) continue;

        if (ev->c == ev_key_left || ev->c == ev_key_right) {
            hist_id target = panels_hist_graph_step_branch(h, ev->c == ev_key_right ? 1 : -1);
            if (target != hist_id_nil && target != cur) {
                ev_consume_key(ev);
                session_jump_hist(target);
                break;
            }
            continue;
        }

        hist_id target = hist_id_nil;
        switch (ev->c)
        {
        case ev_key_up:        { target = panels_hist_graph_step_spine(h, -1, 1U); break; }
        case ev_key_down:      { target = panels_hist_graph_step_spine(h,  1, 1U); break; }
        case ev_key_page_up:   { target = panels_hist_graph_step_spine(h, -1, page_rows); break; }
        case ev_key_page_down: { target = panels_hist_graph_step_spine(h,  1, page_rows); break; }
        case ev_key_home:      { target = panels_hist_graph_step_spine(h, -1, n); break; }
        case ev_key_end:       { target = panels_hist_graph_step_spine(h,  1, n); break; }
        default:               { continue; }
        }

        ev_consume_key(ev);
        if (target != hist_id_nil && target != cur) {
            session_jump_hist(target);
            break;
        }
        if (hi->graph.current_row < n) {
            ui_scroll_ensure_visible(
                    &hi->graph.scroll,
                    (unit) hi->graph.current_row * ui_row_h, ui_row_h, true);
        }
    }
}

static void panels_hist_graph_event(struct panels_history *hi)
{
    panels_hist_graph_sync_scroll(hi);
    if (ui_scroll_event(&hi->graph.scroll)) ev_consume_all_scroll();
    if (ui_capture_any()) return;

    panels_hist_graph_handle_keys(hi);

    struct rect vp = ui_scroll_viewport(&hi->graph.scroll);
    struct pos mp = ev_mouse_pos();
    hi->graph.hover_row = SIZE_MAX;

    if (!ui_overlay_blocks_panel(hi->ui.panel) && rect_contains(vp, mp)) {
        unit rel_y = mp.y - (vp.y - hi->graph.scroll.y.off);
        if (rel_y >= 0) {
            size_t row_ix = (size_t) (rel_y / ui_row_h);
            if (row_ix < hi->graph.rows.len) hi->graph.hover_row = row_ix;
        }
    }

    if (hi->graph.hover_row >= hi->graph.rows.len) return;

    ev_foreach_button(ev) {
        if (ev->state != ev_state_down) continue;
        if (ev->button == ev_button_left) {
            hist_id target = hi->graph.rows.v[hi->graph.hover_row].id;
            ev_consume_button(ev);
            ui_focus_clear(ui_focus_element());
            session_jump_hist(target);
            break;
        }
        if (ev->button == ev_button_right) {
            const struct panels_hist_row *row = &hi->graph.rows.v[hi->graph.hover_row];
            ev_consume_button(ev);
            ui_focus_clear(ui_focus_element());
            panels_hist_graph_open_menu(hi, row, mp);
            break;
        }
    }
}

static struct rect panels_hist_graph_elem(const struct panels_history *hi, struct str elem)
{
    if (str_eq(elem, str_lit("hist_graph"))) {
        return (hi->ui.graph_rect.w > 0 && hi->ui.graph_rect.h > 0)
            ? hi->ui.graph_rect
            : rect_nil();
    }

    struct rect vp = ui_scroll_viewport(&hi->graph.scroll);
    if (vp.w <= 0 || vp.h <= 0 || !hi->graph.rows.len) return rect_nil();

    if (str_starts_with(elem, str_lit("hist_row."))) {
        uint64_t idx = 0;
        if (!str_parse_u64(str_drop_head(elem, 9), &idx) || idx >= hi->graph.rows.len)
            return rect_nil();
        return rect_intersect(vp, panels_hist_graph_row_rect(&hi->graph, vp, (size_t) idx));
    }

    if (str_starts_with(elem, str_lit("hist_node."))) {
        uint64_t nid = 0;
        if (!str_parse_u64(str_drop_head(elem, 10), &nid) || !nid)
            return rect_nil();
        for (size_t i = 0; i < hi->graph.rows.len; ++i) {
            if (hi->graph.rows.v[i].id == nid)
                return rect_intersect(vp, panels_hist_graph_row_rect(&hi->graph, vp, i));
        }
        return rect_nil();
    }

    return rect_nil();
}

static void panels_hist_graph_elem_list(const struct panels_history *hi, ui_id_arr *out)
{
    if (hi->ui.graph_rect.w > 0 && hi->ui.graph_rect.h > 0)
        arr_push(out, "hist_graph");

    struct rect vp = ui_scroll_viewport(&hi->graph.scroll);
    if (vp.w <= 0 || vp.h <= 0) return;

    for (size_t i = 0; i < hi->graph.rows.len; ++i) {
        struct rect r = rect_intersect(vp, panels_hist_graph_row_rect(&hi->graph, vp, i));
        if (r.w > 0 && r.h > 0) arr_push(out, hi->graph.rows.v[i].row_id);
    }
}
