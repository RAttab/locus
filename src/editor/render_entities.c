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
    if (eng.w <= 0 || eng.h <= 0 || ppc <= 0.0 || !isfinite(ppc))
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
    return (ppc > 0.0 && isfinite(ppc)) ? locus_bound(0.5 / ppc, 1e-4, 0.05) : 0.02;
}

void editor_mesh_cache_invalidate(struct editor_mesh_cache *c)
{
    if (c) c->gen++;
}

static void editor_mesh_entry_free(struct editor_mesh_entry *e)
{
    mesh_free(&e->mesh);
    map_curve_flat_free(&e->flat);
    arr_free(&e->caps);
    *e = (struct editor_mesh_entry) {0};
}

void editor_mesh_cache_free(struct editor *ed)
{
    if (!ed) return;
    for (size_t i = 0; i < ed->cache.entries.len; ++i)
        editor_mesh_entry_free(&ed->cache.entries.v[i]);
    arr_free(&ed->cache.entries);
    htable_free(&ed->cache.index);
    ed->cache = (struct editor_mesh_cache) {0};
}

static struct editor_mesh_entry *editor_mesh_cache_slot(
        struct editor_mesh_cache *c, map_id id, bool *out_fresh,
        double tol, uint64_t pick_gen)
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

static struct assets_tex editor_ent_tex(const struct map_asset_ref *ref)
{
    struct assets_db *db = session_assets_db();
    if (!db || strbuf_empty(&ref->uri)) return (struct assets_tex) {0};
    asset_id aid = ref->asset_id ? ref->asset_id : assets_uri_id(strbuf_str(&ref->uri));
    return aid ? assets_db_tex_get(db, aid) : (struct assets_tex) {0};
}

static struct rgba editor_compose_hi_alpha(struct rgba hi, uint8_t ent_alpha)
{
    hi.a = (uint8_t) (((uint32_t) hi.a * (uint32_t) ent_alpha + 127U) / 255U);
    return hi;
}

static struct rect editor_world_quad_rect(
        struct pt center_w, double w_world, double h_world, double ppc)
{
    struct pt c = session_world_to_screen_pt(center_w);
    double w_px = fmax(w_world * ppc, 1.0);
    double h_px = fmax(h_world * ppc, 1.0);
    return make_rect(
            (unit) llround(c.x - 0.5 * w_px),
            (unit) llround(c.y - 0.5 * h_px),
            locus_max((unit) llround(w_px), (unit) 1),
            locus_max((unit) llround(h_px), (unit) 1));
}

static struct rect editor_cap_rect(
        const struct map_wall *wall, const struct map_asset_ref *cap_ref,
        struct assets_tex cap_tex, struct map_wall_cap cap, double ppc)
{
    uint32_t cw = cap_ref->w ? cap_ref->w : cap_tex.w;
    uint32_t ch = cap_ref->h ? cap_ref->h : cap_tex.h;
    double aspect = (cw > 0 && ch > 0) ? ((double) cw / (double) ch) : 1.0;
    return editor_world_quad_rect(cap.pos, wall->thickness * aspect, wall->thickness, ppc);
}

static void editor_draw_flat_centerline(
        render_layer layer, const struct map_curve_flat *flat, struct rgba col, float width)
{
    for (size_t e = 0; e < flat->edge_seg.len; ++e) {
        struct pos a = editor_world_to_screen(flat->pts.v[e]);
        struct pos b = editor_world_to_screen(flat->pts.v[(e + 1) % flat->pts.len]);
        render_line(layer, (struct line) { a, b }, (struct render_line_opts) {
            .a_fg = col, .width = width, .cap = render_cap_round,
        });
    }
}

static void editor_resolve_entity_asset(
        map_id id, const struct map_asset_ref *orig,
        struct map_asset_ref *scratch, const struct map_asset_ref **out)
{
    if (id && session_pick_entity_asset(id, scratch))
        *out = scratch;
    else
        *out = orig;
}


// -----------------------------------------------------------------------------
// entity renderers (path, wall, portal)
// -----------------------------------------------------------------------------

