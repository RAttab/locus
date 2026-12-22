/* debug_dump.c
   Rémi Attab (remi.attab@gmail.com), 20 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// geometry & entity summary
// -----------------------------------------------------------------------------

static void chrome_debug_dump_curve(struct strbuf *out, const struct map_curve *c)
{
    strbuf_fmt(out, "  curve pts=%zu closed=%d auto_smooth=%d\n",
            c->pts.len, (int) c->closed, (int) c->catmull_rom);
    size_t seg_n = map_curve_seg_count(c);
    for (size_t i = 0; i < c->pts.len; ++i) {
        const struct map_curve_pt *pt = &c->pts.v[i];
        strbuf_fmt(out, "    v[%zu]=(%.4f, %.4f) fillet=%.4f smooth=%d",
                i, pt->pos.x, pt->pos.y, pt->fillet, (int) pt->smooth);
        if (i < seg_n) {
            struct pt next_p = c->pts.v[(i + 1) % c->pts.len].pos;
            strbuf_fmt(out, " len=%.4f", pt_dist(pt->pos, next_p));
        }
        if (c->pts.len >= 3 && (c->closed || (i > 0 && i + 1 < c->pts.len))) {
            struct pt prev_p = c->pts.v[(i + c->pts.len - 1) % c->pts.len].pos;
            struct pt next_p = c->pts.v[(i + 1) % c->pts.len].pos;
            struct pt d0 = pt_norm(pt_sub(pt->pos, prev_p));
            struct pt d1 = pt_norm(pt_sub(next_p, pt->pos));
            if (!pt_is_nil(d0) && !pt_is_nil(d1)) {
                double cs = locus_bound(pt_dot(d0, d1), -1.0, 1.0);
                double deg = acos(cs) * (180.0 / M_PI);
                double denom = cos(0.5 * acos(cs));
                double mratio = denom > 1e-6 ? (1.0 / denom) : INFINITY;
                strbuf_fmt(out, " bend=%.1fdeg mr=%.2f", deg, mratio);
            }
        }
        if (i < c->segs.len) {
            const struct map_curve_seg *s = &c->segs.v[i];
            if (s->kind == map_seg_bulge)
                strbuf_fmt(out, " seg=bulge(%.4f)", s->bulge);
            else if (s->kind == map_seg_quad)
                strbuf_fmt(out, " seg=quad(%.4f,%.4f)", s->c1.x, s->c1.y);
            else if (s->kind == map_seg_cubic)
                strbuf_fmt(out, " seg=cubic((%.4f,%.4f),(%.4f,%.4f))",
                        s->c1.x, s->c1.y, s->c2.x, s->c2.y);
        }
        strbuf_append(out, str_lit("\n"));
    }
}

static void chrome_debug_dump_mesh(struct strbuf *out, const struct mesh *mesh)
{
    size_t tris = mesh->elems.len / 3;
    double area = 0.0, min_a2 = INFINITY;
    size_t inv = 0;
    for (size_t i = 0; i + 2 < mesh->elems.len; i += 3) {
        struct pt a = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i]]);
        struct pt b = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i + 1]]);
        struct pt c = mesh_vert_pt(mesh->verts.v[mesh->elems.v[i + 2]]);
        double a2 = pt_orient(a, b, c);
        area += 0.5 * a2;
        if (a2 < min_a2) min_a2 = a2;
        if (a2 < -1e-7) ++inv;
    }
    float u0 = INFINITY, u1 = -INFINITY, v0 = INFINITY, v1 = -INFINITY;
    struct bbox bb = mesh->verts.len
        ? bbox_from_pts_stride(
                &mesh->verts.v[0].x, sizeof(mesh->verts.v[0]), mesh->verts.len, nullptr)
        : bbox_nil();
    for (size_t i = 0; i < mesh->verts.len; ++i) {
        struct mesh_vert mv = mesh->verts.v[i];
        if (mv.u < u0) u0 = mv.u;
        if (mv.u > u1) u1 = mv.u;
        if (mv.v < v0) v0 = mv.v;
        if (mv.v > v1) v1 = mv.v;
    }
    if (!tris) min_a2 = 0.0;
    if (!mesh->verts.len) { u0 = u1 = v0 = v1 = 0.0f; }
    strbuf_fmt(out,
            "  mesh verts=%zu tris=%zu area=%.4f min_a2=%.6g inv=%zu "
            "u=[%.3f..%.3f] v=[%.3f..%.3f] bb=(%.3f,%.3f)-(%.3f,%.3f)\n",
            mesh->verts.len, tris, area, min_a2, inv,
            (double) u0, (double) u1, (double) v0, (double) v1,
            bb.x0, bb.y0, bb.x1, bb.y1);
}

static const char *const chrome_dump_join_names[]   = { "miter", "bevel", "round" };
static const char *const chrome_dump_end_names[]    = { "none", "fade", "triangle" };
static const char *const chrome_dump_taper_names[]  = { "len", "last_seg" };
static const char *const chrome_dump_wlight_names[] = { "opaque", "translucent", "none" };
static const char *const chrome_dump_wh_names[]     = { "infinite", "layer" };

static void chrome_debug_dump_wall_style(
        struct strbuf *out, const struct map_wall_style *ws, struct strbuf *hex)
{
    rgba_fmt_hex(ws->tint, hex);
    strbuf_fmt(out,
            " ml=%.2f flip=%d caps=%d join=%s height=%s light=%s tint=%s"
            " asset=\"%s\" (%ux%u) end_cap=\"%s\" (%ux%u)\n",
            ws->miter_limit, (int) ws->flip, (int) ws->end_cap.enabled,
            chrome_dump_join_names[ws->join <= path_join_round ? ws->join : 0],
            chrome_dump_wh_names[ws->light.height <= map_wall_height_layer ? ws->light.height : 0],
            chrome_dump_wlight_names[ws->light.mode <= map_wall_light_none ? ws->light.mode : 0],
            strbuf_cstr(hex),
            strbuf_cstr(&ws->asset.uri), ws->asset.w, ws->asset.h,
            strbuf_cstr(&ws->end_cap.asset.uri),
            ws->end_cap.asset.w, ws->end_cap.asset.h);
}

static void chrome_debug_dump_path_style(
        struct strbuf *out, const struct map_path_style *ps, struct strbuf *hex)
{
    rgba_fmt_hex(ps->tint, hex);
    strbuf_fmt(out,
            " ml=%.2f flip=%d join=%s tint=%s"
            " start=(%s,%s,%.2f) end=(%s,%s,%.2f) asset=\"%s\" (%ux%u)\n",
            ps->miter_limit, (int) ps->flip,
            chrome_dump_join_names[ps->join <= path_join_round ? ps->join : 0],
            strbuf_cstr(hex),
            chrome_dump_end_names[ps->ends.start.style <= path_end_triangle ? ps->ends.start.style : 0],
            chrome_dump_taper_names[ps->ends.start.mode <= path_taper_last_seg ? ps->ends.start.mode : 0],
            ps->ends.start.len,
            chrome_dump_end_names[ps->ends.end.style <= path_end_triangle ? ps->ends.end.style : 0],
            chrome_dump_taper_names[ps->ends.end.mode <= path_taper_last_seg ? ps->ends.end.mode : 0],
            ps->ends.end.len,
            strbuf_cstr(&ps->asset.uri), ps->asset.w, ps->asset.h);
}

static void chrome_debug_dump_area_op(
        struct strbuf *out, const struct map_area_op *op, struct strbuf *hex)
{
    static const char *const op_names[] = { "floor", "wall", "path", "scatter" };

    strbuf_fmt(out,
            "  op id=0x%llx kind=%s layer=0x%llx name=\"%s\" target=%s",
            (unsigned long long) op->id,
            op_names[op->kind < array_len(op_names) ? op->kind : 0],
            (unsigned long long) op->layer_id,
            strbuf_cstr(&op->name),
            op->target.mode == map_area_target_pick ? "pick" : "all");
    if (op->target.mode == map_area_target_pick) {
        strbuf_append(out, str_lit("["));
        for (size_t i = 0; i < op->target.ring_ids.len; ++i)
            strbuf_fmt(out, "%s%u", i ? "," : "", op->target.ring_ids.v[i]);
        strbuf_append(out, str_lit("]"));
    }

    switch (op->kind)
    {
    case map_area_op_floor: {
        rgba_fmt_hex(op->floor.tint, hex);
        strbuf_fmt(out,
                " scale=%.3f rot=%.3f tint=%s asset=\"%s\" (%ux%u)"
                " border=(on=%d flip=%d scale=%.3f asset=\"%s\" (%ux%u))\n",
                op->floor.scale, op->floor.rotation, strbuf_cstr(hex),
                strbuf_cstr(&op->floor.asset.uri), op->floor.asset.w, op->floor.asset.h,
                (int) op->floor.border.enabled, (int) op->floor.border.flip,
                op->floor.border.scale, strbuf_cstr(&op->floor.border.asset.uri),
                op->floor.border.asset.w, op->floor.border.asset.h);
        break;
    }
    case map_area_op_wall: {
        strbuf_fmt(out, " scale=%.3f", op->wall.scale);
        chrome_debug_dump_wall_style(out, &op->wall, hex);
        break;
    }
    case map_area_op_path: {
        strbuf_fmt(out, " scale=%.3f", op->path.scale);
        chrome_debug_dump_path_style(out, &op->path, hex);
        break;
    }
    case map_area_op_scatter: {
        rgba_fmt_hex(op->scatter.tint, hex);
        strbuf_fmt(out,
                " seed=0x%llx density=%.3f spread=%.3f margin=%.3f contain=%d"
                " scale=(%.2f..%.2f) rot=(%.2f..%.2f) flip=(%d,%d) tint=%s palette=%zu\n",
                (unsigned long long) op->scatter.seed, op->scatter.density,
                op->scatter.spread, op->scatter.margin, (int) op->scatter.contain,
                op->scatter.scale.min, op->scatter.scale.max,
                op->scatter.rot.min, op->scatter.rot.max,
                (int) op->scatter.flip.h, (int) op->scatter.flip.v,
                strbuf_cstr(hex), op->scatter.palette.len);
        for (size_t i = 0; i < op->scatter.palette.len; ++i) {
            const struct map_scatter_entry *pe = &op->scatter.palette.v[i];
            strbuf_fmt(out, "    pal[%zu] w=%.3f asset=\"%s\" (%ux%u)\n",
                    i, pe->weight, strbuf_cstr(&pe->asset.uri), pe->asset.w, pe->asset.h);
        }
        break;
    }
    default: { strbuf_append(out, str_lit("\n")); break; }
    }
}

static void chrome_debug_dump_areas(
        struct strbuf *out, const struct map_level *lvl, struct strbuf *hex)
{
    for (size_t i = 0; i < lvl->areas.len; ++i) {
        const struct map_area *a = &lvl->areas.v[i];
        strbuf_fmt(out,
                "area id=0x%llx name=\"%s\" origin=(%.4f,%.4f) roofed=%d rings=%zu ops=%zu\n",
                (unsigned long long) a->id, strbuf_cstr(&a->name),
                a->origin.x, a->origin.y, (int) a->roofed, a->rings.len, a->ops.len);
        for (size_t ri = 0; ri < a->rings.len; ++ri) {
            strbuf_fmt(out, "  ring id=%u\n", a->rings.v[ri].id);
            chrome_debug_dump_curve(out, &a->rings.v[ri].curve);
        }
        for (size_t oi = 0; oi < a->ops.len; ++oi)
            chrome_debug_dump_area_op(out, &a->ops.v[oi], hex);
    }
}

static void chrome_debug_dump_entities(
        struct strbuf *out, const struct map *m, const struct map_level *lvl)
{
    static const char *const plight_names[] = { "closed", "open", "window" };

    locus_cleanup(mesh_free) struct mesh mesh = {0};
    locus_cleanup(arr_cleanup) map_wall_cap_arr caps = {0};
    locus_cleanup(arr_cleanup) map_portal_ref_arr hosted = {0};
    locus_cleanup(strbuf_free) struct strbuf hex = {0};

    for (size_t i = 0; i < lvl->paths.len; ++i) {
        const struct map_path *p = &lvl->paths.v[i];
        double pw = map_path_width(p);
        double tl = map_asset_tile_len(&p->style.asset, pw, p->style.scale);
        strbuf_fmt(out, "path id=0x%llx layer=0x%llx scale=%.3f w=%.4f tile_len=%.4f",
                (unsigned long long) p->id, (unsigned long long) p->layer_id,
                p->style.scale, pw, tl);
        chrome_debug_dump_path_style(out, &p->style, &hex);
        chrome_debug_dump_curve(out, &p->curve);
        mesh_clear(&mesh);
        if (map_path_build_mesh(p, 0.02, &mesh, nullptr))
            chrome_debug_dump_mesh(out, &mesh);
    }

    for (size_t i = 0; i < lvl->walls.len; ++i) {
        const struct map_wall *w = &lvl->walls.v[i];
        double wt = map_wall_thickness(w);
        double tl = map_asset_tile_len(&w->style.asset, wt, w->style.scale);
        strbuf_fmt(out, "wall id=0x%llx layer=0x%llx scale=%.3f thick=%.4f tile_len=%.4f",
                (unsigned long long) w->id, (unsigned long long) w->layer_id,
                w->style.scale, wt, tl);
        chrome_debug_dump_wall_style(out, &w->style, &hex);
        chrome_debug_dump_curve(out, &w->curve);

        arr_clear(&hosted);
        map_wall_portals_collect(m, w->id, &hosted);
        mesh_clear(&mesh);
        arr_clear(&caps);
        if (map_wall_build_split(
                w, hosted.v, hosted.len, 0.02,
                (struct map_wall_out) { .mesh = &mesh, .caps = &caps })) {
            chrome_debug_dump_mesh(out, &mesh);
            if (caps.len) {
                strbuf_fmt(out, "  caps (%zu):", caps.len);
                for (size_t ci = 0; ci < caps.len; ++ci) {
                    strbuf_fmt(out, " [(%.3f,%.3f) a=%.1fdeg %s]",
                            caps.v[ci].pos.x, caps.v[ci].pos.y,
                            caps.v[ci].angle * (180.0 / M_PI),
                            caps.v[ci].start_cap ? "start" : "end");
                }
                strbuf_append(out, str_lit("\n"));
            }
        }
    }

    for (size_t i = 0; i < lvl->portals.len; ++i) {
        const struct map_portal *ptl = &lvl->portals.v[i];
        strbuf_fmt(out,
                "portal id=0x%llx layer=0x%llx host=0x%llx ring=%u seg=(%u,%.4f) "
                "pos=(%.4f,%.4f) angle=%.4f scale=%.3f w=%.4f flip=%d cut=%d cut_s=%.3f "
                "off=%.3f light=%s asset=\"%s\" (%ux%u)\n",
                (unsigned long long) ptl->id, (unsigned long long) ptl->layer_id,
                (unsigned long long) ptl->host.id, ptl->host.ring,
                ptl->host.seg.ix, ptl->host.seg.t,
                ptl->pos.x, ptl->pos.y, ptl->angle, ptl->scale, map_portal_width(ptl),
                (int) ptl->flipped, (int) ptl->cut.enabled, ptl->cut.scale, ptl->host.offset,
                plight_names[ptl->light.state <= map_portal_window ? ptl->light.state : 0],
                strbuf_cstr(&ptl->asset.uri), ptl->asset.w, ptl->asset.h);
    }

    for (size_t i = 0; i < lvl->objects.len; ++i) {
        const struct map_object *o = &lvl->objects.v[i];
        rgba_fmt_hex(o->tint, &hex);
        strbuf_fmt(out,
                "object id=0x%llx layer=0x%llx group=0x%llx pos=(%.4f,%.4f) "
                "angle=%.4f scale=%.3f flip=(%d,%d) tint=%s asset=\"%s\" (%ux%u)\n",
                (unsigned long long) o->id, (unsigned long long) o->layer_id,
                (unsigned long long) o->group_id, o->pos.x, o->pos.y,
                o->angle, o->scale, (int) o->flip.x, (int) o->flip.y,
                strbuf_cstr(&hex), strbuf_cstr(&o->asset.uri), o->asset.w, o->asset.h);
    }

    for (size_t i = 0; i < lvl->texts.len; ++i) {
        const struct map_text *t = &lvl->texts.v[i];
        rgba_fmt_hex(t->color, &hex);
        strbuf_fmt(out,
                "text id=0x%llx layer=0x%llx group=0x%llx pos=(%.4f,%.4f) "
                "angle=%.4f size=%.3f align=%.*s color=%s body=\"%.*s\"\n",
                (unsigned long long) t->id, (unsigned long long) t->layer_id,
                (unsigned long long) t->group_id, t->pos.x, t->pos.y,
                t->angle, t->font.size, str_fmt(map_text_align_str(t->font.align)),
                strbuf_cstr(&hex), str_fmt(str_head(strbuf_str(&t->text), 48)));
    }

    for (size_t i = 0; i < lvl->groups.len; ++i) {
        const struct map_group *g = &lvl->groups.v[i];
        strbuf_fmt(out,
                "group id=0x%llx parent=0x%llx name=\"%s\" members=[",
                (unsigned long long) g->id, (unsigned long long) g->group_id,
                strbuf_cstr(&g->name));
        for (size_t mi = 0; mi < g->members.len; ++mi)
            strbuf_fmt(out, "%s0x%llx", mi ? "," : "", (unsigned long long) g->members.v[mi]);
        strbuf_append(out, str_lit("]\n"));
    }

    chrome_debug_dump_areas(out, lvl, &hex);
}


// -----------------------------------------------------------------------------
// F12 workspace debug dump
// -----------------------------------------------------------------------------

static void chrome_workspace_debug_dump(void)
{
    if (!engine_has_gl() || engine_is_headless()) return;

    static const char *grid_names[] = { "square", "hex_pointy", "hex_flat" };

    if (!dir_create_all(str_lit("debug"))) {
        chrome_log(st_error, "Failed to create debug/ directory");
        return;
    }

    time_t now = time(nullptr);
    struct tm lt = {0};
    (void) localtime_r(&now, &lt);

    char ts[32] = {0};
    (void) strftime(ts, sizeof(ts), "%Y-%m-%d_%H-%M-%S", &lt);

    locus_cleanup(strbuf_free) struct strbuf base = {0};
    locus_cleanup(strbuf_free) struct strbuf png_path = {0};
    locus_cleanup(strbuf_free) struct strbuf txt_path = {0};
    for (unsigned seq = 0; seq < 100; ++seq) {
        strbuf_clear(&base);
        if (seq == 0) strbuf_setf(&base, "debug/debug_%s", ts);
        else strbuf_setf(&base, "debug/debug_%s_%u", ts, seq);
        strbuf_clear(&png_path);
        strbuf_clear(&txt_path);
        strbuf_setf(&png_path, "%s.png", strbuf_cstr(&base));
        strbuf_setf(&txt_path, "%s.txt", strbuf_cstr(&base));
        if (!file_exists(strbuf_str(&png_path)) && !file_exists(strbuf_str(&txt_path)))
            break;
    }

    bool wrote_png = false;
    locus_cleanup(image_free) struct image img = engine_capture();
    if (!image_is_nil(img)) {
        locus_cleanup(image_buf_free) struct image_buf enc = image_encode(
                &img, (struct image_opts) { .format = image_format_png, .lossless = true });
        if (enc.data && enc.len)
            wrote_png = file_write_atomic(strbuf_str(&png_path), enc.data, enc.len, false);
    }

    locus_cleanup(strbuf_free) struct strbuf out = {0};
    struct rect eng = engine_area();
    struct rect canvas_r = session_canvas_rect();
    struct pt cam = session_cam_center();
    bool in_c = false;
    struct pt cur = session_cursor_world(&in_c);
    struct pos mouse = ev_mouse_pos();
    struct map_cell cell = session_cursor_cell(nullptr);
    const struct chrome_tool_ui_info *tinfo = chrome_tool_ui_info(session_tool());
    struct engine_scale dpi = engine_scale();
    struct rgba hi_tint = session_highlight_tint();

    strbuf_fmt(&out, "timestamp: %s\n", ts);
    strbuf_fmt(&out,
            "window: %dx%d dpi=%.2fx%.2f canvas=(%d,%d,%dx%d) zoom=%.4f (%.2f dip/cell) cam=(%.4f, %.4f)\n",
            (int) eng.w, (int) eng.h, (double) dpi.x, (double) dpi.y,
            (int) canvas_r.x, (int) canvas_r.y, (int) canvas_r.w, (int) canvas_r.h,
            session_zoom(), session_zoom() * session_base_px_per_cell, cam.x, cam.y);
    strbuf_fmt(&out,
            "tool: %s cursor_in=%d screen=(%d,%d) world=(%.4f, %.4f) cell=(%d, %d)\n",
            tinfo ? tinfo->title : "?", (int) in_c, (int) mouse.x, (int) mouse.y,
            cur.x, cur.y, cell.col, cell.row);
    locus_cleanup(strbuf_free) struct strbuf hi_hex = {0};
    rgba_fmt_hex(hi_tint, &hi_hex);
    strbuf_fmt(&out,
            "toggles: snap=%d grid=%d light=%d ruler=%d coords=%d hi=%d hi_tint=%s gpu_cache_mb=%u\n",
            (int) session_snap(), (int) session_grid(), (int) session_lighting(),
            (int) session_ruler(), (int) session_coords_on_cursor(),
            (int) session_highlight_active(),
            strbuf_cstr(&hi_hex), session_gpu_cache_mb());

    const struct ui_panel *fp = ui_focus_panel();
    const struct ui_widget *fw = ui_focus_element();
    struct str fp_title = fp ? ui_str_str(&fp->title) : str_lit("none");
    if (fp && !fp_title.len) fp_title = str_lit("<panel>");
    strbuf_fmt(&out, "slots: back=%s left=%s right=%s focus_panel=%.*s focus_widget=%s\n",
            chrome_view_str(chrome_slot(chrome_slot_back)),
            chrome_view_str(chrome_slot(chrome_slot_left)),
            chrome_view_str(chrome_slot(chrome_slot_right)),
            str_fmt(fp_title),
            (fw && fw->id) ? fw->id : "none");

    if (session_pick_active()) {
        struct session_pick_preview pp = {0};
        (void) session_pick_preview(&pp);
        struct str pick_lbl = session_pick_target_label();
        strbuf_fmt(&out, "pick: active=1 target=\"%.*s\" asset=0x%llx\n",
                str_fmt(pick_lbl), (unsigned long long) pp.asset_id);
    }

    struct str ckind_s = map_kind_str(session_select_common_kind());
    strbuf_fmt(&out, "selection (%zu, kind=%.*s):",
            session_select_count(), str_fmt(ckind_s));
    for (size_t i = 0; i < session_select_count(); ++i)
        strbuf_fmt(&out, " 0x%llx", (unsigned long long) session_select_ids()[i]);
    strbuf_append(&out, str_lit("\n"));

    const struct map *m = session_map();
    if (m) {
        const struct map_grid *g = &m->grid;
        strbuf_fmt(&out,
                "map: name=\"%s\" grid=%s %ux%u ppi=%u cell_in=%.2f cell_scale=%.2f "
                "snap_div=%u hex_snap=0x%x visible=%d levels=%zu\n",
                strbuf_cstr(&m->name),
                grid_names[g->kind < array_len(grid_names) ? g->kind : 0],
                g->w, g->h, g->ppi, g->cell.in, g->cell.scale,
                (unsigned) g->snap.div, (unsigned) g->snap.hex, (int) g->visible,
                m->levels.len);
    }

    const struct map_level *lvl = m ? map_active_level_c(m) : nullptr;
    if (lvl) {
        strbuf_fmt(&out,
                "level: id=0x%llx name=\"%s\" active_layer=0x%llx "
                "bg=\"%s\" (%ux%u scale=%.2f blur=%d) layers=%zu paths=%zu walls=%zu "
                "portals=%zu objects=%zu texts=%zu groups=%zu areas=%zu\n",
                (unsigned long long) lvl->id, strbuf_cstr(&lvl->name),
                (unsigned long long) lvl->active_layer,
                strbuf_cstr(&lvl->bg.asset.uri), lvl->bg.asset.w, lvl->bg.asset.h,
                lvl->bg.scale, (int) lvl->bg.blur_below,
                lvl->layers.len, lvl->paths.len, lvl->walls.len, lvl->portals.len,
                lvl->objects.len, lvl->texts.len, lvl->groups.len, lvl->areas.len);

        for (size_t i = 0; i < lvl->layers.len; ++i) {
            const struct map_layer *ly = &lvl->layers.v[i];
            strbuf_fmt(&out,
                    "  layer[%zu] id=0x%llx name=\"%s\" slot=%u h=%.2f vis=%d lock=%d print=%d items=%zu\n",
                    i, (unsigned long long) ly->id, strbuf_cstr(&ly->name),
                    (unsigned) ly->slot, ly->shadow_h,
                    (int) ly->visible, (int) ly->locked, (int) ly->printable, ly->items.len);
        }

        chrome_debug_dump_entities(&out, m, lvl);
    }

    // Active views (e.g. editor active tool defaults & mid-draw draft curves).
    static const enum chrome_slot dbg_slots[] = {
        chrome_slot_back, chrome_slot_left, chrome_slot_right,
    };
    for (size_t si = 0; si < array_len(dbg_slots); ++si) {
        enum chrome_view vid = chrome_slot(dbg_slots[si]);
        if (!vid || vid >= chrome_view_len) continue;
        struct chrome_view_state *v = &chrome.views[vid];
        if (v->view == vid && v->fn.debug_dump)
            v->fn.debug_dump(v->state, &out);
    }

    bool wrote_txt = file_write_atomic(
            strbuf_str(&txt_path), strbuf_cstr(&out), out.len, false);
    if (wrote_png && wrote_txt)
        chrome_log(st_info, "Saved debug dump: %s (+ .txt)", strbuf_cstr(&png_path));
    else if (wrote_txt)
        chrome_log(st_info, "Saved debug info: %s", strbuf_cstr(&txt_path));
    else
        chrome_log(st_error, "Failed to write debug dump to debug/");
}
