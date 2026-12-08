/* ux_light.c
   Rémi Attab (remi.attab@gmail.com), 07 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void ux_light_free(void *);
static void ux_light_show(void *);
static void ux_light_hide(void *);
static void ux_light_event(void *);
static void ux_light_render(void *, struct ui_layout *);
static struct rect ux_light_elem(void *, struct str elem);


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr uint16_t ux_light_btn_cols = 11;
constexpr uint16_t ux_light_status_cols = 20;
constexpr unit ux_light_bar_pad = 4;

enum ux_light_toggle : uint8_t
{
    ux_light_btn_sun = 0,
    ux_light_btn_ao,
    ux_light_btn_objs,
    ux_light_btn_hard,
    ux_light_btn_roof,
    ux_light_btn_scale,
    ux_light_btn_vis,
    ux_light_btn_len,
};

enum ux_light_dirty_kind : uint8_t
{
    ux_light_dirty_env = 0,
    ux_light_dirty_quality,
    ux_light_dirty_vis,
};

struct ux_light_btn_spec
{
    const char *id, *prefix, *on_txt, *off_txt, *hint;
    bool init_on;
    enum ux_light_dirty_kind dirty;
};

static const struct ux_light_btn_spec ux_light_btn_specs[ux_light_btn_len] = {
    [ux_light_btn_sun]   = { "sun",   "Sun",   "ON",   "OFF",  "Toggle directional sunlight",       true,  ux_light_dirty_env },
    [ux_light_btn_ao]    = { "ao",    "AO",    "ON",   "OFF",  "Toggle contact ambient occlusion",  true,  ux_light_dirty_quality },
    [ux_light_btn_objs]  = { "objs",  "Objs",  "ON",   "OFF",  "Toggle heightfield object shadows", true,  ux_light_dirty_quality },
    [ux_light_btn_hard]  = { "hard",  "Hard",  "ON",   "OFF",  "Toggle single-ray hard shadows",    false, ux_light_dirty_quality },
    [ux_light_btn_roof]  = { "roof",  "Roof",  "ON",   "OFF",  "Toggle tavern indoor roof mask",    true,  ux_light_dirty_env },
    [ux_light_btn_scale] = { "scale", "Scale", "0.5x", "1.0x", "Toggle lightmap scale (1.0x/0.5x)", false, ux_light_dirty_quality },
    [ux_light_btn_vis]   = { "vis",   "Vis",   "ON",   "OFF",  "Toggle CPU vis_poly() overlay",     false, ux_light_dirty_vis },
};

struct ux_light
{
    bool on[ux_light_btn_len];
    bool dragging;
    bool laid_out;

    struct
    {
        bool scene, env, quality, dyn, vis;
    } dirty;

    struct pt torch;
    struct rect canvas;
    struct dim canvas_px;

    struct ux_light_scene sc;
    struct poly vis_world;
    struct path vis_path;

    struct
    {
        struct ui_button btns[ux_light_btn_len];
        struct ui_label status;
    } ui;
};

static void ux_light_update_ui(struct ux_light *);


// -----------------------------------------------------------------------------
// init / free
// -----------------------------------------------------------------------------

void ux_light_init(struct ux_view_state *state)
{
    struct ux_light *lx = mem_alloc_t(lx);
    *lx = (struct ux_light) {
        .dirty = { .scene = true, .env = true, .quality = true, .dyn = true, .vis = true },
        .torch = make_pt(16.5, 14.0),
        .ui = { .status = ui_label_new(ui_str_v(ux_light_status_cols)) },
    };

    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        lx->on[i] = ux_light_btn_specs[i].init_on;
        lx->ui.btns[i] = ui_button_new(ui_str_v(ux_light_btn_cols));
        lx->ui.btns[i].s.align = ui_align_center;
    }

    ux_light_init_geom(&lx->sc);
    ux_light_update_ui(lx);

    *state = (struct ux_view_state) {
        .state = lx,
        .view = ux_view_light,
        .slots = ux_slot_back,
        .fn = {
            .free = ux_light_free,
            .show = ux_light_show,
            .hide = ux_light_hide,
            .event = ux_light_event,
            .render = ux_light_render,
            .elem = ux_light_elem,
        },
    };
}

static void ux_light_free(void *state)
{
    struct ux_light *lx = state;

    ux_light_scene_free(&lx->sc);
    poly_free(&lx->vis_world);
    path_free(&lx->vis_path);

    for (size_t i = 0; i < ux_light_btn_len; ++i)
        ui_button_free(&lx->ui.btns[i]);
    ui_label_free(&lx->ui.status);

    mem_free(lx);
}


// -----------------------------------------------------------------------------
// show / hide / update
// -----------------------------------------------------------------------------

static void ux_light_update_ui(struct ux_light *lx)
{
    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        const struct ux_light_btn_spec *sp = &ux_light_btn_specs[i];
        struct ui_button *b = &lx->ui.btns[i];
        bool on = lx->on[i];

        strbuf_setf(ui_set(b), "%s: %s", sp->prefix, on ? sp->on_txt : sp->off_txt);
        b->s.idle.bg = on ? make_rgba(44, 76, 104, 255) : ui_st.button.base.idle.bg;
        b->s.hover.bg = on ? make_rgba(58, 96, 130, 255) : ui_st.button.base.hover.bg;
        b->s.idle.fg = on ? rgba_white() : ui_st.button.base.idle.fg;
        b->s.hover.fg = on ? rgba_white() : ui_st.button.base.hover.fg;
    }

    strbuf_setf(ui_set(&lx->ui.status), "Torch: (%.1f, %.1f)", lx->torch.x, lx->torch.y);
}

static void ux_light_show(void *state)
{
    struct ux_light *lx = state;
    lx->dragging = false;
    ux_light_update_ui(lx);
}

static void ux_light_hide(void *state)
{
    struct ux_light *lx = state;
    lx->dragging = false;
    lx->laid_out = false;
    lx->canvas = rect_nil();
    ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// gl sync
// -----------------------------------------------------------------------------

static struct pt ux_light_world_scale(const struct ux_light *lx)
{
    return make_pt(
            (double) lx->canvas.w / (double) ux_light_world_w,
            (double) lx->canvas.h / (double) ux_light_world_h);
}

static struct render_proj ux_light_canvas_proj(const struct ux_light *lx)
{
    struct rect area = engine_area();
    struct pt sc = ux_light_world_scale(lx);
    return make_render_proj(
            -((double) lx->canvas.x / sc.x),
            -((double) lx->canvas.y / sc.y),
            (double) area.w / sc.x,
            (double) area.h / sc.y);
}

static struct render_light_opts ux_light_quality_opts(
        const struct ux_light *lx, struct dim vp, struct rect world)
{
    return (struct render_light_opts) {
        .viewport = vp,
        .world_area = world,
        .scale = lx->on[ux_light_btn_scale] ? 0.5f : 1.0f,
        .overscan = 4.0f,
        .disable_obj_shadows = !lx->on[ux_light_btn_objs],
        .disable_contact_ao = !lx->on[ux_light_btn_ao],
        .hard_wall_shadows = lx->on[ux_light_btn_hard],
    };
}

static void ux_light_ensure_targets(
        struct ux_light *lx, struct dim want_px, struct rect world, struct rect alb_area)
{
    if (!lx->sc.tree_tex) lx->sc.tree_tex = ux_light_make_tree_tex();

    if (!lx->sc.albedo) {
        lx->sc.albedo = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = alb_area, .fmt = render_target_fmt_srgb8,
        });
        lx->sc.roof_mask = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = world, .fmt = render_target_fmt_r8,
        });
        lx->sc.rl = render_light_alloc(ux_light_quality_opts(lx, want_px, world));
        lx->canvas_px = want_px;
        lx->dirty.scene = lx->dirty.env = lx->dirty.dyn = true;
    }
    else if (lx->canvas_px.w != want_px.w || lx->canvas_px.h != want_px.h) {
        render_target_resize(lx->sc.albedo, want_px, alb_area);
        render_target_resize(lx->sc.roof_mask, want_px, world);
        render_light_resize(lx->sc.rl, want_px, world);
        lx->canvas_px = want_px;
        lx->dirty.scene = lx->dirty.env = lx->dirty.dyn = true;
    }
}

static void ux_light_sync_env(struct ux_light *lx)
{
    bool sun = lx->on[ux_light_btn_sun];
    render_light_set_env(lx->sc.rl, (struct render_light_env) {
        .ambient_out = sun ? make_rgba(105, 130, 170, 255) : make_rgba(64, 86, 134, 255),
        .ambient_in = make_rgba(44, 34, 30, 255),
        .ambient_intensity = 0.55f,
        .roof_mask = lx->on[ux_light_btn_roof] ? lx->sc.roof_mask : nullptr,
        .has_sun = sun,
        .sun_color = make_rgba(255, 236, 196, 255),
        .sun_intensity = 1.15f,
        .sun_azimuth = 0.52f,
        .sun_elevation = 0.75f,
        .sun_angular_radius = 0.045f,
        .ao_radius = 0.85f,
        .ao_strength = 0.55f,
    });
    lx->dirty.env = false;
}

static void ux_light_sync_dyn(struct ux_light *lx)
{
    render_light_dyn_clear(lx->sc.rl);
    render_light_dyn_add(lx->sc.rl, (struct render_light_src) {
        .pos = lx->torch,
        .z = 1.8f,
        .radius = 15.0f,
        .core_radius = 4.2f,
        .source_radius = 0.45f,
        .falloff = 1.1f,
        .halo_falloff = 2.0f,
        .center = make_rgba(255, 228, 160, 255),
        .edge = make_rgba(255, 120, 38, 255),
        .intensity = 1.55f,
    });
    lx->dirty.dyn = false;
}

static void ux_light_sync_gl(struct ux_light *lx)
{
    struct engine_scale sc = engine_scale();
    struct dim want_px = make_dim(
            locus_max((unit) 1, (unit) lround((double) lx->canvas.w * sc.x)),
            locus_max((unit) 1, (unit) lround((double) lx->canvas.h * sc.y)));
    struct rect world = make_rect(0, 0, ux_light_world_w, ux_light_world_h);
    struct rect alb_area = make_rect(
            0, 0, ux_light_world_w * ux_light_alb_scale, ux_light_world_h * ux_light_alb_scale);

    ux_light_ensure_targets(lx, want_px, world, alb_area);

    if (lx->dirty.scene) {
        ux_light_paint_targets(&lx->sc);
        ux_light_sync_scene(&lx->sc);
        lx->dirty.scene = false;
    }
    if (lx->dirty.quality) {
        render_light_set_quality(lx->sc.rl, ux_light_quality_opts(lx, want_px, world));
        lx->dirty.quality = false;
    }
    if (lx->dirty.env) ux_light_sync_env(lx);
    if (lx->dirty.dyn) ux_light_sync_dyn(lx);

    render_light_solve(lx->sc.rl);
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static struct pt ux_light_screen_to_world(const struct ux_light *lx, struct pos p)
{
    struct pt sc = ux_light_world_scale(lx);
    double wx = ((double) p.x - (double) lx->canvas.x) / sc.x;
    double wy = ((double) p.y - (double) lx->canvas.y) / sc.y;
    return make_pt(
            locus_bound(wx, 0.5, (double) ux_light_world_w - 0.5),
            locus_bound(wy, 0.5, (double) ux_light_world_h - 0.5));
}

static void ux_light_set_torch(struct ux_light *lx, struct pt wp)
{
    if (fabs(wp.x - lx->torch.x) <= 1e-4 && fabs(wp.y - lx->torch.y) <= 1e-4) return;
    lx->torch = wp;
    lx->dirty.dyn = lx->dirty.vis = true;
    ux_light_update_ui(lx);
}

static void ux_light_handle_drag(struct ux_light *lx)
{
    if (lx->canvas.w <= 0 || lx->canvas.h <= 0) return;

    for (auto ev = ev_next_button(nullptr); ev; ev = ev_next_button(ev)) {
        if (ev->button != ev_button_left) continue;
        if (ev->state == ev_state_down && ev_mouse_in(lx->canvas)) {
            lx->dragging = true;
            ux_light_set_torch(lx, ux_light_screen_to_world(lx, ev_mouse_pos()));
            ev_consume_button(ev);
        }
        else if (ev->state == ev_state_up && lx->dragging) {
            ux_light_set_torch(lx, ux_light_screen_to_world(lx, ev_mouse_pos()));
            lx->dragging = false;
            ev_consume_button(ev);
        }
    }

    if (lx->dragging && ev_button_down(ev_button_left))
        ux_light_set_torch(lx, ux_light_screen_to_world(lx, ev_mouse_pos()));
    else if (lx->dragging)
        lx->dragging = false;
}

static void ux_light_event(void *state)
{
    struct ux_light *lx = state;
    if (!lx->laid_out) return;

    bool changed = false;
    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        if (lx->ui.btns[i].w.w <= 0 || lx->ui.btns[i].w.h <= 0) continue;
        if (!ui_button_event(&lx->ui.btns[i])) continue;
        lx->on[i] = !lx->on[i];
        changed = true;
        switch (ux_light_btn_specs[i].dirty)
        {
        case ux_light_dirty_env:     { lx->dirty.env = true; break; }
        case ux_light_dirty_quality: { lx->dirty.quality = true; break; }
        case ux_light_dirty_vis:     { lx->dirty.vis = true; break; }
        }
    }
    if (changed) ux_light_update_ui(lx);

    ux_light_handle_drag(lx);

    if (lx->canvas.w <= 0) return;
    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        if (lx->ui.btns[i].w.w <= 0 || lx->ui.btns[i].w.h <= 0) continue;
        if (ui_widget_hover(&lx->ui.btns[i])) {
            ui_tooltip_set(lx->ui.btns[i].w.r, ui_str_c(ux_light_btn_specs[i].hint));
            return;
        }
    }
    if (ev_mouse_in(lx->canvas)) ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static struct ui_layout ux_light_compute_layout(const struct ui_layout *src)
{
    unit x0 = src->base.pos.x, y0 = src->base.pos.y;
    unit x1 = x0 + src->base.dim.w, y1 = y0 + src->base.dim.h;

    struct rect tb = ux_elem_rect(ux_view_toolbar, str_lit("panel"));
    if (!rect_is_nil(tb)) y0 = locus_max(y0, tb.y + tb.h);

    struct rect st = ux_elem_rect(ux_view_status, str_lit("panel"));
    if (!rect_is_nil(st)) y1 = locus_min(y1, st.y);

    enum ux_view left_v = ux_slot(ux_slot_left);
    if (left_v) {
        struct rect lr = ux_elem_rect(left_v, str_lit("panel"));
        if (lr.w > 0) x0 = locus_max(x0, lr.x + lr.w);
    }

    enum ux_view right_v = ux_slot(ux_slot_right);
    if (right_v) {
        struct rect rr = ux_elem_rect(right_v, str_lit("panel"));
        if (rr.w > 0 && rr.x > x0) x1 = locus_min(x1, rr.x);
    }

    return make_ui_layout(
            make_pos(x0, y0),
            make_dim(locus_max(x1 - x0, (unit) 0), locus_max(y1 - y0, (unit) 0)));
}

static struct rect ux_light_fit_canvas(struct dim rem, struct pos origin)
{
    if (rem.w <= 0 || rem.h <= 0) return rect_nil();
    double s = locus_min(
            (double) rem.w / (double) ux_light_world_w,
            (double) rem.h / (double) ux_light_world_h);
    unit w = locus_bound((unit) lround((double) ux_light_world_w * s), (unit) 1, rem.w);
    unit h = locus_bound((unit) lround((double) ux_light_world_h * s), (unit) 1, rem.h);
    return make_rect(origin.x + (rem.w - w) / 2, origin.y + (rem.h - h) / 2, w, h);
}

static void ux_light_render_vis(render_layer layer, struct ux_light *lx)
{
    if (lx->dirty.vis) {
        poly_clear(&lx->vis_world);
        path_clear(&lx->vis_path);
        bool ok = vis_poly(lx->torch, lx->sc.vis_segs.v, lx->sc.vis_segs.len, (struct vis_opts) {
            .bounds = make_bbox(0.0, 0.0, (double) ux_light_world_w, (double) ux_light_world_h),
            .max_radius = 15.0,
            .tol = 0.05,
        }, &lx->vis_world);
        if (!ok) poly_clear(&lx->vis_world);
        if (lx->vis_world.rings.len) {
            const struct poly_ring *ring = &lx->vis_world.rings.v[0];
            path_add_pts(&lx->vis_path, lx->vis_world.verts.v + ring->off, ring->len);
            lx->vis_path.closed = true;
        }
        lx->dirty.vis = false;
    }
    if (!lx->vis_world.rings.len) return;

    struct render_proj proj = ux_light_canvas_proj(lx);
    struct pt sc = ux_light_world_scale(lx);
    render_poly(layer, &lx->vis_world, (struct render_poly_opts) {
        .color = make_rgba(255, 220, 90, 34),
        .area = proj,
    });
    render_path(layer, &lx->vis_path, (struct render_path_opts) {
        .color = make_rgba(255, 236, 130, 195),
        .width = 1.5 / locus_min(sc.x, sc.y),
        .area = proj,
    });
}

static void ux_light_render_canvas(render_layer layer, struct ux_light *lx)
{
    if (lx->canvas.w <= 0 || lx->canvas.h <= 0) return;

    if (engine_has_gl()) {
        ux_light_sync_gl(lx);
        render_light_composite(layer, lx->sc.rl, lx->sc.albedo, lx->canvas,
                (struct render_light_composite_opts) {0});
    }
    else {
        render_rect(layer, lx->canvas,
                (struct render_rect_opts) { .fill = make_rgba(40, 44, 50, 255) });
    }

    render_clip_push(lx->canvas);
    if (lx->on[ux_light_btn_vis]) ux_light_render_vis(layer + 1, lx);

    struct pt sc = ux_light_world_scale(lx);
    struct pos tp = make_pos(
            lx->canvas.x + (unit) lround(lx->torch.x * sc.x),
            lx->canvas.y + (unit) lround(lx->torch.y * sc.y));
    render_circle(layer + 1, tp, 7.0, (struct render_circle_opts) {
        .center = make_rgba(255, 240, 180, 220),
        .stroke = make_rgba(40, 20, 8, 255),
        .stroke_width = 1.5f,
    });
    render_clip_pop();

    render_rect(layer + 1, lx->canvas, (struct render_rect_opts) {
        .stroke = make_rgba(68, 74, 86, 255), .stroke_width = 1.0f,
    });
}

static void ux_light_render_bar(
        struct ux_light *lx, struct ui_layout *bar, struct rect clip)
{
    render_clip_push(clip);
    ui_layout_sep_y(bar, ux_light_bar_pad);
    ui_layout_sep_x(bar, ux_light_bar_pad);

    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        if (ui_layout_remaining(bar).w <= 0) {
            lx->ui.btns[i].w.r = rect_nil();
            continue;
        }
        ui_button_render(&lx->ui.btns[i], bar);
        ui_layout_sep_col(bar);
    }

    if (ui_layout_remaining(bar).w > 0)
        ui_label_render(&lx->ui.status, bar);
    else
        lx->ui.status.w.r = rect_nil();

    render_clip_pop();
}

static void ux_light_render(void *state, struct ui_layout *base)
{
    struct ux_light *lx = state;
    struct ui_layout area = ux_light_compute_layout(base);
    struct rect full = make_rect(area.base.pos.x, area.base.pos.y, area.base.dim.w, area.base.dim.h);

    unit bar_h = ui_st.button.base.height + ux_light_bar_pad * 2;
    struct ui_layout bar = ui_layout_split_y(&area, bar_h);
    struct rect bar_rect = make_rect(full.x, full.y, full.w, bar.base.dim.h);

    struct dim rem = ui_layout_remaining(&area);
    struct rect box = make_rect(
            area.row.pos.x + ux_light_bar_pad, area.row.pos.y + ux_light_bar_pad,
            locus_max(rem.w - ux_light_bar_pad * 2, (unit) 0),
            locus_max(rem.h - ux_light_bar_pad * 2, (unit) 0));
    lx->canvas = ux_light_fit_canvas(rect_dim(box), rect_pos(box));

    render_layer l = render_layer_push(3);
    render_rect(l, full, (struct render_rect_opts) { .fill = make_rgba(16, 18, 22, 255) });
    if (bar_rect.w > 0 && bar_rect.h > 0) {
        render_rect(l, bar_rect,
                (struct render_rect_opts) { .fill = make_rgba(24, 26, 32, 255) });
    }
    ux_light_render_canvas(l + 1, lx);
    render_layer_pop();

    if (bar_rect.w > 0 && bar_rect.h > 0)
        ux_light_render_bar(lx, &bar, bar_rect);
    else {
        for (size_t i = 0; i < ux_light_btn_len; ++i)
            lx->ui.btns[i].w.r = rect_nil();
        lx->ui.status.w.r = rect_nil();
    }

    lx->laid_out = true;
}


// -----------------------------------------------------------------------------
// elem
// -----------------------------------------------------------------------------

static struct rect ux_light_widget_rect(const void *elem)
{
    const struct ui_widget *w = elem;
    return (w->visible && w->w > 0 && w->h > 0) ? w->r : rect_nil();
}

static struct rect ux_light_elem(void *state, struct str elem)
{
    struct ux_light *lx = state;
    if (!lx->laid_out) return rect_nil();

    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        if (str_eq(elem, make_str_cstr(ux_light_btn_specs[i].id)))
            return ux_light_widget_rect(&lx->ui.btns[i]);
    }
    if (str_eq(elem, str_lit("status"))) return ux_light_widget_rect(&lx->ui.status);
    if (str_eq(elem, str_lit("canvas"))) return (lx->canvas.w > 0 && lx->canvas.h > 0) ? lx->canvas : rect_nil();
    return rect_nil();
}
