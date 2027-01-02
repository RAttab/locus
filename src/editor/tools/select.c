/* select.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// tabs, inspector header & sync
// -----------------------------------------------------------------------------

static bool select_leaf_reorderable(const struct map *m, map_id id)
{
    enum map_kind k = map_id_kind(id);
    if (k == map_kind_light) return false;
    if (k == map_kind_portal) {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        if (!ptl || ptl->host.id != map_id_nil) return false;
    }
    return editor_entity_unlocked(m, id);
}

static bool select_has_reorderable_sel(
        const struct map *m, const map_id *ids, size_t n)
{
    if (!m || !ids || !n) return false;
    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};

    for (size_t i = 0; i < n; ++i) {
        enum map_kind k = map_id_kind(ids[i]);
        if (k == map_kind_area || k == map_kind_light) continue;
        if (k == map_kind_group) {
            map_group_collect_leaves(m, ids[i], &leaves);
            for (size_t j = 0; j < leaves.len; ++j) {
                if (select_leaf_reorderable(m, leaves.v[j])) return true;
            }
            continue;
        }
        if (select_leaf_reorderable(m, ids[i])) return true;
    }
    return false;
}

static void select_prune_group_stack(struct select_tool *st, const struct map *m)
{
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    map_id cur_lvl = lvl ? lvl->id : map_id_nil;
    if (m != st->last_map || cur_lvl != st->last_level) {
        arr_clear(&st->group_stack);
        st->last_level = cur_lvl;
    }
    else if (m) {
        for (size_t i = 0; i < st->group_stack.len; ++i) {
            map_id gid = st->group_stack.v[i];
            if (!map_group_get_c(m, gid) || map_entity_level_id(m, gid) != cur_lvl ||
                (i > 0 && map_entity_group_id(m, gid) != st->group_stack.v[i - 1U]))
            {
                st->group_stack.len = i;
                break;
            }
        }
    }
    if (session_tool() == session_tool_select)
        chrome_workspace_set_group_edit(st->group_stack.len > 0);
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

    for (size_t i = 0; i < array_len(st->ui.filter.kinds); ++i)
        ui_button_set_checked(&st->ui.filter.kinds[i], (st->kind_mask & (1U << i)) != 0);

    editor_populate_layer_dropdown(&st->ui.filter.layer, lvl, true, false);
    if (!ui_dropdown_select(&st->ui.filter.layer, st->layer_scope)) {
        st->layer_scope = select_layer_all;
        (void) ui_dropdown_select(&st->ui.filter.layer, select_layer_all);
    }

    bool active_filter = (st->kind_mask != select_kind_all) || (st->layer_scope != select_layer_all);
    ui_section_set_active(&st->ui.filter.sec, active_filter);
    ui_widget_disabled(&st->ui.filter.reset, !active_filter);
}

static void select_sync_tabs(struct select_tool *st)
{
    size_t n = session_select_count();
    if (st->ui.tabs.list.len >= 2 && n != st->last_tab.sel_count) {
        st->last_tab.sel_count = n;
        struct strbuf *sb = &st->ui.tabs.list.v[1].str;
        if (n > 0) strbuf_setf(sb, "Inspector (%zu)", n);
        else strbuf_set_cstr(sb, "Inspector");
        st->ui.tabs.update = true;
        ui_widget_dirty(&st->ui.tabs);
    }
    bool is_obj = (ui_tabs_selected(&st->ui.tabs) == select_tab_objects);
    if (is_obj != st->last_tab.is_obj) {
        ui_node_visible(&st->layout, st->nodes.objects, is_obj);
        ui_node_visible(&st->layout, st->nodes.inspector, !is_obj);
        ui_layout_tree_dirty(&st->layout);
        st->last_tab.is_obj = is_obj;
    }
    if (is_obj && st->tree_cache.dirty)
        select_tree_sync(st);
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

struct select_kind_counts
{
    size_t paths, walls, portals, areas, objects, groups, texts, lights, brushes;
};

static void select_sync_insp_chips(
        struct select_tool *st, bool is_mixed, struct select_kind_counts c)
{
    ui_node_visible(&st->layout, st->nodes.insp.mixed, is_mixed);
    if (!is_mixed) return;

    strbuf_setf(ui_set(&st->ui.chips.paths),   "Paths (%zu)",   c.paths);
    strbuf_setf(ui_set(&st->ui.chips.walls),   "Walls (%zu)",   c.walls);
    strbuf_setf(ui_set(&st->ui.chips.portals), "Portals (%zu)", c.portals);
    strbuf_setf(ui_set(&st->ui.chips.areas),   "Areas (%zu)",   c.areas);
    strbuf_setf(ui_set(&st->ui.chips.objects), "Objects (%zu)", c.objects);
    strbuf_setf(ui_set(&st->ui.chips.groups),  "Groups (%zu)",  c.groups);
    strbuf_setf(ui_set(&st->ui.chips.texts),   "Texts (%zu)",   c.texts);
    strbuf_setf(ui_set(&st->ui.chips.lights),  "Lights (%zu)",  c.lights);
    strbuf_setf(ui_set(&st->ui.chips.brushes), "Brushes (%zu)", c.brushes);

    ui_widget_visible(&st->ui.chips.paths,   c.paths > 0);
    ui_widget_visible(&st->ui.chips.walls,   c.walls > 0);
    ui_widget_visible(&st->ui.chips.portals, c.portals > 0);
    ui_widget_visible(&st->ui.chips.areas,   c.areas > 0);
    ui_widget_visible(&st->ui.chips.objects, c.objects > 0);
    ui_widget_visible(&st->ui.chips.groups,  c.groups > 0);
    ui_widget_visible(&st->ui.chips.texts,   c.texts > 0);
    ui_widget_visible(&st->ui.chips.lights,  c.lights > 0);
    ui_widget_visible(&st->ui.chips.brushes, c.brushes > 0);
}

static void select_sync_group_inspector(
        struct select_tool *st, const struct map *m,
        enum map_kind common_kind, const map_id *ids, size_t n)
{
    bool show = (common_kind == map_kind_group);
    ui_node_visible(&st->layout, st->nodes.insp.group.root, show);
    if (!show) {
        st->foc_group_name = map_id_nil;
        return;
    }

    bool single = (n == 1);
    ui_node_visible(&st->layout, st->nodes.insp.group.name, single);
    ui_node_visible(&st->layout, st->nodes.insp.group.save, single);

    const struct map_group *g = single ? map_group_get_c(m, ids[0]) : nullptr;
    if (single && g) {
        if (ui_focus_element() == &st->ui.group.name.w) {
            if (!st->foc_group_name) st->foc_group_name = g->id;
        }
        else {
            st->foc_group_name = map_id_nil;
            (void) ui_input_sync(&st->ui.group.name, strbuf_str(&g->name));
        }
        bool unlocked = editor_entity_unlocked(m, g->id);
        ui_widget_disabled(&st->ui.group.name, !unlocked);
        ui_widget_disabled(&st->ui.group.save_prefab, g->members.len == 0);
    }
    else {
        st->foc_group_name = map_id_nil;
    }

    locus_cleanup(htable_free) struct htable seen_leaves = {0};
    locus_cleanup(htable_free) struct htable seen_layers = {0};
    locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
    size_t item_cnt = 0, layer_cnt = 0;

    for (size_t i = 0; i < n; ++i) {
        map_group_collect_leaves(m, ids[i], &leaves);
        for (size_t j = 0; j < leaves.len; ++j) {
            map_id lid = leaves.v[j];
            if (htable_put(&seen_leaves, lid, 1).ok) item_cnt++;
            map_id lyr_id = map_entity_layer_id(m, lid);
            if (lyr_id && htable_put(&seen_layers, lyr_id, 1).ok) layer_cnt++;
        }
    }

    strbuf_setf(ui_set(&st->ui.group.members), "%zu %s across %zu %s",
            item_cnt, item_cnt == 1 ? "item" : "items",
            layer_cnt, layer_cnt == 1 ? "layer" : "layers");
    ui_widget_disabled(&st->ui.group.ungroup, !editor_any_unlocked(m, ids, n));
}

static void select_format_summary(
        struct strbuf *sb, size_t n, struct select_kind_counts c)
{
    if (c.paths == n)        strbuf_setf(sb, "%zu Path%s",   n, n == 1 ? "" : "s");
    else if (c.walls == n)   strbuf_setf(sb, "%zu Wall%s",   n, n == 1 ? "" : "s");
    else if (c.portals == n) strbuf_setf(sb, "%zu Portal%s", n, n == 1 ? "" : "s");
    else if (c.objects == n) strbuf_setf(sb, "%zu Object%s", n, n == 1 ? "" : "s");
    else if (c.groups == n)  strbuf_setf(sb, "%zu Group%s",  n, n == 1 ? "" : "s");
    else if (c.texts == n)   strbuf_setf(sb, "%zu Text%s",   n, n == 1 ? "" : "s");
    else if (c.areas == n)   strbuf_setf(sb, "%zu Area%s",   n, n == 1 ? "" : "s");
    else if (c.lights == n)  strbuf_setf(sb, "%zu Light%s",  n, n == 1 ? "" : "s");
    else if (c.brushes == n) strbuf_setf(sb, "%zu Brush%s",  n, n == 1 ? "" : "es");
    else                     strbuf_setf(sb, "%zu items", n);
}

static void select_sync_inspector_header(struct select_tool *st)
{
    size_t n = session_select_count();
    if (!n) {
        ui_node_visible(&st->layout, st->nodes.insp.empty, true);
        ui_node_visible(&st->layout, st->nodes.insp.body, false);
        ui_node_visible(&st->layout, st->nodes.insp.limit, false);
        ui_node_visible(&st->layout, st->nodes.insp.mixed, false);
        ui_node_visible(&st->layout, st->nodes.insp.group.root, false);
        return;
    }

    ui_node_visible(&st->layout, st->nodes.insp.empty, false);
    ui_node_visible(&st->layout, st->nodes.insp.body, true);

    const struct map *m = session_map();
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    const map_id *ids = session_select_ids();

    struct select_kind_counts c = {0};
    size_t non_hosted = 0, unlocked_non_hosted = 0;
    map_id common_lyr = map_id_nil;
    bool mixed_lyr = false;

    for (size_t i = 0; i < n; ++i) {
        enum map_kind k = map_id_kind(ids[i]);
        if (k == map_kind_path) c.paths++;
        else if (k == map_kind_wall) c.walls++;
        else if (k == map_kind_portal) c.portals++;
        else if (k == map_kind_object) c.objects++;
        else if (k == map_kind_group) c.groups++;
        else if (k == map_kind_text) c.texts++;
        else if (k == map_kind_area) c.areas++;
        else if (k == map_kind_light) c.lights++;
        else if (k == map_kind_brush) c.brushes++;
        if (!m || k == map_kind_area || k == map_kind_group || k == map_kind_light) continue;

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

    select_format_summary(ui_set(&st->ui.insp.summary), n, c);
    ui_widget_disabled(&st->ui.insp.del, !editor_any_unlocked(m, ids, n));

    enum map_kind common_kind = session_select_common_kind();
    bool show_layer = (common_kind != map_kind_area &&
                       common_kind != map_kind_group &&
                       common_kind != map_kind_light);
    ui_node_visible(&st->layout, st->nodes.insp.layer, show_layer);
    editor_populate_layer_dropdown(&st->ui.insp.layer, lvl, false, true);
    ui_widget_disabled(&st->ui.insp.layer, !show_layer || unlocked_non_hosted == 0);
    (void) ui_dropdown_select(
            &st->ui.insp.layer, (non_hosted > 0 && !mixed_lyr) ? common_lyr : 0);

    bool show_zorder = select_has_reorderable_sel(m, ids, n);
    ui_node_visible(&st->layout, st->nodes.insp.zorder, show_zorder);

    select_sync_insp_limits(st, ids, n);
    select_sync_insp_chips(st, common_kind == map_kind_nil, c);
    select_sync_group_inspector(st, m, common_kind, ids, n);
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
    const struct map *m = session_map();
    select_prune_group_stack(st, m);

    if (st->curve.mode == editor_curve_edit &&
        (session_select_count() != 1 || session_select_ids()[0] != st->curve.entity_id ||
         !editor_curve_target_unlocked(m, &st->curve)))
        editor_curve_clear(&st->curve);

    if (editor_text_editing() &&
        (session_select_count() != 1 || session_select_ids()[0] != editor_text_edit_entity() ||
         ui_tabs_selected(&st->ui.tabs) != select_tab_inspector))
        editor_text_edit_commit();

    if (chrome_workspace_area_pick() && session_select_common_kind() != map_kind_area)
        chrome_workspace_set_area_pick(false);
    if (chrome_workspace_area_bool() &&
        (session_select_count() != 1 || session_select_common_kind() != map_kind_area))
        chrome_workspace_set_area_bool(false);
    if (chrome_workspace_area_inspect() &&
        (session_select_count() != 1 || session_select_common_kind() != map_kind_area))
        chrome_workspace_set_area_inspect(false);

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
    case map_kind_brush:  { return session_tool_brush; }
    case map_kind_path:   { return session_tool_path; }
    case map_kind_wall:   { return session_tool_wall; }
    case map_kind_portal: { return session_tool_portal; }
    case map_kind_object: { return session_tool_object; }
    case map_kind_text:   { return session_tool_text; }
    case map_kind_light:  { return session_tool_light; }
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
    if (ui_modal_is_open(&st->prefab_modal.modal))
        return ui_modal_elem(&st->prefab_modal.modal, elem);
    return rect_nil();
}

static void select_tool_panel_elem_list(void *ctx, ui_id_arr *out)
{
    struct select_tool *st = ctx;
    if (!rect_is_nil(ui_tabs_tab_rect(&st->ui.tabs, select_tab_objects)))
        arr_push(out, "select.tab_objects");
    if (!rect_is_nil(ui_tabs_tab_rect(&st->ui.tabs, select_tab_inspector)))
        arr_push(out, "select.tab_inspector");
    if (ui_modal_is_open(&st->prefab_modal.modal))
        ui_modal_list_ids(&st->prefab_modal.modal, out);
}

static void select_filter_event(struct select_tool *st)
{
    for (size_t i = 0; i < array_len(st->ui.filter.kinds); ++i) {
        if (!ui_button_event(&st->ui.filter.kinds[i])) continue;
        enum select_kind_bit bit = (enum select_kind_bit) (1U << i);
        if (ev_mods_has(ev_mods(), ev_mods_shift) || ev_mods_has(ev_mods(), ev_mods_alt))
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

static void select_group_inspector_event(struct select_tool *st, const struct map *m)
{
    if (session_select_common_kind() != map_kind_group || !session_select_count())
        return;

    const map_id *ids = session_select_ids();
    size_t n = session_select_count();

    if (n == 1) {
        const struct map_group *g = map_group_get_c(m, ids[0]);
        if (g) {
            if (ui_focus_element() == &st->ui.group.name.w && !st->foc_group_name)
                st->foc_group_name = g->id;
            enum ui_input_ev nev = ui_input_poll(&st->ui.group.name);
            if (nev & (ui_input_ev_submitted | ui_input_ev_blurred)) {
                map_id target = st->foc_group_name ? st->foc_group_name : g->id;
                if (editor_entity_unlocked(m, target))
                    (void) session_rename_group(target, ui_input_str(&st->ui.group.name));
                st->foc_group_name = map_id_nil;
            }
            else if (nev & ui_input_ev_cancelled) {
                (void) ui_input_sync(&st->ui.group.name, strbuf_str(&g->name));
                st->foc_group_name = map_id_nil;
            }
        }
        if (ui_button_event(&st->ui.group.save_prefab)) {
            editor_prefab_modal_open(&st->prefab_modal, m, ids[0]);
            return;
        }
    }

    if (ui_button_event(&st->ui.group.ungroup))
        (void) session_ungroup_selection();
}

static void select_tool_panel_event(void *ctx)
{
    struct select_tool *st = ctx;
    select_filter_event(st);

    if (ui_tabs_event(&st->ui.tabs) == ui_tabs_ev_select) {
        if (ui_tabs_selected(&st->ui.tabs) != select_tab_inspector) {
            chrome_workspace_clear_area_modes();
            editor_text_edit_commit();
        }
        select_sync_tabs(st);
        select_sync_inspector_header(st);
    }

    if (ui_tabs_selected(&st->ui.tabs) == select_tab_objects) {
        select_tree_event(st);
        return;
    }

    const struct map *m = session_map();
    if (ui_button_event(&st->ui.insp.del)) { select_delete_unlocked_sel(m); return; }

    if (ui_dropdown_event(&st->ui.insp.layer)) {
        map_id lid = (map_id) ui_dropdown_selected(&st->ui.insp.layer);
        if (lid && editor_layer_unlocked_visible(m, lid, false)) {
            locus_cleanup(arr_cleanup) map_id_arr unlocked = {0};
            select_collect_unlocked_sel(m, &unlocked);
            if (unlocked.len) (void) session_set_entities_layer(unlocked.v, unlocked.len, lid);
        }
    }

    const map_id *ids = session_select_ids();
    size_t n = session_select_count();
    if (ui_button_event(&st->ui.insp.zorder.back))
        (void) session_reorder_entities(ids, n, map_zorder_back);
    if (ui_button_event(&st->ui.insp.zorder.backward))
        (void) session_reorder_entities(ids, n, map_zorder_backward);
    if (ui_button_event(&st->ui.insp.zorder.forward))
        (void) session_reorder_entities(ids, n, map_zorder_forward);
    if (ui_button_event(&st->ui.insp.zorder.front))
        (void) session_reorder_entities(ids, n, map_zorder_front);

    if (ui_button_event(&st->ui.chips.paths))   select_narrow_to_kind(map_kind_path);
    if (ui_button_event(&st->ui.chips.walls))   select_narrow_to_kind(map_kind_wall);
    if (ui_button_event(&st->ui.chips.portals)) select_narrow_to_kind(map_kind_portal);
    if (ui_button_event(&st->ui.chips.areas))   select_narrow_to_kind(map_kind_area);
    if (ui_button_event(&st->ui.chips.objects)) select_narrow_to_kind(map_kind_object);
    if (ui_button_event(&st->ui.chips.groups))  select_narrow_to_kind(map_kind_group);
    if (ui_button_event(&st->ui.chips.texts))   select_narrow_to_kind(map_kind_text);
    if (ui_button_event(&st->ui.chips.lights))  select_narrow_to_kind(map_kind_light);
    if (ui_button_event(&st->ui.chips.brushes)) select_narrow_to_kind(map_kind_brush);

    select_group_inspector_event(st, m);
}


// -----------------------------------------------------------------------------
// lifecycle, build & vtable
// -----------------------------------------------------------------------------

static void select_tool_init_widgets(struct select_tool *st)
{
    st->ui.filter = (typeof(st->ui.filter)) {
        .sec = ui_section_w(.text = "Filters", .open = true, .id = "filter_sec",
                .tooltip = "Show/hide selection filters"),
        .kinds = {
            ui_button(.icon = icon_curve,   .toggle = true, .checked = true, .id = "filter_path",   .tooltip = "Filter Paths (Shift+Click to solo)"),
            ui_button(.icon = icon_wall,    .toggle = true, .checked = true, .id = "filter_wall",   .tooltip = "Filter Walls (Shift+Click to solo)"),
            ui_button(.icon = icon_door,    .toggle = true, .checked = true, .id = "filter_portal", .tooltip = "Filter Portals (Shift+Click to solo)"),
            ui_button(.icon = icon_polygon, .toggle = true, .checked = true, .id = "filter_area",   .tooltip = "Filter Areas (Shift+Click to solo)"),
            ui_button(.icon = icon_stamp,   .toggle = true, .checked = true, .id = "filter_object", .tooltip = "Filter Objects (Shift+Click to solo)"),
            ui_button(.icon = icon_folder,  .toggle = true, .checked = true, .id = "filter_group",  .tooltip = "Filter Groups (Shift+Click to solo)"),
            ui_button(.icon = icon_text,    .toggle = true, .checked = true, .id = "filter_text",   .tooltip = "Filter Texts (Shift+Click to solo)"),
            ui_button(.icon = icon_light,   .toggle = true, .checked = true, .id = "filter_light",  .tooltip = "Filter Lights (Shift+Click to solo)"),
            ui_button(.icon = icon_paint,   .toggle = true, .checked = true, .id = "filter_brush",  .tooltip = "Filter Brushes (Shift+Click to solo)"),
        },
        .reset = ui_button(.text = "Reset", .variant = ui_btn_ghost, .id = "filter_reset",
                .tooltip = "Reset selection filters"),
        .layer = ui_dropdown(.id = "filter_layer"),
    };
    st->ui.tabs = ui_tabs(.id = "tabs");
    strbuf_set_cstr(ui_tabs_add(&st->ui.tabs, select_tab_objects), "Items");
    strbuf_set_cstr(ui_tabs_add(&st->ui.tabs, select_tab_inspector), "Inspector");
    ui_tabs_select(&st->ui.tabs, select_tab_objects);

    st->ui.search = ui_input(.placeholder = "Search items...", .id = "search", .tooltip = "Search items (Ctrl+F)");
    st->ui.sel.all = ui_button(.text = "Select All", .id = "select_all");
    st->ui.sel.clear = ui_button(.text = "Clear", .id = "select_clear");
    st->ui.count_lbl = ui_label(.str = ui_str_buf_new(48), .variant = ui_label_caption, .id = "objects_count");
    st->ui.tree = ui_tree(.multi_select = true, .draggable = true, .id = "select_tree");

    st->ui.insp = (typeof(st->ui.insp)) {
        .empty   = ui_label(.text = "Click an item on the canvas or pick from Items.", .variant = ui_label_muted, .id = "insp_empty"),
        .summary = ui_label(.str = ui_str_buf_new(32), .variant = ui_label_bold, .id = "insp_summary"),
        .limit   = ui_label(.str = ui_str_buf_new(48), .icon = icon_warn, .variant = ui_label_warn, .id = "insp_limit"),
        .layer   = ui_dropdown(.placeholder = "Mixed layers...", .id = "insp_layer"),
        .del     = ui_button(.icon = icon_trash, .variant = ui_btn_danger, .id = "insp_delete", .tooltip = "Delete selection (Delete)"),
        .zorder  = {
            .back     = ui_button(.icon = icon_stack_back,     .id = "z_back",     .tooltip = "Send to Back (Ctrl+[)"),
            .backward = ui_button(.icon = icon_stack_backward, .id = "z_backward", .tooltip = "Send Backward ([)"),
            .forward  = ui_button(.icon = icon_stack_forward,  .id = "z_forward",  .tooltip = "Bring Forward (])"),
            .front    = ui_button(.icon = icon_stack_front,    .id = "z_front",    .tooltip = "Bring to Front (Ctrl+])"),
        },
    };
    st->ui.group = (typeof(st->ui.group)) {
        .name        = ui_input(.placeholder = "Group name", .max_len = map_name_max, .id = "group_name"),
        .members     = ui_label(.str = ui_str_buf_new(48), .variant = ui_label_caption, .id = "group_members"),
        .ungroup     = ui_button(.text = "Ungroup", .icon = icon_folder_open, .id = "group_ungroup", .tooltip = "Ungroup Selection (Ctrl+Shift+G)"),
        .save_prefab = ui_button(.text = "Save as Prefab...", .icon = icon_assets, .id = "group_save_prefab"),
    };
    st->ui.chips = (typeof(st->ui.chips)) {
        .paths   = ui_button(.str = ui_str_buf_new(24), .icon = icon_curve,   .id = "chip_paths"),
        .walls   = ui_button(.str = ui_str_buf_new(24), .icon = icon_wall,    .id = "chip_walls"),
        .portals = ui_button(.str = ui_str_buf_new(24), .icon = icon_door,    .id = "chip_portals"),
        .areas   = ui_button(.str = ui_str_buf_new(24), .icon = icon_polygon, .id = "chip_areas"),
        .objects = ui_button(.str = ui_str_buf_new(24), .icon = icon_stamp,   .id = "chip_objects"),
        .groups  = ui_button(.str = ui_str_buf_new(24), .icon = icon_folder,  .id = "chip_groups"),
        .texts   = ui_button(.str = ui_str_buf_new(24), .icon = icon_text,    .id = "chip_texts"),
        .lights  = ui_button(.str = ui_str_buf_new(24), .icon = icon_light,   .id = "chip_lights"),
        .brushes = ui_button(.str = ui_str_buf_new(24), .icon = icon_paint,   .id = "chip_brushes"),
    };
}

static void select_tool_build_layout(struct select_tool *st)
{
    ui_layout_tree_init(&st->layout, nullptr);
    ui_layout_build_tree(&st->layout) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm) {
            ui_col(.w = ui_grow(1), .gap = ui_gap_sm) {
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&st->ui.filter.sec, .w = ui_grow(1));
                    ui_item(&st->ui.filter.reset);
                }
                ui_col(.w = ui_grow(1), .gap = ui_gap_md, .handle = &st->ui.filter.sec.content) {
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                        for (size_t i = 0; i < array_len(st->ui.filter.kinds); ++i)
                            ui_item(&st->ui.filter.kinds[i], .w = ui_grow(1));
                    }
                    ui_form(44, .gap_y = ui_gap_xs) { ui_field("Layer", &st->ui.filter.layer); }
                }
            }
            ui_rule(.pad = ui_gap_md);
            ui_item(&st->ui.tabs, .w = ui_grow(1));

            ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm, .handle = &st->nodes.objects) {
                ui_item(&st->ui.search, .w = ui_grow(1));
                ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
                    ui_item(&st->ui.sel.all, .w = ui_grow(1));
                    ui_item(&st->ui.sel.clear, .w = ui_grow(1));
                }
                ui_item(&st->ui.count_lbl, .w = ui_grow(1));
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
                    ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center,
                           .hidden = true, .handle = &st->nodes.insp.zorder)
                    {
                        ui_text("Order", .variant = ui_label_small);
                        ui_spacer();
                        ui_item(&st->ui.insp.zorder.back);
                        ui_item(&st->ui.insp.zorder.backward);
                        ui_item(&st->ui.insp.zorder.forward);
                        ui_item(&st->ui.insp.zorder.front);
                    }
                    ui_row(.w = ui_grow(1), .hidden = true, .handle = &st->nodes.insp.limit) {
                        ui_item(&st->ui.insp.limit, .w = ui_grow(1));
                    }
                    ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true, .handle = &st->nodes.insp.group.root) {
                        ui_form(44, .gap_y = ui_gap_xs, .handle = &st->nodes.insp.group.name) {
                            ui_field("Name", &st->ui.group.name, .w = ui_grow(1));
                        }
                        ui_item(&st->ui.group.members, .w = ui_grow(1));
                        ui_item(&st->ui.group.ungroup, .w = ui_grow(1));
                        ui_col(.w = ui_grow(1), .handle = &st->nodes.insp.group.save) {
                            ui_item(&st->ui.group.save_prefab, .w = ui_grow(1));
                        }
                    }
                    ui_col(.w = ui_grow(1), .gap = ui_gap_xs, .hidden = true, .handle = &st->nodes.insp.mixed) {
                        ui_text("Narrow selection", .variant = ui_label_caption);
                        ui_item(&st->ui.chips.paths,   .w = ui_grow(1));
                        ui_item(&st->ui.chips.walls,   .w = ui_grow(1));
                        ui_item(&st->ui.chips.portals, .w = ui_grow(1));
                        ui_item(&st->ui.chips.areas,   .w = ui_grow(1));
                        ui_item(&st->ui.chips.objects, .w = ui_grow(1));
                        ui_item(&st->ui.chips.groups,  .w = ui_grow(1));
                        ui_item(&st->ui.chips.texts,   .w = ui_grow(1));
                        ui_item(&st->ui.chips.lights,  .w = ui_grow(1));
                        ui_item(&st->ui.chips.brushes, .w = ui_grow(1));
                    }
                    ui_rule();
                }
            }
        }
    }
}

static void *select_tool_init(enum session_tool)
{
    struct select_tool *st = mem_alloc_t(st);
    *st = (struct select_tool) {
        .kind_mask = select_kind_all,
        .layer_scope = select_layer_all,
        .last_tab = { .is_obj = true },
        .nodes = {
            .objects = ui_node_nil,
            .inspector = ui_node_nil,
            .insp = {
                .empty = ui_node_nil,
                .body = ui_node_nil,
                .layer = ui_node_nil,
                .zorder = ui_node_nil,
                .group = { .root = ui_node_nil, .name = ui_node_nil, .save = ui_node_nil },
                .limit = ui_node_nil,
                .mixed = ui_node_nil,
            },
        },
    };
    editor_prefab_modal_init(&st->prefab_modal);
    select_tool_init_widgets(st);
    select_tool_build_layout(st);
    return st;
}

static void select_tool_free(void *ctx)
{
    struct select_tool *st = ctx;
    if (!st) return;
    editor_prefab_modal_free(&st->prefab_modal);
    editor_curve_edit_free(&st->curve);
    arr_free(&st->group_stack);
    hset_free(st->seen_nodes);
    st->seen_nodes = nullptr;
    strbuf_free(&st->search_last);
    strbuf_free(&st->tree_cache.search);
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
    bool was_dragging = select_tool_is_dragging(st);
    select_cancel_local_drag(st);
    editor_area_bool_cancel_drag();
    if (was_dragging && !select_tool_is_dragging(st))
        select_tree_sync(st);
}

static bool select_tool_is_dragging(const void *ctx)
{
    const struct select_tool *st = ctx;
    return st->drag.kind == select_drag_move ||
           st->drag.kind == select_drag_portal ||
           select_gizmo_dragging(st) ||
           st->curve.drag.active ||
           st->curve.draw.pulling ||
           editor_area_bool_is_dragging();
}

static void select_tool_exit(void *ctx)
{
    struct select_tool *st = ctx;
    ui_modal_close(&st->prefab_modal.modal);
    editor_curve_clear(&st->curve);
    select_tool_cancel_drag(st);
    select_set_group_stack_len(st, 0);
    chrome_workspace_clear_area_modes();
}

const struct editor_tool_ops editor_select_tool_ops = {
    .topics = session_topic_levels
        | session_topic_layers
        | session_topic_entities
        | session_topic_lights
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
    .is_dragging     = select_tool_is_dragging,
    .inspect_tool    = select_tool_inspect_tool,
};
