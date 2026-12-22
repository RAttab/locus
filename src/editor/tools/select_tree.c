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

constexpr uint64_t select_tree_areas_group = (0xFFULL << 56) | 1ULL;

enum select_kind_bit : uint8_t
{
    select_kind_path   = 1U << 0,
    select_kind_wall   = 1U << 1,
    select_kind_portal = 1U << 2,
    select_kind_area   = 1U << 3,
    select_kind_all    = select_kind_path | select_kind_wall | select_kind_portal | select_kind_area,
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
    struct { size_t items, ops; } shown;
    size_t last_tab_sel_count;

    struct
    {
        ui_node objects, inspector;
        struct { ui_node empty, body, layer, limit, mixed; } insp;
    } nodes;

    struct editor_curve_edit curve;

    struct
    {
        enum select_drag_kind kind;
        struct { struct pos px; struct pt world; } start;
        struct pt cur_world, applied;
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
            struct ui_button kinds[4], reset;
            struct ui_dropdown layer;
        } filter;

        struct ui_tabs tabs;

        struct ui_input search;
        struct { struct ui_button all, clear; } sel;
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
            struct ui_button paths, walls, portals, areas;
        } chips;
    } ui;
};

static void select_switch_tab(struct select_tool *, uint64_t tab);
static void select_focus_search(struct select_tool *);
static void select_sync_filters(struct select_tool *);
static struct bbox select_entity_bounds(const struct map *, map_id);


// -----------------------------------------------------------------------------
// filter & entity metadata helpers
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

    enum map_kind kind = map_id_kind(id);
    if (kind == map_kind_area) {
        if ((st->kind_mask & select_kind_area) == 0) return false;
        const struct map_level *lvl = map_active_level_c(m);
        if (!lvl || map_entity_level_id(m, id) != lvl->id) return false;
        if (st->layer_scope == select_layer_all) return true;
        const struct map_area *area = map_area_get_c(m, id);
        if (!area) return false;
        for (size_t i = 0; i < area->ops.len; ++i) {
            if (select_tree_layer_in_scope(st, lvl, area->ops.v[i].layer_id))
                return true;
        }
        return false;
    }

    enum select_kind_bit bit = 0;
    switch (kind)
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

static enum icon_id select_kind_icon(enum map_kind kind)
{
    switch (kind)
    {
    case map_kind_path:   { return icon_curve; }
    case map_kind_wall:   { return icon_wall; }
    case map_kind_portal: { return icon_door; }
    case map_kind_area:   { return icon_polygon; }
    default:              { return icon_select; }
    }
}

static struct str select_asset_or_fallback(
        struct assets_db *db, const struct strbuf *name, const struct map_asset_ref *ref,
        const char *fallback)
{
    if (name && !strbuf_empty(name)) return strbuf_str(name);
    if (ref && !strbuf_empty(&ref->uri)) {
        asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(strbuf_str(&ref->uri));
        struct assets_info info = {0};
        if (db && aid && assets_db_info(db, aid, &info) && info.name.len)
            return info.name;
    }
    return make_str_cstr(fallback);
}

static struct str select_entity_display_name(
        const struct map *m, struct assets_db *db, map_id id)
{
    switch (map_id_kind(id))
    {
    case map_kind_path: {
        const struct map_path *p = map_path_get_c(m, id);
        return select_asset_or_fallback(db, p ? &p->name : nullptr, p ? &p->style.asset : nullptr, "Path");
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(m, id);
        return select_asset_or_fallback(db, w ? &w->name : nullptr, w ? &w->style.asset : nullptr, "Wall");
    }
    case map_kind_portal: {
        const struct map_portal *ptl = map_portal_get_c(m, id);
        return select_asset_or_fallback(db, ptl ? &ptl->name : nullptr, ptl ? &ptl->asset : nullptr, "Portal");
    }
    case map_kind_area: {
        const struct map_area *a = map_area_get_c(m, id);
        return select_asset_or_fallback(db, a ? &a->name : nullptr, nullptr, "Area");
    }
    case map_kind_area_op: {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        if (!op) return str_lit("Extrusion");
        const struct map_asset_ref *ref = map_entity_asset_c(m, id);
        if (!ref && op->kind == map_area_op_scatter && op->scatter.palette.len)
            ref = &op->scatter.palette.v[0].asset;
        return select_asset_or_fallback(db, &op->name, ref, area_op_kind_label(op->kind));
    }
    default: { return str_lit("Item"); }
    }
}

