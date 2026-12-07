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

constexpr unit ux_light_world_w = 50;
constexpr unit ux_light_world_h = 32;
constexpr unit ux_light_alb_scale = 20;
constexpr uint16_t ux_light_btn_cols = 11;
constexpr uint16_t ux_light_status_cols = 20;
constexpr unit ux_light_bar_pad = 4;

constexpr struct rect ux_light_tavern = { 23, 5, 22, 22 };
constexpr struct rect ux_light_tree_dst = { 8, 5, 5, 5 };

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

struct ux_light_wall_spec
{
    struct pt a, b;
    float height, bleed, opacity;
    struct rgba tint, paint;
    double width;
};

static constexpr struct ux_light_wall_spec ux_light_walls[] = {
    { { 23.0,  5.0 }, { 45.0,  5.0 }, 0.0f, 0.25f, 1.0f,  {0},                  { 112, 108, 104, 255 }, 0.55 },
    { { 45.0,  5.0 }, { 45.0, 27.0 }, 0.0f, 0.25f, 1.0f,  {0},                  { 112, 108, 104, 255 }, 0.55 },
    { { 23.0, 27.0 }, { 32.0, 27.0 }, 0.0f, 0.25f, 1.0f,  {0},                  { 112, 108, 104, 255 }, 0.55 },
    { { 36.0, 27.0 }, { 45.0, 27.0 }, 0.0f, 0.25f, 1.0f,  {0},                  { 112, 108, 104, 255 }, 0.55 },
    { { 23.0,  5.0 }, { 23.0,  8.5 }, 0.0f, 0.25f, 1.0f,  {0},                  { 112, 108, 104, 255 }, 0.55 },
    { { 23.0,  8.5 }, { 23.0, 13.5 }, 0.0f, 0.20f, 0.92f, { 36, 196, 255, 255 }, {  50, 190, 248, 255 }, 0.34 },
    { { 23.0, 13.5 }, { 23.0, 15.0 }, 0.0f, 0.25f, 1.0f,  {0},                  { 112, 108, 104, 255 }, 0.55 },
    { { 23.0, 18.5 }, { 23.0, 20.5 }, 0.0f, 0.25f, 1.0f,  {0},                  { 112, 108, 104, 255 }, 0.55 },
    { { 23.0, 20.5 }, { 23.0, 25.0 }, 0.0f, 0.20f, 0.92f, { 255, 76, 92, 255 },  { 242,  86,  94, 255 }, 0.34 },
    { { 23.0, 25.0 }, { 23.0, 27.0 }, 0.0f, 0.25f, 1.0f,  {0},                  { 112, 108, 104, 255 }, 0.55 },
    { {  3.0,  5.0 }, {  3.0, 12.5 }, 0.0f, 0.25f, 1.0f,  {0},                  { 104, 104, 108, 255 }, 0.65 },
    { {  3.0, 19.5 }, {  3.0, 27.0 }, 0.0f, 0.25f, 1.0f,  {0},                  { 104, 104, 108, 255 }, 0.65 },
    { {  7.0, 11.0 }, { 18.0, 11.0 }, 1.2f, 0.15f, 1.0f,  {0},                  { 132, 128, 118, 255 }, 0.38 },
    { { 14.0, 21.0 }, { 14.0, 27.0 }, 1.2f, 0.15f, 1.0f,  {0},                  { 132, 128, 118, 255 }, 0.38 },
};

struct ux_light
{
    bool on[ux_light_btn_len];
    bool dragging;

    struct
    {
        bool scene, env, quality, dyn, vis;
    } dirty;

    struct pt torch;
    struct rect canvas;
    struct dim canvas_px;

    struct render_target *albedo;
    struct render_target *roof_mask;
    struct render_light *rl;
    uint32_t tree_tex;

    struct poly pillar, barrel, table;
    vis_seg_arr vis_segs;
    struct poly vis_world, vis_screen;
    struct path vis_path;

    struct ui_button btns[ux_light_btn_len];
    struct ui_label lbl_status;
};

static void ux_light_update_ui(struct ux_light *);


// -----------------------------------------------------------------------------
// geometry & textures
// -----------------------------------------------------------------------------

