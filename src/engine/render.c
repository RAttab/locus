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

static struct
{
    struct
    {
        struct
        {
            GLuint vao, ssbo;
            size_t cap;
        } quad;

        struct
        {
            GLuint vao;
            struct { GLuint id; size_t cap; } vbo, ebo;
        } mesh;

        struct render_blur_locs blur;
    } gl;

    struct mesh scratch;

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

static void render_buf_push_cmd(struct render_layer_buf *buf, struct render_cmd cmd)
{
    struct render_cmd *last = arr_last(&buf->cmds);
    if (likely(last
            && last->kind == cmd.kind
            && last->blend == cmd.blend
            && last->flags == cmd.flags
            && last->texture == cmd.texture
            && last->texture2 == cmd.texture2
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
    if (!render_quad_finite(quad)) return;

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


// -----------------------------------------------------------------------------
// flush & gl state
// -----------------------------------------------------------------------------

// Converts a top-down logical DIP clip rect (in engine_area()) into a bottom-up
// physical framebuffer pixel rect { x, y, w, h } for glScissor().
static void render_scissor_rect(struct rect clip, int32_t out[4])
{
    struct rect area = engine_area();
    struct render_xform xf = {0};
    if (clip.w <= 0 || clip.h <= 0 || area.w <= 0 || area.h <= 0 ||
        !render_xform_init(render_proj_rect(area), &xf))
    {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }

    struct bbox px = render_xform_rect(&xf, clip);
    if (!bbox_finite(px)) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }

    unit px0 = (unit) locus_bound(floor(px.x0), 0.0, (double) xf.vp.w);
    unit px1 = (unit) locus_bound(ceil(px.x1), 0.0, (double) xf.vp.w);
    unit py0 = (unit) locus_bound(floor(px.y0), 0.0, (double) xf.vp.h);
    unit py1 = (unit) locus_bound(ceil(px.y1), 0.0, (double) xf.vp.h);

    out[0] = (int32_t) px0;
    out[1] = (int32_t) (xf.vp.h - py1);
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
    case render_cmd_quad_font:       { return shader_quad_font; }
    case render_cmd_quad_masked:     { return shader_brush_mask; }
    case render_cmd_mesh:            { return shader_mesh; }
    case render_cmd_light_composite: { return shader_light_composite; }
    default: { assert(false); return shader_nil; }
    }
}

static void render_orphan_reserve(GLuint buf, size_t *cap, size_t need_bytes)
{
    if (need_bytes > *cap) {
        size_t old_cap = *cap;
        size_t next = locus_max(*cap ? *cap * 2 : (size_t) 4096, need_bytes);
        glNamedBufferData(buf, (GLsizeiptr) next, nullptr, GL_STREAM_DRAW);
        *cap = next;
        perf_vram_add(engine_vram_gpu_buffers, next - old_cap);
    }
    else {
        glNamedBufferData(buf, (GLsizeiptr) *cap, nullptr, GL_STREAM_DRAW);
    }
}

static GLuint render_gl_make_tex(
        GLenum fmt, GLsizei w, GLsizei h, GLsizei levels, GLint min_f, GLint mag_f)
{
    GLuint tex = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, levels, fmt, w, h);
    glTextureParameteri(tex, GL_TEXTURE_MIN_FILTER, min_f);
    glTextureParameteri(tex, GL_TEXTURE_MAG_FILTER, mag_f);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTextureParameteri(tex, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return tex;
}

static GLuint render_gl_make_fbo(
        GLuint tex, GLint level, GLuint stencil_rbo, const char *tag)
{
    GLuint fbo = 0;
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, tex, level);
    if (stencil_rbo) {
        glNamedFramebufferRenderbuffer(
                fbo, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, stencil_rbo);
    }
    GLenum status = glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        failf("[gl:%s] incomplete framebuffer (0x%x)", tag, status);
    return fbo;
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
                render.gl.quad.ssbo, &render.gl.quad.cap,
                total_quads * sizeof(struct gpu_quad));
        for (render_layer l = 0; l < pass->layers.max; ++l) {
            const struct render_layer_buf *buf = &pass->buf[l];
            if (!buf->quads.len) continue;
            glNamedBufferSubData(
                    render.gl.quad.ssbo,
                    (GLintptr) ((size_t) base_quad[l] * sizeof(struct gpu_quad)),
                    (GLsizeiptr) (buf->quads.len * sizeof(struct gpu_quad)),
                    buf->quads.v);
        }
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, render.gl.quad.ssbo);
    }

    if (total_verts && total_elems) {
        render_orphan_reserve(
                render.gl.mesh.vbo.id, &render.gl.mesh.vbo.cap,
                total_verts * sizeof(struct gpu_mesh_vert));
        render_orphan_reserve(
                render.gl.mesh.ebo.id, &render.gl.mesh.ebo.cap,
                total_elems * sizeof(uint32_t));
        for (render_layer l = 0; l < pass->layers.max; ++l) {
            const struct render_layer_buf *buf = &pass->buf[l];
            if (!buf->verts.len || !buf->elems.len) continue;
            glNamedBufferSubData(
                    render.gl.mesh.vbo.id,
                    (GLintptr) ((size_t) base_vert[l] * sizeof(struct gpu_mesh_vert)),
                    (GLsizeiptr) (buf->verts.len * sizeof(struct gpu_mesh_vert)),
                    buf->verts.v);
            glNamedBufferSubData(
                    render.gl.mesh.ebo.id,
                    (GLintptr) ((size_t) base_elem[l] * sizeof(uint32_t)),
                    (GLsizeiptr) (buf->elems.len * sizeof(uint32_t)),
                    buf->elems.v);
        }
    }

    return true;
}

