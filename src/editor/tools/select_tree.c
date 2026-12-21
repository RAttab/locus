/* select_tree.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// constants & shared select_tool state
// -----------------------------------------------------------------------------

constexpr uint64_t select_tab_objects   = 1;
constexpr uint64_t select_tab_inspector = 2;

constexpr uint64_t select_layer_all    = 1;
constexpr uint64_t select_layer_active = 2;

constexpr uint64_t select_ckey_portal = 0x53454C01ULL;
constexpr uint64_t select_ckey_move   = 0x53454C02ULL;

enum select_kind_bit : uint8_t
{
    select_kind_path   = 1U << 0,
    select_kind_wall   = 1U << 1,
    select_kind_portal = 1U << 2,
    select_kind_all    = select_kind_path | select_kind_wall | select_kind_portal,
};

enum select_drag_kind : uint8_t
{
    select_drag_none = 0,
    select_drag_pending_move,
    select_drag_move,
    select_drag_portal,
    select_drag_marquee,
};

struct select_tool
{
    struct ui_layout_tree layout;

    enum select_kind_bit kind_mask;
    map_id layer_scope;
    struct strbuf search_last;
    const struct map *last_map;
    struct hset *seen_nodes;
    map_id last_tree_anchor;
    size_t shown_count;
    size_t last_tab_sel_count;

    struct
    {
        ui_node objects, inspector;
        struct { ui_node empty, body, limit, mixed; } insp;
    } nodes;

    struct editor_curve_edit curve;

    struct
    {
        enum select_drag_kind kind;
        struct pos start_px;
        struct pt start_world, cur_world, applied;
        bool shift;
        uint64_t ckey;
        hist_id hist;
        map_id hit_id;
        struct { map_id id; double angle; } portal;
    } drag;

    struct
    {
        struct
        {
            struct ui_button kinds[3], reset;
            struct ui_dropdown layer;
        } filter;

        struct ui_tabs tabs;

        struct ui_input search;
        struct ui_button sel_all, sel_clear;
        struct ui_label count_lbl;
        struct ui_tree tree;

        struct
        {
            struct ui_label empty, summary, limit;
            struct ui_dropdown layer;
            struct ui_button del;
        } insp;

        struct
        {
            struct ui_button paths, walls, portals;
        } chips;
    } ui;
};

static void select_switch_tab(struct select_tool *, uint64_t tab);


// -----------------------------------------------------------------------------
// filter, layer dropdown & entity metadata helpers
// -----------------------------------------------------------------------------

static bool select_tree_layer_in_scope(
        const struct select_tool *st, const struct map_level *lvl, map_id lid)
{
    if (st->layer_scope == select_layer_active) return lid == lvl->active_layer;
    if (st->layer_scope != select_layer_all) return lid == st->layer_scope;
    return true;
}

static bool editor_select_passes_filter(
        const struct select_tool *st, const struct map *m, map_id id)
{
    if (!st || !m || !id) return false;

    enum select_kind_bit bit = 0;
    switch (map_id_kind(id))
    {
    case map_kind_path:   { bit = select_kind_path; break; }
    case map_kind_wall:   { bit = select_kind_wall; break; }
    case map_kind_portal: { bit = select_kind_portal; break; }
    default:              { return false; }
    }
    if ((st->kind_mask & bit) == 0) return false;

    map_id lid = map_entity_layer_id(m, id);
    const struct map_level *lvl = nullptr;
    const struct map_layer *lyr = map_layer_c(m, lid, &lvl);
    if (!lyr || !lvl || lvl->id != m->active_level) return false;

    return select_tree_layer_in_scope(st, lvl, lid);
}

static void select_populate_layer_dropdown(
        struct ui_dropdown *dd, const struct map_level *lvl,
        bool include_scopes, bool disable_locked)
{
    ui_dropdown_clear(dd);
    if (include_scopes) {
        ui_dropdown_add(dd, (struct ui_dropdown_item) { .id = select_layer_all, .text = "All Layers" });
        ui_dropdown_add(dd, (struct ui_dropdown_item) { .id = select_layer_active, .text = "Active Layer" });
    }
    if (!lvl) return;

    locus_cleanup(strbuf_free) struct strbuf sb = {0};
    for (size_t vis = 0; vis < lvl->layers.len; ++vis) {
        const struct map_layer *l = &lvl->layers.v[lvl->layers.len - 1U - vis];
        strbuf_clear(&sb);
        if (l->slot > 0) strbuf_fmt(&sb, "[%u] ", l->slot == 10 ? 0U : l->slot);
        strbuf_append(&sb, strbuf_str(&l->name));
        ui_dropdown_add(dd, (struct ui_dropdown_item) {
            .id = l->id,
            .str = strbuf_str(&sb),
            .icon = (disable_locked && l->locked) ? icon_lock : icon_nil,
            .disabled = disable_locked && l->locked,
        });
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

    for (size_t i = 0; i < 3; ++i)
        ui_button_set_checked(&st->ui.filter.kinds[i], (st->kind_mask & (1U << i)) != 0);

    select_populate_layer_dropdown(&st->ui.filter.layer, lvl, true, false);
    if (!ui_dropdown_select(&st->ui.filter.layer, st->layer_scope)) {
        st->layer_scope = select_layer_all;
        (void) ui_dropdown_select(&st->ui.filter.layer, select_layer_all);
    }

    bool active_filter = (st->kind_mask != select_kind_all) || (st->layer_scope != select_layer_all);
    ui_widget_disabled(&st->ui.filter.reset, !active_filter);
}

static enum icon_id select_kind_icon(enum map_kind kind)
{
    switch (kind)
    {
    case map_kind_path:   { return icon_curve; }
    case map_kind_wall:   { return icon_wall; }
    case map_kind_portal: { return icon_door; }
    default:              { return icon_select; }
    }
}

static struct str select_entity_display_name(
        const struct map *m, struct assets_db *db, map_id id)
{
    const struct strbuf *name = nullptr;
    const struct map_asset_ref *ref = nullptr;
    const char *fallback = "Item";

    switch (map_id_kind(id))
    {
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(m, id);
        if (p) { name = &p->name; ref = &p->style.asset; }
        fallback = "Path";
        break;
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(m, id);
        if (w) { name = &w->name; ref = &w->style.asset; }
        fallback = "Wall";
        break;
    }
    case map_kind_portal: {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        if (ptl) { name = &ptl->name; ref = &ptl->asset; }
        fallback = "Portal";
        break;
    }
    default: { break; }
    }

    if (name && !strbuf_empty(name)) return strbuf_str(name);
    if (ref && !strbuf_empty(&ref->uri)) {
        asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(strbuf_str(&ref->uri));
        struct assets_info info = {0};
        if (db && aid && assets_db_info(db, aid, &info) && info.name.len)
            return info.name;
    }
    return make_str_cstr(fallback);
}

static struct ui_tree_thumb select_entity_thumb(
        const struct map *m, struct assets_db *db, map_id id)
{
    const struct map_asset_ref *ref = map_entity_asset_c(m, id);
    if (!db || !ref || strbuf_empty(&ref->uri)) return (struct ui_tree_thumb) {0};

    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(strbuf_str(&ref->uri));
    struct assets_tex tx = aid ? assets_db_thumb_get(db, aid, 0U) : (struct assets_tex) {0};
    if (!tx.tex) return (struct ui_tree_thumb) {0};
    return (struct ui_tree_thumb) {
        .tex = tx.tex, .uv = tx.uv,
        .src_w = ref->w ? ref->w : tx.w, .src_h = ref->h ? ref->h : tx.h,
        .checker = true,
    };
}

static bool select_tree_matches_query(
        const struct map *m, struct assets_db *db, map_id id, struct str query)
{
    return !query.len || str_contains_ci(select_entity_display_name(m, db, id), query);
}

static bool select_tree_item_matches(
        const struct select_tool *st, const struct map *m, struct assets_db *db,
        map_id id, struct str query)
{
    return editor_select_passes_filter(st, m, id) &&
        select_tree_matches_query(m, db, id, query);
}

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
        const struct map_wall *host = ptl->host.id ? map_wall_get_c(m, ptl->host.id) : nullptr;
        return map_portal_bounds(ptl, host);
    }
    default: { return bbox_nil(); }
    }
}

static void select_tree_collect_filtered_unlocked(
        const struct select_tool *st, const struct map *m,
        map_id only_layer, struct str query, map_id_arr *out)
{
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    struct assets_db *db = session_assets_db();
    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};

    for (size_t li = 0; li < lvl->layers.len; ++li) {
        const struct map_layer *lyr = &lvl->layers.v[li];
        if ((only_layer && lyr->id != only_layer) || lyr->locked) continue;

        for (size_t ii = 0; ii < lyr->items.len; ++ii) {
            map_id id = lyr->items.v[ii];
            if (select_tree_item_matches(st, m, db, id, query))
                arr_push(out, id);
            if (map_id_kind(id) != map_kind_wall) continue;

            arr_clear(&anchored);
            map_wall_portals_collect(m, id, &anchored);
            for (size_t pi = 0; pi < anchored.len; ++pi) {
                map_id pid = anchored.v[pi]->id;
                if (select_tree_item_matches(st, m, db, pid, query))
                    arr_push(out, pid);
            }
        }
    }
}


// -----------------------------------------------------------------------------
// tree rebuild & sync
// -----------------------------------------------------------------------------

static void select_tree_ensure_open(struct select_tool *st, uint64_t user)
{
    if (hset_test(st->seen_nodes, user)) return;
    st->seen_nodes = hset_put(st->seen_nodes, user);
    st->ui.tree.open = hset_put(st->ui.tree.open, user);
}

static ui_tree_node select_tree_add_entity(
        struct select_tool *st, const struct map *m, struct assets_db *db,
        ui_tree_node parent, map_id id)
{
    enum map_kind kind = map_id_kind(id);
    enum path_limit_level lim = (kind == map_kind_path || kind == map_kind_wall)
        ? editor_entity_limit(id, nullptr) : path_limit_ok;
    enum icon_id badge = (lim != path_limit_ok) ? icon_warn : icon_nil;
    struct rgba badge_tint = (lim == path_limit_over) ? ui_st.status.error
        : ((lim == path_limit_warn) ? ui_st.status.warn : rgba_nil());

    ui_tree_node ix = ui_tree_index(&st->ui.tree);
    struct strbuf *sb = ui_tree_add_opts(&st->ui.tree, parent, id, (struct ui_tree_add_opts) {
        .icon = select_kind_icon(kind),
        .icon_right = select_kind_icon(kind),
        .badge = badge,
        .badge_tint = badge_tint,
        .thumb = select_entity_thumb(m, db, id),
    });
    strbuf_set(sb, select_entity_display_name(m, db, id));
    st->shown_count++;
    return ix;
}

static bool select_tree_layer_has_matches(
        const struct select_tool *st, const struct map *m, struct assets_db *db,
        const struct map_layer *lyr, struct str query, map_portal_ref_arr *anchored)
{
    for (size_t ii = 0; ii < lyr->items.len; ++ii) {
        map_id id = lyr->items.v[ii];
        if (select_tree_item_matches(st, m, db, id, query)) return true;
        if (map_id_kind(id) != map_kind_wall) continue;

        arr_clear(anchored);
        map_wall_portals_collect(m, id, anchored);
        for (size_t pi = 0; pi < anchored->len; ++pi) {
            if (select_tree_item_matches(st, m, db, anchored->v[pi]->id, query))
                return true;
        }
    }
    return false;
}

static void select_tree_sync_layer(
        struct select_tool *st, const struct map *m, const struct map_level *lvl,
        struct assets_db *db, const struct map_layer *lyr, struct str query,
        map_portal_ref_arr *anchored)
{
    if (!select_tree_layer_in_scope(st, lvl, lyr->id)) return;
    if (query.len && !select_tree_layer_has_matches(st, m, db, lyr, query, anchored))
        return;

    select_tree_ensure_open(st, lyr->id);
    enum icon_id right = lyr->locked ? icon_lock : (!lyr->visible ? icon_eye_off : icon_nil);
    ui_tree_node lyr_node = ui_tree_index(&st->ui.tree);
    struct strbuf *sb = ui_tree_add_opts(&st->ui.tree, ui_tree_node_nil, lyr->id,
            (struct ui_tree_add_opts) {
                .icon = lyr->visible ? icon_layers : icon_eye_off,
                .icon_right = right,
                .icon_muted = !lyr->visible || lyr->locked,
            });
    if (lyr->slot > 0) strbuf_fmt(sb, "[%u] ", lyr->slot == 10 ? 0U : lyr->slot);
    strbuf_append(sb, strbuf_str(&lyr->name));

    for (size_t ii = 0; ii < lyr->items.len; ++ii) {
        map_id id = lyr->items.v[ii];
        bool show_item = select_tree_item_matches(st, m, db, id, query);
        ui_tree_node item_node = show_item
            ? select_tree_add_entity(st, m, db, lyr_node, id)
            : ui_tree_node_nil;

        if (map_id_kind(id) != map_kind_wall) continue;
        arr_clear(anchored);
        map_wall_portals_collect(m, id, anchored);
        if (show_item && anchored->len) select_tree_ensure_open(st, id);

        ui_tree_node p_parent = show_item ? item_node : lyr_node;
        for (size_t pi = 0; pi < anchored->len; ++pi) {
            map_id pid = anchored->v[pi]->id;
            if (select_tree_item_matches(st, m, db, pid, query))
                (void) select_tree_add_entity(st, m, db, p_parent, pid);
        }
    }
}

static void select_tree_sync(struct select_tool *st)
{
    const struct map *m = session_map();
    if (m != st->last_map) {
        hset_clear(st->seen_nodes);
        hset_clear(st->ui.tree.open);
        st->last_map = m;
    }
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    struct assets_db *db = session_assets_db();
    struct str query = str_trim(strbuf_str(&st->ui.search.buf));
    strbuf_set(&st->search_last, strbuf_str(&st->ui.search.buf));
    st->shown_count = 0;

    uint64_t single_sel = (session_select_count() == 1) ? session_select_ids()[0] : 0;
    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};

    ui_tree_rebuild(&st->ui.tree, single_sel, true) {
        for (size_t vis = 0; vis < lvl->layers.len; ++vis) {
            const struct map_layer *lyr = &lvl->layers.v[lvl->layers.len - 1U - vis];
            select_tree_sync_layer(st, m, lvl, db, lyr, query, &anchored);
        }
    }

    ui_tree_set_multi(&st->ui.tree, session_select_ids(), session_select_count());
    strbuf_setf(ui_set(&st->ui.count_lbl), "%zu shown \xc2\xb7 %zu sel",
            st->shown_count, session_select_count());
    ui_widget_disabled(&st->ui.sel_clear, session_select_count() == 0);
}


// -----------------------------------------------------------------------------
// filters & objects tab events
// -----------------------------------------------------------------------------

static void select_filter_event(struct select_tool *st)
{
    for (size_t i = 0; i < 3; ++i) {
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

static void select_tree_activate_entity(struct select_tool *st, map_id ent_id)
{
    session_select_set(&ent_id, 1);
    select_switch_tab(st, select_tab_inspector);

    const struct map *m = session_map();
    if (!m) return;
    struct bbox eb = select_entity_bounds(m, ent_id);
    if (bbox_empty(eb)) return;

    struct rect area = editor_canvas_rect();
    struct pt tl = editor_screen_to_world(make_pos(area.x, area.y));
    struct pt br = editor_screen_to_world(make_pos(area.x + area.w, area.y + area.h));
    if (!bbox_intersects(eb, make_bbox(tl.x, tl.y, br.x, br.y)))
        session_center_on(make_pt(0.5 * (eb.x0 + eb.x1), 0.5 * (eb.y0 + eb.y1)));
}

static void select_tree_select_range(struct select_tool *st, uint64_t a, uint64_t b)
{
    size_t n = ui_tree_collect_range(&st->ui.tree, a, b, nullptr, 0);
    if (!n) return;

    locus_cleanup(arr_cleanup) arr(uint64_t) raw = {0};
    arr_resize(&raw, n);
    (void) ui_tree_collect_range(&st->ui.tree, a, b, raw.v, n);

    const struct map *m = session_map();
    locus_cleanup(arr_cleanup) map_id_arr sel = {0};
    for (size_t i = 0; i < n; ++i) {
        map_id id = (map_id) raw.v[i];
        if (map_id_kind(id) != map_kind_layer && editor_entity_unlocked(m, id))
            arr_push(&sel, id);
    }
    if (sel.len) session_select_set(sel.v, sel.len);
}

static void select_tree_event(struct select_tool *st)
{
    (void) ui_input_poll(&st->ui.search);
    if (!str_eq(strbuf_str(&st->ui.search.buf), strbuf_str(&st->search_last)))
        select_tree_sync(st);

    if (ui_button_event(&st->ui.sel_all)) {
        locus_cleanup(arr_cleanup) map_id_arr ids = {0};
        struct str query = str_trim(strbuf_str(&st->ui.search.buf));
        select_tree_collect_filtered_unlocked(st, session_map(), map_id_nil, query, &ids);
        session_select_set(ids.v, ids.len);
    }
    if (ui_button_event(&st->ui.sel_clear))
        session_select_clear();

    uint64_t key_or_btn = ui_tree_event(&st->ui.tree);
    uint64_t clicked = ui_tree_clicked(&st->ui.tree);
    enum ev_mods mods = ui_tree_click_mods(&st->ui.tree);
    bool activated = ui_tree_activated(&st->ui.tree);

    if (clicked) {
        map_id id = (map_id) clicked;
        if (map_id_kind(id) == map_kind_layer) {
            locus_cleanup(arr_cleanup) map_id_arr ids = {0};
            struct str query = str_trim(strbuf_str(&st->ui.search.buf));
            select_tree_collect_filtered_unlocked(st, session_map(), id, query, &ids);
            session_select_set(ids.v, ids.len);
            st->last_tree_anchor = map_id_nil;
            return;
        }
        if (activated) {
            select_tree_activate_entity(st, id);
            st->last_tree_anchor = id;
            return;
        }
        if (ev_mods_has(mods, ev_mods_shift) && st->last_tree_anchor != map_id_nil) {
            select_tree_select_range(st, st->last_tree_anchor, id);
            return;
        }
        if (ev_mods_has(mods, ev_mods_ctrl)) {
            session_select_toggle(id);
            st->last_tree_anchor = id;
            return;
        }
        session_select_set(&id, 1);
        st->last_tree_anchor = id;
        return;
    }

    if (key_or_btn && map_id_kind((map_id) key_or_btn) != map_kind_layer) {
        map_id id = (map_id) key_or_btn;
        if (activated) select_tree_activate_entity(st, id);
        else session_select_set(&id, 1);
        st->last_tree_anchor = id;
    }
}


// -----------------------------------------------------------------------------
// objects tab widget lifecycle & build
// -----------------------------------------------------------------------------

static void select_tree_init_widgets(struct select_tool *st)
{
    st->ui.search = ui_input(.placeholder = "Search objects...", .id = "search", .tooltip = "Search objects (Ctrl+F)");
    st->ui.sel_all = ui_button(.text = "Select All", .id = "select_all");
    st->ui.sel_clear = ui_button(.text = "Clear", .id = "select_clear");
    st->ui.count_lbl = ui_label(.str = ui_str_buf_new(32), .variant = ui_label_caption, .id = "objects_count");
    st->ui.tree = ui_tree(.multi_select = true, .id = "select_tree");
}

static void select_tree_free_state(struct select_tool *st)
{
    hset_free(st->seen_nodes);
    st->seen_nodes = nullptr;
    strbuf_free(&st->search_last);
}

static void select_tree_build_tab(struct select_tool *st)
{
    ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = ui_gap_sm, .handle = &st->nodes.objects) {
        ui_item(&st->ui.search, .w = ui_grow(1));
        ui_row(.w = ui_grow(1), .gap = ui_gap_xs, .align = ui_align_center) {
            ui_item(&st->ui.sel_all);
            ui_item(&st->ui.sel_clear);
            ui_spacer();
            ui_item(&st->ui.count_lbl);
        }
        ui_item(&st->ui.tree, .w = ui_grow(1), .h = ui_grow(1));
    }
}
