/* light.c
   Rémi Attab (remi.attab@gmail.com), 07 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


static void panels_light_free(void *);
static void panels_light_show(void *);
static void panels_light_hide(void *);
static void panels_light_event(void *);
static void panels_light_render(void *, struct rect area);
static struct rect panels_light_elem(void *, struct str elem);
static void panels_light_elem_list(void *, ui_id_arr *out);


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr uint16_t panels_light_scale_cols = 10;
constexpr uint16_t panels_light_status_cols = 20;

enum panels_light_toggle : uint8_t
{
    panels_light_btn_sun = 0,
    panels_light_btn_ao,
    panels_light_btn_objs,
    panels_light_btn_hard,
    panels_light_btn_roof,
    panels_light_btn_scale,
    panels_light_btn_vis,
    panels_light_btn_len,
};
static_assert(panels_light_btn_len <= 8);

enum panels_light_dirty_kind : uint8_t
{
    panels_light_dirty_nil = 0,
    panels_light_dirty_env,
    panels_light_dirty_quality,
    panels_light_dirty_vis,
};

struct panels_light_btn_spec
{
    const char *id, *label, *on_txt, *off_txt, *hint;
    bool init_on;
    enum panels_light_dirty_kind dirty;
    ui_cmd_t cmd;
};

static const struct panels_light_btn_spec panels_light_btn_specs[panels_light_btn_len] = {
    [panels_light_btn_sun]   = { "sun",   "Sun",   nullptr,      nullptr,      "Toggle directional sunlight",       true,  panels_light_dirty_env,     chrome_cmd_light_sun },
    [panels_light_btn_ao]    = { "ao",    "AO",    nullptr,      nullptr,      "Toggle contact ambient occlusion",  true,  panels_light_dirty_quality, chrome_cmd_light_ao },
    [panels_light_btn_objs]  = { "objs",  "Objs",  nullptr,      nullptr,      "Toggle heightfield object shadows", true,  panels_light_dirty_quality, chrome_cmd_light_objs },
    [panels_light_btn_hard]  = { "hard",  "Hard",  nullptr,      nullptr,      "Toggle single-ray hard shadows",    false, panels_light_dirty_quality, chrome_cmd_light_hard },
    [panels_light_btn_roof]  = { "roof",  "Roof",  nullptr,      nullptr,      "Toggle tavern indoor roof mask",    true,  panels_light_dirty_env,     chrome_cmd_light_roof },
    [panels_light_btn_scale] = { "scale", "Scale", "Scale 0.5x", "Scale 1.0x", "Toggle lightmap scale (1.0x/0.5x)", false, panels_light_dirty_quality, chrome_cmd_light_scale },
    [panels_light_btn_vis]   = { "vis",   "Vis",   nullptr,      nullptr,      "Toggle CPU vis_poly() overlay",     false, panels_light_dirty_vis,     chrome_cmd_light_vis },
};

struct panels_light
{
    uint8_t on_mask;
    bool dragging;
    bool laid_out;

    struct
    {
        bool scene, env, quality, dyn, vis;
    } dirty;

    struct pt torch;
    struct
    {
        struct rect slot, rect;
        struct dim px;
    } canvas;

    struct panels_light_scene sc;
    struct
    {
        struct poly world;
        struct path path;
    } vis;

    struct ui_layout_tree layout;
    ui_node bar_block;
    struct
    {
        struct ui_button btns[panels_light_btn_len];
        struct ui_label status;
    } ui;
};

static inline bool panels_light_on(const struct panels_light *lx, enum panels_light_toggle b)
{
    return (lx->on_mask & (uint8_t) (1U << b)) != 0;
}

static inline void panels_light_set_on(struct panels_light *lx, enum panels_light_toggle b, bool v)
{
    uint8_t bit = (uint8_t) (1U << b);
    if (v) lx->on_mask |= bit;
    else lx->on_mask &= (uint8_t) ~bit;
}

static void panels_light_update_ui(struct panels_light *);


// -----------------------------------------------------------------------------
// init / free
// -----------------------------------------------------------------------------

static void panels_light_init(struct chrome_view_state *state)
{
    struct panels_light *lx = mem_alloc_t(lx);
    *lx = (struct panels_light) {
        .dirty = { .scene = true, .env = true, .quality = true, .dyn = true, .vis = true },
        .torch = make_pt(16.5, 14.0),
        .bar_block = ui_node_nil,
        .ui = {
            .status = ui_label(
                    .str = ui_str_v(panels_light_status_cols),
                    .variant = ui_label_mono,
                    .id = "status"),
        },
    };

    for (size_t i = 0; i < panels_light_btn_len; ++i) {
        const struct panels_light_btn_spec *sp = &panels_light_btn_specs[i];
        panels_light_set_on(lx, (enum panels_light_toggle) i, sp->init_on);
        lx->ui.btns[i] = ui_button(
                .text = sp->on_txt ? nullptr : sp->label,
                .str = sp->on_txt ? ui_str_v(panels_light_scale_cols) : ui_str_nil(),
                .toggle = true,
                .checked = sp->init_on,
                .id = sp->id,
                .tooltip = sp->hint,
                .cmd = sp->cmd);
    }

    ui_layout_tree_init(&lx->layout, nullptr);
    ui_layout_build_tree(&lx->layout) {
        ui_row(.gap = ui_gap_sm, .pad = ui_pad_menu,
               .align = ui_align_center, .handle = &lx->bar_block) {
            for (size_t i = 0; i < panels_light_btn_len; ++i)
                ui_item(&lx->ui.btns[i]);
            ui_spacer();
            ui_item(&lx->ui.status);
        }
        ui_rect_slot(&lx->canvas.slot, .w = ui_grow(1.0f), .h = ui_grow(1.0f));
    }

    panels_light_init_geom(&lx->sc);
    panels_light_update_ui(lx);

    *state = (struct chrome_view_state) {
        .state = lx,
        .view = chrome_view_light,
        .slots = chrome_slot_back,
        .fn = {
            .free = panels_light_free,
            .show = panels_light_show,
            .hide = panels_light_hide,
            .event = panels_light_event,
            .render = panels_light_render,
            .elem = panels_light_elem,
            .elem_list = panels_light_elem_list,
        },
    };
}

static void panels_light_free(void *state)
{
    struct panels_light *lx = state;

    panels_light_scene_free(&lx->sc);
    poly_free(&lx->vis.world);
    path_free(&lx->vis.path);

    ui_layout_free_widgets(&lx->layout);
    ui_layout_tree_free(&lx->layout);

    mem_free(lx);
}


// -----------------------------------------------------------------------------
// show / hide / update
// -----------------------------------------------------------------------------

static void panels_light_update_ui(struct panels_light *lx)
{
    for (size_t i = 0; i < panels_light_btn_len; ++i) {
        const struct panels_light_btn_spec *sp = &panels_light_btn_specs[i];
        struct ui_button *b = &lx->ui.btns[i];
        bool on = panels_light_on(lx, (enum panels_light_toggle) i);
        ui_button_set_checked(b, on);
        if (sp->on_txt && sp->off_txt)
            strbuf_set_cstr(ui_set(b), on ? sp->on_txt : sp->off_txt);
    }

    strbuf_setf(ui_set(&lx->ui.status), "Torch: (%.1f, %.1f)", lx->torch.x, lx->torch.y);
}

static void panels_light_show(void *state)
{
    struct panels_light *lx = state;
    lx->dragging = false;
    panels_light_update_ui(lx);
}

static void panels_light_hide(void *state)
{
    struct panels_light *lx = state;
    lx->dragging = false;
    lx->laid_out = false;
    lx->canvas.rect = rect_nil();
    ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// gl sync
// -----------------------------------------------------------------------------

static struct pt panels_light_world_scale(const struct panels_light *lx)
{
    return make_pt(
            (double) lx->canvas.rect.w / (double) panels_light_world_w,
            (double) lx->canvas.rect.h / (double) panels_light_world_h);
}

static struct render_proj panels_light_canvas_proj(const struct panels_light *lx)
{
    struct rect area = engine_area();
    struct pt sc = panels_light_world_scale(lx);
    return make_render_proj(
            -((double) lx->canvas.rect.x / sc.x),
            -((double) lx->canvas.rect.y / sc.y),
            (double) area.w / sc.x,
            (double) area.h / sc.y);
}

static struct render_light_opts panels_light_quality_opts(
        const struct panels_light *lx, struct dim vp, struct render_proj world)
{
    return (struct render_light_opts) {
        .viewport = vp,
        .world_area = world,
        .scale = panels_light_on(lx, panels_light_btn_scale) ? 0.5f : 1.0f,
        .overscan = 4.0f,
        .disable_obj_shadows = !panels_light_on(lx, panels_light_btn_objs),
        .disable_contact_ao = !panels_light_on(lx, panels_light_btn_ao),
        .hard_wall_shadows = panels_light_on(lx, panels_light_btn_hard),
    };
}

static void panels_light_ensure_targets(
        struct panels_light *lx, struct dim want_px, struct rect world, struct rect alb_area)
{
    struct render_proj world_proj = render_proj_rect(world);
    if (!lx->sc.tree_tex) lx->sc.tree_tex = panels_light_make_tree_tex();

    if (!lx->sc.albedo) {
        lx->sc.albedo = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = alb_area, .fmt = render_target_fmt_srgb8,
            .vram_cat = engine_vram_lighting_rts,
        });
        lx->sc.roof_mask = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = world, .fmt = render_target_fmt_r8,
            .vram_cat = engine_vram_lighting_rts,
        });
        lx->sc.rl = render_light_alloc(panels_light_quality_opts(lx, want_px, world_proj));
        lx->canvas.px = want_px;
        lx->dirty.scene = lx->dirty.env = lx->dirty.dyn = true;
    }
    else if (lx->canvas.px.w != want_px.w || lx->canvas.px.h != want_px.h) {
        render_target_resize(lx->sc.albedo, want_px, alb_area);
        render_target_resize(lx->sc.roof_mask, want_px, world);
        render_light_resize(lx->sc.rl, want_px, world_proj);
        lx->canvas.px = want_px;
        lx->dirty.scene = lx->dirty.env = lx->dirty.dyn = true;
    }
}

static void panels_light_sync_env(struct panels_light *lx)
{
    bool sun = panels_light_on(lx, panels_light_btn_sun);
    render_light_set_env(lx->sc.rl, (struct render_light_env) {
        .ambient = {
            .out = {
                .color = sun ? make_rgba(105, 130, 170, 255) : make_rgba(64, 86, 134, 255),
                .intensity = 0.55f,
            },
            .in = {
                .color = make_rgba(44, 34, 30, 255),
                .intensity = 0.55f,
            },
        },
        .roof_mask = panels_light_on(lx, panels_light_btn_roof) ? lx->sc.roof_mask : nullptr,
        .sun = {
            .on = sun,
            .color = make_rgba(255, 236, 196, 255),
            .intensity = 1.15f,
            .azimuth = 0.52f,
            .elevation = 0.75f,
            .angular_radius = 0.045f,
        },
        .ao = {
            .radius = 0.85f,
            .strength = 0.55f,
        },
    });
    lx->dirty.env = false;
}

static void panels_light_sync_dyn(struct panels_light *lx)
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

static void panels_light_sync_gl(struct panels_light *lx)
{
    struct engine_scale sc = engine_scale();
    struct dim want_px = make_dim(
            locus_max((unit) 1, (unit) lround((double) lx->canvas.rect.w * sc.x)),
            locus_max((unit) 1, (unit) lround((double) lx->canvas.rect.h * sc.y)));
    struct rect world = make_rect(0, 0, panels_light_world_w, panels_light_world_h);
    struct rect alb_area = make_rect(
            0, 0, panels_light_world_w * panels_light_alb_scale, panels_light_world_h * panels_light_alb_scale);

    panels_light_ensure_targets(lx, want_px, world, alb_area);

    if (lx->dirty.scene) {
        panels_light_paint_targets(&lx->sc);
        panels_light_sync_scene(&lx->sc);
        lx->dirty.scene = false;
    }
    if (lx->dirty.quality) {
        render_light_set_quality(
                lx->sc.rl, panels_light_quality_opts(lx, want_px, render_proj_rect(world)));
        lx->dirty.quality = false;
    }
    if (lx->dirty.env) panels_light_sync_env(lx);
    if (lx->dirty.dyn) panels_light_sync_dyn(lx);

    render_light_solve(lx->sc.rl);
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static struct pt panels_light_screen_to_world(const struct panels_light *lx, struct pos p)
{
    struct pt sc = panels_light_world_scale(lx);
    double wx = ((double) p.x - (double) lx->canvas.rect.x) / sc.x;
    double wy = ((double) p.y - (double) lx->canvas.rect.y) / sc.y;
    return make_pt(
            locus_bound(wx, 0.5, (double) panels_light_world_w - 0.5),
            locus_bound(wy, 0.5, (double) panels_light_world_h - 0.5));
}

static void panels_light_set_torch(struct panels_light *lx, struct pt wp)
{
    if (fabs(wp.x - lx->torch.x) <= 1e-4 && fabs(wp.y - lx->torch.y) <= 1e-4) return;
    lx->torch = wp;
    lx->dirty.dyn = lx->dirty.vis = true;
    panels_light_update_ui(lx);
}

static void panels_light_handle_drag(struct panels_light *lx)
{
    if (lx->canvas.rect.w <= 0 || lx->canvas.rect.h <= 0) return;
    if (ui_capture_any() || ui_overlay_blocks_panel(nullptr)) {
        lx->dragging = false;
        return;
    }

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left) continue;
        if (ev->state == ev_state_down && ev_mouse_in(lx->canvas.rect)) {
            lx->dragging = true;
            panels_light_set_torch(lx, panels_light_screen_to_world(lx, ev_mouse_pos()));
            ev_consume_button(ev);
        }
        else if (ev->state == ev_state_up && lx->dragging) {
            panels_light_set_torch(lx, panels_light_screen_to_world(lx, ev_mouse_pos()));
            lx->dragging = false;
            ev_consume_button(ev);
        }
    }

    if (lx->dragging && ev_button_down(ev_button_left))
        panels_light_set_torch(lx, panels_light_screen_to_world(lx, ev_mouse_pos()));
    else if (lx->dragging)
        lx->dragging = false;
}

static bool panels_light_bar_item_fits(const struct panels_light *lx, const void *elem)
{
    const struct ui_widget *w = elem;
    struct rect bar = ui_node_rect(&lx->layout, lx->bar_block);
    return w->w > 0 && w->h > 0
        && w->x >= bar.x && w->y >= bar.y
        && w->x + w->w <= bar.x + bar.w
        && w->y + w->h <= bar.y + bar.h;
}

static void panels_light_event(void *state)
{
    struct panels_light *lx = state;
    if (!lx->laid_out) return;

    bool changed = false;
    for (size_t i = 0; i < panels_light_btn_len; ++i) {
        if (!panels_light_bar_item_fits(lx, &lx->ui.btns[i])) {
            ui_capture_release(&lx->ui.btns[i].w);
            continue;
        }
        if (!ui_button_event(&lx->ui.btns[i])) continue;
        panels_light_set_on(lx, (enum panels_light_toggle) i, ui_button_checked(&lx->ui.btns[i]));
        changed = true;
        switch (panels_light_btn_specs[i].dirty)
        {
        case panels_light_dirty_env:     { lx->dirty.env = true; break; }
        case panels_light_dirty_quality: { lx->dirty.quality = true; break; }
        case panels_light_dirty_vis:     { lx->dirty.vis = true; break; }
        default:                         { assert(false); }
        }
    }
    if (changed) panels_light_update_ui(lx);

    panels_light_handle_drag(lx);
    ui_layout_hover_tooltip(&lx->layout);
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static struct rect panels_light_fit_canvas(struct dim rem, struct pos origin)
{
    if (rem.w <= 0 || rem.h <= 0) return rect_nil();
    double s = locus_min(
            (double) rem.w / (double) panels_light_world_w,
            (double) rem.h / (double) panels_light_world_h);
    unit w = locus_bound((unit) lround((double) panels_light_world_w * s), (unit) 1, rem.w);
    unit h = locus_bound((unit) lround((double) panels_light_world_h * s), (unit) 1, rem.h);
    return make_rect(origin.x + (rem.w - w) / 2, origin.y + (rem.h - h) / 2, w, h);
}

static void panels_light_render_vis(render_layer layer, struct panels_light *lx)
{
    if (lx->dirty.vis) {
        poly_clear(&lx->vis.world);
        path_clear(&lx->vis.path);
        bool ok = vis_poly(lx->torch, lx->sc.vis_segs.v, lx->sc.vis_segs.len, (struct vis_opts) {
            .bounds = make_bbox(0.0, 0.0, (double) panels_light_world_w, (double) panels_light_world_h),
            .max_radius = 15.0,
            .tol = 0.05,
        }, &lx->vis.world);
        if (!ok) poly_clear(&lx->vis.world);
        if (lx->vis.world.rings.len) {
            const struct poly_ring *ring = &lx->vis.world.rings.v[0];
            path_add_pts(&lx->vis.path, lx->vis.world.verts.v + ring->off, ring->len);
            lx->vis.path.closed = true;
        }
        lx->dirty.vis = false;
    }
    if (!lx->vis.world.rings.len) return;

    struct render_proj proj = panels_light_canvas_proj(lx);
    struct pt sc = panels_light_world_scale(lx);
    render_poly(layer, &lx->vis.world, (struct render_poly_opts) {
        .color = make_rgba(255, 220, 90, 34),
        .area = proj,
    });
    render_path(layer, &lx->vis.path, (struct render_path_opts) {
        .color = make_rgba(255, 236, 130, 195),
        .width = 1.5 / locus_min(sc.x, sc.y),
        .area = proj,
    });
}

static void panels_light_render_canvas(render_layer layer, struct panels_light *lx)
{
    if (lx->canvas.rect.w <= 0 || lx->canvas.rect.h <= 0) return;

    panels_light_sync_gl(lx);
    render_light_composite(layer, lx->sc.rl, lx->sc.albedo, lx->canvas.rect,
            (struct render_light_composite_opts) {0});

    render_clip_push(lx->canvas.rect);
    if (panels_light_on(lx, panels_light_btn_vis)) panels_light_render_vis(layer + 1, lx);

    struct pt sc = panels_light_world_scale(lx);
    struct pos tp = make_pos(
            lx->canvas.rect.x + (unit) lround(lx->torch.x * sc.x),
            lx->canvas.rect.y + (unit) lround(lx->torch.y * sc.y));
    render_circle(layer + 1, tp, 7.0, (struct render_circle_opts) {
        .center = make_rgba(255, 240, 180, 220),
        .stroke = make_rgba(40, 20, 8, 255),
        .stroke_width = 1.5f,
    });
    render_clip_pop();

    render_rect(layer + 1, lx->canvas.rect, (struct render_rect_opts) {
        .stroke = ui_st.border.strong,
        .stroke_width = 1.0f,
    });
}

static void panels_light_render(void *state, struct rect area)
{
    struct panels_light *lx = state;

    ui_layout_solve(&lx->layout, area);
    struct rect bar_rect = ui_node_rect(&lx->layout, lx->bar_block);
    struct rect box = ui_rect_inset(lx->canvas.slot, ui_pad_menu);
    lx->canvas.rect = panels_light_fit_canvas(rect_dim(box), rect_pos(box));

    render_layer l = render_layer_push(3);
    render_rect(l, area, (struct render_rect_opts) { .fill = ui_st.bg.canvas });
    if (bar_rect.w > 0 && bar_rect.h > 0) {
        render_rect(l, bar_rect, (struct render_rect_opts) { .fill = ui_st.bg.header });
        render_rect(l + 1, make_rect(bar_rect.x, bar_rect.y + bar_rect.h - 1, bar_rect.w, 1),
                (struct render_rect_opts) { .fill = ui_st.border.subtle });
    }
    panels_light_render_canvas(l + 1, lx);
    render_layer_pop();

    if (bar_rect.w > 0 && bar_rect.h > 0) {
        render_clip_push(bar_rect);
        ui_layout_render(&lx->layout, area);
        render_clip_pop();
    }

    lx->laid_out = true;
}


// -----------------------------------------------------------------------------
// elem
// -----------------------------------------------------------------------------

static struct rect panels_light_elem(void *state, struct str elem)
{
    struct panels_light *lx = state;
    if (!lx->laid_out) return rect_nil();

    struct ui_widget *w = ui_layout_find_id(&lx->layout, elem);
    if (w) return panels_light_bar_item_fits(lx, w) ? w->r : rect_nil();

    if (str_eq(elem, str_lit("canvas")))
        return (lx->canvas.rect.w > 0 && lx->canvas.rect.h > 0) ? lx->canvas.rect : rect_nil();
    return rect_nil();
}

static void panels_light_elem_list(void *state, ui_id_arr *out)
{
    struct panels_light *lx = state;
    if (!lx->laid_out) return;

    for (size_t i = 0; i < panels_light_btn_len; ++i) {
        if (panels_light_bar_item_fits(lx, &lx->ui.btns[i]))
            arr_push(out, lx->ui.btns[i].w.id);
    }
    if (panels_light_bar_item_fits(lx, &lx->ui.status))
        arr_push(out, lx->ui.status.w.id);
    if (lx->canvas.rect.w > 0 && lx->canvas.rect.h > 0)
        arr_push(out, "canvas");
}