struct render_flush_state
{
    struct dim vp;
    enum render_cmd_kind kind;
    GLuint vao;
    GLuint prog;
    enum render_blend blend;
    GLuint tex;
    GLuint tex2;
    bool scissor;
    struct rect clip;
    uint32_t mesh_flags;
};

static bool render_flush_clip(struct render_flush_state *st, const struct render_cmd *cmd)
{
    if (!cmd->has_clip) {
        if (st->scissor) {
            glDisable(GL_SCISSOR_TEST);
            st->scissor = false;
        }
        return true;
    }

    if (st->scissor && rect_eq(st->clip, cmd->clip))
        return true;

    int32_t sc[4] = {0};
    render_scissor_rect(cmd->clip, sc);
    if (sc[2] <= 0 || sc[3] <= 0) return false;

    if (!st->scissor) {
        glEnable(GL_SCISSOR_TEST);
        st->scissor = true;
    }
    glScissor(sc[0], sc[1], sc[2], sc[3]);
    st->clip = cmd->clip;
    return true;
}

static void render_flush_state(struct render_flush_state *st, const struct render_cmd *cmd)
{
    if (cmd->blend != st->blend) {
        render_apply_blend(cmd->blend);
        st->blend = cmd->blend;
    }

    if (cmd->kind != st->kind) {
        const struct shader_prog *prog = shader_get(render_cmd_shader(cmd->kind));
        if (prog->id != st->prog) {
            glUseProgram(prog->id);
            glUniform2f(prog->u_viewport, (float) st->vp.w, (float) st->vp.h);
            st->prog = prog->id;
            if (cmd->kind == render_cmd_mesh) st->mesh_flags = UINT32_MAX;
        }

        GLuint vao = cmd->kind == render_cmd_mesh
            ? render.gl.mesh.vao
            : render.gl.quad.vao;
        if (vao != st->vao) {
            glBindVertexArray(vao);
            st->vao = vao;
        }
        st->kind = cmd->kind;
    }

    if (cmd->texture && cmd->texture != st->tex) {
        glBindTextureUnit(0, cmd->texture);
        st->tex = cmd->texture;
    }

    if (cmd->texture2 && cmd->texture2 != st->tex2) {
        glBindTextureUnit(1, cmd->texture2);
        st->tex2 = cmd->texture2;
    }

    if (cmd->kind == render_cmd_mesh && cmd->flags != st->mesh_flags) {
        glUniform1ui(shader_get(shader_mesh)->u_flags, cmd->flags);
        st->mesh_flags = cmd->flags;
    }
}