static void ux_light_init_geom(struct ux_light *lx)
{
    poly_add_ellipse(&lx->pillar, make_pt(15.0, 17.5), 1.1, 1.1, 0.0, 0.05, poly_ring_outer);
    poly_add_ellipse(&lx->barrel, make_pt(28.5, 11.5), 0.9, 0.9, 0.0, 0.05, poly_ring_outer);
    poly_add_rect(&lx->table, 31.0, 19.0, 4.2, 2.4, poly_ring_outer);

    for (size_t i = 0; i < array_len(ux_light_walls); ++i)
        vis_seg_add(&lx->vis_segs, ux_light_walls[i].a, ux_light_walls[i].b);
    vis_seg_add_poly(&lx->vis_segs, &lx->pillar);
}

static uint32_t ux_light_make_tree_tex(void)
{
    constexpr uint32_t sz = 128;
    locus_cleanup(image_free) struct image img = image_new(sz, sz);
    assert(!image_is_nil(img));

    static const struct { float cx, cy, r; } lobes[] = {
        { 0.50f, 0.50f, 0.29f }, { 0.34f, 0.36f, 0.21f }, { 0.66f, 0.34f, 0.20f },
        { 0.30f, 0.60f, 0.20f }, { 0.68f, 0.62f, 0.21f }, { 0.50f, 0.25f, 0.18f },
        { 0.50f, 0.74f, 0.18f },
    };

    for (uint32_t y = 0; y < sz; ++y) {
        for (uint32_t x = 0; x < sz; ++x) {
            float u = ((float) x + 0.5f) / (float) sz;
            float v = ((float) y + 0.5f) / (float) sz;
            float best = -1.0f;
            for (size_t i = 0; i < array_len(lobes); ++i) {
                float d = lobes[i].r - hypotf(u - lobes[i].cx, v - lobes[i].cy);
                if (d > best) best = d;
            }

            uint32_t gx = x / 7u, gy = y / 7u;
            uint32_t h = (gx * 73856093u) ^ (gy * 19349663u);
            bool gap = ((gx + gy) & 1u) == 0u && (h & 3u) == 0u && best < 0.19f;
            if (best <= 0.0f || gap) { *image_at(&img, x, y) = rgba_nil(); continue; }

            float shade = locus_bound(0.65f + (0.65f - u) * 0.25f + (0.65f - v) * 0.25f, 0.4f, 1.0f);
            float rim = locus_bound(best / 0.04f, 0.0f, 1.0f);
            *image_at(&img, x, y) = make_rgba(
                    (uint8_t) (56.0f * shade), (uint8_t) (118.0f * shade),
                    (uint8_t) (44.0f * shade), (uint8_t) (255.0f * rim));
        }
    }

    return render_tex_alloc(&img, (struct render_tex_alloc_opts) { .filter = render_filter_linear });
}


// -----------------------------------------------------------------------------
// init / free
// -----------------------------------------------------------------------------

void ux_light_init(struct ux_view_state *state)
{
    struct ux_light *lx = mem_alloc_t(lx);
    *lx = (struct ux_light) {
        .dirty = { .scene = true, .env = true, .quality = true, .dyn = true, .vis = true },
        .torch = make_pt(16.5, 14.0),
        .lbl_status = ui_label_new(ui_str_v(ux_light_status_cols)),
    };

    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        lx->on[i] = ux_light_btn_specs[i].init_on;
        lx->btns[i] = ui_button_new(ui_str_v(ux_light_btn_cols));
        lx->btns[i].s.align = ui_align_center;
    }

    ux_light_init_geom(lx);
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

    render_light_free(lx->rl);
    render_target_free(lx->albedo);
    render_target_free(lx->roof_mask);
    render_tex_free(lx->tree_tex);

    poly_free(&lx->pillar);
    poly_free(&lx->barrel);
    poly_free(&lx->table);
    arr_free(&lx->vis_segs);
    poly_free(&lx->vis_world);
    poly_free(&lx->vis_screen);
    path_free(&lx->vis_path);

    for (size_t i = 0; i < ux_light_btn_len; ++i)
        ui_button_free(&lx->btns[i]);
    ui_label_free(&lx->lbl_status);

    mem_free(lx);
}


// -----------------------------------------------------------------------------
// show / hide / update
// -----------------------------------------------------------------------------