static void editor_render_portal_one(
        const struct map_portal *ptl,
        const struct map_wall *opt_host,
        const struct map_curve_flat *opt_host_flat,
        render_layer base_layer,
        render_layer hi_layer,
        render_layer ov_layer,
        double ppc,
        bool draw_overlays,
        bool hi_entity,
        struct rgba hi_tint)
{
    struct map_portal_pose pose = {0};
    if (!map_portal_pose_eval(ptl, opt_host, opt_host_flat, &pose)) return;

    struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(ptl->id, &ptl->asset, &pick_ref, &eff_ref);

    double thick = pose.thickness;
    if (ptl->host_id == map_id_nil && eff_ref == &pick_ref && eff_ref->w > 0 && eff_ref->h > 0)
        thick = ptl->width * ((double) eff_ref->h / (double) eff_ref->w);

    struct assets_tex tex = editor_ent_tex(eff_ref);
    struct rect dst = editor_world_quad_rect(pose.center, ptl->width, thick, ppc);

    if (tex.tex != 0) {
        render_tex(base_layer, tex.tex, dst, (struct render_tex_opts) {
            .tint = rgba_white(),
            .uv = tex.uv,
            .angle = (float) pose.angle,
            .flip_y = ptl->flipped,
        });
    }
    else {
        render_rect(base_layer, dst, (struct render_rect_opts) {
            .fill = make_rgba(0x3B, 0x42, 0x52, 0xDC),
            .stroke = ui_st.border.strong,
            .stroke_width = 1.5f,
            .radius = 2.0f,
            .angle = (float) pose.angle,
        });
    }

    if (draw_overlays && hi_entity && hi_tint.a > 0) {
        if (tex.tex != 0) {
            render_tex(hi_layer, tex.tex, dst, (struct render_tex_opts) {
                .tint = hi_tint,
                .uv = tex.uv,
                .angle = (float) pose.angle,
                .flip_y = ptl->flipped,
                .alpha_mask = true,
            });
        }
        else {
            render_rect(hi_layer, dst, (struct render_rect_opts) {
                .fill = hi_tint,
                .radius = 2.0f,
                .angle = (float) pose.angle,
            });
        }
    }

    bool selected = draw_overlays && ptl->id && session_is_selected(ptl->id);
    if (selected) {
        render_rect(ov_layer, dst, (struct render_rect_opts) {
            .stroke = ui_st.accent.fg,
            .stroke_width = 1.5f,
            .radius = 2.0f,
            .angle = (float) pose.angle,
        });
    }

    if (draw_overlays && (selected || session_tool() == session_tool_portal)) {
        struct rgba bcol = (ptl->light_state == map_portal_open)
            ? ui_st.status.ok
            : ((ptl->light_state == map_portal_window) ? ui_st.accent.fg : ui_st.status.error);
        struct pt sc = session_world_to_screen_pt(pose.center);
        unit bw = locus_max((unit) 12, dst.w / 2);
        unit bh = 4;
        struct rect br = make_rect(
                (unit) llround(sc.x) - bw / 2, (unit) llround(sc.y) - bh / 2, bw, bh);
        render_rect(ov_layer, br, (struct render_rect_opts) {
            .fill = bcol,
            .stroke = ui_st.bg.canvas,
            .stroke_width = 1.0f,
            .radius = 2.0f,
            .angle = (float) pose.angle,
        });
    }

    map_asset_ref_free(&pick_ref);
}

static void editor_render_path_item(
        struct editor *ed,
        const struct map_path *path,
        render_layer base_layer,
        render_layer hi_layer,
        render_layer ov_layer,
        struct render_proj world_proj,
        struct bbox vis_world,
        double tol,
        bool draw_overlays,
        bool hi_entity,
        struct rgba hi_tint)
{
    struct map_asset_ref pick_ref = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(path->id, &path->asset, &pick_ref, &eff_ref);

    bool fresh = false;
    struct editor_mesh_entry *e = editor_mesh_cache_slot(
            &ed->cache, path->id, &fresh, tol, session_pick_gen());
    if (!fresh) {
        struct map_path eff = *path;
        eff.asset = *eff_ref;
        e->valid = map_path_build_mesh(&eff, tol, &e->mesh, &e->flat);
        e->gen = ed->cache.gen;
        e->pick_gen = session_pick_gen();
        e->tol = tol;
    }

    if (!e->valid || !e->mesh.elems.len) {
        map_asset_ref_free(&pick_ref);
        return;
    }