static void render_flush_draw(
        const struct render_cmd *cmd,
        uint32_t base_quad,
        uint32_t base_vert,
        uint32_t base_elem)
{
    if (cmd->kind == render_cmd_mesh) {
        const void *elem_off = (const void *) (
                (uintptr_t) (base_elem + cmd->offset) * sizeof(uint32_t));
        glDrawElementsBaseVertex(
                GL_TRIANGLES,
                (GLsizei) cmd->count,
                GL_UNSIGNED_INT,
                elem_off,
                (GLint) base_vert);
        perf_count_render_draw(1U, 0U, cmd->count / 3U);
        return;
    }

    glDrawArrays(
            GL_TRIANGLES,
            (GLint) ((base_quad + cmd->offset) * render_quad_verts),
            (GLsizei) (cmd->count * render_quad_verts));

    if (cmd->kind == render_cmd_light_composite)
        perf_count_render_draw(1U, 0U, cmd->count);
    else
        perf_count_render_draw(1U, cmd->count, cmd->count * 2U);
}

static void render_pass_flush_exec(struct render_pass *pass)
{
    if (!engine_has_gl() || !pass->layers.max) return;

    struct dim vp = engine_viewport();
    if (vp.w <= 0 || vp.h <= 0) return;

    uint32_t base_quad[render_layer_cap] = {0};
    uint32_t base_vert[render_layer_cap] = {0};
    uint32_t base_elem[render_layer_cap] = {0};
    if (!render_pass_upload(pass, base_quad, base_vert, base_elem)) return;

    struct render_flush_state st = {
        .vp = vp,
        .blend = render_blend_over,
        .mesh_flags = UINT32_MAX,
    };

    for (render_layer l = 0; l < pass->layers.max; ++l) {
        const struct render_layer_buf *buf = &pass->buf[l];
        for (size_t i = 0; i < buf->cmds.len; ++i) {
            const struct render_cmd *cmd = &buf->cmds.v[i];
            if (!cmd->count || !render_flush_clip(&st, cmd)) continue;
            render_flush_state(&st, cmd);
            render_flush_draw(cmd, base_quad[l], base_vert[l], base_elem[l]);
        }
    }

    if (st.scissor) glDisable(GL_SCISSOR_TEST);
    if (st.blend != render_blend_over) render_apply_blend(render_blend_over);
    if (st.tex) glBindTextureUnit(0, 0);
    if (st.tex2) glBindTextureUnit(1, 0);
    if (st.vao) glBindVertexArray(0);
    if (st.prog) glUseProgram(0);
}

static void render_pass_flush(struct render_pass *pass)
{
    if (render.pass_idx == 0) {
        engine_perf_scope(engine_perf_stage_canvas_flush, true);
        render_pass_flush_exec(pass);
        return;
    }
    render_pass_flush_exec(pass);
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

    glCreateVertexArrays(1, &render.gl.quad.vao);
    glCreateBuffers(1, &render.gl.quad.ssbo);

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
        size_t buf_bytes = render.gl.quad.cap + render.gl.mesh.vbo.cap + render.gl.mesh.ebo.cap;
        if (buf_bytes) perf_vram_sub(engine_vram_gpu_buffers, buf_bytes);
        if (render.gl.quad.vao) glDeleteVertexArrays(1, &render.gl.quad.vao);
        if (render.gl.quad.ssbo) glDeleteBuffers(1, &render.gl.quad.ssbo);
        if (render.gl.mesh.vao) glDeleteVertexArrays(1, &render.gl.mesh.vao);
        if (render.gl.mesh.vbo.id) glDeleteBuffers(1, &render.gl.mesh.vbo.id);
        if (render.gl.mesh.ebo.id) glDeleteBuffers(1, &render.gl.mesh.ebo.id);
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
