/* select.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// tabs, inspector header & sync
// -----------------------------------------------------------------------------

static struct bbox select_entity_bounds(const struct map *m, map_id id)
{
    switch (map_id_kind(id))
    {
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(m, id);
        return p ? map_path_bounds(p) : bbox_nil();
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(m, id);
        return w ? map_wall_bounds(w) : bbox_nil();
    }
    case map_kind_portal: {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        if (!ptl) return bbox_nil();
        struct map_wall host_tmp = {0};
        const struct map_wall *host = nullptr;
        (void) map_resolve_portal_host(m, ptl, &host_tmp, &host);
        return map_portal_bounds(ptl, host);
    }
    case map_kind_object: {
        const struct map_object *o = map_object_get_c(m, id);
        return o ? map_object_bounds(o) : bbox_nil();
    }
    case map_kind_text: {
        const struct map_text *t = map_text_get_c(m, id);
        return t ? map_text_bounds(t) : bbox_nil();
    }
    case map_kind_group: {
        return map_group_bounds(m, id);
    }
    case map_kind_area: {
        const struct map_area *a = map_area_get_c(m, id);
        return a ? map_area_bounds(a) : bbox_nil();
    }
    default: { return bbox_nil(); }
    }
}

static void select_sync_filters(struct select_tool *st)
{
    const struct map *m = session_map();
    if (m != st->last_map) {
        hset_clear(st->seen_nodes);
        hset_clear(st->ui.tree.open);
        st->last_map = m;
    }
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;

    for (size_t i = 0; i < 4; ++i)
        ui_button_set_checked(&st->ui.filter.kinds[i], (st->kind_mask & (1U << i)) != 0);

    editor_populate_layer_dropdown(&st->ui.filter.layer, lvl, true, false);
    if (!ui_dropdown_select(&st->ui.filter.layer, st->layer_scope)) {
        st->layer_scope = select_layer_all;
        (void) ui_dropdown_select(&st->ui.filter.layer, select_layer_all);
    }

    bool active_filter = (st->kind_mask != select_kind_all) || (st->layer_scope != select_layer_all);
    ui_widget_disabled(&st->ui.filter.reset, !active_filter);
}

static void select_sync_tabs(struct select_tool *st)
{
    size_t n = session_select_count();
    if (st->ui.tabs.list.len >= 2 && n != st->last_tab_sel_count) {
        st->last_tab_sel_count = n;
        struct strbuf *sb = &st->ui.tabs.list.v[1].str;
        if (n > 0) strbuf_setf(sb, "Inspector (%zu)", n);
        else strbuf_set_cstr(sb, "Inspector");
        st->ui.tabs.update = true;
        ui_widget_dirty(&st->ui.tabs);
    }
    bool is_obj = (ui_tabs_selected(&st->ui.tabs) == select_tab_objects);
    ui_node_visible(&st->layout, st->nodes.objects, is_obj);
    ui_node_visible(&st->layout, st->nodes.inspector, !is_obj);
    ui_layout_tree_dirty(&st->layout);
}

static void select_sync_insp_limits(
        struct select_tool *st, const map_id *ids, size_t n)
{
    enum path_limit_level worst_lim = path_limit_ok;
    enum path_limit_flags lim_flags = path_limit_flag_none;
    size_t flagged_n = 0;
    for (size_t i = 0; i < n; ++i) {
        enum map_kind k = map_id_kind(ids[i]);
        if (k != map_kind_path && k != map_kind_wall) continue;
        enum path_limit_flags f = path_limit_flag_none;
        enum path_limit_level l = editor_entity_limit(ids[i], &f);
        if (l == path_limit_ok) continue;
        flagged_n++;
        lim_flags |= f;
        if (l > worst_lim) worst_lim = l;
    }
    ui_node_visible(&st->layout, st->nodes.insp.limit, worst_lim != path_limit_ok);
    if (worst_lim == path_limit_ok) return;

    st->ui.insp.limit.s = (worst_lim == path_limit_over)
        ? &ui_st.label.error : &ui_st.label.warn;
    struct strbuf *lsb = ui_set(&st->ui.insp.limit);
    if (n == 1) {
        editor_format_limit_reason(worst_lim, lim_flags, lsb);
    }
    else {
        strbuf_setf(lsb, "%zu %s %s geometry limits",
                flagged_n, flagged_n == 1 ? "item" : "items",
                worst_lim == path_limit_over ? "over" : "near");
    }
}

static void select_sync_insp_chips(
        struct select_tool *st, bool is_mixed,
        size_t np, size_t nw, size_t nd, size_t na)
{
    ui_node_visible(&st->layout, st->nodes.insp.mixed, is_mixed);
    if (!is_mixed) return;
    strbuf_setf(ui_set(&st->ui.chips.paths), "Paths (%zu)", np);
    strbuf_setf(ui_set(&st->ui.chips.walls), "Walls (%zu)", nw);
    strbuf_setf(ui_set(&st->ui.chips.portals), "Portals (%zu)", nd);
    strbuf_setf(ui_set(&st->ui.chips.areas), "Areas (%zu)", na);
    ui_widget_visible(&st->ui.chips.paths, np > 0);
    ui_widget_visible(&st->ui.chips.walls, nw > 0);
    ui_widget_visible(&st->ui.chips.portals, nd > 0);
    ui_widget_visible(&st->ui.chips.areas, na > 0);
}

static void select_sync_inspector_header(struct select_tool *st)
{
    size_t n = session_select_count();
    if (!n) {
        ui_node_visible(&st->layout, st->nodes.insp.empty, true);
        ui_node_visible(&st->layout, st->nodes.insp.body, false);
        ui_node_visible(&st->layout, st->nodes.insp.limit, false);
        ui_node_visible(&st->layout, st->nodes.insp.mixed, false);
        return;
    }

    ui_node_visible(&st->layout, st->nodes.insp.empty, false);
    ui_node_visible(&st->layout, st->nodes.insp.body, true);

    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    const map_id *ids = session_select_ids();

    size_t np = 0, nw = 0, nd = 0, no = 0, na = 0, non_hosted = 0, unlocked_non_hosted = 0;
    map_id common_lyr = map_id_nil;
    bool mixed_lyr = false;

    for (size_t i = 0; i < n; ++i) {
        enum map_kind k = map_id_kind(ids[i]);
        if (k == map_kind_path) np++;
        else if (k == map_kind_wall) nw++;
        else if (k == map_kind_portal) nd++;
        else if (k == map_kind_object) no++;
        else if (k == map_kind_area) na++;
        if (!m || k == map_kind_area) continue;

        if (k == map_kind_portal) {
            const struct map_portal *ptl = map_portal_get_c(m, ids[i]);
            if (ptl && ptl->host.id != map_id_nil) continue;
        }
        map_id lid = map_entity_layer_id(m, ids[i]);
        if (lid) {
            non_hosted++;
            if (editor_layer_unlocked_visible(m, lid, false)) unlocked_non_hosted++;
            if (common_lyr == map_id_nil) common_lyr = lid;
            else if (common_lyr != lid) mixed_lyr = true;
        }
    }

    if (np == n) strbuf_setf(ui_set(&st->ui.insp.summary), "%zu Path%s", n, n == 1 ? "" : "s");
    else if (nw == n) strbuf_setf(ui_set(&st->ui.insp.summary), "%zu Wall%s", n, n == 1 ? "" : "s");
    else if (nd == n) strbuf_setf(ui_set(&st->ui.insp.summary), "%zu Portal%s", n, n == 1 ? "" : "s");
    else if (no == n) strbuf_setf(ui_set(&st->ui.insp.summary), "%zu Object%s", n, n == 1 ? "" : "s");
    else if (na == n) strbuf_setf(ui_set(&st->ui.insp.summary), "%zu Area%s", n, n == 1 ? "" : "s");
    else strbuf_setf(ui_set(&st->ui.insp.summary), "%zu items", n);

    bool has_unlocked = editor_any_unlocked(m, ids, n);
    ui_widget_disabled(&st->ui.insp.del, !has_unlocked);

    enum map_kind common_kind = session_select_common_kind();
    bool show_layer = (common_kind != map_kind_area);
    ui_node_visible(&st->layout, st->nodes.insp.layer, show_layer);
    editor_populate_layer_dropdown(&st->ui.insp.layer, lvl, false, true);
    ui_widget_disabled(&st->ui.insp.layer, !show_layer || unlocked_non_hosted == 0);
    (void) ui_dropdown_select(
            &st->ui.insp.layer, (non_hosted > 0 && !mixed_lyr) ? common_lyr : 0);

    select_sync_insp_limits(st, ids, n);
    select_sync_insp_chips(st, common_kind == map_kind_nil, np, nw, nd, na);
}

static void select_switch_tab(struct select_tool *st, uint64_t tab)
{
    if (ui_tabs_selected(&st->ui.tabs) == tab) return;
    if (tab != select_tab_inspector) chrome_workspace_clear_area_modes();
    ui_tabs_select(&st->ui.tabs, tab);
    select_sync_tabs(st);
    select_sync_inspector_header(st);
    if (chrome_view_exists(chrome_view_tool)) {
        struct editor_tool_panel *tl = chrome_state(chrome_view_tool);
        if (tl) editor_tool_panel_sync(tl, 0);
    }
}

static void select_tool_sync(void *ctx, uint32_t)
{
    struct select_tool *st = ctx;
    if (st->curve.mode == editor_curve_edit &&
        (session_select_count() != 1 || session_select_ids()[0] != st->curve.entity_id ||
         !editor_curve_target_unlocked(session_map(), &st->curve)))
    {
        editor_curve_clear(&st->curve);
    }
    if (chrome_workspace_area_pick() && session_select_common_kind() != map_kind_area)
        chrome_workspace_set_area_pick(false);
    if (chrome_workspace_area_bool() &&
        (session_select_count() != 1 || session_select_common_kind() != map_kind_area))
    {
        chrome_workspace_set_area_bool(false);
    }
    if (chrome_workspace_area_inspect() &&
        (session_select_count() != 1 || session_select_common_kind() != map_kind_area))
    {
        chrome_workspace_set_area_inspect(false);
    }

    select_sync_filters(st);
    select_sync_tabs(st);
    select_tree_sync(st);
    select_sync_inspector_header(st);
}

static enum session_tool select_tool_inspect_tool(const void *ctx)
{
    const struct select_tool *st = ctx;
    if (ui_tabs_selected(&st->ui.tabs) != select_tab_inspector || !session_select_count())
        return session_tool_select;

    switch (session_select_common_kind())
    {
    case map_kind_area:   { return session_tool_area; }
    case map_kind_path:   { return session_tool_path; }
    case map_kind_wall:   { return session_tool_wall; }
    case map_kind_portal: { return session_tool_portal; }
    case map_kind_object: { return session_tool_object; }
    default:              { return session_tool_select; }
    }
}


// -----------------------------------------------------------------------------
// panel events & elem lookup
// -----------------------------------------------------------------------------

static void select_narrow_to_kind(enum map_kind kind)
{
    size_t n = session_select_count();
    const map_id *ids = session_select_ids();
    locus_cleanup(arr_cleanup) map_id_arr next = {0};
    for (size_t i = 0; i < n; ++i) {
        if (map_id_kind(ids[i]) == kind) arr_push(&next, ids[i]);
    }
    session_select_set(next.v, next.len);
}

static void select_focus_search(struct select_tool *st)
{
    select_switch_tab(st, select_tab_objects);
    ui_input_focus(&st->ui.search);
    ui_input_select_all(&st->ui.search);
}

static struct rect select_tool_panel_elem(void *ctx, struct str elem)
{
    struct select_tool *st = ctx;
    if (str_eq(elem, str_lit("tab_objects")) || str_eq(elem, str_lit("select.tab_objects")))
        return ui_tabs_tab_rect(&st->ui.tabs, select_tab_objects);
    if (str_eq(elem, str_lit("tab_inspector")) || str_eq(elem, str_lit("select.tab_inspector")))
        return ui_tabs_tab_rect(&st->ui.tabs, select_tab_inspector);
    return rect_nil();
}

static void select_tool_panel_elem_list(void *ctx, ui_id_arr *out)
{
    struct select_tool *st = ctx;
    if (!rect_is_nil(ui_tabs_tab_rect(&st->ui.tabs, select_tab_objects)))
        arr_push(out, "select.tab_objects");
    if (!rect_is_nil(ui_tabs_tab_rect(&st->ui.tabs, select_tab_inspector)))
        arr_push(out, "select.tab_inspector");
}

static void select_filter_event(struct select_tool *st)
{
    for (size_t i = 0; i < 4; ++i) {
        if (!ui_button_event(&st->ui.filter.kinds[i])) continue;
        enum select_kind_bit bit = (enum select_kind_bit) (1U << i);
        if (ev_mods_has(ev_mods(), ev_mods_alt))
            st->kind_mask = (st->kind_mask == bit) ? select_kind_all : bit;
        else
            st->kind_mask ^= bit;
        select_sync_filters(st);
        select_tree_sync(st);
    }

    if (ui_button_event(&st->ui.filter.reset)) {
        st->kind_mask = select_kind_all;
        st->layer_scope = select_layer_all;
        select_sync_filters(st);
        select_tree_sync(st);
    }

    if (ui_dropdown_event(&st->ui.filter.layer)) {
        st->layer_scope = ui_dropdown_selected(&st->ui.filter.layer);
        select_sync_filters(st);
        select_tree_sync(st);
    }
}

static void select_tool_panel_event(void *ctx)
{
    struct select_tool *st = ctx;
    select_filter_event(st);

    if (ui_tabs_event(&st->ui.tabs) == ui_tabs_ev_select) {
        if (ui_tabs_selected(&st->ui.tabs) != select_tab_inspector)
            chrome_workspace_clear_area_modes();
        select_sync_tabs(st);
        select_sync_inspector_header(st);
    }

    if (ui_tabs_selected(&st->ui.tabs) == select_tab_objects) {
        select_tree_event(st);
        return;
    }

    if (ui_button_event(&st->ui.insp.del)) {
        select_delete_unlocked_sel(session_map());
        return;
    }
    if (ui_dropdown_event(&st->ui.insp.layer)) {
        const struct map *m = session_map();
        map_id lid = (map_id) ui_dropdown_selected(&st->ui.insp.layer);
        if (lid && editor_layer_unlocked_visible(m, lid, false)) {
            locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
            select_collect_unlocked_sel(m, &unlocked);
            if (unlocked.len)
                (void) session_set_entities_layer(unlocked.v, unlocked.len, lid);
        }
    }
    if (ui_button_event(&st->ui.chips.paths))   select_narrow_to_kind(map_kind_path);
    if (ui_button_event(&st->ui.chips.walls))   select_narrow_to_kind(map_kind_wall);
    if (ui_button_event(&st->ui.chips.portals)) select_narrow_to_kind(map_kind_portal);
    if (ui_button_event(&st->ui.chips.areas))   select_narrow_to_kind(map_kind_area);
}


// -----------------------------------------------------------------------------
// lifecycle, build & vtable
// -----------------------------------------------------------------------------

static void *select_tool_init(enum session_tool)
{
    struct select_tool *st = mem_alloc_t(st);
    *st = (struct select_tool) {
        .kind_mask = select_kind_all,
        .layer_scope = select_layer_all,
        .nodes = {
            .objects = ui_node_nil,
            .inspector = ui_node_nil,
            .insp = {
                .empty = ui_node_nil,
                .body = ui_node_nil,
                .layer = ui_node_nil,
                .limit = ui_node_nil,
                .mixed = ui_node_nil,
            },
        },
        .ui = {
            .filter = {
                .kinds = {
                    ui_button(.icon = icon_curve,   .toggle = true, .checked = true, .id = "filter_path",   .tooltip = "Filter Paths (Alt+Click to solo)"),
                    ui_button(.icon = icon_wall,    .toggle = true, .checked = true, .id = "filter_wall",   .tooltip = "Filter Walls (Alt+Click to solo)"),
                    ui_button(.icon = icon_door,    .toggle = true, .checked = true, .id = "filter_portal", .tooltip = "Filter Portals (Alt+Click to solo)"),
                    ui_button(.icon = icon_polygon, .toggle = true, .checked = true, .id = "filter_area",   .tooltip = "Filter Areas (Alt+Click to solo)"),
                },
                .reset = ui_button(.text = "Reset", .variant = ui_btn_ghost, .id = "filter_reset"),
                .layer = ui_dropdown(.id = "filter_layer"),
            },
            .tabs = ui_tabs(.id = "tabs"),
            .insp = {
                .empty = ui_label(.text = "Click an item on the canvas or pick from Items.", .variant = ui_label_muted, .id = "insp_empty"),
                .summary = ui_label(.str = ui_str_buf_new(32), .variant = ui_label_bold, .id = "insp_summary"),
                .limit = ui_label(.str = ui_str_buf_new(48), .icon = icon_warn, .variant = ui_label_warn, .id = "insp_limit"),
                .layer = ui_dropdown(.placeholder = "Mixed layers...", .id = "insp_layer"),
                .del = ui_button(.icon = icon_trash, .variant = ui_btn_danger, .id = "insp_delete", .tooltip = "Delete selection (Delete)"),
            },
            .chips = {
                .paths   = ui_button(.str = ui_str_buf_new(24), .icon = icon_curve,   .id = "chip_paths"),
                .walls   = ui_button(.str = ui_str_buf_new(24), .icon = icon_wall,    .id = "chip_walls"),
                .portals = ui_button(.str = ui_str_buf_new(24), .icon = icon_door,    .id = "chip_portals"),
                .areas   = ui_button(.str = ui_str_buf_new(24), .icon = icon_polygon, .id = "chip_areas"),
            },
        },
    };
    strbuf_set_cstr(ui_tabs_add(&st->ui.tabs, select_tab_objects), "Items");
    strbuf_set_cstr(ui_tabs_add(&st->ui.tabs, select_tab_inspector), "Inspector");
    ui_tabs_select(&st->ui.tabs, select_tab_objects);
    st->ui.search = ui_input(.placeholder = "Search items...", .id = "search", .tooltip = "Search items (Ctrl+F)");
    st->ui.sel.all = ui_button(.text = "Select All", .id = "select_all");
    st->ui.sel.clear = ui_button(.text = "Clear", .id = "select_clear");
    st->ui.count_lbl = ui_label(.str = ui_str_buf_new(48), .variant = ui_label_caption, .id = "objects_count");
    st->ui.tree = ui_tree(.multi_select = true, .id = "select_tree");

    ui_layout_tree_init(&st->layout, nullptr);
    ui_layout_build_tree(&st->layout) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm) {
            ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                for (size_t i = 0; i < 4; ++i) ui_item(&st->ui.filter.kinds[i]);
                ui_spacer();
                ui_item(&st->ui.filter.reset);
            }
            ui_form(44, .gap_y = ui_gap_xs) { ui_field("Layer", &st->ui.filter.layer); }
            ui_item(&st->ui.tabs, .w = ui_grow(1));

            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm, .handle = &st->nodes.objects) {
                ui_item(&st->ui.search, .w = ui_grow(1));
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&st->ui.sel.all);
                    ui_item(&st->ui.sel.clear);
                    ui_spacer();
                    ui_item(&st->ui.count_lbl);
                }
                ui_item(&st->ui.tree, .w = ui_grow(1), .h = ui_grow(1));
            }

            ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .hidden = true, .handle = &st->nodes.inspector) {
                ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .handle = &st->nodes.insp.empty) {
                    ui_item(&st->ui.insp.empty, .w = ui_grow(1));
                }
                ui_col(.w = ui_grow(1), .gap = ui_gap_sm, .hidden = true, .handle = &st->nodes.insp.body) {
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        ui_item(&st->ui.insp.summary);
                        ui_spacer();
                        ui_item(&st->ui.insp.del);
                    }
                    ui_form(44, .gap_y = ui_gap_xs, .handle = &st->nodes.insp.layer) {
                        ui_field("Layer", &st->ui.insp.layer);
                    }
                    ui_row(.w = ui_grow(1), .hidden = true, .handle = &st->nodes.insp.limit) {
                        ui_item(&st->ui.insp.limit, .w = ui_grow(1));
                    }
                    ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true, .handle = &st->nodes.insp.mixed) {
                        ui_text("Narrow selection", .variant = ui_label_caption);
                        ui_item(&st->ui.chips.paths,   .w = ui_grow(1));
                        ui_item(&st->ui.chips.walls,   .w = ui_grow(1));
                        ui_item(&st->ui.chips.portals, .w = ui_grow(1));
                        ui_item(&st->ui.chips.areas,   .w = ui_grow(1));
                    }
                    ui_rule();
                }
            }
        }
    }
    return st;
}

static void select_tool_free(void *ctx)
{
    struct select_tool *st = ctx;
    if (!st) return;
    editor_curve_edit_free(&st->curve);
    hset_free(st->seen_nodes);
    st->seen_nodes = nullptr;
    strbuf_free(&st->search_last);
    ui_layout_free_widgets(&st->layout);
    ui_layout_tree_free(&st->layout);
    mem_free(st);
}

static struct ui_layout_tree *select_tool_layout(void *ctx)
{
    return &((struct select_tool *) ctx)->layout;
}

static void select_tool_cancel_drag(void *ctx)
{
    struct select_tool *st = ctx;
    select_cancel_local_drag(st);
    editor_area_bool_cancel_drag();
}

static void select_tool_exit(void *ctx)
{
    struct select_tool *st = ctx;
    editor_curve_clear(&st->curve);
    select_tool_cancel_drag(st);
    chrome_workspace_clear_area_modes();
}

const struct editor_tool_ops editor_select_tool_ops = {
    .topics = session_topic_levels
        | session_topic_layers
        | session_topic_entities
        | session_topic_selection
        | session_topic_assets,
    .init            = select_tool_init,
    .free            = select_tool_free,
    .exit            = select_tool_exit,
    .layout          = select_tool_layout,
    .sync            = select_tool_sync,
    .panel = {
        .event     = select_tool_panel_event,
        .elem      = select_tool_panel_elem,
        .elem_list = select_tool_panel_elem_list,
    },
    .canvas = {
        .event     = select_tool_canvas_event,
        .render    = select_tool_canvas_render,
    },
    .cancel_drag     = select_tool_cancel_drag,
    .inspect_tool    = select_tool_inspect_tool,
};