static void ux_light_update_ui(struct ux_light *lx)
{
    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        const struct ux_light_btn_spec *sp = &ux_light_btn_specs[i];
        struct ui_button *b = &lx->btns[i];
        bool on = lx->on[i];

        strbuf_setf(ui_set(b), "%s: %s", sp->prefix, on ? sp->on_txt : sp->off_txt);
        b->s.idle.bg = on ? make_rgba(44, 76, 104, 255) : ui_st.button.base.idle.bg;
        b->s.hover.bg = on ? make_rgba(58, 96, 130, 255) : ui_st.button.base.hover.bg;
        b->s.idle.fg = on ? rgba_white() : ui_st.button.base.idle.fg;
        b->s.hover.fg = on ? rgba_white() : ui_st.button.base.hover.fg;
    }

    strbuf_setf(ui_set(&lx->lbl_status), "Torch: (%.1f, %.1f)", lx->torch.x, lx->torch.y);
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
    ui_tooltip_unset();
}


// -----------------------------------------------------------------------------
// scene painting & lighting sync
// -----------------------------------------------------------------------------

static void ux_light_paint_ground(render_layer layer)
{
    constexpr unit s = ux_light_alb_scale;
    render_rect(layer, make_rect(3 * s, 5 * s, 20 * s, 22 * s),
            (struct render_rect_opts) { .fill = make_rgba(88, 92, 84, 255) });

    for (unit y = 5; y < 27; y += 2) {
        for (unit x = 3; x < 23; x += 2) {
            int shade = ((x + y) & 2) ? 6 : -6;
            struct rgba col = make_rgba(
                    (uint8_t) (86 + shade), (uint8_t) (90 + shade), (uint8_t) (82 + shade), 255);
            render_rect(layer, make_rect(x * s + 2, y * s + 2, 2 * s - 4, 2 * s - 4),
                    (struct render_rect_opts) { .fill = col, .radius = 3.0f });
        }
    }

    struct rect tr = make_rect(
            ux_light_tavern.x * s, ux_light_tavern.y * s,
            ux_light_tavern.w * s, ux_light_tavern.h * s);
    render_rect(layer, tr, (struct render_rect_opts) { .fill = make_rgba(116, 82, 52, 255) });
    for (unit py = ux_light_tavern.y * s; py < (ux_light_tavern.y + ux_light_tavern.h) * s; py += 16) {
        struct rgba plank = ((py / 16) & 1)
            ? make_rgba(122, 86, 56, 255) : make_rgba(108, 76, 48, 255);
        render_rect(layer, make_rect(tr.x, py + 1, tr.w, 14),
                (struct render_rect_opts) { .fill = plank });
    }

    render_rect(layer, make_rect(36 * s, 12 * s, 6 * s, 8 * s), (struct render_rect_opts) {
        .fill = make_rgba(128, 52, 48, 255),
        .stroke = make_rgba(182, 138, 74, 255),
        .stroke_width = 4.0f,
        .radius = 4.0f,
    });
    render_rect(layer, make_rect(43 * s, 13 * s, 2 * s, 6 * s), (struct render_rect_opts) {
        .fill = make_rgba(74, 62, 58, 255),
        .stroke = make_rgba(140, 110, 82, 255),
        .stroke_width = 3.0f,
    });
}

