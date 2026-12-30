/* render_objects.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// recolor & object rendering
// -----------------------------------------------------------------------------

bool editor_asset_is_colorable(
        struct assets_db *db, asset_id aid, struct assets_info *opt_out)
{
    if (!db || !aid) return false;
    struct assets_info info = {0};
    if (!assets_db_info(db, aid, &info) || !(info.flags & asset_flag_colorable))
        return false;
    if (opt_out) *opt_out = info;
    return true;
}

bool editor_ref_is_colorable(
        struct assets_db *db, const struct map_asset_ref *aref, struct assets_info *opt_out)
{
    return editor_asset_is_colorable(db, editor_ref_aid(aref), opt_out);
}

struct render_tex_recolor editor_build_recolor(
        struct assets_db *db, const struct map_asset_ref *aref, struct rgba custom_color)
{
    if (custom_color.a == 0) return (struct render_tex_recolor) {0};
    struct assets_info info = {0};
    if (!editor_ref_is_colorable(db, aref, &info))
        return (struct render_tex_recolor) {0};

    struct render_tex_recolor out = { .color = custom_color };
    if (info.color_override.enabled) {
        out.has_override = true;
        out.min_redness = info.color_override.min_redness;
        out.red_tolerance = info.color_override.red_tolerance;
        out.min_saturation = info.color_override.min_saturation;
    }
    return out;
}

void editor_render_object_one(
        const struct editor_render_ctx *rc, const struct map_object *obj, bool draw_hi)
{
    if (!rc || !obj) return;

    struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(rc, obj->id, &obj->asset, &pick_ref, &eff_ref);

    struct map_object eff = *obj;
    eff.asset = *eff_ref;
    editor_ref_fill_dims(&eff.asset);

    if (!bbox_empty(rc->vis.world)) {
        struct bbox ob = map_object_bounds(&eff);
        if (!bbox_empty(ob) && !bbox_intersects(ob, rc->vis.world)) {
            map_asset_ref_free(&pick_ref);
            return;
        }
    }

    struct assets_tex tex = editor_ent_tex(eff_ref);
    if (!eff.asset.w && tex.w) eff.asset.w = tex.w;
    if (!eff.asset.h && tex.h) eff.asset.h = tex.h;

    struct rect dst = editor_ctx_quad_rect(
            rc, eff.pos, map_object_width(&eff), map_object_height(&eff));
    struct render_tex_recolor recolor = editor_build_recolor(
            session_assets_db(), eff_ref, eff.custom_color);

    if (!rc->skip_base) {
        if (tex.tex != 0) {
            render_tex(rc->layers.base, tex.tex, dst, (struct render_tex_opts) {
                .tint = eff.tint,
                .recolor = recolor,
                .uv = tex.uv,
                .angle = (float) eff.angle,
                .flip_x = eff.flip.x,
                .flip_y = eff.flip.y,
            });
        }
        else if (editor_asset_is_missing(eff_ref)) {
            if (rc->pass != editor_ent_heights_only) {
                double ow = map_object_width(&eff);
                double oh = map_object_height(&eff);
                editor_render_missing_rect(
                        rc->layers.base, dst, (float) eff.angle, 0.0f, eff.tint.a);
                editor_render_missing_cross(
                        rc, rc->layers.base, eff.pos, ow, oh, eff.angle, eff.tint.a);
            }
        }
        else {
            struct rgba col = rgba_eq(eff.tint, rgba_white())
                ? editor_st.untex.scatter : eff.tint;
            render_rect(rc->layers.base, dst, (struct render_rect_opts) {
                .fill = col,
                .stroke = editor_st.object.fallback.color,
                .stroke_width = editor_st.object.fallback.width,
                .angle = (float) eff.angle,
            });
        }
    }

    if (rc->draw_overlays && draw_hi && rc->hi.tint.a > 0) {
        struct rgba hcol = editor_compose_hi_alpha(rc->hi.tint, eff.tint.a);
        if (hcol.a > 0) {
            if (tex.tex != 0) {
                render_tex(rc->layers.hi, tex.tex, dst, (struct render_tex_opts) {
                    .tint = hcol,
                    .uv = tex.uv,
                    .angle = (float) eff.angle,
                    .flip_x = eff.flip.x,
                    .flip_y = eff.flip.y,
                    .alpha_mask = true,
                });
            }
            else {
                render_rect(rc->layers.hi, dst, (struct render_rect_opts) {
                    .fill = hcol,
                    .angle = (float) eff.angle,
                });
            }
        }
    }

    if (rc->draw_overlays && eff.id != map_id_nil && session_is_selected(eff.id)) {
        render_rect(rc->layers.ov, dst, (struct render_rect_opts) {
            .stroke = editor_st.select.outline.color,
            .stroke_width = editor_st.select.outline.width,
            .angle = (float) eff.angle,
        });
    }

    map_asset_ref_free(&pick_ref);
}


// -----------------------------------------------------------------------------
// text rendering
// -----------------------------------------------------------------------------

struct font_spec editor_text_font_spec(const struct map_text *txt, double ppc)
{
    assert(txt);
    enum font_face face = font_sys_resolve(
            strbuf_str(&txt->font.family), strbuf_str(&txt->font.style), nullptr);
    uint16_t draw_px = (uint16_t) lround(locus_bound(txt->font.size * ppc, 1.0, 2048.0));
    return make_font_sdf(face, draw_px);
}

void editor_text_measure_world(
        const struct map_text *txt, struct str s, double *out_w, double *out_h)
{
    assert(txt && out_w && out_h);
    enum font_face face = font_sys_resolve(
            strbuf_str(&txt->font.family), strbuf_str(&txt->font.style), nullptr);
    constexpr uint16_t ref_px = 48;
    struct dim d_ref = font_measure(make_font_sdf(face, ref_px), s);

    *out_w = s.len
        ? fmax(((double) d_ref.w / (double) ref_px) * txt->font.size, 0.05 * txt->font.size)
        : 0.5 * txt->font.size;
    *out_h = fmax(((double) d_ref.h / (double) ref_px) * txt->font.size, txt->font.size);
}

static void editor_render_text_overlays(
        const struct editor_render_ctx *rc, const struct map_text *txt,
        struct rect box_dst, struct font_spec spec, struct pos spos,
        struct str s, enum font_align align, bool draw_hi)
{
    if (!rc->draw_overlays) return;

    if (rc->m && txt->layer_id != map_id_nil && !rc->use_proj_px && session_nonprint_outline()) {
        const struct map_layer *lyr = map_layer_c(rc->m, txt->layer_id, nullptr);
        if (lyr && !lyr->printable) {
            unit outset = editor_st.text.nonprint.outset;
            struct rect np_dst = make_rect(
                    box_dst.x - outset, box_dst.y - outset,
                    box_dst.w + 2 * outset, box_dst.h + 2 * outset);
            float box_r = txt->box.enabled
                ? fminf((float) (txt->box.radius * rc->ppc),
                        0.5f * (float) locus_min(box_dst.w, box_dst.h))
                : 0.0f;
            render_rect(rc->layers.ov, np_dst, (struct render_rect_opts) {
                .stroke = editor_st.text.nonprint.stroke.color,
                .stroke_width = editor_st.text.nonprint.stroke.width,
                .radius = box_r > 0.0f ? box_r + (float) outset : 0.0f,
                .angle = (float) txt->angle,
                .dash = editor_dash_default(),
            });
        }
    }

    if (draw_hi && rc->hi.tint.a > 0) {
        if (txt->box.enabled) {
            uint8_t base_a = txt->box.fill.a > 0 ? txt->box.fill.a : txt->color.a;
            struct rgba hcol = editor_compose_hi_alpha(rc->hi.tint, base_a);
            if (hcol.a > 0) {
                render_rect(rc->layers.hi, box_dst, (struct render_rect_opts) {
                    .fill = hcol,
                    .radius = (float) (txt->box.radius * rc->ppc),
                    .angle = (float) txt->angle,
                });
            }
        }
        else if (s.len > 0) {
            struct rgba hcol = editor_compose_hi_alpha(rc->hi.tint, txt->color.a);
            if (hcol.a > 0) {
                render_text(rc->layers.hi, spec, spos, s,
                        (struct render_text_opts) {
                            .fg = hcol,
                            .angle = (float) txt->angle,
                            .align = align,
                            .centered = true,
                        });
            }
        }
    }

    if (txt->id != map_id_nil && session_is_selected(txt->id)) {
        render_rect(rc->layers.ov, box_dst, (struct render_rect_opts) {
            .stroke = editor_st.select.outline.color,
            .stroke_width = editor_st.select.outline.width,
            .angle = (float) txt->angle,
        });
    }
}

void editor_render_text_one(
        const struct editor_render_ctx *rc, const struct map_text *txt,
        bool draw_hi, map_id skip_id)
{
    if (!rc || !txt || (skip_id != map_id_nil && txt->id == skip_id)) return;
    if (!f64_is_pos(txt->font.size) || !f64_is_pos(rc->ppc)) return;

    struct str s = strbuf_str(&txt->text);
    double world_w = 0.0, world_h = 0.0;
    editor_text_measure_world(txt, s, &world_w, &world_h);

    if (txt->id != map_id_nil && !rc->use_proj_px && s.len > 0)
        session_sync_text_dim(txt->id, world_w, world_h);

    double pad2 = txt->box.enabled ? (2.0 * txt->box.padding * txt->font.size) : 0.0;
    double box_w = world_w + pad2;
    double box_h = world_h + pad2;

    if (!bbox_empty(rc->vis.world)) {
        struct bbox tb = map_obb_bounds(txt->pos, box_w, box_h, txt->angle);
        if (!bbox_empty(tb) && !bbox_intersects(tb, rc->vis.world)) return;
    }

    struct rect box_dst = editor_ctx_quad_rect(rc, txt->pos, box_w, box_h);
    struct pt sp = editor_ctx_world_to_screen_pt(rc, txt->pos);
    struct pos spos = make_pos(editor_clamp_screen_px(sp.x), editor_clamp_screen_px(sp.y));
    struct font_spec spec = editor_text_font_spec(txt, rc->ppc);
    enum font_align align = (enum font_align) txt->font.align;

    if (!rc->skip_base && txt->box.enabled) {
        render_rect(rc->layers.base, box_dst, (struct render_rect_opts) {
            .fill = txt->box.fill,
            .stroke = txt->box.border,
            .stroke_width = (float) (txt->box.border_w * rc->ppc),
            .radius = (float) (txt->box.radius * rc->ppc),
            .angle = (float) txt->angle,
        });
    }

    if (!rc->skip_base && s.len > 0) {
        float halo_w = txt->halo.enabled
            ? (float) (txt->halo.width * txt->font.size * rc->ppc) : 0.0f;
        render_text(rc->layers.base, spec, spos, s,
                (struct render_text_opts) {
                    .fg = txt->color,
                    .halo = txt->halo.enabled ? txt->halo.color : rgba_nil(),
                    .halo_width = halo_w,
                    .angle = (float) txt->angle,
                    .align = align,
                    .centered = true,
                });
    }

    editor_render_text_overlays(rc, txt, box_dst, spec, spos, s, align, draw_hi);
}


// -----------------------------------------------------------------------------
// object & bundle previews + offscreen bundle thumbnail
// -----------------------------------------------------------------------------

struct editor_bundle_rc {
    const struct editor_render_ctx *rc;
    const struct map_bundle *b;
    struct map_bundle_stamp_opts opts;
    double scale;
    double ca;
    double sa;
    uint8_t alpha_mul;
    bool flip_odd;
};

static void editor_bundle_xform_portal(
        const struct editor_bundle_rc *brc, struct map_portal *p, bool hosted)
{
    p->scale *= brc->scale;
    if (!hosted) {
        (void) map_bundle_xform_pt(
                p->pos, brc->b->origin, brc->opts, brc->scale, brc->ca, brc->sa, &p->pos);
        if (brc->opts.flip.x) { p->angle = f64_pi - p->angle; p->flipped = !p->flipped; }
        if (brc->opts.flip.y) { p->angle = -p->angle; p->flipped = !p->flipped; }
        p->angle += brc->opts.angle;
    }
    else {
        p->host.offset *= brc->scale;
        if (brc->flip_odd) {
            p->host.offset = -p->host.offset;
            p->flipped = !p->flipped;
        }
    }
    p->light.tint.a = editor_scale_alpha(p->light.tint.a, brc->alpha_mul);
}

static void editor_bundle_render_hosted_wall_portals(
        const struct editor_bundle_rc *brc, uint32_t host_local_id,
        const struct map_wall *host_w, uint32_t area_op_ix)
{
    for (size_t j = 0; j < brc->b->items.len; ++j) {
        const struct map_bundle_item *pj = &brc->b->items.v[j];
        if (pj->kind != map_kind_portal || pj->host_local_id != host_local_id)
            continue;
        if (area_op_ix != UINT32_MAX && pj->area_op_ix != area_op_ix)
            continue;
        locus_cleanup(map_portal_free) struct map_portal p = map_portal_clone(&pj->portal);
        editor_bundle_xform_portal(brc, &p, true);
        editor_render_portal_ctx(brc->rc, &p, host_w, nullptr, false, brc->alpha_mul);
    }
}

static void editor_bundle_render_area(
        const struct editor_bundle_rc *brc, const struct map_bundle_item *it)
{
    locus_cleanup(map_area_free) struct map_area a = map_area_clone(&it->area);
    if (!map_bundle_xform_pt(
            a.origin, brc->b->origin, brc->opts, brc->scale, brc->ca, brc->sa, &a.origin))
        return;
    for (size_t r = 0; r < a.rings.len; ++r) {
        if (!map_bundle_xform_curve(&a.rings.v[r].curve, brc->b->origin, brc->opts, brc->scale))
            return;
    }

    for (size_t j = 0; j < a.ops.len; ++j) {
        struct map_area_op *op = &a.ops.v[j];
        if (op->kind == map_area_op_floor) {
            if (brc->flip_odd) {
                op->floor.rotation = -op->floor.rotation;
                op->floor.border.flip = !op->floor.border.flip;
            }
            op->floor.rotation += brc->opts.angle;
            op->floor.tint.a = editor_scale_alpha(op->floor.tint.a, brc->alpha_mul);
        }
        else if (op->kind == map_area_op_wall) {
            if (brc->flip_odd) op->wall.flip = !op->wall.flip;
            op->wall.tint.a = editor_scale_alpha(op->wall.tint.a, brc->alpha_mul);
        }
        else if (op->kind == map_area_op_path) {
            if (brc->flip_odd) op->path.flip = !op->path.flip;
            op->path.tint.a = editor_scale_alpha(op->path.tint.a, brc->alpha_mul);
        }
        else if (op->kind == map_area_op_scatter) {
            op->scatter.tint.a = editor_scale_alpha(op->scatter.tint.a, brc->alpha_mul);
        }
    }

    locus_cleanup(map_area_geom_free) struct map_area_geom geom = {0};
    if (!map_area_eval_geom(&a, brc->rc->tol, &geom)) return;

    for (size_t j = 0; j < a.ops.len; ++j) {
        const struct map_area_op *op = &a.ops.v[j];
        editor_render_area_op_direct(brc->rc, &a, &geom, op, map_id_nil);
        if (op->kind != map_area_op_wall) continue;
        for (size_t r = 0; r < a.rings.len; ++r) {
            if (!map_area_op_targets_ring(op, a.rings.v[r].id)) continue;
            struct map_wall hw = map_area_op_wall_view(op, &a.rings.v[r]);
            editor_bundle_render_hosted_wall_portals(brc, it->local_id, &hw, (uint32_t) j);
        }
    }
}

static void editor_bundle_render_wall(
        const struct editor_bundle_rc *brc, const struct map_bundle_item *it)
{
    locus_cleanup(map_wall_free) struct map_wall w = map_wall_clone(&it->wall);
    if (!map_bundle_xform_curve(&w.curve, brc->b->origin, brc->opts, brc->scale)) return;
    if (brc->flip_odd) w.style.flip = !w.style.flip;
    w.style.tint.a = editor_scale_alpha(w.style.tint.a, brc->alpha_mul);

    locus_cleanup(arr_cleanup) map_portal_arr p_clones = {0};
    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    for (size_t j = 0; j < brc->b->items.len; ++j) {
        const struct map_bundle_item *pj = &brc->b->items.v[j];
        if (pj->kind != map_kind_portal || pj->host_local_id != it->local_id) continue;
        struct map_portal p = map_portal_clone(&pj->portal);
        editor_bundle_xform_portal(brc, &p, true);
        arr_push(&p_clones, p);
    }
    for (size_t j = 0; j < p_clones.len; ++j)
        arr_push(&anchored, &p_clones.v[j]);
    editor_draw_wall_preview_ctx(brc->rc, &w, anchored.v, anchored.len, nullptr);
    for (size_t j = 0; j < p_clones.len; ++j) {
        editor_render_portal_ctx(brc->rc, &p_clones.v[j], &w, nullptr, false, brc->alpha_mul);
        map_portal_free(&p_clones.v[j]);
    }
}

static void editor_bundle_render_items(
        const struct editor_render_ctx *rc, const struct map_bundle *b,
        struct map_bundle_stamp_opts opts, uint8_t alpha_mul)
{
    struct editor_bundle_rc brc = {
        .rc = rc,
        .b = b,
        .opts = opts,
        .scale = (opts.scale == 0.0) ? 1.0 : opts.scale,
        .ca = (opts.angle != 0.0) ? cos(opts.angle) : 1.0,
        .sa = (opts.angle != 0.0) ? sin(opts.angle) : 0.0,
        .alpha_mul = alpha_mul,
        .flip_odd = (opts.flip.x != opts.flip.y),
    };

    for (size_t i = 0; i < b->items.len; ++i) {
        const struct map_bundle_item *it = &b->items.v[i];
        switch (it->kind)
        {
        case map_kind_object: {
            locus_cleanup(map_object_free) struct map_object o = map_object_clone(&it->object);
            if (!map_bundle_xform_pt(o.pos, b->origin, opts, brc.scale, brc.ca, brc.sa, &o.pos))
                break;
            o.scale *= brc.scale;
            if (opts.flip.x) { o.angle = -o.angle; o.flip.x = !o.flip.x; }
            if (opts.flip.y) { o.angle = -o.angle; o.flip.y = !o.flip.y; }
            o.angle += opts.angle;
            o.tint.a = editor_scale_alpha(o.tint.a, alpha_mul);
            editor_render_object_one(rc, &o, false);
            break;
        }
        case map_kind_text: {
            locus_cleanup(map_text_free) struct map_text t = map_text_clone(&it->text);
            if (!map_bundle_xform_pt(t.pos, b->origin, opts, brc.scale, brc.ca, brc.sa, &t.pos))
                break;
            double nsz = locus_bound(t.font.size * brc.scale, map_text_min_size, map_text_max_size);
            double ratio = nsz / t.font.size;
            t.font.size = nsz;
            if (t.cached_dim.w > 0.0) t.cached_dim.w *= ratio;
            if (t.cached_dim.h > 0.0) t.cached_dim.h *= ratio;
            if (brc.flip_odd) t.angle = -t.angle;
            t.angle += opts.angle;
            t.color.a = editor_scale_alpha(t.color.a, alpha_mul);
            t.box.fill.a = editor_scale_alpha(t.box.fill.a, alpha_mul);
            editor_render_text_one(rc, &t, false, map_id_nil);
            break;
        }
        case map_kind_path: {
            locus_cleanup(map_path_free) struct map_path p = map_path_clone(&it->path);
            if (!map_bundle_xform_curve(&p.curve, b->origin, opts, brc.scale)) break;
            if (brc.flip_odd) p.style.flip = !p.style.flip;
            p.style.tint.a = editor_scale_alpha(p.style.tint.a, alpha_mul);
            editor_draw_path_preview_ctx(rc, &p, false, nullptr);
            break;
        }
        case map_kind_wall: {
            editor_bundle_render_wall(&brc, it);
            break;
        }
        case map_kind_portal: {
            if (it->host_local_id != 0) break;
            locus_cleanup(map_portal_free) struct map_portal p = map_portal_clone(&it->portal);
            editor_bundle_xform_portal(&brc, &p, false);
            editor_render_portal_ctx(rc, &p, nullptr, nullptr, false, alpha_mul);
            break;
        }
        case map_kind_area: {
            editor_bundle_render_area(&brc, it);
            break;
        }
        default: { break; }
        }
    }
}

void editor_draw_object_preview(render_layer base, const struct map_object *obj)
{
    if (!obj || !map_object_valid(obj)) return;
    const typeof(editor_st.object.preview) *ps = &editor_st.object.preview;
    struct editor_render_ctx rc = editor_preview_render_ctx(base);
    struct map_object ghost = *obj;
    ghost.id = map_id_nil;
    ghost.tint.a = editor_scale_alpha(ghost.tint.a, ps->alpha);
    editor_render_object_one(&rc, &ghost, false);

    struct rect obb = editor_ctx_quad_rect(
            &rc, obj->pos, map_object_width(obj), map_object_height(obj));
    render_rect(base + 1, obb, (struct render_rect_opts) {
        .stroke = ps->outline.color,
        .stroke_width = ps->outline.width,
        .angle = (float) obj->angle,
    });
}

void editor_draw_bundle_preview(
        render_layer base, const struct map_bundle *bundle,
        struct map_bundle_stamp_opts opts)
{
    if (!bundle || !map_bundle_valid(bundle) || !pt_finite(opts.pos) || !isfinite(opts.angle))
        return;

    const typeof(editor_st.object.preview) *ps = &editor_st.object.preview;
    struct editor_render_ctx rc = editor_preview_render_ctx(base);
    editor_bundle_render_items(&rc, bundle, opts, ps->alpha);

    double scale = (opts.scale == 0.0) ? 1.0 : opts.scale;
    double bw = fmax(bundle->dim.w * scale, 0.25);
    double bh = fmax(bundle->dim.h * scale, 0.25);
    struct rect obb = editor_ctx_quad_rect(&rc, opts.pos, bw, bh);
    render_rect(base + 1, obb, (struct render_rect_opts) {
        .stroke = ps->outline.color,
        .stroke_width = ps->outline.width,
        .angle = (float) opts.angle,
    });
}

static struct bbox editor_bundle_tight_bounds(const struct map_bundle *bundle)
{
    struct bbox bb = bbox_nil();
    bool any = false;
    for (size_t i = 0; i < bundle->items.len; ++i) {
        const struct map_bundle_item *it = &bundle->items.v[i];
        struct bbox ib = bbox_nil();
        switch (it->kind)
        {
        case map_kind_object: { ib = map_object_bounds(&it->object); break; }
        case map_kind_text:   { ib = map_text_bounds(&it->text); break; }
        case map_kind_path:   { ib = map_path_bounds(&it->path); break; }
        case map_kind_wall:   { ib = map_wall_bounds(&it->wall); break; }
        case map_kind_portal: {
            if (it->host_local_id == 0) ib = map_portal_bounds(&it->portal, nullptr);
            break;
        }
        case map_kind_area:   { ib = map_area_bounds(&it->area); break; }
        case map_kind_light:  { ib = map_light_bounds(&it->light); break; }
        default:              { break; }
        }
        if (bbox_valid(ib) && !bbox_empty(ib)) {
            bb = any ? bbox_union(bb, ib) : ib;
            any = true;
        }
    }
    if (any) return bb;
    double hw = 0.5 * fmax(bundle->dim.w, 1.0);
    double hh = 0.5 * fmax(bundle->dim.h, 1.0);
    return make_bbox(
            bundle->origin.x - hw, bundle->origin.y - hh,
            bundle->origin.x + hw, bundle->origin.y + hh);
}

struct image editor_render_bundle_thumb(const struct map_bundle *bundle, uint32_t size_px)
{
    if (!bundle || !size_px || !bundle->items.len || !map_bundle_valid(bundle))
        return (struct image) {0};
    if (!engine_has_gl()) return (struct image) {0};

    assets_export_scope(session_assets_db());

    struct bbox bb = editor_bundle_tight_bounds(bundle);
    double span = fmax(fmax(bbox_w(bb), bbox_h(bb)), 1e-3);
    double ppc = ((double) size_px * 0.84) / span;
    if (!f64_is_pos(ppc)) return (struct image) {0};

    double proj_w = (double) size_px / ppc;
    double proj_h = (double) size_px / ppc;
    struct pt center = bbox_center(bb);
    struct render_proj proj = make_render_proj(
            center.x - 0.5 * proj_w, center.y - 0.5 * proj_h, proj_w, proj_h);

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim((unit) size_px, (unit) size_px),
        .area = make_rect(0, 0, (unit) size_px, (unit) size_px),
        .fmt = render_target_fmt_srgb8,
    });
    if (!rt) return (struct image) {0};

    render_target_begin(rt, rgba_nil());
    {
        render_layer bl = render_layer_push(4);
        struct editor_render_ctx rc = {
            .area = make_rect(0, 0, (unit) size_px, (unit) size_px),
            .world_proj = proj,
            .ppc = ppc,
            .tol = editor_curve_tol(ppc),
            .layers = { .base = bl, .hi = bl, .ov = bl },
            .use_proj_px = true,
        };
        struct map_bundle_stamp_opts opts = {
            .pos = bundle->origin,
            .scale = 1.0,
        };
        editor_bundle_render_items(&rc, bundle, opts, 255);
        render_layer_pop();
    }
    render_target_end();

    struct image img = render_target_read(rt);
    render_target_free(rt);
    return img;
}