    double pad = path->width * locus_max(path->miter_limit, 1.0);
    if (!bbox_empty(vis_world) && !bbox_intersects(bbox_pad(e->flat.bounds, pad), vis_world)) {
        map_asset_ref_free(&pick_ref);
        return;
    }

    struct assets_tex tex = editor_ent_tex(eff_ref);
    if (tex.tex != 0) {
        render_mesh(base_layer, &e->mesh, (struct render_mesh_opts) {
            .color = path->tint, .tex = tex.tex, .edge_aa = true, .area = world_proj,
        });
    }
    else {
        struct rgba fb = rgba_eq(path->tint, rgba_white())
            ? make_rgba(0x8A, 0x95, 0xA5, 0xCC)
            : path->tint;
        render_mesh(base_layer, &e->mesh, (struct render_mesh_opts) {
            .color = fb, .edge_aa = true, .area = world_proj,
        });
    }

    if (draw_overlays && hi_entity && hi_tint.a > 0) {
        struct rgba hcol = editor_compose_hi_alpha(hi_tint, path->tint.a);
        if (hcol.a > 0) {
            render_mesh(hi_layer, &e->mesh, (struct render_mesh_opts) {
                .color = hcol,
                .tex = tex.tex,
                .edge_aa = true,
                .alpha_mask = (tex.tex != 0),
                .area = world_proj,
            });
        }
    }

    if (draw_overlays && session_is_selected(path->id) &&
        path->id != ed->curve_edit_entity)
    {
        editor_draw_flat_centerline(ov_layer, &e->flat, ui_st.accent.fg, 1.5f);
    }

    map_asset_ref_free(&pick_ref);
}

static void editor_render_wall_caps(
        const struct map_wall *wall,
        const struct map_asset_ref *cap_ref,
        struct assets_tex cap_tex,
        const map_wall_cap_arr *caps,
        render_layer base_layer,
        render_layer hi_layer,
        double ppc,
        bool draw_hi,
        struct rgba hi_col)
{
    if (!wall->end_caps || cap_tex.tex == 0 || !caps->len) return;
    bool flip_v = (map_wall_effective_align(wall) == path_align_center) && wall->flip;

    for (size_t i = 0; i < caps->len; ++i) {
        struct rect dst = editor_cap_rect(wall, cap_ref, cap_tex, caps->v[i], ppc);
        render_tex(base_layer, cap_tex.tex, dst, (struct render_tex_opts) {
            .tint = wall->tint,
            .uv = cap_tex.uv,
            .angle = (float) caps->v[i].angle,
            .flip_y = flip_v,
        });
        if (draw_hi && hi_col.a > 0) {
            render_tex(hi_layer, cap_tex.tex, dst, (struct render_tex_opts) {
                .tint = hi_col,
                .uv = cap_tex.uv,
                .angle = (float) caps->v[i].angle,
                .flip_y = flip_v,
                .alpha_mask = true,
            });
        }
    }
}

static void editor_render_wall_item(
        struct editor *ed,
        const struct map *m,
        const struct map_wall *wall,
        map_id layer_id,
        map_id active_layer,
        render_layer base_layer,
        render_layer hi_layer,
        render_layer ov_layer,
        struct render_proj world_proj,
        struct bbox vis_world,
        double ppc,
        double tol,
        bool draw_overlays,
        bool hi_on,
        bool has_sel,
        struct rgba hi_tint)
{
    struct map_asset_ref pick_ref = {0};
    struct map_asset_ref pick_cap = {0};
    const struct map_asset_ref *eff_ref = nullptr;
    editor_resolve_entity_asset(wall->id, &wall->asset, &pick_ref, &eff_ref);

    const struct map_asset_ref *eff_cap = &wall->end_cap;
    if (eff_ref == &pick_ref && pick_ref.asset_id) {
        if (session_resolve_wall_end(pick_ref.asset_id, &pick_cap))
            eff_cap = &pick_cap;
    }

    locus_cleanup(arr_cleanup) map_portal_ref_arr anchored = {0};
    map_wall_portals_collect(m, wall->id, &anchored);

    bool fresh = false;
    struct editor_mesh_entry *e = editor_mesh_cache_slot(
            &ed->cache, wall->id, &fresh, tol, session_pick_gen());
    if (!fresh) {
        struct map_wall eff = *wall;
        eff.asset = *eff_ref;
        e->valid = map_wall_build_split(
                &eff, anchored.v, anchored.len, tol, &e->mesh, &e->caps, &e->flat);
        e->gen = ed->cache.gen;
        e->pick_gen = session_pick_gen();
        e->tol = tol;
    }

