/* render_mesh.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// staging
// -----------------------------------------------------------------------------

static inline bool render_mesh_pack_vert(
        const struct mesh_vert *src,
        struct rgba fallback_color,
        struct rgba mod_color,
        bool proj_v,
        const struct render_xform *xf,
        struct gpu_mesh_vert *out)
{
    struct pt p = render_xform_pt(xf, mesh_vert_pt(*src));
    if (!pt_finite(p) ||
        !isfinite((float) (2.0 * fabs(p.x) + 1.0)) ||
        !isfinite((float) (2.0 * fabs(p.y) + 1.0)))
    {
        return false;
    }
    float px = (float) p.x;
    float py = (float) p.y;
    if (!f64_all_finite(src->u, src->v, src->edge) || (proj_v && !isfinite(src->q)))
        return false;

    float q = proj_v ? fmaxf(src->q, 0.0f) : 1.0f;
    float vq = src->v * q;
    float eq = src->edge * q;
    if (!isfinite(vq) || !isfinite(eq)) return false;

    struct rgba c = rgba_is_nil(src->color)
        ? fallback_color
        : (rgba_is_nil(mod_color) ? src->color : rgba_mul(src->color, mod_color));
    *out = (struct gpu_mesh_vert) {
        .pos = { px, py },
        .uv = { src->u, vq },
        .edge = eq,
        .q = q,
        .rgba = rgba_pack(c),
    };
    return true;
}

static void render_push_mesh(
        render_layer layer,
        enum render_blend blend,
        uint32_t flags,
        GLuint texture,
        const struct mesh *mesh,
        struct rgba fallback_color,
        struct rgba mod_color,
        const struct render_xform *xf)
{
    struct render_pass *pass = render_active_pass();
    assert(layer < pass->layers.top);

    assert(mesh && mesh->verts.v && mesh->verts.len &&
           mesh->elems.v && mesh->elems.len && (mesh->elems.len % 3) == 0);

    struct rect clip = {0};
    bool has_clip = false;
    if (!render_clip_visible(&clip, &has_clip)) return;

    size_t vert_len = mesh->verts.len;
    size_t elem_len = mesh->elems.len;
    for (size_t i = 0; i < elem_len; ++i)
        if (mesh->elems.v[i] >= vert_len) return;

    struct render_layer_buf *buf = &pass->buf[layer];
    assert(buf->verts.len <= UINT32_MAX && vert_len <= UINT32_MAX - buf->verts.len);
    assert(buf->elems.len <= UINT32_MAX && elem_len <= UINT32_MAX - buf->elems.len);

    uint32_t vert_base = (uint32_t) buf->verts.len;
    uint32_t elem_base = (uint32_t) buf->elems.len;

    struct gpu_mesh_vert *dst_v = arr_grow(&buf->verts, vert_len);
    assert(dst_v);
    bool has_color = !rgba_is_nil(fallback_color);
    for (size_t i = 0; i < vert_len; ++i) {
        if (!rgba_is_nil(mesh->verts.v[i].color)) has_color = true;
        if (!render_mesh_pack_vert(
                &mesh->verts.v[i], fallback_color, mod_color, mesh->proj_v, xf, &dst_v[i]))
        {
            return;
        }
    }
    if (!has_color) return;
    buf->verts.len += vert_len;

    uint32_t *dst_e = arr_grow(&buf->elems, elem_len);
    assert(dst_e);
    for (size_t i = 0; i < elem_len; ++i)
        dst_e[i] = mesh->elems.v[i] + vert_base;
    buf->elems.len += elem_len;

    render_buf_push_cmd(buf, (struct render_cmd) {
        .kind = render_cmd_mesh,
        .blend = blend,
        .flags = flags,
        .offset = elem_base,
        .count = (uint32_t) elem_len,
        .texture = texture,
        .has_clip = has_clip,
        .clip = clip,
    });
}


// -----------------------------------------------------------------------------
// mesh
// -----------------------------------------------------------------------------

// Emits an indexed GL_TRIANGLES mesh (triangles, complex polygons, and extruded
// curve ribbons) into the active layer's mesh buffer using baked vertex UVs.
void render_mesh(
        render_layer layer, const struct mesh *mesh, struct render_mesh_opts opts)
{
    if (!mesh || !mesh->verts.v || !mesh->verts.len ||
        !mesh->elems.v || !mesh->elems.len || (mesh->elems.len % 3) != 0)
        return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    struct rgba fallback = (rgba_is_nil(opts.color) && opts.tex)
        ? rgba_white()
        : opts.color;

    // Bitmask matching mesh.frag u_flags:
    // bit 0 = textured, bit 1 = ribbon edge AA, bit 2 = alpha-mask tint wash,
    // bit 3 = projective v/edge division by v_q (tapered ribbons).
    uint32_t flags = (opts.tex ? 1u : 0u)
        | ((mesh->edge_aa || opts.edge_aa) ? 2u : 0u)
        | ((opts.alpha_mask && opts.tex) ? 4u : 0u)
        | (mesh->proj_v ? 8u : 0u);

    render_push_mesh(
            layer, opts.blend, flags, (GLuint) opts.tex, mesh, fallback, opts.color, &xf);
}

void render_poly(render_layer layer, const struct poly *poly, struct render_poly_opts opts)
{
    if (!poly || !poly->rings.len) return;
    if (rgba_is_nil(opts.color) && !opts.tex) return;
    if (opts.tex && !f64_all_finite(opts.uv.x, opts.uv.y, opts.uv.w, opts.uv.h))
        return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    if (!poly_triangulate(poly, &render.scratch)) return;
    if (opts.tex) mesh_uv(&render.scratch, opts.uv);
    render_mesh(layer, &render.scratch, (struct render_mesh_opts) {
        .color = opts.color,
        .tex = opts.tex,
        .edge_aa = false,
        .blend = opts.blend,
        .area = opts.area,
    });
}

void render_path(render_layer layer, const struct path *path, struct render_path_opts opts)
{
    if (!path || !path->pts.len || !f64_is_pos(opts.width)) return;
    if (rgba_is_nil(opts.color) && !opts.tex) return;

    struct render_xform xf = {0};
    if (!render_xform_init(opts.area, &xf)) return;

    path_extrude(path, (struct path_extrude_opts) {
        .width = opts.width,
        .miter_limit = opts.miter_limit,
        .tol = opts.tol,
        .tile_len = opts.tile_len,
        .join = opts.join,
        .cap = opts.cap,
        .align = opts.align,
    }, &render.scratch);
    render_mesh(layer, &render.scratch, (struct render_mesh_opts) {
        .color = opts.color,
        .tex = opts.tex,
        .edge_aa = true,
        .alpha_mask = opts.alpha_mask,
        .blend = opts.blend,
        .area = opts.area,
    });
}