static void ux_light_paint_props(
        render_layer layer, struct ux_light *lx, struct render_proj world_proj)
{
    constexpr unit s = ux_light_alb_scale;

    for (size_t i = 0; i < array_len(ux_light_walls); ++i) {
        struct path p = {0};
        path_push(&p, ux_light_walls[i].a);
        path_push(&p, ux_light_walls[i].b);
        render_path(layer, &p, (struct render_path_opts) {
            .color = ux_light_walls[i].paint,
            .width = ux_light_walls[i].width,
            .cap = path_cap_square,
            .area = world_proj,
        });
        path_free(&p);
    }

    render_poly(layer, &lx->pillar, (struct render_poly_opts) {
        .color = make_rgba(146, 144, 138, 255), .area = world_proj,
    });
    render_poly(layer, &lx->barrel, (struct render_poly_opts) {
        .color = make_rgba(164, 110, 60, 255), .area = world_proj,
    });
    render_circle(layer, make_pos(28 * s + s / 2, 11 * s + s / 2), 14.0, (struct render_circle_opts) {
        .center = make_rgba(138, 90, 48, 255),
        .stroke = make_rgba(78, 52, 32, 255),
        .stroke_width = 2.0f,
    });
    render_poly(layer, &lx->table, (struct render_poly_opts) {
        .color = make_rgba(168, 118, 74, 255), .area = world_proj,
    });
    render_rect(layer, make_rect(31 * s + 4, 19 * s + 4, (unit) (4.2 * s) - 8, (unit) (2.4 * s) - 8),
            (struct render_rect_opts) {
                .fill = make_rgba(148, 100, 60, 255),
                .stroke = make_rgba(92, 58, 34, 255),
                .stroke_width = 2.0f,
            });

    render_circle(layer, make_pos(10 * s + s / 2, 7 * s + s / 2), 11.0,
            (struct render_circle_opts) { .center = make_rgba(88, 56, 34, 255) });

    if (lx->tree_tex) {
        struct rect tree_alb = make_rect(
                ux_light_tree_dst.x * s, ux_light_tree_dst.y * s,
                ux_light_tree_dst.w * s, ux_light_tree_dst.h * s);
        render_tex(layer, lx->tree_tex, tree_alb, (struct render_tex_opts) {0});
    }
}

static void ux_light_paint_targets(struct ux_light *lx)
{
    struct render_proj world_proj = render_proj_rect(
            make_rect(0, 0, ux_light_world_w, ux_light_world_h));

    render_target_begin(lx->albedo, make_rgba(58, 80, 52, 255));
    render_layer l_alb = render_layer_push(2);
    ux_light_paint_ground(l_alb);
    ux_light_paint_props(l_alb + 1, lx, world_proj);
    render_layer_pop();
    render_target_end();

    render_target_begin(lx->roof_mask, rgba_black());
    render_layer l_roof = render_layer_push(1);
    render_rect(l_roof, ux_light_tavern, (struct render_rect_opts) { .fill = rgba_white() });
    render_layer_pop();
    render_target_end();
}

