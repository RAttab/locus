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
//   - 1..4: SDF vector primitives sharing quad_prim.frag (expanded by +1 px AA
//           padding on all sides by quad.vert).
enum render_quad_kind : uint32_t
{
    render_quad_tex = 0,
    render_quad_rect = 1,
    render_quad_line = 2,
    render_quad_circle = 3,
    render_quad_ellipse = 4,
};

// Projects an axis-aligned or rotated rectangle (optional rounded corners and
// inset border) into pass-relative physical pixels and packs a single SDF quad.
void render_rect(render_layer layer, struct rect dst, struct render_rect_opts opts)
{
    if (dst.w <= 0 || dst.h <= 0) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    // Subtract projection origin in double to preserve precision at large world
    // coordinates, then convert to center + half-extents in physical pixels.
    double x0 = ((double) dst.x - xf.proj.x) * xf.sx;
    double y0 = ((double) dst.y - xf.proj.y) * xf.sy;
    double hw = (double) dst.w * xf.sx * 0.5;
    double hh = (double) dst.h * xf.sy * 0.5;
    double cx = x0 + hw;
    double cy = y0 + hh;

    // Clamp corner radius to half the shortest side so sd_round_box never inverts.
    float r = f32_pos_or(opts.radius * (float) xf.s, 0.0f);
    r = locus_min(r, (float) locus_min(hw, hh));

    float stroke_px = opts.stroke.a > 0
        ? f32_pos_or(opts.stroke_width * (float) xf.s, 0.0f)
        : 0.0f;

    float cos_a = 1.0f, sin_a = 0.0f;
    render_angle(opts.angle, &cos_a, &sin_a);

    // Packing for quad_prim.frag (quad_kind_rect):
    //   rect = (cx, cy, half_w, half_h)
    //   aux0 = (corner_radius_px, inset_stroke_px, 0, 0)
    //   aux1 = (cos_a, sin_a, 0, 0)
    //   meta = (fill_rgba, stroke_rgba, render_quad_rect, 0)
    struct gpu_quad q = {
        .rect = { (float) cx, (float) cy, (float) hw, (float) hh },
        .aux0 = { r, stroke_px, 0.0f, 0.0f },
        .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
        .meta = { rgba_pack(opts.fill), rgba_pack(opts.stroke), render_quad_rect, 0u },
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

    double ax = ((double) line.a.x - xf.proj.x) * xf.sx;
    double ay = ((double) line.a.y - xf.proj.y) * xf.sy;
    double bx = ((double) line.b.x - xf.proj.x) * xf.sx;
    double by = ((double) line.b.y - xf.proj.y) * xf.sy;
    if (!f64_all_finite(ax, ay, bx, by)) return;

    double dx = bx - ax;
    double dy = by - ay;
    double len = hypot(dx, dy);
    // Zero-length butt-capped segments have zero area; round/square still draw a dot.
    if (len == 0.0 && opts.cap == render_cap_butt) return;

    float width_px = f32_pos_or(f32_pos_or(opts.width, 1.0f) * (float) xf.s, 0.0f);
    if (width_px == 0.0f) return;

    float half_w = width_px * 0.5f;
    float half_len = (float) (len * 0.5);
    // Round and square caps extend half_w beyond each endpoint, so enlarge the
    // quad's X half-extent while keeping exact half_len in aux0.x for the SDF.
    float extent_x = half_len + (opts.cap == render_cap_butt ? 0.0f : half_w);
    float cos_a = len > 0.0 ? (float) (dx / len) : 1.0f;
    float sin_a = len > 0.0 ? (float) (dy / len) : 0.0f;
    struct rgba b_fg = rgba_is_nil(opts.b_fg) ? opts.a_fg : opts.b_fg;

    // Packing for quad_prim.frag (quad_kind_line):
    //   rect = (mid_x, mid_y, extent_x, half_w)
    //   aux0 = (half_len, half_w, 0, 0)
    //   aux1 = (cos_a, sin_a, 0, 0)
    //   meta = (a_fg, b_fg, render_quad_line, enum render_cap)
    struct gpu_quad q = {
        .rect = { (float) (0.5 * (ax + bx)), (float) (0.5 * (ay + by)), extent_x, half_w },
        .aux0 = { half_len, half_w, 0.0f, 0.0f },
        .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
        .meta = {
            rgba_pack(opts.a_fg), rgba_pack(b_fg),
            render_quad_line, (uint32_t) opts.cap,
        },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

// Emits a single-quad SDF circle, hollow ring (inner_radius > 0), spotlight cone
// (spread in (0, pi)), radial light falloff (falloff > 0), and/or inset stroke.
static void render_push_circle(
        render_layer layer,
        struct pt2 center,
        double radius,
        double inner_radius,
        struct render_circle_opts opts)
{
    if (!pt2_finite(center) || !f64_is_pos(radius)) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    float cx = (float) ((center.x - xf.proj.x) * xf.sx);
    float cy = (float) ((center.y - xf.proj.y) * xf.sy);
    float outer_r = (float) (radius * xf.s);
    if (!f32_is_pos(outer_r)) return;

    float inner_r = f64_is_pos(inner_radius)
        ? locus_min(f32_pos_or((float) (inner_radius * xf.s), 0.0f), outer_r)
        : 0.0f;
    // Spread >= pi covers the full circle; normalize to 0 to skip cone wedge math.
    float spread = (opts.spread > 0.0f && opts.spread < f32_pi) ? opts.spread : 0.0f;
    float falloff = f32_pos_or(opts.falloff, 0.0f);
    float halo_falloff = f32_pos_or(opts.halo_falloff, 0.0f);
    float core_r = halo_falloff > 0.0f
        ? f32_pos_or(opts.core_radius * (float) xf.s, 0.0f)
        : 0.0f;
    if (core_r >= outer_r) { core_r = 0.0f; halo_falloff = 0.0f; }
    bool has_halo = core_r > 0.0f && halo_falloff > 0.0f;

    float cos_a = 1.0f, sin_a = 0.0f;
    render_angle(opts.angle, &cos_a, &sin_a);

    struct rgba edge = rgba_is_nil(opts.edge) ? opts.center : opts.edge;
    float stroke_px = opts.stroke.a > 0
        ? f32_pos_or(opts.stroke_width * (float) xf.s, 0.0f)
        : 0.0f;
    bool has_stroke = stroke_px > 0.0f;

    // Packing for quad_prim.frag (quad_kind_circle):
    //   rect = (cx, cy, outer_r, outer_r)
    //   aux0 = (inner_r, stroke_px, spread_rad, falloff)
    //   aux1 = (cos_a, sin_a, core_r, halo_falloff)
    //   meta = (center_rgba, edge_rgba, render_quad_circle, stroke_rgba)
    // Keeping stroke in meta[3] lets fill/gradient/falloff + stroke composite in
    // one quad without double-blending AA edges or breaking render_blend_copy.
    struct gpu_quad q = {
        .rect = { cx, cy, outer_r, outer_r },
        .aux0 = { inner_r, stroke_px, spread, falloff },
        .aux1 = { cos_a, sin_a, core_r, halo_falloff },
        .meta = {
            rgba_pack(opts.center),
            rgba_pack((falloff > 0.0f && !has_halo) ? rgba_nil() : edge),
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
            layer, make_pt2((double) center.x, (double) center.y),
            radius, (double) opts.inner_radius, opts);
}

// Emits an analytic SDF ellipse (or delegates to the circle fast-path when
// rx == ry and any inner cutout is also circular). Canonicalizes ry > rx on CPU
// via +pi/2 rotation so quad_prim.frag always receives outer rx >= ry.
// See algos/ellipses.html (1. Hybrid Strategy & 2. Eberly's Safeguarded tau-Root).
void render_ellipse(
        render_layer layer, struct pt2 center, double rx, double ry, struct render_ellipse_opts opts)
{
    if (!pt2_finite(center) || !f64_is_pos(rx) || !f64_is_pos(ry)) return;

    bool has_inner = f64_is_pos(opts.inner_rx) && f64_is_pos(opts.inner_ry);
    bool outer_circle = fabs(rx - ry) <= 1e-6 * fmax(rx, ry);
    bool inner_circle = !has_inner
        || fabs(opts.inner_rx - opts.inner_ry) <= 1e-6 * fmax(opts.inner_rx, opts.inner_ry);
    if (outer_circle && inner_circle) {
        render_push_circle(layer, center, 0.5 * (rx + ry),
                has_inner ? 0.5 * (opts.inner_rx + opts.inner_ry) : 0.0,
                (struct render_circle_opts) {
                    .center = opts.fill,
                    .edge = opts.edge,
                    .stroke = opts.stroke,
                    .stroke_width = opts.stroke_width,
                    .angle = opts.angle,
                    .blend = opts.blend,
                    .area = opts.area,
                });
        return;
    }

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    double cx = (center.x - xf.proj.x) * xf.sx;
    double cy = (center.y - xf.proj.y) * xf.sy;
    float frx = (float) (rx * xf.s);
    float fry = (float) (ry * xf.s);
    if (!f64_all_finite(cx, cy) || !f32_is_pos(frx) || !f32_is_pos(fry)) return;

    float irx = 0.0f, iry = 0.0f;
    if (has_inner) {
        float sirx = (float) (opts.inner_rx * xf.s);
        float siry = (float) (opts.inner_ry * xf.s);
        if (f32_is_pos(sirx) && f32_is_pos(siry)) {
            irx = sirx;
            iry = siry;
        }
    }

    float cos_a = 1.0f, sin_a = 0.0f;
    render_angle(opts.angle, &cos_a, &sin_a);

    // Canonicalize ry > rx by swapping semi-axes and adding +pi/2 rotation:
    // (cos(a + pi/2), sin(a + pi/2)) = (-sin(a), cos(a)).
    if (fry > frx) {
        float tmp = frx;
        frx = fry;
        fry = tmp;

        tmp = irx;
        irx = iry;
        iry = tmp;

        float prev_cos = cos_a;
        cos_a = -sin_a;
        sin_a = prev_cos;
    }

    struct rgba edge = rgba_is_nil(opts.edge) ? opts.fill : opts.edge;
    float stroke_px = opts.stroke.a > 0
        ? f32_pos_or(opts.stroke_width * (float) xf.s, 0.0f)
        : 0.0f;
    bool has_stroke = stroke_px > 0.0f;

    // Packing for quad_prim.frag (quad_kind_ellipse):
    //   rect = (cx, cy, rx, ry)
    //   aux0 = (inner_rx, inner_ry, stroke_px, 0)
    //   aux1 = (cos_a, sin_a, 0, 0)
    //   meta = (fill_rgba, edge_rgba, render_quad_ellipse, stroke_rgba)
    struct gpu_quad q = {
        .rect = { (float) cx, (float) cy, frx, fry },
        .aux0 = { irx, iry, stroke_px, 0.0f },
        .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
        .meta = {
            rgba_pack(opts.fill),
            rgba_pack(edge),
            render_quad_ellipse,
            has_stroke ? rgba_pack(opts.stroke) : 0u,
        },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

// Emits an unpadded textured quad (stamps, sprites, or resolved FBOs) with
// optional tint, UV sub-rect, X/Y flip, and rotation around center or pivot.
void render_tex(render_layer layer, uint32_t tex, struct rect dst, struct render_tex_opts opts)
{
    assert(tex);
    if (dst.w <= 0 || dst.h <= 0) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    double x0 = ((double) dst.x - xf.proj.x) * xf.sx;
    double y0 = ((double) dst.y - xf.proj.y) * xf.sy;
    double hw = (double) dst.w * xf.sx * 0.5;
    double hh = (double) dst.h * xf.sy * 0.5;
    double cx = x0 + hw;
    double cy = y0 + hh;

    float cos_a = 1.0f, sin_a = 0.0f;
    bool has_angle = render_angle(opts.angle, &cos_a, &sin_a);
    if (opts.has_pivot && has_angle) {
        // quad.vert always rotates around (cx, cy); orbit the quad center around
        // the caller's pivot on CPU so vertex rotation produces exact pivot rotation.
        double px = ((double) opts.pivot.x - xf.proj.x) * xf.sx;
        double py = ((double) opts.pivot.y - xf.proj.y) * xf.sy;
        double dx = cx - px;
        double dy = cy - py;
        cx = px + dx * (double) cos_a - dy * (double) sin_a;
        cy = py + dx * (double) sin_a + dy * (double) cos_a;
    }

    struct rgba tint = rgba_is_nil(opts.tint) ? rgba_white() : opts.tint;
    struct uv uv = uv_is_nil(opts.uv) ? uv_top_down() : opts.uv;
    if (!f64_all_finite(uv.u0, uv.v0, uv.u1, uv.v1)) return;

    // Flipping swaps UV endpoints on CPU so quad_tex.frag needs zero branch logic.
    if (opts.flip_x) {
        float tmp = uv.u0;
        uv.u0 = uv.u1;
        uv.u1 = tmp;
    }
    if (opts.flip_y) {
        float tmp = uv.v0;
        uv.v0 = uv.v1;
        uv.v1 = tmp;
    }

    // Packing for quad_tex.frag (render_quad_tex == 0 -> unpadded in quad.vert):
    //   rect = (cx, cy, half_w, half_h)
    //   aux0 = (u0, v0, u1, v1)
    //   aux1 = (cos_a, sin_a, 0, 0)
    //   meta = (tint_rgba, 0, render_quad_tex, 0)
    struct gpu_quad q = {
        .rect = { (float) cx, (float) cy, (float) hw, (float) hh },
        .aux0 = { uv.u0, uv.v0, uv.u1, uv.v1 },
        .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
        .meta = { rgba_pack(tint), 0u, render_quad_tex, 0u },
    };
    render_push_quad(layer, render_cmd_quad_tex, opts.blend, (GLuint) tex, &q);
}

// Emits an indexed GL_TRIANGLES mesh (triangles, complex polygons, and extruded
// curve ribbons) into the active layer's mesh buffer.
void render_mesh(
        render_layer layer,
        const struct render_mesh_vert *verts, size_t vert_len,
        const uint32_t *elems, size_t elem_len,
        struct render_mesh_opts opts)
{
    if (!verts || !vert_len || !elems || !elem_len || (elem_len % 3) != 0) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    // Bitmask matching mesh.frag u_flags: bit 0 = textured, bit 1 = ribbon edge AA.
    uint32_t flags = (opts.tex ? 1u : 0u) | (opts.edge_aa ? 2u : 0u);
    render_push_mesh(
            layer, opts.blend, flags, (GLuint) opts.tex,
            verts, vert_len, elems, elem_len, &xf);
}

static inline bool render_mesh_color(struct rgba color, uint32_t tex, struct rgba *out)
{
    if (rgba_is_nil(color)) {
        if (!tex) return false;
        *out = rgba_white();
        return true;
    }
    *out = color;
    return true;
}

// Emits a triangulated polygon mesh with either rotated world-space repeating
// tile UVs (uv.w > 0 && uv.h > 0) or planar [0..1] mesh bounding-box UVs.
void render_poly_mesh(
        render_layer layer, const struct poly_mesh *mesh, struct render_poly_opts opts)
{
    if (!mesh || !mesh->verts.len || !mesh->elems.len || (mesh->elems.len % 3) != 0)
        return;

    struct rgba color = {0};
    if (!render_mesh_color(opts.color, opts.tex, &color)) return;
    if (!f64_all_finite(opts.uv.x, opts.uv.y, opts.uv.w, opts.uv.h)) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    for (size_t i = 0; i < mesh->elems.len; ++i)
        if (mesh->elems.v[i] >= mesh->verts.len) return;
    for (size_t i = 0; i < mesh->verts.len; ++i)
        if (!pt2_finite(mesh->verts.v[i])) return;

    bool tiled = opts.uv.w > 0.0 && opts.uv.h > 0.0;
    float cos_a = 1.0f, sin_a = 0.0f;
    double min_x = 0.0, min_y = 0.0, span_x = 0.0, span_y = 0.0;

    if (tiled) {
        render_angle(opts.uv.angle, &cos_a, &sin_a);
    }
    else {
        struct rect2 bb = rect2_from_pts(mesh->verts.v, mesh->verts.len);
        min_x = bb.x0;
        min_y = bb.y0;
        span_x = rect2_w(bb);
        span_y = rect2_h(bb);
    }

    arr_clear(&render.scratch.verts);
    arr_reserve(&render.scratch.verts, mesh->verts.len);
    for (size_t i = 0; i < mesh->verts.len; ++i) {
        struct pt2 p = mesh->verts.v[i];
        float u = 0.0f, v = 0.0f;

        if (tiled) {
            // Rotate world offset by -uv.angle so positive uv.angle rotates the
            // tiled pattern clockwise in top-down (+X right, +Y down) space.
            double dx = p.x - opts.uv.x;
            double dy = p.y - opts.uv.y;
            double lx =  dx * (double) cos_a + dy * (double) sin_a;
            double ly = -dx * (double) sin_a + dy * (double) cos_a;
            u = (float) (lx / opts.uv.w);
            v = (float) (ly / opts.uv.h);
        }
        else {
            u = (span_x > 0.0 && isfinite(span_x)) ? (float) ((p.x - min_x) / span_x) : 0.0f;
            v = (span_y > 0.0 && isfinite(span_y)) ? (float) ((p.y - min_y) / span_y) : 0.0f;
        }

        if (!isfinite(u) || !isfinite(v)) return;

        arr_push(&render.scratch.verts, (struct render_mesh_vert) {
            .x = p.x,
            .y = p.y,
            .u = u,
            .v = v,
            .edge = 0.0f,
            .color = color,
        });
    }

    render_mesh(layer, render.scratch.verts.v, render.scratch.verts.len,
            mesh->elems.v, mesh->elems.len, (struct render_mesh_opts) {
                .tex = opts.tex,
                .edge_aa = false,
                .blend = opts.blend,
                .area = opts.area,
            });
}

void render_poly(render_layer layer, const struct poly *poly, struct render_poly_opts opts)
{
    if (!poly || !poly->rings.len) return;

    struct rgba color = {0};
    if (!render_mesh_color(opts.color, opts.tex, &color)) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    poly_mesh_clear(&render.scratch.poly);
    if (!poly_triangulate(poly, &render.scratch.poly)) return;
    render_poly_mesh(layer, &render.scratch.poly, opts);
}

// Emits an extruded triangle-ribbon mesh with arc-length UVs and fwidth()
// edge anti-aliasing via mesh.frag (mesh_flag_edge_aa).
// See algos/paths.html (1. Extruding a Polyline into a Triangle Ribbon).
void render_path_mesh(
        render_layer layer, const struct path_mesh *mesh, struct render_path_mesh_opts opts)
{
    if (!mesh || !mesh->verts.len || !mesh->elems.len || (mesh->elems.len % 3) != 0)
        return;

    struct rgba color = {0};
    if (!render_mesh_color(opts.color, opts.tex, &color)) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    for (size_t i = 0; i < mesh->elems.len; ++i)
        if (mesh->elems.v[i] >= mesh->verts.len) return;
    for (size_t i = 0; i < mesh->verts.len; ++i) {
        const struct path_vert *v = &mesh->verts.v[i];
        if (!f64_all_finite(v->x, v->y, v->u, v->v, v->edge)) return;
    }

    arr_clear(&render.scratch.verts);
    arr_reserve(&render.scratch.verts, mesh->verts.len);
    for (size_t i = 0; i < mesh->verts.len; ++i) {
        const struct path_vert *v = &mesh->verts.v[i];
        arr_push(&render.scratch.verts, (struct render_mesh_vert) {
            .x = v->x,
            .y = v->y,
            .u = v->u,
            .v = v->v,
            .edge = v->edge,
            .color = color,
        });
    }

    render_mesh(layer, render.scratch.verts.v, render.scratch.verts.len,
            mesh->elems.v, mesh->elems.len, (struct render_mesh_opts) {
                .tex = opts.tex,
                .edge_aa = true,
                .blend = opts.blend,
                .area = opts.area,
            });
}

void render_path(render_layer layer, const struct path *path, struct render_path_opts opts)
{
    if (!path || !path->pts.len || !f64_is_pos(opts.width)) return;

    struct rgba color = {0};
    if (!render_mesh_color(opts.color, opts.tex, &color)) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    path_mesh_clear(&render.scratch.path);
    path_extrude(path, &render.scratch.path, (struct path_extrude_opts) {
        .width = opts.width,
        .miter_limit = opts.miter_limit,
        .tol = opts.tol,
        .tile_len = opts.tile_len,
        .join = opts.join,
        .cap = opts.cap,
        .align = opts.align,
    });
    render_path_mesh(layer, &render.scratch.path, (struct render_path_mesh_opts) {
        .color = color,
        .tex = opts.tex,
        .blend = opts.blend,
        .area = opts.area,
    });
}
