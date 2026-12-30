/* select_tree.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// tree matching & thumbnails
// -----------------------------------------------------------------------------

static struct ui_tree_thumb select_ref_thumb(
        struct assets_db *db, const struct map_asset_ref *ref, bool *out_pending)
{
    if (!db || !ref || strbuf_empty(&ref->uri)) return (struct ui_tree_thumb) {0};
    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(strbuf_str(&ref->uri));
    struct assets_tex tx = aid ? assets_db_thumb_get(db, aid, 0U) : (struct assets_tex) {0};
    if (out_pending && tx.pending) *out_pending = true;
    if (!tx.tex) return (struct ui_tree_thumb) {0};
    return (struct ui_tree_thumb) {
        .tex = tx.tex, .uv = tx.uv,
        .src_w = ref->w ? ref->w : tx.w, .src_h = ref->h ? ref->h : tx.h,
        .checker = true,
    };
}

static struct ui_tree_thumb select_entity_thumb(
        const struct map *m, struct assets_db *db, map_id id, bool *out_pending)
{
    const struct map_asset_ref *ref = map_entity_asset_c(m, id);
    if (!ref && map_id_kind(id) == map_kind_area_op) {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        if (op && op->kind == map_area_op_scatter && op->scatter.palette.len)
            ref = &op->scatter.palette.v[0].asset;
    }
    return select_ref_thumb(db, ref, out_pending);
}

struct select_tree_ctx
{
    struct select_tool *st;
    const struct map *m;
    const struct map_level *lvl;
    struct assets_db *db;
    struct str query;
    bool had_pending_thumbs;
    struct
    {
        struct htable head;
        arr(size_t) next;
        bool built;
    } portals;
    map_portal_ref_arr anchored;
};

static void select_tree_ctx_free(struct select_tree_ctx *ctx)
{
    htable_free(&ctx->portals.head);
    arr_free(&ctx->portals.next);
    arr_free(&ctx->anchored);
}

static void select_tree_ensure_portal_buckets(struct select_tree_ctx *ctx)
{
    if (ctx->portals.built) return;
    ctx->portals.built = true;
    if (!ctx->lvl || !ctx->lvl->portals.len) return;

    arr_resize(&ctx->portals.next, ctx->lvl->portals.len);
    // Reverse pass prepends in reverse, preserving forward lvl->portals order.
    for (size_t i = ctx->lvl->portals.len; i > 0; --i) {
        size_t pix = i - 1U;
        const struct map_portal *ptl = &ctx->lvl->portals.v[pix];
        if (ptl->host.id == map_id_nil) continue;

        uint64_t next_1b = 0;
        struct htable_ret hr = htable_get(&ctx->portals.head, ptl->host.id);
        if (hr.ok) {
            next_1b = hr.value;
            (void) htable_xchg(&ctx->portals.head, ptl->host.id, (uint64_t) pix + 1U);
        }
        else {
            (void) htable_put(&ctx->portals.head, ptl->host.id, (uint64_t) pix + 1U);
        }
        ctx->portals.next.v[pix] = (size_t) next_1b;
    }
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
    if (!ctx->lvl || !ctx->lvl->portals.len) return false;
    enum map_kind hk = map_id_kind(host_id);
    if (hk == map_kind_area_op) {
        if (!allow_area_op) return false;
        const struct map_area_op *op = map_area_op_get_c(ctx->m, host_id, nullptr);
        if (!op || op->kind != map_area_op_wall) return false;
    }
    else if (hk != map_kind_wall) {
        return false;
    }

    select_tree_ensure_portal_buckets(ctx);
    arr_clear(&ctx->anchored);
    struct htable_ret hr = htable_get(&ctx->portals.head, host_id);
    for (size_t cur = hr.ok ? (size_t) hr.value : 0U; cur > 0U; cur = ctx->portals.next.v[cur - 1U])
        arr_push(&ctx->anchored, &ctx->lvl->portals.v[cur - 1U]);
    return ctx->anchored.len > 0;
}

static bool select_tree_area_op_matches(
        struct select_tree_ctx *ctx, const struct map_area_op *op, bool area_name_hit)
{
    if (!select_tree_layer_in_scope(ctx->st, ctx->lvl, op->layer_id)) return false;
    if (!ctx->query.len || area_name_hit ||
        select_tree_matches_query(ctx->m, ctx->db, op->id, ctx->query))
        return true;
    if (op->kind != map_area_op_wall || !(ctx->st->kind_mask & select_kind_portal))
        return false;

    if (!select_tree_collect_host_portals(ctx, op->id, true)) return false;
    for (size_t pi = 0; pi < ctx->anchored.len; ++pi) {
        if (select_tree_item_matches(ctx, ctx->anchored.v[pi]->id)) return true;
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
        if (select_tree_area_op_matches(ctx, &area->ops.v[i], false)) return true;
    }
    return false;
}

static bool select_tree_group_matches(
        const struct select_tree_ctx *ctx, map_id gid, uint32_t depth, bool parent_hit)
{
    if (depth >= map_group_max_depth) return false;
    const struct map_group *g = map_group_get_c(ctx->m, gid);
    if (!g || !select_group_in_layer_scope(ctx->st, ctx->m, ctx->lvl, gid))
        return false;
    if (!ctx->query.len || parent_hit ||
        select_tree_matches_query(ctx->m, ctx->db, gid, ctx->query))
        return true;

    for (size_t i = 0; i < g->members.len; ++i) {
        map_id mid = g->members.v[i];
        if (map_id_kind(mid) == map_kind_group) {
            if (select_tree_group_matches(ctx, mid, depth + 1, false)) return true;
            continue;
        }
        bool in_scope = (map_id_kind(mid) == map_kind_light)
            ? true
            : select_tree_layer_in_scope(ctx->st, ctx->lvl, map_entity_layer_id(ctx->m, mid));
        if (in_scope && select_tree_matches_query(ctx->m, ctx->db, mid, ctx->query))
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
            arr_push(out, area->id);
    }
}

static void select_tree_collect_top_groups(struct select_tree_ctx *ctx, map_id_arr *out)
{
    if (!ctx->lvl || !(ctx->st->kind_mask & select_kind_group)) return;
    for (size_t i = 0; i < ctx->lvl->groups.len; ++i) {
        const struct map_group *g = &ctx->lvl->groups.v[i];
        if (g->group_id != map_id_nil) continue;
        if (select_tree_group_matches(ctx, g->id, 0, false) &&
            editor_entity_unlocked(ctx->m, g->id))
            arr_push(out, g->id);
    }
}

static void select_tree_collect_lights(struct select_tree_ctx *ctx, map_id_arr *out)
{
    if (!ctx->lvl || !(ctx->st->kind_mask & select_kind_light)) return;
    for (size_t i = 0; i < ctx->lvl->lights.len; ++i) {
        const struct map_light *l = &ctx->lvl->lights.v[i];
        if (l->group_id != map_id_nil) continue;
        if (select_tree_matches_query(ctx->m, ctx->db, l->id, ctx->query))
            arr_push(out, l->id);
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

    if (!only_layer) {
        select_tree_collect_areas(&ctx, out);
        select_tree_collect_top_groups(&ctx, out);
        select_tree_collect_lights(&ctx, out);
    }

    for (size_t li = 0; li < lvl->layers.len; ++li) {
        const struct map_layer *lyr = &lvl->layers.v[li];
        if ((only_layer && lyr->id != only_layer) || lyr->locked) continue;

        for (size_t ii = 0; ii < lyr->items.len; ++ii) {
            map_id id = lyr->items.v[ii];
            if (map_entity_group_id(m, id) == map_id_nil && select_tree_item_matches(&ctx, id))
                arr_push(out, id);
            if (!(st->kind_mask & select_kind_portal)) continue;
            if (!select_tree_collect_host_portals(&ctx, id, true)) continue;

            for (size_t pi = 0; pi < ctx.anchored.len; ++pi) {
                map_id pid = ctx.anchored.v[pi]->id;
                if (map_entity_group_id(m, pid) == map_id_nil &&
                    select_tree_item_matches(&ctx, pid))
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
        struct select_tree_ctx *ctx, ui_tree_node parent, map_id id, bool layer_meta)
{
    enum map_kind kind = map_id_kind(id);
    enum path_limit_level lim = (kind == map_kind_path || kind == map_kind_wall)
        ? editor_entity_limit(id, nullptr) : path_limit_ok;
    enum icon_id badge = (lim != path_limit_ok) ? icon_warn : icon_nil;
    struct rgba badge_tint = (lim == path_limit_over) ? ui_st.status.error
        : ((lim == path_limit_warn) ? ui_st.status.warn : rgba_nil());

    char meta_buf[32] = {0};
    const char *meta = nullptr;
    if (layer_meta) {
        const struct map_layer *lyr = map_layer_c(
                ctx->m, map_entity_layer_id(ctx->m, id), nullptr);
        if (lyr) {
            if (lyr->slot > 0) {
                snprintf(meta_buf, sizeof(meta_buf), "[%u]",
                        lyr->slot == 10 ? 0U : lyr->slot);
            }
            else {
                bool trunc = false;
                struct str pfx = editor_utf8_prefix_cp(strbuf_str(&lyr->name), 6, &trunc);
                snprintf(meta_buf, sizeof(meta_buf), "%.*s%s",
                        str_fmt(pfx), trunc ? "\xe2\x80\xa6" : "");
            }
            meta = meta_buf;
        }
    }

    ui_tree_node ix = ui_tree_index(&ctx->st->ui.tree);
    struct strbuf *sb = ui_tree_add_opts(&ctx->st->ui.tree, parent, id, (struct ui_tree_add_opts) {
        .icon = select_kind_icon(kind),
        .icon_right = select_kind_icon(kind),
        .badge = badge,
        .badge_tint = badge_tint,
        .thumb = select_entity_thumb(ctx->m, ctx->db, id, &ctx->had_pending_thumbs),
        .meta = meta,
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
        if (select_tree_area_matches(ctx, area)) arr_push(&matches, area);
    }
    if (!matches.len) return;

    select_tree_ensure_open(st, select_tree_areas_group);
    ui_tree_node grp_node = ui_tree_index(&st->ui.tree);
    struct strbuf *gsb = ui_tree_add_opts(&st->ui.tree, ui_tree_node_nil, select_tree_areas_group,
            (struct ui_tree_add_opts) { .icon = icon_polygon });
    strbuf_set_cstr(gsb, "Areas");

    for (size_t i = 0; i < matches.len; ++i) {
        const struct map_area *area = matches.v[i];
        const struct map_area_geom *geom = editor_active
            ? editor_cache_area_geom(editor_active, area, editor_curve_canvas_tol) : nullptr;
        bool has_err = geom && geom->has_error;
        bool area_hit = select_tree_matches_query(ctx->m, ctx->db, area->id, ctx->query);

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
            if (!select_tree_area_op_matches(ctx, op, area_hit)) continue;
            bool has_portals = select_tree_collect_host_portals(ctx, op->id, true);
            if (has_portals) select_tree_ensure_open(st, op->id);
            ui_tree_node op_node = ui_tree_index(&st->ui.tree);
            struct strbuf *osb = ui_tree_add_opts(&st->ui.tree, area_node, op->id,
                    (struct ui_tree_add_opts) {
                        .icon = area_op_kind_icon(op->kind),
                        .icon_right = area_op_kind_icon(op->kind),
                        .thumb = select_entity_thumb(
                                ctx->m, ctx->db, op->id, &ctx->had_pending_thumbs),
                    });
            select_entity_format_name(ctx->m, ctx->db, op->id, osb);
            st->shown.ops++;

            if (!has_portals) continue;
            for (size_t pi = 0; pi < ctx->anchored.len; ++pi) {
                map_id pid = ctx->anchored.v[pi]->id;
                if (select_tree_item_matches(ctx, pid))
                    (void) select_tree_add_entity(ctx, op_node, pid, false);
            }
        }
    }
}

static void select_tree_add_group_rec(
        struct select_tree_ctx *ctx, ui_tree_node parent,
        map_id gid, uint32_t depth, bool parent_hit)
{
    if (depth >= map_group_max_depth) return;
    const struct map_group *g = map_group_get_c(ctx->m, gid);
    if (!g || !select_tree_group_matches(ctx, gid, depth, parent_hit)) return;

    select_tree_ensure_open(ctx->st, gid);
    char meta_buf[16] = {0};
    snprintf(meta_buf, sizeof(meta_buf), "%zu", g->members.len);

    ui_tree_node gnode = ui_tree_index(&ctx->st->ui.tree);
    struct strbuf *gsb = ui_tree_add_opts(&ctx->st->ui.tree, parent, gid,
            (struct ui_tree_add_opts) { .icon = icon_folder, .meta = meta_buf });
    select_entity_format_name(ctx->m, ctx->db, gid, gsb);
    ctx->st->shown.items++;

    bool hit = parent_hit || !ctx->query.len ||
        select_tree_matches_query(ctx->m, ctx->db, gid, ctx->query);
    for (size_t i = 0; i < g->members.len; ++i) {
        map_id mid = g->members.v[i];
        if (map_id_kind(mid) == map_kind_group) {
            select_tree_add_group_rec(ctx, gnode, mid, depth + 1, hit);
            continue;
        }
        bool is_light = (map_id_kind(mid) == map_kind_light);
        if (!is_light &&
            !select_tree_layer_in_scope(ctx->st, ctx->lvl, map_entity_layer_id(ctx->m, mid)))
            continue;
        if (!hit && !select_tree_matches_query(ctx->m, ctx->db, mid, ctx->query)) continue;
        (void) select_tree_add_entity(ctx, gnode, mid, !is_light);
    }
}

static void select_tree_sync_groups(struct select_tree_ctx *ctx)
{
    struct select_tool *st = ctx->st;
    if ((st->kind_mask & select_kind_group) == 0 || !ctx->lvl->groups.len) return;

    locus_cleanup(arr_cleanup) map_id_arr matches = {0};
    for (size_t i = 0; i < ctx->lvl->groups.len; ++i) {
        const struct map_group *g = &ctx->lvl->groups.v[i];
        if (g->group_id == map_id_nil && select_tree_group_matches(ctx, g->id, 0, false))
            arr_push(&matches, g->id);
    }
    if (!matches.len) return;

    select_tree_ensure_open(st, select_tree_groups_group);
    ui_tree_node top_node = ui_tree_index(&st->ui.tree);
    struct strbuf *sb = ui_tree_add_opts(&st->ui.tree, ui_tree_node_nil, select_tree_groups_group,
            (struct ui_tree_add_opts) { .icon = icon_folder });
    strbuf_set_cstr(sb, "Groups");

    for (size_t i = 0; i < matches.len; ++i)
        select_tree_add_group_rec(ctx, top_node, matches.v[i], 0, false);
}

static void select_tree_sync_lights(struct select_tree_ctx *ctx)
{
    struct select_tool *st = ctx->st;
    if ((st->kind_mask & select_kind_light) == 0 || !ctx->lvl->lights.len) return;

    locus_cleanup(arr_cleanup) map_id_arr matches = {0};
    for (size_t i = 0; i < ctx->lvl->lights.len; ++i) {
        const struct map_light *l = &ctx->lvl->lights.v[i];
        if (l->group_id == map_id_nil &&
            select_tree_matches_query(ctx->m, ctx->db, l->id, ctx->query))
            arr_push(&matches, l->id);
    }
    if (!matches.len) return;

    select_tree_ensure_open(st, select_tree_lights_group);
    ui_tree_node top_node = ui_tree_index(&st->ui.tree);
    struct strbuf *sb = ui_tree_add_opts(&st->ui.tree, ui_tree_node_nil, select_tree_lights_group,
            (struct ui_tree_add_opts) { .icon = icon_light });
    strbuf_set_cstr(sb, "Lights");

    for (size_t i = 0; i < matches.len; ++i)
        (void) select_tree_add_entity(ctx, top_node, matches.v[i], false);
}

static bool select_tree_layer_has_matches(
        struct select_tree_ctx *ctx, const struct map_layer *lyr)
{
    bool show_area_ptls = (ctx->st->kind_mask & select_kind_area) == 0 &&
                          (ctx->st->kind_mask & select_kind_portal) != 0;
    for (size_t ii = lyr->items.len; ii > 0; --ii) {
        map_id id = lyr->items.v[ii - 1U];
        if (map_entity_group_id(ctx->m, id) == map_id_nil &&
            select_tree_item_matches(ctx, id))
            return true;
        if (!select_tree_collect_host_portals(ctx, id, show_area_ptls)) continue;

        for (size_t pi = 0; pi < ctx->anchored.len; ++pi) {
            map_id pid = ctx->anchored.v[pi]->id;
            if (map_entity_group_id(ctx->m, pid) == map_id_nil &&
                select_tree_item_matches(ctx, pid))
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
    if (ctx->query.len && !select_tree_layer_has_matches(ctx, lyr)) return;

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
    for (size_t ii = lyr->items.len; ii > 0; --ii) {
        map_id id = lyr->items.v[ii - 1U];
        bool ungrouped = (map_entity_group_id(ctx->m, id) == map_id_nil);
        bool show_item = ungrouped && select_tree_item_matches(ctx, id);
        bool has_portals = select_tree_collect_host_portals(ctx, id, show_area_ptls);
        if (show_item && has_portals) select_tree_ensure_open(st, id);

        ui_tree_node item_node = show_item
            ? select_tree_add_entity(ctx, lyr_node, id, false)
            : ui_tree_node_nil;

        if (!has_portals) continue;
        ui_tree_node p_parent = show_item ? item_node : lyr_node;
        for (size_t pi = 0; pi < ctx->anchored.len; ++pi) {
            map_id pid = ctx->anchored.v[pi]->id;
            if (map_entity_group_id(ctx->m, pid) == map_id_nil &&
                select_tree_item_matches(ctx, pid))
                (void) select_tree_add_entity(ctx, p_parent, pid, false);
        }
    }
}

static bool select_tree_cache_stale(const struct select_tool *st)
{
    struct assets_db *db = session_assets_db();
    uint64_t tex_gen = db ? assets_db_tex_gen(db) : 0U;
    bool stale_thumbs = st->tree_cache.had_pending_thumbs &&
                        (tex_gen != st->tree_cache.tex_gen || !(db && assets_db_pending(db)));
    const struct map *m = session_map();
    return stale_thumbs ||
           (m && !select_tool_is_dragging(st) &&
            st->tree_cache.valid && st->tree_cache.edit_gen != m->edit_gen);
}

static void select_tree_sync(struct select_tool *st)
{
    bool tree_visible = chrome_slot(chrome_slot_left) == chrome_view_tool
        && session_tool() == session_tool_select
        && ui_tabs_selected(&st->ui.tabs) == select_tab_objects;
    if (!tree_visible) {
        st->tree_cache.dirty = true;
        return;
    }

    const struct map *m = session_map();
    if (m != st->last_map) {
        hset_clear(st->seen_nodes);
        hset_clear(st->ui.tree.open);
        st->last_map = m;
        st->tree_cache.valid = false;
    }
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) {
        st->tree_cache.valid = false;
        return;
    }

    struct assets_db *db = session_assets_db();
    uint64_t assets_gen = db ? assets_db_gen(db) : 0U;
    uint64_t single_sel = (session_select_count() == 1) ? session_select_ids()[0] : 0;

    bool cache_hit = st->tree_cache.valid
        && !select_tree_cache_stale(st)
        && st->tree_cache.m == m
        && st->tree_cache.lvl_id == lvl->id
        && st->tree_cache.tree_gen == m->tree_gen
        && st->tree_cache.assets_gen == assets_gen
        && st->tree_cache.kind_mask == st->kind_mask
        && st->tree_cache.layer_scope == st->layer_scope
        && str_eq(strbuf_str(&st->tree_cache.search), strbuf_str(&st->ui.search.buf));

    strbuf_set(&st->search_last, strbuf_str(&st->ui.search.buf));
    st->tree_cache.dirty = false;

    if (cache_hit) {
        if (single_sel) (void) ui_tree_select(&st->ui.tree, single_sel);
        else            ui_tree_deselect(&st->ui.tree);
        ui_tree_set_multi(&st->ui.tree, session_select_ids(), session_select_count());
    }
    else {
        st->shown = (typeof(st->shown)) {0};
        locus_cleanup(select_tree_ctx_free) struct select_tree_ctx ctx = {
            .st = st, .m = m, .lvl = lvl,
            .db = db,
            .query = str_trim(strbuf_str(&st->ui.search.buf)),
        };

        ui_tree_rebuild(&st->ui.tree, single_sel, true) {
            select_tree_sync_areas(&ctx);
            select_tree_sync_groups(&ctx);
            select_tree_sync_lights(&ctx);
            for (size_t vis = 0; vis < lvl->layers.len; ++vis) {
                const struct map_layer *lyr = &lvl->layers.v[lvl->layers.len - 1U - vis];
                select_tree_sync_layer(&ctx, lyr);
            }
        }

        ui_tree_set_multi(&st->ui.tree, session_select_ids(), session_select_count());
        st->tree_cache.m = m;
        st->tree_cache.lvl_id = lvl->id;
        st->tree_cache.tree_gen = m->tree_gen;
        st->tree_cache.edit_gen = m->edit_gen;
        st->tree_cache.assets_gen = assets_gen;
        st->tree_cache.tex_gen = db ? assets_db_tex_gen(db) : 0U;
        st->tree_cache.had_pending_thumbs = ctx.had_pending_thumbs;
        st->tree_cache.kind_mask = st->kind_mask;
        st->tree_cache.layer_scope = st->layer_scope;
        strbuf_set(&st->tree_cache.search, strbuf_str(&st->ui.search.buf));
        st->tree_cache.valid = true;
    }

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
    struct bbox eb = map_entity_bounds(m, ent_id);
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

static void select_tree_handle_header_click(
        struct select_tool *st, const struct map *m, uint64_t raw_id)
{
    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (!lvl) return;
    locus_cleanup(select_tree_ctx_free) struct select_tree_ctx ctx = {
        .st = st, .m = m, .lvl = lvl,
        .db = session_assets_db(),
        .query = str_trim(strbuf_str(&st->ui.search.buf)),
    };
    locus_cleanup(arr_cleanup) map_id_arr ids = {0};
    if (raw_id == select_tree_areas_group)       select_tree_collect_areas(&ctx, &ids);
    else if (raw_id == select_tree_groups_group) select_tree_collect_top_groups(&ctx, &ids);
    else if (raw_id == select_tree_lights_group) select_tree_collect_lights(&ctx, &ids);
    else select_tree_collect_filtered_unlocked(st, m, (map_id) raw_id, ctx.query, &ids);
    session_select_set(ids.v, ids.len);
    st->last_tree_anchor = map_id_nil;
}

static void select_tree_collect_drag_ids(
        const struct map *m, uint64_t src_user, map_id_arr *out)
{
    if (!m || !src_user ||
        src_user == select_tree_areas_group ||
        src_user == select_tree_groups_group ||
        src_user == select_tree_lights_group)
        return;

    map_id src_id = (map_id) src_user;
    if (map_id_kind(src_id) == map_kind_layer) return;
    if (!session_entity_is_movable_layer_item(m, src_id) || !editor_entity_unlocked(m, src_id))
        return;

    if (session_is_selected(src_id)) {
        const struct map_level *lvl = map_active_level_c(m);
        if (!lvl) return;
        for (size_t li = 0; li < lvl->layers.len; ++li) {
            const struct map_layer *lyr = &lvl->layers.v[li];
            if (lyr->locked) continue;
            for (size_t ii = 0; ii < lyr->items.len; ++ii) {
                map_id id = lyr->items.v[ii];
                if (session_is_selected(id) && session_entity_is_movable_layer_item(m, id))
                    arr_push(out, id);
            }
        }
        return;
    }

    arr_push(out, src_id);
}

static bool select_tree_resolve_drop_target(
        const struct map *m, struct ui_tree_drop drop,
        map_id *out_layer_id, size_t *out_insert_ix)
{
    if (!m || !drop.dst_user ||
        drop.dst_user == select_tree_areas_group ||
        drop.dst_user == select_tree_groups_group ||
        drop.dst_user == select_tree_lights_group)
        return false;

    map_id dst_id = (map_id) drop.dst_user;
    if (map_id_kind(dst_id) == map_kind_layer) {
        const struct map_layer *lyr = map_layer_c(m, dst_id, nullptr);
        if (!lyr) return false;
        if (lyr->locked) { chrome_log(st_warn, "Target layer is locked"); return false; }
        *out_layer_id = dst_id;
        *out_insert_ix = SIZE_MAX;
        return true;
    }

    if (drop.pos == ui_tree_drop_into) return false;
    if (map_entity_group_id(m, dst_id) != map_id_nil) return false;
    enum map_kind dk = map_id_kind(dst_id);
    if (dk == map_kind_area || dk == map_kind_area_op || dk == map_kind_group)
        return false;

    map_id lid = map_entity_layer_id(m, dst_id);
    const struct map_layer *lyr = lid ? map_layer_c(m, lid, nullptr) : nullptr;
    if (!lyr) return false;
    if (lyr->locked) { chrome_log(st_warn, "Target layer is locked"); return false; }

    for (size_t di = 0; di < lyr->items.len; ++di) {
        if (lyr->items.v[di] != dst_id) continue;
        *out_layer_id = lid;
        *out_insert_ix = (drop.pos == ui_tree_drop_before) ? (di + 1U) : di;
        return true;
    }
    return false;
}

static void select_tree_handle_drop(
        const struct map *m, struct ui_tree_drop drop)
{
    locus_cleanup(arr_cleanup) map_id_arr drag_ids = {0};
    select_tree_collect_drag_ids(m, drop.src_user, &drag_ids);
    if (!drag_ids.len) return;

    map_id target_layer_id = map_id_nil;
    size_t insert_ix = 0;
    if (!select_tree_resolve_drop_target(m, drop, &target_layer_id, &insert_ix))
        return;

    (void) session_move_entities_to_layer_pos(
            drag_ids.v, drag_ids.len, target_layer_id, insert_ix);
}

static void select_tree_event(struct select_tool *st)
{
    (void) ui_input_poll(&st->ui.search);
    if (!str_eq(strbuf_str(&st->ui.search.buf), strbuf_str(&st->search_last)) ||
        select_tree_cache_stale(st))
    {
        select_tree_sync(st);
    }

    const struct map *m = session_map();
    if (ui_button_event(&st->ui.sel.all)) {
        locus_cleanup(arr_cleanup) map_id_arr ids = {0};
        struct str query = str_trim(strbuf_str(&st->ui.search.buf));
        select_tree_collect_filtered_unlocked(st, m, map_id_nil, query, &ids);
        session_select_set(ids.v, ids.len);
    }
    if (ui_button_event(&st->ui.sel.clear)) session_select_clear();

    uint64_t key_or_btn = ui_tree_event(&st->ui.tree);
    struct ui_tree_drop drop = {0};
    if (ui_tree_dropped(&st->ui.tree, &drop)) {
        select_tree_handle_drop(m, drop);
        return;
    }
    uint64_t clicked = ui_tree_clicked(&st->ui.tree);
    enum ev_mods mods = ui_tree_click_mods(&st->ui.tree);
    bool activated = ui_tree_activated(&st->ui.tree);

    if (clicked) {
        if (clicked == select_tree_areas_group || clicked == select_tree_groups_group ||
            clicked == select_tree_lights_group || map_id_kind((map_id) clicked) == map_kind_layer)
        {
            select_tree_handle_header_click(st, m, clicked);
            return;
        }

        map_id raw_id = (map_id) clicked;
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
        key_or_btn != select_tree_groups_group &&
        key_or_btn != select_tree_lights_group &&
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