static void ux_light_sync_scene(struct ux_light *lx)
{
    render_light_clear(lx->rl);

    for (size_t i = 0; i < array_len(ux_light_walls); ++i) {
        render_light_wall(lx->rl, (struct render_light_wall) {
            .a = ux_light_walls[i].a,
            .b = ux_light_walls[i].b,
            .height = ux_light_walls[i].height,
            .tint = ux_light_walls[i].tint,
            .opacity = ux_light_walls[i].opacity,
            .bleed = ux_light_walls[i].bleed,
        });
    }

    render_light_obj_poly(lx->rl, &lx->pillar, 3.0f, 1.0f);
    render_light_obj_poly(lx->rl, &lx->barrel, 1.1f, 1.0f);
    render_light_obj_poly(lx->rl, &lx->table, 0.7f, 1.0f);
    if (lx->tree_tex) {
        render_light_obj_tex(lx->rl, lx->tree_tex, ux_light_tree_dst,
                (struct render_tex_opts) {0}, 2.6f, 0.85f);
    }

    render_light_add(lx->rl, (struct render_light_src) {
        .pos = make_pt(43.2, 16.0),
        .z = 1.5f,
        .radius = 16.5f,
        .core_radius = 5.0f,
        .source_radius = 0.55f,
        .falloff = 1.1f,
        .halo_falloff = 2.0f,
        .center = make_rgba(255, 200, 115, 255),
        .edge = make_rgba(240, 90, 25, 255),
        .intensity = 1.6f,
    });
    render_light_add(lx->rl, (struct render_light_src) {
        .pos = make_pt(3.5, 16.0),
        .z = 2.4f,
        .radius = 27.0f,
        .source_radius = 0.35f,
        .falloff = 1.0f,
        .angle = 0.0f,
        .spread = 0.48f,
        .cone_soft = 0.16f,
        .center = make_rgba(195, 230, 255, 255),
        .edge = make_rgba(105, 175, 255, 255),
        .intensity = 1.65f,
    });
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

static void ux_light_sync_gl(struct ux_light *lx)
{
    struct engine_scale sc = engine_scale();
    struct dim want_px = make_dim(
            locus_max((unit) 1, (unit) lround((double) lx->canvas.w * sc.x)),
            locus_max((unit) 1, (unit) lround((double) lx->canvas.h * sc.y)));
    struct rect world = make_rect(0, 0, ux_light_world_w, ux_light_world_h);
    struct rect alb_area = make_rect(
            0, 0, ux_light_world_w * ux_light_alb_scale, ux_light_world_h * ux_light_alb_scale);

    if (!lx->tree_tex) lx->tree_tex = ux_light_make_tree_tex();

    if (!lx->albedo) {
        lx->albedo = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = alb_area, .fmt = render_target_fmt_srgb8,
        });
        lx->roof_mask = render_target_alloc((struct render_target_opts) {
            .viewport = want_px, .area = world, .fmt = render_target_fmt_r8,
        });
        lx->rl = render_light_alloc(ux_light_quality_opts(lx, want_px, world));
        lx->canvas_px = want_px;
        lx->dirty.scene = lx->dirty.env = lx->dirty.dyn = true;
    }
    else if (lx->canvas_px.w != want_px.w || lx->canvas_px.h != want_px.h) {
        render_target_resize(lx->albedo, want_px, alb_area);
        render_target_resize(lx->roof_mask, want_px, world);
        render_light_resize(lx->rl, want_px, world);
        lx->canvas_px = want_px;
        lx->dirty.scene = lx->dirty.env = lx->dirty.dyn = true;
    }

    if (lx->dirty.scene) { ux_light_paint_targets(lx); ux_light_sync_scene(lx); lx->dirty.scene = false; }
    if (lx->dirty.quality) {
        render_light_set_quality(lx->rl, ux_light_quality_opts(lx, want_px, world));
        lx->dirty.quality = false;
    }
    if (lx->dirty.env) {
        bool sun = lx->on[ux_light_btn_sun];
        render_light_set_env(lx->rl, (struct render_light_env) {
            .ambient_out = sun ? make_rgba(105, 130, 170, 255) : make_rgba(64, 86, 134, 255),
            .ambient_in = make_rgba(44, 34, 30, 255),
            .ambient_intensity = 0.55f,
            .roof_mask = lx->on[ux_light_btn_roof] ? lx->roof_mask : nullptr,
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
    if (lx->dirty.dyn) {
        render_light_dyn_clear(lx->rl);
        render_light_dyn_add(lx->rl, (struct render_light_src) {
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
    render_light_solve(lx->rl);
}


// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static struct pt ux_light_screen_to_world(const struct ux_light *lx, struct pos p)
{
    double tx = ((double) p.x - (double) lx->canvas.x) / (double) lx->canvas.w;
    double ty = ((double) p.y - (double) lx->canvas.y) / (double) lx->canvas.h;
    return make_pt(
            locus_bound(tx * (double) ux_light_world_w, 0.5, (double) ux_light_world_w - 0.5),
            locus_bound(ty * (double) ux_light_world_h, 0.5, (double) ux_light_world_h - 0.5));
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
    bool changed = false;

    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        if (!ui_button_event(&lx->btns[i])) continue;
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
        if (ui_widget_hover(&lx->btns[i])) {
            ui_tooltip_set(lx->btns[i].w.r, ui_str_c(ux_light_btn_specs[i].hint));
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
        bool ok = vis_poly(lx->torch, lx->vis_segs.v, lx->vis_segs.len, (struct vis_opts) {
            .bounds = make_bbox(0.0, 0.0, (double) ux_light_world_w, (double) ux_light_world_h),
            .max_radius = 15.0,
            .tol = 0.05,
        }, &lx->vis_world);
        if (!ok) poly_clear(&lx->vis_world);
        lx->dirty.vis = false;
    }
    if (!lx->vis_world.rings.len) return;

    double sx = (double) lx->canvas.w / (double) ux_light_world_w;
    double sy = (double) lx->canvas.h / (double) ux_light_world_h;
    poly_clear(&lx->vis_screen);
    path_clear(&lx->vis_path);

    poly_begin_ring(&lx->vis_screen, poly_ring_outer);
    const struct poly_ring *ring = &lx->vis_world.rings.v[0];
    for (uint32_t i = 0; i < ring->len; ++i) {
        struct pt wp = lx->vis_world.verts.v[ring->off + i];
        struct pt sp = make_pt((double) lx->canvas.x + wp.x * sx, (double) lx->canvas.y + wp.y * sy);
        poly_push(&lx->vis_screen, sp);
        path_push(&lx->vis_path, sp);
    }
    lx->vis_path.closed = true;

    render_poly(layer, &lx->vis_screen, (struct render_poly_opts) { .color = make_rgba(255, 220, 90, 34) });
    render_path(layer, &lx->vis_path, (struct render_path_opts) {
        .color = make_rgba(255, 236, 130, 195), .width = 1.5,
    });
}

static void ux_light_render(void *state, struct ui_layout *base)
{
    struct ux_light *lx = state;
    struct ui_layout area = ux_light_compute_layout(base);
    struct rect full = make_rect(area.base.pos.x, area.base.pos.y, area.base.dim.w, area.base.dim.h);

    unit bar_h = ui_st.button.base.height + ux_light_bar_pad * 2;
    struct ui_layout bar = ui_layout_split_y(&area, bar_h);
    bar.base.pos.y += ux_light_bar_pad;
    bar.row.pos.y = bar.base.pos.y;

    struct dim rem = ui_layout_remaining(&area);
    struct rect box = make_rect(
            area.row.pos.x + ux_light_bar_pad, area.row.pos.y + ux_light_bar_pad,
            locus_max(rem.w - ux_light_bar_pad * 2, (unit) 0),
            locus_max(rem.h - ux_light_bar_pad * 2, (unit) 0));
    lx->canvas = ux_light_fit_canvas(rect_dim(box), rect_pos(box));

    render_layer l = render_layer_push(3);
    render_rect(l, full, (struct render_rect_opts) { .fill = make_rgba(16, 18, 22, 255) });
    render_rect(l, make_rect(full.x, full.y, full.w, bar_h),
            (struct render_rect_opts) { .fill = make_rgba(24, 26, 32, 255) });

    if (lx->canvas.w > 0 && lx->canvas.h > 0) {
        if (engine_has_gl()) {
            ux_light_sync_gl(lx);
            render_light_composite(l + 1, lx->rl, lx->albedo, lx->canvas,
                    (struct render_light_composite_opts) {0});
        }
        else {
            render_rect(l + 1, lx->canvas,
                    (struct render_rect_opts) { .fill = make_rgba(40, 44, 50, 255) });
        }

        render_clip_push(lx->canvas);
        if (lx->on[ux_light_btn_vis]) ux_light_render_vis(l + 2, lx);

        double sx = (double) lx->canvas.w / (double) ux_light_world_w;
        double sy = (double) lx->canvas.h / (double) ux_light_world_h;
        struct pos tp = make_pos(
                lx->canvas.x + (unit) lround(lx->torch.x * sx),
                lx->canvas.y + (unit) lround(lx->torch.y * sy));
        render_circle(l + 2, tp, 7.0, (struct render_circle_opts) {
            .center = make_rgba(255, 240, 180, 220),
            .stroke = make_rgba(40, 20, 8, 255),
            .stroke_width = 1.5f,
        });
        render_clip_pop();

        render_rect(l + 2, lx->canvas, (struct render_rect_opts) {
            .stroke = make_rgba(68, 74, 86, 255), .stroke_width = 1.0f,
        });
    }
    render_layer_pop();

    ui_layout_sep_x(&bar, ux_light_bar_pad);
    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        ui_button_render(&lx->btns[i], &bar);
        ui_layout_sep_col(&bar);
    }
    ui_label_render(&lx->lbl_status, &bar);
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
    for (size_t i = 0; i < ux_light_btn_len; ++i) {
        if (str_eq(elem, make_str_cstr(ux_light_btn_specs[i].id)))
            return ux_light_widget_rect(&lx->btns[i]);
    }
    if (str_eq(elem, str_lit("status"))) return ux_light_widget_rect(&lx->lbl_status);
    if (str_eq(elem, str_lit("canvas"))) return (lx->canvas.w > 0 && lx->canvas.h > 0) ? lx->canvas : rect_nil();
    return rect_nil();
}
