/* render_text.c
   Remi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// text
// -----------------------------------------------------------------------------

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
        const struct render_xform *xf,
        enum font_mode mode,
        struct engine_scale scale,
        double sdf_scale,
        bool has_angle,
        double draw_x,
        double baseline_y,
        const struct font_glyph *g)
{
    double gx_scale = sdf_scale;
    double gy_scale = sdf_scale;
    if (mode == font_mode_raster) {
        gx_scale = 1.0 / (double) scale.x;
        gy_scale = 1.0 / (double) scale.y;
        // Snap pen & baseline to physical framebuffer pixels when unrotated
        // so hinted UI glyphs align 1:1 with physical texels across DPIs.
        if (!has_angle) {
            draw_x = round(draw_x * (double) scale.x) / (double) scale.x;
            baseline_y = round(baseline_y * (double) scale.y) / (double) scale.y;
        }
    }

    double gx0 = draw_x + ((double) g->bearing.x * gx_scale);
    double gy0 = baseline_y - ((double) g->bearing.y * gy_scale);
    return render_xform_box(xf, make_bbox(
            gx0, gy0,
            gx0 + ((double) g->bmp.w * gx_scale),
            gy0 + ((double) g->bmp.h * gy_scale)));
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

    float sdf_mode = spec.mode == font_mode_sdf ? 1.0f : 0.0f;
    float halo_dist = render_text_halo_dist(spec, opts.halo, opts.halo_width);
    float cos_a = 1.0f, sin_a = 0.0f;
    bool has_angle = render_angle(opts.angle, &cos_a, &sin_a);
    struct pt origin = render_xform_pos(&xf, pos);

    uint32_t fg_packed = rgba_pack(opts.fg), halo_packed = rgba_pack(opts.halo);
    GLuint atlas_tex = fonts_tex();
    struct engine_scale scale = fonts_scale();
    double sdf_scale = spec.mode == font_mode_sdf ? (double) spec.px / font_sdf_px : 1.0;

    // pos.y is the top of the text box; shift down by ascent to get the glyph
    // baseline (screen Y grows downward, while FreeType bearing_y grows upward).
    struct font_pen pen = font_pen_init(spec);
    const char *it = text.str, *end = text.str + text.len;

    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        if (cp == '\n') { font_pen_newline(&pen); continue; }
        if (str_is_ctrl(cp)) continue;

        double adv = 0.0;
        const struct font_glyph *g = font_pen_step(&pen, cp, &adv);
        if (!g) continue;

        double draw_x = (double) pos.x + pen.x;
        double baseline_y = (double) pos.y + (double) pen.y + (double) pen.metrics.ascent;
        pen.x += adv;
        if (!g->bmp.w || !g->bmp.h) continue;

        struct bbox box = render_text_glyph_box(
                &xf, spec.mode, scale, sdf_scale, has_angle, draw_x, baseline_y, g);
        if (bbox_empty(box)) continue;

        struct pt half = bbox_half(box), center = bbox_center(box);
        if (has_angle) center = pt_rot_around(center, origin, (double) cos_a, (double) sin_a);

        struct gpu_quad q = {
            .rect = { (float) center.x, (float) center.y, (float) half.x, (float) half.y },
            .aux0 = { g->uv.u0, g->uv.v0, g->uv.u1, g->uv.v1 },
            .aux1 = { cos_a, sin_a, sdf_mode, halo_dist },
            .meta = { fg_packed, halo_packed, 0u, 0u },
        };
        render_push_quad(layer, render_cmd_quad_font, opts.blend, atlas_tex, &q);
    }
}
