/* render.c
   Remi Attab (remi.attab@gmail.com), 01 Oct 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

// Sized to accommodate base panels, ui_overlay_cap stacked overlays, and tooltips.
constexpr render_layer render_layer_cap = 128;
constexpr size_t render_clip_cap = 16;
constexpr size_t render_proj_cap = 16;
constexpr size_t render_pass_cap = 4;
constexpr uint32_t render_quad_verts = 6; // 2 triangles x 3 vertices per quad

struct gpu_quad
{
    float rect[4];
    float aux0[4];
    float aux1[4];
    uint32_t meta[4];
};
static_assert(sizeof(struct gpu_quad) == 64);

struct gpu_mesh_vert
{
    float pos[2];
    float uv[2];
    float edge;
    float q;
    uint32_t rgba;
};
static_assert(sizeof(struct gpu_mesh_vert) == 28);

enum render_cmd_kind : uint8_t
{
    render_cmd_nil = 0,
    render_cmd_quad_prim,
    render_cmd_quad_tex,
    render_cmd_quad_font,
    render_cmd_quad_masked,
    render_cmd_mesh,
    render_cmd_light_composite,
};

struct render_cmd
{
    enum render_cmd_kind kind;
    enum render_blend blend;
    uint32_t flags;
    uint32_t offset;
    uint32_t count;
    GLuint texture;
    GLuint texture2;
    GLuint texture3;
    bool has_clip;
    struct rect clip;
};

struct render_layer_buf
{
    arr(struct gpu_quad) quads;
    arr(struct gpu_mesh_vert) verts;
    arr(uint32_t) elems;
    arr(struct render_cmd) cmds;
};

struct render_pass
{
    struct
    {
        render_layer top, max;
        render_layer stack[render_layer_cap];
        size_t len;
    } layers;

    struct
    {
        struct rect stack[render_clip_cap];
        size_t len;
    } clip;

    struct
    {
        struct render_proj stack[render_proj_cap];
        size_t len;
    } proj;

    struct render_layer_buf buf[render_layer_cap];

    struct render_target *target;
    struct engine_view prev_view;
};

struct render_xform
{
    struct render_proj proj;
    struct dim vp;
    double sx, sy, s;
};

struct render_blur_locs
{
    GLuint prog;
    GLint u_inv_dst;
    GLint u_dir_step;
    GLint u_radius;
};

static_assert(sizeof(GLuint) == sizeof(uint32_t));

struct render_stream_buf
{
    GLuint id;
    size_t cap;
    size_t head;
};

static struct
{
    struct
    {
        size_t ssbo_align;
        struct
        {
            GLuint vao;
            struct render_stream_buf ssbo;
        } quad;

        struct
        {
            GLuint vao;
            struct render_stream_buf vbo, ebo;
        } mesh;

        struct render_blur_locs blur;
        GLuint dummy_tile_arr;
    } gl;

    struct mesh scratch;

    struct render_pass passes[render_pass_cap];
    size_t pass_idx;
} render = {0};

static void render_pass_flush(struct render_pass *pass);


// -----------------------------------------------------------------------------
// pass & staging
// -----------------------------------------------------------------------------

static inline struct render_pass *render_active_pass(void)
{
    assert(render.pass_idx < render_pass_cap);
    return &render.passes[render.pass_idx];
}

static void render_pass_reset(struct render_pass *pass)
{
    for (render_layer l = 0; l < pass->layers.max; ++l) {
        arr_clear(&pass->buf[l].quads);
        arr_clear(&pass->buf[l].verts);
        arr_clear(&pass->buf[l].elems);
        arr_clear(&pass->buf[l].cmds);
    }

    pass->layers.top = pass->layers.max = pass->layers.len = 0;
    pass->clip.len = 0;
    pass->proj.len = 0;
    pass->target = nullptr;
    pass->prev_view = (struct engine_view) {0};
}

static bool render_clip_active(struct rect *out)
{
    const struct render_pass *pass = &render.passes[render.pass_idx];
    if (!pass->clip.len) return false;
    *out = pass->clip.stack[pass->clip.len - 1];
    return true;
}

static inline bool render_clip_visible(struct rect *out_clip, bool *out_has_clip)
{
    struct rect clip = {0};
    bool has_clip = render_clip_active(&clip);
    if (has_clip && (clip.w <= 0 || clip.h <= 0)) return false;
    if (out_clip) *out_clip = clip;
    if (out_has_clip) *out_has_clip = has_clip;
    return true;
}

static inline struct render_proj render_proj_resolve(struct render_proj area)
{
    if (!render_proj_is_nil(area)) return area;

    const struct render_pass *pass = render_active_pass();
    if (pass->proj.len) return pass->proj.stack[pass->proj.len - 1];

    return render_proj_rect(engine_area());
}

static bool render_xform_init(struct render_proj area, struct render_xform *out)
{
    struct render_proj proj = render_proj_resolve(area);
    struct dim vp = engine_viewport();
    if (vp.w <= 0 || vp.h <= 0 ||
        !f64_all_finite(proj.x, proj.y) ||
        !f64_is_pos(proj.w) || !f64_is_pos(proj.h))
    {
        return false;
    }

    double sx = (double) vp.w / proj.w;
    double sy = (double) vp.h / proj.h;
    if (!f32_is_pos((float) sx) || !f32_is_pos((float) sy))
        return false;

    *out = (struct render_xform) {
        .proj = proj,
        .vp = vp,
        .sx = sx,
        .sy = sy,
        .s = locus_min(sx, sy),
    };
    return true;
}

static inline struct pt render_xform_pt(const struct render_xform *xf, struct pt p)
{
    return make_pt((p.x - xf->proj.x) * xf->sx, (p.y - xf->proj.y) * xf->sy);
}

static inline struct pt render_xform_pos(const struct render_xform *xf, struct pos p)
{
    return render_xform_pt(xf, make_pt((double) p.x, (double) p.y));
}

static inline struct bbox render_xform_box(const struct render_xform *xf, struct bbox b)
{
    struct pt p0 = render_xform_pt(xf, make_pt(b.x0, b.y0));
    struct pt p1 = render_xform_pt(xf, make_pt(b.x1, b.y1));
    return make_bbox(p0.x, p0.y, p1.x, p1.y);
}

static inline struct bbox render_xform_rect(const struct render_xform *xf, struct rect r)
{
    double x0 = (double) r.x - xf->proj.x;
    double y0 = (double) r.y - xf->proj.y;
    return make_bbox(
            x0 * xf->sx, y0 * xf->sy,
            (x0 + (double) r.w) * xf->sx, (y0 + (double) r.h) * xf->sy);
}

static inline bool render_angle(float angle, float *cos_a, float *sin_a)
{
    if (angle != 0.0f && isfinite(angle)) {
        *cos_a = cosf(angle);
        *sin_a = sinf(angle);
        return true;
    }
    *cos_a = 1.0f;
    *sin_a = 0.0f;
    return false;
}

static inline bool render_quad_finite(const struct gpu_quad *q)
{
    for (size_t i = 0; i < 4; ++i) {
        if (!f64_all_finite(q->rect[i], q->aux0[i], q->aux1[i]))
            return false;
    }
    return true;
}

static inline bool render_quad_ndc_finite(
        const struct gpu_quad *q, enum render_cmd_kind kind)
{
    double ext = fabs((double) q->rect[2]) + fabs((double) q->rect[3]) + 1.0;
    if (!isfinite((float) (2.0 * (fabs((double) q->rect[0]) + ext))) ||
        !isfinite((float) (2.0 * (fabs((double) q->rect[1]) + ext))))
    {
        return false;
    }

    if (kind == render_cmd_quad_tex || kind == render_cmd_quad_font) {
        if (!isfinite((float) ((double) q->aux0[2] - (double) q->aux0[0])) ||
            !isfinite((float) ((double) q->aux0[3] - (double) q->aux0[1])))
        {
            return false;
        }
    }
    return true;
}

static void render_buf_push_cmd(struct render_layer_buf *buf, struct render_cmd cmd)
{
    struct render_cmd *last = arr_last(&buf->cmds);
    if (likely(last
            && cmd.kind != render_cmd_light_composite
            && last->kind == cmd.kind
            && last->blend == cmd.blend
            && last->flags == cmd.flags
            && last->texture == cmd.texture
            && last->texture2 == cmd.texture2
            && last->texture3 == cmd.texture3
            && last->has_clip == cmd.has_clip
            && (!cmd.has_clip || rect_eq(last->clip, cmd.clip))))
    {
        last->count += cmd.count;
        return;
    }

    arr_push(&buf->cmds, cmd);
}

static void render_push_quad_ex(
        render_layer layer,
        enum render_cmd_kind kind,
        enum render_blend blend,
        GLuint texture,
        GLuint texture2,
        const struct gpu_quad *quad)
{
    struct render_pass *pass = render_active_pass();
    assert(layer < pass->layers.top);

    struct rect clip = {0};
    bool has_clip = false;
    if (!render_clip_visible(&clip, &has_clip)) return;
    if (!render_quad_finite(quad) || !render_quad_ndc_finite(quad, kind)) return;

    struct render_layer_buf *buf = &pass->buf[layer];
    assert(buf->quads.len < UINT32_MAX);
    uint32_t offset = (uint32_t) buf->quads.len;
    arr_push(&buf->quads, *quad);

    render_buf_push_cmd(buf, (struct render_cmd) {
        .kind = kind,
        .blend = blend,
        .offset = offset,
        .count = 1,
        .texture = texture,
        .texture2 = texture2,
        .has_clip = has_clip,
        .clip = clip,
    });
}

static void render_push_quad(
        render_layer layer,
        enum render_cmd_kind kind,
        enum render_blend blend,
        GLuint texture,
        const struct gpu_quad *quad)
{
    render_push_quad_ex(layer, kind, blend, texture, 0, quad);
}

static void render_push_light_composite(
        render_layer layer,
        GLuint albedo_tex,
        GLuint tile_arr_tex,
        GLuint light_tex,
        const struct gpu_quad *hdr_quad,
        const struct gpu_quad *quads,
        size_t quad_count)
{
    if (!quad_count) return;
    struct render_pass *pass = render_active_pass();
    assert(layer < pass->layers.top);

    struct rect clip = {0};
    bool has_clip = false;
    if (!render_clip_visible(&clip, &has_clip)) return;
    if (!render_quad_finite(hdr_quad)) return;

    struct render_layer_buf *buf = &pass->buf[layer];
    assert(buf->quads.len + 1U + quad_count <= UINT32_MAX);

    arr_push(&buf->quads, *hdr_quad);
    uint32_t first_off = (uint32_t) buf->quads.len;
    uint32_t emitted = 0;
    for (size_t i = 0; i < quad_count; ++i) {
        if (!render_quad_finite(&quads[i]) ||
            !render_quad_ndc_finite(&quads[i], render_cmd_light_composite))
        {
            continue;
        }
        struct gpu_quad q = quads[i];
        q.meta[1] = 1U + emitted;
        arr_push(&buf->quads, q);
        emitted++;
    }
    if (!emitted) {
        arr_pop(&buf->quads);
        return;
    }

    render_buf_push_cmd(buf, (struct render_cmd) {
        .kind = render_cmd_light_composite,
        .blend = render_blend_over,
        .offset = first_off,
        .count = emitted,
        .texture = albedo_tex,
        .texture2 = tile_arr_tex ? tile_arr_tex : render.gl.dummy_tile_arr,
        .texture3 = light_tex,
        .has_clip = has_clip,
        .clip = clip,
    });
}


static void render_init(void)
{
    if (!engine_has_gl()) return;

    GLint ssbo_align = 0;
    glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &ssbo_align);
    render.gl.ssbo_align = (ssbo_align > 0) ? (size_t) ssbo_align : 256U;

    glEnable(GL_MULTISAMPLE);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    glCreateVertexArrays(1, &render.gl.quad.vao);
    glCreateBuffers(1, &render.gl.quad.ssbo.id);

    glCreateVertexArrays(1, &render.gl.mesh.vao);
    glCreateBuffers(1, &render.gl.mesh.vbo.id);
    glCreateBuffers(1, &render.gl.mesh.ebo.id);

    glVertexArrayVertexBuffer(
            render.gl.mesh.vao, 0, render.gl.mesh.vbo.id, 0, sizeof(struct gpu_mesh_vert));
    glVertexArrayElementBuffer(render.gl.mesh.vao, render.gl.mesh.ebo.id);

    glVertexArrayAttribFormat(
            render.gl.mesh.vao, 0, 2, GL_FLOAT, GL_FALSE,
            offsetof(struct gpu_mesh_vert, pos));
    glVertexArrayAttribBinding(render.gl.mesh.vao, 0, 0);
    glEnableVertexArrayAttrib(render.gl.mesh.vao, 0);

    glVertexArrayAttribFormat(
            render.gl.mesh.vao, 1, 2, GL_FLOAT, GL_FALSE,
            offsetof(struct gpu_mesh_vert, uv));
    glVertexArrayAttribBinding(render.gl.mesh.vao, 1, 0);
    glEnableVertexArrayAttrib(render.gl.mesh.vao, 1);

    glVertexArrayAttribFormat(
            render.gl.mesh.vao, 2, 1, GL_FLOAT, GL_FALSE,
            offsetof(struct gpu_mesh_vert, edge));
    glVertexArrayAttribBinding(render.gl.mesh.vao, 2, 0);
    glEnableVertexArrayAttrib(render.gl.mesh.vao, 2);

    glVertexArrayAttribIFormat(
            render.gl.mesh.vao, 3, 1, GL_UNSIGNED_INT,
            offsetof(struct gpu_mesh_vert, rgba));
    glVertexArrayAttribBinding(render.gl.mesh.vao, 3, 0);
    glEnableVertexArrayAttrib(render.gl.mesh.vao, 3);

    glVertexArrayAttribFormat(
            render.gl.mesh.vao, 4, 1, GL_FLOAT, GL_FALSE,
            offsetof(struct gpu_mesh_vert, q));
    glVertexArrayAttribBinding(render.gl.mesh.vao, 4, 0);
    glEnableVertexArrayAttrib(render.gl.mesh.vao, 4);

    // 1x1x1 dummy array texture bound on unit 1 when light_composite runs in direct mode.
    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &render.gl.dummy_tile_arr);
    glTextureStorage3D(render.gl.dummy_tile_arr, 1, GL_RGBA16F, 1, 1, 1);
    glTextureParameteri(render.gl.dummy_tile_arr, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTextureParameteri(render.gl.dummy_tile_arr, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

static void render_close(void)
{
    for (size_t p = 0; p < render_pass_cap; ++p) {
        for (render_layer l = 0; l < render_layer_cap; ++l) {
            struct render_layer_buf *buf = &render.passes[p].buf[l];
            arr_free(&buf->quads);
            arr_free(&buf->verts);
            arr_free(&buf->elems);
            arr_free(&buf->cmds);
        }
    }

    if (engine_has_gl()) {
        size_t buf_bytes =
            render.gl.quad.ssbo.cap + render.gl.mesh.vbo.cap + render.gl.mesh.ebo.cap;
        if (buf_bytes) perf_vram_sub(engine_vram_gpu_buffers, buf_bytes);
        if (render.gl.quad.vao) glDeleteVertexArrays(1, &render.gl.quad.vao);
        if (render.gl.quad.ssbo.id) glDeleteBuffers(1, &render.gl.quad.ssbo.id);
        if (render.gl.mesh.vao) glDeleteVertexArrays(1, &render.gl.mesh.vao);
        if (render.gl.mesh.vbo.id) glDeleteBuffers(1, &render.gl.mesh.vbo.id);
        if (render.gl.mesh.ebo.id) glDeleteBuffers(1, &render.gl.mesh.ebo.id);
        if (render.gl.dummy_tile_arr) glDeleteTextures(1, &render.gl.dummy_tile_arr);
    }

    mesh_free(&render.scratch);

    render = (typeof(render)) {0};
}

void render_clear(void)
{
    if (engine_has_gl()) {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    }

    render.pass_idx = 0;
    render_pass_reset(&render.passes[0]);
}

void render_draw(void)
{
    struct render_pass *pass = render_active_pass();
    if (pass->layers.len)
        errf("unbalanced layer stack: %zu", pass->layers.len);
    if (pass->clip.len)
        errf("unbalanced clip stack: %zu", pass->clip.len);
    if (pass->proj.len)
        errf("unbalanced proj stack: %zu", pass->proj.len);

    render_pass_flush(pass);

    if (engine_window() && !pass->target && render.pass_idx == 0) {
        perf_gpu_end();
        sys_ts swap_t0 = sys_now();
        glfwSwapBuffers(engine_window());
        sys_ts swap_t1 = sys_now();
        perf_record_swap(swap_t1 >= swap_t0 ? (swap_t1 - swap_t0) : 0ULL);
    }
}

render_layer render_layer_push(render_layer n)
{
    struct render_pass *pass = render_active_pass();
    assert((uint32_t) n + pass->layers.top <= render_layer_cap);
    assert(pass->layers.len + 1 <= render_layer_cap);

    render_layer prev = pass->layers.top;
    pass->layers.top += n;
    pass->layers.max = locus_max(pass->layers.max, pass->layers.top);

    pass->layers.stack[pass->layers.len] = prev;
    pass->layers.len++;

    return prev;
}

render_layer render_layer_push_max(void)
{
    struct render_pass *pass = render_active_pass();
    assert(pass->layers.max >= pass->layers.top);

    render_layer max = pass->layers.max;
    render_layer_push((max - pass->layers.top) + 1);
    return max;
}

void render_layer_pop(void)
{
    struct render_pass *pass = render_active_pass();
    assert(pass->layers.len);

    pass->layers.len--;
    pass->layers.top = pass->layers.stack[pass->layers.len];
}

static inline void render_span_intersect(
        unit a0, unit aw, unit b0, unit bw, unit *out0, unit *outw)
{
    if (a0 <= b0) {
        uint64_t dx = (uint64_t) b0 - (uint64_t) a0;
        unit rem = dx >= (uint64_t) aw ? 0 : (unit) ((uint64_t) aw - dx);
        *out0 = b0;
        *outw = locus_min(rem, bw);
    }
    else {
        uint64_t dx = (uint64_t) a0 - (uint64_t) b0;
        unit rem = dx >= (uint64_t) bw ? 0 : (unit) ((uint64_t) bw - dx);
        *out0 = a0;
        *outw = locus_min(aw, rem);
    }
}

void render_clip_push(struct rect clip)
{
    struct render_pass *pass = render_active_pass();
    assert(pass->clip.len < render_clip_cap);

    if (clip.w < 0) clip.w = 0;
    if (clip.h < 0) clip.h = 0;

    if (pass->clip.len) {
        struct rect parent = pass->clip.stack[pass->clip.len - 1];
        unit x0 = 0, w = 0, y0 = 0, h = 0;
        render_span_intersect(clip.x, clip.w, parent.x, parent.w, &x0, &w);
        render_span_intersect(clip.y, clip.h, parent.y, parent.h, &y0, &h);
        clip = make_rect(x0, y0, w, h);
    }

    pass->clip.stack[pass->clip.len++] = clip;
}

void render_clip_pop(void)
{
    struct render_pass *pass = render_active_pass();
    assert(pass->clip.len);
    pass->clip.len--;
}

void render_proj_push(struct render_proj area)
{
    struct render_pass *pass = render_active_pass();
    assert(pass->proj.len < render_proj_cap);
    pass->proj.stack[pass->proj.len++] = area;
}

void render_proj_pop(void)
{
    struct render_pass *pass = render_active_pass();
    assert(pass->proj.len);
    pass->proj.len--;
}
