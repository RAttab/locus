/* render_text.c
   Remi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// text
// -----------------------------------------------------------------------------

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

    struct rect clip = {0};
    if (render_clip_active(&clip) && (clip.w <= 0 || clip.h <= 0)) return;

    // Convert halo_width (projection draw units) into SDF texel distance, then into
    // normalized [0, 0.45] shader units (FreeType maps [-spread, +spread] onto
    // [0.0, 1.0], so 2 * font_sdf_spread texels = 1.0 normalized distance).
    float sdf_mode = spec.mode == font_mode_sdf ? 1.0f : 0.0f;
    float halo_w = f32_pos_or(opts.halo_width, 0.0f);
    float halo_dist = 0.0f;
    if (spec.mode == font_mode_sdf && !rgba_is_nil(opts.halo) && halo_w > 0.0f) {
        float sdf_halo_px = halo_w
            * ((float) font_sdf_px / (float) locus_max(spec.px, (uint16_t) 1));
        halo_dist = f32_finite_or(
                locus_bound(sdf_halo_px / (2.0f * font_sdf_spread), 0.0f, 0.45f), 0.0f);
    }

    float cos_a = 1.0f, sin_a = 0.0f;
    bool has_angle = render_angle(opts.angle, &cos_a, &sin_a);
    double origin_px_x = ((double) pos.x - xf.proj.x) * xf.sx;
    double origin_px_y = ((double) pos.y - xf.proj.y) * xf.sy;

    uint32_t fg_packed = rgba_pack(opts.fg);
    uint32_t halo_packed = rgba_pack(opts.halo);
    GLuint atlas_tex = fonts_tex();

    struct engine_scale scale = fonts_scale();
    double sdf_scale = spec.mode == font_mode_sdf
        ? ((double) spec.px / (double) font_sdf_px)
        : 1.0;

    // pos.y is the top of the text box; shift down by ascent to get the glyph
    // baseline (screen Y grows downward, while FreeType bearing_y grows upward).
    struct font_pen pen = font_pen_init(spec);
    const char *it = text.str;
    const char *end = text.str + text.len;

    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        if (cp == '\n') {
            font_pen_newline(&pen);
            continue;
        }
        if (str_is_ctrl(cp)) continue;

        double adv = 0.0;
        const struct font_glyph *g = font_pen_step(&pen, cp, &adv);
        if (!g) continue;

        double draw_x = (double) pos.x + pen.x;
        double baseline_y = (double) pos.y + (double) pen.y + (double) pen.metrics.ascent;
        pen.x += adv;
        if (!g->bmp.w || !g->bmp.h) continue;

        double gx0 = 0.0, gy0 = 0.0, gx1 = 0.0, gy1 = 0.0;
        if (spec.mode == font_mode_raster) {
            // Snap pen & baseline to physical framebuffer pixels when unrotated
            // so hinted UI glyphs align 1:1 with physical texels across DPIs.
            double base_x = has_angle
                ? draw_x
                : round(draw_x * (double) scale.x) / (double) scale.x;
            double base_y = has_angle
                ? baseline_y
                : round(baseline_y * (double) scale.y) / (double) scale.y;
            gx0 = base_x + ((double) g->bearing.x / (double) scale.x);
            gy0 = base_y - ((double) g->bearing.y / (double) scale.y);
            gx1 = gx0 + ((double) g->bmp.w / (double) scale.x);
            gy1 = gy0 + ((double) g->bmp.h / (double) scale.y);
        }
        else {
            gx0 = draw_x + ((double) g->bearing.x * sdf_scale);
            gy0 = baseline_y - ((double) g->bearing.y * sdf_scale);
            gx1 = gx0 + ((double) g->bmp.w * sdf_scale);
            gy1 = gy0 + ((double) g->bmp.h * sdf_scale);
        }

        double px0 = (gx0 - xf.proj.x) * xf.sx;
        double py0 = (gy0 - xf.proj.y) * xf.sy;
        double hw = (gx1 - gx0) * xf.sx * 0.5;
        double hh = (gy1 - gy0) * xf.sy * 0.5;
        if (hw <= 0.0 || hh <= 0.0) continue;

        double cx = px0 + hw;
        double cy = py0 + hh;
        if (has_angle) {
            double dx = cx - origin_px_x;
            double dy = cy - origin_px_y;
            cx = origin_px_x + dx * (double) cos_a - dy * (double) sin_a;
            cy = origin_px_y + dx * (double) sin_a + dy * (double) cos_a;
        }

        struct gpu_quad q = {
            .rect = { (float) cx, (float) cy, (float) hw, (float) hh },
            .aux0 = { g->uv.u0, g->uv.v0, g->uv.u1, g->uv.v1 },
            .aux1 = { cos_a, sin_a, sdf_mode, halo_dist },
            .meta = { fg_packed, halo_packed, 0u, 0u },
        };
        render_push_quad(layer, render_cmd_quad_font, opts.blend, atlas_tex, &q);
    }
}