    double pad = wall->thickness * locus_max(wall->miter_limit, 1.0) + 1.0;
    bool vis = !e->valid || bbox_empty(vis_world) ||
               bbox_intersects(bbox_pad(e->flat.bounds, pad), vis_world);

    if (e->valid && vis) {
        struct assets_tex tex = editor_ent_tex(eff_ref);
        struct assets_tex cap_tex = editor_ent_tex(eff_cap);
        bool hi_wall = draw_overlays && hi_on &&
            (has_sel ? session_is_selected(wall->id) : (layer_id == active_layer));
        struct rgba hcol = hi_wall ? editor_compose_hi_alpha(hi_tint, wall->tint.a) : rgba_nil();

        if (e->mesh.elems.len > 0) {
            if (tex.tex != 0) {
                render_mesh(base_layer, &e->mesh, (struct render_mesh_opts) {
                    .color = wall->tint, .tex = tex.tex, .edge_aa = true, .area = world_proj,
                });
            }
            else {
                struct rgba fb = rgba_eq(wall->tint, rgba_white())
                    ? make_rgba(0xC8, 0xCE, 0xD8, 0xFF)
                    : wall->tint;
                render_mesh(base_layer, &e->mesh, (struct render_mesh_opts) {
                    .color = fb, .edge_aa = true, .area = world_proj,
                });
            }

            if (hi_wall && hcol.a > 0) {
                render_mesh(hi_layer, &e->mesh, (struct render_mesh_opts) {
                    .color = hcol,
                    .tex = tex.tex,
                    .edge_aa = true,
                    .alpha_mask = (tex.tex != 0),
                    .area = world_proj,
                });
            }
        }

        editor_render_wall_caps(
                wall, eff_cap, cap_tex, &e->caps,
                base_layer, hi_layer, ppc, hi_wall, hcol);

        if (draw_overlays && session_is_selected(wall->id) &&
            wall->id != ed->curve_edit_entity)
        {
            editor_draw_flat_centerline(ov_layer, &e->flat, ui_st.accent.fg, 1.5f);
        }

        for (size_t pi = 0; pi < anchored.len; ++pi) {
            const struct map_portal *ptl = anchored.v[pi];
            bool hi_ptl = hi_on &&
                (has_sel ? session_is_selected(ptl->id) : (layer_id == active_layer));
            editor_render_portal_one(
                    ptl, wall, &e->flat, base_layer, hi_layer, ov_layer,
                    ppc, draw_overlays, hi_ptl, hi_tint);
        }
    }

    map_asset_ref_free(&pick_ref);
    map_asset_ref_free(&pick_cap);
}

void editor_render_entities(
        struct editor *ed,
        const struct map *m,
        const struct map_level *lvl,
        render_layer base_layer,
        render_layer hi_layer,
        render_layer ov_layer,
        struct rect area,
        struct bbox vis_world,
        bool draw_overlays)
{
    if (!ed || !m || !lvl) return;

    ed->cache.frame++;
    double ppc = editor_px_per_cell();
    double tol = editor_curve_tol(ppc);
    struct render_proj world_proj = editor_world_proj(area);

    bool hi_on = draw_overlays && session_highlight_active();
    bool has_sel = session_select_count() > 0;
    struct rgba hi_tint = hi_on ? session_highlight_tint() : rgba_nil();

    for (size_t li = 0; li < lvl->layers.len; ++li) {
        const struct map_layer *layer = &lvl->layers.v[li];
        if (!layer->visible) continue;

        for (size_t ii = 0; ii < layer->items.len; ++ii) {
            map_id id = layer->items.v[ii];
            enum map_kind kind = map_id_kind(id);
            bool hi_ent = hi_on &&
                (has_sel ? session_is_selected(id) : (layer->id == lvl->active_layer));

            if (kind == map_kind_path) {
                const struct map_path *p = map_path_get_c(m, id);
                if (p) {
                    editor_render_path_item(
                            ed, p, base_layer, hi_layer, ov_layer,
                            world_proj, vis_world, tol, draw_overlays, hi_ent, hi_tint);
                }
            }
            else if (kind == map_kind_wall) {
                const struct map_wall *w = map_wall_get_c(m, id);
                if (w) {
                    editor_render_wall_item(
                            ed, m, w, layer->id, lvl->active_layer,
                            base_layer, hi_layer, ov_layer,
                            world_proj, vis_world, ppc, tol,
                            draw_overlays, hi_on, has_sel, hi_tint);
                }
            }
            else if (kind == map_kind_portal) {
                const struct map_portal *ptl = map_portal_get_c(m, id);
                if (ptl) {
                    editor_render_portal_one(
                            ptl, nullptr, nullptr, base_layer, hi_layer, ov_layer,
                            ppc, draw_overlays, hi_ent, hi_tint);
                }
            }
        }
    }
}


