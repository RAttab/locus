/* session.c
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state & tables
// -----------------------------------------------------------------------------

static const struct session_tool_info session_tools[session_tool_len] = {
    [session_tool_select] = { session_assets_ctx_nil,    asset_kind_nil,    false },
    [session_tool_area]   = { session_assets_ctx_nil,    asset_kind_nil,    false },
    [session_tool_brush]  = { session_assets_ctx_brush,  asset_kind_floor,  true  },
    [session_tool_path]   = { session_assets_ctx_path,   asset_kind_path,   true  },
    [session_tool_wall]   = { session_assets_ctx_wall,   asset_kind_wall,   true  },
    [session_tool_portal] = { session_assets_ctx_portal, asset_kind_portal, true  },
    [session_tool_object] = { session_assets_ctx_object, asset_kind_object, true  },
    [session_tool_text]   = { session_assets_ctx_nil,    asset_kind_nil,    false },
    [session_tool_light]  = { session_assets_ctx_light,  asset_kind_light,  false },
};

struct session_export_state
{
    bool has_opts;
    struct strbuf preset;
    struct io_print_opts opts;
};

static void session_export_state_free(struct session_export_state *st)
{
    if (!st) return;
    strbuf_free(&st->preset);
    *st = (struct session_export_state) {0};
}

static void session_export_state_clear(struct session_export_state *st)
{
    st->has_opts = false;
    strbuf_clear(&st->preset);
    st->opts = (struct io_print_opts) {0};
}

static void session_export_state_copy(
        struct session_export_state *dst, const struct session_export_state *src)
{
    dst->has_opts = src->has_opts;
    strbuf_set(&dst->preset, strbuf_str(&src->preset));
    dst->opts = src->opts;
}

static bool session_export_state_eq(
        const struct session_export_state *a, const struct session_export_state *b)
{
    if (a->has_opts != b->has_opts) return false;
    if (!str_eq(strbuf_str(&a->preset), strbuf_str(&b->preset))) return false;
    return !a->has_opts || io_print_opts_eq(&a->opts, &b->opts);
}

struct session_delta_snap
{
    bool active;
    size_t len;
    enum session_light_domain domains;
    struct session_light_edit entries[64];
};

static struct
{
    bool init;
    bool user_cfg;
    struct strbuf cfg_path;
    void (*on_change)(uint32_t topics, void *ctx);
    void *ctx;

    struct map *map;
    struct hist_tree *hist;
    struct map_preset_cfg presets;
    struct map_light_preset_cfg light_presets;
    struct io_export_preset_cfg export_presets;
    struct map_palette_cfg palettes;
    map_layer_def_arr default_layers;
    struct map_prefs_cfg prefs;
    map_id_arr sel;

    enum session_tool tool;

    struct
    {
        bool snap;
        bool grid;
        bool lighting;
        bool ruler;
        bool coords_on_cursor;
        bool highlight_active;
    } toggles;

    struct rect canvas_rect;
    struct { struct pt center; double zoom; } cam;
    struct { struct pt world; bool in_canvas; } cursor;

    struct
    {
        struct assets_db *db;
        uint32_t last_db_gen;
        enum session_assets_ctx ctx;
        enum asset_kind default_kind;
        asset_id selected;

        struct
        {
            enum session_pick_kind kind;
            uint64_t gen;
            map_id level_id;
            map_id op_id;
            enum asset_kind ent_kind;
            map_id_arr entity_ids;
            asset_id asset_id;
            asset_id initial_asset;
            struct strbuf uri;
            struct strbuf name;
            struct strbuf target_label;
            uint32_t w, h;
            double scale;
            struct rgba tint;
            bool has_asset;
            struct map_asset_ref linked_asset;
            map_scatter_entry_arr palette;
            arr(asset_id) stamp_set;
        } pick;
    } assets;

    struct
    {
        struct strbuf path;
        struct { struct session_export_state cur, saved; } export_cfg;
        struct { bool cur, saved; } portable;
        io_embed_asset_arr embeds;
    } file;

    struct
    {
        struct map_bundle bundle;
        map_id level_id;
    } clipboard;
    arr(asset_id) stamp_set;

    struct
    {
        bool active;
        bool dirty;
        map_id layer_id;
        struct { map_id id; struct map_brush snap; } created;
        arr(struct session_brush_stroke_target {
            map_id brush_id;
            struct map_brush_stroke stroke;
        }) targets;
    } brush_stroke;

    struct
    {
        struct session_light_edit entries[64];
        size_t len;
        enum session_light_domain domains;
        struct session_delta_snap push_mark, tx_mark;
    } delta;

    struct
    {
        map_id ids[64];
        size_t len;
        bool overflow;
    } val;
} sess = {0};

static void session_pick_clear(void);
static void session_pick_record_light_edit(void);
static void session_restore_tool_assets_ctx(void);
static void session_mount_file_embeds(void);
static void session_brush_stroke_cancel_impl(bool emit);

void session_clear_dirty(void)
{
    sess.delta.len = 0;
    sess.delta.domains = session_light_dom_none;
    sess.delta.push_mark = (struct session_delta_snap) {0};
    sess.delta.tx_mark = (struct session_delta_snap) {0};
}

static struct session_delta_snap session_delta_capture(void)
{
    struct session_delta_snap s = {
        .active = true,
        .len = sess.delta.len,
        .domains = sess.delta.domains,
    };
    if (s.len > 0)
        memcpy(s.entries, sess.delta.entries, s.len * sizeof(s.entries[0]));
    return s;
}

static void session_delta_restore(struct session_delta_snap *s)
{
    if (!s->active) return;
    sess.delta.len = s->len;
    sess.delta.domains = s->domains;
    if (s->len > 0)
        memcpy(sess.delta.entries, s->entries, s->len * sizeof(sess.delta.entries[0]));
    *s = (struct session_delta_snap) {0};
}

static void session_delta_mark_begin(void)
{
    if (!sess.delta.push_mark.active)
        sess.delta.push_mark = session_delta_capture();
}

const struct session_light_edit *session_light_edits(size_t *out_len)
{
    if (out_len) *out_len = sess.delta.len;
    return sess.delta.entries;
}

enum session_light_domain session_light_domains(void)
{
    return sess.delta.domains;
}

static void session_val_reset(void)
{
    sess.val.len = 0;
    sess.val.overflow = false;
}

static void session_val_track(map_id id)
{
    if (!id || sess.val.overflow) return;
    for (size_t i = 0; i < sess.val.len; ++i) {
        if (sess.val.ids[i] == id) return;
    }
    if (sess.val.len < array_len(sess.val.ids))
        sess.val.ids[sess.val.len++] = id;
    else
        sess.val.overflow = true;
}

static void session_record_light_edit(struct session_light_edit ed)
{
    if (ed.domains == session_light_dom_none) return;
    if ((ed.domains & session_light_dom_global) && ed.level_id == map_id_nil) {
        sess.delta.entries[0] = (struct session_light_edit) {
            .level_id = map_id_nil,
            .domains = sess.delta.domains | ed.domains | session_light_dom_global,
            .inf_height = true,
            .max_h = INFINITY,
            .box = bbox_nil(),
        };
        sess.delta.len = 1;
        sess.delta.domains = sess.delta.entries[0].domains;
        return;
    }

    sess.delta.domains |= ed.domains;
    if (sess.delta.len > 0) {
        struct session_light_edit *last = &sess.delta.entries[sess.delta.len - 1];
        if (last->level_id == ed.level_id && last->domains == ed.domains) {
            last->inf_height |= ed.inf_height;
            if (ed.max_h > last->max_h) last->max_h = ed.max_h;
            last->box = (bbox_is_nil(last->box) || bbox_is_nil(ed.box))
                ? bbox_nil() : bbox_union(last->box, ed.box);
            return;
        }
    }

    if (sess.delta.len >= array_len(sess.delta.entries)) {
        sess.delta.entries[0] = (struct session_light_edit) {
            .level_id = map_id_nil,
            .domains = sess.delta.domains | session_light_dom_global,
            .inf_height = true,
            .max_h = INFINITY,
            .box = bbox_nil(),
        };
        sess.delta.len = 1;
        sess.delta.domains = sess.delta.entries[0].domains;
        return;
    }

    sess.delta.entries[sess.delta.len++] = ed;
}

static enum session_light_domain session_light_caster_dom(
        const struct map *m, map_id layer_id, float *out_h, bool *out_inf)
{
    const struct map_layer *l = map_layer_c(m, layer_id, nullptr);
    if (l && l->visible && l->printable) {
        float h = 0.0f;
        if (map_light_resolve_height(l->shadow_h, &h)) {
            if (isinf(h)) {
                if (out_inf) *out_inf = true;
            }
            else if (out_h && h > *out_h) {
                *out_h = h;
            }
            return session_light_dom_heights | session_light_dom_albedo;
        }
    }
    return session_light_dom_albedo;
}

static void session_record_caster_light_edit(map_id layer_id, struct bbox box)
{
    float mh = 0.0f;
    bool inf = false;
    enum session_light_domain dom = session_light_caster_dom(
            sess.map, layer_id, &mh, &inf);
    session_record_light_edit((struct session_light_edit) {
        .level_id = map_entity_level_id(sess.map, layer_id),
        .domains = dom,
        .inf_height = inf,
        .max_h = mh,
        .box = box,
    });
}

static void session_resolve_wall_height(
        const struct map_layer *l, enum map_wall_height wall_h,
        float *out_h, bool *out_inf)
{
    if (!l || !l->visible || !l->printable) return;
    if (wall_h == map_wall_height_infinite || isinf(l->shadow_h)) {
        if (out_inf) *out_inf = true;
        return;
    }
    float h = locus_max(0.0f, (float) l->shadow_h);
    if (out_h && h > *out_h) *out_h = h;
}

static enum map_wall_height session_portal_wall_height(
        const struct map *m, const struct map_portal *p)
{
    if (!p || p->host.id == map_id_nil) return map_wall_height_layer;
    enum map_kind hk = map_id_kind(p->host.id);
    if (hk == map_kind_wall) {
        const struct map_wall *w = map_wall_get_c(m, p->host.id);
        return w ? w->style.light.height : map_wall_height_layer;
    }
    if (hk == map_kind_area_op) {
        const struct map_area_op *op = map_area_op_get_c(m, p->host.id, nullptr);
        return (op && op->kind == map_area_op_wall)
            ? op->wall.light.height : map_wall_height_layer;
    }
    return map_wall_height_layer;
}

static enum session_light_domain session_light_wall_dom(
        const struct map *m, map_id layer_id, enum map_wall_height wall_h,
        bool albedo, float *out_h, bool *out_inf)
{
    const struct map_layer *l = map_layer_c(m, layer_id, nullptr);
    enum session_light_domain dom = albedo ? session_light_dom_albedo : session_light_dom_none;
    if (l && l->visible && l->printable) {
        dom |= session_light_dom_walls;
        session_resolve_wall_height(l, wall_h, out_h, out_inf);
    }
    return dom;
}

static enum session_light_domain session_light_area_dom(
        const struct map *m, const struct map_area *area, float *out_h, bool *out_inf)
{
    enum session_light_domain dom = session_light_dom_albedo;
    if (area->roofed) dom |= session_light_dom_roof;
    for (size_t i = 0; i < area->ops.len; ++i) {
        const struct map_area_op *op = &area->ops.v[i];
        const struct map_layer *l = map_layer_c(m, op->layer_id, nullptr);
        if (!l || !l->visible || !l->printable) continue;
        if (op->kind == map_area_op_wall) {
            dom |= session_light_dom_walls;
            session_resolve_wall_height(l, op->wall.light.height, out_h, out_inf);
        }
        else if (op->kind == map_area_op_path || op->kind == map_area_op_scatter) {
            float h = 0.0f;
            if (map_light_resolve_height(l->shadow_h, &h)) {
                dom |= session_light_dom_heights;
                if (isinf(h)) *out_inf = true;
                else if (h > *out_h) *out_h = h;
            }
        }
    }
    return dom;
}

static enum session_light_domain session_light_area_op_dom(
        const struct map *m, const struct map_area_op *op, float *out_h, bool *out_inf)
{
    if (op->kind == map_area_op_wall)
        return session_light_wall_dom(m, op->layer_id, op->wall.light.height, true, out_h, out_inf);
    if (op->kind == map_area_op_floor)
        return session_light_dom_albedo;
    return session_light_caster_dom(m, op->layer_id, out_h, out_inf);
}

static struct bbox session_light_reach_box(const struct map_light *l)
{
    double r = f64_pos_or((double) l->radius.outer, 0.0);
    struct bbox mb = map_light_bounds(l);
    struct bbox lb = make_bbox(l->pos.x - r, l->pos.y - r, l->pos.x + r, l->pos.y + r);
    return bbox_valid(mb) ? bbox_union(mb, lb) : lb;
}

static struct bbox session_bbox_union_opt(struct bbox a, struct bbox b)
{
    if (bbox_is_nil(a)) return b;
    if (bbox_is_nil(b)) return a;
    return bbox_union(a, b);
}

static struct bbox session_portal_light_bounds(
        const struct map *m, const struct map_portal *p)
{
    if (!m || !p) return bbox_nil();

    struct map_wall host_tmp = {0};
    const struct map_wall *host = nullptr;
    if (p->host.id != map_id_nil &&
        !map_resolve_portal_host(m, p, &host_tmp, &host))
        return bbox_nil();

    struct bbox bb = map_portal_bounds(p, host);
    if (!bbox_valid(bb)) return bbox_nil();
    if (!host) return bb;

    struct map_portal base_p = *p;
    base_p.host.offset = 0.0;
    base_p.scale *= p->cut.enabled ? locus_max(1.0, p->cut.scale) : 1.0;
    struct bbox cut_bb = map_portal_bounds(&base_p, host);
    if (bbox_valid(cut_bb))
        bb = bbox_union(bb, bbox_pad(cut_bb, 0.5 * map_wall_thickness(host)));
    return bb;
}

static void session_collect_portals_bounds(
        const struct map *m, const map_portal_ref_arr *refs, struct bbox *io_box)
{
    for (size_t i = 0; i < refs->len; ++i) {
        struct bbox pbb = session_portal_light_bounds(m, refs->v[i]);
        if (bbox_valid(pbb) && !bbox_is_nil(pbb))
            *io_box = session_bbox_union_opt(*io_box, pbb);
    }
}

static struct bbox session_ent_light_bounds(const struct map *m, map_id id)
{
    enum map_kind kind = map_entity_kind(m, id);
    if (kind == map_kind_light) {
        const struct map_light *l = map_light_get_c(m, id);
        return l ? session_light_reach_box(l) : map_entity_bounds(m, id);
    }
    if (kind == map_kind_portal) {
        const struct map_portal *p = map_portal_get_c(m, id);
        return p ? session_portal_light_bounds(m, p) : bbox_nil();
    }

    struct bbox bb = map_entity_bounds(m, id);
    if (kind == map_kind_wall) {
        locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
        map_wall_portals_collect(m, id, &anchored);
        session_collect_portals_bounds(m, &anchored, &bb);
    }
    else if (kind == map_kind_area) {
        const struct map_area *area = map_area_get_c(m, id);
        if (area) {
            for (size_t i = 0; i < area->ops.len; ++i) {
                struct bbox obb = map_area_op_bounds(area, &area->ops.v[i]);
                if (bbox_valid(obb) && !bbox_is_nil(obb))
                    bb = session_bbox_union_opt(bb, obb);
            }
        }
        locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
        map_area_portals_collect(m, id, &anchored);
        session_collect_portals_bounds(m, &anchored, &bb);
    }
    else if (kind == map_kind_area_op) {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        if (op && op->kind == map_area_op_wall) {
            locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
            map_host_portals_collect(m, id, 0, &anchored);
            session_collect_portals_bounds(m, &anchored, &bb);
        }
    }
    return bb;
}

static bool session_capture_ent_light_edit(
        const struct map *m, map_id id, struct bbox opt_box,
        struct session_light_edit *out)
{
    *out = (struct session_light_edit) {0};
    if (!m || !id) return false;
    enum map_kind kind = map_entity_kind(m, id);
    if (kind == map_kind_nil) return false;

    map_id lvl_id = map_entity_level_id(m, id);
    struct bbox box = bbox_is_nil(opt_box) ? session_ent_light_bounds(m, id) : opt_box;
    float mh = 0.0f;
    bool inf = false;
    enum session_light_domain dom = session_light_dom_none;

    switch (kind)
    {
    case map_kind_brush:
    case map_kind_path:
    case map_kind_object: {
        dom = session_light_caster_dom(m, map_entity_layer_id(m, id), &mh, &inf);
        break;
    }
    case map_kind_wall: {
        const struct map_wall *w = map_wall_get_c(m, id);
        enum map_wall_height wh = w ? w->style.light.height : map_wall_height_layer;
        dom = session_light_wall_dom(m, map_entity_layer_id(m, id), wh, true, &mh, &inf);
        break;
    }
    case map_kind_portal: {
        const struct map_portal *p = map_portal_get_c(m, id);
        enum map_wall_height wh = session_portal_wall_height(m, p);
        dom = session_light_wall_dom(m, map_entity_layer_id(m, id), wh, true, &mh, &inf);
        break;
    }
    case map_kind_text: {
        dom = session_light_dom_albedo;
        break;
    }
    case map_kind_light: {
        dom = session_light_dom_lights;
        break;
    }
    case map_kind_area: {
        const struct map_area *a = map_area_get_c(m, id);
        if (a) dom = session_light_area_dom(m, a, &mh, &inf);
        break;
    }
    case map_kind_area_op: {
        const struct map_area_op *op = map_area_op_get_c(m, id, nullptr);
        if (op) dom = session_light_area_op_dom(m, op, &mh, &inf);
        break;
    }
    default: { break; }
    }

    if (dom == session_light_dom_none) return false;
    *out = (struct session_light_edit) {
        .level_id = lvl_id,
        .domains = dom,
        .inf_height = inf,
        .max_h = mh,
        .box = box,
    };
    return true;
}

static void session_record_ent_light_edit(
        const struct map *m, map_id id, struct bbox opt_box)
{
    if (!m || !id) return;
    if (map_entity_kind(m, id) == map_kind_group) {
        locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
        map_group_collect_leaves(m, id, &leaves);
        for (size_t i = 0; i < leaves.len; ++i)
            session_record_ent_light_edit(m, leaves.v[i], bbox_nil());
        return;
    }

    struct session_light_edit ed = {0};
    if (session_capture_ent_light_edit(m, id, opt_box, &ed))
        session_record_light_edit(ed);
}

static void session_record_ent_light_merge(
        const struct session_light_edit *prev, const struct map *m, map_id id)
{
    struct session_light_edit next = {0};
    bool has_next = session_capture_ent_light_edit(m, id, bbox_nil(), &next);
    if (!has_next && prev->domains == session_light_dom_none) return;
    if (!has_next) {
        session_record_light_edit(*prev);
        return;
    }
    if (prev->domains == session_light_dom_none) {
        session_record_light_edit(next);
        return;
    }
    session_record_light_edit((struct session_light_edit) {
        .level_id = next.level_id ? next.level_id : prev->level_id,
        .domains = prev->domains | next.domains,
        .inf_height = prev->inf_height || next.inf_height,
        .max_h = locus_max(prev->max_h, next.max_h),
        .box = (bbox_is_nil(prev->box) || bbox_is_nil(next.box))
            ? bbox_nil() : bbox_union(prev->box, next.box),
    });
}


// -----------------------------------------------------------------------------
// internal helpers
// -----------------------------------------------------------------------------

static_assert(map_prefs_gpu_cache_auto_mb == 0U);
static_assert(map_prefs_gpu_cache_min_mb == assets_gpu_canvas_min_mb);
static_assert(map_prefs_gpu_cache_def_mb == assets_gpu_canvas_def_mb);
static_assert(map_prefs_gpu_cache_max_mb == assets_gpu_canvas_max_mb);

static uint32_t session_quality_canvas_max_px(enum map_light_quality q)
{
    switch (q)
    {
    case map_light_quality_high:   { return assets_canvas_max_px_high; }
    case map_light_quality_medium: { return assets_canvas_max_px_medium; }
    case map_light_quality_low:    { return assets_canvas_max_px_low; }
    case map_light_quality_auto:
    default:                       { return 0U; }
    }
}

static void session_sync_gpu_policy(void)
{
    if (!sess.assets.db) return;
    assets_db_set_gpu_policy(
            sess.assets.db,
            sess.prefs.gpu_cache_mb,
            session_quality_canvas_max_px(sess.prefs.light_quality));
}

static bool session_entity_on_active_level(map_id id)
{
    if (!sess.map || !id) return false;
    if (map_entity_kind(sess.map, id) == map_kind_nil) return false;
    return map_entity_level_id(sess.map, id) == sess.map->active_level;
}

static bool session_entity_locked(map_id id)
{
    if (!sess.map || !id) return true;
    enum map_kind kind = map_entity_kind(sess.map, id);
    if (kind == map_kind_nil) return true;
    if (kind == map_kind_area || kind == map_kind_light) return false;
    if (kind == map_kind_group) {
        locus_cleanup(arr_cleanup) map_id_arr leaves = {0};
        map_group_collect_leaves(sess.map, id, &leaves);
        for (size_t i = 0; i < leaves.len; ++i) {
            if (map_id_kind(leaves.v[i]) == map_kind_light) continue;
            const struct map_layer *l = map_layer_c(
                    sess.map, map_entity_layer_id(sess.map, leaves.v[i]), nullptr);
            if (!l || l->locked) return true;
        }
        return false;
    }
    const struct map_layer *l = map_layer_c(
            sess.map, map_entity_layer_id(sess.map, id), nullptr);
    return !l || l->locked;
}

static bool session_prune_selection_internal(void)
{
    size_t write_ix = 0;
    for (size_t i = 0; i < sess.sel.len; ++i) {
        map_id id = sess.sel.v[i];
        if (session_entity_on_active_level(id))
            sess.sel.v[write_ix++] = id;
    }
    if (write_ix == sess.sel.len) return false;
    sess.sel.len = write_ix;
    return true;
}

static bool session_resolve_cfg_path(struct strbuf *out)
{
    strbuf_clear(out);
    if (!strbuf_empty(&sess.cfg_path)) {
        strbuf_set(out, strbuf_str(&sess.cfg_path));
        return true;
    }
    if (sess.user_cfg) return map_config_path(out);
    return false;
}

static void session_load_cfg(void)
{
    map_preset_cfg_default(&sess.presets);
    map_light_preset_cfg_default(&sess.light_presets);
    io_export_preset_cfg_default(&sess.export_presets);
    map_palette_cfg_default(&sess.palettes);
    map_layer_cfg_default(&sess.default_layers);
    map_prefs_cfg_default(&sess.prefs);

    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    if (session_resolve_cfg_path(&cfg_path)) {
        struct str path = strbuf_str(&cfg_path);
        (void) map_preset_cfg_load(&sess.presets, path);
        (void) map_light_preset_cfg_load(&sess.light_presets, path);
        (void) io_export_preset_cfg_load(&sess.export_presets, path);
        (void) map_palette_cfg_load(&sess.palettes, path);
        (void) map_layer_cfg_load(&sess.default_layers, path);
        (void) map_prefs_cfg_load(&sess.prefs, path);
    }
}

struct session_cfg_forms
{
    struct str presets;
    struct str layers;
    struct str prefs;
    struct str light_presets;
    struct str export_presets;
    struct str palettes;
};

static bool session_save_cfg_forms(struct session_cfg_forms forms)
{
    locus_cleanup(strbuf_free) struct strbuf cfg_path = {0};
    if (!session_resolve_cfg_path(&cfg_path)) return true;

    struct str path = strbuf_str(&cfg_path);
    locus_cleanup(strbuf_free) struct strbuf resolved = {0};
    if (!config_resolve_path(&path, &resolved)) return false;

    const struct config_splice_op ops[] = {
        { str_lit("map-presets"),    forms.presets },
        { str_lit("default-layers"), forms.layers },
        { str_lit("prefs"),          forms.prefs },
        { str_lit("light-presets"),  forms.light_presets },
        { str_lit("export-presets"), forms.export_presets },
        { str_lit("color-palettes"), forms.palettes },
    };
    return config_splice_forms(path, ops, array_len(ops));
}

static bool session_save_cfg_with(struct session_prefs_update u)
{
    const struct map_preset_cfg *presets = u.presets ? u.presets : &sess.presets;
    const map_layer_def_arr *default_layers = u.default_layers ? u.default_layers : &sess.default_layers;
    const struct map_prefs_cfg *prefs = u.prefs ? u.prefs : &sess.prefs;
    const struct map_light_preset_cfg *light_presets = u.light_presets ? u.light_presets : &sess.light_presets;
    const struct io_export_preset_cfg *export_presets = u.export_presets ? u.export_presets : &sess.export_presets;
    const struct map_palette_cfg *palettes = u.palettes ? u.palettes : &sess.palettes;

    locus_cleanup(strbuf_free) struct strbuf presets_form = {0};
    locus_cleanup(strbuf_free) struct strbuf layers_form = {0};
    locus_cleanup(strbuf_free) struct strbuf prefs_form = {0};
    locus_cleanup(strbuf_free) struct strbuf light_presets_form = {0};
    locus_cleanup(strbuf_free) struct strbuf export_presets_form = {0};
    locus_cleanup(strbuf_free) struct strbuf palettes_form = {0};
    if (!map_preset_cfg_save_mem(presets, &presets_form)) return false;
    if (!map_layer_cfg_save_mem(default_layers, &layers_form)) return false;
    if (!map_prefs_cfg_save_mem(prefs, &prefs_form)) return false;
    if (!map_light_preset_cfg_save_mem(light_presets, &light_presets_form)) return false;
    if (!io_export_preset_cfg_save_mem(export_presets, &export_presets_form)) return false;
    if (!map_palette_cfg_save_mem(palettes, &palettes_form)) return false;
    return session_save_cfg_forms((struct session_cfg_forms) {
        .presets = strbuf_str(&presets_form),
        .layers = strbuf_str(&layers_form),
        .prefs = strbuf_str(&prefs_form),
        .light_presets = strbuf_str(&light_presets_form),
        .export_presets = strbuf_str(&export_presets_form),
        .palettes = strbuf_str(&palettes_form),
    });
}

static struct map *session_alloc_default_map(void)
{
    locus_cleanup(map_preset_def_free) struct map_preset_def def =
        map_preset_cfg_resolve_default(&sess.presets);
    locus_cleanup(map_palette_free) struct map_palette pdef =
        map_palette_cfg_resolve_default(&sess.palettes);
    struct map *m = map_alloc((struct map_opts) {
        .name = str_lit("Untitled"),
        .grid = map_grid_from_preset_def(&def),
        .default_layers = sess.default_layers.v,
        .default_layers_len = sess.default_layers.len,
        .palette = &pdef,
    });

    locus_cleanup(map_light_preset_def_free) struct map_light_preset_def ldef =
        map_light_preset_cfg_resolve_default(&sess.light_presets);
    struct map_level *lvl = map_active_level(m);
    if (lvl) (void) map_level_set_lighting(m, lvl->id, &ldef.env);
    return m;
}

static void session_apply_reset_map(struct map *owned, bool emit_change)
{
    if (owned && owned == sess.map) return;

    struct map *next_map = owned ? owned : session_alloc_default_map();
    assert(map_validate(next_map));

    session_brush_stroke_cancel_impl(false);
    hist_free(sess.hist);
    map_free(sess.map);
    sess.map = next_map;
    sess.hist = hist_alloc((struct hist_opts) { .root_label = str_lit("New Map") });
    sess.clipboard.level_id = map_id_nil;
    session_export_state_clear(&sess.file.export_cfg.cur);
    session_export_state_clear(&sess.file.export_cfg.saved);

    uint32_t topics = session_topic_map_meta
        | session_topic_levels
        | session_topic_layers
        | session_topic_entities
        | session_topic_history
        | session_topic_viewport;

    if (sess.sel.len > 0) {
        arr_clear(&sess.sel);
        topics |= session_topic_selection;
    }

    if (sess.assets.pick.kind != session_pick_nil) {
        session_pick_clear();
        session_restore_tool_assets_ctx();
        topics |= session_topic_pick | session_topic_assets;
    }

    sess.cam.center = make_pt(0.5 * (double) sess.map->grid.w, 0.5 * (double) sess.map->grid.h);
    sess.cam.zoom = session_default_zoom;
    session_val_reset();
    session_clear_dirty();

    if (emit_change) session_emit(topics);
}


// -----------------------------------------------------------------------------
// lifecycle & hooks
// -----------------------------------------------------------------------------

void session_init(struct session_opts opts)
{
    assert(!sess.init);
    sess = (typeof(sess)) {
        .init = true,
        .user_cfg = opts.user_cfg,
        .on_change = opts.on_change,
        .ctx = opts.ctx,
        .tool = session_tool_select,
        .toggles = { .snap = true, .grid = true },
        .cam = { .zoom = session_default_zoom },
    };
    if (opts.cfg_path.len) strbuf_set(&sess.cfg_path, opts.cfg_path);

    session_load_cfg();
    session_apply_reset_map(nullptr, false);

    sess.assets.db = assets_db_alloc(opts.assets);
    assert(sess.assets.db);
    session_sync_gpu_policy();
    sess.assets.last_db_gen = assets_db_gen(sess.assets.db);
    if (opts.scan_async) assets_db_scan_async(sess.assets.db);
}

void session_close(void)
{
    if (!sess.init) return;

    session_brush_stroke_cancel_impl(false);
    assets_db_free(sess.assets.db);
    session_pick_clear();
    strbuf_free(&sess.assets.pick.uri);
    strbuf_free(&sess.assets.pick.name);
    strbuf_free(&sess.assets.pick.target_label);
    arr_free(&sess.sel);
    map_bundle_free(&sess.clipboard.bundle);
    arr_free(&sess.stamp_set);
    hist_free(sess.hist);
    map_free(sess.map);
    map_preset_cfg_free(&sess.presets);
    map_light_preset_cfg_free(&sess.light_presets);
    io_export_preset_cfg_free(&sess.export_presets);
    map_palette_cfg_free(&sess.palettes);
    map_layer_def_arr_free(&sess.default_layers);
    strbuf_free(&sess.file.path);
    session_export_state_free(&sess.file.export_cfg.cur);
    session_export_state_free(&sess.file.export_cfg.saved);
    io_embed_asset_arr_free(&sess.file.embeds);
    strbuf_free(&sess.cfg_path);

    sess = (typeof(sess)) {0};
}

bool session_initialized(void)
{
    return sess.init;
}

void session_emit(uint32_t topics)
{
    if (!sess.init || !topics) return;
    if (sess.on_change) sess.on_change(topics, sess.ctx);
}


// -----------------------------------------------------------------------------
// tools
// -----------------------------------------------------------------------------

const struct session_tool_info *session_tool_info(enum session_tool tool)
{
    assert(tool < session_tool_len);
    return &session_tools[tool];
}

enum session_tool session_tool(void)
{
    assert(sess.init);
    return sess.tool;
}

void session_set_tool(enum session_tool tool)
{
    assert(sess.init && tool < session_tool_len);
    uint32_t topics = 0;

    if (sess.toggles.ruler) {
        sess.toggles.ruler = false;
        topics |= session_topic_viewport;
    }
    if (sess.assets.pick.kind != session_pick_nil) {
        session_pick_record_light_edit();
        session_pick_clear();
        topics |= session_topic_pick;
    }
    if (sess.tool != tool) {
        sess.tool = tool;
        topics |= session_topic_tool;
        if (tool == session_tool_light && !sess.toggles.lighting) {
            sess.toggles.lighting = true;
            topics |= session_topic_viewport;
        }
    }
    if (topics & session_topic_pick) {
        session_restore_tool_assets_ctx();
        topics |= session_topic_assets;
    }

    session_emit(topics);
}

bool session_tool_is_asset_backed(enum session_tool tool)
{
    return session_tool_info(tool)->assets_kind != asset_kind_nil;
}


// -----------------------------------------------------------------------------
// document & config
// -----------------------------------------------------------------------------

struct map *session_map(void)             { return sess.map; }
struct hist_tree *session_hist(void)      { return sess.hist; }
bool session_dirty(void)
{
    return sess.hist && (
            hist_is_dirty(sess.hist) ||
            sess.file.portable.cur != sess.file.portable.saved ||
            !session_export_state_eq(
                    &sess.file.export_cfg.cur, &sess.file.export_cfg.saved));
}
enum map_unit_system session_unit_system(void) { return sess.presets.units; }
const struct map_preset_cfg *session_presets(void) { return &sess.presets; }
const struct map_light_preset_cfg *session_light_presets(void) { return &sess.light_presets; }
const struct io_export_preset_cfg *session_export_presets(void) { return &sess.export_presets; }
const struct map_palette_cfg *session_palettes(void) { return &sess.palettes; }
const struct map_prefs_cfg *session_prefs(void) { return &sess.prefs; }
struct rgba session_highlight_tint(void)           { return sess.prefs.highlight_tint; }
uint32_t session_gpu_cache_mb(void)                { return sess.prefs.gpu_cache_mb; }
uint32_t session_autosave_sec(void)                { return sess.prefs.autosave_sec; }
enum map_light_quality session_light_quality(void) { return sess.prefs.light_quality; }
enum map_draft_mode session_draft_mode(void)       { return sess.prefs.draft_mode; }
bool session_backup_on_save(void)                  { return sess.prefs.backup_on_save; }
bool session_nonprint_outline(void)                { return sess.prefs.nonprint_outline; }
const map_layer_def_arr *session_default_layers(void) { return &sess.default_layers; }

struct str session_map_export_preset(void)
{
    return strbuf_str(&sess.file.export_cfg.cur.preset);
}

void session_set_map_export_preset(struct str name)
{
    assert(sess.init);
    struct str trimmed = str_trim(name);
    bool was_clean_new = strbuf_empty(&sess.file.path)
        && !sess.file.export_cfg.cur.has_opts
        && session_export_state_eq(
                &sess.file.export_cfg.cur, &sess.file.export_cfg.saved);
    bool changed = sess.file.export_cfg.cur.has_opts
        || !str_eq(strbuf_str(&sess.file.export_cfg.cur.preset), trimmed);

    sess.file.export_cfg.cur.has_opts = false;
    sess.file.export_cfg.cur.opts = (struct io_print_opts) {0};
    strbuf_set(&sess.file.export_cfg.cur.preset, trimmed);
    if (was_clean_new)
        session_export_state_copy(&sess.file.export_cfg.saved, &sess.file.export_cfg.cur);
    if (changed)
        session_emit(session_topic_history);
}

bool session_map_export_opts(
        struct io_print_opts *out, struct str *opt_out_preset)
{
    if (!sess.init || !sess.file.export_cfg.cur.has_opts) return false;
    if (out) *out = sess.file.export_cfg.cur.opts;
    if (opt_out_preset) *opt_out_preset = strbuf_str(&sess.file.export_cfg.cur.preset);
    return true;
}

void session_set_map_export_opts(
        const struct io_print_opts *opts, struct str preset)
{
    assert(sess.init);
    if (!opts || !io_print_opts_valid(opts)) return;
    struct str trimmed = str_trim(preset);
    if (sess.file.export_cfg.cur.has_opts &&
        io_print_opts_eq(&sess.file.export_cfg.cur.opts, opts) &&
        str_eq(strbuf_str(&sess.file.export_cfg.cur.preset), trimmed))
    {
        return;
    }

    sess.file.export_cfg.cur.has_opts = true;
    sess.file.export_cfg.cur.opts = *opts;
    strbuf_set(&sess.file.export_cfg.cur.preset, trimmed);
    session_emit(session_topic_history);
}

void session_reset_map(struct map *owned)
{
    assert(sess.init);
    if (owned && owned == sess.map) return;
    strbuf_clear(&sess.file.path);
    sess.file.portable.cur = false;
    sess.file.portable.saved = false;
    io_embed_asset_arr_free(&sess.file.embeds);
    if (sess.assets.db) {
        assets_db_clear_embeds(sess.assets.db);
        sess.assets.last_db_gen = assets_db_gen(sess.assets.db);
    }
    session_apply_reset_map(owned, true);
}

void session_set_cfg_path(struct str path)
{
    assert(sess.init);
    struct map_prefs_cfg prev_prefs = sess.prefs;
    strbuf_set(&sess.cfg_path, path);
    session_load_cfg();
    session_sync_gpu_policy();
    if (sess.map)
        map_layer_def_arr_copy(&sess.map->default_layers, &sess.default_layers);

    bool quality_changed =
        prev_prefs.light_quality != sess.prefs.light_quality ||
        prev_prefs.draft_mode != sess.prefs.draft_mode;
    uint32_t topics = session_topic_presets;
    if (!rgba_eq(prev_prefs.highlight_tint, sess.prefs.highlight_tint) ||
        prev_prefs.gpu_cache_mb != sess.prefs.gpu_cache_mb ||
        quality_changed ||
        prev_prefs.nonprint_outline != sess.prefs.nonprint_outline)
    {
        topics |= session_topic_viewport;
        if (quality_changed) topics |= session_topic_lights;
    }
    session_emit(topics);
}

bool session_upsert_preset(const struct map_preset_def *def)
{
    assert(sess.init);
    if (!def) return false;

    locus_cleanup(map_preset_cfg_free) struct map_preset_cfg next = {0};
    map_preset_cfg_copy(&next, &sess.presets);
    if (!map_preset_cfg_upsert(&next, def)) return false;
    if (!session_save_cfg_with((struct session_prefs_update) { .presets = &next }))
        return false;

    map_preset_cfg_free(&sess.presets);
    sess.presets = next;
    next = (struct map_preset_cfg) {0};
    session_emit(session_topic_presets);
    return true;
}

bool session_upsert_light_preset(const struct map_light_preset_def *def)
{
    assert(sess.init);
    if (!def) return false;

    locus_cleanup(map_light_preset_cfg_free) struct map_light_preset_cfg next = {0};
    map_light_preset_cfg_copy(&next, &sess.light_presets);
    if (!map_light_preset_cfg_upsert(&next, def)) return false;
    if (!session_save_cfg_with((struct session_prefs_update) { .light_presets = &next }))
        return false;

    map_light_preset_cfg_free(&sess.light_presets);
    sess.light_presets = next;
    next = (struct map_light_preset_cfg) {0};
    session_emit(session_topic_presets);
    return true;
}

bool session_upsert_export_preset(const struct io_export_preset_def *def)
{
    assert(sess.init);
    if (!def) return false;

    locus_cleanup(io_export_preset_cfg_free) struct io_export_preset_cfg next = {0};
    io_export_preset_cfg_copy(&next, &sess.export_presets);
    if (!io_export_preset_cfg_upsert(&next, def)) return false;
    if (!session_save_cfg_with((struct session_prefs_update) { .export_presets = &next }))
        return false;

    io_export_preset_cfg_free(&sess.export_presets);
    sess.export_presets = next;
    next = (struct io_export_preset_cfg) {0};
    session_emit(session_topic_presets);
    return true;
}

bool session_upsert_palette(const struct map_palette *def)
{
    assert(sess.init);
    if (!def) return false;

    locus_cleanup(map_palette_cfg_free) struct map_palette_cfg next = {0};
    map_palette_cfg_copy(&next, &sess.palettes);
    if (!map_palette_cfg_upsert(&next, def)) return false;
    if (!session_save_cfg_with((struct session_prefs_update) { .palettes = &next }))
        return false;

    map_palette_cfg_free(&sess.palettes);
    sess.palettes = next;
    next = (struct map_palette_cfg) {0};
    session_emit(session_topic_presets);
    return true;
}

bool session_apply_prefs(struct session_prefs_update u)
{
    assert(sess.init);

    const map_layer_def_arr *eff_layers =
        u.default_layers ? u.default_layers : &sess.default_layers;

    struct map_prefs_cfg next_prefs = u.prefs ? *u.prefs : sess.prefs;
    next_prefs.gpu_cache_mb = map_prefs_clamp_gpu_mb(next_prefs.gpu_cache_mb);
    next_prefs.autosave_sec = map_prefs_snap_autosave_sec(next_prefs.autosave_sec);
    next_prefs.light_quality = map_prefs_clamp_light_quality(next_prefs.light_quality);
    next_prefs.draft_mode = map_prefs_clamp_draft_mode(next_prefs.draft_mode);
    bool quality_changed =
        next_prefs.light_quality != sess.prefs.light_quality ||
        next_prefs.draft_mode != sess.prefs.draft_mode;

    locus_cleanup(map_layer_def_arr_free) map_layer_def_arr norm_layers = {0};
    map_layer_def_arr_copy(&norm_layers, eff_layers);

    struct session_prefs_update save_u = u;
    save_u.default_layers = &norm_layers;
    save_u.prefs = &next_prefs;
    if (!session_save_cfg_with(save_u)) return false;

    if (u.presets) map_preset_cfg_copy(&sess.presets, u.presets);
    if (u.default_layers) {
        map_layer_def_arr_free(&sess.default_layers);
        sess.default_layers = norm_layers;
        norm_layers = (map_layer_def_arr) {0};
        if (sess.map)
            map_layer_def_arr_copy(&sess.map->default_layers, &sess.default_layers);
    }
    if (u.light_presets) map_light_preset_cfg_copy(&sess.light_presets, u.light_presets);
    if (u.export_presets) io_export_preset_cfg_copy(&sess.export_presets, u.export_presets);
    if (u.palettes) map_palette_cfg_copy(&sess.palettes, u.palettes);
    sess.prefs = next_prefs;
    session_sync_gpu_policy();

    uint32_t topics = session_topic_presets | session_topic_viewport;
    if (quality_changed) topics |= session_topic_lights;
    session_emit(topics);
    return true;
}


// -----------------------------------------------------------------------------
// viewport toggles, camera & cursor
// -----------------------------------------------------------------------------

bool session_snap(void)             { return sess.toggles.snap; }
bool session_grid(void)             { return sess.toggles.grid; }
bool session_lighting(void)         { return sess.toggles.lighting; }
bool session_ruler(void)            { return sess.toggles.ruler; }
bool session_coords_on_cursor(void) { return sess.toggles.coords_on_cursor; }
bool session_highlight_active(void) { return sess.toggles.highlight_active; }

static void session_set_toggle(bool *field, bool on)
{
    assert(sess.init);
    if (*field == on) return;
    *field = on;
    session_emit(session_topic_viewport);
}

void session_set_snap(bool on)             { session_set_toggle(&sess.toggles.snap, on); }
void session_set_grid(bool on)             { session_set_toggle(&sess.toggles.grid, on); }
void session_set_lighting(bool on)         { session_set_toggle(&sess.toggles.lighting, on); }
void session_set_ruler(bool on)            { session_set_toggle(&sess.toggles.ruler, on); }
void session_set_coords_on_cursor(bool on) { session_set_toggle(&sess.toggles.coords_on_cursor, on); }
void session_set_highlight_active(bool on) { session_set_toggle(&sess.toggles.highlight_active, on); }

struct pt session_cam_center(void) { return sess.cam.center; }
double session_zoom(void)          { return sess.cam.zoom; }
struct rect session_canvas_rect(void) { return sess.canvas_rect; }

void session_set_cam_center(struct pt center)
{
    assert(sess.init);
    if (!pt_finite(center) || pt_eq(sess.cam.center, center)) return;
    sess.cam.center = center;
    session_emit(session_topic_viewport);
}

void session_set_zoom(double zoom)
{
    assert(sess.init);
    if (!isfinite(zoom)) return;
    sess.cam.zoom = locus_bound(zoom, session_min_zoom, session_max_zoom);
    session_emit(session_topic_viewport);
}

void session_zoom_step(double factor, struct pos pivot_px)
{
    assert(sess.init);
    if (!f64_is_pos(factor)) return;

    struct pt world_before = session_screen_to_world(pivot_px);
    sess.cam.zoom = locus_bound(sess.cam.zoom * factor, session_min_zoom, session_max_zoom);

    struct rect area = sess.canvas_rect;
    double s = sess.cam.zoom * session_base_px_per_cell;
    double cx = (double) area.x + 0.5 * (double) area.w;
    double cy = (double) area.y + 0.5 * (double) area.h;
    sess.cam.center = make_pt(
            world_before.x - ((double) pivot_px.x - cx) / s,
            world_before.y - ((double) pivot_px.y - cy) / s);
    session_emit(session_topic_viewport);
}

static void session_cam_fit(void)
{
    if (!sess.map) return;
    double w = (double) sess.map->grid.w;
    double h = (double) sess.map->grid.h;
    sess.cam.center = make_pt(0.5 * w, 0.5 * h);

    struct rect area = sess.canvas_rect;
    if (area.w <= 0 || area.h <= 0) {
        sess.cam.zoom = session_default_zoom;
        return;
    }

    double pad = locus_min(24.0, 0.1 * locus_min((double) area.w, (double) area.h));
    double avail_w = locus_max((double) area.w - 2.0 * pad, 1.0);
    double avail_h = locus_max((double) area.h - 2.0 * pad, 1.0);
    double ppc = locus_min(avail_w / w, avail_h / h);
    sess.cam.zoom = locus_bound(
            ppc / session_base_px_per_cell, session_min_zoom, session_max_zoom);
}

void session_zoom_fit(void)
{
    assert(sess.init);
    if (!sess.map) return;
    session_cam_fit();
    session_emit(session_topic_viewport);
}

void session_center_on(struct pt world)
{
    assert(sess.init);
    if (!pt_finite(world)) return;
    sess.cam.center = world;
    session_emit(session_topic_viewport);
}

void session_set_canvas_rect(struct rect area)
{
    assert(sess.init);
    if (rect_eq(sess.canvas_rect, area)) return;
    sess.canvas_rect = area;
    session_emit(session_topic_viewport);
}

struct pt session_screen_to_world(struct pos p)
{
    struct rect area = sess.canvas_rect;
    double zoom = f64_pos_or(sess.cam.zoom, session_default_zoom);
    double s = zoom * session_base_px_per_cell;
    double cx = (double) area.x + 0.5 * (double) area.w;
    double cy = (double) area.y + 0.5 * (double) area.h;
    return make_pt(
            sess.cam.center.x + ((double) p.x - cx) / s,
            sess.cam.center.y + ((double) p.y - cy) / s);
}

struct pt session_world_to_screen_pt(struct pt world)
{
    struct rect area = sess.canvas_rect;
    double zoom = f64_pos_or(sess.cam.zoom, session_default_zoom);
    double s = zoom * session_base_px_per_cell;
    double cx = (double) area.x + 0.5 * (double) area.w;
    double cy = (double) area.y + 0.5 * (double) area.h;
    return make_pt(
            cx + (world.x - sess.cam.center.x) * s,
            cy + (world.y - sess.cam.center.y) * s);
}

static double session_clamp_screen_coord(double v)
{
    if (isnan(v)) return 0.0;
    if (isinf(v)) return signbit(v) ? -1e9 : 1e9;
    return locus_bound(v, -1e9, 1e9);
}

struct pos session_world_to_screen(struct pt world)
{
    struct pt sp = session_world_to_screen_pt(world);
    double x = session_clamp_screen_coord(sp.x);
    double y = session_clamp_screen_coord(sp.y);
    return make_pos((unit) llround(x), (unit) llround(y));
}

void session_set_cursor(struct pt world, bool in_canvas)
{
    assert(sess.init);
    if (!pt_finite(world)) return;
    if (sess.cursor.in_canvas == in_canvas && pt_eq(sess.cursor.world, world))
        return;
    sess.cursor.world = world;
    sess.cursor.in_canvas = in_canvas;
    session_emit(session_topic_cursor);
}

struct pt session_cursor_world(bool *in_canvas_out)
{
    if (in_canvas_out) *in_canvas_out = sess.cursor.in_canvas;
    return sess.cursor.world;
}

struct map_cell session_cursor_cell(bool *in_canvas_out)
{
    if (!sess.map) {
        if (in_canvas_out) *in_canvas_out = false;
        return make_map_cell(0, 0);
    }
    if (in_canvas_out) *in_canvas_out = sess.cursor.in_canvas;
    return map_grid_pt_to_cell(&sess.map->grid, sess.cursor.world);
}
