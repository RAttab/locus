/* light_gl.c
   Rémi Attab (remi.attab@gmail.com), 06 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

// OpenGL 4.5 DSA resource management and pass execution for 2D HDR lighting,
// max-height mip pyramid, roof min/max mip pyramid, cached R8 contact AO, and
// RGBA16F lightmap caching. See algos/lighting.html (Sections 4, 5, 6.2.1, 6.4).


// -----------------------------------------------------------------------------
// gl state & buffer helpers
// -----------------------------------------------------------------------------

static struct light_gl_saved light_gl_save(void)
{
    struct light_gl_saved st = {0};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &st.draw_fbo);
    glGetIntegerv(GL_VIEWPORT, st.vp);
    st.scissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    return st;
}

static void light_gl_restore(struct light_gl_saved *st)
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint) st->draw_fbo);
    glViewport(st->vp[0], st->vp[1], st->vp[2], st->vp[3]);
    if (st->scissor) glEnable(GL_SCISSOR_TEST);
    else glDisable(GL_SCISSOR_TEST);

    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_FRAMEBUFFER_SRGB);

    for (GLuint tu = 0; tu <= 7; ++tu)
        glBindTextureUnit(tu, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glBindVertexArray(0);
    glUseProgram(0);
}

static void light_gl_upload_stream(
        struct render_light_stream *s, const void *data, size_t bytes, size_t align)
{
    if (!engine_has_gl() || !bytes) {
        s->off = 0;
        s->bytes = 0;
        return;
    }
    s->off = render_stream_reserve(&s->buf, bytes, align);
    s->bytes = bytes;
    glNamedBufferSubData(s->buf.id, (GLintptr) s->off, (GLsizeiptr) bytes, data);
}

static void light_gl_bind_ssbo(GLuint binding, const struct render_light_stream *s)
{
    if (s->bytes) {
        glBindBufferRange(
                GL_SHADER_STORAGE_BUFFER, binding, s->buf.id,
                (GLintptr) s->off, (GLsizeiptr) s->bytes);
    }
}

static void light_gl_clear_fbo(GLuint fbo, float v)
{
    bool scissor = glIsEnabled(GL_SCISSOR_TEST) == GL_TRUE;
    if (scissor) glDisable(GL_SCISSOR_TEST);
    float col[4] = { v, v, v, v };
    glClearNamedFramebufferfv(fbo, GL_COLOR, 0, col);
    if (scissor) glEnable(GL_SCISSOR_TEST);
}


// -----------------------------------------------------------------------------
// targets & init
// -----------------------------------------------------------------------------

static void light_gl_query_locs(struct render_light *rl)
{
    GLuint ph = shader_get(shader_light_height)->id;
    rl->locs.height.pad_rect = glGetUniformLocation(ph, "u_pad_rect");
    rl->locs.height.alpha_cfg = glGetUniformLocation(ph, "u_alpha_cfg");

    GLuint pm = shader_get(shader_light_mip)->id;
    rl->locs.mip.src_size = glGetUniformLocation(pm, "u_src_size");
    rl->locs.mip.dst_size = glGetUniformLocation(pm, "u_dst_size");

    GLuint prm = shader_get(shader_light_roof_mip)->id;
    rl->locs.roof_mip.src_size = glGetUniformLocation(prm, "u_src_size");
    rl->locs.roof_mip.dst_size = glGetUniformLocation(prm, "u_dst_size");
    rl->locs.roof_mip.pass = glGetUniformLocation(prm, "u_pass");

    GLuint pao = shader_get(shader_light_ao)->id;
    rl->locs.ao.light_vp = glGetUniformLocation(pao, "u_light_vp");
    rl->locs.ao.world_rect = glGetUniformLocation(pao, "u_world_rect");
    rl->locs.ao.pad_rect = glGetUniformLocation(pao, "u_pad_rect");
    rl->locs.ao.params = glGetUniformLocation(pao, "u_ao_params");
    rl->locs.ao.wall_count = glGetUniformLocation(pao, "u_wall_count");
    rl->locs.ao.grid_base = glGetUniformLocation(pao, "u_ao_grid_base");
    rl->locs.ao.has_objs = glGetUniformLocation(pao, "u_has_objs");
    rl->locs.ao.fast_ao = glGetUniformLocation(pao, "u_fast_ao");
    rl->locs.ao.noise_offset = glGetUniformLocation(pao, "u_noise_offset");

    GLuint pa = shader_get(shader_light_accum)->id;
    rl->locs.accum.pass_mode = glGetUniformLocation(pa, "u_pass_mode");
    rl->locs.accum.light.base = glGetUniformLocation(pa, "u_light_base");
    rl->locs.accum.light.vp = glGetUniformLocation(pa, "u_light_vp");
    rl->locs.accum.height_vp = glGetUniformLocation(pa, "u_height_vp");
    rl->locs.accum.roof.vp = glGetUniformLocation(pa, "u_roof_vp");
    rl->locs.accum.roof.max_mip = glGetUniformLocation(pa, "u_roof_max_mip");
    rl->locs.accum.world_rect = glGetUniformLocation(pa, "u_world_rect");
    rl->locs.accum.pad_rect = glGetUniformLocation(pa, "u_pad_rect");
    rl->locs.accum.roof.rect = glGetUniformLocation(pa, "u_roof_rect");
    rl->locs.accum.roof.h = glGetUniformLocation(pa, "u_roof_h");
    rl->locs.accum.amb.out = glGetUniformLocation(pa, "u_amb_out");
    rl->locs.accum.amb.in = glGetUniformLocation(pa, "u_amb_in");
    rl->locs.accum.sun.col = glGetUniformLocation(pa, "u_sun_col");
    rl->locs.accum.sun.dir = glGetUniformLocation(pa, "u_sun_dir");
    rl->locs.accum.sun.slice = glGetUniformLocation(pa, "u_sun_slice");
    rl->locs.accum.flags = glGetUniformLocation(pa, "u_flags");
    rl->locs.accum.march_cfg = glGetUniformLocation(pa, "u_march_cfg");
    rl->locs.accum.noise_offset = glGetUniformLocation(pa, "u_noise_offset");

    GLuint pd = shader_get(shader_light_denoise)->id;
    rl->locs.denoise.light_vp = glGetUniformLocation(pd, "u_light_vp");
    rl->locs.denoise.dir = glGetUniformLocation(pd, "u_dir");
    rl->locs.denoise.world_rect = glGetUniformLocation(pd, "u_world_rect");
    rl->locs.denoise.roof.rect = glGetUniformLocation(pd, "u_roof_rect");
    rl->locs.denoise.flags = glGetUniformLocation(pd, "u_flags");
    rl->locs.denoise.radius = glGetUniformLocation(pd, "u_radius");
    rl->locs.denoise.spatial_w = glGetUniformLocation(pd, "u_spatial_w");
    rl->locs.denoise.pad_off = glGetUniformLocation(pd, "u_pad_off");
    rl->locs.denoise.height_vp = glGetUniformLocation(pd, "u_height_vp");
    rl->locs.denoise.roof.vp = glGetUniformLocation(pd, "u_roof_vp");
    rl->locs.denoise.mip_cfg = glGetUniformLocation(pd, "u_mip_cfg");
}

static void light_gl_destroy_roof_mip(struct render_light *rl)
{
    if (engine_has_gl()) {
        if (rl->roof_mip.vram_bytes)
            perf_vram_sub(engine_vram_lighting_rts, rl->roof_mip.vram_bytes);
        if (rl->roof_mip.fbo) glDeleteFramebuffers(1, &rl->roof_mip.fbo);
        if (rl->roof_mip.tex) glDeleteTextures(1, &rl->roof_mip.tex);
    }
    rl->roof_mip = (typeof(rl->roof_mip)) {0};
}

static void light_gl_destroy_targets(struct render_light *rl)
{
    if (engine_has_gl()) {
        if (rl->vram_tex_bytes) perf_vram_sub(engine_vram_lighting_rts, rl->vram_tex_bytes);
        if (rl->height.fbo) glDeleteFramebuffers(1, &rl->height.fbo);
        if (rl->height.mip_fbo) glDeleteFramebuffers(1, &rl->height.mip_fbo);
        if (rl->height.tex) glDeleteTextures(1, &rl->height.tex);

        if (rl->ao.fbo) glDeleteFramebuffers(1, &rl->ao.fbo);
        if (rl->ao.tex) glDeleteTextures(1, &rl->ao.tex);

        if (rl->accum.fbo) glDeleteFramebuffers(1, &rl->accum.fbo);
        if (rl->accum.tex) glDeleteTextures(1, &rl->accum.tex);

        if (rl->static_lm.fbo) glDeleteFramebuffers(1, &rl->static_lm.fbo);
        if (rl->static_lm.tex) glDeleteTextures(1, &rl->static_lm.tex);

        if (rl->denoise.scratch.fbo) glDeleteFramebuffers(1, &rl->denoise.scratch.fbo);
        if (rl->denoise.scratch.tex) glDeleteTextures(1, &rl->denoise.scratch.tex);
        if (rl->denoise.out.fbo) glDeleteFramebuffers(1, &rl->denoise.out.fbo);
        if (rl->denoise.out.tex) glDeleteTextures(1, &rl->denoise.out.tex);
    }

    rl->vram_tex_bytes = 0;
    rl->height = (typeof(rl->height)) {0};
    rl->ao = (typeof(rl->ao)) {0};
    rl->accum = (typeof(rl->accum)) {0};
    rl->static_lm = (typeof(rl->static_lm)) {0};
    rl->denoise = (typeof(rl->denoise)) {0};
}

static void light_gl_compute_dims(struct render_light *rl)
{
    GLint max_tex = 0;
    if (engine_has_gl()) glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex);
    unit tex_cap = (max_tex > 0) ? (unit) locus_min(max_tex, (GLint) INT32_MAX) : (unit) 16384;
    double max_dim = (double) tex_cap;

    unit lw = (unit) locus_bound(round((double) rl->opts.viewport.w * rl->opts.scale), 1.0, max_dim);
    unit lh = (unit) locus_bound(round((double) rl->opts.viewport.h * rl->opts.scale), 1.0, max_dim);
    rl->vp.light = make_dim(lw, lh);

    double px_per_x = (double) lw / rl->opts.world_area.w;
    double px_per_y = (double) lh / rl->opts.world_area.h;

    // Align overscan border to exact height-buffer texel boundaries around world_area.
    unit pad_px_x = 0, pad_px_y = 0;
    if (rl->opts.overscan > 0.0f) {
        double max_pad_x = floor((double) (tex_cap - lw) * 0.5);
        double max_pad_y = floor((double) (tex_cap - lh) * 0.5);
        double raw_pad_x = ceil((double) rl->opts.overscan * px_per_x);
        double raw_pad_y = ceil((double) rl->opts.overscan * px_per_y);
        pad_px_x = (unit) locus_bound(f64_finite_or(raw_pad_x, max_pad_x), 0.0, max_pad_x);
        pad_px_y = (unit) locus_bound(f64_finite_or(raw_pad_y, max_pad_y), 0.0, max_pad_y);
    }
    double pad_wx = pad_px_x ? ((double) pad_px_x / px_per_x) : 0.0;
    double pad_wy = pad_px_y ? ((double) pad_px_y / px_per_y) : 0.0;

    rl->vp.height = make_dim(lw + 2 * pad_px_x, lh + 2 * pad_px_y);
    rl->pad_rect = make_render_proj(
            -pad_wx, -pad_wy,
            rl->opts.world_area.w + 2.0 * pad_wx,
            rl->opts.world_area.h + 2.0 * pad_wy);
}

static void light_gl_init_targets(struct render_light *rl)
{
    light_gl_compute_dims(rl);
    if (!engine_has_gl()) {
        rl->height.levels = 1;
        rl->accum.tex = 1U;
        return;
    }

    GLsizei hw = (GLsizei) rl->vp.height.w;
    GLsizei hh = (GLsizei) rl->vp.height.h;
    GLsizei levels = (GLsizei) stdc_bit_width((uint64_t) locus_max(hw, hh));
    rl->height.levels = locus_max(levels, 1);
    rl->height.tex = render_gl_make_tex(
            GL_RG16F, hw, hh, rl->height.levels, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
    rl->height.fbo = render_gl_make_fbo(rl->height.tex, 0, 0, "light:height");
    glCreateFramebuffers(1, &rl->height.mip_fbo);

    GLsizei lw = (GLsizei) rl->vp.light.w;
    GLsizei lh = (GLsizei) rl->vp.light.h;
    rl->ao.tex = render_gl_make_tex(GL_R8, lw, lh, 1, GL_LINEAR, GL_LINEAR);
    rl->ao.fbo = render_gl_make_fbo(rl->ao.tex, 0, 0, "light:ao");

    rl->accum.tex = render_gl_make_tex(GL_RGBA16F, lw, lh, 1, GL_LINEAR, GL_LINEAR);
    rl->accum.fbo = render_gl_make_fbo(rl->accum.tex, 0, 0, "light:accum");

    {
        engine_perf_scope(engine_perf_stage_light_heights, true);
        light_gl_clear_fbo(rl->height.fbo, 0.0f);
        light_gl_clear_fbo(rl->ao.fbo, 1.0f);
        light_gl_clear_fbo(rl->accum.fbo, 0.0f);
    }

    uint64_t h_bytes = textures_mip_bytes((uint32_t) hw, (uint32_t) hh, rl->height.levels, 4U);
    uint64_t ao_bytes = (uint64_t) lw * (uint64_t) lh;
    uint64_t accum_bytes = (uint64_t) lw * (uint64_t) lh * 8ULL;
    rl->vram_tex_bytes = (size_t) (h_bytes + ao_bytes + accum_bytes);
    perf_vram_add(engine_vram_lighting_rts, rl->vram_tex_bytes);
}

static void light_gl_ensure_static_lm(struct render_light *rl)
{
    if (!engine_has_gl() || rl->static_lm.tex) return;
    GLsizei lw = (GLsizei) rl->vp.light.w;
    GLsizei lh = (GLsizei) rl->vp.light.h;
    rl->static_lm.tex = render_gl_make_tex(GL_RGBA16F, lw, lh, 1, GL_LINEAR, GL_LINEAR);
    rl->static_lm.fbo = render_gl_make_fbo(rl->static_lm.tex, 0, 0, "light:static");

    uint64_t bytes = (uint64_t) lw * (uint64_t) lh * 8ULL;
    rl->vram_tex_bytes += (size_t) bytes;
    perf_vram_add(engine_vram_lighting_rts, bytes);
}

static void light_gl_ensure_denoise(struct render_light *rl)
{
    if (!engine_has_gl() || rl->denoise.out.tex) return;
    GLsizei lw = (GLsizei) rl->vp.light.w;
    GLsizei lh = (GLsizei) rl->vp.light.h;
    rl->denoise.scratch.tex = render_gl_make_tex(GL_RGBA16F, lw, lh, 1, GL_LINEAR, GL_LINEAR);
    rl->denoise.scratch.fbo = render_gl_make_fbo(
            rl->denoise.scratch.tex, 0, 0, "light:denoise_scratch");
    rl->denoise.out.tex = render_gl_make_tex(GL_RGBA16F, lw, lh, 1, GL_LINEAR, GL_LINEAR);
    rl->denoise.out.fbo = render_gl_make_fbo(
            rl->denoise.out.tex, 0, 0, "light:denoise_out");

    uint64_t bytes = (uint64_t) lw * (uint64_t) lh * 16ULL;
    rl->vram_tex_bytes += (size_t) bytes;
    perf_vram_add(engine_vram_lighting_rts, bytes);
}

static void light_gl_init(struct render_light *rl)
{
    if (!engine_has_gl()) {
        light_gl_init_targets(rl);
        return;
    }

    light_gl_query_locs(rl);
    glCreateBuffers(1, &rl->ssbo.walls.buf.id);
    glCreateBuffers(1, &rl->ssbo.wall_idx.buf.id);
    glCreateBuffers(1, &rl->ssbo.lights.buf.id);

    // OpenGL 4.5 Core requires a non-zero VAO bound even for VBO-less gl_VertexID / SSBO draws.
    glCreateVertexArrays(1, &rl->fs_vao);
    glCreateVertexArrays(1, &rl->hgeom.vao);
    glCreateBuffers(1, &rl->hgeom.vbo.id);
    glCreateBuffers(1, &rl->hgeom.ebo.id);

    glVertexArrayVertexBuffer(
            rl->hgeom.vao, 0, rl->hgeom.vbo.id, 0, sizeof(struct light_height_vert));
    glVertexArrayElementBuffer(rl->hgeom.vao, rl->hgeom.ebo.id);

    glVertexArrayAttribFormat(
            rl->hgeom.vao, 0, 2, GL_FLOAT, GL_FALSE,
            offsetof(struct light_height_vert, pos));
    glVertexArrayAttribBinding(rl->hgeom.vao, 0, 0);
    glEnableVertexArrayAttrib(rl->hgeom.vao, 0);

    glVertexArrayAttribFormat(
            rl->hgeom.vao, 1, 2, GL_FLOAT, GL_FALSE,
            offsetof(struct light_height_vert, uv));
    glVertexArrayAttribBinding(rl->hgeom.vao, 1, 0);
    glEnableVertexArrayAttrib(rl->hgeom.vao, 1);

    glVertexArrayAttribFormat(
            rl->hgeom.vao, 2, 2, GL_FLOAT, GL_FALSE,
            offsetof(struct light_height_vert, h_op));
    glVertexArrayAttribBinding(rl->hgeom.vao, 2, 0);
    glEnableVertexArrayAttrib(rl->hgeom.vao, 2);

    glVertexArrayAttribIFormat(
            rl->hgeom.vao, 3, 1, GL_INT,
            offsetof(struct light_height_vert, mode));
    glVertexArrayAttribBinding(rl->hgeom.vao, 3, 0);
    glEnableVertexArrayAttrib(rl->hgeom.vao, 3);

    light_gl_init_targets(rl);
}

static void light_gl_free(struct render_light *rl)
{
    light_gl_destroy_roof_mip(rl);
    light_gl_destroy_targets(rl);
    if (!engine_has_gl()) return;

    size_t buf_bytes = rl->ssbo.walls.buf.cap + rl->ssbo.wall_idx.buf.cap
        + rl->ssbo.lights.buf.cap + rl->hgeom.vbo.cap + rl->hgeom.ebo.cap;
    if (buf_bytes) perf_vram_sub(engine_vram_gpu_buffers, buf_bytes);

    if (rl->ssbo.walls.buf.id) glDeleteBuffers(1, &rl->ssbo.walls.buf.id);
    if (rl->ssbo.wall_idx.buf.id) glDeleteBuffers(1, &rl->ssbo.wall_idx.buf.id);
    if (rl->ssbo.lights.buf.id) glDeleteBuffers(1, &rl->ssbo.lights.buf.id);

    if (rl->hgeom.vao) glDeleteVertexArrays(1, &rl->hgeom.vao);
    if (rl->hgeom.vbo.id) glDeleteBuffers(1, &rl->hgeom.vbo.id);
    if (rl->hgeom.ebo.id) glDeleteBuffers(1, &rl->hgeom.ebo.id);
    if (rl->fs_vao) glDeleteVertexArrays(1, &rl->fs_vao);
}


// -----------------------------------------------------------------------------
// pass execution
// -----------------------------------------------------------------------------

static void light_gl_clear_height(struct render_light *rl)
{
    if (!engine_has_gl()) return;
    engine_perf_scope(engine_perf_stage_light_heights, true);
    light_gl_clear_fbo(rl->height.fbo, 0.0f);
}

static void light_gl_flush_heights_exec(struct render_light *rl)
{
    if (!engine_has_gl() || !rl->h_batch.cmds.len ||
        !rl->h_batch.verts.len || !rl->h_batch.elems.len)
    {
        arr_clear(&rl->h_batch.verts);
        arr_clear(&rl->h_batch.elems);
        arr_clear(&rl->h_batch.cmds);
        return;
    }

    engine_perf_scope(engine_perf_stage_light_heights, true);

    size_t vbo_bytes = rl->h_batch.verts.len * sizeof(rl->h_batch.verts.v[0]);
    size_t ebo_bytes = rl->h_batch.elems.len * sizeof(rl->h_batch.elems.v[0]);
    size_t vbo_off = render_stream_reserve(&rl->hgeom.vbo, vbo_bytes, 16U);
    size_t ebo_off = render_stream_reserve(&rl->hgeom.ebo, ebo_bytes, sizeof(uint32_t));
    glNamedBufferSubData(rl->hgeom.vbo.id, (GLintptr) vbo_off, (GLsizeiptr) vbo_bytes, rl->h_batch.verts.v);
    glNamedBufferSubData(rl->hgeom.ebo.id, (GLintptr) ebo_off, (GLsizeiptr) ebo_bytes, rl->h_batch.elems.v);

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->height.fbo);
    glViewport(0, 0, (GLsizei) rl->vp.height.w, (GLsizei) rl->vp.height.h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glEnable(GL_BLEND);
    glBlendEquation(GL_MAX);
    glBlendFunc(GL_ONE, GL_ONE);

    glUseProgram(shader_get(shader_light_height)->id);
    glUniform4f(
            rl->locs.height.pad_rect,
            (float) rl->pad_rect.x, (float) rl->pad_rect.y,
            (float) rl->pad_rect.w, (float) rl->pad_rect.h);
    glUniform2f(
            rl->locs.height.alpha_cfg,
            rl->opts.alpha_cut, rl->opts.crisp_obj_alpha ? 1.0f : 0.0f);

    glVertexArrayVertexBuffer(
            rl->hgeom.vao, 0, rl->hgeom.vbo.id,
            (GLintptr) vbo_off, sizeof(struct light_height_vert));
    glBindVertexArray(rl->hgeom.vao);

    GLuint bound_tex = 0;
    for (size_t i = 0; i < rl->h_batch.cmds.len; ++i) {
        const struct light_height_cmd *cmd = &rl->h_batch.cmds.v[i];
        if (cmd->tex && cmd->tex != bound_tex) {
            glBindTextureUnit(0, cmd->tex);
            bound_tex = cmd->tex;
        }
        const void *elem_ptr = (const void *) (ebo_off + (uintptr_t) cmd->off * sizeof(uint32_t));
        glDrawElements(GL_TRIANGLES, (GLsizei) cmd->cnt, GL_UNSIGNED_INT, elem_ptr);
        perf_count_render_draw(1U, 0U, cmd->cnt / 3U);
    }

    arr_clear(&rl->h_batch.verts);
    arr_clear(&rl->h_batch.elems);
    arr_clear(&rl->h_batch.cmds);
}

static void light_gl_flush_heights(struct render_light *rl)
{
    if (!engine_has_gl() || !rl->h_batch.cmds.len) return;
    locus_cleanup(light_gl_restore) struct light_gl_saved saved = light_gl_save();
    light_gl_flush_heights_exec(rl);
}

static bool light_gl_roof_mip_stale(const struct render_light *rl)
{
    if (!rl->env.roof_mask) return false;
    struct dim rvp = render_target_viewport(rl->env.roof_mask);
    GLuint rtex = (GLuint) render_target_tex(rl->env.roof_mask);
    if (rvp.w <= 0 || rvp.h <= 0 || !rtex) return false;
    return rl->dirty.roof_mip
        || rl->roof_mip.rt.id != render_target_id(rl->env.roof_mask)
        || rl->roof_mip.rt.gen != render_target_gen(rl->env.roof_mask)
        || rl->roof_mip.mask_tex != rtex
        || rl->roof_mip.gen != rl->env.roof_gen
        || rl->roof_mip.vp.w != rvp.w
        || rl->roof_mip.vp.h != rvp.h;
}

static void light_gl_build_roof_mips_exec(struct render_light *rl)
{
    if (!rl->env.roof_mask) return;
    struct dim rvp = render_target_viewport(rl->env.roof_mask);
    GLuint rtex = (GLuint) render_target_tex(rl->env.roof_mask);
    if (rvp.w <= 0 || rvp.h <= 0 || !rtex) return;

    if (engine_has_gl()) {
        engine_perf_scope(engine_perf_stage_light_heights, true);

        if (!rl->roof_mip.tex || rl->roof_mip.vp.w != rvp.w || rl->roof_mip.vp.h != rvp.h) {
            light_gl_destroy_roof_mip(rl);
            GLsizei rw = (GLsizei) rvp.w;
            GLsizei rh = (GLsizei) rvp.h;
            GLsizei levels = locus_max((GLsizei) stdc_bit_width((uint64_t) locus_max(rw, rh)), 1);
            rl->roof_mip.levels = levels;
            rl->roof_mip.tex = render_gl_make_tex(
                    GL_RG8, rw, rh, levels, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST);
            glCreateFramebuffers(1, &rl->roof_mip.fbo);
            rl->roof_mip.vram_bytes = (size_t) textures_mip_bytes((uint32_t) rw, (uint32_t) rh, levels, 2U);
            perf_vram_add(engine_vram_lighting_rts, rl->roof_mip.vram_bytes);
        }

        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_FRAMEBUFFER_SRGB);

        glUseProgram(shader_get(shader_light_roof_mip)->id);
        glBindVertexArray(rl->fs_vao);

        GLsizei sw = (GLsizei) rvp.w;
        GLsizei sh = (GLsizei) rvp.h;
        glNamedFramebufferTexture(rl->roof_mip.fbo, GL_COLOR_ATTACHMENT0, rl->roof_mip.tex, 0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->roof_mip.fbo);
        glViewport(0, 0, sw, sh);
        glBindTextureUnit(0, rtex);
        glUniform2i(rl->locs.roof_mip.src_size, sw, sh);
        glUniform2i(rl->locs.roof_mip.dst_size, sw, sh);
        glUniform1i(rl->locs.roof_mip.pass, 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        perf_count_render_draw(1U, 0U, 1U);

        glBindTextureUnit(0, rl->roof_mip.tex);
        glUniform1i(rl->locs.roof_mip.pass, 1);
        for (GLsizei lvl = 1; lvl < rl->roof_mip.levels; ++lvl) {
            GLsizei dw = locus_max(sw >> 1, 1);
            GLsizei dh = locus_max(sh >> 1, 1);
            glTextureParameteri(rl->roof_mip.tex, GL_TEXTURE_BASE_LEVEL, lvl - 1);
            glTextureParameteri(rl->roof_mip.tex, GL_TEXTURE_MAX_LEVEL, lvl - 1);
            glNamedFramebufferTexture(rl->roof_mip.fbo, GL_COLOR_ATTACHMENT0, rl->roof_mip.tex, lvl);
            glViewport(0, 0, dw, dh);
            glUniform2i(rl->locs.roof_mip.src_size, sw, sh);
            glUniform2i(rl->locs.roof_mip.dst_size, dw, dh);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            perf_count_render_draw(1U, 0U, 1U);
            sw = dw;
            sh = dh;
        }

        glTextureParameteri(rl->roof_mip.tex, GL_TEXTURE_BASE_LEVEL, 0);
        glTextureParameteri(rl->roof_mip.tex, GL_TEXTURE_MAX_LEVEL, rl->roof_mip.levels - 1);
    }

    rl->roof_mip.rt.id = render_target_id(rl->env.roof_mask);
    rl->roof_mip.rt.gen = render_target_gen(rl->env.roof_mask);
    rl->roof_mip.mask_tex = rtex;
    rl->roof_mip.gen = rl->env.roof_gen;
    rl->roof_mip.vp = rvp;
    rl->dirty.roof_mip = false;
}

static void light_gl_build_mips_exec(struct render_light *rl)
{
    if (!engine_has_gl() || rl->height.levels <= 1) return;

    engine_perf_scope(engine_perf_stage_light_heights, true);
    engine_perf_count_light_domain(engine_perf_light_mips);

    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_FRAMEBUFFER_SRGB);

    glUseProgram(shader_get(shader_light_mip)->id);
    glBindVertexArray(rl->fs_vao);
    glBindTextureUnit(0, rl->height.tex);

    GLsizei sw = (GLsizei) rl->vp.height.w;
    GLsizei sh = (GLsizei) rl->vp.height.h;
    for (GLsizei lvl = 1; lvl < rl->height.levels; ++lvl) {
        GLsizei dw = locus_max(sw >> 1, 1);
        GLsizei dh = locus_max(sh >> 1, 1);

        // Restrict texture sampling strictly to lvl - 1 to avoid FBO feedback loops.
        glTextureParameteri(rl->height.tex, GL_TEXTURE_BASE_LEVEL, lvl - 1);
        glTextureParameteri(rl->height.tex, GL_TEXTURE_MAX_LEVEL, lvl - 1);
        glNamedFramebufferTexture(rl->height.mip_fbo, GL_COLOR_ATTACHMENT0, rl->height.tex, lvl);

        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, rl->height.mip_fbo);
        glViewport(0, 0, dw, dh);
        glUniform2i(rl->locs.mip.src_size, sw, sh);
        glUniform2i(rl->locs.mip.dst_size, dw, dh);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        perf_count_render_draw(1U, 0U, 1U);

        sw = dw;
        sh = dh;
    }

    glTextureParameteri(rl->height.tex, GL_TEXTURE_BASE_LEVEL, 0);
    glTextureParameteri(rl->height.tex, GL_TEXTURE_MAX_LEVEL, rl->height.levels - 1);
}