static void select_entity_format_name(
        const struct map *m, struct assets_db *db, map_id id, struct strbuf *out)
{
    if (map_id_kind(id) == map_kind_area_op) {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        if (op && strbuf_empty(&op->name) &&
            op->kind == map_area_op_scatter && op->scatter.palette.len > 1)
        {
            struct str first = select_asset_or_fallback(
                    db, nullptr, &op->scatter.palette.v[0].asset, area_op_kind_label(op->kind));
            strbuf_setf(out, "%.*s +%zu", str_fmt(first), op->scatter.palette.len - 1U);
            return;
        }
    }
    strbuf_set(out, select_entity_display_name(m, db, id));
}

static struct ui_tree_thumb select_ref_thumb(
        struct assets_db *db, const struct map_asset_ref *ref)
{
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

static struct ui_tree_thumb select_entity_thumb(
        const struct map *m, struct assets_db *db, map_id id)
{
    const struct map_asset_ref *ref = map_entity_asset_c(m, id);
    if (!ref && map_id_kind(id) == map_kind_area_op) {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        if (op && op->kind == map_area_op_scatter && op->scatter.palette.len)
            ref = &op->scatter.palette.v[0].asset;
    }
    return select_ref_thumb(db, ref);
}

struct select_tree_ctx
{
    struct select_tool *st;
    const struct map *m;
    const struct map_level *lvl;
    struct assets_db *db;
    struct str query;
    map_portal_ref_arr anchored;
};

static void select_tree_ctx_free(struct select_tree_ctx *ctx)
{
    arr_free(&ctx->anchored);
}

static bool select_tree_matches_query(
        const struct map *m, struct assets_db *db, map_id id, struct str query)
{
    if (!query.len) return true;
    locus_cleanup(strbuf_free) struct strbuf name = {0};
    select_entity_format_name(m, db, id, &name);
    return str_contains_ci(strbuf_str(&name), query);
}

static bool select_tree_item_matches(const struct select_tree_ctx *ctx, map_id id)
{
    return editor_select_passes_filter(ctx->st, ctx->m, id) &&
        select_tree_matches_query(ctx->m, ctx->db, id, ctx->query);
}

static bool select_tree_collect_host_portals(
        struct select_tree_ctx *ctx, map_id host_id, bool allow_area_op)
{
    enum map_kind hk = map_id_kind(host_id);
    if (hk == map_kind_area_op) {
        if (!allow_area_op) return false;
        const struct map_area_op *op = map_area_op_get_c(ctx->m, host_id, nullptr);
        if (!op || op->kind != map_area_op_wall) return false;
    }
    else if (hk != map_kind_wall) {
        return false;
    }

    arr_clear(&ctx->anchored);
    map_host_portals_collect(ctx->m, host_id, 0, &ctx->anchored);
    return ctx->anchored.len > 0;
}

static bool select_tree_area_op_matches(
        struct select_tree_ctx *ctx, const struct map_area_op *op, bool area_name_hit)
{
    if (!select_tree_layer_in_scope(ctx->st, ctx->lvl, op->layer_id)) return false;
    if (!ctx->query.len || area_name_hit ||
        select_tree_matches_query(ctx->m, ctx->db, op->id, ctx->query))
    {
        return true;
    }
    if (op->kind != map_area_op_wall || !(ctx->st->kind_mask & select_kind_portal))
        return false;

    if (!select_tree_collect_host_portals(ctx, op->id, true)) return false;
    for (size_t pi = 0; pi < ctx->anchored.len; ++pi) {
        if (select_tree_item_matches(ctx, ctx->anchored.v[pi]->id))
            return true;
    }
    return false;
}

static bool select_tree_area_matches(
        struct select_tree_ctx *ctx, const struct map_area *area)
{
    if (!editor_select_passes_filter(ctx->st, ctx->m, area->id)) return false;
    bool area_name_hit = select_tree_matches_query(ctx->m, ctx->db, area->id, ctx->query);
    if (!ctx->query.len || area_name_hit) return true;

