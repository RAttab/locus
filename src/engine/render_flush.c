/* render_flush.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// stream buffer & gl helpers
// -----------------------------------------------------------------------------

static size_t render_stream_align_up(size_t v, size_t align)
{
    size_t a = align ? align : 16U;
    size_t rem = v % a;
    if (!rem) return v;
    size_t add = a - rem;
    return (v <= SIZE_MAX - add) ? (v + add) : SIZE_MAX;
}

static size_t render_stream_reserve(
        struct render_stream_buf *b, size_t bytes, size_t align)
{
    assert(b && b->id);
    if (!bytes) return 0U;

    size_t aligned = render_stream_align_up(b->head, align);
    if (bytes <= b->cap && aligned <= b->cap - bytes) {
        b->head = aligned + bytes;
        return aligned;
    }

    if (bytes > b->cap) {
        size_t old_cap = b->cap;
        size_t dbl = (b->cap <= SIZE_MAX / 2U) ? (b->cap * 2U) : bytes;
        size_t next = locus_max(b->cap ? dbl : (size_t) 4096U, bytes);
        glNamedBufferData(b->id, (GLsizeiptr) next, nullptr, GL_STREAM_DRAW);
        b->cap = next;
        perf_vram_add(engine_vram_gpu_buffers, next - old_cap);
    }
    else {
        glNamedBufferData(b->id, (GLsizeiptr) b->cap, nullptr, GL_STREAM_DRAW);
    }

    b->head = bytes;
    return 0U;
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
    case render_cmd_quad_prim:       { return shader_quad_prim; }
    case render_cmd_quad_tex:        { return shader_quad_tex; }
    case render_cmd_quad_font:       { return shader_quad_font; }
    case render_cmd_quad_masked:     { return shader_brush_mask; }
    case render_cmd_mesh:            { return shader_mesh; }
    case render_cmd_light_composite: { return shader_light_composite; }
    case render_cmd_light_tiles:     { return shader_light_composite_tiles; }
    default: { assert(false); return shader_nil; }
    }
}

struct render_pass_offsets
{
    uint32_t base_quad[render_layer_cap];
    uint32_t base_vert[render_layer_cap];
    uint32_t base_elem[render_layer_cap];
    size_t ebo_off;
};

static bool render_pass_upload(
        const struct render_pass *pass, struct render_pass_offsets *out)
{
    size_t total_quads = 0;
    size_t total_verts = 0;
    size_t total_elems = 0;

    for (render_layer l = 0; l < pass->layers.max; ++l) {
        const struct render_layer_buf *buf = &pass->buf[l];
        out->base_quad[l] = (uint32_t) total_quads;
        out->base_vert[l] = (uint32_t) total_verts;
        out->base_elem[l] = (uint32_t) total_elems;
        total_quads += buf->quads.len;
        total_verts += buf->verts.len;
        total_elems += buf->elems.len;
    }

    assert(total_quads <= INT32_MAX / render_quad_verts);
    assert(total_verts <= UINT32_MAX);
    assert(total_elems <= UINT32_MAX);

    if (!total_quads && !total_elems) return false;

    if (total_quads) {
        size_t quad_bytes = total_quads * sizeof(struct gpu_quad);
        size_t quad_off = render_stream_reserve(
                &render.gl.quad.ssbo, quad_bytes, render.gl.ssbo_align);
        for (render_layer l = 0; l < pass->layers.max; ++l) {
            const struct render_layer_buf *buf = &pass->buf[l];
            if (!buf->quads.len) continue;
            glNamedBufferSubData(
                    render.gl.quad.ssbo.id,
                    (GLintptr) (quad_off + (size_t) out->base_quad[l] * sizeof(struct gpu_quad)),
                    (GLsizeiptr) (buf->quads.len * sizeof(struct gpu_quad)),
                    buf->quads.v);
        }
        glBindBufferRange(
                GL_SHADER_STORAGE_BUFFER, 0, render.gl.quad.ssbo.id,
                (GLintptr) quad_off, (GLsizeiptr) quad_bytes);
    }

    if (total_verts && total_elems) {
        size_t vbo_bytes = total_verts * sizeof(struct gpu_mesh_vert);
        size_t ebo_bytes = total_elems * sizeof(uint32_t);
        size_t vbo_off = render_stream_reserve(&render.gl.mesh.vbo, vbo_bytes, 16U);
        size_t ebo_off = render_stream_reserve(
                &render.gl.mesh.ebo, ebo_bytes, sizeof(uint32_t));
        out->ebo_off = ebo_off;

        for (render_layer l = 0; l < pass->layers.max; ++l) {
            const struct render_layer_buf *buf = &pass->buf[l];
            if (!buf->verts.len || !buf->elems.len) continue;
            glNamedBufferSubData(
                    render.gl.mesh.vbo.id,
                    (GLintptr) (vbo_off + (size_t) out->base_vert[l] * sizeof(struct gpu_mesh_vert)),
                    (GLsizeiptr) (buf->verts.len * sizeof(struct gpu_mesh_vert)),
                    buf->verts.v);
            glNamedBufferSubData(
                    render.gl.mesh.ebo.id,
                    (GLintptr) (ebo_off + (size_t) out->base_elem[l] * sizeof(uint32_t)),
                    (GLsizeiptr) (buf->elems.len * sizeof(uint32_t)),
                    buf->elems.v);
        }
        glVertexArrayVertexBuffer(
                render.gl.mesh.vao, 0, render.gl.mesh.vbo.id,
                (GLintptr) vbo_off, sizeof(struct gpu_mesh_vert));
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
    GLuint tex3;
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

    if (cmd->texture3 && cmd->texture3 != st->tex3) {
        glBindTextureUnit(2, cmd->texture3);
        st->tex3 = cmd->texture3;
    }

    if (cmd->kind == render_cmd_mesh && cmd->flags != st->mesh_flags) {
        glUniform1ui(shader_get(shader_mesh)->u_flags, cmd->flags);
        st->mesh_flags = cmd->flags;
    }
}

static void render_flush_draw(
        const struct render_cmd *cmd,
        size_t ebo_off,
        uint32_t base_quad,
        uint32_t base_vert,
        uint32_t base_elem)
{
    if (cmd->kind == render_cmd_mesh) {
        const void *elem_off = (const void *) (
                ebo_off + (uintptr_t) (base_elem + cmd->offset) * sizeof(uint32_t));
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

    perf_count_render_draw(1U, cmd->count, cmd->count * 2U);
}

static void render_pass_flush_exec(struct render_pass *pass)
{
    if (!engine_has_gl() || !pass->layers.max) return;

    struct dim vp = engine_viewport();
    if (vp.w <= 0 || vp.h <= 0) return;

    struct render_pass_offsets off = {0};
    if (!render_pass_upload(pass, &off)) return;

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
            render_flush_draw(
                    cmd, off.ebo_off,
                    off.base_quad[l], off.base_vert[l], off.base_elem[l]);
        }
    }

    if (st.scissor) glDisable(GL_SCISSOR_TEST);
    if (st.blend != render_blend_over) render_apply_blend(render_blend_over);
    if (st.tex) glBindTextureUnit(0, 0);
    if (st.tex2) glBindTextureUnit(1, 0);
    if (st.tex3) glBindTextureUnit(2, 0);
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
