/* render_assets.c
   Rémi Attab (remi.attab@gmail.com), 18 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// projection & cache lifecycle
// -----------------------------------------------------------------------------

struct render_proj editor_world_proj(struct rect area)
{
    struct rect eng = engine_area();
    double ppc = editor_px_per_cell();
    if (eng.w <= 0 || eng.h <= 0 || !f64_is_pos(ppc))
        return render_proj_nil();

    struct pt cam = session_cam_center();
    double proj_w = (double) eng.w / ppc;
    double proj_h = (double) eng.h / ppc;
    double proj_x = cam.x - ((double) area.x - (double) eng.x + 0.5 * (double) area.w) / ppc;
    double proj_y = cam.y - ((double) area.y - (double) eng.y + 0.5 * (double) area.h) / ppc;
    return make_render_proj(proj_x, proj_y, proj_w, proj_h);
}

double editor_curve_tol(double ppc)
{
    return f64_is_pos(ppc)
        ? locus_bound(0.5 / ppc, 1e-4, editor_curve_canvas_tol)
        : editor_curve_canvas_tol;
}

void editor_mesh_cache_invalidate(struct editor_mesh_cache *c)
{
    if (c) c->gen++;
}

static void editor_mesh_entry_free(struct editor_mesh_entry *e)
{
    mesh_free(&e->mesh);
    mesh_free(&e->border_mesh);
    map_curve_flat_free(&e->flat);
    arr_free(&e->caps);
    arr_free(&e->scatter);
    *e = (struct editor_mesh_entry) {0};
}

void editor_mesh_cache_free(struct editor *ed)
{
    if (!ed) return;
    for (size_t i = 0; i < ed->cache.entries.len; ++i)
        editor_mesh_entry_free(&ed->cache.entries.v[i]);
    arr_free(&ed->cache.entries);
    htable_free(&ed->cache.index);
    for (size_t i = 0; i < ed->cache.area.entries.len; ++i)
        map_area_geom_free(&ed->cache.area.entries.v[i].geom);
    arr_free(&ed->cache.area.entries);
    htable_free(&ed->cache.area.index);
    ed->cache = (struct editor_mesh_cache) {0};
}

struct editor_mesh_key
{
    uint64_t ent;
    uint64_t host;
    uint64_t area;
    uint64_t pick;
    uint64_t dims;
};

static void editor_mesh_cache_sync(
        struct editor_mesh_cache *c, const struct map *m)
{
    const struct assets_db *db = session_assets_db();
    uint32_t db_gen = db ? assets_db_gen(db) : 0U;
    if (c->last_map != m || c->last_db.ptr != db || c->last_db.gen != db_gen) {
        c->gen++;
        c->last_map = m;
        c->last_db.ptr = db;
        c->last_db.gen = db_gen;
    }
}

static uint64_t editor_hash_ref_dims(uint64_t h, const struct map_asset_ref *ref)
{
    if (!ref) return h;
    h = hash_value(h, ref->w);
    h = hash_value(h, ref->h);
    return h;
}

static struct editor_mesh_entry *editor_mesh_cache_slot(
        struct editor_mesh_cache *c, const struct map *m, map_id id,
        double tol, struct editor_mesh_key key, bool *out_fresh)
{
    editor_mesh_cache_sync(c, m);

    struct htable_ret r = htable_get(&c->index, id);
    struct editor_mesh_entry *e = nullptr;

    if (r.ok) {
        size_t ix = (size_t) (r.value - 1U);
        e = &c->entries.v[ix];
        if (e->gen.cache == c->gen && e->gen.ent == key.ent &&
            e->gen.host == key.host && e->gen.area == key.area &&
            e->gen.pick == key.pick && e->gen.dims == key.dims &&
            fabs(e->tol - tol) <= 0.25 * e->tol && e->valid)
        {
            e->frame_used = c->frame;
            *out_fresh = true;
            return e;
        }
        *out_fresh = false;
        e->frame_used = c->frame;
        return e;
    }

    size_t ix = c->entries.len;
    if (ix < editor_mesh_cache_cap) {
        e = arr_add(&c->entries);
    }
    else {
        size_t oldest_ix = 0;
        for (size_t i = 1; i < c->entries.len; ++i) {
            if (c->entries.v[i].frame_used < c->entries.v[oldest_ix].frame_used)
                oldest_ix = i;
        }
        ix = oldest_ix;
        e = &c->entries.v[ix];
        if (e->id) (void) htable_del(&c->index, e->id);
        editor_mesh_entry_free(e);
    }

    e->id = id;
    (void) htable_put(&c->index, id, (uint64_t) ix + 1U);
    e->frame_used = c->frame;
    *out_fresh = false;
    return e;
}


// -----------------------------------------------------------------------------
// asset, quad & highlight helpers
// -----------------------------------------------------------------------------

bool editor_asset_is_missing(const struct map_asset_ref *ref)
{
    if (!ref || strbuf_empty(&ref->uri)) return false;
    struct assets_db *db = session_assets_db();
    if (!db) return false;
    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(strbuf_str(&ref->uri));
    if (!aid) return false;
    struct assets_info info = {0};
    return !assets_db_info(db, aid, &info);
}

void editor_ref_fill_dims(struct map_asset_ref *dst)
{
    if (!dst || (dst->w && dst->h) || strbuf_empty(&dst->uri)) return;
    struct assets_db *db = session_assets_db();
    asset_id aid = editor_ref_aid(dst);
    struct assets_info info = {0};
    if (db && aid && assets_db_info(db, aid, &info)) {
        if (!dst->w) dst->w = info.w;
        if (!dst->h) dst->h = info.h;
    }
}

static struct assets_tex editor_ent_tex(const struct map_asset_ref *ref)
{
    struct assets_db *db = session_assets_db();
    if (!db || strbuf_empty(&ref->uri)) return (struct assets_tex) {0};
    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(strbuf_str(&ref->uri));
    return aid ? assets_db_tex_get(db, aid) : (struct assets_tex) {0};
}

void editor_render_missing_rect(
        render_layer layer, struct rect dst,
        float angle, float radius, uint8_t alpha_mul)
{
    struct rgba fill = editor_st.missing.fill;
    struct rgba stroke = editor_st.missing.outline.color;
    fill.a = editor_scale_alpha(fill.a, alpha_mul);
    stroke.a = editor_scale_alpha(stroke.a, alpha_mul);
    render_rect(layer, dst, (struct render_rect_opts) {
        .fill = fill,
        .stroke = stroke,
        .stroke_width = editor_st.missing.outline.width,
        .radius = radius,
        .angle = angle,
    });
}

static void editor_render_missing_cross(
        const struct editor_render_ctx *rc, render_layer layer,
        struct pt center_w, double w_world, double h_world,
        double angle, uint8_t alpha_mul)
{
    if (!rc || rc->pass == editor_ent_heights_only) return;
    if (!pt_finite(center_w) || !f64_is_pos(w_world) || !f64_is_pos(h_world))
        return;
    double hw = 0.5 * w_world, hh = 0.5 * h_world;
    double ca = cos(angle), sa = sin(angle);
    struct pt ux = make_pt(ca * hw, sa * hw);
    struct pt uy = make_pt(-sa * hh, ca * hh);

    struct pt wpts[4] = {
        pt_sub(pt_sub(center_w, ux), uy),
        pt_sub(pt_add(center_w, ux), uy),
        pt_add(pt_add(center_w, ux), uy),
        pt_add(pt_sub(center_w, ux), uy),
    };
    struct pos spts[4] = {0};
    for (size_t i = 0; i < array_len(spts); ++i) {
        struct pt sp = editor_ctx_world_to_screen_pt(rc, wpts[i]);
        if (!pt_finite(sp)) return;
        spts[i] = make_pos(editor_clamp_screen_px(sp.x), editor_clamp_screen_px(sp.y));
    }

    struct rgba col = editor_st.missing.hatch.color;
    col.a = editor_scale_alpha(col.a, alpha_mul);
    struct render_line_opts lopts = {
        .a_fg = col,
        .width = editor_st.missing.hatch.width,
        .cap = render_cap_butt,
    };
    render_line(layer, (struct line) { spts[0], spts[2] }, lopts);
    render_line(layer, (struct line) { spts[1], spts[3] }, lopts);
}

static void editor_render_missing_flat_outline(
        const struct editor_render_ctx *rc, render_layer layer,
        const struct map_curve_flat *flat, uint8_t alpha_mul)
{
    if (!rc || rc->pass == editor_ent_heights_only || !flat || flat->pts.len < 2)
        return;
    struct rgba col = editor_st.missing.outline.color;
    col.a = editor_scale_alpha(col.a, alpha_mul);
    struct render_line_opts lopts = {
        .a_fg = col,
        .width = editor_st.missing.outline.width,
        .cap = render_cap_round,
    };
    for (size_t e = 0; e < flat->edge.seg.len; ++e) {
        struct pt sa = editor_ctx_world_to_screen_pt(rc, flat->pts.v[e]);
        struct pt sb = editor_ctx_world_to_screen_pt(rc, flat->pts.v[(e + 1) % flat->pts.len]);
        if (!pt_finite(sa) || !pt_finite(sb)) continue;
        render_line(layer, (struct line) {
            make_pos(editor_clamp_screen_px(sa.x), editor_clamp_screen_px(sa.y)),
            make_pos(editor_clamp_screen_px(sb.x), editor_clamp_screen_px(sb.y)),
        }, lopts);
    }
}

static struct rgba editor_compose_hi_alpha(struct rgba hi, uint8_t ent_alpha)
{
    hi.a = (uint8_t) (((uint32_t) hi.a * (uint32_t) ent_alpha + 127U) / 255U);
    return hi;
}

unit editor_clamp_screen_px(double v)
{
    if (!isfinite(v)) return 0;
    return (unit) llround(locus_bound(v, -1e8, 1e8));
}

static void editor_ctx_scale(
        const struct editor_render_ctx *rc, double *out_sx, double *out_sy)
{
    if (rc && rc->use_proj_px && rc->area.w > 0 && rc->area.h > 0 &&
        f64_is_pos(rc->world_proj.w) && f64_is_pos(rc->world_proj.h))
    {
        *out_sx = (double) rc->area.w / rc->world_proj.w;
        *out_sy = (double) rc->area.h / rc->world_proj.h;
        return;
    }
    double ppc = rc ? rc->ppc : editor_px_per_cell();
    *out_sx = ppc;
    *out_sy = ppc;
}

struct pt editor_ctx_world_to_screen_pt(const struct editor_render_ctx *rc, struct pt world)
{
    if (rc && rc->use_proj_px) {
        double sx = 0.0, sy = 0.0;
        editor_ctx_scale(rc, &sx, &sy);
        return make_pt(
                (double) rc->area.x + (world.x - rc->world_proj.x) * sx,
                (double) rc->area.y + (world.y - rc->world_proj.y) * sy);
    }
    return session_world_to_screen_pt(world);
}

struct pos editor_ctx_world_to_screen(const struct editor_render_ctx *rc, struct pt world)
{
    struct pt sp = editor_ctx_world_to_screen_pt(rc, world);
    if (!pt_finite(sp)) return pos_nil();
    return make_pos(editor_clamp_screen_px(sp.x), editor_clamp_screen_px(sp.y));
}

struct rect editor_ctx_quad_rect(
        const struct editor_render_ctx *rc, struct pt center_w, double w_world, double h_world)
{
    double sx = 0.0, sy = 0.0;
    editor_ctx_scale(rc, &sx, &sy);
    if (!pt_finite(center_w) || !f64_is_pos(sx) || !f64_is_pos(sy)) return rect_nil();
    struct pt c = editor_ctx_world_to_screen_pt(rc, center_w);
    if (!pt_finite(c)) return rect_nil();
    double w_px = fmax(w_world * sx, 1.0);
    double h_px = fmax(h_world * sy, 1.0);
    return make_rect(
            editor_clamp_screen_px(c.x - 0.5 * w_px),
            editor_clamp_screen_px(c.y - 0.5 * h_px),
            locus_max(editor_clamp_screen_px(w_px), (unit) 1),
            locus_max(editor_clamp_screen_px(h_px), (unit) 1));
}

static struct rect editor_cap_rect(
        const struct editor_render_ctx *ctx,
        const struct map_wall *wall, const struct map_asset_ref *cap_ref,
        struct assets_tex cap_tex, struct map_wall_cap cap)
{
    uint32_t cw = cap_ref->w ? cap_ref->w : cap_tex.w;
    uint32_t ch = cap_ref->h ? cap_ref->h : cap_tex.h;
    double w_world = map_asset_natural_dim(cw, map_wall_fallback_thickness) * wall->style.scale;
    double h_world = map_asset_natural_dim(ch, map_wall_fallback_thickness) * wall->style.scale;
    return editor_ctx_quad_rect(ctx, cap.pos, w_world, h_world);
}

static void editor_resolve_entity_asset(
        const struct editor_render_ctx *rc, map_id id, const struct map_asset_ref *orig,
        struct map_asset_ref *scratch, const struct map_asset_ref **out)
{
    if (id && (!rc || !rc->use_proj_px) && session_pick_entity_asset(id, scratch))
        *out = scratch;
    else
        *out = orig;
}

struct editor_pick_portals
{
    map_portal_arr clones;
    map_portal_ref_arr refs;
};

static void editor_pick_portals_free(struct editor_pick_portals *pp)
{
    for (size_t i = 0; i < pp->clones.len; ++i)
        map_portal_free(&pp->clones.v[i]);
    arr_free(&pp->clones);
    arr_free(&pp->refs);
}

static const struct map_portal *const *editor_resolve_cut_portals(
        const map_portal_ref_arr *anchored, bool allow_pick,
        struct editor_pick_portals *out)
{
    if (!anchored->len) return anchored->v;
    bool picking = allow_pick && session_pick_active();
    bool any_clone = false;

    for (size_t i = 0; i < anchored->len; ++i) {
        const struct map_portal *p = anchored->v[i];
        struct map_asset_ref pr = {0};
        bool picked = picking && session_pick_entity_asset(p->id, &pr);
        const struct map_asset_ref *eff = picked ? &pr : &p->asset;
        bool need_dims = (!eff->w || !eff->h) && !strbuf_empty(&eff->uri);
        if (!picked && !need_dims) {
            if (any_clone) arr_push(&out->refs, p);
            continue;
        }

        if (!any_clone) {
            arr_reserve(&out->clones, anchored->len);
            arr_reserve(&out->refs, anchored->len);
            for (size_t j = 0; j < i; ++j)
                arr_push(&out->refs, anchored->v[j]);
            any_clone = true;
        }

        struct map_portal cp = map_portal_clone(p);
        if (picked) {
            map_asset_ref_free(&cp.asset);
            cp.asset = pr;
        }
        editor_ref_fill_dims(&cp.asset);
        arr_push(&out->clones, cp);
        arr_push(&out->refs, arr_last(&out->clones));
    }
    return any_clone ? out->refs.v : anchored->v;
}

static struct editor_mesh_entry *editor_ensure_entity_entry(
        struct editor *ed, const struct map *m, map_id id, double tol, bool allow_pick)
{
    if (!ed || !m || !id) return nullptr;
    enum map_kind kind = map_id_kind(id);
    if (kind != map_kind_path && kind != map_kind_wall) return nullptr;

    const struct map_path *path = (kind == map_kind_path) ? map_path_get_c(m, id) : nullptr;
    const struct map_wall *wall = (kind == map_kind_wall) ? map_wall_get_c(m, id) : nullptr;
    if (!path && !wall) return nullptr;

    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = path ? &path->style.asset : &wall->style.asset;
    if (allow_pick)
        editor_resolve_entity_asset(nullptr, id, eff_ref, &pick_ref, &eff_ref);

    struct map_asset_ref eff_asset = *eff_ref;
    editor_ref_fill_dims(&eff_asset);

    uint64_t pgen = (allow_pick && (session_picking_entity(id) ||
                                    (wall && session_picking_portal_host(id))))
        ? session_pick_gen() : 0;
    struct editor_mesh_key key = {
        .ent = path ? path->gen : wall->gen,
        .host = wall ? wall->cut_gen : 0U,
        .pick = pgen,
        .dims = editor_hash_ref_dims(hash_init(), &eff_asset),
    };

    bool fresh = false;
    struct editor_mesh_entry *e = editor_mesh_cache_slot(
            &ed->cache, m, id, tol, key, &fresh);
    engine_perf_count_mesh_cache(fresh);
    if (fresh) return e->valid ? e : nullptr;

    engine_perf_scope(engine_perf_stage_mesh_cache, false);

    if (path) {
        struct map_path eff = *path;
        eff.style.asset = eff_asset;
        e->valid = map_path_build_mesh(&eff, tol, &e->mesh, &e->flat);
    }
    else {
        locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
        map_wall_portals_collect(m, wall->id, &anchored);

        locus_cleanup(editor_pick_portals_free) struct editor_pick_portals pp = {0};
        const struct map_portal *const *cut_ptls = editor_resolve_cut_portals(
                &anchored, allow_pick, &pp);

        struct map_wall eff = *wall;
        eff.style.asset = eff_asset;
        e->valid = map_wall_build_split(
                &eff, cut_ptls, anchored.len, tol,
                (struct map_wall_out) { .mesh = &e->mesh, .caps = &e->caps, .flat = &e->flat });
    }

    e->gen.cache = ed->cache.gen;
    e->gen.ent = key.ent;
    e->gen.host = key.host;
    e->gen.area = 0U;
    e->gen.pick = pgen;
    e->gen.dims = key.dims;
    e->tol = tol;
    return e->valid ? e : nullptr;
}

const struct map_curve_flat *editor_entity_flat(map_id id)
{
    const struct map *m = session_map();
    if (!editor_active || !m || !id) return nullptr;
    struct editor_mesh_entry *e = editor_ensure_entity_entry(
            editor_active, m, id, editor_curve_canvas_tol, true);
    return e ? &e->flat : nullptr;
}

enum path_limit_level editor_entity_limit(map_id id, enum path_limit_flags *opt_flags)
{
    if (opt_flags) *opt_flags = path_limit_flag_none;
    const struct map_curve_flat *flat = editor_entity_flat(id);
    if (!flat) return path_limit_ok;
    if (opt_flags) *opt_flags = flat->limit.flags;
    return flat->limit.level;
}

void editor_format_limit_reason(
        enum path_limit_level lvl, enum path_limit_flags flags, struct strbuf *out)
{
    strbuf_clear(out);
    if (lvl == path_limit_ok) return;

    bool near = (lvl == path_limit_warn);
    bool first = true;
    if (flags & path_limit_flag_overlap) {
        strbuf_append_cstr(out, near ? "Near self-overlap" : "Self-overlap");
        first = false;
    }
    if (flags & path_limit_flag_tight_inner) {
        if (!first) strbuf_append_cstr(out, " \xc2\xb7 ");
        strbuf_append_cstr(out, near ? "Tight bend" : "Inner clip");
        first = false;
    }
    if (flags & path_limit_flag_miter_limit) {
        if (!first) strbuf_append_cstr(out, " \xc2\xb7 ");
        strbuf_append_cstr(out, near ? "Near miter limit" : "Miter limit");
        first = false;
    }
    if (first) {
        strbuf_append_cstr(out, near ? "Near geometry limit" : "Over geometry limit");
    }
}

void editor_curve_limit_sync(
        const struct editor_curve_edit *ce,
        bool inspecting,
        struct ui_layout_tree *tree,
        ui_node node,
        struct ui_label *lbl,
        struct editor_curve_limit *cache)
{
    struct editor_curve_limit next = { .lvl = path_limit_ok, .flags = path_limit_flag_none };

    if (!inspecting && ce) {
        if (ce->mode == editor_curve_draw) {
            if (ce->draft.pts.len >= 2) {
                next.lvl = ce->flat.limit.level;
                next.flags = ce->flat.limit.flags;
            }
        }
        else if (ce->mode == editor_curve_edit && ce->entity_id != map_id_nil) {
            next.lvl = editor_entity_limit(ce->entity_id, &next.flags);
        }
    }

    if (cache->lvl == next.lvl && cache->flags == next.flags) return;
    *cache = next;

    if (tree && node != ui_node_nil) {
        ui_node_visible(tree, node, next.lvl != path_limit_ok);
        ui_layout_tree_dirty(tree);
    }
    if (next.lvl != path_limit_ok) {
        lbl->s = (next.lvl == path_limit_over) ? &ui_st.label.error : &ui_st.label.warn;
        editor_format_limit_reason(next.lvl, next.flags, ui_set(lbl));
    }
}

static bool editor_render_hi_entity(
        const struct editor_render_ctx *ctx, map_id layer_id, map_id id)
{
    return ctx->hi.active &&
        (ctx->hi.has_sel ? session_is_selected(id) : (layer_id == ctx->lvl->active_layer));
}

static void editor_render_mesh(
        const struct editor_render_ctx *ctx,
        const struct mesh *mesh,
        struct assets_tex tex,
        struct rgba tint,
        struct rgba untextured_default,
        bool missing,
        bool edge_aa,
        bool draw_hi)
{
    if (!mesh || !mesh->elems.len) return;
    if (!ctx->skip_base) {
        struct rgba col = tint;
        if (tex.tex == 0) {
            if (missing) {
                if (ctx->pass == editor_ent_heights_only) return;
                col = editor_st.missing.fill;
                col.a = editor_scale_alpha(col.a, tint.a);
            }
            else if (rgba_eq(tint, rgba_white())) {
                col = untextured_default;
            }
        }
        render_mesh(ctx->layers.base, mesh, (struct render_mesh_opts) {
            .color = col, .tex = tex.tex, .edge_aa = edge_aa, .area = ctx->world_proj,
        });
    }

    if (!draw_hi || ctx->hi.tint.a == 0) return;

    struct rgba hcol = editor_compose_hi_alpha(ctx->hi.tint, tint.a);
    if (hcol.a > 0) {
        render_mesh(ctx->layers.hi, mesh, (struct render_mesh_opts) {
            .color = hcol,
            .tex = tex.tex,
            .edge_aa = edge_aa,
            .alpha_mask = (tex.tex != 0),
            .area = ctx->world_proj,
        });
    }
}

