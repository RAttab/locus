/* scene.c
   Rémi Attab (remi.attab@gmail.com), 07 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// scene tables & geometry
// -----------------------------------------------------------------------------

constexpr unit panels_light_world_w = 50;
constexpr unit panels_light_world_h = 32;
constexpr unit panels_light_alb_scale = 20;

constexpr struct rect panels_light_tavern = { 23, 5, 22, 22 };
constexpr struct rect panels_light_tree_dst = { 8, 5, 5, 5 };

struct panels_light_wall_spec
{
    struct pt a, b;
    float height, bleed, opacity;
    struct rgba tint, paint;
    double width;
};

static constexpr struct panels_light_wall_spec panels_light_walls[] = {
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

struct panels_light_scene
{
    struct render_target *albedo;
    struct render_target *roof_mask;
    struct render_light *rl;
    uint32_t tree_tex;

    struct poly pillar, barrel, table;
    vis_seg_arr vis_segs;
};

static void panels_light_init_geom(struct panels_light_scene *sc)
{
    poly_add_ellipse(&sc->pillar, make_pt(15.0, 17.5), 1.1, 1.1, 0.0, 0.05, poly_ring_outer);
    poly_add_ellipse(&sc->barrel, make_pt(28.5, 11.5), 0.9, 0.9, 0.0, 0.05, poly_ring_outer);
    poly_add_rect(&sc->table, 31.0, 19.0, 4.2, 2.4, poly_ring_outer);

    for (size_t i = 0; i < array_len(panels_light_walls); ++i)
        vis_seg_add(&sc->vis_segs, panels_light_walls[i].a, panels_light_walls[i].b);
    vis_seg_add_poly(&sc->vis_segs, &sc->pillar);
}

static void panels_light_scene_free(struct panels_light_scene *sc)
{
    render_light_free(sc->rl);
    render_target_free(sc->albedo);
    render_target_free(sc->roof_mask);
    render_tex_free(sc->tree_tex);

    poly_free(&sc->pillar);
    poly_free(&sc->barrel);
    poly_free(&sc->table);
    arr_free(&sc->vis_segs);
}

static float panels_light_tree_dist(float u, float v)
{
    static const struct { float cx, cy, r; } lobes[] = {
        { 0.50f, 0.50f, 0.29f }, { 0.34f, 0.36f, 0.21f }, { 0.66f, 0.34f, 0.20f },
        { 0.30f, 0.60f, 0.20f }, { 0.68f, 0.62f, 0.21f }, { 0.50f, 0.25f, 0.18f },
        { 0.50f, 0.74f, 0.18f },
    };

    float best = -1.0f;
    for (size_t i = 0; i < array_len(lobes); ++i) {
        float d = lobes[i].r - hypotf(u - lobes[i].cx, v - lobes[i].cy);
        if (d > best) best = d;
    }
    return best;
}

static uint32_t panels_light_make_tree_tex(void)
{
    constexpr uint32_t sz = 128;
    locus_cleanup(image_free) struct image img = image_new(sz, sz);
    assert(!image_is_nil(img));

    for (uint32_t y = 0; y < sz; ++y) {
        for (uint32_t x = 0; x < sz; ++x) {
            float u = ((float) x + 0.5f) / (float) sz;
            float v = ((float) y + 0.5f) / (float) sz;
            float best = panels_light_tree_dist(u, v);

            uint32_t gx = x / 7u, gy = y / 7u;
            uint64_t h = hash_u64(((uint64_t) gx << 32) | gy);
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
// scene painting & lighting sync
// -----------------------------------------------------------------------------

static void panels_light_paint_ground(render_layer layer)
{
    constexpr unit s = panels_light_alb_scale;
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
            panels_light_tavern.x * s, panels_light_tavern.y * s,
            panels_light_tavern.w * s, panels_light_tavern.h * s);
    render_rect(layer, tr, (struct render_rect_opts) { .fill = make_rgba(116, 82, 52, 255) });
    for (unit py = panels_light_tavern.y * s; py < (panels_light_tavern.y + panels_light_tavern.h) * s; py += 16) {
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

static void panels_light_paint_props(
        render_layer layer, const struct panels_light_scene *sc, struct render_proj world_proj)
{
    constexpr unit s = panels_light_alb_scale;

    locus_cleanup(path_free) struct path p = {0};
    for (size_t i = 0; i < array_len(panels_light_walls); ++i) {
        path_clear(&p);
        path_push(&p, panels_light_walls[i].a);
        path_push(&p, panels_light_walls[i].b);
        render_path(layer, &p, (struct render_path_opts) {
            .color = panels_light_walls[i].paint,
            .width = panels_light_walls[i].width,
            .cap = path_cap_square,
            .area = world_proj,
        });
    }

    render_poly(layer, &sc->pillar, (struct render_poly_opts) {
        .color = make_rgba(146, 144, 138, 255), .area = world_proj,
    });
    render_poly(layer, &sc->barrel, (struct render_poly_opts) {
        .color = make_rgba(164, 110, 60, 255), .area = world_proj,
    });
    render_circle(layer, make_pos(28 * s + s / 2, 11 * s + s / 2), 14.0, (struct render_circle_opts) {
        .center = make_rgba(138, 90, 48, 255),
        .stroke = make_rgba(78, 52, 32, 255),
        .stroke_width = 2.0f,
    });
    render_poly(layer, &sc->table, (struct render_poly_opts) {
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

    if (sc->tree_tex) {
        struct rect tree_alb = make_rect(
                panels_light_tree_dst.x * s, panels_light_tree_dst.y * s,
                panels_light_tree_dst.w * s, panels_light_tree_dst.h * s);
        render_tex(layer, sc->tree_tex, tree_alb, (struct render_tex_opts) {0});
    }
}

static void panels_light_paint_targets(struct panels_light_scene *sc)
{
    struct render_proj world_proj = render_proj_rect(
            make_rect(0, 0, panels_light_world_w, panels_light_world_h));

    render_target_begin(sc->albedo, make_rgba(58, 80, 52, 255));
    render_layer l_alb = render_layer_push(2);
    panels_light_paint_ground(l_alb);
    panels_light_paint_props(l_alb + 1, sc, world_proj);
    render_layer_pop();
    render_target_end();

    render_target_begin(sc->roof_mask, rgba_black());
    render_layer l_roof = render_layer_push(1);
    render_rect(l_roof, panels_light_tavern, (struct render_rect_opts) { .fill = rgba_white() });
    render_layer_pop();
    render_target_end();
}

static void panels_light_sync_scene(struct panels_light_scene *sc)
{
    render_light_clear(sc->rl);

    for (size_t i = 0; i < array_len(panels_light_walls); ++i) {
        render_light_wall(sc->rl, (struct render_light_wall) {
            .a = panels_light_walls[i].a,
            .b = panels_light_walls[i].b,
            .height = panels_light_walls[i].height,
            .tint = panels_light_walls[i].tint,
            .opacity = panels_light_walls[i].opacity,
            .bleed = panels_light_walls[i].bleed,
        });
    }

    render_light_obj_poly(sc->rl, &sc->pillar, 3.0f, 1.0f);
    render_light_obj_poly(sc->rl, &sc->barrel, 1.1f, 1.0f);
    render_light_obj_poly(sc->rl, &sc->table, 0.7f, 1.0f);
    if (sc->tree_tex) {
        render_light_obj_tex(sc->rl, sc->tree_tex, render_proj_rect(panels_light_tree_dst),
                (struct render_tex_opts) {0}, 2.6f, 0.85f);
    }

    render_light_add(sc->rl, (struct render_light_src) {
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
    render_light_add(sc->rl, (struct render_light_src) {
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
