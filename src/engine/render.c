/* render.c
   Remi Attab (remi.attab@gmail.com), 01 Oct 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr render_layer render_layer_cap = 32;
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
    uint32_t rgba;
};
static_assert(sizeof(struct gpu_mesh_vert) == 24);

enum render_cmd_kind : uint8_t
{
    render_cmd_nil = 0,
    render_cmd_quad_prim,
    render_cmd_quad_tex,
    render_cmd_quad_font,
    render_cmd_mesh,
};

struct render_cmd
{
    enum render_cmd_kind kind;
    enum render_blend blend;
    uint32_t flags;
    uint32_t offset;
    uint32_t count;
    GLuint texture;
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

static_assert(sizeof(GLuint) == sizeof(uint32_t));

static struct
{
    struct
    {
        GLuint quad_vao, quad_ssbo;
        size_t quad_cap;

        GLuint mesh_vao, mesh_vbo, mesh_ebo;
        size_t mesh_vbo_cap, mesh_ebo_cap;
    } gl;

    struct
    {
        struct poly_mesh poly;
        struct path_mesh path;
        arr(struct render_mesh_vert) verts;
    } scratch;

    struct render_pass passes[render_pass_cap];
    size_t pass_idx;
} render = {0};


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

static void render_push_quad(
        render_layer layer,
        enum render_cmd_kind kind,
        enum render_blend blend,
        GLuint texture,
        const struct gpu_quad *quad)
{
    struct render_pass *pass = render_active_pass();
    assert(layer < pass->layers.top);

    struct rect clip = {0};
    bool has_clip = render_clip_active(&clip);
    if (has_clip && (clip.w <= 0 || clip.h <= 0)) return;
    if (!render_quad_finite(quad)) return;

    struct render_layer_buf *buf = &pass->buf[layer];
    assert(buf->quads.len < UINT32_MAX);
    uint32_t offset = (uint32_t) buf->quads.len;
    arr_push(&buf->quads, *quad);

    struct render_cmd *last = arr_last(&buf->cmds);
    if (likely(last
            && last->kind == kind
            && last->blend == blend
            && last->texture == texture
            && last->has_clip == has_clip
            && (!has_clip || rect_eq(last->clip, clip))))
    {
        last->count++;
    }
    else {
        arr_push(&buf->cmds, {
            .kind = kind,
            .blend = blend,
            .offset = offset,
            .count = 1,
            .texture = texture,
            .has_clip = has_clip,
            .clip = clip,
        });
    }
}

static void render_push_mesh(
        render_layer layer,
        enum render_blend blend,
        uint32_t flags,
        GLuint texture,
        const struct render_mesh_vert *verts, size_t vert_len,
        const uint32_t *elems, size_t elem_len,
        const struct render_xform *xf)
{
    struct render_pass *pass = render_active_pass();
    assert(layer < pass->layers.top);

    struct rect clip = {0};
    bool has_clip = render_clip_active(&clip);
    if (has_clip && (clip.w <= 0 || clip.h <= 0)) return;

    for (size_t i = 0; i < vert_len; ++i) {
        float px = (float) ((verts[i].x - xf->proj.x) * xf->sx);
        float py = (float) ((verts[i].y - xf->proj.y) * xf->sy);
        if (!f64_all_finite(px, py, verts[i].u, verts[i].v, verts[i].edge))
            return;
    }

    struct render_layer_buf *buf = &pass->buf[layer];
    assert(buf->verts.len <= UINT32_MAX && vert_len <= UINT32_MAX - buf->verts.len);
    assert(buf->elems.len <= UINT32_MAX && elem_len <= UINT32_MAX - buf->elems.len);

    uint32_t vert_base = (uint32_t) buf->verts.len;
    uint32_t elem_base = (uint32_t) buf->elems.len;

    struct gpu_mesh_vert *dst_v = arr_grow(&buf->verts, vert_len);
    assert(dst_v);
    for (size_t i = 0; i < vert_len; ++i) {
        dst_v[i] = (struct gpu_mesh_vert) {
            .pos = {
                (float) ((verts[i].x - xf->proj.x) * xf->sx),
                (float) ((verts[i].y - xf->proj.y) * xf->sy),
            },
            .uv = { verts[i].u, verts[i].v },
            .edge = verts[i].edge,
            .rgba = rgba_pack(verts[i].color),
        };
    }
    buf->verts.len += vert_len;

    uint32_t *dst_e = arr_grow(&buf->elems, elem_len);
    assert(dst_e);
    for (size_t i = 0; i < elem_len; ++i) {
        assert(elems[i] < vert_len);
        dst_e[i] = elems[i] + vert_base;
    }
    buf->elems.len += elem_len;

    struct render_cmd *last = arr_last(&buf->cmds);
    if (likely(last
            && last->kind == render_cmd_mesh
            && last->blend == blend
            && last->flags == flags
            && last->texture == texture
            && last->has_clip == has_clip
            && (!has_clip || rect_eq(last->clip, clip))))
    {
        last->count += (uint32_t) elem_len;
    }
    else {
        arr_push(&buf->cmds, {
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
}


// -----------------------------------------------------------------------------
// flush & gl state
// -----------------------------------------------------------------------------

// Converts a top-down logical DIP clip rect (in engine_area()) into a bottom-up
// physical framebuffer pixel rect { x, y, w, h } for glScissor().
static void render_scissor_rect(struct rect clip, int32_t out[4])
{
    struct rect area = engine_area();
    struct dim vp = engine_viewport();
    if (area.w <= 0 || area.h <= 0 || vp.w <= 0 || vp.h <= 0 || clip.w <= 0 || clip.h <= 0) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }

    double sx = (double) vp.w / (double) area.w;
    double sy = (double) vp.h / (double) area.h;

    double cx0 = (double) clip.x - (double) area.x;
    double cy0 = (double) clip.y - (double) area.y;
    double cx1 = cx0 + (double) clip.w;
    double cy1 = cy0 + (double) clip.h;

    unit px0 = (unit) locus_bound(floor(cx0 * sx), 0.0, (double) vp.w);
    unit px1 = (unit) locus_bound(ceil(cx1 * sx), 0.0, (double) vp.w);
    unit py0 = (unit) locus_bound(floor(cy0 * sy), 0.0, (double) vp.h);
    unit py1 = (unit) locus_bound(ceil(cy1 * sy), 0.0, (double) vp.h);

    out[0] = (int32_t) px0;
    out[1] = (int32_t) (vp.h - py1);
    out[2] = (int32_t) locus_max((unit) 0, px1 - px0);
    out[3] = (int32_t) locus_max((unit) 0, py1 - py0);
}

static void render_apply_blend(enum render_blend blend)
{
    switch (blend)
    {
    case render_blend_over:  { glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break; }
    case render_blend_add:   { glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE_MINUS_DST_ALPHA, GL_ONE); break; }
    case render_blend_mul:   { glBlendFunc(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA); break; }
    case render_blend_erase: { glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA); break; }
    case render_blend_copy:  { glBlendFunc(GL_ONE, GL_ZERO); break; }
    default: { assert(false); }
    }
}

static enum render_shader render_cmd_shader(enum render_cmd_kind kind)
{
    switch (kind)
    {
    case render_cmd_quad_prim: { return shader_quad_prim; }
    case render_cmd_quad_tex:  { return shader_quad_tex; }
    case render_cmd_quad_font: { return shader_quad_font; }
    case render_cmd_mesh:      { return shader_mesh; }
    default: { assert(false); return shader_nil; }
    }
}

static void render_orphan_reserve(GLuint buf, size_t *cap, size_t need_bytes)
{
    if (need_bytes > *cap) {
        size_t next = locus_max(*cap ? *cap * 2 : (size_t) 4096, need_bytes);
        glNamedBufferData(buf, (GLsizeiptr) next, nullptr, GL_STREAM_DRAW);
        *cap = next;
    }
    else {
        glNamedBufferData(buf, (GLsizeiptr) *cap, nullptr, GL_STREAM_DRAW);
    }
}

static bool render_pass_upload(
        const struct render_pass *pass,
        uint32_t base_quad[render_layer_cap],
        uint32_t base_vert[render_layer_cap],
        uint32_t base_elem[render_layer_cap])
{
    size_t total_quads = 0;
    size_t total_verts = 0;
    size_t total_elems = 0;

    for (render_layer l = 0; l < pass->layers.max; ++l) {
        const struct render_layer_buf *buf = &pass->buf[l];
        base_quad[l] = (uint32_t) total_quads;
        base_vert[l] = (uint32_t) total_verts;
        base_elem[l] = (uint32_t) total_elems;
        total_quads += buf->quads.len;
        total_verts += buf->verts.len;
        total_elems += buf->elems.len;
    }

    assert(total_quads <= INT32_MAX / render_quad_verts);
    assert(total_verts <= UINT32_MAX);
    assert(total_elems <= UINT32_MAX);

    if (!total_quads && !total_elems) return false;

    if (total_quads) {
        render_orphan_reserve(
                render.gl.quad_ssbo, &render.gl.quad_cap,
                total_quads * sizeof(struct gpu_quad));
        for (render_layer l = 0; l < pass->layers.max; ++l) {
            const struct render_layer_buf *buf = &pass->buf[l];
            if (!buf->quads.len) continue;
            glNamedBufferSubData(
                    render.gl.quad_ssbo,
                    (GLintptr) ((size_t) base_quad[l] * sizeof(struct gpu_quad)),
                    (GLsizeiptr) (buf->quads.len * sizeof(struct gpu_quad)),
                    buf->quads.v);
        }
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, render.gl.quad_ssbo);
    }

    if (total_verts && total_elems) {
        render_orphan_reserve(
                render.gl.mesh_vbo, &render.gl.mesh_vbo_cap,
                total_verts * sizeof(struct gpu_mesh_vert));
        render_orphan_reserve(
                render.gl.mesh_ebo, &render.gl.mesh_ebo_cap,
                total_elems * sizeof(uint32_t));
        for (render_layer l = 0; l < pass->layers.max; ++l) {
            const struct render_layer_buf *buf = &pass->buf[l];
            if (!buf->verts.len || !buf->elems.len) continue;
            glNamedBufferSubData(
                    render.gl.mesh_vbo,
                    (GLintptr) ((size_t) base_vert[l] * sizeof(struct gpu_mesh_vert)),
                    (GLsizeiptr) (buf->verts.len * sizeof(struct gpu_mesh_vert)),
                    buf->verts.v);
            glNamedBufferSubData(
                    render.gl.mesh_ebo,
                    (GLintptr) ((size_t) base_elem[l] * sizeof(uint32_t)),
                    (GLsizeiptr) (buf->elems.len * sizeof(uint32_t)),
                    buf->elems.v);
        }
    }

    return true;
}

static void render_pass_flush(struct render_pass *pass)
{
    if (!engine_has_gl() || !pass->layers.max) return;

    struct dim vp = engine_viewport();
    if (vp.w <= 0 || vp.h <= 0) return;

    uint32_t base_quad[render_layer_cap] = {0};
    uint32_t base_vert[render_layer_cap] = {0};
    uint32_t base_elem[render_layer_cap] = {0};
    if (!render_pass_upload(pass, base_quad, base_vert, base_elem)) return;

    enum render_cmd_kind cur_kind = render_cmd_nil;
    GLuint cur_vao = 0;
    GLuint cur_prog = 0;
    enum render_blend cur_blend = render_blend_over;
    GLuint cur_tex = 0;
    bool cur_scissor = false;
    struct rect cur_clip = {0};
    uint32_t cur_mesh_flags = UINT32_MAX;

    for (render_layer l = 0; l < pass->layers.max; ++l) {
        const struct render_layer_buf *buf = &pass->buf[l];
        for (size_t i = 0; i < buf->cmds.len; ++i) {
            const struct render_cmd *cmd = &buf->cmds.v[i];
            if (!cmd->count) continue;

            if (cmd->has_clip) {
                if (!cur_scissor || !rect_eq(cur_clip, cmd->clip)) {
                    int32_t sc[4] = {0};
                    render_scissor_rect(cmd->clip, sc);
                    if (sc[2] <= 0 || sc[3] <= 0) continue;

                    if (!cur_scissor) { glEnable(GL_SCISSOR_TEST); cur_scissor = true; }
                    glScissor(sc[0], sc[1], sc[2], sc[3]);
                    cur_clip = cmd->clip;
                }
            }
            else if (cur_scissor) {
                glDisable(GL_SCISSOR_TEST);
                cur_scissor = false;
            }

            if (cmd->blend != cur_blend) {
                render_apply_blend(cmd->blend);
                cur_blend = cmd->blend;
            }

            if (cmd->kind != cur_kind) {
                const struct shader_prog *prog = shader_get(render_cmd_shader(cmd->kind));
                if (prog->id != cur_prog) {
                    glUseProgram(prog->id);
                    glUniform2f(prog->u_viewport, (float) vp.w, (float) vp.h);
                    cur_prog = prog->id;
                    if (cmd->kind == render_cmd_mesh) cur_mesh_flags = UINT32_MAX;
                }

                GLuint vao = cmd->kind == render_cmd_mesh
                    ? render.gl.mesh_vao
                    : render.gl.quad_vao;
                if (vao != cur_vao) {
                    glBindVertexArray(vao);
                    cur_vao = vao;
                }
                cur_kind = cmd->kind;
            }

            if (cmd->texture && cmd->texture != cur_tex) {
                glBindTextureUnit(0, cmd->texture);
                cur_tex = cmd->texture;
            }

            if (cmd->kind == render_cmd_mesh) {
                if (cmd->flags != cur_mesh_flags) {
                    glUniform1ui(shader_get(shader_mesh)->u_flags, cmd->flags);
                    cur_mesh_flags = cmd->flags;
                }

                const void *elem_off = (const void *) (
                        (uintptr_t) (base_elem[l] + cmd->offset) * sizeof(uint32_t));
                glDrawElementsBaseVertex(
                        GL_TRIANGLES,
                        (GLsizei) cmd->count,
                        GL_UNSIGNED_INT,
                        elem_off,
                        (GLint) base_vert[l]);
            }
            else {
                glDrawArrays(
                        GL_TRIANGLES,
                        (GLint) ((base_quad[l] + cmd->offset) * render_quad_verts),
                        (GLsizei) (cmd->count * render_quad_verts));
            }
        }
    }

    if (cur_scissor) glDisable(GL_SCISSOR_TEST);
    if (cur_blend != render_blend_over) render_apply_blend(render_blend_over);
    if (cur_tex) glBindTextureUnit(0, 0);
    if (cur_vao) glBindVertexArray(0);
    if (cur_prog) glUseProgram(0);
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void render_init(void)
{
    if (!engine_has_gl()) return;

    glEnable(GL_MULTISAMPLE);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glBlendEquation(GL_FUNC_ADD);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    glCreateVertexArrays(1, &render.gl.quad_vao);
    glCreateBuffers(1, &render.gl.quad_ssbo);

    glCreateVertexArrays(1, &render.gl.mesh_vao);
    glCreateBuffers(1, &render.gl.mesh_vbo);
    glCreateBuffers(1, &render.gl.mesh_ebo);

    glVertexArrayVertexBuffer(
            render.gl.mesh_vao, 0, render.gl.mesh_vbo, 0, sizeof(struct gpu_mesh_vert));
    glVertexArrayElementBuffer(render.gl.mesh_vao, render.gl.mesh_ebo);

    glVertexArrayAttribFormat(
            render.gl.mesh_vao, 0, 2, GL_FLOAT, GL_FALSE,
            offsetof(struct gpu_mesh_vert, pos));
    glVertexArrayAttribBinding(render.gl.mesh_vao, 0, 0);
    glEnableVertexArrayAttrib(render.gl.mesh_vao, 0);

    glVertexArrayAttribFormat(
            render.gl.mesh_vao, 1, 2, GL_FLOAT, GL_FALSE,
            offsetof(struct gpu_mesh_vert, uv));
    glVertexArrayAttribBinding(render.gl.mesh_vao, 1, 0);
    glEnableVertexArrayAttrib(render.gl.mesh_vao, 1);

    glVertexArrayAttribFormat(
            render.gl.mesh_vao, 2, 1, GL_FLOAT, GL_FALSE,
            offsetof(struct gpu_mesh_vert, edge));
    glVertexArrayAttribBinding(render.gl.mesh_vao, 2, 0);
    glEnableVertexArrayAttrib(render.gl.mesh_vao, 2);

    glVertexArrayAttribIFormat(
            render.gl.mesh_vao, 3, 1, GL_UNSIGNED_INT,
            offsetof(struct gpu_mesh_vert, rgba));
    glVertexArrayAttribBinding(render.gl.mesh_vao, 3, 0);
    glEnableVertexArrayAttrib(render.gl.mesh_vao, 3);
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
        if (render.gl.quad_vao) glDeleteVertexArrays(1, &render.gl.quad_vao);
        if (render.gl.quad_ssbo) glDeleteBuffers(1, &render.gl.quad_ssbo);
        if (render.gl.mesh_vao) glDeleteVertexArrays(1, &render.gl.mesh_vao);
        if (render.gl.mesh_vbo) glDeleteBuffers(1, &render.gl.mesh_vbo);
        if (render.gl.mesh_ebo) glDeleteBuffers(1, &render.gl.mesh_ebo);
    }

    poly_mesh_free(&render.scratch.poly);
    path_mesh_free(&render.scratch.path);
    arr_free(&render.scratch.verts);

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

    if (engine_window() && !pass->target)
        glfwSwapBuffers(engine_window());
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
