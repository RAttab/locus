/* render_prim.c
   Remi Attab (remi.attab@gmail.com), 02 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// primitives
// -----------------------------------------------------------------------------

enum render_quad_kind : uint32_t
{
    render_quad_tex = 0,
    render_quad_rect = 1,
    render_quad_line = 2,
    render_quad_circle = 3,
};

void render_rect(render_layer layer, struct rect dst, struct render_rect_opts opts)
{
    if (dst.w <= 0 || dst.h <= 0) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    double x0 = ((double) dst.x - xf.proj.x) * xf.sx;
    double y0 = ((double) dst.y - xf.proj.y) * xf.sy;
    double hw = (double) dst.w * xf.sx * 0.5;
    double hh = (double) dst.h * xf.sy * 0.5;
    double cx = x0 + hw;
    double cy = y0 + hh;

    float r = opts.radius > 0.0f
        ? locus_min(opts.radius * (float) xf.s, (float) locus_min(hw, hh))
        : 0.0f;
    float stroke_px = (opts.stroke_px > 0.0f && opts.stroke.a > 0)
        ? opts.stroke_px * (float) xf.s
        : 0.0f;
    float cos_a = opts.angle != 0.0f ? cosf(opts.angle) : 1.0f;
    float sin_a = opts.angle != 0.0f ? sinf(opts.angle) : 0.0f;

    struct gpu_quad q = {
        .rect = { (float) cx, (float) cy, (float) hw, (float) hh },
        .aux0 = { r, stroke_px, 0.0f, 0.0f },
        .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
        .meta = { rgba_pack(opts.fill), rgba_pack(opts.stroke), render_quad_rect, 0u },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

void render_line(render_layer layer, struct line line, struct render_line_opts opts)
{
    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    double ax = ((double) line.a.x - xf.proj.x) * xf.sx;
    double ay = ((double) line.a.y - xf.proj.y) * xf.sy;
    double bx = ((double) line.b.x - xf.proj.x) * xf.sx;
    double by = ((double) line.b.y - xf.proj.y) * xf.sy;

    double dx = bx - ax;
    double dy = by - ay;
    double len = hypot(dx, dy);
    if (len == 0.0 && opts.cap == render_cap_butt) return;

    float width_px = (opts.width > 0.0f ? opts.width : 1.0f) * (float) xf.s;
    float half_w = width_px * 0.5f;
    float half_len = (float) (len * 0.5);
    float extent_x = half_len + (opts.cap == render_cap_butt ? 0.0f : half_w);
    float cos_a = len > 0.0 ? (float) (dx / len) : 1.0f;
    float sin_a = len > 0.0 ? (float) (dy / len) : 0.0f;
    struct rgba b_fg = rgba_is_nil(opts.b_fg) ? opts.a_fg : opts.b_fg;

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

void render_circle(
        render_layer layer, struct pos center, double radius, struct render_circle_opts opts)
{
    if (radius <= 0.0 || !isfinite(radius)) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    float cx = (float) (((double) center.x - xf.proj.x) * xf.sx);
    float cy = (float) (((double) center.y - xf.proj.y) * xf.sy);
    float outer_r = (float) (radius * xf.s);
    if (!(outer_r > 0.0f)) return;

    float inner_r = opts.inner_radius > 0.0f
        ? locus_min(opts.inner_radius * (float) xf.s, outer_r)
        : 0.0f;
    float spread = (opts.spread > 0.0f && opts.spread < f32_pi) ? opts.spread : 0.0f;
    float falloff = opts.falloff > 0.0f ? opts.falloff : 0.0f;
    float cos_a = opts.angle != 0.0f ? cosf(opts.angle) : 1.0f;
    float sin_a = opts.angle != 0.0f ? sinf(opts.angle) : 0.0f;

    struct rgba edge = rgba_is_nil(opts.edge) ? opts.center : opts.edge;
    bool has_stroke = opts.stroke_px > 0.0f && opts.stroke.a > 0;
    float stroke_px = has_stroke ? opts.stroke_px * (float) xf.s : 0.0f;
    bool has_gradient = opts.center.r != edge.r
        || opts.center.g != edge.g
        || opts.center.b != edge.b
        || opts.center.a != edge.a;

    if ((has_gradient || falloff > 0.0f) && has_stroke) {
        struct gpu_quad fill_q = {
            .rect = { cx, cy, outer_r, outer_r },
            .aux0 = { inner_r, 0.0f, spread, falloff },
            .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
            .meta = {
                rgba_pack(opts.center),
                rgba_pack(falloff > 0.0f ? rgba_nil() : edge),
                render_quad_circle, 0u,
            },
        };
        render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &fill_q);

        struct gpu_quad stroke_q = {
            .rect = { cx, cy, outer_r, outer_r },
            .aux0 = { inner_r, stroke_px, spread, 0.0f },
            .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
            .meta = { rgba_pack(rgba_nil()), rgba_pack(opts.stroke), render_quad_circle, 0u },
        };
        render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &stroke_q);
        return;
    }

    struct rgba col0 = opts.center;
    struct rgba col1 = has_stroke
        ? opts.stroke
        : (falloff > 0.0f ? rgba_nil() : edge);

    struct gpu_quad q = {
        .rect = { cx, cy, outer_r, outer_r },
        .aux0 = { inner_r, stroke_px, spread, falloff },
        .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
        .meta = { rgba_pack(col0), rgba_pack(col1), render_quad_circle, 0u },
    };
    render_push_quad(layer, render_cmd_quad_prim, opts.blend, 0, &q);
}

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

    float cos_a = opts.angle != 0.0f ? cosf(opts.angle) : 1.0f;
    float sin_a = opts.angle != 0.0f ? sinf(opts.angle) : 0.0f;
    if (opts.has_pivot && opts.angle != 0.0f) {
        double px = ((double) opts.pivot.x - xf.proj.x) * xf.sx;
        double py = ((double) opts.pivot.y - xf.proj.y) * xf.sy;
        double dx = cx - px;
        double dy = cy - py;
        cx = px + dx * (double) cos_a - dy * (double) sin_a;
        cy = py + dx * (double) sin_a + dy * (double) cos_a;
    }

    struct rgba tint = rgba_is_nil(opts.tint) ? rgba_white() : opts.tint;
    struct uv uv = uv_is_nil(opts.uv) ? uv_top_down() : opts.uv;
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

    struct gpu_quad q = {
        .rect = { (float) cx, (float) cy, (float) hw, (float) hh },
        .aux0 = { uv.u0, uv.v0, uv.u1, uv.v1 },
        .aux1 = { cos_a, sin_a, 0.0f, 0.0f },
        .meta = { rgba_pack(tint), 0u, render_quad_tex, 0u },
    };
    render_push_quad(layer, render_cmd_quad_tex, opts.blend, (GLuint) tex, &q);
}

void render_mesh(
        render_layer layer,
        const struct render_mesh_vert *verts, size_t vert_len,
        const uint32_t *elems, size_t elem_len,
        struct render_mesh_opts opts)
{
    if (!verts || !vert_len || !elems || !elem_len || (elem_len % 3) != 0) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    uint32_t flags = (opts.tex ? 1u : 0u) | (opts.edge_aa ? 2u : 0u);
    render_push_mesh(
            layer, opts.blend, flags, (GLuint) opts.tex,
            verts, vert_len, elems, elem_len, &xf);
}