    for (size_t i = 0; i < area->ops.len; ++i) {
        if (select_tree_area_op_matches(ctx, &area->ops.v[i], false))
            return true;
    }
    return false;
}

static void select_tree_collect_areas(struct select_tree_ctx *ctx, map_id_arr *out)
{
    if (!ctx->lvl) return;
    for (size_t i = 0; i < ctx->lvl->areas.len; ++i) {
        const struct map_area *area = &ctx->lvl->areas.v[i];
        if (select_tree_area_matches(ctx, area) &&
            editor_entity_unlocked(ctx->m, area->id))
        {
            arr_push(out, area->id);
        }
    }
}

static void select_tree_collect_filtered_unlocked(
        struct select_tool *st, const struct map *m,
        map_id only_layer, struct str query, map_id_arr *out)
{
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;

    locus_cleanup(select_tree_ctx_free) struct select_tree_ctx ctx = {
        .st = st, .m = m, .lvl = lvl,
        .db = session_assets_db(), .query = query,
    };

    if (!only_layer) select_tree_collect_areas(&ctx, out);

    for (size_t li = 0; li < lvl->layers.len; ++li) {
        const struct map_layer *lyr = &lvl->layers.v[li];
        if ((only_layer && lyr->id != only_layer) || lyr->locked) continue;

        for (size_t ii = 0; ii < lyr->items.len; ++ii) {
            map_id id = lyr->items.v[ii];
            if (select_tree_item_matches(&ctx, id))
                arr_push(out, id);
            if (!(st->kind_mask & select_kind_portal)) continue;
            if (!select_tree_collect_host_portals(&ctx, id, true)) continue;

            for (size_t pi = 0; pi < ctx.anchored.len; ++pi) {
                map_id pid = ctx.anchored.v[pi]->id;
                if (select_tree_item_matches(&ctx, pid))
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
        struct select_tree_ctx *ctx, ui_tree_node parent, map_id id)
{
    enum map_kind kind = map_id_kind(id);
    enum path_limit_level lim = (kind == map_kind_path || kind == map_kind_wall)
        ? editor_entity_limit(id, nullptr) : path_limit_ok;
    enum icon_id badge = (lim != path_limit_ok) ? icon_warn : icon_nil;
    struct rgba badge_tint = (lim == path_limit_over) ? ui_st.status.error
        : ((lim == path_limit_warn) ? ui_st.status.warn : rgba_nil());

    ui_tree_node ix = ui_tree_index(&ctx->st->ui.tree);
    struct strbuf *sb = ui_tree_add_opts(&ctx->st->ui.tree, parent, id, (struct ui_tree_add_opts) {
        .icon = select_kind_icon(kind),
        .icon_right = select_kind_icon(kind),
        .badge = badge,
        .badge_tint = badge_tint,
        .thumb = select_entity_thumb(ctx->m, ctx->db, id),
    });
    select_entity_format_name(ctx->m, ctx->db, id, sb);
    ctx->st->shown.items++;
    return ix;
}

static void select_tree_sync_areas(struct select_tree_ctx *ctx)
{
    struct select_tool *st = ctx->st;
    if ((st->kind_mask & select_kind_area) == 0 || !ctx->lvl->areas.len) return;

    locus_cleanup(arr_cleanup) arr(const struct map_area *) matches = {0};
    for (size_t i = 0; i < ctx->lvl->areas.len; ++i) {
        const struct map_area *area = &ctx->lvl->areas.v[i];
        if (select_tree_area_matches(ctx, area))
            arr_push(&matches, area);
    }
    if (!matches.len) return;

    select_tree_ensure_open(st, select_tree_areas_group);
    ui_tree_node grp_node = ui_tree_index(&st->ui.tree);
    struct strbuf *gsb = ui_tree_add_opts(&st->ui.tree, ui_tree_node_nil, select_tree_areas_group,
            (struct ui_tree_add_opts) { .icon = icon_polygon });
    strbuf_set_cstr(gsb, "Areas");

    double tol = editor_curve_tol(editor_px_per_cell());
    for (size_t i = 0; i < matches.len; ++i) {
        const struct map_area *area = matches.v[i];
        const struct map_area_geom *geom = editor_active
            ? editor_cache_area_geom(editor_active, area, tol) : nullptr;
        bool has_err = geom && geom->has_error;
        bool area_name_hit = select_tree_matches_query(ctx->m, ctx->db, area->id, ctx->query);

        if (area->ops.len) select_tree_ensure_open(st, area->id);
        ui_tree_node area_node = ui_tree_index(&st->ui.tree);
        struct strbuf *asb = ui_tree_add_opts(&st->ui.tree, grp_node, area->id,
                (struct ui_tree_add_opts) {
                    .icon = icon_polygon,
                    .badge = has_err ? icon_error : icon_nil,
                    .badge_tint = has_err ? ui_st.status.error : rgba_nil(),
                });
        select_entity_format_name(ctx->m, ctx->db, area->id, asb);
        st->shown.items++;

        for (size_t k = 0; k < area->ops.len; ++k) {
            const struct map_area_op *op = &area->ops.v[k];
            if (!select_tree_area_op_matches(ctx, op, area_name_hit))
                continue;
            ui_tree_node op_node = ui_tree_index(&st->ui.tree);
            struct strbuf *osb = ui_tree_add_opts(&st->ui.tree, area_node, op->id,
                    (struct ui_tree_add_opts) {
                        .icon = area_op_kind_icon(op->kind),
                        .icon_right = area_op_kind_icon(op->kind),
                        .thumb = select_entity_thumb(ctx->m, ctx->db, op->id),
                    });
            select_entity_format_name(ctx->m, ctx->db, op->id, osb);
            st->shown.ops++;

            if (!select_tree_collect_host_portals(ctx, op->id, true)) continue;
            select_tree_ensure_open(st, op->id);
            for (size_t pi = 0; pi < ctx->anchored.len; ++pi) {
                map_id pid = ctx->anchored.v[pi]->id;
                if (select_tree_item_matches(ctx, pid))
                    (void) select_tree_add_entity(ctx, op_node, pid);
            }
        }
    }
}

static bool select_tree_layer_has_matches(
        struct select_tree_ctx *ctx, const struct map_layer *lyr)
{
    bool show_area_ptls = (ctx->st->kind_mask & select_kind_area) == 0 &&
                          (ctx->st->kind_mask & select_kind_portal) != 0;
    for (size_t ii = 0; ii < lyr->items.len; ++ii) {
        map_id id = lyr->items.v[ii];
        if (select_tree_item_matches(ctx, id)) return true;
        if (!select_tree_collect_host_portals(ctx, id, show_area_ptls)) continue;

        for (size_t pi = 0; pi < ctx->anchored.len; ++pi) {
            if (select_tree_item_matches(ctx, ctx->anchored.v[pi]->id))
                return true;
        }
    }
    return false;
}

static void select_tree_sync_layer(
        struct select_tree_ctx *ctx, const struct map_layer *lyr)
{
    struct select_tool *st = ctx->st;
    if (!select_tree_layer_in_scope(st, ctx->lvl, lyr->id)) return;
    if (ctx->query.len && !select_tree_layer_has_matches(ctx, lyr))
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

    bool show_area_ptls = (st->kind_mask & select_kind_area) == 0 &&
                          (st->kind_mask & select_kind_portal) != 0;
    for (size_t ii = 0; ii < lyr->items.len; ++ii) {
        map_id id = lyr->items.v[ii];
        bool show_item = select_tree_item_matches(ctx, id);
        ui_tree_node item_node = show_item
            ? select_tree_add_entity(ctx, lyr_node, id)
            : ui_tree_node_nil;

        if (!select_tree_collect_host_portals(ctx, id, show_area_ptls)) continue;
        if (show_item) select_tree_ensure_open(st, id);

        ui_tree_node p_parent = show_item ? item_node : lyr_node;
        for (size_t pi = 0; pi < ctx->anchored.len; ++pi) {
            map_id pid = ctx->anchored.v[pi]->id;
            if (select_tree_item_matches(ctx, pid))
                (void) select_tree_add_entity(ctx, p_parent, pid);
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

    strbuf_set(&st->search_last, strbuf_str(&st->ui.search.buf));
    st->shown = (typeof(st->shown)) {0};

    uint64_t single_sel = (session_select_count() == 1) ? session_select_ids()[0] : 0;
    locus_cleanup(select_tree_ctx_free) struct select_tree_ctx ctx = {
        .st = st, .m = m, .lvl = lvl,
        .db = session_assets_db(),
        .query = str_trim(strbuf_str(&st->ui.search.buf)),
    };

    ui_tree_rebuild(&st->ui.tree, single_sel, true) {
        select_tree_sync_areas(&ctx);
        for (size_t vis = 0; vis < lvl->layers.len; ++vis) {
            const struct map_layer *lyr = &lvl->layers.v[lvl->layers.len - 1U - vis];
            select_tree_sync_layer(&ctx, lyr);
        }
    }

    ui_tree_set_multi(&st->ui.tree, session_select_ids(), session_select_count());
    if (st->shown.ops > 0) {
        strbuf_setf(ui_set(&st->ui.count_lbl), "%zu (+%zu op%s) \xc2\xb7 %zu sel",
                st->shown.items, st->shown.ops, st->shown.ops == 1 ? "" : "s",
                session_select_count());
    }
    else {
        strbuf_setf(ui_set(&st->ui.count_lbl), "%zu shown \xc2\xb7 %zu sel",
                st->shown.items, session_select_count());
    }
    ui_widget_disabled(&st->ui.sel.clear, session_select_count() == 0);
}


// -----------------------------------------------------------------------------
// objects tab events & helpers
// -----------------------------------------------------------------------------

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
    locus_cleanup(htable_free) struct htable seen = {0};
    for (size_t i = 0; i < n; ++i) {
        map_id id = (map_id) raw.v[i];
        enum map_kind k = map_id_kind(id);
        if (k == map_kind_nil || k == map_kind_layer) continue;
        if (k == map_kind_area_op) {
            const struct map_area *area = nullptr;
            (void) map_area_op_get_c(m, id, &area);
            if (!area) continue;
            id = area->id;
        }
        if (editor_entity_unlocked(m, id) && htable_put(&seen, id, 1).ok)
            arr_push(&sel, id);
    }
    if (sel.len) session_select_set(sel.v, sel.len);
}

static map_id select_tree_resolve_row_target(const struct map *m, map_id id)
{
    if (map_id_kind(id) != map_kind_area_op) return id;
    const struct map_area *area = nullptr;
    (void) map_area_op_get_c(m, id, &area);
    if (area) {
        editor_area_focus_op(id);
        return area->id;
    }
    return map_id_nil;
}

static void select_tree_event(struct select_tool *st)
{
    (void) ui_input_poll(&st->ui.search);
    if (!str_eq(strbuf_str(&st->ui.search.buf), strbuf_str(&st->search_last)))
        select_tree_sync(st);

    const struct map *m = session_map();
    if (ui_button_event(&st->ui.sel.all)) {
        locus_cleanup(arr_cleanup) map_id_arr ids = {0};
        struct str query = str_trim(strbuf_str(&st->ui.search.buf));
        select_tree_collect_filtered_unlocked(st, m, map_id_nil, query, &ids);
        session_select_set(ids.v, ids.len);
    }
    if (ui_button_event(&st->ui.sel.clear))
        session_select_clear();

    uint64_t key_or_btn = ui_tree_event(&st->ui.tree);
    uint64_t clicked = ui_tree_clicked(&st->ui.tree);
    enum ev_mods mods = ui_tree_click_mods(&st->ui.tree);
    bool activated = ui_tree_activated(&st->ui.tree);

    if (clicked) {
        if (clicked == select_tree_areas_group) {
            const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
            if (!lvl) return;
            locus_cleanup(select_tree_ctx_free) struct select_tree_ctx ctx = {
                .st = st, .m = m, .lvl = lvl,
                .db = session_assets_db(),
                .query = str_trim(strbuf_str(&st->ui.search.buf)),
            };
            locus_cleanup(arr_cleanup) map_id_arr ids = {0};
            select_tree_collect_areas(&ctx, &ids);
            session_select_set(ids.v, ids.len);
            st->last_tree_anchor = map_id_nil;
            return;
        }
        map_id raw_id = (map_id) clicked;
        if (map_id_kind(raw_id) == map_kind_layer) {
            locus_cleanup(arr_cleanup) map_id_arr ids = {0};
            struct str query = str_trim(strbuf_str(&st->ui.search.buf));
            select_tree_collect_filtered_unlocked(st, m, raw_id, query, &ids);
            session_select_set(ids.v, ids.len);
            st->last_tree_anchor = map_id_nil;
            return;
        }

        map_id id = select_tree_resolve_row_target(m, raw_id);
        if (!id) return;
        if (activated) {
            select_tree_activate_entity(st, id);
            st->last_tree_anchor = raw_id;
            return;
        }
        if (ev_mods_has(mods, ev_mods_shift) && st->last_tree_anchor != map_id_nil) {
            select_tree_select_range(st, st->last_tree_anchor, raw_id);
            return;
        }
        if (ev_mods_has(mods, ev_mods_ctrl)) {
            session_select_toggle(id);
            st->last_tree_anchor = raw_id;
            return;
        }
        session_select_set(&id, 1);
        st->last_tree_anchor = raw_id;
        return;
    }

    if (key_or_btn && key_or_btn != select_tree_areas_group &&
        map_id_kind((map_id) key_or_btn) != map_kind_layer)
    {
        map_id raw_id = (map_id) key_or_btn;
        map_id id = select_tree_resolve_row_target(m, raw_id);
        if (!id) return;
        if (activated) select_tree_activate_entity(st, id);
        else session_select_set(&id, 1);
        st->last_tree_anchor = raw_id;
    }
}
