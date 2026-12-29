/* render_entities.c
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

static struct editor_mesh_entry *editor_mesh_cache_slot(
        struct editor_mesh_cache *c, map_id id, double tol, uint64_t pick_gen, bool *out_fresh)
{
    struct htable_ret r = htable_get(&c->index, id);
    struct editor_mesh_entry *e = nullptr;

    if (r.ok) {
        size_t ix = (size_t) (r.value - 1U);
        e = &c->entries.v[ix];
        if (e->gen == c->gen && e->pick_gen == pick_gen &&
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
    for (size_t i = 0; i < 4; ++i) {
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

static const struct map_portal *const *editor_resolve_anchored_pick_portals(
        const map_portal_ref_arr *anchored, struct editor_pick_portals *out)
{
    if (!anchored->len || !session_pick_active()) return anchored->v;

    arr_reserve(&out->clones, anchored->len);
    arr_reserve(&out->refs, anchored->len);
    for (size_t i = 0; i < anchored->len; ++i) {
        struct map_asset_ref pr = {0};
        if (session_pick_entity_asset(anchored->v[i]->id, &pr)) {
            struct map_portal cp = map_portal_clone(anchored->v[i]);
            map_asset_ref_free(&cp.asset);
            cp.asset = pr;
            arr_push(&out->clones, cp);
            arr_push(&out->refs, arr_last(&out->clones));
        }
        else {
            arr_push(&out->refs, anchored->v[i]);
        }
    }
    return out->refs.v;
}

static struct editor_mesh_entry *editor_ensure_entity_entry(
        struct editor *ed, const struct map *m, map_id id, double tol, bool allow_pick)
{
    if (!ed || !m || !id) return nullptr;
    enum map_kind kind = map_id_kind(id);
    if (kind != map_kind_path && kind != map_kind_wall) return nullptr;

    uint64_t pgen = allow_pick ? session_pick_gen() : 0;
    bool fresh = false;
    struct editor_mesh_entry *e = editor_mesh_cache_slot(&ed->cache, id, tol, pgen, &fresh);
    if (fresh) return e->valid ? e : nullptr;

    if (kind == map_kind_path) {
        const struct map_path *path = map_path_get_c(m, id);
        if (!path) { e->valid = false; return nullptr; }
        struct map_asset_ref pick_ref = {0};
        const struct map_asset_ref *eff_ref = &path->style.asset;
        if (allow_pick)
            editor_resolve_entity_asset(nullptr, path->id, &path->style.asset, &pick_ref, &eff_ref);
        struct map_path eff = *path;
        eff.style.asset = *eff_ref;
        e->valid = map_path_build_mesh(&eff, tol, &e->mesh, &e->flat);
        map_asset_ref_free(&pick_ref);
    }
    else {
        const struct map_wall *wall = map_wall_get_c(m, id);
        if (!wall) { e->valid = false; return nullptr; }
        struct map_asset_ref pick_ref = {0};
        const struct map_asset_ref *eff_ref = &wall->style.asset;
        if (allow_pick)
            editor_resolve_entity_asset(nullptr, wall->id, &wall->style.asset, &pick_ref, &eff_ref);

        locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
        map_wall_portals_collect(m, wall->id, &anchored);

        locus_cleanup(editor_pick_portals_free) struct editor_pick_portals pp = {0};
        const struct map_portal *const *cut_ptls = allow_pick
            ? editor_resolve_anchored_pick_portals(&anchored, &pp)
            : anchored.v;

        struct map_wall eff = *wall;
        eff.style.asset = *eff_ref;
        e->valid = map_wall_build_split(
                &eff, cut_ptls, anchored.len, tol,
                (struct map_wall_out) { .mesh = &e->mesh, .caps = &e->caps, .flat = &e->flat });
        map_asset_ref_free(&pick_ref);
    }

    e->gen = ed->cache.gen;
    e->pick_gen = pgen;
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

    if (draw_hi && ctx->hi.tint.a > 0) {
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
}


// -----------------------------------------------------------------------------
// entity renderers (path, wall, portal)
// -----------------------------------------------------------------------------

static void editor_render_portal_overlays(
        const struct editor_render_ctx *ctx, const struct map_portal *ptl,
        const struct map_portal_pose *pose, struct rect dst,
        struct assets_tex tex, bool hi_entity)
{
    if (!ctx->draw_overlays) return;
    const typeof(editor_st.portal) *ps = &editor_st.portal;

    if (hi_entity && ctx->hi.tint.a > 0) {
        if (tex.tex != 0) {
            render_tex(ctx->layers.hi, tex.tex, dst, (struct render_tex_opts) {
                .tint = ctx->hi.tint,
                .uv = tex.uv,
                .angle = (float) pose->angle,
                .flip_y = ptl->flipped,
                .alpha_mask = true,
            });
        }
        else {
            render_rect(ctx->layers.hi, dst, (struct render_rect_opts) {
                .fill = ctx->hi.tint,
                .radius = ps->radius,
                .angle = (float) pose->angle,
            });
        }
    }

    bool selected = ptl->id && session_is_selected(ptl->id);
    if (selected) {
        render_rect(ctx->layers.ov, dst, (struct render_rect_opts) {
            .stroke = ps->sel.color,
            .stroke_width = ps->sel.width,
            .radius = ps->radius,
            .angle = (float) pose->angle,
        });
    }

    if (selected || session_tool() == session_tool_portal) {
        struct rgba bcol = (ptl->light.state == map_portal_open)
            ? ps->badge.state.open
            : ((ptl->light.state == map_portal_window)
                ? ps->badge.state.window : ps->badge.state.closed);
        struct pos sc = editor_ctx_world_to_screen(ctx, pose->center);
        unit bw = locus_max(ps->badge.min_w, dst.w / 2);
        unit bh = ps->badge.h;
        struct rect br = make_rect(sc.x - bw / 2, sc.y - bh / 2, bw, bh);
        render_rect(ctx->layers.ov, br, (struct render_rect_opts) {
            .fill = bcol,
            .stroke = ps->badge.border.color,
            .stroke_width = ps->badge.border.width,
            .radius = ps->badge.radius,
            .angle = (float) pose->angle,
        });
    }
}

static void editor_render_portal_one(
        const struct editor_render_ctx *ctx,
        const struct map_portal *ptl,
        const struct map_wall *opt_host,
        const struct map_curve_flat *opt_host_flat,
        bool hi_entity,
        uint8_t alpha_mul)
{
    locus_cleanup(map_asset_ref_free) struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(ctx, ptl->id, &ptl->asset, &pick_ref, &eff_ref);

    struct map_portal eff = *ptl;
    eff.asset = *eff_ref;
    editor_ref_fill_dims(&eff.asset);

    struct map_portal_pose pose = {0};
    if (!map_portal_pose_eval(&eff, opt_host, opt_host_flat, &pose))
        return;

    if (!bbox_empty(ctx->vis.world)) {
        struct bbox pb = map_obb_bounds(
                pose.center, pose.width, pose.thickness, pose.angle);
        if (!bbox_empty(pb) && !bbox_intersects(pb, ctx->vis.world))
            return;
    }

    struct assets_tex tex = editor_ent_tex(eff_ref);
    if (!eff.asset.w && tex.w) eff.asset.w = tex.w;
    if (!eff.asset.h && tex.h) eff.asset.h = tex.h;

    struct rect dst = editor_ctx_quad_rect(ctx, pose.center, pose.width, pose.thickness);
    const typeof(editor_st.portal) *ps = &editor_st.portal;

    if (!ctx->skip_base) {
        if (tex.tex != 0) {
            render_tex(ctx->layers.base, tex.tex, dst, (struct render_tex_opts) {
                .tint = rgba_alpha(rgba_white(), alpha_mul),
                .uv = tex.uv,
                .angle = (float) pose.angle,
                .flip_y = ptl->flipped,
            });
        }
        else if (editor_asset_is_missing(eff_ref)) {
            if (ctx->pass != editor_ent_heights_only) {
                editor_render_missing_rect(
                        ctx->layers.base, dst, (float) pose.angle, ps->radius, alpha_mul);
                editor_render_missing_cross(
                        ctx, ctx->layers.base, pose.center, pose.width, pose.thickness,
                        pose.angle, alpha_mul);
            }
        }
        else {
            struct rgba fill = editor_st.untex.portal;
            struct rgba stroke = ps->fallback.color;
            fill.a = editor_scale_alpha(fill.a, alpha_mul);
            stroke.a = editor_scale_alpha(stroke.a, alpha_mul);
            render_rect(ctx->layers.base, dst, (struct render_rect_opts) {
                .fill = fill,
                .stroke = stroke,
                .stroke_width = ps->fallback.width,
                .radius = ps->radius,
                .angle = (float) pose.angle,
            });
        }
    }

    editor_render_portal_overlays(ctx, ptl, &pose, dst, tex, hi_entity);
}

static void editor_render_path_item(
        const struct editor_render_ctx *ctx, const struct map_path *path, bool hi_entity)
{
    struct editor_mesh_entry *e = editor_ensure_entity_entry(
            ctx->ed, ctx->m, path->id, ctx->tol, !ctx->use_proj_px);
    if (!e || !e->mesh.elems.len) return;

    struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(ctx, path->id, &path->style.asset, &pick_ref, &eff_ref);

    struct map_path eff = *path;
    eff.style.asset = *eff_ref;

    double pad = map_path_width(&eff) * locus_max(path->style.miter_limit, 1.0);
    if (!bbox_empty(ctx->vis.world) &&
        !bbox_intersects(bbox_pad(e->flat.bounds, pad), ctx->vis.world))
    {
        map_asset_ref_free(&pick_ref);
        return;
    }

    struct assets_tex tex = editor_ent_tex(eff_ref);
    bool missing = (tex.tex == 0) && editor_asset_is_missing(eff_ref);
    editor_render_mesh(
            ctx, &e->mesh, tex, path->style.tint, editor_st.untex.path,
            missing, true, ctx->draw_overlays && hi_entity);
    if (missing && !ctx->skip_base)
        editor_render_missing_flat_outline(ctx, ctx->layers.base, &e->flat, path->style.tint.a);

    if (ctx->draw_overlays && session_is_selected(path->id) &&
        path->id != ctx->ed->curve_edit.entity)
    {
        editor_draw_flat_centerline(
                ctx->layers.ov, ctx->layers.ov, &e->flat, &e->flat,
                editor_st.select.centerline.color, editor_st.select.centerline.width);
    }

    map_asset_ref_free(&pick_ref);
}

static void editor_render_wall_caps(
        const struct editor_render_ctx *ctx,
        const struct map_wall *wall,
        const struct map_asset_ref *cap_ref,
        struct assets_tex cap_tex,
        const map_wall_cap_arr *caps,
        bool draw_hi)
{
    bool missing = (cap_tex.tex == 0) && editor_asset_is_missing(cap_ref);
    if (!wall->style.end_cap.enabled || (!cap_tex.tex && !missing) || !caps->len)
        return;
    bool flip_v = wall->style.flip;
    struct rgba hcol = (draw_hi && ctx->hi.tint.a > 0)
        ? editor_compose_hi_alpha(ctx->hi.tint, wall->style.tint.a) : rgba_nil();

    for (size_t i = 0; i < caps->len; ++i) {
        struct rect dst = editor_cap_rect(ctx, wall, cap_ref, cap_tex, caps->v[i]);
        // Start caps rotate by +pi to face -t0; flip_y preserves cross-wall V parity.
        bool cap_flip_y = flip_v ^ caps->v[i].start_cap;
        if (!ctx->skip_base) {
            if (cap_tex.tex != 0) {
                render_tex(ctx->layers.base, cap_tex.tex, dst, (struct render_tex_opts) {
                    .tint = wall->style.tint,
                    .uv = cap_tex.uv,
                    .angle = (float) caps->v[i].angle,
                    .flip_y = cap_flip_y,
                });
            }
            else if (ctx->pass != editor_ent_heights_only) {
                editor_render_missing_rect(
                        ctx->layers.base, dst, (float) caps->v[i].angle, 0.0f, wall->style.tint.a);
            }
        }
        if (hcol.a > 0 && cap_tex.tex != 0) {
            render_tex(ctx->layers.hi, cap_tex.tex, dst, (struct render_tex_opts) {
                .tint = hcol,
                .uv = cap_tex.uv,
                .angle = (float) caps->v[i].angle,
                .flip_y = cap_flip_y,
                .alpha_mask = true,
            });
        }
    }
}

static void editor_render_wall_item(
        const struct editor_render_ctx *ctx, const struct map_wall *wall, map_id layer_id)
{
    struct map_asset_ref pick_ref = {0};
    struct map_asset_ref pick_cap = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(ctx, wall->id, &wall->style.asset, &pick_ref, &eff_ref);

    const struct map_asset_ref *eff_cap = &wall->style.end_cap.asset;
    if (eff_ref == &pick_ref && pick_ref.asset_id != wall->style.asset.asset_id) {
        if (pick_ref.asset_id) (void) session_resolve_wall_end(pick_ref.asset_id, &pick_cap);
        eff_cap = &pick_cap;
    }

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    map_wall_portals_collect(ctx->m, wall->id, &anchored);

    struct map_wall eff = *wall;
    eff.style.asset = *eff_ref;

    struct editor_mesh_entry *e = editor_ensure_entity_entry(
            ctx->ed, ctx->m, wall->id, ctx->tol, !ctx->use_proj_px);

    double pad = map_wall_thickness(&eff) * locus_max(wall->style.miter_limit, 1.0) + 1.0;
    bool vis = !e || bbox_empty(ctx->vis.world) ||
               bbox_intersects(bbox_pad(e->flat.bounds, pad), ctx->vis.world);

    // When Portal tool previews a wall-cutting portal on this host, split the
    // wall in-place so lighting, layer Z-order, and existing portals stay intact.
    const struct map_portal *prev = !ctx->use_proj_px ? ctx->ed->preview_portal : nullptr;
    bool preview_cut = prev && prev->cut.enabled && prev->host.id == wall->id;
    bool hi_wall = e && vis && ctx->draw_overlays &&
        editor_render_hi_entity(ctx, layer_id, wall->id);
    if (e && vis && (!ctx->skip_base || (hi_wall && ctx->hi.tint.a > 0))) {
        locus_cleanup(mesh_free) struct mesh split_mesh = {0};
        locus_cleanup(arr_cleanup) map_wall_cap_arr split_caps = {0};
        const struct mesh *draw_mesh = &e->mesh;
        const map_wall_cap_arr *draw_caps = &e->caps;
        bool ok = true;

        if (preview_cut) {
            locus_cleanup(arr_cleanup) map_portal_ref_arr cut_ptls = {0};
            arr_reserve(&cut_ptls, anchored.len + 1U);
            if (anchored.len) arr_append(&cut_ptls, anchored.v, anchored.len);
            arr_push(&cut_ptls, prev);
            ok = map_wall_build_split(
                    &eff, cut_ptls.v, cut_ptls.len, ctx->tol,
                    (struct map_wall_out) { .mesh = &split_mesh, .caps = &split_caps });
            draw_mesh = &split_mesh;
            draw_caps = &split_caps;
        }
        if (ok) {
            struct assets_tex tex = editor_ent_tex(eff_ref);
            struct assets_tex cap_tex = eff.style.end_cap.enabled
                ? editor_ent_tex(eff_cap) : (struct assets_tex) {0};
            bool missing = (tex.tex == 0) && editor_asset_is_missing(eff_ref);
            editor_render_mesh(
                    ctx, draw_mesh, tex, wall->style.tint,
                    editor_st.untex.wall, missing, true, hi_wall);
            if (missing && !ctx->skip_base)
                editor_render_missing_flat_outline(ctx, ctx->layers.base, &e->flat, wall->style.tint.a);
            editor_render_wall_caps(
                    ctx, &eff, eff_cap, cap_tex, draw_caps, hi_wall);
        }
    }

    if (e && vis && ctx->draw_overlays && session_is_selected(wall->id) &&
        wall->id != ctx->ed->curve_edit.entity)
    {
        editor_draw_flat_centerline(
                ctx->layers.ov, ctx->layers.ov, &e->flat, &e->flat,
                editor_st.select.centerline.color, editor_st.select.centerline.width);
    }

    const struct map_curve_flat *host_flat = e ? &e->flat : nullptr;
    for (size_t pi = 0; pi < anchored.len; ++pi) {
        const struct map_portal *ptl = anchored.v[pi];
        if (!vis && !bbox_empty(ctx->vis.world)) {
            double ppad = fmax(map_portal_width(ptl), 1.0);
            struct bbox pb = map_portal_bounds(ptl, &eff);
            if (!bbox_empty(pb) && !bbox_intersects(bbox_pad(pb, ppad), ctx->vis.world))
                continue;
        }
        bool hi_ptl = editor_render_hi_entity(ctx, layer_id, ptl->id);
        editor_render_portal_one(ctx, ptl, &eff, host_flat, hi_ptl, 255);
    }

    map_asset_ref_free(&pick_ref);
    map_asset_ref_free(&pick_cap);
}

static void editor_render_entity_item(
        const struct editor_render_ctx *rc, const struct map_layer *layer, map_id id)
{
    enum map_kind kind = map_id_kind(id);
    if (rc->pass == editor_ent_heights_only &&
        (kind == map_kind_wall || kind == map_kind_portal || kind == map_kind_text))
    {
        return;
    }

    bool hi_ent = editor_render_hi_entity(rc, layer->id, id);
    if (kind == map_kind_brush) {
        const struct map_brush *br = map_brush_get_c(rc->m, id);
        if (br) editor_render_brush_one(rc, br, hi_ent);
    }
    else if (kind == map_kind_path) {
        const struct map_path *p = map_path_get_c(rc->m, id);
        if (p) editor_render_path_item(rc, p, hi_ent);
    }
    else if (kind == map_kind_wall) {
        const struct map_wall *w = map_wall_get_c(rc->m, id);
        if (w) editor_render_wall_item(rc, w, layer->id);
    }
    else if (kind == map_kind_portal) {
        const struct map_portal *ptl = map_portal_get_c(rc->m, id);
        if (!ptl) return;
        if (!bbox_empty(rc->vis.world)) {
            double pad = fmax(map_portal_width(ptl), 1.0);
            struct bbox pb = map_portal_bounds(ptl, nullptr);
            if (!bbox_empty(pb) && !bbox_intersects(bbox_pad(pb, pad), rc->vis.world))
                return;
        }
        editor_render_portal_one(rc, ptl, nullptr, nullptr, hi_ent, 255);
    }
    else if (kind == map_kind_object) {
        const struct map_object *obj = map_object_get_c(rc->m, id);
        if (obj) editor_render_object_one(rc, obj, hi_ent);
    }
    else if (kind == map_kind_text) {
        const struct map_text *txt = map_text_get_c(rc->m, id);
        if (txt) {
            map_id skip = (!rc->use_proj_px &&
                           (rc->draw_overlays || rc->pass == editor_ent_lit_albedo))
                ? editor_text_edit_entity() : map_id_nil;
            editor_render_text_one(rc, txt, hi_ent, skip);
        }
    }
    else if (kind == map_kind_area_op) {
        const struct map_area *area = nullptr;
        const struct map_area_op *op = map_area_op_get_c(rc->m, id, &area);
        if (!op || !area) return;
        if (rc->pass == editor_ent_heights_only && op->kind == map_area_op_wall) return;
        editor_render_area_op(rc, area, op, layer->id);
    }
}

void editor_render_entities(const struct editor_render_ctx *ctx)
{
    if (!ctx || !ctx->ed || !ctx->m || !ctx->lvl) return;

    struct editor_render_ctx rc = *ctx;
    rc.ed->cache.frame++;
    editor_brush_gpu_sweep(rc.ed, rc.m);
    if (!rc.use_proj_px) {
        rc.ppc = editor_px_per_cell();
        rc.tol = editor_curve_canvas_tol;
        rc.world_proj = editor_world_proj(rc.area);
    }
    if (rc.pass == editor_ent_lit_albedo || rc.pass == editor_ent_heights_only)
        rc.draw_overlays = false;
    rc.hi.active = rc.draw_overlays && session_highlight_active();
    rc.hi.has_sel = session_select_count() > 0;
    rc.hi.tint = rc.hi.active ? session_highlight_tint() : rgba_nil();

    for (size_t li = 0; li < rc.lvl->layers.len; ++li) {
        const struct map_layer *layer = &rc.lvl->layers.v[li];
        if (!layer->visible) continue;
        if (rc.pass == editor_ent_lit_albedo && !layer->printable) continue;
        if (rc.pass == editor_ent_heights_only && layer->id != rc.only_layer_id) continue;
        rc.skip_base = (rc.pass == editor_ent_unlit_screen && layer->printable);

        for (size_t ii = 0; ii < layer->items.len; ++ii)
            editor_render_entity_item(&rc, layer, layer->items.v[ii]);
    }

    rc.skip_base = false;
    if (rc.draw_overlays)
        editor_render_empty_areas(&rc);
}


// -----------------------------------------------------------------------------
// tool preview helpers
// -----------------------------------------------------------------------------

void editor_render_portal_ctx(
        const struct editor_render_ctx *ctx, const struct map_portal *ptl,
        const struct map_wall *opt_host, const struct map_curve_flat *opt_host_flat,
        bool hi_entity, uint8_t alpha_mul)
{
    editor_render_portal_one(ctx, ptl, opt_host, opt_host_flat, hi_entity, alpha_mul);
}

struct editor_render_ctx editor_preview_render_ctx(render_layer base)
{
    double ppc = editor_px_per_cell();
    return (struct editor_render_ctx) {
        .world_proj = editor_world_proj(editor_canvas_rect()),
        .ppc = ppc,
        .tol = editor_curve_canvas_tol,
        .layers = { .base = base, .hi = base, .ov = base },
    };
}

void editor_draw_path_preview_ctx(
        const struct editor_render_ctx *ctx, const struct map_path *path,
        bool self_intersect_hi, struct map_curve_flat *opt_flat)
{
    if (!ctx || !path || !map_path_valid(path)) return;

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_path_build_mesh(path, ctx->tol, &mesh, &flat)) return;

    struct assets_tex ptex = editor_ent_tex(&path->style.asset);
    bool missing = (ptex.tex == 0) && editor_asset_is_missing(&path->style.asset);
    editor_render_mesh(
            ctx, &mesh, ptex, path->style.tint,
            editor_st.untex.path, missing, true, false);
    if (missing && !ctx->skip_base)
        editor_render_missing_flat_outline(ctx, ctx->layers.base, &flat, path->style.tint.a);

    if (self_intersect_hi && !opt_flat && !ctx->use_proj_px &&
        flat.limit.level != path_limit_ok)
    {
        editor_draw_flat_limits(ctx->layers.base + 1, &flat, &flat);
    }

    if (opt_flat) {
        map_curve_flat_free(opt_flat);
        *opt_flat = flat;
        flat = (struct map_curve_flat) {0};
    }
}

void editor_draw_path_preview(
        render_layer base, const struct map_path *path, bool self_intersect_hi,
        struct map_curve_flat *opt_flat)
{
    struct editor_render_ctx ctx = editor_preview_render_ctx(base);
    editor_draw_path_preview_ctx(&ctx, path, self_intersect_hi, opt_flat);
}

void editor_draw_wall_preview_ctx(
        const struct editor_render_ctx *ctx, const struct map_wall *wall,
        const struct map_portal *const *anchored, size_t n,
        struct map_curve_flat *opt_flat)
{
    if (!ctx || !wall || !map_wall_valid(wall)) return;

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(arr_cleanup) map_wall_cap_arr caps = {0};
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_wall_build_split(
            wall, anchored, n, ctx->tol,
            (struct map_wall_out) {
                .mesh = &mesh, .caps = &caps, .flat = opt_flat ? &flat : nullptr,
            }))
        return;

    struct assets_tex wtex = editor_ent_tex(&wall->style.asset);
    bool missing = (wtex.tex == 0) && editor_asset_is_missing(&wall->style.asset);
    editor_render_mesh(
            ctx, &mesh, wtex, wall->style.tint,
            editor_st.untex.wall, missing, true, false);
    if (missing && !ctx->skip_base && opt_flat)
        editor_render_missing_flat_outline(ctx, ctx->layers.base, &flat, wall->style.tint.a);

    struct assets_tex cap_tex = wall->style.end_cap.enabled
        ? editor_ent_tex(&wall->style.end_cap.asset) : (struct assets_tex) {0};
    editor_render_wall_caps(ctx, wall, &wall->style.end_cap.asset, cap_tex, &caps, false);

    if (opt_flat) {
        map_curve_flat_free(opt_flat);
        *opt_flat = flat;
        flat = (struct map_curve_flat) {0};
    }
}

void editor_draw_wall_preview(
        render_layer base, const struct map_wall *wall,
        const struct map_portal *const *anchored, size_t n,
        struct map_curve_flat *opt_flat)
{
    struct editor_render_ctx ctx = editor_preview_render_ctx(base);
    editor_draw_wall_preview_ctx(&ctx, wall, anchored, n, opt_flat);
}

void editor_draw_portal_preview(
        render_layer base, const struct map_portal *ptl, const struct map_wall *opt_host)
{
    if (!ptl || !map_portal_valid(ptl)) return;
    struct editor_render_ctx ctx = editor_preview_render_ctx(base);
    editor_render_portal_one(&ctx, ptl, opt_host, nullptr, false, 255);
}