// -----------------------------------------------------------------------------
// tool preview helpers
// -----------------------------------------------------------------------------

void editor_draw_path_preview(
        render_layer base, const struct map_path *path, bool self_intersect_hi)
{
    if (!path || !map_path_valid(path)) return;

    double ppc = editor_px_per_cell();
    double tol = editor_curve_tol(ppc);
    struct render_proj world_proj = editor_world_proj(editor_canvas_rect());

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(map_curve_flat_free) struct map_curve_flat flat = {0};
    if (!map_path_build_mesh(path, tol, &mesh, &flat)) return;

    if (mesh.elems.len > 0) {
        struct assets_tex tex = editor_ent_tex(&path->asset);
        struct rgba col = tex.tex
            ? path->tint
            : (rgba_eq(path->tint, rgba_white())
                ? make_rgba(0x8A, 0x95, 0xA5, 0xCC)
                : path->tint);
        render_mesh(base, &mesh, (struct render_mesh_opts) {
            .color = col, .tex = tex.tex, .edge_aa = true, .area = world_proj,
        });
    }

    if (self_intersect_hi && flat.self_hits.len > 0) {
        for (size_t e = 0; e < flat.edge_seg.len; ++e) {
            uint32_t seg = flat.edge_seg.v[e];
            bool hit = false;
            for (size_t k = 0; k < flat.self_hits.len; ++k) {
                if (flat.self_hits.v[k] == seg) { hit = true; break; }
            }
            if (!hit) continue;
            struct pos a = editor_world_to_screen(flat.pts.v[e]);
            struct pos b = editor_world_to_screen(flat.pts.v[(e + 1) % flat.pts.len]);
            render_line(base + 1, (struct line) { a, b }, (struct render_line_opts) {
                .a_fg = ui_st.status.error, .width = 2.5f, .cap = render_cap_round,
            });
        }
    }
}

void editor_draw_wall_preview(
        render_layer base, const struct map_wall *wall,
        const struct map_portal *const *anchored, size_t n)
{
    if (!wall || !map_wall_valid(wall)) return;

    double ppc = editor_px_per_cell();
    double tol = editor_curve_tol(ppc);
    struct render_proj world_proj = editor_world_proj(editor_canvas_rect());

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(arr_cleanup) map_wall_cap_arr caps = {0};
    if (!map_wall_build_split(wall, anchored, n, tol, &mesh, &caps, nullptr))
        return;

    if (mesh.elems.len > 0) {
        struct assets_tex tex = editor_ent_tex(&wall->asset);
        struct rgba col = tex.tex
            ? wall->tint
            : (rgba_eq(wall->tint, rgba_white())
                ? make_rgba(0xC8, 0xCE, 0xD8, 0xFF)
                : wall->tint);
        render_mesh(base, &mesh, (struct render_mesh_opts) {
            .color = col, .tex = tex.tex, .edge_aa = true, .area = world_proj,
        });
    }

    struct assets_tex cap_tex = editor_ent_tex(&wall->end_cap);
    editor_render_wall_caps(
            wall, &wall->end_cap, cap_tex, &caps,
            base, base, ppc, false, rgba_nil());
}

void editor_draw_portal_preview(
        render_layer base, const struct map_portal *ptl, const struct map_wall *opt_host)
{
    if (!ptl || !map_portal_valid(ptl)) return;
    double ppc = editor_px_per_cell();
    editor_render_portal_one(
            ptl, opt_host, nullptr, base, base, base, ppc, false, false, rgba_nil());
}
