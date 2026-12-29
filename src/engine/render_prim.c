/* render_prim.c
   Remi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// primitives
// -----------------------------------------------------------------------------

// Shape discriminant stored in gpu_quad.meta[2] (v_meta.z).
// Must stay in sync with quad.vert and quad_prim.frag:
//   - 0 (render_quad_tex): unpadded textured/font quad (separate fragment shader).
//   - 1..6: SDF vector primitives sharing quad_prim.frag (expanded by +1 px AA
//           padding on all sides by quad.vert).
enum render_quad_kind : uint32_t
{
    render_quad_tex = 0,
    render_quad_rect = 1,
    render_quad_line = 2,
    render_quad_circle = 3,
    render_quad_ellipse = 4,
    render_quad_checker = 5,
    render_quad_grid = 6,
    render_quad_masked = 7,
};

static inline float render_stroke_px(struct rgba stroke, float width, double scale)
{
    return stroke.a > 0 ? f32_pos_or(width * (float) scale, 0.0f) : 0.0f;
}

static inline void render_dash_px(
        struct render_dash dash, double scale, float out[3])
{
    out[0] = out[1] = out[2] = 0.0f;
    float len = f32_pos_or((float) ((double) dash.len * scale), 0.0f);
    float gap = f32_pos_or((float) ((double) dash.gap * scale), 0.0f);
    float period = len + gap;
    if (!(len > 0.0f && gap > 0.0f) || !isfinite(period) || !(2.0f * period < INFINITY) || period <= 1e-4f)
        return;

    double raw_phase = isfinite(dash.phase) ? ((double) dash.phase * scale) : 0.0;
    double ph = isfinite(raw_phase) ? fmod(raw_phase, (double) period) : 0.0;
    if (ph < 0.0) ph += (double) period;
    out[0] = len;
    out[1] = gap;
    out[2] = (float) ph;
}

static inline bool render_radii_equal(double a, double b)
{
    return fabs(a - b) <= 1e-6 * fmax(a, b);
}

struct render_rect_box
{
    bool ok;
    float cx, cy, hw, hh, r, stroke_px;
    double scale;
};

static struct render_rect_box render_rect_box_init(
        struct rect dst, struct render_proj area, float radius,
        struct rgba stroke, float stroke_width)
{
    if (dst.w <= 0 || dst.h <= 0) return (struct render_rect_box) {0};

    struct render_xform xf = {0};
    if (!render_xform_init(area, &xf)) return (struct render_rect_box) {0};

    // Subtract projection origin in double to preserve precision at large world
    // coordinates, then convert to center + half-extents in physical pixels.
    struct bbox box = render_xform_rect(&xf, dst);
    struct pt center = bbox_center(box);
    struct pt half = bbox_half(box);
    float cx = (float) center.x, cy = (float) center.y;
    float hw = (float) half.x, hh = (float) half.y;
    if (!f64_all_finite(cx, cy) || !f32_is_pos(hw) || !f32_is_pos(hh))
        return (struct render_rect_box) {0};

    // Clamp corner radius to half the shortest side so sd_round_box never inverts.
    float r = f32_pos_or(radius * (float) xf.s, 0.0f);
    return (struct render_rect_box) {
        .ok = true,
        .cx = cx, .cy = cy, .hw = hw, .hh = hh,
        .r = locus_min(r, locus_min(hw, hh)),
        .stroke_px = render_stroke_px(stroke, stroke_width, xf.s),
        .scale = xf.s,
    };
}

// Projects an axis-aligned or rotated rectangle (optional rounded corners and
// inset border) into pass-relative physical pixels and packs a single SDF quad.
void render_rect(render_layer layer, struct rect dst, struct render_rect_opts opts)
{
    struct render_rect_box b = render_rect_box_init(
            dst, opts.area, opts.radius, opts.stroke, opts.stroke_width);
    if (!b.ok) return;

    float cos_a = 1.0f, sin_a = 0.0f;
    render_angle(opts.angle, &cos_a, &sin_a);
    float dash[3] = {0};
    render_dash_px(opts.dash, b.scale, dash);

    // Packing for quad_prim.frag (quad_kind_rect):
    //   rect = (cx, cy, half_w, half_h)
    //   aux0 = (corner_radius_px, inset_stroke_px, dash_len, dash_gap)
    //   aux1 = (cos_a, sin_a, dash_phase, 0)
    //   meta = (fill_rgba, stroke_rgba, render_quad_rect, 0)
    struct gpu_quad q = {
        .rect = { b.cx, b.cy, b.hw, b.hh },
        .aux0 = { b.r, b.stroke_px, dash[0], dash[1] },
        .aux1 = { cos_a, sin_a, dash[2], 0.0f },
        .meta = { rgba_pack(opts.fill), rgba_pack(opts.stroke), render_quad_rect, 0u },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

// Emits a single-quad SDF transparency checkerboard with optional rounded
// corners and inset border (zero scissor batch breaks).
void render_checker(render_layer layer, struct rect dst, struct render_checker_opts opts)
{
    struct render_rect_box b = render_rect_box_init(
            dst, opts.area, opts.radius, opts.stroke, opts.stroke_width);
    if (!b.ok) return;

    float cell_px = f32_pos_or((float) ((double) f32_pos_or(opts.cell, 8.0f) * b.scale), 1.0f);

    // Packing for quad_prim.frag (quad_kind_checker):
    //   rect = (cx, cy, half_w, half_h)
    //   aux0 = (corner_radius_px, inset_stroke_px, cell_px, 0)
    //   aux1 = (1, 0, 0, 0)
    //   meta = (a_rgba, b_rgba, render_quad_checker, stroke_rgba)
    struct gpu_quad q = {
        .rect = { b.cx, b.cy, b.hw, b.hh },
        .aux0 = { b.r, b.stroke_px, cell_px, 0.0f },
        .aux1 = { 1.0f, 0.0f, 0.0f, 0.0f },
        .meta = {
            rgba_pack(opts.a), rgba_pack(opts.b),
            render_quad_checker, b.stroke_px > 0.0f ? rgba_pack(opts.stroke) : 0u,
        },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

// Emits a single-quad analytic SDF square grid (solid, dashed, dots, crosshair).
// Reduces origin relative to quad center modulo step in double precision so
// arbitrarily large world coordinates never drift in float32.
void render_grid(render_layer layer, struct rect dst, struct render_grid_opts opts)
{
    if (dst.w <= 0 || dst.h <= 0 || opts.color.a == 0) return;
    if (!pt_finite(opts.origin) || !f64_is_pos(opts.step)) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    double step_px = opts.step * xf.s;
    if (!f32_is_pos((float) step_px) || step_px < 1.0) return;

    struct bbox box = render_xform_rect(&xf, dst);
    struct pt center = bbox_center(box);
    struct pt half = bbox_half(box);
    struct pt orig = render_xform_pt(&xf, opts.origin);
    float cx = (float) center.x, cy = (float) center.y;
    float hw = (float) half.x, hh = (float) half.y;
    if (!pt_finite(center) || !pt_finite(orig)) return;
    if (!f64_all_finite(cx, cy) || !f32_is_pos(hw) || !f32_is_pos(hh)) return;

    double ox = fmod(fmod(orig.x, step_px) - fmod(center.x, step_px), step_px);
    double oy = fmod(fmod(orig.y, step_px) - fmod(center.y, step_px), step_px);
    if (!f64_all_finite(ox, oy)) return;
    if (ox < 0.0) ox += step_px;
    if (oy < 0.0) oy += step_px;

    float width_px = f32_pos_or(f32_pos_or(opts.width, 1.0f) * (float) xf.s, 0.0f);
    if (width_px == 0.0f) return;

    float mark = 0.0f;
    if (opts.style == render_grid_dashed) {
        mark = (isfinite(opts.mark) && opts.mark > 0.0f && opts.mark < 1.0f)
            ? opts.mark : 0.6f;
    }
    else if (opts.style == render_grid_crosshair) {
        float arm = f32_pos_or(opts.mark, 2.0f);
        mark = locus_bound(arm * (float) xf.s, 0.5f, (float) (0.5 * step_px));
    }

    // Packing for quad_prim.frag (quad_kind_grid):
    //   rect = (cx, cy, half_w, half_h)
    //   aux0 = (origin_rel_x, origin_rel_y, step_px, half_w_px)
    //   aux1 = (1, 0, mark_px_or_duty, 0)
    //   meta = (color_rgba, 0, render_quad_grid, style)
    struct gpu_quad q = {
        .rect = { cx, cy, hw, hh },
        .aux0 = { (float) ox, (float) oy, (float) step_px, width_px * 0.5f },
        .aux1 = { 1.0f, 0.0f, mark, 0.0f },
        .meta = { rgba_pack(opts.color), 0u, render_quad_grid, (uint32_t) opts.style },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

// Emits a variable-width line segment with optional endpoint gradient and cap.
// Encoded as a horizontal box in local space rotated onto A -> B by quad.vert
// using (cos_a, sin_a) = normalize(B - A), so quad_prim.frag always evaluates a
// simple axis-aligned segment along X in [-half_len, +half_len].
void render_line(render_layer layer, struct line line, struct render_line_opts opts)
{
    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    struct pt a = render_xform_pos(&xf, line.a);
    struct pt b = render_xform_pos(&xf, line.b);
    if (!pt_finite(a) || !pt_finite(b)) return;

    struct pt d = pt_sub(b, a);
    double len = pt_len(d);
    // Zero-length butt-capped segments have zero area; round/square still draw a dot.
    if (!isfinite(len) || (len == 0.0 && opts.cap == render_cap_butt)) return;

    float width_px = f32_pos_or(f32_pos_or(opts.width, 1.0f) * (float) xf.s, 0.0f);
    if (width_px == 0.0f) return;

    float half_w = width_px * 0.5f;
    float half_len = (float) (len * 0.5);
    // Round and square caps extend half_w beyond each endpoint, so enlarge the
    // quad's X half-extent while keeping exact half_len in aux0.x for the SDF.
    float extent_x = half_len + (opts.cap == render_cap_butt ? 0.0f : half_w);
    struct pt dir = len > 0.0 ? pt_norm(d) : make_pt(1.0, 0.0);
    struct pt mid = pt_mid(a, b);
    float mx = (float) mid.x, my = (float) mid.y;
    if (!f64_all_finite(mx, my, half_len, extent_x)) return;
    struct rgba b_fg = rgba_is_nil(opts.b_fg) ? opts.a_fg : opts.b_fg;
    float dash[3] = {0};
    render_dash_px(opts.dash, xf.s, dash);

    // Packing for quad_prim.frag (quad_kind_line):
    //   rect = (mid_x, mid_y, extent_x, half_w)
    //   aux0 = (half_len, half_w, dash_len, dash_gap)
    //   aux1 = (cos_a, sin_a, dash_phase, 0)
    //   meta = (a_fg, b_fg, render_quad_line, enum render_cap)
    struct gpu_quad q = {
        .rect = { mx, my, extent_x, half_w },
        .aux0 = { half_len, half_w, dash[0], dash[1] },
        .aux1 = { (float) dir.x, (float) dir.y, dash[2], 0.0f },
        .meta = {
            rgba_pack(opts.a_fg), rgba_pack(b_fg),
            render_quad_line, (uint32_t) opts.cap,
        },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

// Emits a single-quad SDF circle, hollow ring (inner_radius > 0), spotlight cone
// (spread in (0, pi)), optional dashed stroke/ring, and/or inset stroke.
static void render_push_circle(
        render_layer layer,
        struct pt center,
        double radius,
        double inner_radius,
        struct render_circle_opts opts)
{
    if (!pt_finite(center) || !f64_is_pos(radius)) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    struct pt c = render_xform_pt(&xf, center);
    float outer_r = (float) (radius * xf.s);
    if (!pt_finite(c) || !f32_is_pos(outer_r)) return;

    float inner_r = f64_is_pos(inner_radius)
        ? locus_min(f32_pos_or((float) (inner_radius * xf.s), 0.0f), outer_r)
        : 0.0f;
    // Spread >= pi covers the full circle; normalize to 0 to skip cone wedge math.
    float spread = (opts.spread > 0.0f && opts.spread < f32_pi) ? opts.spread : 0.0f;

    float cos_a = 1.0f, sin_a = 0.0f;
    render_angle(opts.angle, &cos_a, &sin_a);

    struct rgba edge = rgba_is_nil(opts.edge) ? opts.center : opts.edge;
    float stroke_px = render_stroke_px(opts.stroke, opts.stroke_width, xf.s);
    bool has_stroke = stroke_px > 0.0f;
    float dash[3] = {0};
    render_dash_px(opts.dash, xf.s, dash);

    // Packing for quad_prim.frag (quad_kind_circle):
    //   rect = (cx, cy, outer_r, outer_r)
    //   aux0 = (inner_r, stroke_px, spread_rad, dash_len)
    //   aux1 = (cos_a, sin_a, dash_gap, dash_phase)
    //   meta = (center_rgba, edge_rgba, render_quad_circle, stroke_rgba)
    // Keeping stroke in meta[3] lets fill/gradient + dashed/solid stroke composite
    // in one quad without double-blending AA edges or breaking render_blend_copy.
    struct gpu_quad q = {
        .rect = { (float) c.x, (float) c.y, outer_r, outer_r },
        .aux0 = { inner_r, stroke_px, spread, dash[0] },
        .aux1 = { cos_a, sin_a, dash[1], dash[2] },
        .meta = {
            rgba_pack(opts.center),
            rgba_pack(edge),
            render_quad_circle,
            has_stroke ? rgba_pack(opts.stroke) : 0u,
        },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

void render_circle(
        render_layer layer, struct pos center, double radius, struct render_circle_opts opts)
{
    render_push_circle(
            layer, make_pt((double) center.x, (double) center.y),
            radius, (double) opts.inner_radius, opts);
}

// Emits an analytic SDF ellipse (or delegates to the circle fast-path when
// rx == ry and any inner cutout is also circular). Canonicalizes ry > rx on CPU
// via +pi/2 rotation so quad_prim.frag always receives outer rx >= ry.
// See algos/ellipses.html (1. Hybrid Strategy & 2. Eberly's Safeguarded tau-Root).
void render_ellipse(
        render_layer layer, struct pt center, double rx, double ry, struct render_ellipse_opts opts)
{
    if (!pt_finite(center) || !f64_is_pos(rx) || !f64_is_pos(ry)) return;

    bool has_inner = f64_is_pos(opts.inner_rx) && f64_is_pos(opts.inner_ry);
    if (render_radii_equal(rx, ry) &&
        (!has_inner || render_radii_equal(opts.inner_rx, opts.inner_ry)))
    {
        render_push_circle(layer, center, 0.5 * (rx + ry),
                has_inner ? 0.5 * (opts.inner_rx + opts.inner_ry) : 0.0,
                (struct render_circle_opts) {
                    .center = opts.fill, .edge = opts.edge,
                    .stroke = opts.stroke, .stroke_width = opts.stroke_width,
                    .angle = opts.angle, .blend = opts.blend, .area = opts.area,
                });
        return;
    }

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    struct pt c = render_xform_pt(&xf, center);
    float frx = (float) (rx * xf.s);
    float fry = (float) (ry * xf.s);
    if (!pt_finite(c) || !f32_is_pos(frx) || !f32_is_pos(fry)) return;

    float irx = has_inner ? f32_pos_or((float) (opts.inner_rx * xf.s), 0.0f) : 0.0f;
    float iry = has_inner ? f32_pos_or((float) (opts.inner_ry * xf.s), 0.0f) : 0.0f;
    if (irx == 0.0f || iry == 0.0f) irx = iry = 0.0f;

    float cos_a = 1.0f, sin_a = 0.0f;
    render_angle(opts.angle, &cos_a, &sin_a);

    // Canonicalize ry > rx by swapping semi-axes and adding +pi/2 rotation:
    // (cos(a + pi/2), sin(a + pi/2)) = (-sin(a), cos(a)).
    if (fry > frx) {
        frx = locus_xchg(&fry, frx);
        irx = locus_xchg(&iry, irx);
        struct pt rot = pt_perp_right(make_pt((double) cos_a, (double) sin_a));
        cos_a = (float) rot.x;
        sin_a = (float) rot.y;
    }

    struct rgba edge = rgba_is_nil(opts.edge) ? opts.fill : opts.edge;
    float stroke_px = render_stroke_px(opts.stroke, opts.stroke_width, xf.s);

    // Packing for quad_prim.frag (quad_kind_ellipse):
    //   rect = (cx, cy, rx, ry), aux0 = (inner_rx, inner_ry, stroke_px, 0)
    //   aux1 = (cos_a, sin_a, 0, 0), meta = (fill, edge, kind, stroke)
    struct gpu_quad q = {
        .rect = { (float) c.x, (float) c.y, frx, fry },
        .aux0 = { irx, iry, stroke_px, 0.0f },
        .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
        .meta = { rgba_pack(opts.fill), rgba_pack(edge), render_quad_ellipse,
                  stroke_px > 0.0f ? rgba_pack(opts.stroke) : 0u },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

static inline uint8_t render_pack_unorm8(float v)
{
    float c = isnan(v) ? 0.0f : locus_bound(v, 0.0f, 1.0f);
    return (uint8_t) lroundf(c * 255.0f);
}

// Emits an unpadded textured quad (stamps, sprites, or resolved FBOs) with
// optional tint, Dungeondraft red-channel recolor, UV sub-rect, X/Y flip, and
// rotation around center or pivot.
void render_tex(render_layer layer, uint32_t tex, struct rect dst, struct render_tex_opts opts)
{
    assert(tex);
    if (dst.w <= 0 || dst.h <= 0) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    struct bbox box = render_xform_rect(&xf, dst);
    struct pt center = bbox_center(box);
    struct pt half = bbox_half(box);

    float cos_a = 1.0f, sin_a = 0.0f;
    bool has_angle = render_angle(opts.angle, &cos_a, &sin_a);
    if (opts.has_pivot && has_angle) {
        // quad.vert always rotates around (cx, cy); orbit the quad center around
        // the caller's pivot on CPU so vertex rotation produces exact pivot rotation.
        struct pt pivot = render_xform_pos(&xf, opts.pivot);
        center = pt_rot_around(center, pivot, (double) cos_a, (double) sin_a);
    }

    struct rgba tint = rgba_is_nil(opts.tint) ? rgba_white() : opts.tint;
    struct uv uv = uv_is_nil(opts.uv) ? uv_top_down() : opts.uv;
    if (!f64_all_finite(uv.u0, uv.v0, uv.u1, uv.v1)) return;

    // Flipping swaps UV endpoints on CPU so quad_tex.frag needs zero branch logic.
    if (opts.flip_x) uv.u0 = locus_xchg(&uv.u1, uv.u0);
    if (opts.flip_y) uv.v0 = locus_xchg(&uv.v1, uv.v0);

    bool recolor_active = !opts.alpha_mask && opts.recolor.color.a > 0;
    uint32_t flags = opts.alpha_mask ? 1u : 0u;
    if (recolor_active) {
        float min_red = opts.recolor.has_override ? opts.recolor.min_redness : 0.10f;
        float red_tol = opts.recolor.has_override ? opts.recolor.red_tolerance : 0.04f;
        float min_sat = opts.recolor.has_override ? opts.recolor.min_saturation : 0.00f;
        flags |= 2u
            | ((uint32_t) render_pack_unorm8(min_red) << 8)
            | ((uint32_t) render_pack_unorm8(red_tol) << 16)
            | ((uint32_t) render_pack_unorm8(min_sat) << 24);
    }

    // Packing for quad_tex.frag (render_quad_tex == 0 -> unpadded in quad.vert):
    //   rect = (cx, cy, half_w, half_h)
    //   aux0 = (u0, v0, u1, v1)
    //   aux1 = (cos_a, sin_a, 0, 0)
    //   meta = (tint_rgba, recolor_rgba, render_quad_tex, tex_flags)
    struct gpu_quad q = {
        .rect = { (float) center.x, (float) center.y, (float) half.x, (float) half.y },
        .aux0 = { uv.u0, uv.v0, uv.u1, uv.v1 },
        .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
        .meta = {
            rgba_pack(tint),
            recolor_active ? rgba_pack(opts.recolor.color) : 0u,
            render_quad_tex,
            flags,
        },
    };
    render_push_quad(layer, render_cmd_quad_tex, opts.blend, (GLuint) tex, &q);
}

// Emits an unpadded masked quad compositing an optional floor texture (with
// affine UV basis) and tint through a GL_R8 mask atlas sub-rectangle.
void render_masked(
        render_layer layer, uint32_t tex, struct rect dst, struct render_masked_opts opts)
{
    if (!opts.mask_tex || dst.w <= 0 || dst.h <= 0 ||
        opts.mask_rect.w <= 0 || opts.mask_rect.h <= 0 ||
        opts.mask_rect.x < 0 || opts.mask_rect.y < 0)
    {
        return;
    }
    if (opts.mask_rect.x > UINT16_MAX || opts.mask_rect.y > UINT16_MAX) return;
    if (!pt_finite(opts.uv_center) || !pt_finite(opts.uv_half_dx) || !pt_finite(opts.uv_half_dy))
        return;

    // Guard worst-case corner UV sums and dFdx/dFdy finite differences in float32.
    double max_u = fabs(opts.uv_center.x) + fabs(opts.uv_half_dx.x) + fabs(opts.uv_half_dy.x);
    double max_v = fabs(opts.uv_center.y) + fabs(opts.uv_half_dx.y) + fabs(opts.uv_half_dy.y);
    if (!isfinite((float) (2.0 * max_u)) || !isfinite((float) (2.0 * max_v))) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    struct bbox box = render_xform_rect(&xf, dst);
    struct pt center = bbox_center(box);
    struct pt half = bbox_half(box);
    float cx = (float) center.x, cy = (float) center.y;
    float hw = (float) half.x, hh = (float) half.y;
    if (!f64_all_finite(cx, cy) || !f32_is_pos(hw) || !f32_is_pos(hh)) return;
    if (!isfinite((float) (fabs(center.x) + half.x)) ||
        !isfinite((float) (fabs(center.y) + half.y)))
        return;

    struct rgba tint = rgba_is_nil(opts.tint) ? rgba_white() : opts.tint;
    uint32_t mask_org = ((uint32_t) opts.mask_rect.x & 0xFFFFu)
        | (((uint32_t) opts.mask_rect.y & 0xFFFFu) << 16u);
    uint32_t flags = (tex ? 1u : 0u) | (opts.alpha_mask ? 2u : 0u);

    // Packing for brush_mask.vert / brush_mask.frag (render_quad_masked):
    //   rect = (cx, cy, half_w, half_h)
    //   aux0 = (uv_center.x, uv_center.y, uv_half_dx.x, uv_half_dx.y)
    //   aux1 = (uv_half_dy.x, uv_half_dy.y, mask_w_px, mask_h_px)
    //   meta = (tint_rgba, mask_x | (mask_y << 16), render_quad_masked, flags)
    struct gpu_quad q = {
        .rect = { cx, cy, hw, hh },
        .aux0 = {
            (float) opts.uv_center.x, (float) opts.uv_center.y,
            (float) opts.uv_half_dx.x, (float) opts.uv_half_dx.y,
        },
        .aux1 = {
            (float) opts.uv_half_dy.x, (float) opts.uv_half_dy.y,
            (float) opts.mask_rect.w, (float) opts.mask_rect.h,
        },
        .meta = { rgba_pack(tint), mask_org, render_quad_masked, flags },
    };
    render_push_quad_ex(
            layer, render_cmd_quad_masked, opts.blend, (GLuint) tex, (GLuint) opts.mask_tex, &q);
}

// Emits a DPI-scaled UI icon centered with preserved square aspect ratio inside
// dst. Cleanly no-ops on icon_nil, invalid style, or when no GL context is active.
void render_icon(
        render_layer layer, enum icon_id id, struct rect dst, struct render_icon_opts opts)
{
    if (!icon_valid(id) || !icon_style_valid(opts.style) || !icons.tex) return;
    if (dst.w <= 0 || dst.h <= 0) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    unit side = locus_min(dst.w, dst.h);
    unit fit_x = 0, fit_y = 0;
    if (ckd_add(&fit_x, dst.x, (dst.w - side) / 2) ||
        ckd_add(&fit_y, dst.y, (dst.h - side) / 2))
    {
        return;
    }

    struct rect fit = make_rect(fit_x, fit_y, side, side);
    struct icon_sprite sp = icons_sprite(id, opts.style, icons_bucket_idx_d(side, xf.sx, xf.sy));

    render_tex(layer, sp.tex, fit, (struct render_tex_opts) {
        .tint = opts.tint,
        .uv = sp.uv,
        .angle = opts.angle,
        .flip_x = opts.flip_x,
        .flip_y = opts.flip_y,
        .blend = opts.blend,
        .area = opts.area,
    });
}
