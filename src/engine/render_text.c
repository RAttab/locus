/* render_text.c
   Remi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// text
// -----------------------------------------------------------------------------

struct render_text_ctx
{
    render_layer layer;
    struct font_spec spec;
    const struct render_xform *xf;
    struct engine_scale scale;
    struct
    {
        double scale;
        float mode;
    } sdf;
    struct
    {
        float dist;
        uint32_t packed;
    } halo;
    uint32_t fg_packed;
    double base_x;
    double base_y;
    struct pt origin;
    float cos_a, sin_a;
    bool has_angle;
    GLuint atlas_tex;
    enum render_blend blend;
};

// Convert halo_width (projection draw units) into SDF texel distance, then into
// normalized [0, 0.45] shader units (FreeType maps [-spread, +spread] onto
// [0.0, 1.0], so 2 * font_sdf_spread texels = 1.0 normalized distance).
static float render_text_halo_dist(struct font_spec spec, struct rgba halo, float halo_width)
{
    float halo_w = f32_pos_or(halo_width, 0.0f);
    if (spec.mode != font_mode_sdf || rgba_is_nil(halo) || halo_w <= 0.0f)
        return 0.0f;

    float sdf_halo_px = halo_w
        * ((float) font_sdf_px / (float) locus_max(spec.px, (uint16_t) 1));
    return f32_finite_or(
            locus_bound(sdf_halo_px / (2.0f * font_sdf_spread), 0.0f, 0.45f), 0.0f);
}

static struct bbox render_text_glyph_box(
        const struct render_text_ctx *ctx,
        double draw_x,
        double baseline_y,
        const struct font_glyph *g)
{
    double gx_scale = ctx->sdf.scale;
    double gy_scale = ctx->sdf.scale;
    if (ctx->spec.mode == font_mode_raster) {
        gx_scale = 1.0 / (double) ctx->scale.x;
        gy_scale = 1.0 / (double) ctx->scale.y;
        // Snap pen & baseline to physical framebuffer pixels when unrotated
        // so hinted UI glyphs align 1:1 with physical texels across DPIs.
        if (!ctx->has_angle) {
            draw_x = round(draw_x * (double) ctx->scale.x) / (double) ctx->scale.x;
            baseline_y = round(baseline_y * (double) ctx->scale.y) / (double) ctx->scale.y;
        }
    }

    double gx0 = draw_x + ((double) g->bearing.x * gx_scale);
    double gy0 = baseline_y - ((double) g->bearing.y * gy_scale);
    return render_xform_box(ctx->xf, make_bbox(
            gx0, gy0,
            gx0 + ((double) g->bmp.w * gx_scale),
            gy0 + ((double) g->bmp.h * gy_scale)));
}

static void render_text_emit_line(
        const struct render_text_ctx *ctx, struct font_pen *pen, struct str line)
{
    const char *it = line.str;
    const char *end = line.str + line.len;
    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        if (str_is_ctrl(cp)) continue;

        double adv = 0.0;
        const struct font_glyph *g = font_pen_step(pen, cp, &adv);
        if (!g) continue;

        double draw_x = ctx->base_x + pen->x;
        double baseline_y = ctx->base_y + (double) pen->y + (double) pen->metrics.ascent;
        pen->x += adv;
        if (!g->bmp.w || !g->bmp.h) continue;

        struct bbox box = render_text_glyph_box(ctx, draw_x, baseline_y, g);
        if (bbox_empty(box)) continue;

        struct pt half = bbox_half(box), center = bbox_center(box);
        if (ctx->has_angle)
            center = pt_rot_around(center, ctx->origin, (double) ctx->cos_a, (double) ctx->sin_a);

        struct gpu_quad q = {
            .rect = { (float) center.x, (float) center.y, (float) half.x, (float) half.y },
            .aux0 = { g->uv.u0, g->uv.v0, g->uv.u1, g->uv.v1 },
            .aux1 = { ctx->cos_a, ctx->sin_a, ctx->sdf.mode, ctx->halo.dist },
            .meta = { ctx->fg_packed, ctx->halo.packed, 0u, 0u },
        };
        render_push_quad(ctx->layer, render_cmd_quad_font, ctx->blend, ctx->atlas_tex, &q);
    }
}

void render_text(
        render_layer layer,
        struct font_spec spec,
        struct pos pos,
        struct str text,
        struct render_text_opts opts)
{
    if (!text.len) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;
    if (!render_clip_visible(nullptr, nullptr)) return;

    struct font_pen pen = font_pen_init(spec);
    double box_w = 0.0, box_h = 0.0;
    if (opts.align != font_align_left || opts.centered)
        font_box_size(spec, pen.metrics, pen.adv_scale, text, &box_w, &box_h);

    float cos_a = 1.0f, sin_a = 0.0f;
    bool has_angle = render_angle(opts.angle, &cos_a, &sin_a);
    struct render_text_ctx ctx = {
        .layer = layer,
        .spec = spec,
        .xf = &xf,
        .scale = fonts_scale(),
        .sdf = {
            .scale = spec.mode == font_mode_sdf ? (double) spec.px / font_sdf_px : 1.0,
            .mode = spec.mode == font_mode_sdf ? 1.0f : 0.0f,
        },
        .halo = {
            .dist = render_text_halo_dist(spec, opts.halo, opts.halo_width),
            .packed = rgba_pack(opts.halo),
        },
        .base_x = (double) pos.x - (opts.centered ? 0.5 * box_w : 0.0),
        .base_y = (double) pos.y - (opts.centered ? 0.5 * box_h : 0.0),
        .origin = render_xform_pos(&xf, pos),
        .cos_a = cos_a,
        .sin_a = sin_a,
        .has_angle = has_angle,
        .fg_packed = rgba_pack(opts.fg),
        .atlas_tex = fonts_tex(),
        .blend = opts.blend,
    };

    const char *line_start = text.str;
    const char *end = text.str + text.len;
    for (;;) {
        const char *nl = line_start < end
            ? memchr(line_start, '\n', (size_t) (end - line_start))
            : nullptr;
        const char *line_end = nl ? nl : end;
        struct str line = make_str(line_start, (size_t) (line_end - line_start));

        pen.x = (opts.align != font_align_left)
            ? font_align_offset(opts.align, box_w, font_line_width(spec, pen.adv_scale, line))
            : 0.0;
        pen.has_prev = false;
        render_text_emit_line(&ctx, &pen, line);

        if (!nl) break;
        pen.y += pen.metrics.line_h;
        line_start = nl + 1;
    }
}
